// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "vfx_gpu_emitter_buffers.h"
#include "vfx_instance.h"

namespace AE::Render {

/// Persistent emitter clock and fractional Spawn Rate carry for GPU-owned emitters.
struct VfxGpuEmitterScheduleState final {
    struct AgeSlice final { float start = 0.0F; float end = 0.0F; };
    float emitterAgeSeconds = 0.0F;
    std::vector<double> spawnCarry;
    std::vector<double> pendingSpawnCarry;
    std::vector<AgeSlice> activeAgeSlices;
    bool initialized = false;
};


/// First executable GPU-resident VFX emitter slice.
///
/// This backend currently targets desktop OpenGL 4.3+ only. Other backends (including Vulkan
/// until baked SPIR-V for these exact kernels is available) must keep using the CPU VFX path.
/// The compute path supports basic integration, drag, lifetime culling, compaction and GPU spawn
/// from one constant spawn record. It is not yet the full ParticleProgram/module-graph backend.
class VfxGpuEmitterSimulation final {
public:
    /// Owns a private buffer set. Use for standalone GPU simulations and tests.
    VfxGpuEmitterSimulation(IRenderDevice& device, ComputeSystem& computeSystem) noexcept;
    /// Binds dispatch to a resource set retained by VfxGpuEmitterResourceStore.
    /// The referenced buffers must outlive this simulation object.
    VfxGpuEmitterSimulation(IRenderDevice& device, ComputeSystem& computeSystem,
                            VfxGpuEmitterBuffers& buffers) noexcept;
    ~VfxGpuEmitterSimulation();

    VfxGpuEmitterSimulation(const VfxGpuEmitterSimulation&) = delete;
    VfxGpuEmitterSimulation& operator=(const VfxGpuEmitterSimulation&) = delete;

    [[nodiscard]] bool Initialize(std::size_t initialCapacity, std::string* outInfoLog = nullptr);
    [[nodiscard]] bool IsReady() const noexcept;

    /// One-time ownership handoff from the CPU VFX state. Subsequent Step() calls never upload
    /// particle arrays or read particle state back to the CPU.
    [[nodiscard]] bool Seed(std::span<const VfxGpuParticleState> particles);

    /// Validates and transfers the CPU VFX emitter's live SoA state into the GPU ABI once.
    [[nodiscard]] bool SeedFromCpuState(const VFX::VfxEmitterState& state,
                                        std::string* outInfoLog = nullptr);

    /// Appends a GPU-owned sprite batch to the frame draw list. Record Step() earlier in the same
    /// command buffer before the renderer consumes this draw list.
    [[nodiscard]] bool AppendDrawBatch(VfxDrawList& drawList, VfxSpriteBatch appearance);

    /// Uploads only the small per-frame parameter block, then records counter reset + simulation
    /// dispatches into the caller's existing frame command buffer.
    [[nodiscard]] bool Step(ICommandBuffer& commands, const VfxGpuSimulationParams& params);

    /// Schedules Spawn Rate/Burst from the emitter program and records its GPU simulation step.
    /// Scheduler state commits only when parameter upload and command recording succeed.
    [[nodiscard]] bool StepScheduled(
        ICommandBuffer& commands,
        const VFX::VfxInstance& instance,
        std::size_t emitterIndex,
        float deltaSeconds,
        float effectiveSpawnScale = 1.0F,
        std::string* outInfoLog = nullptr);

    /// Capacity may be increased only before Seed(); after GPU ownership transfer, use an
    /// explicit state migration rather than discarding the live buffer contents.
    [[nodiscard]] bool EnsureCapacity(std::size_t capacity);
    [[nodiscard]] BufferHandle GetParticleBuffer() const noexcept;
    [[nodiscard]] BufferHandle GetIndirectDrawCommandBuffer() const noexcept;
    [[nodiscard]] BufferHandle GetSpriteInstanceBuffer() const noexcept;
    [[nodiscard]] BufferHandle GetCounterBuffer() const noexcept;
    [[nodiscard]] std::size_t GetCapacity() const noexcept;
    [[nodiscard]] const VfxGpuEmitterBufferDiagnostics& GetDiagnostics() const noexcept;
    /// True when spawning has ended and a cold counter readback can determine final completion.
    [[nodiscard]] bool NeedsCompletionReadback(const VFX::VfxInstance& instance,
                                               std::size_t emitterIndex) const noexcept;
    [[nodiscard]] VfxGpuEmitterBuffers& GetBuffers() noexcept { return *m_buffers; }
    [[nodiscard]] const VfxGpuEmitterBuffers& GetBuffers() const noexcept { return *m_buffers; }

private:
    void DestroyPrograms() noexcept;

    IRenderDevice& m_device;
    ComputeSystem& m_computeSystem;
    VfxGpuEmitterBuffers m_ownedBuffers;
    VfxGpuEmitterBuffers* m_buffers = nullptr;
    PipelineHandle m_clearProgram = kInvalidPipelineHandle;
    PipelineHandle m_simulationProgram = kInvalidPipelineHandle;
    bool m_stepRecordedThisFrame = false;
    VfxGpuEmitterScheduleState m_scheduleState;
    VfxGpuEmitterScheduleState m_pendingScheduleState;
};

} // namespace AE::Render
