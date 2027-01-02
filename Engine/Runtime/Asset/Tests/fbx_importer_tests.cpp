// Copyright (c) 2026 Westward Studio. All Rights Reserved.
//
// FBX import publication tests (Foundation WP7). The fixtures are the same ASCII FBX 7.4 shape
// the converter tests use: one floor quad plus materials. What is under test here is the step
// after conversion - one `.astd` per material beside the `.asset`, texture references that
// resolve ONLY to textures somebody actually imported, and GUIDs that survive a re-import.

#include "asset_importer.h"
#include "asset_import_queue.h"
#include "native_source_import.h"
#include "animation_clip_compression.h"
#include "ae_file_envelope.h"
#include "derived_artifact_cache.h"
#include "model_animations.h"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include "ae_file_envelope.h"
#include "asset_database.h"
#include "material_asset.h"
#include "asset_type_registry.h"
#include "texture_asset.h"
#include "mesh_asset.h"
#include "skeleton_asset.h"

namespace AE::Asset::Tests {
namespace {

constexpr std::string_view kScratchDirectory = "ae_fbx_importer_tests";

[[nodiscard]] std::string MakeFbx(const std::string_view objects, const std::string_view connections) {
    std::string text = R"(; FBX 7.4.0 project file
FBXHeaderExtension:  {
	FBXHeaderVersion: 1003
	FBXVersion: 7400
}
GlobalSettings:  {
	Version: 1000
	Properties70:  {
		P: "UpAxis", "int", "Integer", "",2
		P: "UpAxisSign", "int", "Integer", "",1
		P: "FrontAxis", "int", "Integer", "",1
		P: "FrontAxisSign", "int", "Integer", "",-1
		P: "CoordAxis", "int", "Integer", "",0
		P: "CoordAxisSign", "int", "Integer", "",1
		P: "UnitScaleFactor", "double", "Number", "",1
	}
}
Objects:  {
)";
    text += objects;
    text += "}\nConnections:  {\n";
    text += connections;
    text += "}\n";
    return text;
}

constexpr std::string_view kFloorGeometry = R"(	Geometry: 1000, "Geometry::Floor", "Mesh" {
		Vertices: *12 {
			a: 0,0,0,100,0,0,100,100,0,0,100,0
		}
		PolygonVertexIndex: *4 {
			a: 0,1,2,-4
		}
		GeometryVersion: 124
	}
	Model: 2000, "Model::Floor", "Mesh" {
		Version: 232
	}
)";
constexpr std::string_view kFloorConnections = "\tC: \"OO\",1000,2000\n\tC: \"OO\",2000,0\n";

constexpr std::string_view kTwoMaterials = R"(	Material: 3500, "Material::Red Paint", "" {
		Version: 102
		ShadingModel: "lambert"
		Properties70:  {
			P: "DiffuseColor", "Color", "", "A",1.0,0.0,0.0
		}
	}
	Material: 3501, "Material::Blue", "" {
		Version: 102
		ShadingModel: "lambert"
		Properties70:  {
			P: "DiffuseColor", "Color", "", "A",0.0,0.0,1.0
			P: "TransparencyFactor", "Number", "", "A",1.0
		}
	}
)";

// Two triangles that do not share a corner, with one material each - and the polygons written in
// the order Blue, Red, Blue, so the published table's order comes from first use rather than from
// the file's material list.
constexpr std::string_view kTwoMaterialFaces = R"(	Geometry: 1000, "Geometry::TwoFaces", "Mesh" {
		Vertices: *27 {
			a: 0,0,0,100,0,0,100,100,0,200,0,0,300,0,0,300,100,0,400,0,0,500,0,0,500,100,0
		}
		PolygonVertexIndex: *9 {
			a: 0,1,-3,3,4,-6,6,7,-9
		}
		LayerElementMaterial: 0 {
			Version: 101
			Name: ""
			MappingInformationType: "ByPolygon"
			ReferenceInformationType: "IndexToDirect"
			Materials: *3 {
				a: 1,0,1
			}
		}
		GeometryVersion: 124
	}
	Model: 2000, "Model::TwoFaces", "Mesh" {
		Version: 232
	}
)";
constexpr std::string_view kTwoMaterialFacesConnections =
    "\tC: \"OO\",1000,2000\n\tC: \"OO\",2000,0\n\tC: \"OO\",3500,1000\n\tC: \"OO\",3501,1000\n";

