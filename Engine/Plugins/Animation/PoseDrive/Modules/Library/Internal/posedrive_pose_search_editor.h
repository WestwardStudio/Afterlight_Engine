// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "ae_plugin.hpp"
#include "posedrive_document.h"
#include "posedrive_movement_pane.h"

#include <chrono>
#include <functional>
#include <memory>
#include <string>

namespace AE::PoseDrive {

class PoseSearchEditor final : public std::enable_shared_from_this<PoseSearchEditor> {
public:
    explicit PoseSearchEditor(std::string databasePath);
    [[nodiscard]] bool Start();
    [[nodiscard]] const std::string& Error() const noexcept { return m_error; }
    [[nodiscard]] bool Dirty() const noexcept { return m_document.IsDirty(); }
    [[nodiscard]] ae::Widget Body();
    [[nodiscard]] ae::Widget Toolbar();
    [[nodiscard]] std::vector<ae::MenuItem> Menus();
    void Frame();
    void Save();
    void RequestClose(std::function<void()> closed);
    void OnDirtyChanged(std::function<void(bool)> callback) { m_onDirty = std::move(callback); }

private:
    [[nodiscard]] ae::Widget BuildToolbar();
    [[nodiscard]] ae::Widget BuildClipList();
    [[nodiscard]] ae::Widget BuildPreview();
    [[nodiscard]] ae::Widget BuildTagInspector();
    void SelectClip(int row);
    void PreviewSelection();
    void LoadPreview();
    void TickPreview();
    void Refresh();
    void RefreshTags();
    void Changed();
    void SetStatus(const std::string& text, bool error = false);

    std::string m_path, m_error;
    PoseDatabaseDocument m_document;
    std::function<void(bool)> m_onDirty;
    bool m_shownDirty = false, m_closeAsked = false, m_playing = true, m_seeking = false;
    int m_selected = -1, m_shownSelected = -2;
    double m_time = 0.0;
    std::chrono::steady_clock::time_point m_lastTick{};
    bool m_ticked = false;
    std::uint64_t m_revision = 1U, m_shownRevision = 0U;
    std::shared_ptr<const PoseClip> m_previewClip;
    ae::View m_view;
    std::shared_ptr<MovementPane> m_movement;
    ae::Table m_clips;
    ae::Widget m_tags, m_play, m_scrubber, m_clock, m_save, m_undo, m_redo, m_status, m_clipSummary;
};

[[nodiscard]] bool OpenPoseSearchInWindow(const std::string& databasePath);
void ShutdownPoseSearchEditor();

} // namespace AE::PoseDrive
