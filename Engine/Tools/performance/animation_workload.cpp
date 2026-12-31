// Copyright (c) 2026 Westward Studio. All Rights Reserved.
// Standalone Linux matched workload. Build instructions are in docs/asset-optimization.md.
#include "ae_file_envelope.h"
#include "animation_clip_asset.h"
#include "animation_clip_compression.h"
#include "animation_sequencer.h"
#include "asset_database.h"
#include "asset_resident_size.h"
#include "skeleton_3d.h"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <sys/resource.h>

namespace {
using namespace AE;
using namespace AE::Asset;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

void Check(bool ok) {
    if (!ok) throw std::runtime_error("Invalid workload or failed asset operation");
}

double Milliseconds(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

AnimationClipAsset Fixture() {
    AnimationClipAsset clip;
    clip.clipId = "stride";
    clip.durationSeconds = 2;
    clip.events = {{0.2, "contact"}, {0.68, "release"}};
    for (int i = 0; i < 32; ++i) {
        AnimationAssetBoneTrack track;
        track.bone = "joint" + std::to_string(i);
        AnimationAssetRestBone rest;
        rest.bone = track.bone;
        rest.parent = i == 0 ? -1 : (i - 1) / 2;
        clip.rest.push_back(rest);
        for (int k = 0; k <= 60; ++k) {
            const float angle = 0.35F * std::sin(0.1F * k + i);
            AnimationAssetSample sample;
            sample.timeSeconds = k / 30.0;
            sample.pose.position = {0.0F, 0.15F, i == 0 ? 0.08F * k : 0.0F};
            sample.pose.rotation = {std::sin(angle), 0.0F, 0.0F, std::cos(angle)};
            track.samples.push_back(sample);
        }
        clip.bones.push_back(std::move(track));
    }
    return clip;
}

fs::path Name(const fs::path& root, int i, const char* ext = ".acast") {
    return root / (std::to_string(i) + ext);
}

void Prepare(const fs::path& root, int count) {
    Check(fs::create_directory(root));
    AssetDatabase db;
    Check(db.BindAuthoringRoot(root));
    const auto add = [&](const fs::path& path) { Check(db.Register(path) != kInvalidAssetGuid); };
    TextureAsset texture;
    texture.width = texture.height = 128;
    texture.pixels.resize(128 * 128 * 4);
    MeshAsset mesh;
    mesh.vertices.resize(3);
    mesh.vertices[1].position.x = mesh.vertices[2].position.y = 1;
    for (auto& vertex : mesh.vertices) vertex.normal.z = 1;
    mesh.indices = {0, 1, 2};
    for (int i = 0; i < 256; ++i) {
        texture.pixels[0] = std::byte(i);
        Check(SaveTextureAsset(texture, Name(root, i, ".atext")));
        Check(SaveMeshAsset(mesh, Name(root, i, ".amodel")));
        add(Name(root, i, ".atext"));
        add(Name(root, i, ".amodel"));
    }
    // Distinct files and GUIDs with the same motion. Generate once to exclude import time.
    const AnimationClipAsset clip = Fixture();
    // Cook from exactly the same normalized source clip that a JSON load would supply.
    std::vector<std::byte> bytes;
    AnimationClipAsset source;
    Check(SerializeAnimationClipPayload(clip, bytes) && ParseAnimationClipPayload(bytes, source));
    Check(SerializeCookedAnimationClipPayload(source, bytes) &&
          WriteAeFile(Name(root, 0), AssetKind::Animation, bytes));
    for (int i = 0; i < count; ++i) {
        if (i != 0) Check(fs::copy_file(Name(root, 0), Name(root, i)));
        add(Name(root, i));
    }
    Check(db.Save(root / ".aeassetdb"));
}

void Measure(const fs::path& root, int count) {
    auto start = Clock::now();
    AssetDatabase db;
    Check(db.Load(root / ".aeassetdb") && db.RootPaths(root));
    Check(db.GetRegisteredAssets().size() == static_cast<std::size_t>(count + 512));
    const double catalog = Milliseconds(start);
    start = Clock::now();
    std::vector<AnimationClipAsset> clips(8);
    for (int i = 0; i < 8; ++i) Check(LoadAnimationClipForPlayback(Name(root, i), clips[i]));
    const double first = Milliseconds(start);
    std::size_t resident = 0;
    for (const auto& clip : clips) resident += AssetResidentBytes(clip);
    MeshAsset mesh;
    TextureAsset texture;
    Check(LoadMeshAsset(Name(root, 0, ".amodel"), mesh));
    Check(LoadTextureAsset(Name(root, 0, ".atext"), texture));
    start = Clock::now();
    for (int i = 0; i < count; ++i) {
        const auto summary = InspectAnimationClipFileSummary(Name(root, i));
        Check(summary.valid && summary.boneTrackCount == 32);
    }
    const double scan = Milliseconds(start);
    start = Clock::now();
    for (int i = 0; i < count; ++i) {
        AnimationClipAsset clip;
        Check(LoadAnimationClipForPlayback(Name(root, i), clip) && clip.bones.size() == 32);
    }
    const double sweep = Milliseconds(start);
    Scene::Skeleton3DComponent rig;
    for (const auto& rest : clips.front().rest) {
        Scene::SkeletonBone bone;
        bone.name = rest.bone;
        bone.parentIndex = rest.parent;
        rig.bones.push_back(bone);
    }
    Scene::AnimationDriverComponent driver;
    driver.rootMotion = Scene::AnimationRootMotionMode::ApplyToTarget;
    Scene::AnimationSequencerComponent player;
    player.isPlaying = true;
    double checksum = 0;
    start = Clock::now();
    constexpr int kSteps = 60000;
    for (int i = 0; i < kSteps; ++i) {
        Check(Scene::StepSkeletalAnimationSequencer(player, clips[(i / 120) % 8], 1.0F / 60, rig, driver));
        checksum += rig.pose[i % 32].rotation.x + player.rootMotionDelta.z + player.firedEvents.size();
    }
    const double step = Milliseconds(start) * 1000 / kSteps;
    rusage usage{};
    Check(getrusage(RUSAGE_SELF, &usage) == 0);
    std::cout.precision(10);
    std::cout << count << ',' << fs::file_size(Name(root, 0)) * count << ',' << catalog << ','
              << first << ',' << scan << ',' << sweep << ',' << resident << ','
              << AssetResidentBytes(mesh) + AssetResidentBytes(texture) << ',' << step << ','
              << usage.ru_maxrss << ',' << checksum << std::endl;
}
}

int main(int argc, char** argv) {
    Check(argc == 4);
    const auto root = std::filesystem::absolute(argv[2]);
    const int count = std::stoi(argv[3]);
    Check(count >= 8 && count <= 3000);
    if (std::string_view(argv[1]) == "prepare") Prepare(root, count);
    else if (std::string_view(argv[1]) == "measure") Measure(root, count);
    else return 2;
}