constexpr std::string_view kTexturedMaterial = R"(	Material: 3100, "Material::BrushedSteel", "" {
		Version: 102
		ShadingModel: "phong"
		MultiLayer: 0
		Properties70:  {
			P: "DiffuseColor", "Color", "", "A",0.1,0.2,0.3
		}
	}
	Texture: 3200, "Texture::SteelDiffuse", "" {
		Type: "File"
		FileName: "C:/assets/textures/steel_diffuse.png"
		RelativeFilename: "textures/steel_diffuse.png"
	}
)";
constexpr std::string_view kTexturedConnections = "\tC: \"OP\",3200,3100,\"DiffuseColor\"\n";

/// A floor skinned to one bone: the shape a rigged character imports as. The bone sits two metres up
/// the file's own up axis, which is +Z here, so a skeleton read from the published asset can be told
/// apart from one guessed at - and the axis conversion is exercised rather than assumed.
constexpr std::string_view kSkinnedFloor = R"(	Model: 3000, "Model::Hips", "LimbNode" {
		Version: 232
		Properties70:  {
			P: "Lcl Translation", "Lcl Translation", "", "A",0,0,200
		}
	}
	NodeAttribute: 3100, "NodeAttribute::Hips", "LimbNode" {
		TypeFlags: "Skeleton"
	}
	Deformer: 4000, "Deformer::Skin", "Skin" {
		Version: 101
	}
	Deformer: 4100, "SubDeformer::Cluster", "Cluster" {
		Version: 100
		Indexes: *4 {
			a: 0,1,2,3
		}
		Weights: *4 {
			a: 1,1,1,1
		}
		Transform: *16 {
			a: 1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1
		}
		TransformLink: *16 {
			a: 1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1
		}
	}
)";
constexpr std::string_view kSkinnedFloorConnections =
    "\tC: \"OO\",1000,2000\n\tC: \"OO\",2000,0\n\tC: \"OO\",4000,1000\n\tC: \"OO\",4100,4000\n"
    "\tC: \"OO\",3000,4100\n\tC: \"OO\",3100,3000\n\tC: \"OO\",3000,0\n";

class FbxImporterTest : public ::testing::Test {
protected:
    void SetUp() override {
        std::filesystem::remove_all(kScratchDirectory);
        ASSERT_TRUE(std::filesystem::create_directories(kScratchDirectory));
    }
    void TearDown() override { std::filesystem::remove_all(kScratchDirectory); }

    [[nodiscard]] static std::filesystem::path Scratch(const std::string_view name) {
        return std::filesystem::path(kScratchDirectory) / name;
    }

    static void WriteFixture(const std::filesystem::path& path, const std::string& text) {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        ASSERT_TRUE(output.is_open());
        output.write(text.data(), static_cast<std::streamsize>(text.size()));
        ASSERT_TRUE(output.good());
    }

    [[nodiscard]] static std::vector<std::filesystem::path> PublishedMaterials() {
        std::vector<std::filesystem::path> materials;
        for (const auto& entry : std::filesystem::directory_iterator(kScratchDirectory)) {
            if (entry.path().extension() == ".astd") {
                materials.push_back(entry.path());
            }
        }
        return materials;
    }

    AssetImporter importer;
    AssetDatabase database;
};

