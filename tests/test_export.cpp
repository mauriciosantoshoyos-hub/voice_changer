// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest.h"
#include "core/files.h"
#include "signals.h"
#include "tape/export.h"
#include "tape/wav.h"
#include "temp_dir.h"

#include <cstdlib>
#include <string>

using namespace vc;

namespace {

void writeSound(const std::filesystem::path& file, const std::vector<float>& samples) {
    Result<WavWriter> w = WavWriter::create(file, 1, 48000, 24);
    REQUIRE(std::holds_alternative<WavWriter>(w));
    REQUIRE(std::get<WavWriter>(w).write(samples));
    REQUIRE(std::get<WavWriter>(w).close());
}

}  // namespace

TEST_CASE("export: the CRC-32 is the standard one") {
    const std::string text = "123456789";
    CHECK(crc32(std::vector<uint8_t>(text.begin(), text.end())) == 0xCBF43926u);
    CHECK(crc32({}) == 0u);
}

TEST_CASE("export: a stored zip lists its files where unzip finds them") {
    const std::vector<uint8_t> zip = zipStored({{"a.txt", {'h', 'i'}}, {"b.wav", std::vector<uint8_t>(100, 7)}});
    // Local header first, end-of-directory record last, both with their signatures.
    CHECK(zip[0] == 0x50);
    CHECK(zip[1] == 0x4b);
    CHECK(zip[2] == 0x03);
    REQUIRE(zip.size() > 22);
    const std::size_t end = zip.size() - 22;
    CHECK(zip[end] == 0x50);
    CHECK(zip[end + 1] == 0x4b);
    CHECK(zip[end + 2] == 0x05);
    CHECK(zip[end + 8] == 2);  // two entries
}

TEST_CASE("export: half rate keeps a low tone and removes one that half the rate can't hold") {
    const auto low = test::sine(1000.f, 48000.f, 0.5f, 0.5f), high = test::sine(15000.f, 48000.f, 0.5f, 0.5f);
    const auto a = halfRate(low), b = halfRate(high);
    CHECK(a.size() == low.size() / 2);
    const auto middle = [](const std::vector<float>& x) { return std::span<const float>(x).subspan(x.size() / 4, x.size() / 2); };
    CHECK(test::rms(middle(a)) == doctest::Approx(test::rms(middle(low))).epsilon(0.03));
    CHECK(test::rms(middle(b)) < 0.01f * test::rms(middle(high)));
}

TEST_CASE("export: parts stay under the limit and keep the order") {
    const auto parts = splitParts({10, 10, 10, 25, 5}, 25);
    REQUIRE(parts.size() == 4);
    CHECK(parts[0] == std::vector<std::size_t>{0, 1});
    CHECK(parts[1] == std::vector<std::size_t>{2});  // 10 + 25 would go over
    CHECK(parts[2] == std::vector<std::size_t>{3});
    CHECK(parts[3] == std::vector<std::size_t>{4});  // 25 + 5 would go over
    CHECK(splitParts({40}, 25).size() == 1);         // too big alone: a part of its own
    CHECK(splitParts({}, 25).empty());
    CHECK(exportName("2026-12-25T190000", "2026-12-25T140312", 1, 1) == "2026-12-25T190000-tuning-2026-12-25T140312.zip");
    CHECK(exportName("2026-12-25T190000", "2026-12-25T140312", 2, 3) == "2026-12-25T190000-tuning-2026-12-25T140312-part2of3.zip");
}

TEST_CASE("export: a Recording's files and settings go into one zip that unzip can read") {
    test::TempDir dir;
    writeSound(dir.path / "2026-12-25T140312-raw.wav", test::sine(200.f, 48000.f, 1.f, 0.3f));
    writeSound(dir.path / "2026-12-25T140312-rendered-Ogre.wav", test::sine(100.f, 48000.f, 1.f, 0.3f));
    REQUIRE(writeTextFile(dir.path / "2026-12-25T140312-rendered-Ogre.json", "{\"preset\": \"Ogre\"}\n"));
    const std::vector<Track> tracks = scanTracks(dir.path);
    REQUIRE(tracks.size() == 2);
    const auto made = exportForTuning(tracks, dir.path, "2026-12-25T190000", [](const Track& t) { return t.preset; });
    REQUIRE(valueOf(made));
    REQUIRE(valueOf(made)->size() == 1);
    const auto zip = valueOf(made)->front();
    CHECK(zip.filename().string() == "2026-12-25T190000-tuning-2026-12-25T140312.zip");
    // Half the rate in 16 bits: about 48 kB a second for the two files, plus the small text files.
    CHECK(std::filesystem::file_size(zip) < 110'000);
    if (std::system("command -v unzip >/dev/null 2>&1") == 0) {
        const std::string out = (dir.path / "out").string();
        CHECK(std::system(("unzip -q -o '" + zip.string() + "' -d '" + out + "'").c_str()) == 0);
        CHECK(std::filesystem::exists(dir.path / "out" / "manifest.json"));
        CHECK(std::filesystem::exists(dir.path / "out" / "2026-12-25T140312-rendered-Ogre.json"));
        const Result<MonoSound> back = readWav(dir.path / "out" / "2026-12-25T140312-raw.wav");
        REQUIRE(valueOf(back));
        CHECK(valueOf(back)->sampleRate == 24000);
    }
    // Nothing to export is an error, not an empty file.
    CHECK(errorOf(exportForTuning({}, dir.path, "x", {})));
}
