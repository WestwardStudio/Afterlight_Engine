// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "project_file_index.h"

#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include <gtest/gtest.h>

#include "asset_database.h"
#include "ae_file_envelope.h"
#include <chrono>

namespace AE::Asset::Tests {
namespace {

void WriteFixtureFile(const std::filesystem::path& path, const std::string_view contents) {
    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path());
    }
    std::ofstream file(path, std::ios::binary);
    ASSERT_TRUE(file.is_open());
    file << contents;
    ASSERT_TRUE(file.good());
}

[[nodiscard]] std::vector<std::string> SnapshotPaths(const ProjectFileSnapshot& snapshot) {
    std::vector<std::string> paths;
    paths.reserve(snapshot.entries.size());
    for (const ProjectFileEntry& entry : snapshot.entries) {
        paths.push_back(entry.relativePath.generic_string());
    }
    return paths;
}

TEST(ProjectFileIndexTest, Refresh_MissingRootPublishesValidEmptySnapshot) {
    const std::filesystem::path root = "ae_project_file_index_tests_missing";
    std::filesystem::remove_all(root);

    AssetDatabase assetDatabase;
    ProjectFileIndex index(root);

    ASSERT_TRUE(index.Refresh(assetDatabase));
    const ProjectFileSnapshot snapshot = index.GetSnapshot();
    EXPECT_EQ(snapshot.contentRoot, root.lexically_normal());
    EXPECT_FALSE(snapshot.contentRootExists);
    EXPECT_TRUE(snapshot.entries.empty());
    EXPECT_EQ(snapshot.refreshGeneration, 1U);
}

TEST(ProjectFileIndexTest, GetSnapshot_UsesCachedTreeUntilExplicitRefresh) {
    const std::filesystem::path root = "ae_project_file_index_tests_cached";
    std::filesystem::remove_all(root);
    WriteFixtureFile(root / "first.txt", "first");

    AssetDatabase assetDatabase;
    ProjectFileIndex index(root);
    ASSERT_TRUE(index.Refresh(assetDatabase));
    const ProjectFileSnapshot firstSnapshot = index.GetSnapshot();
    ASSERT_EQ(SnapshotPaths(firstSnapshot), std::vector<std::string>({"first.txt"}));

    WriteFixtureFile(root / "second.txt", "second");
    const ProjectFileSnapshot cachedSnapshot = index.GetSnapshot();
    EXPECT_EQ(cachedSnapshot.refreshGeneration, firstSnapshot.refreshGeneration);
    EXPECT_EQ(SnapshotPaths(cachedSnapshot), SnapshotPaths(firstSnapshot));

    ASSERT_TRUE(index.Refresh(assetDatabase));
    const ProjectFileSnapshot refreshedSnapshot = index.GetSnapshot();
    EXPECT_EQ(refreshedSnapshot.refreshGeneration, firstSnapshot.refreshGeneration + 1U);
    EXPECT_EQ(SnapshotPaths(refreshedSnapshot), std::vector<std::string>({"first.txt", "second.txt"}));

    std::filesystem::remove_all(root);
}

TEST(ProjectFileIndexTest, RefreshCachesTypedEntityChoicesAndReclassifiesChangedHeaders) {
    const std::filesystem::path root = "ae_project_file_index_tests_entities";
    std::filesystem::remove_all(root);
    ASSERT_TRUE(std::filesystem::create_directories(root));
    ASSERT_TRUE(WriteAeFile(root / "New.aentity", AssetKind::Prefab, {}));
    ASSERT_TRUE(WriteAeFile(root / "Old.asset", AssetKind::Prefab, {}));
    ASSERT_TRUE(WriteAeFile(root / "Texture.asset", AssetKind::Texture, {}));
    ASSERT_TRUE(WriteAeFile(root / "Fake.aentity", AssetKind::Scene, {}));

    AssetDatabase db;
    ProjectFileIndex index(root);
    const auto entityFiles = [&index] {
        std::vector<std::string> result;
        for (const ProjectFileEntry& entry : index.GetSnapshot().entries) {
            if (entry.entityPrefab) result.push_back(entry.relativePath.generic_string());
        }
        return result;
    };
    ASSERT_TRUE(index.Refresh(db));
    EXPECT_EQ(entityFiles(), (std::vector<std::string>{"New.aentity", "Old.asset"}));
    ASSERT_TRUE(index.Refresh(db));
    EXPECT_EQ(entityFiles(), (std::vector<std::string>{"New.aentity", "Old.asset"}));

    const auto previous = std::filesystem::last_write_time(root / "Old.asset");
    ASSERT_TRUE(WriteAeFile(root / "Old.asset", AssetKind::Texture, {}));
    std::filesystem::last_write_time(root / "Old.asset", previous + std::chrono::seconds(2));
    EXPECT_EQ(entityFiles(), (std::vector<std::string>{"New.aentity", "Old.asset"}))
        << "opening the Add menu uses the published metadata, not disk";
    ASSERT_TRUE(index.Refresh(db));
    EXPECT_EQ(entityFiles(), (std::vector<std::string>{"New.aentity"}));
    std::filesystem::remove_all(root);
}

