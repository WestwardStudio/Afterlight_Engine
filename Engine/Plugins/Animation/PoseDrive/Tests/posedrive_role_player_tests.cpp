// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_role_player.h"

#include <cmath>
#include <map>
#include <memory>
#include <string>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

constexpr ClipGuid kTakeClip = 42U;

std::unique_ptr<InteractionLibrary> MakeLibrary() {
    InteractionSet set;
    set.id = "greeting";
    set.roles = {InteractionRole{"giver", "give", PlanarPose{}, {}}, InteractionRole{"taker", "take", PlanarPose{}, {}}};
    auto library = std::make_unique<InteractionLibrary>();
    EXPECT_EQ(library->Set(set), "");
    return library;
}

ClipGuid ClipOf(const std::string& id) {
    if (id == "give") {
        return 41U;
    }
    return id == "take" ? kTakeClip : 0U;
}

RoleSettings MakeSettings() {
    RoleSettings settings;
    settings.set = "greeting";
    settings.role = "taker";
    return settings;
}

struct Numbers final {
    std::map<std::string, double> values;
    RoleInput Input(const bool playing = false, const ClipGuid clip = 0U, const double time = 0.0) const {
        RoleInput input;
        input.playing = playing;
        input.playingClip = clip;
        input.playingTimeSeconds = time;
        input.numberParameter = [this](const std::string& name, double& value) {
            const auto found = values.find(name);
            if (found == values.end()) {
                return false;
            }
            value = found->second;
            return true;
        };
        return input;
    }
};

TEST(RolePlayerTest, ValidationNamesWhatCannotWork) {
    const std::unique_ptr<InteractionLibrary> holder = MakeLibrary();
    const InteractionLibrary& library = *holder;
    EXPECT_EQ(ValidateRoleSettings(MakeSettings(), library, ClipOf), "");
    const auto problem = [&](const auto& change) {
        RoleSettings settings = MakeSettings();
        change(settings);
        return ValidateRoleSettings(settings, library, ClipOf);
    };
    EXPECT_NE(problem([](RoleSettings& s) { s.set.clear(); }).find("no interaction set"), std::string::npos);
    EXPECT_NE(problem([](RoleSettings& s) { s.set = "other"; }).find("not in the project"), std::string::npos);
    EXPECT_NE(problem([](RoleSettings& s) { s.role = "bystander"; }).find("no role"), std::string::npos);
    EXPECT_NE(problem([](RoleSettings& s) { s.parameters.clear(); }).find("number names"), std::string::npos);
    EXPECT_NE(problem([](RoleSettings& s) { s.parameters = "bad\nname"; }).find("number names"), std::string::npos);
    EXPECT_NE(problem([](RoleSettings& s) { s.driftSeconds = 0.0F; }).find("drift"), std::string::npos);
    EXPECT_NE(problem([](RoleSettings& s) { s.fadeSeconds = -1.0F; }).find("fade"), std::string::npos);
    EXPECT_NE(ValidateRoleSettings(MakeSettings(), library, [](const std::string&) { return ClipGuid{0U}; }).find("not in the animation library"),
              std::string::npos);
    EXPECT_NE(ValidateRoleSettings(MakeSettings(), library, ClipByName{}).find("not in the animation library"), std::string::npos);
}

TEST(RolePlayerTest, WaitsWhileThePairIsOffOrTheNumbersAreMissing) {
    RolePlayer player(MakeSettings(), kTakeClip);
    Numbers numbers;
    EXPECT_FALSE(player.Step(numbers.Input()).has_value());
    EXPECT_NE(player.Explain().find("no number interaction.active"), std::string::npos) << player.Explain();
    numbers.values["interaction.active"] = 0.0;
    EXPECT_FALSE(player.Step(numbers.Input()).has_value());
    EXPECT_NE(player.Explain().find("not on"), std::string::npos) << player.Explain();
    numbers.values["interaction.active"] = std::nan("");
    EXPECT_FALSE(player.Step(numbers.Input()).has_value()) << "a number that is not finite is the same as none";
}

