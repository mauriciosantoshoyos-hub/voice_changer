// SPDX-License-Identifier: GPL-3.0-or-later
#include "tape/export.h"

#include "core/files.h"
#include "tape/wav.h"

#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <numbers>

namespace vc {
namespace fs = std::filesystem;
namespace {

void put16(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v));
    out.push_back(static_cast<uint8_t>(v >> 8));
}
void put32(std::vector<uint8_t>& out, uint32_t v) {
    put16(out, v & 0xFFFFu);
    put16(out, v >> 16);
}

/// The CRC-32 table, made once.
std::array<uint32_t, 256> crcTable() {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int k = 0; k < 8; ++k) c = c & 1u ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        t[i] = c;
    }
    return t;
}

/// A WAV file's bytes: 16 bits, mono.
std::vector<uint8_t> wavFile(std::span<const float> samples, int rate) {
    uint32_t random = 12345u;
    bool clipped = false;
    std::vector<uint8_t> data = wavBytes(samples, 16, random, clipped);
    std::vector<uint8_t> out = wavHeader(static_cast<uint32_t>(data.size()), 1, rate, 16);
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

std::vector<uint8_t> bytesOf(const std::string& text) { return std::vector<uint8_t>(text.begin(), text.end()); }

}  // namespace

uint32_t crc32(std::span<const uint8_t> bytes) {
    static const std::array<uint32_t, 256> table = crcTable();  // a constant, built on first use
    uint32_t c = 0xFFFFFFFFu;
    for (const uint8_t b : bytes) c = table[(c ^ b) & 0xFFu] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

std::vector<uint8_t> zipStored(const std::vector<ZipEntry>& entries) {
    std::vector<uint8_t> out, central;
    // A fixed date (2026-12-25 00:00) in DOS form: the files' own names carry the real times.
    const uint32_t dosTime = 0, dosDate = ((2026 - 1980) << 9) | (12 << 5) | 25;
    for (const ZipEntry& e : entries) {
        const uint32_t crc = crc32(e.bytes), size = static_cast<uint32_t>(e.bytes.size());
        const uint32_t offset = static_cast<uint32_t>(out.size());
        const auto header = [&](std::vector<uint8_t>& to, bool isCentral) {
            put32(to, isCentral ? 0x02014b50u : 0x04034b50u);
            if (isCentral) put16(to, 20);  // made by
            put16(to, 20);                 // version needed
            put16(to, 0x0800);             // names are UTF-8
            put16(to, 0);                  // stored
            put16(to, dosTime);
            put16(to, dosDate);
            put32(to, crc);
            put32(to, size);
            put32(to, size);
            put16(to, static_cast<uint32_t>(e.name.size()));
            put16(to, 0);  // no extra field
            if (isCentral) {
                put16(to, 0);  // no comment
                put16(to, 0);  // disk
                put16(to, 0);  // internal attributes
                put32(to, 0);  // external attributes
                put32(to, offset);
            }
            to.insert(to.end(), e.name.begin(), e.name.end());
        };
        header(out, false);
        out.insert(out.end(), e.bytes.begin(), e.bytes.end());
        header(central, true);
    }
    const uint32_t centralAt = static_cast<uint32_t>(out.size());
    out.insert(out.end(), central.begin(), central.end());
    put32(out, 0x06054b50u);
    put16(out, 0);
    put16(out, 0);
    put16(out, static_cast<uint32_t>(entries.size()));
    put16(out, static_cast<uint32_t>(entries.size()));
    put32(out, static_cast<uint32_t>(central.size()));
    put32(out, centralAt);
    put16(out, 0);
    return out;
}

std::vector<float> halfRate(std::span<const float> samples) {
    // A 63-tap windowed-sinc low-pass at a quarter of the rate (Blackman window): about 70 dB down above it.
    constexpr int kTaps = 63, kHalf = kTaps / 2;
    std::array<float, kTaps> h{};
    float sum = 0.f;
    for (int i = 0; i < kTaps; ++i) {
        const double n = i - kHalf, x = 0.5 * std::numbers::pi * n;
        const double sinc = n == 0 ? 1.0 : std::sin(x) / x;
        const double w = 0.42 - 0.5 * std::cos(2.0 * std::numbers::pi * i / (kTaps - 1)) + 0.08 * std::cos(4.0 * std::numbers::pi * i / (kTaps - 1));
        h[static_cast<std::size_t>(i)] = static_cast<float>(sinc * w);
        sum += h[static_cast<std::size_t>(i)];
    }
    std::vector<float> out((samples.size() + 1) / 2);
    const long n = static_cast<long>(samples.size());
    for (std::size_t o = 0; o < out.size(); ++o) {
        const long centre = static_cast<long>(2 * o);
        float acc = 0.f;
        for (int k = 0; k < kTaps; ++k) {
            const long j = centre + k - kHalf;
            if (j >= 0 && j < n) acc += h[static_cast<std::size_t>(k)] * samples[static_cast<std::size_t>(j)];
        }
        out[o] = acc / sum;
    }
    return out;
}

std::vector<std::vector<std::size_t>> splitParts(const std::vector<std::size_t>& sizes, std::size_t limit) {
    std::vector<std::vector<std::size_t>> parts;
    std::size_t used = 0;
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        if (parts.empty() || (used + sizes[i] > limit && !parts.back().empty())) {
            parts.emplace_back();
            used = 0;
        }
        parts.back().push_back(i);
        used += sizes[i];
    }
    return parts;
}

