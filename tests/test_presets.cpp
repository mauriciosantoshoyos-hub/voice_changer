// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/files.h"
#include "doctest.h"
#include "presets/preset.h"
#include "temp_dir.h"

#include <algorithm>

using namespace vc;

TEST_CASE("presets: the Factory Presets are 20 of each kind, all valid") {
    const PresetList list = loadPresets(VC_SOURCE_PRESET_DIR, {});
    CHECK(list.problems.empty());
    const auto count = [&](PresetGroup g) {
        return std::count_if(list.presets.begin(), list.presets.end(), [&](const Preset& p) { return p.group == g; });
    };
    for (const PresetGroup g : {PresetGroup::Male, PresetGroup::Female, PresetGroup::MaleMonster, PresetGroup::FemaleMonster,
                                PresetGroup::MaleRobot, PresetGroup::FemaleRobot}) {
        CAPTURE(groupName(g));
        CHECK(count(g) == 20);
    }
    for (const Preset& p : list.presets) {
        CAPTURE(p.name);
        CHECK(p.origin == PresetOrigin::Factory);
        CHECK(!p.description.empty());
        CHECK(p.voice == clampVoice(p.voice));
        const bool human = p.group == PresetGroup::Male || p.group == PresetGroup::Female;
        // People have no Effects; every robot and monster has at least one.
        CHECK(anyEffect(p.voice.fx) == !human);
        if (p.group == PresetGroup::MaleRobot || p.group == PresetGroup::FemaleRobot) CHECK(p.voice.fx.robot + p.voice.fx.vocoder > 0.f);
        if (!human) continue;
        // Believable people: male voices low with larger vocal tracts, female voices higher with smaller ones.
        if (p.group == PresetGroup::Male) {
            CHECK(p.voice.pitchHz <= 230.f);  // up to a countertenor
            CHECK(p.voice.formantScale <= 1.16f);
        } else {
            CHECK(p.voice.pitchHz >= 150.f);
            CHECK(p.voice.formantScale >= 1.04f);
        }
        // Tremor is what makes a voice sound old, so only the old voices have it.
        const bool old = p.name == "Grandfather" || p.name == "Older Man" || p.name == "Grandmother" || p.name == "Older Woman";
        CHECK((p.voice.tremor > 0.f) == old);
        if (old) CHECK(p.voice.rasp > 0.f);
    }
}

TEST_CASE("presets: groups and Effects survive being written and read") {
    Preset p;
    p.name = "Rusty";
    p.group = PresetGroup::MaleRobot;
    p.voice.fx.robot = 1.f;
    p.voice.fx.ringHz = 150.f;
    p.voice.fx.ringMix = 0.5f;
    p.voice.fx.crushBits = 6.f;
    const Result<Preset> back = parsePreset(dumpPreset(p), PresetOrigin::User);
    REQUIRE(valueOf(back));
    CHECK(valueOf(back)->group == PresetGroup::MaleRobot);
    CHECK(valueOf(back)->voice.fx == p.voice.fx);
    for (const PresetGroup g : kAllGroups) {
        p.group = g;
        CHECK(valueOf(parsePreset(dumpPreset(p), PresetOrigin::User))->group == g);
    }
    // A person's file has no Effect fields at all.
    Preset person;
    person.name = "Plain";
    CHECK(dumpPreset(person).find("ring_hz") == std::string::npos);
}

TEST_CASE("presets: a Preset survives being written and read") {
    Preset p;
    p.name = "Test Voice";
    p.group = PresetGroup::Female;
    p.description = "Für die Tests";
    p.voice.pitchHz = 201.5f;
    p.voice.formantScale = 1.16f;
    p.voice.breath = 0.25f;
    p.voice.airDb = -2.5f;
    const Result<Preset> back = parsePreset(dumpPreset(p), PresetOrigin::User);
    REQUIRE(valueOf(back));
    CHECK(*valueOf(back) == p);
}

TEST_CASE("presets: broken files are reported, not loaded") {
    CHECK(errorOf(parsePreset("not json", PresetOrigin::User))->kind == ErrorKind::Invalid);
    CHECK(errorOf(parsePreset("{\"pitch_hz\": 100}", PresetOrigin::User))->kind == ErrorKind::Invalid);
    const Result<Preset> wild = parsePreset("{\"name\": \"x\", \"pitch_hz\": 99999, \"breath\": \"lots\"}", PresetOrigin::User);
    REQUIRE(valueOf(wild));
    CHECK(valueOf(wild)->voice.pitchHz == kPitchRange.max);
    CHECK(valueOf(wild)->voice.breath == 0.f);
    CHECK(valueOf(wild)->group == PresetGroup::Other);
}

TEST_CASE("presets: saving, overriding and deleting User Presets") {
    test::TempDir factory, user;
    Preset f;
    f.name = "Shared";
    f.group = PresetGroup::Male;
    REQUIRE(writeTextFile(factory.path / "Shared.json", dumpPreset(f)));
    writeTextFile(factory.path / "broken.json", "{");

    Preset mine = f;
    mine.voice.pitchHz = 150.f;
    REQUIRE(valueOf(savePreset(user.path, mine)));
    PresetList list = loadPresets(factory.path, user.path);
    REQUIRE(list.presets.size() == 1);
    CHECK(list.presets[0].origin == PresetOrigin::User);
    CHECK(list.presets[0].voice.pitchHz == 150.f);
    CHECK(list.problems.size() == 1);

    REQUIRE(valueOf(deletePreset(user.path, "Shared")));
    list = loadPresets(factory.path, user.path);
    CHECK(list.presets[0].origin == PresetOrigin::Factory);
    CHECK(errorOf(deletePreset(user.path, "Shared"))->kind == ErrorKind::NotFound);

    Preset slashed;
    slashed.name = "A/B: test";
    const Result<std::filesystem::path> saved = savePreset(user.path, slashed);
    REQUIRE(valueOf(saved));
    CHECK(valueOf(saved)->filename() == "A_B_ test.json");
    CHECK(errorOf(savePreset(user.path, Preset{}))->kind == ErrorKind::Invalid);
}

TEST_CASE("presets: unique names count up") {
    std::vector<Preset> list(2);
    list[0].name = "Narrator";
    list[1].name = "Narrator 2";
    CHECK(uniqueName(list, "Narrator") == "Narrator 3");
    CHECK(uniqueName(list, "Fresh") == "Fresh");
    CHECK(uniqueName(list, "  ") == "My voice");
}

TEST_CASE("presets: missing folders give an empty list") {
    const PresetList list = loadPresets("/no/such/folder", {});
    CHECK(list.presets.empty());
    CHECK(list.problems.empty());
}
