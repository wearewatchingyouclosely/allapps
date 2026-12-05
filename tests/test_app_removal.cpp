/*
 * SPDX-License-Identifier: MIT
 *
 * Tests for the delete logic. The dpkg-query and apt-get output below is copied from the real
 * device (2026-11-29), where camillia is a Store app, mtgrules was hand-copied in with no package
 * at all, and music is one of M5Stack's own.
 */

#include "app_removal.h"

#include <cstdio>
#include <cstdlib>
#include <string>

static int failures = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        if (!(cond)) {                                                         \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);        \
            ++failures;                                                        \
        }                                                                      \
    } while (0)
#define CHECK_EQ(a, b)                                                         \
    do {                                                                       \
        const auto va = (a);                                                   \
        const auto vb = (b);                                                   \
        if (!(va == vb)) {                                                     \
            std::printf("FAIL %s:%d  %s == %s\n", __FILE__, __LINE__, #a, #b); \
            ++failures;                                                        \
        }                                                                      \
    } while (0)

int main() {
    using namespace model;

    const std::string app_root = "/usr/share/APPLaunch";
    CatalogPaths paths;
    paths.app_root = app_root;

    auto store_app = [&](const std::string& id, const std::string& name) {
        AppEntry app;
        app.id = id;
        app.name = name;
        app.exec = app_root + "/bin/" + name;
        app.icon_path = app_root + "/share/images/" + name + ".png";
        app.config_key = desktop_config_key(id);
        return app;
    };

    // ---- who may be deleted ----
    {
        AppEntry page;
        page.builtin = true;
        page.preinstalled = true;
        page.name = "Snake";
        CHECK(removal_refusal(page).find("launcher page") != std::string::npos);

        AppEntry m5 = store_app("music.desktop", "Music");
        m5.preinstalled = true;
        CHECK(removal_refusal(m5).find("ships with the device") != std::string::npos);

        CHECK(removal_refusal(store_app("camillia.desktop", "Camillia")).empty());
    }

    // ---- which paths we ask dpkg about ----
    {
        const auto app = store_app("camillia.desktop", "Camillia");
        const auto query = owner_query_paths(app, app_root);
        CHECK_EQ(query.size(), size_t{3});
        CHECK_EQ(query[0], app_root + "/applications/camillia.desktop");
        CHECK_EQ(query[1], app.icon_path);
        CHECK_EQ(query[2], app.exec);

        // Anything outside /usr/share/APPLaunch is none of our business, and neither is a bare
        // command name we'd have to resolve on PATH.
        AppEntry outside = app;
        outside.exec = "/usr/bin/python3 /opt/thing/main.py";
        outside.icon_path = "/usr/share/icons/thing.png";
        CHECK_EQ(owner_query_paths(outside, app_root).size(), size_t{1});
        AppEntry bare = app;
        bare.exec = "thing --fullscreen";
        bare.icon_path.clear();
        CHECK_EQ(owner_query_paths(bare, app_root).size(), size_t{1});

        AppEntry page;
        page.builtin = true;
        page.id = "app_Game";
        CHECK(owner_query_paths(page, app_root).empty());
    }

    // ---- dpkg-query -S output ----
    {
        const auto owners = parse_dpkg_owners(
            "camillia: /usr/share/APPLaunch/applications/camillia.desktop\n"
            "camillia: /usr/share/APPLaunch/share/images/camillia.png\n"
            "dpkg-query: no path found matching pattern "
            "/usr/share/APPLaunch/applications/mtgrules.desktop\n"
            "diverter, camillia: /usr/share/APPLaunch/bin/camillia\n");
        CHECK_EQ(owners.size(), size_t{3});
        CHECK_EQ(owners.at("/usr/share/APPLaunch/applications/camillia.desktop"),
                 std::string("camillia"));
        CHECK_EQ(owners.at("/usr/share/APPLaunch/bin/camillia"), std::string("diverter"));
        CHECK(owners.count("/usr/share/APPLaunch/applications/mtgrules.desktop") == 0);
        CHECK(parse_dpkg_owners("dpkg-query: error: --search needs a pattern").empty());
    }

    // ---- apt-get -s remove output ----
    {
        const std::string simulated =
            "NOTE: This is only a simulation!\n"
            "The following packages will be REMOVED:\n"
            "  czwall\n"
            "0 upgraded, 0 newly installed, 1 to remove and 76 not upgraded.\n"
            "Remv czwall [0.2.1-rev1]\n";
        CHECK(parse_apt_removals(simulated, "czwall").empty());
        CHECK_EQ(parse_apt_removals(simulated, "other").size(), size_t{1});
        const auto cascade = parse_apt_removals(
            "Remv camillia [6.12.0]\nRemv camillia-data [6.12.0]\nPurg camillia-cfg [1.0]\n",
            "camillia");
        CHECK_EQ(cascade.size(), size_t{2});
        CHECK_EQ(cascade[0], std::string("camillia-data"));
        CHECK_EQ(cascade[1], std::string("camillia-cfg"));
    }

    // ---- the plan ----
    {
        const auto app = store_app("camillia.desktop", "Camillia");
        const auto query = owner_query_paths(app, app_root);

        // A package owns the .desktop file: remove the package, nothing else.
        std::map<std::string, std::string> owned;
        for (const auto& path : query) owned[path] = "camillia";
        const auto by_package = plan_removal(app, paths, owned);
        CHECK(by_package.kind == RemovalKind::Package);
        CHECK_EQ(by_package.package, std::string("camillia"));
        CHECK(by_package.files.empty());
        CHECK(by_package.refusal.empty());

        // The launcher and All Apps itself are off limits even if a .desktop file points at them.
        CHECK(is_protected_package("applaunch"));
        CHECK(is_protected_package("allapps"));
        CHECK(!is_protected_package("camillia"));
        std::map<std::string, std::string> ours = {{query.front(), "allapps"}};
        const auto refused = plan_removal(app, paths, ours);
        CHECK(refused.kind == RemovalKind::None);
        CHECK(refused.refusal.find("allapps") != std::string::npos);

        // Hand-copied: no owner at all, so its three files move to the trash.
        const auto by_files = plan_removal(app, paths, {});
        CHECK(by_files.kind == RemovalKind::Files);
        CHECK_EQ(by_files.files.size(), size_t{3});
        CHECK_EQ(by_files.files[0], query.front());

        // A shared icon that another package owns is left where it is.
        std::map<std::string, std::string> shared = {{app.icon_path, "m5cardputerzero-icons"}};
        const auto partial = plan_removal(app, paths, shared);
        CHECK(partial.kind == RemovalKind::Files);
        CHECK_EQ(partial.files.size(), size_t{2});
        for (const auto& file : partial.files) CHECK(file != app.icon_path);

        // An app whose only file is its .desktop entry: that one file is what moves.
        AppEntry entry_only = app;
        entry_only.exec.clear();
        entry_only.icon_path.clear();
        const auto single = plan_removal(entry_only, paths, {});
        CHECK(single.kind == RemovalKind::Files);
        CHECK_EQ(single.files.size(), size_t{1});
    }

    // ---- trash, journal ----
    {
        setenv("XDG_DATA_HOME", "/tmp/allapps-test-data", 1);
        const auto app = store_app("mtgrules.desktop", "MTG Rules");
        CHECK_EQ(trash_dir_for(app, "20261129-214500").string(),
                 std::string("/tmp/allapps-test-data/allapps/trash/20261129-214500-mtgrules-desktop"));
        CHECK_EQ(removal_journal_path().string(),
                 std::string("/tmp/allapps-test-data/allapps/removed.log"));
        unsetenv("XDG_DATA_HOME");

        CHECK_EQ(removal_stamp(1764452700), std::string("20251129-214500"));

        RemovalPlan package_plan;
        package_plan.kind = RemovalKind::Package;
        package_plan.package = "camillia";
        package_plan.package_version = "6.12.0";
        package_plan.also_removes = {"camillia-data"};
        const auto line = journal_line("20261129-214500", app, package_plan, "");
        CHECK(line.find("package\tcamillia=6.12.0 +camillia-data") != std::string::npos);
        CHECK(line.find("apt-get install camillia") != std::string::npos);

        RemovalPlan files_plan;
        files_plan.kind = RemovalKind::Files;
        files_plan.files = {app_root + "/applications/mtgrules.desktop"};
        const auto files_line = journal_line("20261129-214500", app, files_plan, "/tmp/trash/x");
        CHECK(files_line.find("files\t/usr/share/APPLaunch/applications/mtgrules.desktop") !=
              std::string::npos);
        CHECK(files_line.find("/tmp/trash/x") != std::string::npos);
    }

    std::printf("%s: %d failure(s)\n", failures ? "FAILED" : "OK", failures);
    return failures ? 1 : 0;
}