TEST(ProjectFileIndexTest, RefreshListsOnlyCookableSavedLevelsWithoutRequiringRegistration) {
    const std::filesystem::path root = "ae_project_file_index_tests_levels";
    std::filesystem::remove_all(root);
    ASSERT_TRUE(std::filesystem::create_directories(root / "Chapter"));
    ASSERT_TRUE(WriteAeFile(root / "Menu.asset", AssetKind::Scene, {}));
    ASSERT_TRUE(WriteAeFile(root / "Chapter" / "Map01.asset", AssetKind::Scene, {}));
    ASSERT_TRUE(WriteAeFile(root / "Texture.asset", AssetKind::Texture, {}));
    ASSERT_TRUE(WriteAeFile(root / "WrongExtension.aentity", AssetKind::Scene, {}));
    WriteFixtureFile(root / "Broken.asset", "not an AE file");

    AssetDatabase db;
    ProjectFileIndex index(root);
    const auto levelFiles = [&index] {
        std::vector<std::string> result;
        for (const auto& entry : index.GetSnapshot().entries) {
            if (entry.sceneLevel) result.push_back(entry.relativePath.generic_string());
        }
        return result;
    };
    const std::vector<std::string> expected{"Chapter/Map01.asset", "Menu.asset"};
    ASSERT_TRUE(index.Refresh(db));
    EXPECT_EQ(levelFiles(), expected);
    ASSERT_TRUE(index.Refresh(db));
    EXPECT_EQ(levelFiles(), expected);

    const auto previous = std::filesystem::last_write_time(root / "Menu.asset");
    ASSERT_TRUE(WriteAeFile(root / "Menu.asset", AssetKind::Material, {}));
    std::filesystem::last_write_time(root / "Menu.asset", previous + std::chrono::seconds(2));
    EXPECT_EQ(levelFiles(), expected);
    ASSERT_TRUE(index.Refresh(db));
    EXPECT_EQ(levelFiles(), (std::vector<std::string>{"Chapter/Map01.asset"}));
    std::filesystem::remove_all(root);
}

TEST(ProjectFileIndexTest, Refresh_NormalizesRelativeTrailingSeparatorBeforeRootBoundaryComparison) {
    const std::filesystem::path root = "ae_project_file_index_tests_trailing_separator";
    const std::filesystem::path configuredRoot = root.generic_string() + "/";
    std::filesystem::remove_all(root);
    WriteFixtureFile(root / "nested" / "asset.txt", "asset");

    AssetDatabase assetDatabase;
    ProjectFileIndex index(configuredRoot);

    ASSERT_TRUE(index.Refresh(assetDatabase));
    const ProjectFileSnapshot snapshot = index.GetSnapshot();
    EXPECT_EQ(snapshot.contentRoot, root);
    EXPECT_TRUE(snapshot.contentRootExists);
    EXPECT_EQ(SnapshotPaths(snapshot), std::vector<std::string>({"nested", "nested/asset.txt"}));

    std::filesystem::remove_all(root);
}

