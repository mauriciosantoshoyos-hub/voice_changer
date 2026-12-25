// SPDX-License-Identifier: GPL-3.0-or-later
#include "tape/takes.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <system_error>

namespace vc {
namespace fs = std::filesystem;
namespace {

constexpr std::size_t kStampLength = 17;  // YYYY-MM-DDTHHMMSS

bool isStamp(const std::string& s) {
    if (s.size() != kStampLength) return false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        const bool wanted = i == 4 || i == 7 ? c == '-' : i == 10 ? c == 'T' : std::isdigit(static_cast<unsigned char>(c)) != 0;
        if (!wanted) return false;
    }
    return true;
}

bool endsWith(const std::string& s, const std::string& end) {
    return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
}

}  // namespace

std::optional<TakeFile> parseTakeFile(const std::string& name) {
    if (name.size() < kStampLength + 5 || !endsWith(name, ".wav")) return std::nullopt;
    const std::string stamp = name.substr(0, kStampLength);
    if (!isStamp(stamp)) return std::nullopt;
    const std::string rest = name.substr(kStampLength, name.size() - kStampLength - 4);
    if (rest == "-raw") return TakeFile{stamp, TakeSide::Raw, {}};
    const std::string changed = "-changed-";
    if (rest.rfind(changed, 0) == 0 && rest.size() > changed.size()) return TakeFile{stamp, TakeSide::Changed, rest.substr(changed.size())};
    return std::nullopt;
}

std::vector<Take> groupTakes(const std::vector<fs::path>& files) {
    std::map<std::string, Take> byStamp;
    for (const fs::path& f : files) {
        const auto parsed = parseTakeFile(f.filename().string());
        if (!parsed) continue;
        Take& t = byStamp[parsed->timestamp];
        t.timestamp = parsed->timestamp;
        if (parsed->side == TakeSide::Raw) {
            t.raw = f;
        } else {
            t.changed = f;
            t.preset = parsed->preset;
        }
    }
    std::vector<Take> out;
    for (auto it = byStamp.rbegin(); it != byStamp.rend(); ++it) out.push_back(it->second);
    return out;
}

std::vector<Take> scanTakes(const fs::path& folder) {
    std::error_code ec;
    std::vector<fs::path> files;
    if (!fs::is_directory(folder, ec)) return {};
    for (const auto& entry : fs::directory_iterator(folder, ec))
        if (entry.is_regular_file(ec)) files.push_back(entry.path());
    return groupTakes(files);
}

std::string takeTitle(const std::string& s) {
    if (!isStamp(s)) return s;
    return s.substr(0, 10) + " " + s.substr(11, 2) + ":" + s.substr(13, 2) + ":" + s.substr(15, 2);
}

fs::path takeFile(const Take& take, TakeSide side) {
    const fs::path& wanted = side == TakeSide::Raw ? take.raw : take.changed;
    return wanted.empty() ? (side == TakeSide::Raw ? take.changed : take.raw) : wanted;
}

Result<int> deleteTake(const Take& take) {
    int count = 0;
    for (const fs::path& f : {take.raw, take.changed}) {
        if (f.empty()) continue;
        std::error_code ec;
        if (!fs::remove(f, ec) && ec) return Error{ErrorKind::Io, f.string()};
        if (!ec) ++count;
    }
    return count;
}

}  // namespace vc
