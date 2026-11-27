/*
 * SPDX-License-Identifier: MIT
 *
 * Tests for the app catalog. The fixture (tests/fixture) is a copy of a real device's
 * /usr/share/APPLaunch/applications, the icons they use, and ~/.config/cardputerzero/config.json
 * as of 2026-11-26, so the expected config keys below are the ones the real launcher wrote.
 */

#include "app_catalog.h"

#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++failures;                                                          \
        }                                                                        \
    } while (0)
#define CHECK_EQ(a, b)                                                           \
    do {                                                                         \
        const auto va = (a);                                                     \
        const auto vb = (b);                                                     \
        if (!(va == vb)) {                                                       \
            std::printf("FAIL %s:%d  %s == %s\n", __FILE__, __LINE__, #a, #b);   \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

static const model::AppEntry* find(const std::vector<model::AppEntry>& apps, const std::string& id) {
    for (const auto& a : apps)
        if (a.id == id) return &a;
    return nullptr;
}

int main() {
    using namespace model;

    // Keys copied from the device's config.json (written by the launcher itself).
    CHECK_EQ(desktop_config_key("music.desktop"), std::string("app_desktop_music_desktop_09c3e446"));
    CHECK_EQ(desktop_config_key("camera_app.desktop"), std::string("app_desktop_camera_app_desktop_4267f920"));
    CHECK_EQ(desktop_config_key("cap-lora-1262-gps.desktop"),
             std::string("app_desktop_cap_lora_1262_gps_desktop_263ad9dd"));
    CHECK_EQ(desktop_config_key("keyboard-guide.desktop"),
             std::string("app_desktop_keyboard_guide_desktop_55da74fb"));

    // Desktop entry parsing.
    {
        AppEntry e;
        CHECK(parse_desktop_entry("[Desktop Entry]\nName=Foo\nExec=/usr/bin/foo %U\nIcon=foo.png\nTerminal=false\n"
                                  "Type=Application\n", e));
        CHECK_EQ(e.name, std::string("Foo"));
        CHECK_EQ(e.exec, std::string("/usr/bin/foo"));
        CHECK(!e.terminal);
        AppEntry t;
        CHECK(parse_desktop_entry("[Desktop Entry]\nName=T\nExec=vim\nTerminal=true\n", t));
        CHECK(t.terminal);
        AppEntry bad;
        CHECK(!parse_desktop_entry("[Desktop Entry]\nName=NoExec\n", bad));
        AppEntry link;
        CHECK(!parse_desktop_entry("[Desktop Entry]\nName=L\nExec=x\nType=Link\n", link));
        AppEntry other_group;
        CHECK(!parse_desktop_entry("[Other]\nName=X\nExec=x\n", other_group));
        AppEntry hidden;
        CHECK(parse_desktop_entry("[Desktop Entry]\nName=H\nExec=h\nNoDisplay=true\n", hidden));
        CHECK(hidden.no_display);
    }

    // Full catalog from the device fixture.
    CatalogPaths paths;
    paths.app_root = std::string(TEST_FIXTURE_DIR) + "/APPLaunch";
    paths.config_json = std::string(TEST_FIXTURE_DIR) + "/config.json";
    paths.self_desktop_file = "allapps.desktop";
    std::string warnings;
    const auto apps = load_catalog(paths, &warnings);
    CHECK(warnings.empty());

    const auto* music = find(apps, "music.desktop");
    CHECK(music && !music->enabled && music->runnable());
    const auto* camera = find(apps, "camera_app.desktop");
    CHECK(camera && camera->preinstalled && !camera->builtin);      // M5's own app: "built-in" label
    const auto* files = find(apps, "files.desktop");
    CHECK(files && files->enabled);
    const auto* gps = find(apps, "cap-lora-1262-gps.desktop");
    CHECK(gps && gps->exec.find("sudo -n") != std::string::npos && !gps->enabled);
    CHECK(gps && !gps->icon_path.empty());               // "share/images/x.png" style
    const auto* lora = find(apps, "cap-lora-1262.desktop");
    CHECK(lora && !lora->icon_path.empty());              // bare "x.png" style
    CHECK(find(apps, "vim.desktop.temple") == nullptr);   // not a .desktop file
    const auto* python = find(apps, "app_Python");
    CHECK(python && python->builtin && !python->enabled && !python->runnable());
    const auto* settings = find(apps, "app_Setting");
    CHECK(settings && settings->builtin && !settings->switchable && settings->enabled && !settings->runnable());
    const auto* store = find(apps, "app_Store");
    CHECK(store && !store->switchable && store->enabled && !store->runnable());   // fixture has no bin/
    CHECK(find(apps, "app_CLI") != nullptr);
    const auto* ip = find(apps, "app_IP_Panel");
    CHECK(ip && ip->builtin && ip->enabled);              // no key in config = shown

    for (size_t i = 1; i < apps.size(); ++i) {
        std::string a = apps[i - 1].name, b = apps[i].name;
        for (auto& c : a) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        for (auto& c : b) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        CHECK(a <= b);
    }

    // Which apps the launcher lets Settings -> Launcher switch (seen on the device: hiding 2048 did nothing).
    {
        const auto* g2048 = find(apps, "2048.desktop");
        CHECK(g2048 && !g2048->switchable && g2048->enabled);       // Store app: always shown
        CHECK(g2048 && !g2048->preinstalled);
        const auto* mesh = find(apps, "cardmesh.desktop");
        CHECK(mesh && !mesh->switchable);
        const auto* claw = find(apps, "zclaw.desktop");
        CHECK(claw && claw->switchable);                            // via preinstalled-desktop-apps.tsv
        CHECK(gps && gps->switchable);                              // managed file + "GPS" label
        CHECK(music && music->switchable);
        CHECK(python && python->switchable);                        // built-in

        // A Store app whose key was set to 0 still counts as shown, like the launcher does.
        const auto tmp = std::filesystem::temp_directory_path() / "allapps_store_test.json";
        { std::ofstream out(tmp); out << R"({"app_desktop_2048_desktop_cae6a595": 0})"; }
        CatalogPaths p2 = paths;
        p2.config_json = tmp;
        const auto with_key = load_catalog(p2, &warnings);
        const auto* g = find(with_key, "2048.desktop");
        CHECK(g && g->enabled);
        CHECK_EQ(desktop_config_key("2048.desktop"), std::string("app_desktop_2048_desktop_cae6a595"));  // from device
        std::filesystem::remove(tmp);
    }

    // Patched launcher: Store apps become switchable only while the marker matches the real binary.
    {
        namespace fs = std::filesystem;
        const fs::path root = fs::temp_directory_path() / "allapps_patch_test";
        fs::remove_all(root);
        fs::create_directories(root / "bin");
        fs::create_directory_symlink(fs::path(TEST_FIXTURE_DIR) / "APPLaunch/applications", root / "applications");
        fs::create_directory_symlink(fs::path(TEST_FIXTURE_DIR) / "APPLaunch/share", root / "share");
        { std::ofstream bin(root / "bin/M5CardputerZero-APPLaunch"); bin << std::string(1234, 'x'); }
        { std::ofstream st(root / "bin/M5CardputerZero-AppStore"); st << "x"; }
        CatalogPaths pp = paths;
        pp.app_root = root;
        pp.config_json = std::string(TEST_FIXTURE_DIR) + "/config.json";
        pp.launcher_patch_marker = root / "launcher-patch";

        CHECK(!launcher_patch_active(pp));                                   // no marker
        { std::ofstream m(pp.launcher_patch_marker); m << "size=1234\nsha256=abc\n"; }
        CHECK(launcher_patch_active(pp));
        auto patched_apps = load_catalog(pp, &warnings);
        const auto* g = find(patched_apps, "2048.desktop");
        CHECK(g && g->switchable);
        const auto* st = find(patched_apps, "app_Store");
        CHECK(st && st->runnable() && !st->switchable);                     // Store program found
        { std::ofstream m(pp.launcher_patch_marker); m << "size=999\n"; }   // binary replaced by an update
        CHECK(!launcher_patch_active(pp));
        patched_apps = load_catalog(pp, &warnings);
        g = find(patched_apps, "2048.desktop");
        CHECK(g && !g->switchable);
        fs::remove_all(root);
    }

    // Missing config: everything counts as shown, with a warning.
    paths.config_json = "/nonexistent/config.json";
    const auto all_on = load_catalog(paths, &warnings);
    CHECK(!warnings.empty());
    for (const auto& a : all_on) CHECK(a.enabled);

    // Show/hide writes, on a temp copy of the device config.
    {
        namespace fs = std::filesystem;
        const fs::path dir = fs::temp_directory_path() / "allapps_test";
        fs::remove_all(dir);
        fs::create_directories(dir);
        const fs::path cfg = dir / "config.json";
        fs::copy_file(std::string(TEST_FIXTURE_DIR) + "/config.json", cfg);
        std::string err;

        CHECK(set_app_enabled(cfg, "app_desktop_music_desktop_09c3e446", true, &err));   // show (key removed)
        CHECK(set_app_enabled(cfg, desktop_config_key("files.desktop"), false, &err));   // hide (key = 0)
        CHECK(fs::exists(dir / "config.json.allapps-backup"));
        CHECK(!fs::exists(dir / "config.json.allapps-tmp"));

        const auto flags = read_launcher_flags(cfg, &err);
        CHECK(flags.count("app_desktop_music_desktop_09c3e446") == 0);
        CHECK(flags.count(desktop_config_key("files.desktop")) == 1 &&
              flags.at(desktop_config_key("files.desktop")) == 0);
        CHECK(flags.count("volume") == 1 && flags.at("volume") == 70);  // untouched
        CHECK(flags.count("app_Python") == 1 && flags.at("app_Python") == 0);

        std::ifstream in(cfg);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(text.find("cardputerzero.github.io/generated/registry.json") != std::string::npos);  // nested kept

        // The backup is the original, and later writes don't overwrite it.
        CHECK(set_app_enabled(cfg, "app_Tank", true, &err));
        const auto original = read_launcher_flags(dir / "config.json.allapps-backup", &err);
        CHECK(original.count("app_desktop_music_desktop_09c3e446") == 1);

        // Refuses non-app keys and broken files.
        CHECK(!set_app_enabled(cfg, "volume", false, &err));
        { std::ofstream bad(cfg); bad << "{not json"; }
        CHECK(!set_app_enabled(cfg, "app_Tank", false, &err));
        std::ifstream again(cfg);
        const std::string still((std::istreambuf_iterator<char>(again)), std::istreambuf_iterator<char>());
        CHECK(still == "{not json");
        fs::remove_all(dir);
    }

    std::printf("%s: %zu apps in fixture, %d failure(s)\n", failures ? "FAILED" : "OK", apps.size(), failures);
    return failures ? 1 : 0;
}
