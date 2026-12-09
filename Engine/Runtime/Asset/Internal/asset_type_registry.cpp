// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "asset_type_registry.h"

#include <array>
#include <cctype>

namespace AE::Asset {
namespace {

struct EnvelopeExtensionEntry final {
    std::string_view normalizedExtension;
    AssetKind assetKind;
    AssetImportSourceKind importSourceKind;
    bool cookableContent;
};

constexpr std::array<EnvelopeExtensionEntry, 50> kEnvelopeExtensionTable{{
    {"aescene", AssetKind::Scene, AssetImportSourceKind::SceneEnvelope, true},
    {"aeprefab", AssetKind::Prefab, AssetImportSourceKind::PrefabEnvelope, true},
    {"aentity", AssetKind::Prefab, AssetImportSourceKind::PrefabEnvelope, true},
    {"aewbp", AssetKind::Prefab, AssetImportSourceKind::PrefabEnvelope, true},
    {"aebundle", AssetKind::Bundle, AssetImportSourceKind::Unknown, false},
    {"aemodel", AssetKind::Mesh, AssetImportSourceKind::MeshEnvelope, true},
    {"aetex", AssetKind::Texture, AssetImportSourceKind::TextureEnvelope, true},
    {"aeshader", AssetKind::Shader, AssetImportSourceKind::ShaderEnvelope, true},
    {"aemat", AssetKind::Material, AssetImportSourceKind::MaterialEnvelope, true},
    {"aematerial", AssetKind::Material, AssetImportSourceKind::MaterialEnvelope, true},
    {"aesave", AssetKind::Save, AssetImportSourceKind::Unknown, false},
    {"aetable", AssetKind::DataTable, AssetImportSourceKind::DataTableEnvelope, true},
    {"aeaudio", AssetKind::Audio, AssetImportSourceKind::AudioEnvelope, true},
    {"aeanim", AssetKind::Animation, AssetImportSourceKind::AnimationEnvelope, true},
    {"aeskel", AssetKind::Skeleton, AssetImportSourceKind::SkeletonEnvelope, true},
    {"aeanimlib", AssetKind::AnimationLibrary, AssetImportSourceKind::AnimationLibraryEnvelope, true},
    {"aefont", AssetKind::Font, AssetImportSourceKind::FontEnvelope, true},
    {"aemontage", AssetKind::MotionMontage, AssetImportSourceKind::MotionMontageEnvelope, true},
    {"aemontagelib", AssetKind::MontageLibrary, AssetImportSourceKind::MontageLibraryEnvelope, true},
    {"aebp", AssetKind::Blueprint, AssetImportSourceKind::BlueprintEnvelope, true},
    {"aefx", AssetKind::ParticleSystem, AssetImportSourceKind::ParticleSystemEnvelope, true},
    {"aeposedb", AssetKind::PoseDatabase, AssetImportSourceKind::PoseDatabaseEnvelope, true},
    {"aeposerouter", AssetKind::PoseRouter, AssetImportSourceKind::PoseRouterEnvelope, true},
    {"aetraversal", AssetKind::PoseTraversal, AssetImportSourceKind::PoseTraversalEnvelope, true},
    {"aeenvironment", AssetKind::PoseEnvironment, AssetImportSourceKind::PoseEnvironmentEnvelope, true},
    {"aeinteraction", AssetKind::PoseInteraction, AssetImportSourceKind::PoseInteractionEnvelope, true},
    {"aetakedown", AssetKind::PoseTakedown, AssetImportSourceKind::PoseTakedownEnvelope, true},
    {"ascn", AssetKind::Scene, AssetImportSourceKind::SceneEnvelope, true},
    {"aent", AssetKind::Prefab, AssetImportSourceKind::PrefabEnvelope, true},
    {"apfb", AssetKind::Prefab, AssetImportSourceKind::PrefabEnvelope, true},
    {"awbp", AssetKind::Prefab, AssetImportSourceKind::PrefabEnvelope, true},
    {"amdl", AssetKind::Mesh, AssetImportSourceKind::MeshEnvelope, true},
    {"atex", AssetKind::Texture, AssetImportSourceKind::TextureEnvelope, true},
    {"ashd", AssetKind::Shader, AssetImportSourceKind::ShaderEnvelope, true},
    {"amat", AssetKind::Material, AssetImportSourceKind::MaterialEnvelope, true},
    {"aanm", AssetKind::Animation, AssetImportSourceKind::AnimationEnvelope, true},
    {"askl", AssetKind::Skeleton, AssetImportSourceKind::SkeletonEnvelope, true},
    {"aanl", AssetKind::AnimationLibrary, AssetImportSourceKind::AnimationLibraryEnvelope, true},
    {"afnt", AssetKind::Font, AssetImportSourceKind::FontEnvelope, true},
    {"amnt", AssetKind::MotionMontage, AssetImportSourceKind::MotionMontageEnvelope, true},
    {"abp", AssetKind::Blueprint, AssetImportSourceKind::BlueprintEnvelope, true},
    {"avfx", AssetKind::ParticleSystem, AssetImportSourceKind::ParticleSystemEnvelope, true},
    {"aaud", AssetKind::Audio, AssetImportSourceKind::AudioEnvelope, true},
    {"atbl", AssetKind::DataTable, AssetImportSourceKind::DataTableEnvelope, true},
    {"apdb", AssetKind::PoseDatabase, AssetImportSourceKind::PoseDatabaseEnvelope, true},
    {"aprtr", AssetKind::PoseRouter, AssetImportSourceKind::PoseRouterEnvelope, true},
    {"atrv", AssetKind::PoseTraversal, AssetImportSourceKind::PoseTraversalEnvelope, true},
    {"aenv", AssetKind::PoseEnvironment, AssetImportSourceKind::PoseEnvironmentEnvelope, true},
    {"aint", AssetKind::PoseInteraction, AssetImportSourceKind::PoseInteractionEnvelope, true},
    {"atkd", AssetKind::PoseTakedown, AssetImportSourceKind::PoseTakedownEnvelope, true},
}};

constexpr std::array<std::string_view, 48> kBuiltInGenericEnvelopeExtensions{{
    "aescene",
    "aeprefab",
    "aentity",
    "aewbp",
    "aemodel",
    "aetex",
    "aeshader",
    "aemat",
    "aematerial",
    "aetable",
    "aeaudio",
    "aeanim",
    "aeskel",
    "aeanimlib",
    "aefont",
    "aemontage",
    "aemontagelib",
    "aebp",
    "aefx",
    "aeposedb",
    "aeposerouter",
    "aetraversal",
    "aeenvironment",
    "aeinteraction",
    "aetakedown",
    "ascn",
    "aent",
    "apfb",
    "awbp",
    "amdl",
    "atex",
    "ashd",
    "amat",
    "aanm",
    "askl",
    "aanl",
    "afnt",
    "amnt",
    "abp",
    "avfx",
    "aaud",
    "atbl",
    "apdb",
    "aprtr",
    "atrv",
    "aenv",
    "aint",
    "atkd",
}};

constexpr std::array<std::string_view, 5> kCookableRuntimeTextExtensions{{
    "glsl",
    "vert",
    "frag",
    "comp",
    "glslinc",
}};

[[nodiscard]] const EnvelopeExtensionEntry* FindEnvelopeExtensionEntry(
    const std::string_view normalizedExtension) noexcept {
    for (const EnvelopeExtensionEntry& entry : kEnvelopeExtensionTable) {
        if (entry.normalizedExtension == normalizedExtension) {
            return &entry;
        }
    }
    return nullptr;
}

} // namespace

std::optional<std::string_view> CanonicalAssetExtensionForExtension(const std::string_view extension) {
    const std::string normalized = NormalizeAssetExtension(extension);
    if (FindEnvelopeExtensionEntry(normalized) == nullptr) {
        return std::nullopt;
    }
    if (normalized == "aescene") return "ascn";
    if (normalized == "aeprefab") return "apfb";
    if (normalized == "aentity") return "aent";
    if (normalized == "aewbp") return "awbp";
    if (normalized == "aemodel") return "amdl";
    if (normalized == "aetex") return "atex";
    if (normalized == "aeshader") return "ashd";
    if (normalized == "aemat" || normalized == "aematerial") return "amat";
    if (normalized == "aeanim") return "aanm";
    if (normalized == "aeskel") return "askl";
    if (normalized == "aeanimlib") return "aanl";
    if (normalized == "aefont") return "afnt";
    if (normalized == "aemontage") return "amnt";
    if (normalized == "aebp") return "abp";
    if (normalized == "aefx") return "avfx";
    if (normalized == "aeaudio") return "aaud";
    if (normalized == "aetable") return "atbl";
    if (normalized == "aeposedb") return "apdb";
    if (normalized == "aeposerouter") return "aprtr";
    if (normalized == "aetraversal") return "atrv";
    if (normalized == "aeenvironment") return "aenv";
    if (normalized == "aeinteraction") return "aint";
    if (normalized == "aetakedown") return "atkd";
    if (normalized == "aebundle" || normalized == "aesave" || normalized == "aemontagelib") {
        return std::nullopt;
    }
    return normalized;
}

std::string NormalizeAssetExtension(const std::string_view extension) {
    std::string_view trimmed = extension;
    if (!trimmed.empty() && trimmed.front() == '.') {
        trimmed.remove_prefix(1U);
    }
    std::string normalized;
    normalized.reserve(trimmed.size());
    for (const char character : trimmed) {
        normalized.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
    }
    return normalized;
}

std::string NormalizeAssetPathExtension(const std::filesystem::path& path) {
    return NormalizeAssetExtension(path.extension().string());
}

std::optional<AssetKind> ExpectedAssetKindForExtension(const std::string_view extension) {
    const std::string normalized = NormalizeAssetExtension(extension);
    if (const EnvelopeExtensionEntry* const entry = FindEnvelopeExtensionEntry(normalized); entry != nullptr) {
        return entry->assetKind;
    }
    return std::nullopt;
}

std::optional<AssetKind> ExpectedAssetKindForPath(const std::filesystem::path& path) {
    return ExpectedAssetKindForExtension(path.extension().string());
}

bool IsCookableNativeEnvelopeExtension(const std::string_view extension) {
    const std::string normalized = NormalizeAssetExtension(extension);
    if (const EnvelopeExtensionEntry* const entry = FindEnvelopeExtensionEntry(normalized); entry != nullptr) {
        return entry->cookableContent;
    }
    return false;
}

bool IsCookableRuntimeTextExtension(const std::string_view extension) {
    const std::string normalized = NormalizeAssetExtension(extension);
    for (const std::string_view candidate : kCookableRuntimeTextExtensions) {
        if (candidate == normalized) {
            return true;
        }
    }
    return false;
}

bool IsCookableRuntimeExtension(const std::string_view extension) {
    return IsCookableNativeEnvelopeExtension(extension) || IsCookableRuntimeTextExtension(extension);
}

std::span<const std::string_view> GetBuiltInEnvelopeExtensions() noexcept {
    return kBuiltInGenericEnvelopeExtensions;
}

AssetImportSourceKind ClassifyImportSourceKindForExtension(const std::string_view extension) noexcept {
    const std::string normalized = NormalizeAssetExtension(extension);
    if (normalized == "txt") {
        return AssetImportSourceKind::PlainText;
    }
    if (const EnvelopeExtensionEntry* const entry = FindEnvelopeExtensionEntry(normalized);
        entry != nullptr && entry->importSourceKind != AssetImportSourceKind::Unknown) {
        return entry->importSourceKind;
    }
    if (normalized == "vert" || normalized == "frag" || normalized == "comp") {
        return AssetImportSourceKind::RawShader;
    }
    if (normalized == "fbx" || normalized == "obj" || normalized == "gltf" || normalized == "glb" ||
        normalized == "dae") {
        return AssetImportSourceKind::RawModel;
    }
    if (normalized == "png" || normalized == "jpg" || normalized == "jpeg" || normalized == "tga" ||
        normalized == "bmp" || normalized == "webp" || normalized == "hdr" || normalized == "exr") {
        return AssetImportSourceKind::RawTexture;
    }
    if (normalized == "material" || normalized == "mat" || normalized == "mtl") {
        return AssetImportSourceKind::RawMaterial;
    }
    if (normalized == "wav" || normalized == "ogg" || normalized == "mp3" || normalized == "flac" ||
        normalized == "aac" || normalized == "m4a" || normalized == "wma") {
        return AssetImportSourceKind::RawAudio;
    }
    if (normalized == "ttf" || normalized == "otf") {
        return AssetImportSourceKind::RawFont;
    }
    return AssetImportSourceKind::Unknown;
}

std::string_view AssetImportSourceKindLabel(const AssetImportSourceKind kind) noexcept {
    switch (kind) {
        case AssetImportSourceKind::PlainText:
            return "plainText";
        case AssetImportSourceKind::SceneEnvelope:
            return "sceneEnvelope";
        case AssetImportSourceKind::PrefabEnvelope:
            return "prefabEnvelope";
        case AssetImportSourceKind::MeshEnvelope:
            return "meshEnvelope";
        case AssetImportSourceKind::TextureEnvelope:
            return "textureEnvelope";
        case AssetImportSourceKind::ShaderEnvelope:
            return "shaderEnvelope";
        case AssetImportSourceKind::MaterialEnvelope:
            return "materialEnvelope";
        case AssetImportSourceKind::AnimationEnvelope:
            return "animationEnvelope";
        case AssetImportSourceKind::SkeletonEnvelope:
            return "skeletonEnvelope";
        case AssetImportSourceKind::AnimationLibraryEnvelope:
            return "animationLibraryEnvelope";
        case AssetImportSourceKind::FontEnvelope:
            return "fontEnvelope";
        case AssetImportSourceKind::MotionMontageEnvelope:
            return "motionMontageEnvelope";
        case AssetImportSourceKind::MontageLibraryEnvelope:
            return "montageLibraryEnvelope";
        case AssetImportSourceKind::BlueprintEnvelope:
            return "blueprintEnvelope";
        case AssetImportSourceKind::PoseDatabaseEnvelope:
            return "poseDatabaseEnvelope";
        case AssetImportSourceKind::PoseRouterEnvelope:
            return "poseRouterEnvelope";
        case AssetImportSourceKind::PoseTraversalEnvelope:
            return "poseTraversalEnvelope";
        case AssetImportSourceKind::PoseEnvironmentEnvelope:
            return "poseEnvironmentEnvelope";
        case AssetImportSourceKind::PoseInteractionEnvelope:
            return "poseInteractionEnvelope";
        case AssetImportSourceKind::PoseTakedownEnvelope:
            return "poseTakedownEnvelope";
        case AssetImportSourceKind::ParticleSystemEnvelope:
            return "particleSystemEnvelope";
        case AssetImportSourceKind::DataTableEnvelope:
            return "dataTableEnvelope";
        case AssetImportSourceKind::AudioEnvelope:
            return "audioEnvelope";
        case AssetImportSourceKind::RawModel:
            return "rawModel";
        case AssetImportSourceKind::RawTexture:
            return "rawTexture";
        case AssetImportSourceKind::RawMaterial:
            return "rawMaterial";
        case AssetImportSourceKind::RawShader:
            return "rawShader";
        case AssetImportSourceKind::RawAudio:
            return "rawAudio";
        case AssetImportSourceKind::RawFont:
            return "rawFont";
        case AssetImportSourceKind::Unknown:
            return "unknown";
    }
    return "unknown";
}

} // namespace AE::Asset
