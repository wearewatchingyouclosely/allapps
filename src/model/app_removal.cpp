/*
 * SPDX-License-Identifier: MIT
 */

#include "app_removal.h"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <sstream>

namespace model {
namespace {

namespace fs = std::filesystem;

// Never removed: the launcher we live in, and our own package.
constexpr const char* kProtectedPackages[] = {"applaunch", "allapps"};

std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

// True if `path` is inside `root` (both already absolute, lexical check only: no symlink following,
// and nothing is read from disk).
bool inside(const fs::path& root, const fs::path& path) {
    if (root.empty() || path.empty() || !path.is_absolute()) return false;
    const auto r = root.lexically_normal();
    const auto p = path.lexically_normal();
    auto ri = r.begin();
    auto pi = p.begin();
    for (; ri != r.end(); ++ri, ++pi) {
        if (pi == p.end() || *pi != *ri) return false;
    }
    return pi != p.end();  // equal to the root itself doesn't count
}

// The program an Exec= line starts, ignoring any "env FOO=1 ..." style prefix words. Returns an
// empty path unless it's an absolute path, which is all we would ever delete.
fs::path exec_program(const std::string& exec) {
    std::istringstream in(exec);
    std::string word;
    while (in >> word) {
        if (word.front() == '/') return fs::path(word);
        if (word.find('=') == std::string::npos) return {};  // a bare command name, not ours to delete
    }
    return {};
}

fs::path data_home() {
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) return fs::path(xdg);
    const char* home = std::getenv("HOME");
    return fs::path(home && *home ? home : "/home/pi") / ".local/share";
}

// "mtgrules.desktop" -> "mtgrules", safe to use in a folder name.
std::string slug(const std::string& id) {
    std::string out;
    for (const unsigned char c : id) {
        if (std::isalnum(c) || c == '-' || c == '_') out.push_back(static_cast<char>(c));
        else if (!out.empty() && out.back() != '-') out.push_back('-');
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out.empty() ? "app" : out;
}

} // namespace

bool is_protected_package(const std::string& package) {
    for (const char* p : kProtectedPackages)
        if (package == p) return true;
    return false;
}

std::string removal_refusal(const AppEntry& app) {
    if (app.builtin)
        return app.name + " is a launcher page, not an installed app";
    if (app.preinstalled)
        return app.name + " ships with the device; only the Store can replace it";
    return {};
}

std::vector<std::string> owner_query_paths(const AppEntry& app, const fs::path& app_root) {
    std::vector<std::string> paths;
    if (app.builtin || app.id.empty()) return paths;
    paths.push_back((app_root / "applications" / app.id).lexically_normal().string());

    auto add = [&](const fs::path& candidate) {
        if (candidate.empty() || !inside(app_root, candidate)) return;
        const auto text = candidate.lexically_normal().string();
        if (std::find(paths.begin(), paths.end(), text) == paths.end()) paths.push_back(text);
    };
    if (!app.icon_path.empty()) add(fs::path(app.icon_path));
    add(exec_program(app.exec));
    return paths;
}

std::map<std::string, std::string> parse_dpkg_owners(const std::string& output) {
    std::map<std::string, std::string> owners;
    std::istringstream in(output);
    std::string line;
    while (std::getline(in, line)) {
        // "pkg: /path", or "pkg1, pkg2: /path" when the file is diverted. Take the first package.
        const auto colon = line.rfind(": /");
        if (colon == std::string::npos) continue;  // dpkg-query's "no path found matching" notices
        const std::string packages = trim(line.substr(0, colon));
        const std::string path = trim(line.substr(colon + 2));
        if (packages.empty() || path.empty() || packages.find(' ') == 0) continue;
        const auto comma = packages.find(',');
        const std::string first = trim(comma == std::string::npos ? packages : packages.substr(0, comma));
        if (first.find(' ') != std::string::npos) continue;  // a sentence, not a package name
        owners[path] = first;
    }
    return owners;
}

std::vector<std::string> parse_apt_removals(const std::string& output, const std::string& except) {
    std::vector<std::string> names;
    std::istringstream in(output);
    std::string line;
    while (std::getline(in, line)) {
        const auto body = trim(line);
        if (body.rfind("Remv ", 0) != 0 && body.rfind("Purg ", 0) != 0) continue;
        std::istringstream fields(body.substr(5));
        std::string name;
        if (!(fields >> name) || name.empty() || name == except) continue;
        if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
    }
    return names;
}

RemovalPlan plan_removal(const AppEntry& app, const CatalogPaths& paths,
                         const std::map<std::string, std::string>& owners) {
    RemovalPlan plan;
    plan.refusal = removal_refusal(app);
    if (!plan.refusal.empty()) return plan;

    const auto query = owner_query_paths(app, paths.app_root);
    if (query.empty()) {
        plan.refusal = app.name + " has no files we can account for";
        return plan;
    }

    auto owner_of = [&owners](const std::string& path) -> std::string {
        const auto it = owners.find(path);
        return it == owners.end() ? std::string() : it->second;
    };

    if (const auto package = owner_of(query.front()); !package.empty()) {
        if (is_protected_package(package)) {
            plan.refusal = app.name + " belongs to " + package + ", which All Apps won't remove";
            return plan;
        }
        plan.kind = RemovalKind::Package;
        plan.package = package;
        return plan;
    }

    // Hand-copied app: no .deb to remove, so take the files we know are its own and leave anything
    // another package claims (a shared icon, a shared binary) where it is. The .desktop file is
    // always among them: we only get here because nothing owns it.
    for (const auto& path : query) {
        if (owner_of(path).empty()) plan.files.push_back(path);
    }
    plan.kind = RemovalKind::Files;
    return plan;
}

fs::path trash_dir_for(const AppEntry& app, const std::string& stamp) {
    return data_home() / "allapps/trash" / (stamp + "-" + slug(app.id));
}

fs::path removal_journal_path() {
    return data_home() / "allapps/removed.log";
}

std::string removal_stamp(std::time_t when) {
    std::tm utc{};
#if defined(_WIN32)
    gmtime_s(&utc, &when);
#else
    gmtime_r(&when, &utc);
#endif
    char text[32];
    std::strftime(text, sizeof(text), "%Y%m%d-%H%M%S", &utc);
    return text;
}

std::string journal_line(const std::string& stamp, const AppEntry& app, const RemovalPlan& plan,
                         const std::string& trash_dir) {
    std::ostringstream out;
    out << stamp << '\t' << app.name << '\t';
    if (plan.kind == RemovalKind::Package) {
        out << "package\t" << plan.package;
        if (!plan.package_version.empty()) out << '=' << plan.package_version;
        for (const auto& extra : plan.also_removes) out << " +" << extra;
        out << "\treinstall: sudo apt-get install " << plan.package;
    } else {
        out << "files\t";
        for (size_t i = 0; i < plan.files.size(); ++i) out << (i ? " " : "") << plan.files[i];
        out << "\trestore: sudo mv " << trash_dir << "/* <back where they were>";
    }
    return out.str();
}

} // namespace model
