// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_document.h"
#include "prism/Widget.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace prism {
class Button;
class CheckBox;
class ComboBox;
class Label;
class ProgressBar;
class TableView;
class TextInput;
} // namespace prism

namespace AE::Editor {
class Editor;
class EditorHost;
class DocumentTab;
} // namespace AE::Editor

namespace AE::PoseDrive {

class ClipTable;

/// The Pose Database editor, in an OS window of its own (as the Animation Library's):
///
///   [logo] [File Edit Help                          - [] x]
///   [    ] [tab: the database                             ]
///   [ Save | Undo Redo | Build / Cancel  progress          ]
///   [ animation library slot + clips | schema + channels + build options ]
///   [ status                                                ]
///
/// The document (`PoseDatabaseDocument`) holds every edit; this class only shows it and sends edits to it.
class PoseDatabaseWindow final {
public:
    PoseDatabaseWindow(Editor::Editor& editor, Editor::EditorHost& host, const std::filesystem::path& path);
    ~PoseDatabaseWindow();
    PoseDatabaseWindow(const PoseDatabaseWindow&) = delete;
    PoseDatabaseWindow& operator=(const PoseDatabaseWindow&) = delete;

    /// Opens the file and the window. False (with `Error()`) when the file cannot be opened.
    [[nodiscard]] bool Start();
    /// Before the frame: opens or closes the window, follows a running build. False once the window is gone.
    [[nodiscard]] bool Sync();
    void Render();
    void Focus();
    [[nodiscard]] const std::filesystem::path& Path() const noexcept {
        return m_path;
    }
    [[nodiscard]] const std::string& Error() const noexcept {
        return m_error;
    }
    [[nodiscard]] bool IsBuilding() const noexcept;
    [[nodiscard]] PoseDatabaseDocument& Document() noexcept {
        return m_document;
    }

private:
    [[nodiscard]] prism::Ref<prism::Widget> Build();
    [[nodiscard]] prism::Ref<prism::Widget> BuildHeader();
    [[nodiscard]] prism::Ref<prism::Widget> BuildToolbar();
    [[nodiscard]] prism::Ref<prism::Widget> BuildLeft();
    [[nodiscard]] prism::Ref<prism::Widget> BuildRight();

    /// Brings every widget up to date with the document.
    void Refresh();
    void RefreshClips();
    void RefreshChannels();
    void SetStatus(const std::string& text, bool problem = false);

    void Save();
    void StartBuild();
    void CancelBuild();
    void FollowBuild();
    void RequestClose();
    void ShowLibraryMenu(prism::Rect anchor);
    void ShowClipMenu(prism::Vec2 at);
    void EditTags(std::vector<std::size_t> clips);
    void EditChannel(int index);
    void RemoveChannel(int index);
    void DuplicateChannel(int index);
    [[nodiscard]] std::vector<std::size_t> SelectedClips() const;

    Editor::Editor& m_editor;
    Editor::EditorHost& m_host;
    std::filesystem::path m_path;
    PoseDatabaseDocument m_document;
    std::string m_error;
    int m_window = 0;
    bool m_closeAsked = false;
    bool m_gone = false;

    /// Bumped on every change of the document the widgets must follow.
    std::uint64_t m_revision = 1U;
    std::uint64_t m_shownRevision = 0U;
    std::string m_filter;
    std::string m_shownFilter;
    std::vector<int> m_visible;

    struct Job;
    std::shared_ptr<Job> m_job;

    std::shared_ptr<Editor::DocumentTab> m_tab;
    std::shared_ptr<prism::Button> m_saveButton;
    std::shared_ptr<prism::Button> m_undoButton;
    std::shared_ptr<prism::Button> m_redoButton;
    std::shared_ptr<prism::Button> m_buildButton;
    std::shared_ptr<prism::ProgressBar> m_progress;
    std::shared_ptr<prism::Label> m_progressText;
    std::shared_ptr<prism::Button> m_libraryButton;
    std::shared_ptr<prism::Label> m_clipSummary;
    std::shared_ptr<ClipTable> m_clips;
    std::shared_ptr<prism::TextInput> m_idField;
    std::shared_ptr<prism::TextInput> m_rateField;
    std::shared_ptr<prism::TextInput> m_rootField;
    std::shared_ptr<prism::TextInput> m_forwardField;
    std::shared_ptr<prism::TextInput> m_tagsField;
    std::shared_ptr<prism::ComboBox> m_quantization;
    std::shared_ptr<prism::ComboBox> m_index;
    std::shared_ptr<prism::TableView> m_channels;
    std::shared_ptr<prism::Label> m_problem;
    std::shared_ptr<prism::Label> m_status;
    std::shared_ptr<prism::Label> m_buildSummary;
};

} // namespace AE::PoseDrive
