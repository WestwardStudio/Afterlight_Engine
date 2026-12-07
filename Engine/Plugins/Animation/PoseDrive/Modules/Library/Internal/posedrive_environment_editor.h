// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "ae_plugin.hpp"
#include "posedrive_environment_document.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace AE::PoseDrive {

/// The Environment Profile editor, built out of the engine's widgets (ae.ui.v1) and shown by a window of its own.
///
///   [ Save | Undo Redo | + Box ]
///   [ the distances: probe and shape, one row each | the 3D view of the test scene, the character and the rays | the boxes ]
///   [ the test character (where, which way) and what it measures | problems ]
///   [ status ]
///
/// A click on a distance or a box opens a dialog for it. The document (`EnvironmentDocument`) holds every edit and does
/// the measuring; this class shows it. Every callback it gives the editor holds a weak reference to it, so a widget
/// outliving the editor answers nothing.
class EnvironmentEditor final : public std::enable_shared_from_this<EnvironmentEditor> {
public:
    explicit EnvironmentEditor(std::string path);
    ~EnvironmentEditor();
    EnvironmentEditor(const EnvironmentEditor&) = delete;
    EnvironmentEditor& operator=(const EnvironmentEditor&) = delete;

    /// Opens the file. False (with `Error()`) when it cannot be read.
    [[nodiscard]] bool Start();
    [[nodiscard]] const std::string& Error() const noexcept {
        return m_error;
    }
    [[nodiscard]] const std::string& Path() const noexcept {
        return m_path;
    }
    [[nodiscard]] bool Dirty() const noexcept {
        return m_document.IsDirty();
    }

    [[nodiscard]] ae::Widget Body(bool toolbar = false);
    [[nodiscard]] ae::Widget Toolbar();
    [[nodiscard]] std::vector<ae::MenuItem> Menus();

    /// Once a frame while shown: brings the widgets up to date with the document.
    void Frame();
    void Save();
    /// Closes now when there is nothing to lose, else asks. `onClosed` is called once the editor may go.
    void RequestClose(std::function<void()> onClosed);
    void OnDirtyChanged(std::function<void(bool dirty)> handler) {
        m_onDirty = std::move(handler);
    }

private:
    [[nodiscard]] ae::Widget BuildToolbar();
    [[nodiscard]] ae::Widget BuildDistancesPane();
    [[nodiscard]] ae::Widget BuildViewPane();
    [[nodiscard]] ae::Widget BuildBoxesPane();
    [[nodiscard]] ae::Widget BuildTestPane();
    [[nodiscard]] ae::Widget BuildProblemsPane();

    void Refresh();
    void SetStatus(const std::string& text, bool problem = false);
    void Changed() {
        ++m_revision;
    }
    /// What an edit of the document answered: a refusal goes to the status line, an accepted edit shows.
    void Report(const std::string& refusal);

    void DistanceClicked(int row);
    void BoxClicked(int row, float x, float y);
    void ShowBoxMenu(int row, float x, float y);
    void AskText(const std::string& title, const std::string& label, const std::string& initial, const std::string& accept,
                 std::function<void(const std::string&)> onAccepted);
    /// A box to edit (`index`), or a new one when `index` is -1.
    void BoxDialog(int index);

    [[nodiscard]] Math::Vector3 TestPosition() const noexcept {
        return Math::Vector3{m_x, m_y, m_z};
    }
    [[nodiscard]] float TestHeading() const noexcept;

    std::string m_path;
    EnvironmentDocument m_document;
    std::string m_error;
    std::function<void()> m_onClosed;
    std::function<void(bool)> m_onDirty;
    bool m_closeAsked = false;
    bool m_shownDirty = false;

    std::uint64_t m_revision = 1U;
    std::uint64_t m_shownRevision = 0U;
    bool m_testStale = true;

    // Where the test character stands (its feet, metres) and which way it faces (degrees, 0 along +Z, positive toward +X).
    float m_x = 0.0F;
    float m_y = 0.0F;
    float m_z = 0.0F;
    float m_headingDegrees = 0.0F;
    std::vector<MeasuredNumber> m_numbers;
    std::vector<std::string> m_problemList;
    bool m_framed = false;

    ae::Widget m_saveButton;
    ae::Widget m_undoButton;
    ae::Widget m_redoButton;
    ae::Table m_distances;
    ae::Table m_boxes;
    ae::Table m_measured;
    ae::Table m_problems;
    ae::Widget m_problemSummary;
    ae::View m_view;
    ae::Widget m_status;
};

} // namespace AE::PoseDrive