TEST_F(FbxImporterTest, FbxImportPublishesOneUvmatPerMaterial) {
    const std::filesystem::path source = Scratch("crate.fbx");
    const std::filesystem::path destination = Scratch("crate.asset");
    WriteFixture(source, MakeFbx(std::string(kFloorGeometry) + std::string(kTwoMaterials),
                                       kFloorConnections));

    const AssetGuid modelGuid = importer.Import(source, destination, database);
    ASSERT_NE(modelGuid, kInvalidAssetGuid);
    EXPECT_EQ(database.Resolve(modelGuid), destination);

    MeshAsset mesh;
    ASSERT_TRUE(LoadMeshAsset(destination, mesh));
    ASSERT_EQ(mesh.materialGuids.size(), 2U) << "one GUID per FBX material, in file order";
    EXPECT_NE(mesh.materialGuids[0], kInvalidAssetGuid);
    EXPECT_NE(mesh.materialGuids[1], kInvalidAssetGuid);
    EXPECT_NE(mesh.materialGuids[0], mesh.materialGuids[1]);

    const std::filesystem::path redPath = database.Resolve(mesh.materialGuids[0]);
    const std::filesystem::path bluePath = database.Resolve(mesh.materialGuids[1]);
    EXPECT_EQ(redPath.filename(), "crate.Red_Paint.astd") << "<model-stem>.<sanitised-name>.astd";
    EXPECT_EQ(bluePath.filename(), "crate.Blue.astd");
    EXPECT_EQ(PublishedMaterials().size(), 2U);

    MaterialAsset red;
    ASSERT_TRUE(LoadMaterialAsset(redPath, red));
    EXPECT_FLOAT_EQ(red.albedoColor.r, 1.0F);
    EXPECT_FALSE(red.isTransparent);
    EXPECT_EQ(red.albedoTexture, kInvalidAssetGuid);
    MaterialAsset blue;
    ASSERT_TRUE(LoadMaterialAsset(bluePath, blue));
    EXPECT_FLOAT_EQ(blue.albedoColor.b, 1.0F);
    EXPECT_TRUE(blue.isTransparent);
}

TEST_F(FbxImporterTest, FbxFacesGroupedByMaterialPublishSlotsTheModelCanDraw) {
    // The converter reports file material positions; the importer is the only place that knows
    // which of those became a slot, because it is the one publishing them. Blue is file material 1
    // and Red is 0, so a table that skipped that remap would shade the model the wrong way round.
    const std::filesystem::path source = Scratch("two_faces.fbx");
    const std::filesystem::path destination = Scratch("two_faces.asset");
    WriteFixture(source, MakeFbx(std::string(kTwoMaterialFaces) + std::string(kTwoMaterials),
                                       kTwoMaterialFacesConnections));

    ASSERT_NE(importer.Import(source, destination, database), kInvalidAssetGuid);
    MeshAsset mesh;
    ASSERT_TRUE(LoadMeshAsset(destination, mesh));
    ASSERT_EQ(mesh.materialGuids.size(), 2U);
    EXPECT_EQ(database.Resolve(mesh.materialGuids[0]).filename(), "two_faces.Red_Paint.astd");
    EXPECT_EQ(database.Resolve(mesh.materialGuids[1]).filename(), "two_faces.Blue.astd");

    ASSERT_EQ(mesh.surfaces.size(), 2U);
    EXPECT_EQ(mesh.surfaces[0], (MeshSurface{0U, 6U, 1U}));
    EXPECT_EQ(mesh.surfaces[1], (MeshSurface{6U, 3U, 0U}));
}

TEST_F(FbxImporterTest, FbxImportWithoutMaterialsPublishesOnlyTheModel) {
    const std::filesystem::path source = Scratch("plain.fbx");
    const std::filesystem::path destination = Scratch("plain.asset");
    WriteFixture(source, MakeFbx(kFloorGeometry, kFloorConnections));
    ASSERT_NE(importer.Import(source, destination, database), kInvalidAssetGuid);
    MeshAsset mesh;
    ASSERT_TRUE(LoadMeshAsset(destination, mesh));
    EXPECT_TRUE(mesh.materialGuids.empty());
    EXPECT_TRUE(PublishedMaterials().empty());
}

