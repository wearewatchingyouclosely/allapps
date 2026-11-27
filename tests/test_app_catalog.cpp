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
    const auto* ip = find(apps, "app_IP_Panel");
    CHECK(ip && ip->builtin && ip->enabled);              // no key in config = shown

    for (size_t i = 1; i < apps.size(); ++i) {
        std::string a = apps[i - 1].name, b = apps[i].name;
        for (auto& c : a) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        for (auto& c : b) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        CHECK(a <= b);
    }

    // Missing config: everything counts as shown, with a warning.
    paths.config_json = "/nonexistent/config.json";
    const auto all_on = load_catalog(paths, &warnings);
    CHECK(!warnings.empty());
    for (const auto& a : all_on) CHECK(a.enabled);

    std::printf("%s: %zu apps in fixture, %d failure(s)\n", failures ? "FAILED" : "OK", apps.size(), failures);
    return failures ? 1 : 0;
}
