// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_editor_reads.h"
#include "posedrive_decision_trial.h"

#include "ae_plugin.hpp"
#include "posedrive_api.h"
#include "posedrive_document.h"
#include "posedrive_live_trace.h"
#include "posedrive_trace_review.h"
#include "posedrive_movement_pane.h"

#include <chrono>
#include <deque>
#include <functional>
#include <filesystem>
#include <vector>
#include <memory>
#include <map>
#include <string>

namespace AE::PoseDrive {

class PoseDatabase;
struct PoseSearchMatch final {
    std::uint32_t row = 0U;
    std::string clipName;
    AssetId clip = 0U;
    double time = 0.0;
    double cost = 0.0;
    bool looping = false;
    bool mirrored = false;
    float speed = 1.0F;
};

class PoseSearchEditor final : public std::enable_shared_from_this<PoseSearchEditor> {
public:
    void ReleasePreview() {
        m_pinRead.Cancel();
        if (m_pinCapture) m_pinCapture->Stop();
        m_pinCapture.reset();
        m_pin.reset();
        m_pinTarget = {}; m_pinningTarget = {}; m_verifiedScratch.reset(); m_appliedScratch.reset();
        m_applyAfterQuery = false;
        m_read.Cancel();
        m_previewClip.reset(); m_previewTransition={}; m_trialPaths.clear(); m_previewRate=1.;
    }
    explicit PoseSearchEditor(std::string databasePath);
    ~PoseSearchEditor();
    [[nodiscard]] bool Start();
    [[nodiscard]] const std::string& Error() const noexcept { return m_error; }
    [[nodiscard]] bool Dirty() const noexcept { return m_document.IsDirty(); }
    [[nodiscard]] ae::Widget Body();
    [[nodiscard]] ae::Widget Toolbar();
    [[nodiscard]] std::vector<ae::MenuItem> Menus();
    void Frame(bool focused = true);
    void Save();
    void RequestClose(std::function<void()> closed);
    void OnDirtyChanged(std::function<void(bool)> callback) { m_onDirty = std::move(callback); }

private:
    [[nodiscard]] ae::Widget BuildToolbar();
    [[nodiscard]] ae::Widget BuildClipList();
    [[nodiscard]] ae::Widget BuildPreview();
    [[nodiscard]] ae::Widget BuildTagInspector();
    [[nodiscard]] ae::Widget BuildLiveTrace();
    void ShowLiveTrace(bool show);
    void RefreshWorkspaceViewVisibility();
    void RefreshLiveTrace();
    void RefreshTracePaths(bool frameCamera = false);
    void StopLiveTrace();
    struct PreviewTransition {
        std::shared_ptr<const PoseClip> from;
        std::string path;
        std::filesystem::file_time_type stamp{};
        AssetId guid{};
        double time{}, rate=1., duration{}, elapsed{};
        bool looping{}, frozen{};
    };
    struct TrialPreview {
        PoseSearchMatch match;
        std::shared_ptr<const PoseClip> clip;
        std::filesystem::file_time_type bake{}, source{};
        std::string path, error, ranking;
        bool needsSource=false;
        PreviewTransition transition;
        std::vector<AeViewLine> overlay;
        double rate=1.;
    };
    EditorRead<TrialPreview> m_pinRead;
    std::shared_ptr<LivePoseTraceCapture> m_pinCapture;
    std::shared_ptr<const PoseSearchTraceFrame> m_pin;
    std::string m_pinningSource, m_pinnedSource;
    struct AuthorTarget {
        std::uint64_t token = 0;
        std::string type;
    };
    AuthorTarget m_pinningTarget, m_pinTarget;
    std::optional<SwitchSettings> m_verifiedScratch, m_appliedScratch;
    bool m_applyAfterQuery = false;
    void ApplyPin(SwitchSettings);
    void CommitPin();
    void HistoryPin(bool undo);
    std::optional<SwitchSettings> m_previousScratch;
    void SetScratch(SwitchSettings settings) {
        m_previousScratch = m_scratch;
        m_scratch = settings;
    }
    void UndoScratch() {
        if (m_previousScratch) {
            m_scratch = *m_previousScratch;
            m_previousScratch.reset();
        }
    }
    SwitchSettings m_scratch;
    ae::Widget m_pinStatus, m_pinButton, m_tuneButton;
    void ArmPin();
    void PollPin();
    void TunePin();
    void RunPin(SwitchSettings settings);
    void PlayMatch(const PoseSearchMatch& match, std::shared_ptr<const PoseClip> loaded);
    void PlayTrial(TrialPreview result);
    static void FinishTrialClip(TrialPreview& result);
    void RequestTraceCapture();
    void BeginTraceCapture(std::uint64_t sourceToken);
    void UpdateTraceReviewLayout(bool hasDecision, bool hasPose);
    void RefreshReplay();
    [[nodiscard]] ae::Widget BuildReplayInspector(const ae::Widget& overview);
    void ShowReplayInspectorPage(int page);
    void RefreshReplayInspector(bool refreshTables = false);
    void RefreshReplayTimeline();
    void SeekReplayTimeline(float fraction);
    void RememberReplayDecision(std::uint64_t ordinal, double seconds);
    void FinishReplayCapture();
    void ShowReplayPanel(bool show);
    void SelectClip(int row);
    void PreviewSelection();
    void ShowAuthoringPage(int page);
    void PreviewMatch(int row);
    void FindSimilar();
    [[nodiscard]] std::shared_ptr<const PoseDatabase> BuiltDatabase(std::string& problem);
    void LoadPreview();
    void TickPreview();
    void Refresh();
    void RefreshTags();
    void Changed();
    void SetStatus(const std::string& text, bool error = false);

