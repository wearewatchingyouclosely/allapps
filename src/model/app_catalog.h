/*
 * SPDX-License-Identifier: MIT
 *
 * App catalog: every app the CardputerZero launcher (APPLaunch) knows about, including the ones
 * switched off in Settings -> Launcher. Pure logic, no LVGL, so it can be unit-tested on the PC.
 */

#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace model {

struct AppEntry {
    std::string id;          // .desktop file name, or the launcher's built-in config key
    std::string name;        // display name
    std::string exec;        // command line for /bin/sh -c (empty for built-ins)
    std::string icon_path;   // absolute path to a PNG, empty if none was found
    std::string config_key;  // key in ~/.config/cardputerzero/config.json (1 = shown, 0 = hidden)
    bool builtin = false;    // part of the launcher; only the Store can be started from outside
    bool terminal = false;   // Terminal=true: the launcher runs it in its own terminal page
    bool no_display = false; // Hidden/NoDisplay=true in the .desktop file itself
    bool preinstalled = false; // ships with the device: a launcher page or one of M5Stack's own apps
    bool switchable = true;  // the launcher honours its switch (false = a Store app, always shown)
    bool enabled = true;     // the launcher's Settings -> Launcher switch (always true if not switchable)
    // Raw .desktop values, used to match the launcher's preinstalled manifest exactly.
    std::string raw_icon, raw_exec;
    bool sysplause = true;

    bool runnable() const { return !terminal && !exec.empty(); }
};

// The launcher's rule for which .desktop apps Settings -> Launcher can switch (desktop_app_loader.cpp):
// file name on its managed list *and* a known product label, or an exact line in
// <app_root>/preinstalled-desktop-apps.tsv. Everything else counts as Store-installed and is always shown.
bool launcher_can_switch(const AppEntry& app, const std::filesystem::path& app_root);

struct CatalogPaths {
    std::filesystem::path app_root;      // /usr/share/APPLaunch
    std::filesystem::path config_json;   // ~/.config/cardputerzero/config.json
    std::string self_desktop_file;       // our own entry, left out of the list
    std::filesystem::path launcher_patch_marker;  // written by the allapps-store-switch launcher patch
};

// True if the locally patched launcher (Store apps honour their switch) is the one installed: the marker
// exists and its recorded size matches <app_root>/bin/M5CardputerZero-APPLaunch. An M5 update replaces
// the binary, the size stops matching, and we fall back to the stock rule.
bool launcher_patch_active(const CatalogPaths& paths);

// Device defaults. ALLAPPS_APPLAUNCH_ROOT and ALLAPPS_CONFIG_JSON override them (used by the PC simulator).
CatalogPaths default_paths();

// Same key the launcher derives for a .desktop file (desktop_app_loader.cpp): "app_desktop_" + the file name
// with non-alphanumerics replaced by '_' + "_" + 8-hex-digit FNV-1a hash of the file name.
std::string desktop_config_key(const std::string& filename);

// Parses the [Desktop Entry] group the way the launcher does: Name and Exec required, Type must be
// Application (or absent). Field codes like %f/%U are removed from Exec. Returns false if unusable.
bool parse_desktop_entry(const std::string& text, AppEntry& out);

// Top-level integer values from the launcher's config.json (only those are app switches).
std::map<std::string, int> read_launcher_flags(const std::filesystem::path& config_json, std::string* error);

// Resolves a .desktop Icon= value the way the launcher's files use it.
std::string resolve_icon(const std::filesystem::path& app_root, const std::string& icon);

// All .desktop apps plus the launcher's switchable built-ins, sorted by name.
std::vector<AppEntry> load_catalog(const CatalogPaths& paths, std::string* warnings);

// Sets one Settings -> Launcher switch in the launcher's config.json. Shown = the key is removed (the
// launcher's default); hidden = key set to 0. Every other entry is kept as it was. The file is replaced
// atomically (temp file + rename), and before the first change a copy is kept as config.json.allapps-backup.
// The running launcher only sees the change after it restarts: it keeps its own copy in memory.
bool set_app_enabled(const std::filesystem::path& config_json, const std::string& key, bool enabled,
                     std::string* error);

} // namespace model
