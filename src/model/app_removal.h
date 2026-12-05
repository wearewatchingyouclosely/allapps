/*
 * SPDX-License-Identifier: MIT
 *
 * Working out what deleting an app means, and whether it is allowed at all. Pure logic, no LVGL and
 * no subprocesses: the caller runs dpkg-query / apt-get and hands the output in, so this can be
 * unit-tested on the PC. The privileged part is in platform/privileged.*.
 */

#pragma once

#include "app_catalog.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace model {

enum class RemovalKind {
    None,     // nothing to do: see RemovalPlan::refusal
    Package,  // a .deb owns the app: apt-get remove it
    Files,    // nobody owns it (hand-copied app): move its files to our trash
};

struct RemovalPlan {
    RemovalKind kind = RemovalKind::None;
    std::string refusal;                    // non-empty: why this app can't be deleted
    std::string package;                    // Package: the .deb to remove
    std::string package_version;            // Package: filled in from dpkg-query -W, for the journal
    std::vector<std::string> files;          // Files: the paths to move to the trash
    std::vector<std::string> also_removes;   // Package: other .debs apt-get would take with it
};

// Packages All Apps must never remove: the launcher itself and the program we are running in.
bool is_protected_package(const std::string& package);

// "" if the app may be deleted, otherwise the reason it may not, ready to show in the footer.
// Launcher pages have no package, and M5Stack's own apps are left alone on purpose: deleting those
// only a reflash or M5's repo brings back.
std::string removal_refusal(const AppEntry& app);

// The paths worth asking dpkg about for this app: its .desktop file, its icon and its Exec program,
// skipping anything that isn't inside app_root. The first entry is always the .desktop file.
std::vector<std::string> owner_query_paths(const AppEntry& app, const std::filesystem::path& app_root);

// Parses `dpkg-query -S <paths...>` output ("pkg: /path", or "pkg1, pkg2: /path" for a diversion)
// into path -> package. Paths dpkg didn't match are absent, and its errors on stderr are ignored.
std::map<std::string, std::string> parse_dpkg_owners(const std::string& output);

// Package names from `apt-get -s remove <pkg>` ("Remv name [version]" / "Purg name"), with `except`
// left out: what else the removal would take with it.
std::vector<std::string> parse_apt_removals(const std::string& output, const std::string& except);

// What deleting this app means. `owners` is parse_dpkg_owners() over owner_query_paths().
// A package that owns the .desktop file wins; otherwise the app was hand-copied in and we move the
// files nothing else claims. also_removes and package_version are filled in by the caller.
RemovalPlan plan_removal(const AppEntry& app, const CatalogPaths& paths,
                         const std::map<std::string, std::string>& owners);

// <XDG_DATA_HOME>/allapps/trash/<stamp>-<app id>: where Files removals are moved, so a hand-copied
// app can be put back by hand. Same filesystem as /usr/share on this device, so moves are instant.
std::filesystem::path trash_dir_for(const AppEntry& app, const std::string& stamp);

// <XDG_DATA_HOME>/allapps/removed.log: one line per deletion, so there's a record of what went and
// how to get it back.
std::filesystem::path removal_journal_path();

// UTC, "20261129-214500": the stamp used for trash folder names.
std::string removal_stamp(std::time_t when);

// The line appended to removal_journal_path(). `trash_dir` is empty for a package removal.
std::string journal_line(const std::string& stamp, const AppEntry& app, const RemovalPlan& plan,
                         const std::string& trash_dir);

} // namespace model