    ae::Widget m_pageTabs, m_browse, m_clipPages, m_movementPage;
    int m_authoringPage = 0, m_loadedAuthoringRow = -1;
    std::string m_path, m_error;
    PoseDatabaseDocument m_document;
    std::function<void(bool)> m_onDirty;
    bool m_shownDirty = false, m_closeAsked = false, m_playing = true, m_seeking = false;
    int m_selected = -1, m_shownSelected = -2;
    double m_time = 0.0;
    std::chrono::steady_clock::time_point m_lastTick{};
    bool m_ticked = false;
    std::uint64_t m_revision = 1U, m_shownRevision = 0U;
    struct PreviewResult {
        std::shared_ptr<const PoseClip> clip;
        bool missing = false;
    };
    EditorRead<PreviewResult> m_read;
    std::string m_readPath;
    AssetId m_readGuid{};
    bool m_initialPreview = true;
    void FinishPreview();
    std::shared_ptr<const PoseClip> m_previewClip;
    PreviewTransition m_previewTransition;
    std::vector<AeViewLine> m_trialPaths;
    double m_previewRate=1.;
    std::shared_ptr<const PoseDatabase> m_built;
    std::filesystem::file_time_type m_builtStamp{};
    std::vector<PoseSearchMatch> m_matches;
    AssetId m_previewGuid = 0U;
    bool m_previewLooping = false, m_previewMirrored = false;
    bool m_previewMirrorX = true;
    std::vector<std::pair<std::string, std::string>> m_previewMirrorPairs;
    std::string m_filterTag;
    ae::View m_view;
    ae::Widget m_trajectoryBox, m_bonesBox;
    std::shared_ptr<MovementPane> m_movement;
    ae::Table m_clips;
    ae::Widget m_tags, m_play, m_scrubber, m_clock, m_save, m_undo, m_redo, m_status, m_clipSummary;
    ae::Widget m_tagFilter, m_searchSummary;
    ae::Table m_matchTable;

