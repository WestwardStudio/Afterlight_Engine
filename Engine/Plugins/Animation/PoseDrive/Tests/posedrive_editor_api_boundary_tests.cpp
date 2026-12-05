// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include <filesystem>
#include <fstream>
#include <set>
#include <string>

#include <gtest/gtest.h>

namespace {

/// The editor module reaches PoseDrive's runtime through `posedrive_api.h` and nothing else of it (the data contract
/// the API includes, the schema, rides along). The runtime's other headers - the search database, the builder, the
/// index, the native library - are not the editor's to include.
TEST(PoseDriveApiBoundary, TheEditorIncludesOnlyTheApiOfTheRuntime) {
    const std::filesystem::path editor = std::filesystem::path(__FILE__).parent_path().parent_path() / "Modules" / "Editor";
    ASSERT_TRUE(std::filesystem::exists(editor)) << editor;
    const std::set<std::string> runtimeHeaders = [&] {
        std::set<std::string> names;
        for (const auto& entry : std::filesystem::directory_iterator(editor.parent_path() / "Runtime" / "Expose")) {
            names.insert(entry.path().filename().string());
        }
        return names;
    }();
    ASSERT_FALSE(runtimeHeaders.empty());
    const std::set<std::string> allowed{"posedrive_api.h", "posedrive_schema.h"};
    std::size_t checked = 0U;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(editor)) {
        const std::string extension = entry.path().extension().string();
        if (!entry.is_regular_file() || (extension != ".cpp" && extension != ".h")) {
            continue;
        }
        ++checked;
        std::ifstream in(entry.path());
        std::string line;
        while (std::getline(in, line)) {
            const std::size_t open = line.find("#include \"");
            if (open == std::string::npos) {
                continue;
            }
            const std::size_t start = open + 10U;
            const std::string name = line.substr(start, line.find('"', start) - start);
            if (runtimeHeaders.contains(name)) {
                EXPECT_TRUE(allowed.contains(name)) << entry.path().filename().string() << " includes the runtime's " << name;
            }
        }
    }
    EXPECT_GT(checked, 0U);
}

} // namespace
