// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "ae_animation.h"
#include "ae_character.h"
#include "ae_commands.h"
#include "ae_graph.h"
#include "ae_physics.h"
#include "ae_project.h"
#include "ae_update.h"

namespace AE::PluginRuntime {

/// The service table; lives for the whole run.
[[nodiscard]] const AeGraphService* GraphServiceTable() noexcept;
[[nodiscard]] const AeAnimationService* AnimationServiceTable() noexcept;
[[nodiscard]] const AeProjectService* ProjectServiceTable() noexcept;
[[nodiscard]] const AePhysicsService* PhysicsServiceTable() noexcept;
[[nodiscard]] const AeCharacterService* CharacterServiceTable() noexcept;
[[nodiscard]] const AeUpdateService* UpdateServiceTable() noexcept;
[[nodiscard]] const AeCommandsService* CommandsServiceTable() noexcept;

} // namespace AE::PluginRuntime