TEST_F(FbxImporterTest, FbxImportResolvesSiblingTextureGuid) {
    const std::filesystem::path source = Scratch("steel.fbx");
    const std::filesystem::path destination = Scratch("steel.asset");
    WriteFixture(source, MakeFbx(std::string(kFloorGeometry) + std::string(kTexturedMaterial),
                                       std::string(kFloorConnections) + std::string(kTexturedConnections)));
    // The texture was imported earlier (its published .asset sits beside the model and is
    // registered); a same-stem texture elsewhere must not be confused with it.
    const auto elsewherePath = Scratch("Elsewhere/steel_diffuse.asset");
    const auto siblingPath = Scratch("steel_diffuse.asset");
    ASSERT_TRUE(std::filesystem::create_directories(elsewherePath.parent_path()));
    TextureAsset texture;
    texture.width = texture.height = 1U;
    texture.pixels.resize(4U, std::byte{255});
    ASSERT_TRUE(SaveTextureAsset(texture, elsewherePath));
    ASSERT_TRUE(SaveTextureAsset(texture, siblingPath));
    const AssetGuid elsewhere = database.Register(elsewherePath);
    const AssetGuid sibling = database.Register(siblingPath);
    ASSERT_NE(sibling, kInvalidAssetGuid);
    ASSERT_NE(sibling, elsewhere);

    ASSERT_NE(importer.Import(source, destination, database), kInvalidAssetGuid);
    MeshAsset mesh;
    ASSERT_TRUE(LoadMeshAsset(destination, mesh));
    ASSERT_EQ(mesh.materialGuids.size(), 1U);
    MaterialAsset material;
    ASSERT_TRUE(LoadMaterialAsset(database.Resolve(mesh.materialGuids[0]), material));
    EXPECT_EQ(material.albedoTexture, sibling) << "the authored relative filename resolves to the imported sibling";
    EXPECT_EQ(material.normalTexture, kInvalidAssetGuid);
}

TEST_F(FbxImporterTest, FbxImportLeavesUnresolvedTextureEmptyWithDiagnostic) {
    const std::filesystem::path source = Scratch("steel.fbx");
    const std::filesystem::path destination = Scratch("steel.asset");
    WriteFixture(source, MakeFbx(std::string(kFloorGeometry) + std::string(kTexturedMaterial),
                                       std::string(kFloorConnections) + std::string(kTexturedConnections)));
    const auto wrongKind = Scratch("steel_diffuse.asset");
    ASSERT_TRUE(WriteAeFile(wrongKind, AssetKind::Blob, {}));
    ASSERT_NE(database.Register(wrongKind), kInvalidAssetGuid);
    const std::size_t registeredBefore = database.GetRegisteredAssets().size();
    ASSERT_NE(importer.Import(source, destination, database), kInvalidAssetGuid)
        << "an unresolved texture is a diagnostic, not an import failure";
    MeshAsset mesh;
    ASSERT_TRUE(LoadMeshAsset(destination, mesh));
    ASSERT_EQ(mesh.materialGuids.size(), 1U);
    MaterialAsset material;
    ASSERT_TRUE(LoadMaterialAsset(database.Resolve(mesh.materialGuids[0]), material));
    EXPECT_EQ(material.albedoTexture, kInvalidAssetGuid) << "never a fabricated GUID";
    EXPECT_EQ(database.GetRegisteredAssets().size(), registeredBefore + 2U)
        << "exactly the model and its material were registered - no texture record was invented";
    for (const AssetRecord& record : database.GetRegisteredAssets()) {
        EXPECT_NE(ExpectedAssetKindForPath(record.path), AssetKind::Texture);
    }
}

TEST_F(FbxImporterTest, CollisionDoesNotPublishDependenciesOrOverwriteAuthoredFiles) {
    const auto source = Scratch("crate.fbx");
    const auto destination = Scratch("crate.amodel");
    WriteFixture(source, MakeFbx(std::string(kFloorGeometry) + std::string(kTwoMaterials), kFloorConnections));
    const auto keep = Scratch("crate.Blue.astd");
    WriteFixture(keep, "user file");
    ASSERT_EQ(importer.Import(source, destination, database), kInvalidAssetGuid);
    EXPECT_TRUE(database.GetRegisteredAssets().empty());
    EXPECT_EQ(std::filesystem::file_size(keep), 9U);
    EXPECT_FALSE(std::filesystem::exists(Scratch("crate.Red_Paint.astd")));
    EXPECT_FALSE(std::filesystem::exists(destination));
    EXPECT_TRUE(std::filesystem::exists(source));
}

