// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/files.h"

#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iterator>
#include <system_error>

namespace vc {
namespace fs = std::filesystem;
namespace {

std::optional<fs::path> envPath(const char* name) {
    const char* v = std::getenv(name);
    if (!v || !*v) return std::nullopt;
    return fs::path(v);
}

fs::path xdgDir(const char* variable, const char* underHome) {
    if (const auto x = envPath(variable)) return *x / "voice_changer";
    if (const auto h = envPath("HOME")) return *h / underHome / "voice_changer";
    std::error_code ec;
    return fs::temp_directory_path(ec) / "voice_changer";
}

fs::path homeDir() {
    std::error_code ec;
    return envPath("HOME").value_or(fs::temp_directory_path(ec));
}

}  // namespace

std::string describe(const Error& e) {
    switch (e.kind) {
        case ErrorKind::NotFound: return "Not found: " + e.context;
        case ErrorKind::Invalid: return "Not valid: " + e.context;
        case ErrorKind::ReadOnly: return "Can't be changed: " + e.context;
        case ErrorKind::Exists: return "Already there: " + e.context;
        case ErrorKind::Io: return "Can't read or write: " + e.context;
        case ErrorKind::NoDevice: return "No sound device: " + e.context;
    }
    return e.context;
}

std::optional<std::string> readTextFile(const fs::path& path) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) return std::nullopt;
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) return std::nullopt;
    return text;
}

bool writeTextFile(const fs::path& path, const std::string& text) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    if (ec) return false;
    const fs::path tmp = path.string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << text;
        out.close();
        if (!out) {
            fs::remove(tmp, ec);
            return false;
        }
    }
    fs::rename(tmp, path, ec);
    if (!ec) return true;
    std::error_code ignored;
    fs::remove(tmp, ignored);
    return false;
}

fs::path configDir() {
    if (const auto e = envPath("VC_CONFIG_DIR")) return *e;
    return xdgDir("XDG_CONFIG_HOME", ".config");
}

fs::path userPresetDir() { return xdgDir("XDG_DATA_HOME", ".local/share") / "presets"; }

fs::path factoryPresetDir() {
    if (const auto e = envPath("VC_PRESET_DIR")) return *e;
    std::error_code ec;
    const fs::path bin = fs::read_symlink("/proc/self/exe", ec).parent_path();
    if (ec) return {};
    for (const fs::path& dir : {bin.parent_path() / "share/voice_changer/presets", bin.parent_path() / "presets"}) {
        if (fs::is_directory(dir, ec)) return dir;
    }
    return {};
}

fs::path defaultRecordingDir() { return envPath("XDG_MUSIC_DIR").value_or(homeDir() / "Music") / "Voice Changer"; }

std::string fileTimestamp(std::chrono::system_clock::time_point when, bool local) {
    const std::time_t t = std::chrono::system_clock::to_time_t(when);
    std::tm parts{};
    if (local) {
        localtime_r(&t, &parts);
    } else {
        gmtime_r(&t, &parts);
    }
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%dT%H%M%S", &parts);
    return text;
}

std::string safeFileName(const std::string& name) {
    std::string out;
    for (const char c : name) {
        const unsigned char u = static_cast<unsigned char>(c);
        const bool bad = u < 0x20 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' ||
                         c == '<' || c == '>' || c == '|';
        out += bad ? '_' : c;
    }
    while (!out.empty() && (out.front() == '.' || out.front() == ' ')) out.erase(out.begin());
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out.empty() ? "Untitled" : out;
}

}  // namespace vc