    bool m_showLiveTrace = false;
    std::chrono::steady_clock::time_point m_nextTraceRefresh{};
#ifndef __ANDROID__
    std::chrono::steady_clock::time_point m_nextBackgroundRefresh{};
#endif
    std::vector<LivePoseTraceSource> m_traceSources;
    std::uint64_t m_traceSource = 0U;
    std::uint64_t m_traceOrdinal = 0U;
    bool m_traceStartRejected = false;
    ae::Widget m_traceNavigation, m_traceReviewActions, m_traceReadouts, m_traceReplayHint, m_traceGuide;
    ae::Widget m_traceGuideScroll, m_traceReviewBar, m_traceStats;
    std::optional<TraceReviewLayout> m_traceReviewLayout;
    std::optional<LivePoseTraceSource> m_recordedSource;
    std::shared_ptr<LivePoseTraceCapture> m_traceCapture;
    LivePoseTraceCapture::View m_traceView;
    ae::Widget m_authoring, m_livePane, m_liveTraceWorkspace, m_liveToggle, m_traceSelector, m_traceToggle;
    ae::Widget m_traceStatus, m_traceSourceLabel, m_traceSequence, m_traceBack, m_traceForward, m_traceLatest;
    ae::Widget m_traceDecision, m_traceRoute, m_traceDatabase, m_tracePlaying;
    ae::Table m_traceRows, m_traceChannels;
    ae::View m_replayView;
    ae::Widget m_replayPanel, m_replayToggle, m_replaySlider, m_replayClock, m_replayBack, m_replayNext,
               m_replayFollow, m_replayStatus, m_replayPlay, m_replayPoseTrack, m_replayDecisionTrack,
               m_replayTrajectories, m_replayDetails, m_replayDetailsToggle, m_replaySource,
               m_replayMatchedClip, m_replayContinuingClip, m_replaySearchStats, m_replayStop,
               m_replayTrackName, m_replayTrackReadout;
    ae::Widget m_inspectorTabs, m_inspectorPages, m_inspectorScoreFrame, m_inspectorScoreSummary,
               m_inspectorScoreRow, m_inspectorScoreValue, m_inspectorChannelFrame, m_inspectorChannelGap,
               m_inspectorChannelName, m_inspectorChannelValues;
    ae::Table m_inspectorScores, m_inspectorChannels;
    int m_replayInspectorPage = 0, m_replayPage = 0;
    bool m_replayInspectorDirty = true;
    ae::Timeline m_replayTimeline;
    std::string m_selectedReplayTrack;
    std::map<std::string, std::pair<ClipGuid, std::string>> m_replayClipTracks;
    std::uint64_t m_timelineOldest = 0U, m_timelineNewest = 0U;
    AeViewportReplayInfo m_replayInfo{};
    std::uint64_t m_replayOrdinal = 0U;
    struct ReplayDecision final {
        std::uint64_t ordinal = 0U;
        double seconds = 0.0;
        std::shared_ptr<const PoseSearchTraceFrame> decision;
    };
    // Full Replay always uses one completed take. Incoming render callbacks
    // write only the explicitly armed staging ring, not what is being scrubbed.
    std::deque<ReplayDecision> m_replayDecisions, m_recordingReplayDecisions;
    std::optional<LivePoseTraceSource> m_replayRecordedSource, m_replayRecordingSource;
    bool m_replayCaptureStarted = false;
    bool m_replayVisible = false, m_replaySettingSlider = false, m_replayUnavailable = false;
    bool m_replayPlaying = false;
    double m_replayPlaybackStart = 0.0;
    std::chrono::steady_clock::time_point m_replayPlaybackClock{};
    ae::View m_tracePathView;
    ae::Widget m_tracePathPanel, m_tracePathToggle, m_tracePathLegend, m_traceCostsHeading;
    bool m_traceShowPaths = false;
    float m_tracePathRadius = 0.0F;
};

[[nodiscard]] bool OpenPoseSearchInWindow(const std::string& databasePath);
void ShutdownPoseSearchEditor();

} // namespace AE::PoseDrive