TEST(RolePlayerTest, StartsTheClipWhereTheGameSaysAndKeepsItInStep) {
    RolePlayer player(MakeSettings(), kTakeClip);
    Numbers numbers;
    numbers.values = {{"interaction.active", 1.0}, {"interaction.time", 0.8}};
    const std::optional<Playback> started = player.Step(numbers.Input());
    ASSERT_TRUE(started.has_value());
    EXPECT_EQ(started->clip, kTakeClip);
    EXPECT_DOUBLE_EQ(started->timeSeconds, 0.8);
    EXPECT_FLOAT_EQ(started->speed, 1.0F);
    EXPECT_FLOAT_EQ(started->fadeSeconds, 0.15F);
    EXPECT_FALSE(started->loop);
    EXPECT_FALSE(player.Step(numbers.Input(true, kTakeClip, 0.85)).has_value()) << "within the drift";
    EXPECT_NE(player.Explain().find("in step"), std::string::npos);
}

TEST(RolePlayerTest, PutsADriftedClipBackWithoutBlending) {
    RolePlayer player(MakeSettings(), kTakeClip);
    Numbers numbers;
    numbers.values = {{"interaction.active", 1.0}, {"interaction.time", 1.0}};
    const std::optional<Playback> back = player.Step(numbers.Input(true, kTakeClip, 0.5));
    ASSERT_TRUE(back.has_value());
    EXPECT_DOUBLE_EQ(back->timeSeconds, 1.0);
    EXPECT_FLOAT_EQ(back->fadeSeconds, 0.0F);
    EXPECT_NE(player.Explain().find("drifted"), std::string::npos);
}

TEST(RolePlayerTest, SwitchesToTheRoleClipWhenSomethingElseIsPlaying) {
    RolePlayer player(MakeSettings(), kTakeClip);
    Numbers numbers;
    numbers.values = {{"interaction.active", 1.0}, {"interaction.time", 0.0}};
    const std::optional<Playback> started = player.Step(numbers.Input(true, 7U, 3.0));
    ASSERT_TRUE(started.has_value());
    EXPECT_EQ(started->clip, kTakeClip);
    EXPECT_GT(started->fadeSeconds, 0.0F);
}

TEST(RolePlayerTest, FollowsTheRateAndClampsIt) {
    RolePlayer player(MakeSettings(), kTakeClip);
    Numbers numbers;
    numbers.values = {{"interaction.active", 1.0}, {"interaction.time", 0.5}, {"interaction.rate", 1.1}};
    const std::optional<Playback> started = player.Step(numbers.Input());
    ASSERT_TRUE(started.has_value());
    EXPECT_FLOAT_EQ(started->speed, 1.1F);
    EXPECT_FALSE(player.Step(numbers.Input(true, kTakeClip, 0.5)).has_value());
    numbers.values["interaction.rate"] = 0.9;
    const std::optional<Playback> slower = player.Step(numbers.Input(true, kTakeClip, 0.5));
    ASSERT_TRUE(slower.has_value());
    EXPECT_FLOAT_EQ(slower->speed, 0.9F);
    EXPECT_DOUBLE_EQ(slower->timeSeconds, 0.5) << "a rate change carries on from where the clip is";
    numbers.values["interaction.rate"] = 100.0;
    const std::optional<Playback> clamped = player.Step(numbers.Input(true, kTakeClip, 0.5));
    ASSERT_TRUE(clamped.has_value());
    EXPECT_FLOAT_EQ(clamped->speed, 4.0F);
}

TEST(RolePlayerTest, WithoutATimeTheClipStartsAtZeroAndIsNotCorrected) {
    RolePlayer player(MakeSettings(), kTakeClip);
    Numbers numbers;
    numbers.values = {{"interaction.active", 1.0}};
    const std::optional<Playback> started = player.Step(numbers.Input());
    ASSERT_TRUE(started.has_value());
    EXPECT_DOUBLE_EQ(started->timeSeconds, 0.0);
    EXPECT_FALSE(player.Step(numbers.Input(true, kTakeClip, 5.0)).has_value());
}

TEST(RolePlayerTest, TheParameterNamesFollowTheSetting) {
    RoleSettings settings = MakeSettings();
    settings.parameters = "hand";
    RolePlayer player(settings, kTakeClip);
    Numbers numbers;
    numbers.values = {{"interaction.active", 1.0}};
    EXPECT_FALSE(player.Step(numbers.Input()).has_value());
    numbers.values = {{"hand.active", 1.0}, {"hand.time", 2.0}};
    const std::optional<Playback> started = player.Step(numbers.Input());
    ASSERT_TRUE(started.has_value());
    EXPECT_DOUBLE_EQ(started->timeSeconds, 2.0);
}

} // namespace
} // namespace AE::PoseDrive
