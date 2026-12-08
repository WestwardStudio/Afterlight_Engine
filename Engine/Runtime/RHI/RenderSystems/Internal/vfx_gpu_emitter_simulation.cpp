// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "vfx_gpu_emitter_simulation.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "logging_macros.h"
#include "vfx_gpu_compute_shaders.h"
#include "particle_render_bridge.h"

namespace AE::Render {

VfxGpuEmitterSimulation::VfxGpuEmitterSimulation(IRenderDevice& device,
                                                 ComputeSystem& computeSystem) noexcept
    : m_device(device), m_computeSystem(computeSystem), m_ownedBuffers(device),
      m_buffers(&m_ownedBuffers) {}

VfxGpuEmitterSimulation::VfxGpuEmitterSimulation(IRenderDevice& device,
                                                 ComputeSystem& computeSystem,
                                                 VfxGpuEmitterBuffers& buffers) noexcept
    : m_device(device), m_computeSystem(computeSystem), m_ownedBuffers(device),
      m_buffers(&buffers) {}

VfxGpuEmitterSimulation::~VfxGpuEmitterSimulation() {
    DestroyPrograms();
}

bool VfxGpuEmitterSimulation::Initialize(const std::size_t initialCapacity,
                                         std::string* const outInfoLog) {
    if (IsReady()) {
        return m_buffers->EnsureCapacity(initialCapacity);
    }

    const RenderDeviceCapabilities capabilities = m_device.GetCapabilities();
    if (!m_device.IsUsable() || !m_device.GetBackendName().starts_with("OpenGL") ||
        capabilities.storageBuffers != RenderFeatureSupport::Native ||
        capabilities.retainedTextures != RenderFeatureSupport::Native) {
        const std::string message =
            "VFX GPU simulation currently requires desktop OpenGL 4.3+ with native storage "
            "buffers and retained buffer leases; this backend must use CPU fallback.";
        if (outInfoLog != nullptr) {
            *outInfoLog = message;
        }
        AE_WARNING("VfxGpuEmitterSimulation: {}", message);
        return false;
    }

    ComputeProgramDesc clearDesc;
    clearDesc.sourceCode = std::string(Shader::VfxGpu::kClearCounters);
    clearDesc.debugName = "VfxParticleCounterClear";
    m_clearProgram = m_computeSystem.CreateProgram(clearDesc, outInfoLog);
    if (m_clearProgram == kInvalidPipelineHandle) {
        return false;
    }

    ComputeProgramDesc simulationDesc;
    simulationDesc.sourceCode = std::string(Shader::VfxGpu::kSimulate);
    simulationDesc.debugName = "VfxParticleSimulation";
    m_simulationProgram = m_computeSystem.CreateProgram(simulationDesc, outInfoLog);
    if (m_simulationProgram == kInvalidPipelineHandle) {
        DestroyPrograms();
        return false;
    }

    if (!m_buffers->IsInitialized() && !m_buffers->Initialize(initialCapacity)) {
        DestroyPrograms();
        if (outInfoLog != nullptr) {
            *outInfoLog = "VFX GPU emitter storage allocation failed; keep this emitter on CPU.";
        }
        return false;
    }
    return true;
}

bool VfxGpuEmitterSimulation::IsReady() const noexcept {
    return m_device.IsUsable() && m_clearProgram != kInvalidPipelineHandle &&
           m_simulationProgram != kInvalidPipelineHandle &&
           m_computeSystem.IsProgramLive(m_clearProgram) &&
           m_computeSystem.IsProgramLive(m_simulationProgram) &&
           m_buffers->IsInitialized();
}

bool VfxGpuEmitterSimulation::Seed(
    const std::span<const VfxGpuParticleState> particles) {
    m_stepRecordedThisFrame = false;
    if (!IsReady() || !m_buffers->UploadInitialState(particles)) {
        return false;
    }
    m_scheduleState = {};
    m_pendingScheduleState = {};
    return true;
}

bool VfxGpuEmitterSimulation::SeedFromCpuState(
    const VFX::VfxEmitterState& state, std::string* const outInfoLog) {
    std::vector<VfxGpuParticleState> particles;
    std::string validationError;
    if (!ParticleRenderBridge::BuildGpuParticleSeed(state, particles, &validationError)) {
        if (outInfoLog != nullptr) {
            *outInfoLog = std::move(validationError);
        }
        return false;
    }
    if (!Seed(particles)) {
        if (outInfoLog != nullptr) {
            *outInfoLog = "GPU emitter rejected the validated CPU particle snapshot.";
        }
        return false;
    }
    if (outInfoLog != nullptr) {
        outInfoLog->clear();
    }
    return true;
}

bool VfxGpuEmitterSimulation::AppendDrawBatch(VfxDrawList& drawList,
                                                    VfxSpriteBatch appearance) {
    if (!IsReady() || !m_buffers->HasSeedState() || !m_stepRecordedThisFrame ||
        appearance.blend < 0 || appearance.blend > 2) {
        return false;
    }

    // GPU-owned particles do not carry CPU staging arrays. The shader writes its compacted
    // VfxSpriteGpuInstance records and indirect instance count directly into these buffers.
    appearance.instances.clear();
    appearance.sortDepths.clear();

    VfxGpuSpriteBatch batch;
    batch.appearance = std::move(appearance);
    batch.spriteInstanceBuffer = m_buffers->GetSpriteInstanceBuffer();
    batch.indirectDrawCommandBuffer = m_buffers->GetIndirectDrawCommandBuffer();
    batch.resourceLease = m_buffers->GetResourceLease();
    if (batch.spriteInstanceBuffer == kInvalidBufferHandle ||
        batch.indirectDrawCommandBuffer == kInvalidBufferHandle || !batch.resourceLease) {
        return false;
    }
    drawList.gpuSpriteBatches.push_back(std::move(batch));
    m_stepRecordedThisFrame = false;
    return true;
}

bool VfxGpuEmitterSimulation::Step(ICommandBuffer& commands,
                                   const VfxGpuSimulationParams& params) {
    m_stepRecordedThisFrame = false;
    if (!IsReady() || !m_buffers->UploadParameters(params)) {
        return false;
    }
    m_stepRecordedThisFrame =
        m_buffers->RecordStep(commands, m_computeSystem, m_clearProgram, m_simulationProgram);
    return m_stepRecordedThisFrame;
}

bool VfxGpuEmitterSimulation::StepScheduled(
    ICommandBuffer& commands,
    const VFX::VfxInstance& instance,
    const std::size_t emitterIndex,
    const float deltaSeconds,
    const float effectiveSpawnScale,
    std::string* const outInfoLog) {
    if (outInfoLog != nullptr) outInfoLog->clear();
    if (!IsReady() || !m_buffers->HasSeedState() || !instance.IsInitialized() ||
        emitterIndex >= instance.GetEmitterCount()) {
        if (outInfoLog != nullptr) {
            *outInfoLog = "Scheduled GPU VFX step requires ready seeded resources and a valid initialized emitter.";
        }
        return false;
    }

    const VFX::ParticleProgram& program = instance.GetProgram(emitterIndex);
    const VFX::VfxEmitterState& cpuState = instance.GetEmitterState(emitterIndex);
    m_pendingScheduleState = m_scheduleState;

    std::uint32_t spawnCount = 0U;
    if (!BuildVfxGpuSpawnSchedule(
            program, cpuState, deltaSeconds, instance.GetDuration(), instance.IsLooping(),
            instance.IsStopped() || cpuState.completed, effectiveSpawnScale,
            instance.GetParameters(), m_pendingScheduleState, spawnCount, outInfoLog)) {
        return false;
    }

    VfxGpuSimulationParams params{};
    if (!BuildVfxGpuSimulationParams(
            program, deltaSeconds, params, outInfoLog, instance.GetInstanceSeed(), spawnCount)) {
        return false;
    }
    if (!Step(commands, params)) {
        if (outInfoLog != nullptr) {
            *outInfoLog = "GPU VFX scheduled step could not upload parameters or record compute dispatches.";
        }
        return false;
    }

    std::swap(m_scheduleState, m_pendingScheduleState);
    if (outInfoLog != nullptr) outInfoLog->clear();
    return true;
}

bool VfxGpuEmitterSimulation::EnsureCapacity(const std::size_t capacity) {
    if (!IsReady()) {
        return false;
    }
    return m_buffers->EnsureCapacity(capacity);
}

BufferHandle VfxGpuEmitterSimulation::GetParticleBuffer() const noexcept {
    return m_buffers->GetCurrentParticleBuffer();
}

BufferHandle VfxGpuEmitterSimulation::GetIndirectDrawCommandBuffer() const noexcept {
    return m_buffers->GetIndirectDrawCommandBuffer();
}

BufferHandle VfxGpuEmitterSimulation::GetSpriteInstanceBuffer() const noexcept {
    return m_buffers->GetSpriteInstanceBuffer();
}

BufferHandle VfxGpuEmitterSimulation::GetCounterBuffer() const noexcept {
    return m_buffers->GetCurrentCounterBuffer();
}

std::size_t VfxGpuEmitterSimulation::GetCapacity() const noexcept {
    return m_buffers->GetCapacity();
}

const VfxGpuEmitterBufferDiagnostics& VfxGpuEmitterSimulation::GetDiagnostics() const noexcept {
    return m_buffers->GetDiagnostics();
}

bool VfxGpuEmitterSimulation::NeedsCompletionReadback(
    const VFX::VfxInstance& instance, const std::size_t emitterIndex) const noexcept {
    if (emitterIndex >= instance.GetEmitterCount()) {
        return false;
    }
    if (instance.IsStopped()) {
        return true;
    }
    return !instance.IsLooping() && m_scheduleState.initialized &&
           std::isfinite(instance.GetDuration()) &&
           m_scheduleState.emitterAgeSeconds >= std::max(0.0F, instance.GetDuration());
}

void VfxGpuEmitterSimulation::DestroyPrograms() noexcept {
    if (m_clearProgram != kInvalidPipelineHandle) {
        m_computeSystem.DestroyProgram(m_clearProgram);
        m_clearProgram = kInvalidPipelineHandle;
    }
    if (m_simulationProgram != kInvalidPipelineHandle) {
        m_computeSystem.DestroyProgram(m_simulationProgram);
        m_simulationProgram = kInvalidPipelineHandle;
    }
}

} // namespace AE::Render
