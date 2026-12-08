// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace AE::VFX {

/// Authoritative simulator for one emitter. Transitional states deliberately have no
/// simulation owner, preventing CPU and GPU from advancing the same particle state.
enum class VfxSimulationOwner : std::uint8_t {
    Cpu = 0,
    Gpu,
};

enum class VfxOwnershipPhase : std::uint8_t {
    Stable = 0,
    TransferPending,
    Unavailable,
};

struct VfxEmitterOwnership final {
    VfxSimulationOwner owner = VfxSimulationOwner::Cpu;
    VfxOwnershipPhase phase = VfxOwnershipPhase::Stable;
    VfxSimulationOwner transferTarget = VfxSimulationOwner::Cpu;
    std::uint64_t transferSerial = 0U;

    [[nodiscard]] bool CanSimulateCpu() const noexcept {
        return phase == VfxOwnershipPhase::Stable && owner == VfxSimulationOwner::Cpu;
    }

    [[nodiscard]] bool CanSimulateGpu() const noexcept {
        return phase == VfxOwnershipPhase::Stable && owner == VfxSimulationOwner::Gpu;
    }
};

/// Small per-emitter ownership state table. It owns no RHI resources; the backend must
/// complete a synchronized state migration before committing a transfer.
class VfxSimulationOwnershipManager final {
public:
    static constexpr std::uint32_t kInvalidEmitter = std::numeric_limits<std::uint32_t>::max();

    void Reset(const std::size_t emitterCount) {
        m_emitters.assign(emitterCount, VfxEmitterOwnership{});
    }

    [[nodiscard]] std::size_t GetEmitterCount() const noexcept { return m_emitters.size(); }

    [[nodiscard]] const VfxEmitterOwnership* TryGet(const std::size_t emitterIndex) const noexcept {
        return emitterIndex < m_emitters.size() ? &m_emitters[emitterIndex] : nullptr;
    }

    /// Starts a two-phase transfer. The current owner remains recorded, but neither
    /// simulator may advance until CompleteTransfer or AbortTransfer is called.
    [[nodiscard]] bool BeginTransfer(const std::size_t emitterIndex,
                                     const VfxSimulationOwner target,
                                     const std::uint64_t transferSerial) noexcept {
        if (emitterIndex >= m_emitters.size() || transferSerial == 0U) {
            return false;
        }
        VfxEmitterOwnership& entry = m_emitters[emitterIndex];
        if (entry.phase != VfxOwnershipPhase::Stable || entry.owner == target) {
            return false;
        }
        entry.phase = VfxOwnershipPhase::TransferPending;
        entry.transferTarget = target;
        entry.transferSerial = transferSerial;
        return true;
    }

    /// Commits ownership only when the caller confirms that the snapshot/upload and
    /// synchronization completed successfully for the matching transfer serial.
    [[nodiscard]] bool CompleteTransfer(const std::size_t emitterIndex,
                                        const std::uint64_t transferSerial,
                                        const bool migrationSucceeded) noexcept {
        if (emitterIndex >= m_emitters.size() || transferSerial == 0U) {
            return false;
        }
        VfxEmitterOwnership& entry = m_emitters[emitterIndex];
        if (entry.phase != VfxOwnershipPhase::TransferPending ||
            entry.transferSerial != transferSerial) {
            return false;
        }
        if (!migrationSucceeded) {
            entry.phase = VfxOwnershipPhase::Unavailable;
            entry.transferSerial = 0U;
            return true;
        }
        entry.owner = entry.transferTarget;
        entry.phase = VfxOwnershipPhase::Stable;
        entry.transferSerial = 0U;
        return true;
    }

    /// Aborts a pending transfer before ownership changes; the previous owner resumes.
    [[nodiscard]] bool AbortTransfer(const std::size_t emitterIndex,
                                     const std::uint64_t transferSerial) noexcept {
        if (emitterIndex >= m_emitters.size() || transferSerial == 0U) {
            return false;
        }
        VfxEmitterOwnership& entry = m_emitters[emitterIndex];
        if (entry.phase != VfxOwnershipPhase::TransferPending ||
            entry.transferSerial != transferSerial) {
            return false;
        }
        entry.phase = VfxOwnershipPhase::Stable;
        entry.transferSerial = 0U;
        return true;
    }

    /// Marks an emitter unavailable when its requested simulation backend is not ready.
    /// This is used for GPU-target assets until a real GPU owner is attached.
    [[nodiscard]] bool MarkUnavailable(const std::size_t emitterIndex) noexcept {
        if (emitterIndex >= m_emitters.size()) {
            return false;
        }
        VfxEmitterOwnership& entry = m_emitters[emitterIndex];
        if (entry.phase == VfxOwnershipPhase::TransferPending) {
            return false;
        }
        entry.phase = VfxOwnershipPhase::Unavailable;
        entry.transferSerial = 0U;
        return true;
    }

    /// A device loss after GPU ownership cannot safely resume from stale CPU arrays.
    /// Mark the emitter unavailable until an explicit recovery/migration is implemented.
    [[nodiscard]] bool MarkGpuUnavailable(const std::size_t emitterIndex) noexcept {
        if (emitterIndex >= m_emitters.size()) {
            return false;
        }
        VfxEmitterOwnership& entry = m_emitters[emitterIndex];
        if (entry.owner != VfxSimulationOwner::Gpu ||
            entry.phase != VfxOwnershipPhase::Stable) {
            return false;
        }
        entry.phase = VfxOwnershipPhase::Unavailable;
        entry.transferSerial = 0U;
        return true;
    }

private:
    std::vector<VfxEmitterOwnership> m_emitters;
};

} // namespace AE::VFX
