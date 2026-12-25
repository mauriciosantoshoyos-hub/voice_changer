// SPDX-License-Identifier: GPL-3.0-or-later
#include "tape/wav.h"

#include "core/files.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace vc {
namespace {

uint32_t littleEndian(const uint8_t* p, int bytes) {
    uint32_t v = 0;
    for (int i = bytes - 1; i >= 0; --i) v = v << 8 | p[i];
    return v;
}

/// Noise between -1 and 1 that is densest around 0, for dither.
float triangularNoise(uint32_t& state) {
    const auto draw = [&] {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<float>(state >> 8) / 16777216.f;
    };
    return draw() - draw();
}

float sampleAt(const uint8_t* p, int bits) {
    if (bits == 16) return static_cast<float>(static_cast<int16_t>(littleEndian(p, 2))) / 32768.f;
    if (bits == 24) return static_cast<float>(static_cast<int32_t>(littleEndian(p, 3) << 8) >> 8) / 8388608.f;
    float v = 0.f;
    std::memcpy(&v, p, 4);
    return std::isfinite(v) ? v : 0.f;
}

}  // namespace

std::vector<uint8_t> wavHeader(uint32_t dataBytes, int channels, int sampleRate, int bits) {
    std::vector<uint8_t> h(44, 0);
    const auto text = [&](std::size_t at, const char* s) { std::memcpy(h.data() + at, s, 4); };
    const auto number = [&](std::size_t at, uint32_t v, std::size_t bytes) {
        for (std::size_t i = 0; i < bytes; ++i) h[at + i] = static_cast<uint8_t>(v >> (8 * i));
    };
    const uint32_t c = static_cast<uint32_t>(channels), r = static_cast<uint32_t>(sampleRate), b = static_cast<uint32_t>(bits);
    text(0, "RIFF");
    number(4, 36 + dataBytes, 4);
    text(8, "WAVE");
    text(12, "fmt ");
    number(16, 16, 4);
    number(20, bits == 32 ? 3 : 1, 2);  // IEEE float or PCM
    number(22, c, 2);
    number(24, r, 4);
    number(28, r * c * b / 8, 4);
    number(32, c * b / 8, 2);
    number(34, b, 2);
    text(36, "data");
    number(40, dataBytes, 4);
    return h;
}

std::vector<uint8_t> wavBytes(std::span<const float> samples, int bits, uint32_t& random, bool& clipped) {
    const std::size_t size = static_cast<std::size_t>(bits / 8);
    std::vector<uint8_t> out(samples.size() * size);
    if (bits == 32) {
        if (!samples.empty()) std::memcpy(out.data(), samples.data(), out.size());
        return out;
    }
    const float scale = bits == 16 ? 32768.f : 8388608.f;
    for (std::size_t i = 0; i < samples.size(); ++i) {
        // Silence stays silent. Anything else gets dither in 16 bits, or quiet tails would crackle.
        const float noise = bits == 16 && samples[i] != 0.f ? triangularNoise(random) : 0.f;
        const float x = std::round(samples[i] * scale + noise);
        clipped = clipped || std::fabs(samples[i]) > 1.f;
        const int32_t v = static_cast<int32_t>(std::clamp(x, -scale, scale - 1.f));
        for (std::size_t b = 0; b < size; ++b) out[i * size + b] = static_cast<uint8_t>(v >> (8 * b));
    }
    return out;
}

Result<WavWriter> WavWriter::create(const std::filesystem::path& path, int channels, int sampleRate, int bits) {
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) return Error{ErrorKind::Exists, path.string()};
    std::filesystem::create_directories(path.parent_path(), ec);
    WavWriter w;
    w.file_.reset(std::fopen(path.c_str(), "wbx"));  // x: never write over another Recording
    w.channels_ = channels;
    w.rate_ = sampleRate;
    w.bits_ = bits;
    if (!w.file_ || !w.update()) return Error{ErrorKind::Io, path.string()};
    return w;
}

bool WavWriter::write(std::span<const float> samples) {
    const std::vector<uint8_t> bytes = wavBytes(samples, bits_, random_, clipped_);
    if (bytes_ + bytes.size() > std::numeric_limits<uint32_t>::max() - 64) return false;
    const std::size_t written = std::fwrite(bytes.data(), 1, bytes.size(), file_.get());
    const std::size_t frame = static_cast<std::size_t>(channels_ * bits_ / 8);
    bytes_ += written / frame * frame;
    return written == bytes.size();
}

