/*
 * SPDX-License-Identifier: MIT
 */

#include "app_catalog.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <vector>

namespace model {
namespace {

namespace fs = std::filesystem;

// The launcher's switchable built-in pages (projects/APPLaunch/main/ui/builtin_app_registry.cpp).
// Settings, Store and CLI are always on (listed, never switchable); the Store is a separate program.
struct BuiltinApp {
    const char* name;
    const char* icon;
    const char* config_key;
    bool always_on = false;      // Settings, Store, CLI: the launcher never hides these
    const char* exec = nullptr;  // relative to app_root; only the Store is a separate program
};
constexpr BuiltinApp kBuiltins[] = {
    {"Settings", "setting_100.png", "app_Setting", true},
    {"Store", "store_100.png", "app_Store", true, "bin/M5CardputerZero-AppStore"},
    {"CLI", "cli_100.png", "app_CLI", true},
    {"Python", "python_100.png", "app_Python"},
    {"SSH", "ssh_100.png", "app_SSH"},
    {"IP Panel", "ip_panel_100.png", "app_IP_Panel"},
    {"Calculator", "math_100.png", "app_Math"},
    {"Snake", "game_100.png", "app_Game"},
    {"Tank", "tank_100.png", "app_Tank"},
};

// The launcher's product app labels, in its display order (app_display_order.cpp kBuiltInAppOrder).
// Indexes 0-2 (settings, store, cli) are protected pages; 3+ are switchable product apps.
constexpr const char* kBuiltInAppOrder[] = {
    "settings", "store",   "cli",      "python",        "zclaw",      "ssh",
    "ippanel",  "files",   "camera",   "rec",           "music",      "piano",
    "compass",  "irremote", "irchat",  "calculator",    "snake",      "tank",
    "keyboardguide", "factorytest", "gps", "lora",      "nfc",        "capcc1101subgchat",
};
// Release-owned .desktop files the launcher manages (app_display_order.cpp kManagedDesktopFilenames).
constexpr const char* kManagedDesktopFilenames[] = {
    "zclaw.desktop",      "files.desktop",          "camera_app.desktop",     "recorder.desktop",
    "music.desktop",      "piano.desktop",          "compass.desktop",        "ir-remote.desktop",
    "ir-chat.desktop",    "keyboard-guide.desktop", "factory_test.desktop",   "cap-lora-1262-gps.desktop",
    "cap-lora-1262.desktop", "cap-cc1101-nfc.desktop", "cap-cc1101-subg-chat.desktop",
};

std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

bool is_true(const std::string& v) {
    return v == "true" || v == "True" || v == "1";
}

std::string strip_field_codes(const std::string& exec) {
    std::string out;
    for (size_t i = 0; i < exec.size(); ++i) {
        if (exec[i] == '%' && i + 1 < exec.size()) {
            if (exec[i + 1] == '%') out.push_back('%');
            ++i;  // drop %f, %U, %i, ...
            continue;
        }
        out.push_back(exec[i]);
    }
    return trim(out);
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

bool read_file(const fs::path& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

}  // namespace

CatalogPaths default_paths() {
    CatalogPaths p;
    const char* root = std::getenv("ALLAPPS_APPLAUNCH_ROOT");
    p.app_root = root && *root ? root : "/usr/share/APPLaunch";
    if (const char* cfg = std::getenv("ALLAPPS_CONFIG_JSON"); cfg && *cfg) {
        p.config_json = cfg;
    } else {
        const char* home = std::getenv("HOME");
        p.config_json = fs::path(home && *home ? home : "/root") / ".config/cardputerzero/config.json";
    }
    p.self_desktop_file = "allapps.desktop";
    const char* marker = std::getenv("ALLAPPS_LAUNCHER_PATCH_MARKER");
    p.launcher_patch_marker = marker && *marker ? marker : "/var/lib/allapps/launcher-patch";
    return p;
}

bool launcher_patch_active(const CatalogPaths& paths) {
    std::string text;
    if (paths.launcher_patch_marker.empty() || !read_file(paths.launcher_patch_marker, text)) return false;
    const auto pos = text.find("size=");
    if (pos == std::string::npos) return false;
    const unsigned long long recorded = std::strtoull(text.c_str() + pos + 5, nullptr, 10);
    std::error_code ec;
    const auto actual = fs::file_size(paths.app_root / "bin/M5CardputerZero-APPLaunch", ec);
    return !ec && recorded != 0 && actual == recorded;
}

std::string desktop_config_key(const std::string& filename) {
    std::string key = "app_desktop_";
    for (const unsigned char c : filename) key.push_back(std::isalnum(c) ? static_cast<char>(c) : '_');
    uint32_t hash = 2166136261u;
    for (const unsigned char c : filename) {
        hash ^= c;
        hash *= 16777619u;
    }
    char suffix[16];
    std::snprintf(suffix, sizeof(suffix), "_%08x", hash);
    return key + suffix;
}

bool parse_desktop_entry(const std::string& text, AppEntry& out) {
    std::istringstream in(text);
    std::string line;
    bool in_group = false;
    std::string type;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        if (line.front() == '[') {
            in_group = line == "[Desktop Entry]";
            continue;
        }
        if (!in_group) continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(line.substr(0, eq));
        const std::string value = trim(line.substr(eq + 1));
        if (key == "Name") out.name = value;
        else if (key == "Exec") out.exec = strip_field_codes(out.raw_exec = value);
        else if (key == "Icon") out.icon_path = out.raw_icon = value;  // icon_path resolved later
        else if (key == "Terminal") out.terminal = is_true(value);
        else if (key == "Sysplause") out.sysplause = is_true(value);
        else if (key == "Type") type = value;
        else if (key == "Hidden" || key == "NoDisplay") out.no_display = out.no_display || is_true(value);
    }
    if (!type.empty() && type != "Application") return false;
    return !out.name.empty() && !out.exec.empty();
}

bool launcher_can_switch(const AppEntry& app, const fs::path& app_root) {
    if (app.builtin) return true;

    std::string label;
    for (const unsigned char c : app.name)
        if (std::isalnum(c)) label.push_back(static_cast<char>(std::tolower(c)));
    int order = -1;
    for (int i = 0; i < static_cast<int>(std::size(kBuiltInAppOrder)); ++i)
        if (label == kBuiltInAppOrder[i]) order = i;
    if (label == "subgchat") order = 23;
    if (order >= 0 && order < 3) return false;  // protected page name: never switchable

    bool managed_file = false;
    for (const char* f : kManagedDesktopFilenames)
        if (app.id == f) managed_file = true;
    if (managed_file && order >= 3) return true;

    // Exact match against the preinstalled manifest: filename, Name, Icon, Exec, Terminal, Sysplause.
    std::string text;
    if (!read_file(app_root / "preinstalled-desktop-apps.tsv", text)) return false;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> f;
        std::istringstream fields(line);
        for (std::string part; std::getline(fields, part, '\t');) f.push_back(part);
        if (f.size() < 6) continue;
        if (f[0] == app.id && f[1] == app.name && f[2] == app.raw_icon && f[3] == app.raw_exec &&
            is_true(f[4]) == app.terminal && is_true(f[5]) == app.sysplause)
            return true;
    }
    return false;
}

std::map<std::string, int> read_launcher_flags(const fs::path& config_json, std::string* error) {
    std::map<std::string, int> flags;
    std::string text;
    if (!read_file(config_json, text)) {
        if (error) *error = "no launcher config at " + config_json.string();
        return flags;  // missing file = every app on, same as the launcher
    }
    const auto doc = nlohmann::json::parse(text, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) {
        if (error) *error = "launcher config is not a JSON object";
        return flags;
    }
    for (const auto& [key, value] : doc.items()) {
        if (value.is_number_integer()) flags[key] = value.get<int>();
    }
    return flags;
}

std::string resolve_icon(const fs::path& app_root, const std::string& icon) {
    if (icon.empty()) return {};
    std::vector<fs::path> candidates;
    if (icon.front() == '/') {
        candidates.emplace_back(icon);
    } else {
        candidates.push_back(app_root / icon);                    // "share/images/x.png"
        candidates.push_back(app_root / "share/images" / icon);   // bare "x.png"
    }
    std::error_code ec;
    for (const auto& c : candidates) {
        if (fs::is_regular_file(c, ec)) return c.string();
    }
    return {};
}

std::vector<AppEntry> load_catalog(const CatalogPaths& paths, std::string* warnings) {
    std::vector<AppEntry> apps;
    std::string warn;
    const auto flags = read_launcher_flags(paths.config_json, &warn);
    auto enabled = [&](const std::string& key) {
        const auto it = flags.find(key);
        return it == flags.end() || it->second != 0;
    };

    const bool patched = launcher_patch_active(paths);
    std::error_code ec;
    const fs::path apps_dir = paths.app_root / "applications";
    for (const auto& item : fs::directory_iterator(apps_dir, ec)) {
        const std::string file = item.path().filename().string();
        if (item.path().extension() != ".desktop" || file == paths.self_desktop_file) continue;
        std::string text;
        if (!read_file(item.path(), text)) continue;
        AppEntry app;
        if (!parse_desktop_entry(text, app)) continue;
        app.id = file;
        app.icon_path = resolve_icon(paths.app_root, app.icon_path);
        app.config_key = desktop_config_key(file);
        app.preinstalled = launcher_can_switch(app, paths.app_root);  // the stock rule = M5's own apps
        app.switchable = patched || app.preinstalled;
        app.enabled = !app.switchable || enabled(app.config_key);  // the launcher ignores the key otherwise
        apps.push_back(std::move(app));
    }
    if (ec && warn.empty()) warn = "can't read " + apps_dir.string();

    for (const auto& b : kBuiltins) {
        AppEntry app;
        app.id = b.config_key;
        app.name = b.name;
        app.config_key = b.config_key;
        app.builtin = true;
        app.preinstalled = true;
        app.icon_path = resolve_icon(paths.app_root, b.icon);
        app.switchable = !b.always_on;
        app.enabled = b.always_on || enabled(b.config_key);
        if (b.exec) {
            const fs::path exe = paths.app_root / b.exec;
            std::error_code exists_ec;
            if (fs::is_regular_file(exe, exists_ec)) app.exec = exe.string();
        }
        apps.push_back(std::move(app));
    }

    std::sort(apps.begin(), apps.end(), [](const AppEntry& a, const AppEntry& b) {
        return lower(a.name) < lower(b.name);
    });
    if (warnings) *warnings = warn;
    return apps;
}

bool set_app_enabled(const fs::path& config_json, const std::string& key, bool enabled, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    if (key.rfind("app_", 0) != 0) return fail("not an app switch: " + key);

    std::error_code ec;
    nlohmann::ordered_json doc = nlohmann::ordered_json::object();
    std::string text;
    if (read_file(config_json, text)) {
        doc = nlohmann::ordered_json::parse(text, nullptr, false);
        if (doc.is_discarded() || !doc.is_object()) {
            return fail("launcher config isn't valid JSON; left it alone");
        }
        const fs::path backup = config_json.string() + ".allapps-backup";
        if (!fs::exists(backup, ec)) {
            fs::copy_file(config_json, backup, ec);
            if (ec) return fail("can't make a backup: " + ec.message());
        }
    } else {
        fs::create_directories(config_json.parent_path(), ec);
    }

    if (enabled) doc.erase(key);
    else doc[key] = 0;

    const fs::path tmp = config_json.string() + ".allapps-tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return fail("can't write " + tmp.string());
        out << doc.dump(2) << '\n';
        out.flush();
        if (!out) return fail("write failed: " + tmp.string());
    }
    fs::rename(tmp, config_json, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return fail("can't replace " + config_json.string());
    }
    return true;
}

}  // namespace model
