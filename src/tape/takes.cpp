// SPDX-License-Identifier: GPL-3.0-or-later
#include "tape/takes.h"

#include <algorithm>
#include <cctype>
#include <system_error>
#include <tuple>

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

/// Split "Narrator (2026-12-25T160102)" into the Preset and the time of the Render; a name without a
/// timestamp in brackets at its end is all Preset.
std::pair<std::string, std::string> splitRenderedAt(const std::string& s) {
    const std::size_t n = s.size();
    if (n > kStampLength + 3 && s[n - 1] == ')' && s.compare(n - kStampLength - 3, 2, " (") == 0) {
        const std::string stamp = s.substr(n - kStampLength - 1, kStampLength);
        if (isStamp(stamp)) return {s.substr(0, n - kStampLength - 3), stamp};
    }
    return {s, {}};
}

}  // namespace

std::optional<Track> parseTrack(const fs::path& file) {
    const std::string name = file.filename().string();
    if (name.size() < kStampLength + 5 || !endsWith(name, ".wav")) return std::nullopt;
    const std::string stamp = name.substr(0, kStampLength);
    if (!isStamp(stamp)) return std::nullopt;
    const std::string rest = name.substr(kStampLength, name.size() - kStampLength - 4);
    if (rest == "-raw") return Track{file, stamp, TrackKind::Raw, {}, {}};
    const std::string changed = "-changed-", rendered = "-rendered-";
    if (rest.rfind(changed, 0) == 0 && rest.size() > changed.size())
        return Track{file, stamp, TrackKind::Live, rest.substr(changed.size()), {}};
    if (rest.rfind(rendered, 0) == 0 && rest.size() > rendered.size()) {
        const auto [preset, at] = splitRenderedAt(rest.substr(rendered.size()));
        if (preset.empty()) return std::nullopt;
        return Track{file, stamp, TrackKind::Rendered, preset, at};
    }
    return std::nullopt;
}

std::vector<Track> sortTracks(const std::vector<fs::path>& files) {
    std::vector<Track> out;
    for (const fs::path& f : files)
        if (const auto t = parseTrack(f)) out.push_back(*t);
    // Newest Recording first; within one, raw, live, then Renders in the order they were made.
    std::sort(out.begin(), out.end(), [](const Track& a, const Track& b) {
        if (a.timestamp != b.timestamp) return a.timestamp > b.timestamp;
        return std::tie(a.kind, a.renderedAt, a.preset) < std::tie(b.kind, b.renderedAt, b.preset);
    });
    return out;
}

std::vector<Track> scanTracks(const fs::path& folder) {
    std::error_code ec;
    std::vector<fs::path> files;
    if (!fs::is_directory(folder, ec)) return {};
    for (const auto& entry : fs::directory_iterator(folder, ec))
        if (entry.is_regular_file(ec)) files.push_back(entry.path());
    return sortTracks(files);
}

std::string takeTitle(const std::string& s) {
    if (!isStamp(s)) return s;
    return s.substr(0, 10) + " " + s.substr(11, 2) + ":" + s.substr(13, 2) + ":" + s.substr(15, 2);
}

std::string trackLabel(const Track& t) {
    switch (t.kind) {
        case TrackKind::Raw: return "Raw";
        case TrackKind::Live: return "Live: " + t.preset;
        case TrackKind::Rendered:
            return "Render: " + t.preset + (t.renderedAt.empty() ? "" : " (" + takeTitle(t.renderedAt).substr(11) + ")");
    }
    return t.preset;
}

fs::path renderSettingsFile(const fs::path& rendered) {
    fs::path p = rendered;
    return p.replace_extension(".json");
}

std::optional<Error> deleteTrack(const Track& track) {
    std::error_code ec;
    if (!fs::remove(track.file, ec) && ec) return Error{ErrorKind::Io, track.file.string()};
    if (track.kind == TrackKind::Rendered) {
        const fs::path settings = renderSettingsFile(track.file);
        if (!fs::remove(settings, ec) && ec) return Error{ErrorKind::Io, settings.string()};
    }
    return std::nullopt;
}

}  // namespace vc