TEST(ProjectFileIndexTest, Refresh_BuildsDeterministicFoldersFirstTreeAndCorrelatesInRootRecords) {
    const std::filesystem::path root = "ae_project_file_index_tests_tree";
    const std::filesystem::path outside = "ae_project_file_index_tests_outside.txt";
    std::filesystem::remove_all(root);
    std::filesystem::remove(outside);
    WriteFixtureFile(root / "BFolder" / "other.txt", "other");
    WriteFixtureFile(root / "aFolder" / "registered.txt", "registered");
    WriteFixtureFile(root / "root.txt", "root");
    WriteFixtureFile(outside, "outside");

    AssetDatabase assetDatabase;
    const AssetGuid registeredGuid = assetDatabase.Register(root / "aFolder" / "registered.txt");
    const AssetGuid outsideGuid = assetDatabase.Register(outside);
    ASSERT_NE(registeredGuid, kInvalidAssetGuid);
    ASSERT_NE(outsideGuid, kInvalidAssetGuid);

    ProjectFileIndex index(root);
    ASSERT_TRUE(index.Refresh(assetDatabase));
    const ProjectFileSnapshot snapshot = index.GetSnapshot();
    EXPECT_TRUE(snapshot.contentRootExists);
    EXPECT_EQ(SnapshotPaths(snapshot),
              std::vector<std::string>({"BFolder", "aFolder", "BFolder/other.txt", "aFolder/registered.txt", "root.txt"}));

    const auto registeredIt = std::find_if(snapshot.entries.begin(), snapshot.entries.end(), [](const ProjectFileEntry& entry) {
        return entry.relativePath.generic_string() == "aFolder/registered.txt";
    });
    ASSERT_NE(registeredIt, snapshot.entries.end());
    ASSERT_TRUE(registeredIt->registeredAssetGuid.has_value());
    EXPECT_EQ(*registeredIt->registeredAssetGuid, registeredGuid);
    EXPECT_TRUE(std::none_of(snapshot.entries.begin(), snapshot.entries.end(), [outsideGuid](const ProjectFileEntry& entry) {
        return entry.registeredAssetGuid == outsideGuid;
    }));

    std::filesystem::remove_all(root);
    std::filesystem::remove(outside);
}

TEST(ProjectFileIndexTest, Refresh_SkipsAllSymlinksAndRetainsLastGoodSnapshotWhenRootBecomesSymlink) {
    const std::filesystem::path root = "ae_project_file_index_tests_symlink_root";
    const std::filesystem::path outside = "ae_project_file_index_tests_symlink_outside";
    std::filesystem::remove_all(root);
    std::filesystem::remove_all(outside);
    WriteFixtureFile(root / "safe.txt", "safe");
    WriteFixtureFile(outside / "outside.txt", "outside");

    std::error_code errorCode;
    std::filesystem::create_directory_symlink(outside, root / "outside_link", errorCode);
    if (errorCode) {
        GTEST_SKIP() << "Host does not permit test symlink creation: " << errorCode.message();
    }
    errorCode.clear();
    std::filesystem::create_directory_symlink(root, root / "cycle_link", errorCode);
    if (errorCode) {
        GTEST_SKIP() << "Host does not permit cycle symlink creation: " << errorCode.message();
    }

    AssetDatabase assetDatabase;
    ProjectFileIndex index(root);
    ASSERT_TRUE(index.Refresh(assetDatabase));
    const ProjectFileSnapshot goodSnapshot = index.GetSnapshot();
    EXPECT_EQ(SnapshotPaths(goodSnapshot), std::vector<std::string>({"safe.txt"}));

    std::filesystem::remove_all(root);
    errorCode.clear();
    std::filesystem::create_directory_symlink(outside, root, errorCode);
    if (errorCode) {
        GTEST_SKIP() << "Host does not permit root symlink creation: " << errorCode.message();
    }

    EXPECT_FALSE(index.Refresh(assetDatabase));
    const ProjectFileSnapshot retainedSnapshot = index.GetSnapshot();
    EXPECT_EQ(retainedSnapshot.refreshGeneration, goodSnapshot.refreshGeneration);
    EXPECT_EQ(SnapshotPaths(retainedSnapshot), SnapshotPaths(goodSnapshot));

    std::filesystem::remove(root, errorCode);
    std::filesystem::remove_all(outside);
}

} // namespace
} // namespace AE::Asset::Tests