TEST_F(FbxImporterTest, QueuePublishesMeshRigAndTakeTogetherAndReusesThem) {
    const auto source = std::filesystem::absolute(Scratch("hero.fbx"));
    const auto destination = std::filesystem::absolute(Scratch("hero.amodel"));
    const std::string stack = R"(    AnimationStack: 5000, "AnimStack::Walk", "" {
        Properties70:  {
            P: "LocalStart", "KTime", "Time", "",0
            P: "LocalStop", "KTime", "Time", "",46186158000
        }
    }
    AnimationLayer: 5100, "AnimLayer::Base", "" {
    }
)";
    WriteFixture(source, MakeFbx(std::string(kFloorGeometry) + std::string(kSkinnedFloor) + stack,
        std::string(kSkinnedFloorConnections) + "\tC: \"OO\",5100,5000\n"));
    DerivedArtifactCache cache{Scratch("cache")};
    AssetImportQueue queue{importer, database, cache};
    AssetImportRequest request;
    request.sourcePath = source;
    request.destinationPath = destination;
    request.settings = std::make_shared<ModelImportSettings>();
    ASSERT_TRUE(queue.Enqueue(request));
    ASSERT_TRUE(queue.Tick());
    const auto takes = ListModelAnimations(destination);
    ASSERT_EQ(takes.size(), 1U);
    ASSERT_EQ(takes.front().name, "hero");
    const auto id = database.FindRegisteredGuid(MakeEmbeddedClipPath(destination, "hero"));
    ASSERT_NE(id, kInvalidAssetGuid);
    AnimationClipAsset clip;
    ASSERT_TRUE(LoadAnimationClipForPlayback(database.Resolve(id), clip));
    EXPECT_TRUE(clip.IsSkeletal());
    EXPECT_DOUBLE_EQ(clip.durationSeconds, 1.0);
    EXPECT_FALSE(std::filesystem::exists(Scratch("hero.arig")));
    ASSERT_TRUE(queue.Enqueue(request));
    ASSERT_TRUE(queue.Tick());
    EXPECT_TRUE(queue.GetJobs().back().cacheHit);
    EXPECT_EQ(database.FindRegisteredGuid(MakeEmbeddedClipPath(destination, "hero")), id);
}

