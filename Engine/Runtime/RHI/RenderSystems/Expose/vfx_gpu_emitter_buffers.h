// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

#include "compute_system.h"
#include "vfx_draw_list.h"
#include "i_render_device.h"

namespace AE::Render {

inline constexpr std::uint32_t kVfxGpuParticleAlive = 1U;
inline constexpr std::uint32_t kVfxGpuParticleWorkgroupSize = 64U;
inline constexpr std::size_t kVfxGpuMaximumParticleCapacity = 1'000'000U;

/// Version-1 VFX simulation ABI. Five std430 vec4/uvec4 lanes (80 bytes):
/// position+age, velocity+lifetime, color, size+rotation+spin, id+seed+flags+reserved.
/// Do not replace scalar lanes with C++ Vector3/Color types; their alignment is not this ABI.
struct alignas(16) VfxGpuParticleState final {
    float positionX = 0.0F;
    float positionY = 0.0F;
    float positionZ = 0.0F;
    float ageSeconds = 0.0F;

    float velocityX = 0.0F;
    float velocityY = 0.0F;
    float velocityZ = 0.0F;
    float lifetimeSeconds = 1.0F;

    float colorR = 1.0F;
    float colorG = 1.0F;
    float colorB = 1.0F;
    float colorA = 1.0F;

    float sizeX = 1.0F;
    float sizeY = 1.0F;
    float rotationRadians = 0.0F;
    float spinRadiansPerSecond = 0.0F;

    std::uint32_t id = 0U;
    std::uint32_t seed = 0U;
    std::uint32_t flags = kVfxGpuParticleAlive;
    std::uint32_t reserved = 0U;

    [[nodiscard]] bool operator==(const VfxGpuParticleState&) const = default;
};

static_assert(sizeof(VfxGpuParticleState) == 80U);
static_assert(alignof(VfxGpuParticleState) == 16U);
static_assert(offsetof(VfxGpuParticleState, velocityX) == 16U);
static_assert(offsetof(VfxGpuParticleState, colorR) == 32U);
static_assert(offsetof(VfxGpuParticleState, sizeX) == 48U);
static_assert(offsetof(VfxGpuParticleState, id) == 64U);

/// std430 uvec4 counter block. liveCount is GPU-owned after the first recorded step.
struct alignas(16) VfxGpuParticleCounters final {
    std::uint32_t liveCount = 0U;
    std::uint32_t nextParticleId = 0U;
    std::uint32_t spawnOverflowCount = 0U;
    std::uint32_t reserved = 0U;
};

static_assert(sizeof(VfxGpuParticleCounters) == 16U);
static_assert(alignof(VfxGpuParticleCounters) == 16U);

/// Version-1 std430 parameter block: five vec4 float lanes and one uvec4 lane (96 bytes).
struct alignas(16) VfxGpuSimulationParams final {
    float deltaSeconds = 0.0F;
    float accelerationX = 0.0F;
    float accelerationY = 0.0F;
    float accelerationZ = 0.0F;

    float dragCoefficient = 0.0F;
    float spawnLifetimeSeconds = 1.0F;
    float spawnSizeX = 1.0F;
    float spawnSizeY = 1.0F;

    float spawnPositionX = 0.0F;
    float spawnPositionY = 0.0F;
    float spawnPositionZ = 0.0F;
    float spawnRotationRadians = 0.0F;

    float spawnVelocityX = 0.0F;
    float spawnVelocityY = 0.0F;
    float spawnVelocityZ = 0.0F;
    float spawnSpinRadiansPerSecond = 0.0F;

    float spawnColorR = 1.0F;
    float spawnColorG = 1.0F;
    float spawnColorB = 1.0F;
    float spawnColorA = 1.0F;

    std::uint32_t spawnCount = 0U;
    std::uint32_t maxParticles = 0U;
    std::uint32_t randomSeed = 1U;
    std::uint32_t flags = 0U;
};

static_assert(sizeof(VfxGpuSimulationParams) == 96U);
static_assert(alignof(VfxGpuSimulationParams) == 16U);
static_assert(offsetof(VfxGpuSimulationParams, spawnCount) == 80U);

struct VfxGpuEmitterBufferDiagnostics final {
    std::uint32_t bufferSetAllocations = 0U;
    std::uint32_t seedUploads = 0U;
    std::uint32_t parameterUploads = 0U;
    std::uint32_t dispatchesRecorded = 0U;
    std::uint32_t rejectedOperations = 0U;
};

/// Persistent GPU resource set for one VFX emitter.
///
/// Binding contract for the first GPU simulation kernel:
///   0 source particle states (readonly Storage)
///   1 destination particle states (writeonly Storage)
///   2 source counters (readonly Storage)
///   3 destination counters (read/write Storage)
///   4 indexed-indirect sprite draw command (IndirectStorage)
///   5 simulation parameters (readonly Storage)
///   6 compacted VfxSpriteGpuInstance output (writeonly Storage)
/// The clear program binds source counters at slot 0, destination counters at slot 1, and the indirect draw command at slot 2.
///
/// This class owns resource lifetime and dispatch recording, not the simulation policy or shader.
/// The caller must compile/validate a real kernel for this ABI and must call RetainIn() on every
/// command buffer that references the resources. No per-frame particle readback is performed.
class VfxGpuEmitterBuffers final {
public:
    explicit VfxGpuEmitterBuffers(IRenderDevice& device) noexcept;
    ~VfxGpuEmitterBuffers() = default;

