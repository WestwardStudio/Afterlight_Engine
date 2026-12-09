// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "vfx_gpu_emitter_buffers.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <iterator>
#include <unordered_set>
#include <utility>
#include <vector>

#include "logging_macros.h"

namespace AE::Render {
namespace {

template <typename T>
[[nodiscard]] std::span<const std::byte> AsBytes(const T& value) noexcept {
    return {reinterpret_cast<const std::byte*>(&value), sizeof(T)};
}

[[nodiscard]] std::span<const std::byte> AsBytes(
    const std::span<const VfxGpuParticleState> values) noexcept {
    return {reinterpret_cast<const std::byte*>(values.data()), values.size_bytes()};
}

[[nodiscard]] bool IsFiniteParams(const VfxGpuSimulationParams& params) noexcept {
    const float values[] = {
        params.deltaSeconds, params.accelerationX, params.accelerationY, params.accelerationZ,
        params.dragCoefficient, params.spawnLifetimeSeconds, params.spawnSizeX, params.spawnSizeY,
        params.spawnPositionX, params.spawnPositionY, params.spawnPositionZ, params.spawnRotationRadians,
        params.spawnVelocityX, params.spawnVelocityY, params.spawnVelocityZ,
        params.spawnSpinRadiansPerSecond, params.spawnColorR, params.spawnColorG,
        params.spawnColorB, params.spawnColorA,
    };
    return std::all_of(std::begin(values), std::end(values),
                       [](const float value) { return std::isfinite(value); });
}

} // namespace

VfxGpuEmitterBuffers::VfxGpuEmitterBuffers(IRenderDevice& device) noexcept : m_device(device) {}

bool VfxGpuEmitterBuffers::AllocateResourceSet(const std::size_t capacity, ResourceSet& outSet) {
    if (capacity == 0U || capacity > kVfxGpuMaximumParticleCapacity ||
        capacity > std::numeric_limits<std::uint64_t>::max() / sizeof(VfxGpuParticleState)) {
        return false;
    }

    const RenderDeviceCapabilities capabilities = m_device.GetCapabilities();
    if (!m_device.IsUsable() ||
        capabilities.storageBuffers == RenderFeatureSupport::Unsupported ||
        capabilities.retainedTextures == RenderFeatureSupport::Unsupported) {
        AE_WARNING("VfxGpuEmitterBuffers requires storage buffers and retained buffer leases.");
        return false;
    }

    const auto createBuffer = [this](const std::uint64_t size,
                                     const BufferUsage usage,
                                     const BufferMemory memory,
                                     const char* const label) {
        BufferDesc desc;
        desc.sizeBytes = size;
        desc.usage = usage;
        desc.memory = memory;
        desc.updateFrequency = BufferUpdateFrequency::Dynamic;
        const BufferHandle handle = m_device.CreateBuffer(desc);
        if (handle == kInvalidBufferHandle) {
            AE_WARNING("VfxGpuEmitterBuffers could not allocate {} buffer.", label);
        }
        return handle;
    };

    const std::uint64_t particleBytes =
        static_cast<std::uint64_t>(capacity) * sizeof(VfxGpuParticleState);
    outSet.particles[0] = createBuffer(particleBytes, BufferUsage::Storage,
                                       BufferMemory::DeviceLocal, "particle source");
    outSet.particles[1] = createBuffer(particleBytes, BufferUsage::Storage,
                                       BufferMemory::DeviceLocal, "particle destination");
    outSet.counters[0] = createBuffer(sizeof(VfxGpuParticleCounters), BufferUsage::Storage,
                                      BufferMemory::DeviceLocal, "source counter");
    outSet.counters[1] = createBuffer(sizeof(VfxGpuParticleCounters), BufferUsage::Storage,
                                      BufferMemory::DeviceLocal, "destination counter");
    outSet.drawCommand = createBuffer(sizeof(DrawIndexedIndirectCommand),
                                      BufferUsage::IndirectStorage, BufferMemory::DeviceLocal,
                                      "indirect draw command");
    outSet.spriteInstances = createBuffer(
        static_cast<std::uint64_t>(capacity) * sizeof(VfxSpriteGpuInstance),
        BufferUsage::Storage, BufferMemory::DeviceLocal, "GPU sprite instances");
    for (std::size_t index = 0U; index < 3U; ++index) {
        outSet.parameters[index] = createBuffer(sizeof(VfxGpuSimulationParams), BufferUsage::Storage,
                                                BufferMemory::Upload, "simulation parameter ring");
    }

    if (outSet.particles[0] == kInvalidBufferHandle ||
        outSet.particles[1] == kInvalidBufferHandle ||
        outSet.counters[0] == kInvalidBufferHandle ||
        outSet.counters[1] == kInvalidBufferHandle ||
        outSet.drawCommand == kInvalidBufferHandle ||
        outSet.spriteInstances == kInvalidBufferHandle ||
        outSet.parameters[0] == kInvalidBufferHandle ||
        outSet.parameters[1] == kInvalidBufferHandle ||
        outSet.parameters[2] == kInvalidBufferHandle) {
        DestroyUnadopted(m_device, outSet);
        return false;
    }

    std::vector<BufferHandle> ownedBuffers{
        outSet.particles[0], outSet.particles[1], outSet.counters[0], outSet.counters[1],
        outSet.drawCommand, outSet.spriteInstances, outSet.parameters[0], outSet.parameters[1], outSet.parameters[2],
    };
    outSet.lease = m_device.AdoptTransientBuffers(std::move(ownedBuffers));
    if (!outSet.lease) {
        AE_WARNING("VfxGpuEmitterBuffers could not adopt its buffers for command-buffer-safe retirement.");
        DestroyUnadopted(m_device, outSet);
        return false;
    }
    return true;
}

void VfxGpuEmitterBuffers::DestroyUnadopted(IRenderDevice& device, ResourceSet& set) noexcept {
    for (BufferHandle* const buffer : {&set.particles[0], &set.particles[1],
                                       &set.counters[0], &set.counters[1],
                                       &set.drawCommand, &set.spriteInstances, &set.parameters[0], &set.parameters[1], &set.parameters[2]}) {
        if (*buffer != kInvalidBufferHandle) {
            if (device.IsUsable()) {
                device.DestroyBuffer(*buffer);
            }
            // If the device is lost, backend teardown owns native cleanup. Never call into a
            // dead graphics context while unwinding a partially-created resource set.
            *buffer = kInvalidBufferHandle;
        }
    }
    set.lease.reset();
}

bool VfxGpuEmitterBuffers::Initialize(const std::size_t initialCapacity) {
    if (IsInitialized()) {
        return EnsureCapacity(initialCapacity);
    }
    if (initialCapacity == 0U || initialCapacity > kVfxGpuMaximumParticleCapacity) {
        ++m_diagnostics.rejectedOperations;
        return false;
    }

    std::size_t capacity = 1U;
    while (capacity < initialCapacity) {
        if (capacity > kVfxGpuMaximumParticleCapacity / 2U) {
            capacity = kVfxGpuMaximumParticleCapacity;
            break;
        }
        capacity *= 2U;
    }

    ResourceSet set;
    if (!AllocateResourceSet(capacity, set)) {
        ++m_diagnostics.rejectedOperations;
        return false;
    }

    m_particles[0] = set.particles[0];
    m_particles[1] = set.particles[1];
    m_counters[0] = set.counters[0];
    m_counters[1] = set.counters[1];
    m_drawCommand = set.drawCommand;
    m_spriteInstances = set.spriteInstances;
    m_parameters[0] = set.parameters[0];
    m_parameters[1] = set.parameters[1];
    m_parameters[2] = set.parameters[2];
    m_parameterIndex = 0U;
    m_resourceLease = std::move(set.lease);
    m_capacity = capacity;
    m_currentIndex = 0U;
    ++m_diagnostics.bufferSetAllocations;
    return true;
}

bool VfxGpuEmitterBuffers::EnsureCapacity(const std::size_t requiredCapacity) {
    if (requiredCapacity == 0U || requiredCapacity > kVfxGpuMaximumParticleCapacity) {
        ++m_diagnostics.rejectedOperations;
        return false;
    }
    if (!IsInitialized()) {
        return Initialize(requiredCapacity);
    }
    if (requiredCapacity <= m_capacity) {
        return true;
    }
    if (m_seeded) {
        ++m_diagnostics.rejectedOperations;
        AE_WARNING("VfxGpuEmitterBuffers refuses to grow after GPU ownership begins; migrate the emitter explicitly.");
        return false;
    }

    std::size_t grownCapacity = m_capacity;
    while (grownCapacity < requiredCapacity) {
        if (grownCapacity > kVfxGpuMaximumParticleCapacity / 2U) {
            grownCapacity = kVfxGpuMaximumParticleCapacity;
            break;
        }
        grownCapacity *= 2U;
    }
    if (grownCapacity < requiredCapacity) {
        ++m_diagnostics.rejectedOperations;
        return false;
    }

    ResourceSet replacement;
    if (!AllocateResourceSet(grownCapacity, replacement)) {
        ++m_diagnostics.rejectedOperations;
        return false;
    }

    // The old generation is not destroyed here. Command buffers that used it retain its lease;
    // once their submissions complete/discard, the RHI retires the old buffers on the owner thread.
    m_particles[0] = replacement.particles[0];
    m_particles[1] = replacement.particles[1];
    m_counters[0] = replacement.counters[0];
    m_counters[1] = replacement.counters[1];
    m_drawCommand = replacement.drawCommand;
    m_spriteInstances = replacement.spriteInstances;
    m_parameters[0] = replacement.parameters[0];
    m_parameters[1] = replacement.parameters[1];
    m_parameters[2] = replacement.parameters[2];
    m_parameterIndex = 0U;
    m_resourceLease = std::move(replacement.lease);
    m_capacity = grownCapacity;
    m_currentIndex = 0U;
    m_seeded = false;
    m_parametersUploaded = false;
    m_nextParticleId = 0U;
    m_pendingSpawnCount = 0U;
    ++m_diagnostics.bufferSetAllocations;
    return true;
}

bool VfxGpuEmitterBuffers::ValidateParticle(const VfxGpuParticleState& particle) const noexcept {
    const float values[] = {
        particle.positionX, particle.positionY, particle.positionZ, particle.ageSeconds,
        particle.velocityX, particle.velocityY, particle.velocityZ, particle.lifetimeSeconds,
        particle.colorR, particle.colorG, particle.colorB, particle.colorA,
        particle.sizeX, particle.sizeY, particle.rotationRadians, particle.spinRadiansPerSecond,
    };
    return std::all_of(std::begin(values), std::end(values),
                       [](const float value) { return std::isfinite(value); }) &&
           particle.ageSeconds >= 0.0F && particle.lifetimeSeconds > 0.0F &&
           particle.sizeX >= 0.0F && particle.sizeY >= 0.0F &&
           (particle.flags & kVfxGpuParticleAlive) != 0U;
}

bool VfxGpuEmitterBuffers::UploadInitialState(
    const std::span<const VfxGpuParticleState> particles) {
    std::uint32_t nextParticleId = 0U;
    for (const VfxGpuParticleState& particle : particles) {
        if (particle.id == std::numeric_limits<std::uint32_t>::max()) {
            ++m_diagnostics.rejectedOperations;
            return false;
        }
        nextParticleId = std::max(nextParticleId, particle.id + 1U);
    }
    return UploadInitialState(particles, nextParticleId);
}

bool VfxGpuEmitterBuffers::UploadInitialState(
    const std::span<const VfxGpuParticleState> particles,
    const std::uint32_t nextParticleId) {
    if (particles.size() > kVfxGpuMaximumParticleCapacity) {
        ++m_diagnostics.rejectedOperations;
        return false;
    }
    if (!IsInitialized() && !Initialize(std::max<std::size_t>(particles.size(), 1U))) {
        return false;
    }
    if (particles.size() > m_capacity && !EnsureCapacity(particles.size())) {
        return false;
    }

    std::unordered_set<std::uint32_t> uniqueIds;
    uniqueIds.reserve(particles.size());
    std::uint32_t minimumNextParticleId = 0U;
    for (const VfxGpuParticleState& particle : particles) {
        if (!ValidateParticle(particle) || !uniqueIds.insert(particle.id).second ||
            particle.id == std::numeric_limits<std::uint32_t>::max()) {
            ++m_diagnostics.rejectedOperations;
            return false;
        }
        minimumNextParticleId = std::max(minimumNextParticleId, particle.id + 1U);
    }
    // A stale cursor could let a future GPU spawn reuse an ID that is still alive.
    if (nextParticleId < minimumNextParticleId) {
        ++m_diagnostics.rejectedOperations;
        AE_WARNING("VfxGpuEmitterBuffers rejected a particle snapshot with a regressing particle-ID cursor.");
        return false;
    }

    const VfxGpuParticleCounters sourceCounters{
        static_cast<std::uint32_t>(particles.size()), nextParticleId, 0U, 0U};
    const VfxGpuParticleCounters destinationCounters{};
    DrawIndexedIndirectCommand drawCommand{};
    drawCommand.indexCount = 6U;
    drawCommand.instanceCount = 0U;

    if (!m_device.UpdateBuffer(m_particles[m_currentIndex], AsBytes(particles)) ||
        !m_device.UpdateBuffer(m_counters[m_currentIndex], AsBytes(sourceCounters)) ||
        !m_device.UpdateBuffer(m_counters[1U - m_currentIndex], AsBytes(destinationCounters)) ||
        !m_device.UpdateBuffer(m_drawCommand, AsBytes(drawCommand))) {
        ++m_diagnostics.rejectedOperations;
        m_seeded = false;
        AE_WARNING("VfxGpuEmitterBuffers failed to upload the initial particle snapshot.");
        return false;
    }

    m_seeded = true;
    m_parametersUploaded = false;
    m_nextParticleId = nextParticleId;
    m_pendingSpawnCount = 0U;
    ++m_diagnostics.seedUploads;
    return true;
}

bool VfxGpuEmitterBuffers::UploadParameters(const VfxGpuSimulationParams& params) {
    if (!IsInitialized() || !m_seeded || !IsFiniteParams(params) ||
        params.deltaSeconds < 0.0F || params.deltaSeconds > 0.1F ||
        params.dragCoefficient < 0.0F || params.spawnLifetimeSeconds <= 0.0F ||
        params.spawnSizeX < 0.0F || params.spawnSizeY < 0.0F ||
        params.spawnCount > m_capacity ||
        params.spawnCount > std::numeric_limits<std::uint32_t>::max() - m_nextParticleId ||
        (params.maxParticles != 0U && params.maxParticles > m_capacity)) {
        m_parametersUploaded = false;
        ++m_diagnostics.rejectedOperations;
        return false;
    }

    VfxGpuSimulationParams safeParams = params;
    if (safeParams.maxParticles == 0U) {
        safeParams.maxParticles = static_cast<std::uint32_t>(m_capacity);
    }
    if (safeParams.spawnCount > safeParams.maxParticles) {
        m_parametersUploaded = false;
        ++m_diagnostics.rejectedOperations;
        return false;
    }

    if (!m_device.UpdateBuffer(m_parameters[m_parameterIndex], AsBytes(safeParams))) {
        m_parametersUploaded = false;
        ++m_diagnostics.rejectedOperations;
        return false;
    }
    m_parametersUploaded = true;
    m_pendingSpawnCount = safeParams.spawnCount;
    ++m_diagnostics.parameterUploads;
    return true;
}

bool VfxGpuEmitterBuffers::RecordStep(ICommandBuffer& commands,
                                      ComputeSystem& computeSystem,
                                      const PipelineHandle clearProgram,
                                      const PipelineHandle simulationProgram) {
    if (!IsInitialized() || !m_seeded || !m_parametersUploaded || clearProgram == simulationProgram ||
        !computeSystem.IsProgramLive(clearProgram) ||
        !computeSystem.IsProgramLive(simulationProgram) ||
        computeSystem.GetQueuedDispatchCount() != 0U) {
        ++m_diagnostics.rejectedOperations;
        return false;
    }

    ComputeDispatchDesc clearDispatch;
    clearDispatch.program = clearProgram;
    clearDispatch.storageBuffers = {
        {GetCurrentCounterBuffer(), 0U},
        {GetNextCounterBuffer(), 1U},
        {m_drawCommand, 2U},
    };
    if (!computeSystem.EnqueueDispatch(clearDispatch)) {
        ++m_diagnostics.rejectedOperations;
        return false;
    }

    ComputeDispatchDesc simulationDispatch;
    simulationDispatch.program = simulationProgram;
    simulationDispatch.groupCountX = static_cast<std::uint32_t>(
        (m_capacity * 2U + kVfxGpuParticleWorkgroupSize - 1U) / kVfxGpuParticleWorkgroupSize);
    simulationDispatch.storageBuffers = {
        {GetCurrentParticleBuffer(), 0U},
        {GetNextParticleBuffer(), 1U},
        {GetCurrentCounterBuffer(), 2U},
        {GetNextCounterBuffer(), 3U},
        {m_drawCommand, 4U},
        {m_parameters[m_parameterIndex], 5U},
        {m_spriteInstances, 6U},
    };
    if (!computeSystem.EnqueueDispatch(simulationDispatch)) {
        computeSystem.ClearQueue();
        ++m_diagnostics.rejectedOperations;
        return false;
    }

    if (!RetainIn(commands)) {
        computeSystem.ClearQueue();
        ++m_diagnostics.rejectedOperations;
        return false;
    }

    const std::size_t recorded = computeSystem.ExecuteQueuedDispatches(commands);
    if (recorded != 2U) {
        computeSystem.ClearQueue();
        ++m_diagnostics.rejectedOperations;
        return false;
    }

    // Dispatches are recorded in order on the frame command buffer. The next frame therefore
    // consumes this frame's destination even on retained backends whose GPU replay is deferred.
    m_currentIndex = 1U - m_currentIndex;
    m_nextParticleId += m_pendingSpawnCount;
    m_pendingSpawnCount = 0U;
    m_parametersUploaded = false;
    m_parameterIndex = (m_parameterIndex + 1U) % 3U;
    ++m_diagnostics.dispatchesRecorded;
    return true;
}

bool VfxGpuEmitterBuffers::RetainIn(ICommandBuffer& commands) const {
    if (!m_resourceLease) {
        return false;
    }
    commands.RetainResources(m_resourceLease);
    return true;
}

BufferHandle VfxGpuEmitterBuffers::GetCurrentParticleBuffer() const noexcept {
    return m_particles[m_currentIndex];
}

BufferHandle VfxGpuEmitterBuffers::GetNextParticleBuffer() const noexcept {
    return m_particles[1U - m_currentIndex];
}

BufferHandle VfxGpuEmitterBuffers::GetCurrentCounterBuffer() const noexcept {
    return m_counters[m_currentIndex];
}

BufferHandle VfxGpuEmitterBuffers::GetNextCounterBuffer() const noexcept {
    return m_counters[1U - m_currentIndex];
}


} // namespace AE::Render
