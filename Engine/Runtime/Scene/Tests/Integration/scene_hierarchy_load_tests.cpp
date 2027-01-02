// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#include "scene_serializer.h"
#include "ae_file_envelope.h"
#include "entity_manager.h"
#include "event_system.h"
#include "memory_manager.h"
#include "Support/test_scratch.h"
#include <chrono>
#include <iostream>
#include <gtest/gtest.h>

namespace AE::Scene {
TEST(SceneHierarchyLoadTest, SparseReverseChainAndCyclesBeforeMutation) {
    const auto file = AE::Tests::ScratchPath("hierarchy.ascene");
    for (int n : {1, 100, 300, 600}) {
        for (bool cycle : {false, true}) {
            Memory::MemoryManager memory;
            Events::EventSystem events;
            EntityManager entities{memory.GetDefaultAllocator(), events};
            std::string json = R"({"entities":[)";
            for (int i = n - 1; i >= 0; --i) {
                if (i != n - 1) json += ',';
                const int parent = i ? (i - 1) * 7 : (cycle ? (n - 1) * 7 : -1);
                json += R"({"localId":)" + std::to_string(i * 7) +
                    R"(,"components":{"HierarchyComponent":{"parentLocalId":)" + std::to_string(parent) + "}}}";
            }
            json += "]}";
            const auto* p = reinterpret_cast<const std::byte*>(json.data());
            ASSERT_TRUE(Asset::WriteAeFile(file, SceneAssetType::Scene, std::vector<std::byte>(p, p + json.size())));
            const auto start = std::chrono::steady_clock::now();
            const auto roots = SceneSerializer{}.Load(entities, file);
            const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            std::cout << "scene," << n << ',' << cycle << ',' << ms << std::endl;
            EXPECT_EQ(roots.size(), cycle ? 0U : 1U);
            EXPECT_EQ(entities.GetEntityCount(), cycle ? 0U : static_cast<unsigned>(n));
        }
    }
}
} // namespace AE::Scene