std::string exportName(const std::string& now, const std::string& recording, std::size_t part, std::size_t parts) {
    const std::string base = now + "-tuning-" + recording;
    return parts > 1 ? base + "-part" + std::to_string(part) + "of" + std::to_string(parts) + ".zip" : base + ".zip";
}

Result<std::vector<fs::path>> exportForTuning(const std::vector<Track>& tracks, const fs::path& folder, const std::string& now,
                                              const std::function<std::string(const Track&)>& describe) {
    if (tracks.empty()) return Error{ErrorKind::Invalid, "no files to export"};
    std::vector<ZipEntry> entries;
    nlohmann::json manifest = {{"recording", tracks.front().timestamp}, {"exported_at", now}, {"files", nlohmann::json::array()}};
    entries.push_back({"manifest.json", {}});  // filled in last, once every file is known
    for (const Track& t : tracks) {
        const Result<MonoSound> sound = readWav(t.file);
        if (const Error* e = errorOf(sound)) return *e;
        const MonoSound& s = *valueOf(sound);
        const bool halve = s.sampleRate >= 44100;
        const std::vector<float> samples = halve ? halfRate(s.samples) : s.samples;
        const int rate = halve ? s.sampleRate / 2 : s.sampleRate;
        entries.push_back({t.file.filename().string(), wavFile(samples, rate)});
        manifest["files"].push_back({{"file", t.file.filename().string()},
                                     {"kind", trackLabel(t)},
                                     {"voice", describe ? describe(t) : std::string{}},
                                     {"sample_rate_hz", rate},
                                     {"original_sample_rate_hz", s.sampleRate}});
        if (t.kind == TrackKind::Rendered) {
            if (const auto settings = readTextFile(renderSettingsFile(t.file)))
                entries.push_back({renderSettingsFile(t.file).filename().string(), bytesOf(*settings)});
        }
    }
    entries.front().bytes = bytesOf(manifest.dump(2) + "\n");
    std::vector<std::size_t> sizes;
    for (const ZipEntry& e : entries) sizes.push_back(e.bytes.size() + 2 * e.name.size() + 100);  // with headers
    const auto parts = splitParts(sizes, kExportLimitBytes);
    std::vector<fs::path> written;
    for (std::size_t p = 0; p < parts.size(); ++p) {
        std::vector<ZipEntry> inPart;
        for (const std::size_t i : parts[p]) inPart.push_back(entries[i]);
        const std::vector<uint8_t> zip = zipStored(inPart);
        const fs::path file = folder / exportName(now, tracks.front().timestamp, p + 1, parts.size());
        if (!writeTextFile(file, std::string(zip.begin(), zip.end()))) return Error{ErrorKind::Io, file.string()};
        written.push_back(file);
    }
    return written;
}

}  // namespace vc