bool WavWriter::update() {
    const std::vector<uint8_t> h = wavHeader(static_cast<uint32_t>(bytes_), channels_, rate_, bits_);
    std::FILE* f = file_.get();
    const bool ok = std::fseek(f, 0, SEEK_SET) == 0 && std::fwrite(h.data(), 1, h.size(), f) == h.size();
    return std::fseek(f, static_cast<long>(h.size() + bytes_), SEEK_SET) == 0 && std::fflush(f) == 0 && ok;
}

bool WavWriter::close() {
    if (!file_) return false;
    const bool ok = update();
    return std::fclose(file_.release()) == 0 && ok;
}

namespace {

/// Where a WAV file's sound starts and how it is stored.
struct Layout {
    int channels = 0, rate = 0, bits = 0;
    std::size_t dataAt = 0;
    uint64_t frames = 0;
};

/// Read the chunks at the start of a WAV file. `bytes` is the start of the file; `fileSize` its whole size.
Result<Layout> parseLayout(const uint8_t* p, std::size_t size, uint64_t fileSize, const std::string& name) {
    if (size < 12 || std::memcmp(p, "RIFF", 4) != 0 || std::memcmp(p + 8, "WAVE", 4) != 0)
        return Error{ErrorKind::Invalid, name + " is not a WAV file"};
    Layout l;
    uint32_t format = 0;
    for (std::size_t at = 12; at + 8 <= size;) {
        const uint32_t length = littleEndian(p + at + 4, 4);
        const std::size_t body = at + 8;
        if (std::memcmp(p + at, "fmt ", 4) == 0 && body + 16 <= size) {
            format = littleEndian(p + body, 2);
            if (format == 0xFFFE && body + 26 <= size) format = littleEndian(p + body + 24, 2);
            l.channels = static_cast<int>(littleEndian(p + body + 2, 2));
            l.rate = static_cast<int>(littleEndian(p + body + 4, 4));
            l.bits = static_cast<int>(littleEndian(p + body + 14, 2));
        } else if (std::memcmp(p + at, "data", 4) == 0) {
            const bool known = ((format == 1 && (l.bits == 16 || l.bits == 24)) || (format == 3 && l.bits == 32)) &&
                               l.channels >= 1 && l.channels <= 16 && l.rate >= 8000 && l.rate <= 384000;
            if (!known) return Error{ErrorKind::Invalid, name + ": unsupported sample format"};
            l.dataAt = body;
            const uint64_t frame = static_cast<uint64_t>(l.channels * l.bits / 8);
            // The header may promise more than there is, if the recording was cut off.
            l.frames = std::min<uint64_t>(length, fileSize - std::min<uint64_t>(fileSize, body)) / frame;
            return l;
        }
        at = body + length + (length & 1u);
    }
    return Error{ErrorKind::Invalid, name + " has no sound in it"};
}

}  // namespace

Result<WavInfo> readWavInfo(const std::filesystem::path& path) {
    std::error_code ec;
    const uint64_t size = std::filesystem::file_size(path, ec);
    std::unique_ptr<std::FILE, FileCloser> f(ec ? nullptr : std::fopen(path.c_str(), "rb"));
    if (!f) return Error{ErrorKind::NotFound, path.string()};
    std::vector<uint8_t> head(65536);
    head.resize(std::fread(head.data(), 1, head.size(), f.get()));
    const Result<Layout> l = parseLayout(head.data(), head.size(), size, path.string());
    if (const Error* e = errorOf(l)) return *e;
    return WavInfo{valueOf(l)->rate, valueOf(l)->frames};
}

Result<MonoSound> readWav(const std::filesystem::path& path) {
    const auto text = readTextFile(path);
    if (!text) return Error{ErrorKind::NotFound, path.string()};
    const auto* p = reinterpret_cast<const uint8_t*>(text->data());
    const Result<Layout> parsed = parseLayout(p, text->size(), text->size(), path.string());
    if (const Error* e = errorOf(parsed)) return *e;
    const Layout& l = *valueOf(parsed);
    const std::size_t frame = static_cast<std::size_t>(l.channels * l.bits / 8);
    MonoSound sound{l.rate, std::vector<float>(static_cast<std::size_t>(l.frames))};
    for (std::size_t i = 0; i < sound.samples.size(); ++i) {
        float sum = 0.f;
        for (int c = 0; c < l.channels; ++c) sum += sampleAt(p + l.dataAt + i * frame + static_cast<std::size_t>(c * l.bits / 8), l.bits);
        sound.samples[i] = sum / static_cast<float>(l.channels);
    }
    return sound;
}

}  // namespace vc
