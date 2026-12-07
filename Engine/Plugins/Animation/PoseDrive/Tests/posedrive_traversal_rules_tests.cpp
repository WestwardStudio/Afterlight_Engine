// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_traversal_rules.h"

#include <cmath>
#include <limits>
#include <map>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

TraversalCondition Between(const std::string& name, const double min, const double max) {
    TraversalCondition condition;
    condition.name = name;
    condition.hasMin = true;
    condition.min = min;
    condition.hasMax = true;
    condition.max = max;
    return condition;
}

TraversalCondition AtLeast(const std::string& name, const double min) {
    TraversalCondition condition;
    condition.name = name;
    condition.hasMin = true;
    condition.min = min;
    return condition;
}

TraversalCondition AtMost(const std::string& name, const double max) {
    TraversalCondition condition;
    condition.name = name;
    condition.hasMax = true;
    condition.max = max;
    return condition;
}

/// Three ways past a wall, written as data: none of the words is known to the code.
TraversalRules Sample() {
    TraversalRules set;
    set.id = "parkour";
    set.rules = {
        TraversalRule{"hop", {Between("obstacle.height", 0.1, 0.5), AtLeast("obstacle.landingSpace", 0.5)}, {"hop"}},
        TraversalRule{"vault", {Between("obstacle.height", 0.5, 1.4), AtMost("obstacle.depth", 1.0), AtLeast("obstacle.landingSpace", 1.0)}, {"vault", "leap"}},
        TraversalRule{"mantle", {Between("obstacle.height", 1.0, 2.5), AtLeast("obstacle.clearanceAbove", 0.8)}, {"mantle"}},
        TraversalRule{"jump-gap", {Between("gap.width", 0.5, 3.0), AtLeast("gap.present", 1.0)}, {"jump"}},
    };
    return set;
}

TraversalNumberFn Numbers(std::map<std::string, double> values) {
    return [values = std::move(values)](const std::string& name, double& out) {
        const auto found = values.find(name);
        if (found == values.end()) {
            return false;
        }
        out = found->second;
        return true;
    };
}

TEST(PoseDriveTraversalRules, TheSampleIsValidAndSurvivesTheJsonRoundTrip) {
    const TraversalRules set = Sample();
    EXPECT_EQ(ValidateTraversalRules(set), "");
    TraversalRules read;
    const TraversalResult result = ParseTraversalRules(WriteTraversalRulesJson(set), read);
    ASSERT_TRUE(result.IsValid()) << result.field << ": " << result.message;
    EXPECT_EQ(read, set);
    EXPECT_EQ(read.rules[0].conditions[1].hasMax, false);
    EXPECT_EQ(read.rules[1].conditions[1].hasMin, false);
}

TEST(PoseDriveTraversalRules, EveryRuleThatFitsIsReportedWithItsMargin) {
    const TraversalRules set = Sample();
    // 0.5 m high with room behind: the hop (at its top limit), the vault (at its bottom limit) fit.
    const TraversalMatches both = EvaluateTraversalRules(set, Numbers({{"obstacle.height", 0.5}, {"obstacle.depth", 0.4}, {"obstacle.landingSpace", 2.0},
                                                                       {"obstacle.clearanceAbove", 3.0}, {"gap.width", 0.0}, {"gap.present", 0.0}}));
    ASSERT_EQ(both.matches.size(), 2U);
    EXPECT_EQ(both.matches[0].id, "hop");
    EXPECT_DOUBLE_EQ(both.matches[0].margin, 0.0);
    EXPECT_EQ(both.matches[1].id, "vault");
    EXPECT_DOUBLE_EQ(both.matches[1].margin, 0.0) << "on the lower limit of the height";

    const TraversalMatches vault = EvaluateTraversalRules(set, Numbers({{"obstacle.height", 0.95}, {"obstacle.depth", 0.4}, {"obstacle.landingSpace", 2.0},
                                                                        {"obstacle.clearanceAbove", 0.1}, {"gap.width", 0.0}, {"gap.present", 0.0}}));
    ASSERT_EQ(vault.matches.size(), 1U);
    EXPECT_EQ(vault.matches[0].id, "vault");
    EXPECT_NEAR(vault.matches[0].margin, 0.45, 1.0e-9) << "the height is 0.45 above its lower limit; the others are further in";
}

