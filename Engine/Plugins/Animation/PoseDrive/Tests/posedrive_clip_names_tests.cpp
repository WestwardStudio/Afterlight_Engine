// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_clip_names.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

TEST(ClipNamesTest, ReadsTheEntriesOfALibraryInOrder) {
    std::vector<ClipName> names;
    ASSERT_TRUE(ParseClipNames(R"({"schema":"ae-animation-library-v1","entries":[{"clip":7,"name":"Give"},{"clip":9,"name":"Take"}]})", names));
    ASSERT_EQ(names.size(), 2U);
    EXPECT_EQ(names[0].name, "Give");
    EXPECT_EQ(names[1].clip, 9U);
    EXPECT_EQ(ClipOfName(names, "Take"), 9U);
    EXPECT_EQ(ClipOfName(names, "Missing"), 0U);
}

TEST(ClipNamesTest, RefusesWhatIsNotAGoodLibraryAndLeavesTheOutputAlone) {
    std::vector<ClipName> names{ClipName{1U, "Keep"}};
    const auto refuses = [&](const std::string& payload) { return !ParseClipNames(payload, names); };
    EXPECT_TRUE(refuses(""));
    EXPECT_TRUE(refuses("nope"));
    EXPECT_TRUE(refuses(R"({"schema":"other","entries":[]})"));
    EXPECT_TRUE(refuses(R"({"schema":"ae-animation-library-v1","entries":{}})"));
    EXPECT_TRUE(refuses(R"({"schema":"ae-animation-library-v1","entries":[{"clip":0,"name":"A"}]})")) << "guid 0";
    EXPECT_TRUE(refuses(R"({"schema":"ae-animation-library-v1","entries":[{"clip":1,"name":"A"},{"clip":1,"name":"B"}]})")) << "guid twice";
    EXPECT_TRUE(refuses(R"({"schema":"ae-animation-library-v1","entries":[{"clip":1,"name":""}]})")) << "empty name";
    EXPECT_TRUE(refuses(R"({"schema":"ae-animation-library-v1","entries":[{"clip":1}]})")) << "no name";
    ASSERT_EQ(names.size(), 1U);
    EXPECT_EQ(names[0].name, "Keep");
}

TEST(ClipNamesTest, TheFirstEntryOfANameWins) {
    const std::vector<ClipName> names{ClipName{3U, "Same"}, ClipName{4U, "Same"}};
    EXPECT_EQ(ClipOfName(names, "Same"), 3U);
}

} // namespace
} // namespace AE::PoseDrive