TEST_F(FbxImporterTest, NativeSourceDropPublishesLosslessAnimationOnlyWithoutCopyingSource) {
    const auto dir = std::filesystem::absolute(Scratch("source"));
    const auto content = std::filesystem::absolute(Scratch("Content"));
    std::filesystem::create_directories(dir);
    std::filesystem::create_directories(content);
    const auto source = dir / "stride.fbx";
    const std::string objects = R"(    Model: 3000, "Model::Hips", "LimbNode" {
        Version: 232
    }
    NodeAttribute: 3100, "NodeAttribute::Hips", "LimbNode" {
        TypeFlags: "Skeleton"
    }
    AnimationStack: 5000, "AnimStack::Strafe", "" {
        Properties70: {
            P: "LocalStart", "KTime", "Time", "",0
            P: "LocalStop", "KTime", "Time", "",46186158000
        }
    }
    AnimationLayer: 5100, "AnimLayer::Base", "" {
    }
)";
    const auto fixture = MakeFbx(objects, "\tC: \"OO\",5100,5000\n\tC: \"OO\",3100,3000\n\tC: \"OO\",3000,0\n");
    WriteFixture(source, fixture);
    // A typed Mesh picker must refuse an animation-only source before publishing either
    // a raw file or the wrong native asset. Skeleton/ordinary import can still accept it.
    const auto typedModel = ImportFreshNativeSource(source, content / source.filename(), content, importer, database, 2048U, true);
    EXPECT_EQ(typedModel.state, NativeSourceImportState::Failed);
    EXPECT_TRUE(database.GetRegisteredAssets().empty());
    EXPECT_FALSE(std::filesystem::exists(content / "stride.fbx"));
    EXPECT_FALSE(std::filesystem::exists(content / "stride.acast"));
    const auto output = ImportFreshNativeSource(source, content / source.filename(), content, importer, database);
    ASSERT_EQ(output.state, NativeSourceImportState::Succeeded);
    ASSERT_EQ(output.nativeFiles.size(), 1U);
    EXPECT_EQ(output.nativeFiles[0], content / "stride.acast");
    EXPECT_TRUE(std::filesystem::is_regular_file(source));
    EXPECT_EQ(std::filesystem::file_size(source), fixture.size());
    EXPECT_FALSE(std::filesystem::exists(content / "stride.fbx"));
    EXPECT_FALSE(std::filesystem::exists(content / "stride.arig"));
    const auto id = database.FindRegisteredGuid(output.nativeFiles[0]);
    ASSERT_NE(id, kInvalidAssetGuid);
    const auto payload = ReadAeFile(output.nativeFiles[0]);
    ASSERT_TRUE(payload.has_value());
    EXPECT_TRUE(IsCookedAnimationPayload(payload->second));
    AnimationClipAsset clip;
    ASSERT_TRUE(LoadAnimationClipAsset(output.nativeFiles[0], clip));
    EXPECT_DOUBLE_EQ(clip.durationSeconds, 1.0);
    EXPECT_TRUE(clip.IsSkeletal());
    const auto duplicate = ImportFreshNativeSource(source, content / source.filename(), content, importer, database);
    EXPECT_EQ(duplicate.state, NativeSourceImportState::Failed);
    EXPECT_EQ(database.FindRegisteredGuid(output.nativeFiles[0]), id);
    EXPECT_TRUE(std::filesystem::exists(source));
    EXPECT_EQ(database.GetRegisteredAssets().size(), 1U);

    // A hidden, already imported raw source cannot switch native mode into an overwrite.
    const auto raw = content / source.filename();
    ASSERT_TRUE(std::filesystem::copy_file(source, raw));
    const auto rawId = database.Register(raw);
    ASSERT_NE(rawId, kInvalidAssetGuid);
    const auto rawConflict = ImportFreshNativeSource(source, raw, content, importer, database);
    EXPECT_EQ(rawConflict.state, NativeSourceImportState::Failed);
    EXPECT_EQ(database.FindRegisteredGuid(raw), rawId);
    EXPECT_EQ(std::filesystem::file_size(raw), fixture.size());

    // Legacy editor imports produced JSON ACast. An explicit verified archive compacts it
    // losslessly, moves the duplicate outside Content, and preserves both registry IDs.
    ASSERT_TRUE(SaveAnimationClipAsset(clip, output.nativeFiles[0]));
    const auto legacy = ReadAeFile(output.nativeFiles[0]);
    ASSERT_TRUE(legacy.has_value());
    EXPECT_FALSE(IsCookedAnimationPayload(legacy->second));
    AnimationClipAsset legacyDecoded;
    ASSERT_TRUE(LoadAnimationClipAsset(output.nativeFiles[0], legacyDecoded));
    const auto registry = std::filesystem::absolute(Scratch("catalog.json"));
    ASSERT_TRUE(database.Save(registry));
    const auto archived = ArchiveVerifiedLegacyAnimationFbx(raw, content, database);
    ASSERT_EQ(archived.state, NativeSourceImportState::Succeeded);
    EXPECT_FALSE(std::filesystem::exists(raw));
    EXPECT_EQ(std::filesystem::file_size(archived.archivedSource), fixture.size());
    EXPECT_EQ(database.Resolve(rawId), archived.archivedSource);
    EXPECT_EQ(database.Resolve(id), output.nativeFiles[0]);
    EXPECT_EQ(std::filesystem::file_size(source), fixture.size());
    EXPECT_EQ(archived.archivedSource.lexically_relative(content.parent_path()).begin()->string(), "..");
    const auto compact = ReadAeFile(output.nativeFiles[0]);
    ASSERT_TRUE(compact.has_value());
    EXPECT_TRUE(IsCookedAnimationPayload(compact->second));
    AnimationClipAsset reopened;
    ASSERT_TRUE(LoadAnimationClipAsset(output.nativeFiles[0], reopened));
    EXPECT_EQ(reopened.bones, legacyDecoded.bones);
    EXPECT_EQ(reopened.rest, legacyDecoded.rest);
    EXPECT_EQ(reopened.events, legacyDecoded.events);
    AssetDatabase persisted;
    ASSERT_TRUE(persisted.Load(registry));
    EXPECT_EQ(persisted.Resolve(rawId), archived.archivedSource);
    EXPECT_EQ(persisted.Resolve(id), output.nativeFiles[0]);

    // Restore refuses to overwrite a replacement source, then succeeds after conflict removal.
    WriteFixture(raw, "replacement source");
    EXPECT_TRUE(RestoreArchivedAnimationFbx(archived.archivedSource, content, database).empty());
    EXPECT_EQ(std::filesystem::file_size(raw), std::string("replacement source").size());
    EXPECT_TRUE(std::filesystem::is_regular_file(archived.archivedSource));
    ASSERT_TRUE(std::filesystem::remove(raw));
    EXPECT_EQ(RestoreArchivedAnimationFbx(archived.archivedSource, content, database), raw);
    EXPECT_EQ(database.Resolve(rawId), raw);
    EXPECT_FALSE(std::filesystem::exists(archived.archivedSource));
    EXPECT_EQ(std::filesystem::file_size(raw), fixture.size());
    auto edited = clip;
    edited.durationSeconds += 1.0;
    ASSERT_TRUE(SaveAnimationClipAsset(edited, output.nativeFiles[0]));
    EXPECT_EQ(ArchiveVerifiedLegacyAnimationFbx(raw, content, database).state, NativeSourceImportState::Failed);
    EXPECT_TRUE(std::filesystem::is_regular_file(raw));
    ASSERT_TRUE(LoadAnimationClipAsset(output.nativeFiles[0], reopened));
    EXPECT_DOUBLE_EQ(reopened.durationSeconds, edited.durationSeconds);
    const auto editedDecoded = reopened;
    // Explicit standalone compaction is safe even for the edited native clip, but does
    // not implicitly archive a raw source whose original motion is now different.
    ASSERT_TRUE(CompactExistingLooseAnimation(output.nativeFiles[0], content));
    const auto editedCompact = ReadAeFile(output.nativeFiles[0]);
    ASSERT_TRUE(editedCompact.has_value());
    EXPECT_TRUE(IsCookedAnimationPayload(editedCompact->second));
    ASSERT_TRUE(LoadAnimationClipAsset(output.nativeFiles[0], reopened));
    EXPECT_DOUBLE_EQ(reopened.durationSeconds, edited.durationSeconds);
    EXPECT_EQ(reopened.bones, editedDecoded.bones);
    EXPECT_EQ(reopened.rest, editedDecoded.rest);
    EXPECT_EQ(database.FindRegisteredGuid(output.nativeFiles[0]), id);
    EXPECT_TRUE(std::filesystem::is_regular_file(raw));
    EXPECT_FALSE(CompactExistingLooseAnimation(source, content));
    std::error_code cleanupError;
    std::filesystem::remove(LegacyAnimationBackupRoot(content), cleanupError); // empty private test backup only
}