TEST(PoseDriveTraversalRules, ADeeperSituationHasABiggerMargin) {
    const TraversalRules set = Sample();
    const auto margin = [&](const double height) {
        const TraversalMatches matches = EvaluateTraversalRules(set, Numbers({{"obstacle.height", height}, {"obstacle.depth", 0.2}, {"obstacle.landingSpace", 5.0},
                                                                              {"obstacle.clearanceAbove", 3.0}, {"gap.width", 0.0}, {"gap.present", 0.0}}));
        for (const TraversalMatch& match : matches.matches) {
            if (match.id == "vault") {
                return match.margin;
            }
        }
        return -1.0;
    };
    EXPECT_GT(margin(0.95), margin(0.6));
    EXPECT_GT(margin(0.95), margin(1.3));
    EXPECT_EQ(margin(1.6), -1.0);
}

TEST(PoseDriveTraversalRules, AMissingNumberKeepsItsRuleOutAndIsNamedOnce) {
    const TraversalRules set = Sample();
    const TraversalMatches matches = EvaluateTraversalRules(set, Numbers({{"obstacle.height", 0.95}, {"obstacle.depth", 0.4}}));
    EXPECT_TRUE(matches.matches.empty());
    ASSERT_FALSE(matches.missingNumbers.empty());
    int landing = 0;
    for (const std::string& name : matches.missingNumbers) {
        landing += name == "obstacle.landingSpace" ? 1 : 0;
    }
    EXPECT_EQ(landing, 1) << "named once although two rules read it";
    EXPECT_TRUE(EvaluateTraversalRules(set, TraversalNumberFn{}).matches.empty());
}

TEST(PoseDriveTraversalRules, ANumberThatIsNotFiniteNeverFits) {
    const TraversalRules set = Sample();
    const TraversalMatches matches = EvaluateTraversalRules(
        set, Numbers({{"obstacle.height", std::nan("")}, {"obstacle.depth", 0.4}, {"obstacle.landingSpace", 2.0}, {"obstacle.clearanceAbove", 3.0},
                      {"gap.width", 0.0}, {"gap.present", 0.0}}));
    EXPECT_TRUE(matches.matches.empty());
}

TEST(PoseDriveTraversalRules, AGraphNumberCanBeUsedLikeAShapeNumber) {
    TraversalRules set;
    set.id = "mixed";
    set.rules = {TraversalRule{"slide", {Between("speed", 3.0, 8.0), Between("env.headClearance", 0.0, 1.0)}, {"slide"}}};
    EXPECT_EQ(ValidateTraversalRules(set), "");
    EXPECT_EQ(EvaluateTraversalRules(set, Numbers({{"speed", 5.0}, {"env.headClearance", 0.7}})).matches.size(), 1U);
    EXPECT_EQ(EvaluateTraversalRules(set, Numbers({{"speed", 5.0}, {"env.headClearance", 1.7}})).matches.size(), 0U);
}

TEST(PoseDriveTraversalRules, WhatCannotWorkIsRefusedWithTheRuleNamed) {
    const auto problem = [](const std::function<void(TraversalRules&)>& change) {
        TraversalRules set = Sample();
        change(set);
        return ValidateTraversalRules(set);
    };
    EXPECT_NE(problem([](TraversalRules& s) { s.id = "has space"; }).find("id"), std::string::npos);
    EXPECT_NE(problem([](TraversalRules& s) { s.rules.clear(); }).find("rules"), std::string::npos);
    EXPECT_NE(problem([](TraversalRules& s) { s.rules[1].id = "hop"; }).find("used twice"), std::string::npos);
    EXPECT_NE(problem([](TraversalRules& s) { s.rules[1].conditions.clear(); }).find("fit everywhere"), std::string::npos);
    EXPECT_NE(problem([](TraversalRules& s) { s.rules[1].tags.clear(); }).find("tag"), std::string::npos);
    EXPECT_NE(problem([](TraversalRules& s) { s.rules[1].tags = {"vault", "vault"}; }).find("twice"), std::string::npos);
    EXPECT_NE(problem([](TraversalRules& s) { s.rules[1].conditions[0].hasMin = s.rules[1].conditions[0].hasMax = false; }).find("min, a max"), std::string::npos);
    EXPECT_NE(problem([](TraversalRules& s) { s.rules[1].conditions[0].min = 5.0; }).find("min is above max"), std::string::npos);
    EXPECT_NE(problem([](TraversalRules& s) { s.rules[1].conditions[0].name = "obstacle.colour"; }).find("not a shape number"), std::string::npos);
    EXPECT_NE(problem([](TraversalRules& s) { s.rules[1].conditions[0].name = "gap.wideness"; }).find("not a shape number"), std::string::npos);
    EXPECT_NE(problem([](TraversalRules& s) { s.rules[1].conditions[0].name = "env.mood"; }).find("not an environment number"), std::string::npos);
    EXPECT_NE(problem([](TraversalRules& s) { s.rules[1].conditions[0].max = std::nan(""); }).find("finite"), std::string::npos);
    EXPECT_NE(problem([](TraversalRules& s) { s.rules[1].conditions.push_back(AtLeast("obstacle.height", 3.0)); }).find("can never fit"), std::string::npos);
    EXPECT_EQ(problem([](TraversalRules& s) { s.rules[1].conditions.push_back(AtMost("obstacle.height", 1.2)); }), "")
        << "two conditions on one name that overlap are fine";
}

