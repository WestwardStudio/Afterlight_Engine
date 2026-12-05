// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "editor.h"
#include "editor_host.h"
#include "posedrive_clip.h"
#include "posedrive_document.h"
#include "prism/Widget.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace prism {
class Button;
class EngineView;
class Segmented;
class Slider;
class CheckBox;
class ComboBox;
class Label;
class ProgressBar;
class TableView;
class TextInput;
} // namespace prism

namespace AE::Asset {
struct AnimationClipAsset;
} // namespace AE::Asset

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
    /// The window is another's (an Entity Editor's tab): no window of its own, no header; `BuildEmbedded` is its body.
    [[nodiscard]] bool StartEmbedded();
    [[nodiscard]] prism::Ref<prism::Widget> BuildEmbedded();
    /// Once a frame, inside the host window: follows a build, refreshes the widgets, plays the preview.
    void Update(int window);
    /// Draws the preview and appends its image. Only while the body is shown.
    void CollectViews(int window, std::vector<Editor::EditorHost::ViewImage>& views);
    void Save();
    void RequestClose();
    [[nodiscard]] bool Gone() const noexcept {
        return m_gone;
    }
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
    [[nodiscard]] prism::Ref<prism::Widget> BuildCenter();
    [[nodiscard]] prism::Ref<prism::Widget> BuildChannelsPane();
    [[nodiscard]] prism::Ref<prism::Widget> BuildStatisticsPane();
    /// Moves the preview's clock on and keeps the picked clip loaded. Runs inside the window's context.
    void TickPreview();
    [[nodiscard]] std::vector<Editor::Editor::ViewportBone> PreviewBones() const;
    void LoadPreviewClip();
    void ShowBottomTab(int tab);

    /// Brings every widget up to date with the document.
    void Refresh();
    void RefreshClips();
    void RefreshChannels();
    void RefreshStatistics();
    void SetStatus(const std::string& text, bool problem = false);

    void StartBuild();
    void CancelBuild();
    void FollowBuild();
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
    bool m_embedded = false;

    /// Bumped on every change of the document the widgets must follow.
    std::uint64_t m_revision = 1U;
    std::uint64_t m_shownRevision = 0U;
    std::string m_filter;
    std::string m_shownFilter;
    std::vector<int> m_visible;

    // The preview: the picked clip's skeleton, played in a studio view of its own.
    Editor::Editor::StudioPreviewSession m_studio;
    std::shared_ptr<const PoseClip> m_previewClip;
    Asset::AssetGuid m_previewGuid{};
    bool m_previewLooping = false;
    bool m_playing = true;
    bool m_seeking = false;
    double m_time = 0.0;
    std::int64_t m_lastTickMicros = 0;
    std::shared_ptr<prism::EngineView> m_viewport;
    std::shared_ptr<prism::Button> m_playButton;
    std::shared_ptr<prism::Slider> m_scrubber;
    std::shared_ptr<prism::Label> m_clock;
    std::shared_ptr<prism::Segmented> m_bottomTabs;
    std::vector<std::shared_ptr<prism::Widget>> m_bottomPanes;
    std::vector<std::shared_ptr<prism::Label>> m_statRows;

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
