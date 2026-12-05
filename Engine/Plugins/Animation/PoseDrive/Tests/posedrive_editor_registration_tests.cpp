// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "editor_asset_type_extension.h"
#include "plugin_manager.h"
#include "posedrive_editor.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

namespace AE::PoseDrive {
namespace {

class PoseDriveEditorRegistrationTest : public ::testing::Test {
protected:
    void SetUp() override {
        root = std::filesystem::temp_directory_path() / "ae_posedrive_editor_registration";
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / "PoseDrive");
        std::ofstream(root / "PoseDrive" / "plugin.json")
            << R"({"id":"ae.posedrive","displayName":"PoseDrive","version":"0.1.0","category":"Animation"})";
        manager.Discover(root, "engine", "linux");
    }
    void TearDown() override {
        (void)UnregisterPoseDriveEditor();
        std::filesystem::remove_all(root);
    }
    [[nodiscard]] static bool InAddMenu() {
        return Editor::EditorAssetTypes().Find(std::string(kPoseDatabaseExtension)).extension == kPoseDatabaseExtension;
    }

    std::filesystem::path root;
    Plugins::PluginManager manager;
};

TEST_F(PoseDriveEditorRegistrationTest, AddsNothingWithoutAPluginManager) {
    EXPECT_FALSE(IsPoseDriveEnabled(nullptr));
    EXPECT_FALSE(RegisterPoseDriveEditor(nullptr));
    EXPECT_FALSE(InAddMenu());
}

TEST_F(PoseDriveEditorRegistrationTest, AddsNothingWhileThePluginIsSwitchedOff) {
    ASSERT_TRUE(manager.SetEnabled("ae.posedrive", false));
    EXPECT_FALSE(IsPoseDriveEnabled(&manager));
    EXPECT_FALSE(RegisterPoseDriveEditor(&manager));
    EXPECT_FALSE(InAddMenu());
}

TEST_F(PoseDriveEditorRegistrationTest, SwitchedOnPluginAddsThePoseDatabaseUnderAnimation) {
    ASSERT_TRUE(IsPoseDriveEnabled(&manager));
    ASSERT_TRUE(RegisterPoseDriveEditor(&manager));
    ASSERT_TRUE(InAddMenu());
    const Editor::EditorAssetTypeExtension type = Editor::EditorAssetTypes().Find(std::string(kPoseDatabaseExtension));
    EXPECT_EQ(type.label, "Pose Database");
    EXPECT_EQ(type.addGroup, "Animation");
    EXPECT_FALSE(RegisterPoseDriveEditor(&manager)) << "a second registration is refused";
}

TEST_F(PoseDriveEditorRegistrationTest, CreateWritesAValidDatabaseAndUnregisterRemovesTheEntry) {
    ASSERT_TRUE(RegisterPoseDriveEditor(&manager));
    const std::filesystem::path file = root / "Locomotion.aeposedb";
    ASSERT_TRUE(Editor::EditorAssetTypes().Find(std::string(kPoseDatabaseExtension)).create(file));
    EXPECT_TRUE(std::filesystem::exists(file));
    EXPECT_EQ(Editor::EditorAssetTypes().WindowHosts().size(), 1U);

    EXPECT_TRUE(UnregisterPoseDriveEditor());
    EXPECT_FALSE(InAddMenu());
    EXPECT_TRUE(Editor::EditorAssetTypes().WindowHosts().empty());
    EXPECT_FALSE(UnregisterPoseDriveEditor());
}

} // namespace
} // namespace AE::PoseDrive