namespace AE::Asset::Tests {
TEST(ProjectFileIndexTest, SharedCataloguePinsOldOrderAndReclassifiesAfterEdit) {
    const std::filesystem::path root = std::filesystem::absolute("ae_project_file_index_tests_shared");
    std::filesystem::remove_all(root);
    ASSERT_TRUE(std::filesystem::create_directories(root));
    AssetDatabase database;
    ASSERT_TRUE(database.BindAuthoringRoot(root));
    const auto first = database.Register(root / "A.acast");
    static_cast<void>(database.Register(root / "B.acast"));
    static_cast<void>(database.Register(root / "bad.acast"));
    for (auto file : {"B.acast", "A.acast", "unregistered.acast"}) {
        ASSERT_TRUE(WriteAeFile(root / file, AssetKind::Animation, {std::byte{1}}));
    }
    std::ofstream(root / "bad.acast") << "invalid";
    ProjectFileIndex index(root);
    ASSERT_TRUE(index.Refresh(database));
    const auto held = index.GetSharedSnapshot();
    EXPECT_EQ(held, index.GetSharedSnapshot());
    const auto animation = static_cast<std::uint32_t>(AssetKind::Animation);
    EXPECT_EQ(held->registeredByKind.at(animation), (std::vector<std::size_t>{0, 1}));
    EXPECT_EQ(held->entries.front().registeredAssetGuid, first);
    ASSERT_TRUE(WriteAeFile(root / "A.acast", AssetKind::AnimationLibrary, {std::byte{1}, std::byte{2}}));
    ASSERT_TRUE(index.Refresh(database));
    const auto current = index.GetSharedSnapshot();
    EXPECT_EQ(current->refreshGeneration, held->refreshGeneration + 1U);
    EXPECT_EQ(current->registeredByKind.at(animation), (std::vector<std::size_t>{1}));
    EXPECT_EQ(current->entries.front().headerKind, AssetKind::AnimationLibrary);
    EXPECT_EQ(held->entries.front().headerKind, AssetKind::Animation);
    std::filesystem::remove_all(root);
}
} // namespace AE::Asset::Tests


namespace AE::Asset::Tests {
namespace {

class StagedIndexTest : public ::testing::Test {
protected:
    const std::filesystem::path root = std::filesystem::absolute("ae_staged_project_index_test");
    AssetDatabase db;
    ProjectFileIndex index{root};

    void SetUp() override {
        std::filesystem::remove_all(root);
        ASSERT_TRUE(std::filesystem::create_directories(root));
        ASSERT_TRUE(db.BindAuthoringRoot(root));
        ASSERT_TRUE(WriteAeFile(root / "one.acast", AssetKind::Animation, {std::byte{1}}));
        static_cast<void>(db.Register(root / "one.acast"));
        ASSERT_TRUE(index.Refresh(db));
    }

