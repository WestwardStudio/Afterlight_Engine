    }
    if (!m_assetCache.empty()) {
        constexpr float kHotReloadPollIntervalSeconds = 0.5F;
        m_hotReloadPollAccumulator += dt;
        if (m_hotReloadPollAccumulator >= kHotReloadPollIntervalSeconds) {
            m_hotReloadPollAccumulator = 0.0F;
            (void)PollHotReload();
        }
    }

    std::size_t liveParticlesBeforeTick = 0U;
    m_activeSlotIndicesScratch.clear();
    m_activeSlotIndicesScratch.reserve(m_slots.size());
    for (std::uint32_t idx = 0U; idx < static_cast<std::uint32_t>(m_slots.size()); ++idx) {
        InstanceSlot& slot = m_slots[idx];
        if (!slot.active) {
            continue;
        }
        if (!slot.instance.IsAlive()) {
            RetireSlot(idx, slot);
            continue;
        }
        liveParticlesBeforeTick += slot.instance.GetLiveCount();
        m_activeSlotIndicesScratch.push_back(idx);
    }

    float budgetScale = 1.0F;
    if (m_globalBudget == 0U) {
        budgetScale = 0.0F;
    } else if (liveParticlesBeforeTick > m_globalBudget) {
        budgetScale = static_cast<float>(m_globalBudget) / static_cast<float>(liveParticlesBeforeTick);
    }
    m_stats.lastBudgetScale = budgetScale;

    for (const std::uint32_t idx : m_activeSlotIndicesScratch) {
        InstanceSlot& slot = m_slots[idx];

        VfxOwner effectiveOwner = slot.owner;
        effectiveOwner.qualityLevel = m_qualityLevel;

        float instanceSpawnScale = budgetScale;
        const Asset::ParticleScalability& scalability = slot.instance.GetScalability(m_qualityLevel);
        const auto advanceInstance = [&](const float totalDt) {
            const bool profiling = slot.instance.IsProfilingEnabled();
            if (profiling) {
                slot.instance.BeginProfilingFrame();
            }
            AdvanceInstanceByTotalDt(slot.instance, totalDt, effectiveOwner, instanceSpawnScale,
                                     m_sceneColliders);
            if (profiling) {
                slot.instance.EndProfilingFrame();
            }
        };
        if (frameView.hasCamera && scalability.cullDistance > 0.0F) {
            const float distSq = Math::LengthSquared(effectiveOwner.position - frameView.cameraPosition);
            const float cullDistSq = scalability.cullDistance * scalability.cullDistance;
            if (distSq > cullDistSq) {
                instanceSpawnScale = 0.0F;
                ++m_stats.distanceCulledSpawns;
            }
        }

        bool inFrustum = true;
        if (frameView.hasCamera) {
            const Math::Matrix4x4 ownerWorld = Math::Matrix4x4::ComposeTrs(
                effectiveOwner.position, effectiveOwner.rotation, Math::Vector3{1.0F, 1.0F, 1.0F});
            const Math::Aabb worldBounds = slot.instance.GetFixedBounds().Transform(ownerWorld);
            inFrustum = frameView.frustum.Intersects(worldBounds);
        }

        if (inFrustum) {
            const float stepDt = dt + slot.accumulatedOutOfFrustumDt;
            slot.accumulatedOutOfFrustumDt = 0.0F;
            slot.outOfFrustumFrameCounter = 0U;
            if (stepDt > 0.0F) {
                advanceInstance(stepDt);
            }
        } else {
            slot.accumulatedOutOfFrustumDt += dt;
            ++slot.outOfFrustumFrameCounter;
            if (slot.outOfFrustumFrameCounter >= 4U) {
                const float stepDt = slot.accumulatedOutOfFrustumDt;
                slot.accumulatedOutOfFrustumDt = 0.0F;
                slot.outOfFrustumFrameCounter = 0U;
                if (stepDt > 0.0F) {
                    advanceInstance(stepDt);
                }
            } else {
                ++m_stats.quarterRateSkippedTicks;
            }
        }

        if (!slot.instance.IsAlive()) {
            RetireSlot(idx, slot);
        }
    }

    UpdateSummaryStats();
}

const VfxInstance* VfxWorld::TryGetInstance(const VfxHandle handle) const noexcept {
    const InstanceSlot* const slot = ResolveSlot(handle);
    return slot != nullptr ? &slot->instance : nullptr;
}

const VfxOwner* VfxWorld::TryGetOwner(const VfxHandle handle) const noexcept {