TEST_F(FbxImporterTest, QueueRepairsMissingMaterialWithoutChangingGuid) {
    const auto source = std::filesystem::absolute(Scratch("crate.fbx"));
    const auto destination = std::filesystem::absolute(Scratch("crate.amodel"));
    WriteFixture(source, MakeFbx(std::string(kFloorGeometry) + std::string(kTwoMaterials), kFloorConnections));
    DerivedArtifactCache cache{Scratch("cache")};
    AssetImportQueue queue{importer, database, cache};
    AssetImportRequest request;
    request.sourcePath = source;
    request.destinationPath = destination;
    request.settings = std::make_shared<ModelImportSettings>();
    ASSERT_TRUE(queue.Enqueue(request));
    ASSERT_TRUE(queue.Tick());
    ASSERT_EQ(queue.GetJobs().back().state, AssetImportJobState::Succeeded);
    MeshAsset first;
    ASSERT_TRUE(LoadMeshAsset(destination, first));
    ASSERT_FALSE(first.materialGuids.empty());
    const auto missing = database.Resolve(first.materialGuids.front());
    ASSERT_TRUE(std::filesystem::remove(missing));
    ASSERT_TRUE(queue.Enqueue(request));
    ASSERT_TRUE(queue.Tick());
    EXPECT_FALSE(queue.GetJobs().back().cacheHit);
    EXPECT_EQ(queue.GetJobs().back().state, AssetImportJobState::Succeeded);
    MeshAsset restored;
    ASSERT_TRUE(LoadMeshAsset(destination, restored));
    EXPECT_EQ(restored.materialGuids, first.materialGuids);
    MaterialAsset material;
    EXPECT_TRUE(LoadMaterialAsset(missing, material));
}