    void TearDown() override { std::filesystem::remove_all(root); }
};

TEST_F(StagedIndexTest, PublishChecksIndexAndRegistryIdentityEvenForSameRoot) {
    const auto original = index.GetSharedSnapshot();
    auto pending = index.PrepareRefresh(db);
    ASSERT_TRUE(pending);
    EXPECT_EQ(pending->CompleteSnapshot(), nullptr);
    ASSERT_TRUE(pending->Build({}));
    ProjectFileIndex other(root);
    AssetDatabase replacement;
    EXPECT_FALSE(pending->Publish(other, db));
    EXPECT_FALSE(pending->Publish(index, replacement));
    EXPECT_EQ(index.GetSharedSnapshot(), original);
    EXPECT_EQ(other.GetRefreshGeneration(), 0U);
    EXPECT_TRUE(pending->Publish(index, db));
    EXPECT_FALSE(pending->Publish(index, db));
    EXPECT_EQ(index.GetRefreshGeneration(), original->refreshGeneration + 1U);
}

TEST_F(StagedIndexTest, CancelAndWalkFailureRetainLastCompleteGeneration) {
    const auto original = index.GetSharedSnapshot();
    auto cancelled = index.PrepareRefresh(db);
    int checkpoints = 0;
    ASSERT_FALSE(cancelled->Build([&] { return ++checkpoints == 3; }));
    EXPECT_EQ(cancelled->CompleteSnapshot(), nullptr);
    EXPECT_FALSE(cancelled->Publish(index, db));
    auto failed = index.PrepareRefresh(db);
    std::filesystem::remove_all(root);
    std::ofstream(root) << "regular file";
    EXPECT_FALSE(failed->Build({}));
    EXPECT_FALSE(failed->Publish(index, db));
    EXPECT_EQ(index.GetSharedSnapshot(), original);
}

TEST_F(StagedIndexTest, NewRequestAndSynchronousRefreshSupersedeQueuedPublications) {
    auto old = index.PrepareRefresh(db);
    ASSERT_TRUE(old->Build({}));
    auto newer = index.PrepareRefresh(db);
    ASSERT_TRUE(newer->Build({}));
    EXPECT_FALSE(old->Publish(index, db));
    ASSERT_TRUE(index.Refresh(db));
    EXPECT_FALSE(newer->Publish(index, db));
    EXPECT_EQ(index.GetRefreshGeneration(), 2U);
}

TEST_F(StagedIndexTest, MutationBetweenReadAndPublicationRequiresRetry) {
    auto pending = index.PrepareRefresh(db);
    ASSERT_TRUE(pending->Build({}));
    const auto guid = db.Register(root / "one.acast");
    ASSERT_TRUE(db.Relocate(guid, root / "two.acast"));
    EXPECT_FALSE(pending->Publish(index, db));
    std::filesystem::rename(root / "one.acast", root / "two.acast");
    auto retry = index.PrepareRefresh(db);
    ASSERT_TRUE(retry->Build({}));
    ASSERT_TRUE(retry->Publish(index, db));
    const auto latest = index.GetSharedSnapshot();
    ASSERT_EQ(latest->entries.size(), 1U);
    EXPECT_EQ(latest->entries[0].relativePath, "two.acast");
    EXPECT_EQ(latest->entries[0].registeredAssetGuid, guid);
}

TEST_F(StagedIndexTest, ConcurrentMutationWhileWorkerIsPausedCannotPublish) {
    auto pending = index.PrepareRefresh(db);
    std::mutex mutex;
    std::condition_variable gate;
    bool waiting = false;
    bool resume = false;
    bool built = false;
    std::thread worker([&] {
        built = pending->Build([&] {
            std::unique_lock lock(mutex);
            waiting = true;
            gate.notify_all();
            gate.wait(lock, [&] { return resume; });
            return false;
        });
    });
    {
        std::unique_lock lock(mutex);
        gate.wait(lock, [&] { return waiting; });
        static_cast<void>(db.Register(root / "late.acast"));
        resume = true;
    }
    gate.notify_all();
    worker.join();
    EXPECT_FALSE(built);
    EXPECT_FALSE(pending->Publish(index, db));
    EXPECT_EQ(index.GetRefreshGeneration(), 1U);
}

TEST_F(StagedIndexTest, RegistryPublicationLeaseDoesNotWaitForImportWriter) {
    auto reader = db.AcquireReader();
    ASSERT_TRUE(reader);
    auto prior = index.GetSharedSnapshot();
    auto pending = index.PrepareRefresh(db);
    ASSERT_TRUE(pending->Build({}));
    std::mutex mutex;
    std::condition_variable gate;
    bool held = false;
    bool release = false;
    bool committed = false;
    std::thread writer([&] {
        committed = db.CommitImport({}, [&] {
            std::unique_lock lock(mutex);
            held = true;
            gate.notify_all();
            gate.wait(lock, [&] { return release; });
            return true;
        });
    });
    {
        std::unique_lock lock(mutex);
        gate.wait(lock, [&] { return held; });
    }
    const auto revision = reader->Revision();
    bool published = false;
    EXPECT_FALSE(reader->TryPublish(revision, [&] { published = true; return true; }));
    EXPECT_FALSE(pending->Publish(index, db));
    EXPECT_EQ(index.GetSharedSnapshot(), prior);
    {
        std::lock_guard lock(mutex);
        release = true;
    }
    gate.notify_all();
    writer.join();
    EXPECT_TRUE(committed);
    EXPECT_FALSE(published);
    EXPECT_TRUE(reader->TryPublish(revision, [&] { published = true; return true; }));
    EXPECT_TRUE(published);
    auto retry = index.PrepareRefresh(db);
    ASSERT_TRUE(retry->Build({}));
    EXPECT_TRUE(retry->Publish(index, db));
}

TEST_F(StagedIndexTest, WorkerInputsSurviveOwnerDestruction) {
    std::shared_ptr<ProjectFileRefresh> pending;
    {
        AssetDatabase ephemeral;
        ProjectFileIndex ephemeralIndex(root);
        pending = ephemeralIndex.PrepareRefresh(ephemeral);
    }
    ASSERT_TRUE(pending->Build({}));
    EXPECT_FALSE(pending->Publish(index, db));
    EXPECT_EQ(index.GetRefreshGeneration(), 1U);
}

} // namespace
} // namespace AE::Asset::Tests
