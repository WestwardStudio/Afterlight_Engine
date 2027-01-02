// Copyright (c) 2026 Westward Studio. All Rights Reserved.
#pragma once

#include "posedrive_pose_search_node.h"

#include <cmath>
#include <algorithm>

namespace AE::PoseDrive {

// Use the same baked time domain for the live search and pinned re-query.
inline bool IsContinuingSample(const LibraryEntry& entry, DatabaseSample sample,
                               std::int32_t clip, double time, float radius) {
    if (clip < 0 || sample.clip != static_cast<std::uint32_t>(clip)) return false;
    const double delta = std::abs(sample.time - time);
    if (delta <= radius) return true;
    const auto& db = *entry.database;
    if (!db.Clips()[clip].looping) return false;
    const double period = (entry.clipEndRow[clip] - entry.clipFirstRow[clip]) /
                          static_cast<double>(db.Schema().sampleRate);
    return std::abs(period - delta) <= radius;
}

// Runtime multipliers on baked costs (not schema changes). Positive bounded
// values preserve the staged lower bound and do not invalidate the index.
struct SwingWeights {
    std::array<float,5> samples{1,1,1,1,1};
    float continuity = 1.F;
    float velocity = 1.F;
    float response = 1.F;
    bool Valid() const {
        return std::ranges::all_of(samples, [](float x){return x >= .1F && x <= 4.F;})
            && continuity >= .1F && continuity <= 4.F
            && velocity >= .1F && velocity <= 4.F && response >= .25F && response <= 4.F;
    }
    bool operator==(const SwingWeights&) const = default;
};
inline constexpr std::array<const char*,5> kSwingWeightNames{
    "swing.weight1","swing.weight2","swing.weight3","swing.weight4","swing.weight5"};
inline constexpr const char* kSwingContinuityName="swing.continuity";
inline constexpr const char* kSwingVelocityName="swing.velocity";
inline constexpr const char* kSwingResponseName="swing.responseScale";

struct SwitchSettings {
    float minimumSwitch = 0.0F;
    float minimumImprovement = 0.0F;
    SwingWeights swing{};
    bool operator==(const SwitchSettings&) const = default;

    bool Valid() const {
        return minimumSwitch >= 0 && minimumSwitch <= 10 && minimumImprovement >= 0 && minimumImprovement <= 1 && swing.Valid();
    }
    bool Accept(float elapsed, bool urgent, float candidate, float continuing) const {
        return (elapsed >= minimumSwitch || urgent) && candidate < continuing * (1.0F - minimumImprovement);
    }
};

// Immutable inputs to the runtime's staged evaluator. No callback, pointer
// into transient controller state or copied database rows survives capture.
struct SwingPredictionInput {
    std::array<std::array<float,3>,5> aim{};
    std::array<float,3> current{},desired{};
    std::array<float,5> seconds{};
    float halflife{},dt{};
    bool ready{}, urgent{};
};
struct SwingRankInput {
    std::array<std::vector<std::uint32_t>,5> slots;
    std::vector<std::uint32_t> velocityDims;
    SwingPredictionInput prediction;
    std::array<std::uint32_t,6> indices{};
    std::array<DatabaseDimension,6> normalization{};
    float desiredX{}, desiredZ{}, nearSeconds{}, tailSeconds{};
    bool usePriority{}, steady{}, fromRest{};
    std::int32_t playingClip=-1;
    std::int64_t playingRow=-1;
    double playingTime{};
    float neighborhood{};
    ClipGuid playingAsset{}, clockAsset{};
    bool clipEnded{}, playingAllowed{}, restGuard{}, urgentDirection{}, poseSettle{};
    float blendSeconds{}, playbackRate=1.F;
};
struct TrialEvaluation {
    PoseSearchTraceRow selected, candidate;
    float selectedCost=-1.F, candidateCost=-1.F, continuingCost=-1.F;
    std::array<std::int64_t,5> stages{-1,-1,-1,-1,-1};
    std::array<std::array<float,4>,5> path{};
};

// The request owns every span. It retains exactly the library revision scored
// by the graph, including GUID bindings and the effective eligibility mask.
struct DecisionTrial {
    std::shared_ptr<const LibraryEntry> entry;
    std::vector<float> features;
    std::vector<std::uint8_t> allowed;
    std::uint32_t all{}, any{}, forbid{}, k{};
    std::int32_t playingClip = -1;
    double playingTime{};
    float neighborhood{}, elapsed{};
    bool urgent{}, adjustable{};
    SwitchSettings original;
    std::optional<SwingRankInput> swing;

    bool SameBake(const PoseDatabase& other) const {
        return entry && entry->database && std::ranges::equal(entry->database->Image(), other.Image());
    }

    // Standard trials retain the native index; staged trials rerank the same
    // eligible rows with positive cost multipliers. Neither mutates the bake.
    std::optional<TrialEvaluation> EvaluateSwing(const PoseSearchTraceFrame&, SwitchSettings) const;
    std::optional<TrialEvaluation> Evaluate(const PoseSearchTraceFrame& frame, SwitchSettings settings) const {
        if (swing) return EvaluateSwing(frame, settings);
        auto selected=Run(frame, settings);
        if (!selected) return {};
        return TrialEvaluation{*selected,frame.candidate,selected->row==frame.candidate.row?frame.candidateCost:frame.continuingCost,frame.candidateCost,frame.continuingCost};
    }
    std::optional<PoseSearchTraceRow> Run(const PoseSearchTraceFrame& frame, SwitchSettings settings) const {
        if (swing) { auto result=EvaluateSwing(frame,settings); return result ? std::optional{result->selected} : std::nullopt; }
        if (settings.swing != original.swing) return {};
        if (frame.trial.get() != this || !settings.Valid() || !entry || !entry->database) return {};
        const auto& db = *entry->database;
        SearchQuery request;
        request.features = features;
        request.normalized = true;
        request.k = k;
        request.filter = {all, any, forbid, allowed};
        std::array<SearchHit, Native::kMaximumNeighbours> hits{};
        const auto outcome = SearchPoseDatabase(db, request, hits);
        if (!outcome.IsOk()) return {};
        for (std::uint32_t i = 0; i < outcome.found; ++i) {
            const auto& hit = hits[i];
            const auto sample = db.Sample(hit.row);
            if (IsContinuingSample(*entry, sample, playingClip, playingTime, neighborhood)) continue;
            if (hit.row != frame.candidate.row || hit.distance != frame.candidateCost ||
                entry->clipGuids[sample.clip] != frame.candidate.clip) return {};
            if (!adjustable) return frame.selected;
            const auto choose = [&](SwitchSettings gate) {
                return gate.Accept(elapsed, urgent, hit.distance, frame.continuingCost)
                    ? frame.candidate : frame.continuing;
            };
            if (choose(original) != frame.selected) return {};
            return choose(settings);
        }
        return {};
    }

    double SourceTime(const PoseSearchTraceRow& row) const {
        const auto sample = entry->database->Sample(static_cast<std::uint32_t>(row.row));
        return static_cast<double>(sample.time) * entry->database->Clips()[sample.clip].speed;
    }
};

} // namespace AE::PoseDrive