TEST(PoseDriveTraversalRules, TheFileFormatNamesWhatIsWrongAndWhere) {
    TraversalRules out;
    const auto parse = [&out](const std::string& text) { return ParseTraversalRules(text, out); };
    EXPECT_EQ(parse("not json").code, TraversalCode::ParseError);
    EXPECT_EQ(parse("[]").code, TraversalCode::WrongType);
    EXPECT_EQ(parse(R"({"schemaVersion":2,"id":"x","rules":[]})").code, TraversalCode::OutOfRange);
    EXPECT_EQ(parse(R"({"schemaVersion":1,"id":"x"})").code, TraversalCode::MissingField);
    EXPECT_EQ(parse(R"({"schemaVersion":1,"id":"x","rules":[],"extra":1})").code, TraversalCode::UnknownField);
    const std::string rule = R"({"schemaVersion":1,"id":"x","rules":[{"id":"a","tags":["t"],"conditions":[{"name":"obstacle.height","min":0.5)";
    EXPECT_EQ(parse(rule + R"(,"colour":1}]}]})").code, TraversalCode::UnknownField);
    EXPECT_EQ(parse(R"({"schemaVersion":1,"id":"x","rules":[{"id":"a","tags":["t"],"conditions":[{"name":"obstacle.height"}]}]})").code, TraversalCode::Invalid)
        << "a condition with neither end";
    EXPECT_EQ(parse(R"({"schemaVersion":1,"id":"x","rules":[{"id":"a","tags":[3],"conditions":[]}]})").code, TraversalCode::WrongType);
    const TraversalResult fine = parse(rule + "}]}]}");
    ASSERT_TRUE(fine.IsValid()) << fine.message;
    EXPECT_TRUE(out.rules[0].conditions[0].hasMin);
    EXPECT_FALSE(out.rules[0].conditions[0].hasMax);
    EXPECT_EQ(parse(std::string(kMaximumTraversalFileBytes + 1U, ' ')).code, TraversalCode::FileTooLarge);
}

TEST(PoseDriveTraversalRules, ARuleNoPoseCanServeIsReportedAgainstTheDatabaseTags) {
    const TraversalRules set = Sample();
    const std::vector<std::string> tags{"vault", "mantle", "jump"};
    const std::vector<std::string> problems = CheckTraversalTags(set, tags);
    bool hop = false;
    bool leap = false;
    for (const std::string& line : problems) {
        hop = hop || (line.find("\"hop\"") != std::string::npos && line.find("no clip can serve") != std::string::npos);
        leap = leap || (line.find("\"vault\"") != std::string::npos && line.find("\"leap\"") != std::string::npos);
    }
    EXPECT_TRUE(hop) << "none of hop's tags exists";
    EXPECT_TRUE(leap) << "vault is served by one tag, but the other tag is named";
    EXPECT_TRUE(CheckTraversalTags(set, std::vector<std::string>{"hop", "vault", "leap", "mantle", "jump"}).empty());
}

TEST(PoseDriveTraversalRules, ARuleThatRepeatsAnEarlierOneIsFound) {
    TraversalRules set = Sample();
    EXPECT_TRUE(FindRepeatedRules(set).empty());
    TraversalRule copy = set.rules[1];
    copy.id = "vault-again";
    copy.conditions = {copy.conditions[2], copy.conditions[0], copy.conditions[1]};   // the same conditions in another order
    set.rules.push_back(copy);
    ASSERT_EQ(FindRepeatedRules(set).size(), 1U);
    EXPECT_EQ(FindRepeatedRules(set)[0], 4U);
}

} // namespace
} // namespace AE::PoseDrive