TEST_F(FbxImporterTest, FbxImportIsIdempotentAcrossReimport) {
    const std::filesystem::path source = Scratch("crate.fbx");
    const std::filesystem::path destination = Scratch("crate.asset");
    WriteFixture(source, MakeFbx(std::string(kFloorGeometry) + std::string(kTwoMaterials),
                                       kFloorConnections));
    const AssetGuid firstModel = importer.Import(source, destination, database);
    ASSERT_NE(firstModel, kInvalidAssetGuid);
    MeshAsset firstMesh;
    ASSERT_TRUE(LoadMeshAsset(destination, firstMesh));
    const std::size_t registeredAfterFirst = database.GetRegisteredAssets().size();

    const AssetGuid secondModel = importer.Import(source, destination, database);
    EXPECT_EQ(secondModel, firstModel);
    MeshAsset secondMesh;
    ASSERT_TRUE(LoadMeshAsset(destination, secondMesh));
    EXPECT_EQ(secondMesh.materialGuids, firstMesh.materialGuids) << "same paths, same GUIDs";
    EXPECT_EQ(database.GetRegisteredAssets().size(), registeredAfterFirst) << "no duplicate records";
    EXPECT_EQ(PublishedMaterials().size(), 2U) << "no duplicate files";
}

} // namespace
TEST_F(FbxImporterTest, RiggedModelReopensWithEmbeddedSkeletonAndNoSidecar) {
    const std::filesystem::path source = Scratch("hero.fbx");
    const std::filesystem::path destination = Scratch("hero.amodel");
    WriteFixture(source, MakeFbx(std::string(kFloorGeometry) + std::string(kSkinnedFloor),
                                       std::string(kFloorConnections) + std::string(kSkinnedFloorConnections)));

    const AssetGuid first = importer.Import(source, destination, database);
    ASSERT_NE(first, kInvalidAssetGuid);
    EXPECT_EQ(importer.Import(source, destination, database), first);
    EXPECT_FALSE(std::filesystem::exists(Scratch("hero.arig")));

    MeshAsset mesh;
    ASSERT_TRUE(LoadMeshAsset(destination, mesh));
    EXPECT_TRUE(mesh.IsSkinned());
    EXPECT_TRUE(IsMeshSkinningDataValid(mesh));
    ASSERT_EQ(mesh.joints.size(), 1U);
    ASSERT_FALSE(mesh.joints[0].name.empty());
    ASSERT_EQ(mesh.authoredJointRest.size(), 1U);
    EXPECT_NEAR(mesh.authoredJointRest[0].position.y, 2.0F, 1.0e-3F);
    EXPECT_NEAR(mesh.joints[0].inverseBindMatrix.m[1][3], 0.0F, 1.0e-3F);
}

TEST_F(FbxImporterTest, AStaticModelPublishesNoRig) {
    // Nothing to share: a static mesh has no bones, and writing an empty skeleton asset would only
    // teach the asset table to offer a rig with nothing in it.
    const std::filesystem::path source = Scratch("crate.fbx");
    const std::filesystem::path destination = Scratch("crate.asset");
    WriteFixture(source, MakeFbx(kFloorGeometry, kFloorConnections));

    ASSERT_NE(importer.Import(source, destination, database), kInvalidAssetGuid);
    EXPECT_FALSE(std::filesystem::exists(Scratch("crate.arig")));
}

TEST_F(FbxImporterTest, ReimportLeavesExplicitLegacySkeletonUntouched) {
    const auto source = Scratch("hero.fbx");
    const auto destination = Scratch("hero.asset");
    const auto rig = Scratch("hero.arig");
    WriteFixture(source, MakeFbx(std::string(kFloorGeometry) + std::string(kSkinnedFloor),
                                 std::string(kFloorConnections) + std::string(kSkinnedFloorConnections)));
    SkeletonAsset shared;
    shared.skeletonId = "explicit-shared-rig";
    SkeletonJoint root;
    root.name = "Root";
    shared.joints.push_back(root);
    ASSERT_TRUE(SaveSkeletonAsset(shared, rig));
    const auto rigGuid = database.Register(rig);
    ASSERT_NE(rigGuid, kInvalidAssetGuid);
    ASSERT_NE(importer.Import(source, destination, database), kInvalidAssetGuid);

    SkeletonAsset reopened;
    ASSERT_TRUE(LoadSkeletonAsset(rig, reopened));
    EXPECT_EQ(database.Resolve(rigGuid), rig);
    EXPECT_EQ(reopened.skeletonId, shared.skeletonId);
}

} // namespace AE::Asset::Tests
