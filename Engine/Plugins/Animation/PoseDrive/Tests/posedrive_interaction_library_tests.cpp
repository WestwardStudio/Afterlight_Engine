// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_interaction_library.h"

#include <string>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

InteractionSet MakeSet(const std::string& id, const std::string& clip = "ca") {
    InteractionSet set;
    set.id = id;
    set.roles = {InteractionRole{"a", clip, PlanarPose{}, {}}, InteractionRole{"b", "cb", PlanarPose{}, {}}};
    return set;
}

TEST(InteractionLibraryTest, ASetIsFoundByItsId) {
    InteractionLibrary library;
    EXPECT_EQ(library.Count(), 0U);
    EXPECT_EQ(library.Find("greeting"), nullptr);
    ASSERT_EQ(library.Set(MakeSet("greeting")), "");
    ASSERT_NE(library.Find("greeting"), nullptr);
    EXPECT_EQ(library.Find("greeting")->roles.size(), 2U);
    EXPECT_EQ(library.Count(), 1U);
}

TEST(InteractionLibraryTest, ASetThatCannotBeUsedIsRefusedAndNothingChanges) {
    InteractionLibrary library;
    ASSERT_EQ(library.Set(MakeSet("greeting")), "");
    InteractionSet bad = MakeSet("greeting", "other");
    bad.roles.pop_back();
    EXPECT_NE(library.Set(bad), "");
    EXPECT_EQ(library.Find("greeting")->roles[0].clip, "ca") << "the good set stays";
    EXPECT_EQ(library.Count(), 1U);
}

TEST(InteractionLibraryTest, AReplacementDoesNotDisturbWhoHoldsTheOldOne) {
    InteractionLibrary library;
    ASSERT_EQ(library.Set(MakeSet("greeting", "old")), "");
    const auto held = library.Find("greeting");
    ASSERT_EQ(library.Set(MakeSet("greeting", "new")), "");
    EXPECT_EQ(held->roles[0].clip, "old");
    EXPECT_EQ(library.Find("greeting")->roles[0].clip, "new");
    EXPECT_EQ(library.Count(), 1U);
}

TEST(InteractionLibraryTest, RemovingSaysWhetherThereWasOneAndAllIsOrderedById) {
    InteractionLibrary library;
    ASSERT_EQ(library.Set(MakeSet("carry")), "");
    ASSERT_EQ(library.Set(MakeSet("aid")), "");
    ASSERT_EQ(library.Set(MakeSet("hug")), "");
    const auto all = library.All();
    ASSERT_EQ(all.size(), 3U);
    EXPECT_EQ(all[0]->id, "aid");
    EXPECT_EQ(all[1]->id, "carry");
    EXPECT_EQ(all[2]->id, "hug");
    EXPECT_TRUE(library.Remove("carry"));
    EXPECT_FALSE(library.Remove("carry"));
    EXPECT_EQ(library.Count(), 2U);
}

} // namespace
} // namespace AE::PoseDrive
