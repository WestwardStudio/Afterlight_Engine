// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "plugin_service_registry.h"

namespace AE::Scene {
class IEntityManager;
} // namespace AE::Scene

namespace AE::Physics {
class IRaycastSystem;
} // namespace AE::Physics

namespace AE::Asset {
class IAssetDatabase;
class IProjectFileIndex;
} // namespace AE::Asset

namespace AE::PluginRuntime {

/// Registers the runtime's services (animation graph nodes, animation clips, the project, physics queries) into `registry`. Call before plugins load. False when
/// one of them is registered already (nothing is left half registered).
[[nodiscard]] bool RegisterRuntimePluginServices(Plugins::PluginServiceRegistry& registry);
void UnregisterRuntimePluginServices(Plugins::PluginServiceRegistry& registry);

/// Says which project `ae.project.v1` answers for (the engine's file index and asset database; both must outlive every
/// plugin). Without one, its queries find nothing.
void BindProject(const Asset::IProjectFileIndex* index, const Asset::IAssetDatabase* database);
/// Lets go of the project if `index` is the one bound.
void UnbindProject(const Asset::IProjectFileIndex* index);

/// Says which world `ae.physics.v1` answers for (the engine's entity manager and raycast system; both must outlive every
/// plugin). Without one, its queries find nothing.
void BindPhysics(Scene::IEntityManager* entities, const Physics::IRaycastSystem* raycast);
/// Lets go of the world if `entities` is the one bound.
void UnbindPhysics(const Scene::IEntityManager* entities);

} // namespace AE::PluginRuntime