    VfxGpuEmitterBuffers(const VfxGpuEmitterBuffers&) = delete;
    VfxGpuEmitterBuffers& operator=(const VfxGpuEmitterBuffers&) = delete;
    VfxGpuEmitterBuffers(VfxGpuEmitterBuffers&&) = delete;
    VfxGpuEmitterBuffers& operator=(VfxGpuEmitterBuffers&&) = delete;

    /// Allocates both particle ping-pong buffers, both counter buffers, a three-slot parameter
    /// upload ring, and the indirect draw command. Requires storage buffers and retained buffer leases.
    [[nodiscard]] bool Initialize(std::size_t initialCapacity);
    /// Grows only before initial GPU ownership transfer. Growth after seeding is refused rather
    /// than silently dropping GPU-owned particles; callers must perform an explicit migration.
    [[nodiscard]] bool EnsureCapacity(std::size_t requiredCapacity);

    /// One-time CPU->GPU ownership handoff. Uploads the initial particle snapshot and counters;
    /// subsequent simulation frames must use RecordStep(), not upload particle arrays again.
    [[nodiscard]] bool UploadInitialState(std::span<const VfxGpuParticleState> particles);
    /// Variant used by CPU migration to preserve the emitter's monotonic particle-ID cursor.
    [[nodiscard]] bool UploadInitialState(std::span<const VfxGpuParticleState> particles,
                                          std::uint32_t nextParticleId);
    [[nodiscard]] bool UploadParameters(const VfxGpuSimulationParams& params);

    /// Records one compute step into the caller's existing command buffer. The compute program
    /// must implement the binding contract above and write the destination counter/draw command.
    /// The ping-pong roles advance only after the dispatch was successfully recorded.
    [[nodiscard]] bool RecordStep(ICommandBuffer& commands,
                                  ComputeSystem& computeSystem,
                                  PipelineHandle clearProgram, PipelineHandle simulationProgram);

    /// Keeps the current resource generation alive until this command buffer is completed/discarded.
    [[nodiscard]] bool RetainIn(ICommandBuffer& commands) const;

    [[nodiscard]] bool IsInitialized() const noexcept { return m_resourceLease != nullptr; }
    [[nodiscard]] bool HasSeedState() const noexcept { return m_seeded; }
    [[nodiscard]] std::size_t GetCapacity() const noexcept { return m_capacity; }
    [[nodiscard]] BufferHandle GetCurrentParticleBuffer() const noexcept;
    [[nodiscard]] BufferHandle GetNextParticleBuffer() const noexcept;
    [[nodiscard]] BufferHandle GetCurrentCounterBuffer() const noexcept;
    [[nodiscard]] BufferHandle GetNextCounterBuffer() const noexcept;
    [[nodiscard]] BufferHandle GetIndirectDrawCommandBuffer() const noexcept { return m_drawCommand; }
    [[nodiscard]] BufferHandle GetSpriteInstanceBuffer() const noexcept { return m_spriteInstances; }
    [[nodiscard]] std::shared_ptr<void> GetResourceLease() const noexcept { return m_resourceLease; }
    [[nodiscard]] BufferHandle GetParameterBuffer() const noexcept { return m_parameters[m_parameterIndex]; }
    [[nodiscard]] const VfxGpuEmitterBufferDiagnostics& GetDiagnostics() const noexcept {
        return m_diagnostics;
    }

private:
    struct ResourceSet final {
        BufferHandle particles[2]{kInvalidBufferHandle, kInvalidBufferHandle};
        BufferHandle counters[2]{kInvalidBufferHandle, kInvalidBufferHandle};
        BufferHandle drawCommand = kInvalidBufferHandle;
        BufferHandle spriteInstances = kInvalidBufferHandle;
        BufferHandle parameters[3]{kInvalidBufferHandle, kInvalidBufferHandle, kInvalidBufferHandle};
        std::shared_ptr<void> lease;
    };

    [[nodiscard]] bool AllocateResourceSet(std::size_t capacity, ResourceSet& outSet);
    static void DestroyUnadopted(IRenderDevice& device, ResourceSet& set) noexcept;
    [[nodiscard]] bool ValidateParticle(const VfxGpuParticleState& particle) const noexcept;

    IRenderDevice& m_device;
    BufferHandle m_particles[2]{kInvalidBufferHandle, kInvalidBufferHandle};
    BufferHandle m_counters[2]{kInvalidBufferHandle, kInvalidBufferHandle};
    BufferHandle m_drawCommand = kInvalidBufferHandle;
    BufferHandle m_spriteInstances = kInvalidBufferHandle;
    BufferHandle m_parameters[3]{kInvalidBufferHandle, kInvalidBufferHandle, kInvalidBufferHandle};
    std::uint32_t m_parameterIndex = 0U;
    std::shared_ptr<void> m_resourceLease;
    std::size_t m_capacity = 0U;
    std::uint32_t m_currentIndex = 0U;
    bool m_seeded = false;
    bool m_parametersUploaded = false;
    std::uint32_t m_nextParticleId = 0U;
    std::uint32_t m_pendingSpawnCount = 0U;
    VfxGpuEmitterBufferDiagnostics m_diagnostics{};
};

} // namespace AE::Render
