// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_database_window.h"

#include "asset_guid.h"
#include "editor.h"
#include "editor_chrome.h"
#include "editor_host.h"
#include "engine_services.h"
#include "i_asset_database.h"
#include "i_project_file_index.h"
#include "animation_clip_asset.h"
#include "posedrive_async_build.h"
#include "posedrive_database_builder.h"
#include "prism/Application.h"
#include "prism/Containers.h"
#include "prism/Controls.h"
#include "prism/EngineView.h"
#include "prism/Layouts.h"
#include "prism/Menu.h"
#include "prism/SearchMenu.h"
#include "prism/TableView.h"
#include "prism/TextInput.h"
#include "prism/Theme.h"
#include "prism/Views.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <system_error>
#include <utility>

namespace AE::PoseDrive {

namespace {

constexpr int kWindowWidth = 1280;
constexpr int kWindowHeight = 760;

constexpr std::array<const char*, 3> kQuantizationNames{"float32", "float16", "uint8"};
constexpr std::array<const char*, 4> kIndexNames{"auto", "linear", "kd", "vp"};
constexpr std::array<ChannelKind, 5> kChannelKinds{ChannelKind::JointPosition, ChannelKind::JointVelocity,
                                                   ChannelKind::RootVelocity, ChannelKind::TrajectoryPosition,
                                                   ChannelKind::TrajectoryFacing};

[[nodiscard]] std::string Utf8(const std::filesystem::path& p) {
    const std::u8string u8 = p.generic_u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

[[nodiscard]] std::string Trim(std::string_view text) {
    std::size_t begin = 0U;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1U])) != 0) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

[[nodiscard]] std::vector<std::string> SplitList(std::string_view text) {
    std::vector<std::string> out;
    std::size_t start = 0U;
    while (start <= text.size()) {
        std::size_t comma = text.find(',', start);
        if (comma == std::string_view::npos) {
            comma = text.size();
        }
        std::string item = Trim(text.substr(start, comma - start));
        if (!item.empty()) {
            out.push_back(std::move(item));
        }
        start = comma + 1U;
    }
    return out;
}

[[nodiscard]] bool ParseFloat(std::string_view text, float& out) {
    const std::string trimmed = Trim(text);
    if (trimmed.empty()) {
        return false;
    }
    char* end = nullptr;
    const float value = std::strtof(trimmed.c_str(), &end);
    if (end != trimmed.c_str() + trimmed.size() || !std::isfinite(value)) {
        return false;
    }
    out = value;
    return true;
}

[[nodiscard]] std::string FormatFloat(float value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%g", static_cast<double>(value));
    return buffer;
}

[[nodiscard]] std::string JoinFloats(const std::vector<float>& values) {
    std::string out;
    for (std::size_t i = 0U; i < values.size(); ++i) {
        if (i != 0U) {
            out += ", ";
        }
        out += FormatFloat(values[i]);
    }
    return out;
}

[[nodiscard]] std::string JoinStrings(const std::vector<std::string>& values) {
    std::string out;
    for (std::size_t i = 0U; i < values.size(); ++i) {
        if (i != 0U) {
            out += ", ";
        }
        out += values[i];
    }
    return out;
}

[[nodiscard]] int IndexOf(const char* const* names, std::size_t count, const std::string& value) {
    for (std::size_t i = 0U; i < count; ++i) {
        if (value == names[i]) {
            return static_cast<int>(i);
        }
    }
    return 0;
}

[[nodiscard]] prism::Slot Centre() {
    return prism::Slot{0.0F, {}, prism::HAlign::Left, prism::VAlign::Center};
}

[[nodiscard]] prism::Ref<prism::Label> Dim(std::string text, prism::FontRole font = prism::FontRole::Small) {
    auto label = prism::make<prism::Label>(std::move(text), font);
    label->setColor(prism::ThemeColor(&prism::Theme::textDim));
    return label;
}

[[nodiscard]] prism::Ref<prism::Label> Heading(std::string text) {
    auto label = prism::make<prism::Label>(std::move(text), prism::FontRole::Semibold);
    label->setPadding(prism::Margin(2.0F, 4.0F, 2.0F, 2.0F));
    return label;
}

} // namespace

/// The clips table: the On and Loop columns are check boxes drawn in the cell and toggled by a click on it.
class ClipTable final : public prism::TableView {
public:
    std::function<void(int row, int column)> onCellClick;
    bool onMouseDown(const prism::MouseEvent& e) override {
        const bool handled = TableView::onMouseDown(e);
        if (e.button == prism::MouseButton::Left && onCellClick && e.pos.y >= rect().y + headerHeight()) {
            const int viewRow = viewRowAt(e.pos.y - rect().y - headerHeight() + scrollY());
            if (viewRow >= 0 && viewRow < rowCount()) {
                for (int column = 0; column < columnCount(); ++column) {
                    const prism::Rect cell = headerCell(column);
                    if (e.pos.x >= cell.x && e.pos.x < cell.right()) {
                        onCellClick(dataRow(viewRow), column);
                        break;
                    }
                }
            }
        }
        return handled;
    }
};

struct PoseDatabaseWindow::Job {
    std::shared_ptr<DatabaseBuildJob> job;
    std::string name;
};

PoseDatabaseWindow::PoseDatabaseWindow(Editor::Editor& editor, Editor::EditorHost& host,
                                       const std::filesystem::path& path)
    : m_editor(editor), m_host(host), m_path(path), m_document([this](const Asset::AssetGuid guid) {
          return m_editor.GetActiveServices().GetAssetDatabase().Resolve(guid);
      }) {}

PoseDatabaseWindow::~PoseDatabaseWindow() {
    if (m_job && m_job->job) {
        m_job->job->Cancel();
        m_job->job->Wait();
    }
    if (m_window != 0 && !m_embedded && m_host.IsReady()) {
        m_host.CloseWindow(m_window);
    }
    m_editor.EndStudioPreview(m_studio);
}

bool PoseDatabaseWindow::Start() {
    const DocumentResult result = m_document.Open(m_path);
    if (!result.IsOk()) {
        m_error = result.message;
        return false;
    }
    return true;
}

bool PoseDatabaseWindow::StartEmbedded() {
    m_embedded = true;
    return Start();
}

prism::Ref<prism::Widget> PoseDatabaseWindow::BuildEmbedded() {
    return Build();
}

void PoseDatabaseWindow::Update(const int window) {
    m_window = window;
    FollowBuild();
    Refresh();
    TickPreview();
}

bool PoseDatabaseWindow::IsBuilding() const noexcept {
    return m_job && m_job->job;
}

void PoseDatabaseWindow::Focus() {
    if (m_window != 0) {
        m_host.FocusWindow(m_window);
    }
}

bool PoseDatabaseWindow::Sync() {
    if (m_gone) {
        return false;
    }
    if (!m_host.IsReady()) {
        return true;
    }
    if (m_window == 0) {
        const std::string title = "Pose Database - " + Utf8(m_path.filename());
        m_window = m_host.OpenWindow(Build(), title, kWindowWidth, kWindowHeight);
        if (m_window == 0) {
            m_error = "The window could not be opened.";
            m_gone = true;
            return false;
        }
        m_host.FocusWindow(m_window);
    }
    if (m_host.WindowCloseRequested(m_window)) {
        m_host.ClearCloseRequest(m_window);
        m_host.App().runInWindow(m_window, [this] { RequestClose(); });
    }
    if (m_gone) {
        return false;
    }
    m_host.App().runInWindow(m_window, [this] {
        FollowBuild();
        Refresh();
        TickPreview();
    });
    return true;
}

void PoseDatabaseWindow::Render() {
    if (m_window == 0 || m_gone) {
        return;
    }
    std::vector<Editor::EditorHost::ViewImage> views;
    CollectViews(m_window, views);
    m_host.RenderWindow(m_window, views);
}

void PoseDatabaseWindow::CollectViews(const int window, std::vector<Editor::EditorHost::ViewImage>& views) {
    if (window == 0 || m_gone || !m_viewport || !m_viewport->visible()) {
        return;
    }
    const prism::Rect rect = m_viewport->rect();
    if (rect.w < 1.0F || rect.h < 1.0F) {
        return;
    }
    const Editor::EditorViewportInput input = m_host.CaptureViewInput(window, rect);
    const float scale = std::isfinite(input.dpiScale) && input.dpiScale > 0.0F ? std::clamp(input.dpiScale, 0.25F, 8.0F) : 1.0F;
    Math::Vector2 used{0.0F, 0.0F};
    const std::uint64_t texture = m_editor.RenderStudioPreview(
        m_studio, Math::Vector2{std::max(1.0F, std::floor(rect.w * scale)), std::max(1.0F, std::floor(rect.h * scale))},
        used, input, PreviewBones());
    m_host.ApplyViewCursor(window, input);
    if (texture != 0U && used.x > 0.0F && used.y > 0.0F) {
        Editor::EditorHost::ViewImage view{};
        view.rect = prism::Rect{std::floor(rect.x), std::floor(rect.y), used.x / scale, used.y / scale};
        view.texture = static_cast<std::uint32_t>(texture);
        view.usedWidth = used.x;
        view.usedHeight = used.y;
        view.textureWidth = used.x;
        view.textureHeight = used.y;
        views.push_back(view);
    }
}

// ----------------------------------------------------------------------------------------------- preview

void PoseDatabaseWindow::LoadPreviewClip() {
    m_previewClip.reset();
    m_time = 0.0;
    if (m_previewGuid == Asset::AssetGuid{}) {
        return;
    }
    const std::filesystem::path path = m_editor.GetActiveServices().GetAssetDatabase().Resolve(m_previewGuid);
    auto clip = std::make_shared<Asset::AnimationClipAsset>();
    if (path.empty() || !Asset::LoadAnimationClipAsset(path, *clip) || !clip->IsSkeletal()) {
        return;
    }
    m_previewClip = std::move(clip);
    // Frame the character from its first pose: its height decides how far the camera stands back.
    const std::vector<PosedJoint> pose = SampleClipPose(*m_previewClip, 0.0, true);
    float top = 1.0F;
    float bottom = 0.0F;
    for (const PosedJoint& joint : pose) {
        top = std::max(top, joint.y);
        bottom = std::min(bottom, joint.y);
    }
    const float height = std::max(0.5F, top - bottom);
    m_studio.focus = {0.0F, bottom + height * 0.5F, 0.0F};
    m_studio.radius = height * 0.62F;
    m_studio.frameRequested = true;
}

void PoseDatabaseWindow::TickPreview() {
    // The clip the preview shows: the first picked row, else the first clip the database searches.
    Asset::AssetGuid wanted{};
    bool looping = false;
    const std::vector<std::size_t> picked = SelectedClips();
    const auto& clips = m_document.Clips();
    if (!picked.empty() && picked.front() < clips.size()) {
        wanted = clips[picked.front()].clip;
        looping = clips[picked.front()].looping;
    } else {
        for (const DocumentClip& clip : clips) {
            if (clip.enabled && !clip.missing) {
                wanted = clip.clip;
                looping = clip.looping;
                break;
            }
        }
    }
    m_previewLooping = looping;
    if (!(wanted == m_previewGuid)) {
        m_previewGuid = wanted;
        LoadPreviewClip();
    }
    const auto now = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const double dt = m_lastTickMicros == 0 ? 0.0 : std::min(0.25, static_cast<double>(now - m_lastTickMicros) * 1.0e-6);
    m_lastTickMicros = now;
    const double duration = m_previewClip ? m_previewClip->durationSeconds : 0.0;
    if (duration > 0.0) {
        if (m_playing && !m_seeking) {
            m_time += dt;
        }
        m_time = std::fmod(std::max(0.0, m_time), duration);
    } else {
        m_time = 0.0;
    }
    if (m_scrubber && !m_seeking) {
        m_scrubber->setValue(duration > 0.0 ? static_cast<float>(m_time / duration) : 0.0F);
    }
    if (m_clock) {
        char buffer[64];
        std::snprintf(buffer, sizeof(buffer), "%.2f / %.2f s", m_time, duration);
        m_clock->setText(buffer);
    }
    if (m_playButton) {
        m_playButton->setIcon(m_playing ? prism::Icon::Pause : prism::Icon::Play);
    }
}

std::vector<Editor::Editor::ViewportBone> PoseDatabaseWindow::PreviewBones() const {
    std::vector<Editor::Editor::ViewportBone> bones;
    if (!m_previewClip) {
        return bones;
    }
    const std::vector<PosedJoint> pose = SampleClipPose(*m_previewClip, m_time, m_previewLooping);
    if (pose.empty()) {
        return bones;
    }
    // The character stays where it is: the root's ground position is taken out, so it plays in place.
    float originX = 0.0F;
    float originZ = 0.0F;
    for (const PosedJoint& joint : pose) {
        if (joint.parent < 0) {
            originX = joint.x;
            originZ = joint.z;
            break;
        }
    }
    // Joints the schema reads are drawn in the accent colour, so what the search sees can be told at a glance.
    std::vector<std::string> used;
    for (const FeatureChannel& channel : m_document.Schema().channels) {
        if (!channel.joint.empty()) {
            used.push_back(channel.joint);
        }
    }
    bones.reserve(pose.size());
    for (std::size_t i = 0U; i < pose.size(); ++i) {
        const PosedJoint& joint = pose[i];
        if (joint.parent < 0 || static_cast<std::size_t>(joint.parent) >= pose.size()) {
            continue;
        }
        const PosedJoint& parent = pose[static_cast<std::size_t>(joint.parent)];
        Editor::Editor::ViewportBone bone;
        bone.head = {parent.x - originX, parent.y, parent.z - originZ};
        bone.tail = {joint.x - originX, joint.y, joint.z - originZ};
        bone.hasColour = true;
        const bool read = std::ranges::find(used, m_previewClip->rest[i].bone) != used.end();
        bone.colour = read ? std::array<float, 3>{1.0F, 0.70F, 0.20F} : std::array<float, 3>{0.38F, 0.64F, 0.96F};
        bones.push_back(bone);
    }
    return bones;
}

void PoseDatabaseWindow::SetStatus(const std::string& text, const bool problem) {
    if (!m_status) {
        return;
    }
    m_status->setText(text);
    m_status->setColor(problem ? prism::ThemeColor(&prism::Theme::error) : prism::ThemeColor(&prism::Theme::textDim));
}

// ------------------------------------------------------------------------------------------------- build

prism::Ref<prism::Widget> PoseDatabaseWindow::Build() {
    auto window = prism::vbox();
    if (m_embedded) {
        // In an Entity Editor the tab row above is the header; the toolbar still sits over the body.
        auto bar = prism::make<prism::Border>();
        bar->setBackground(prism::ThemeColor(&prism::Theme::header));
        bar->setChild(BuildToolbar());
        window->add(bar);
    } else {
        window->add(BuildHeader());
    }

    auto body = prism::make<prism::Splitter>(prism::Orientation::Horizontal);
    auto left = prism::make<prism::Splitter>(prism::Orientation::Vertical);
    left->add(Editor::Panel(BuildLeft()), prism::Splitter::Pane{0.0F, 220.0F, 1e9F, true});
    left->add(Editor::Panel(BuildRight()), prism::Splitter::Pane{300.0F, 160.0F, 700.0F, false});
    body->add(left, prism::Splitter::Pane{400.0F, 320.0F, 700.0F, false});
    body->add(BuildCenter(), prism::Splitter::Pane{0.0F, 420.0F, 1e9F, true});
    window->add(body, prism::Slot{1.0F});

    auto footer = prism::hbox(8.0F);
    m_status = prism::make<prism::Label>("", prism::FontRole::Small);
    m_status->setColor(prism::ThemeColor(&prism::Theme::textDim));
    footer->add(m_status, prism::Slot{1.0F, {}, prism::HAlign::Fill, prism::VAlign::Center});
    window->add(Editor::WindowFooter(footer));

    m_shownRevision = 0U;
    if (m_embedded) {
        return window;
    }
    auto frame = prism::make<prism::Border>();
    frame->setBackground(prism::ThemeColor(&prism::Theme::window));
    frame->setBorder(prism::ThemeColor(&prism::Theme::border), prism::Margin(1.0F));
    frame->setChild(window);
    return frame;
}

prism::Ref<prism::Widget> PoseDatabaseWindow::BuildHeader() {
    m_tab = prism::make<Editor::DocumentTab>();
    m_tab->setFallbackIcon(prism::Icon::PoseDatabase);
    m_tab->setName(Utf8(m_path.stem()));

    Editor::EditorHeaderDesc desc;
    desc.documentTab = m_tab;
    desc.toolbarRow = BuildToolbar();
    desc.onClose = [this] { RequestClose(); };
    desc.menus.push_back({"File", [this] {
        std::vector<prism::MenuItem> items;
        items.push_back(prism::MenuItem::Item("Save", [this] { Save(); }, "Ctrl+S", prism::Icon::Save));
        items.push_back(prism::MenuItem::Item("Build Database", [this] { StartBuild(); }, "", prism::Icon::Play));
        items.push_back(prism::MenuItem::Sep());
        items.push_back(prism::MenuItem::Item("Close", [this] { RequestClose(); }, "", prism::Icon::Close));
        return items;
    }});
    desc.menus.push_back({"Edit", [this] {
        prism::MenuItem undo = prism::MenuItem::Item("Undo", [this] {
            if (m_document.Undo()) { ++m_revision; }
        }, "Ctrl+Z", prism::Icon::Undo);
        undo.enabled = m_document.CanUndo();
        prism::MenuItem redo = prism::MenuItem::Item("Redo", [this] {
            if (m_document.Redo()) { ++m_revision; }
        }, "Ctrl+Y", prism::Icon::Redo);
        redo.enabled = m_document.CanRedo();
        return std::vector<prism::MenuItem>{std::move(undo), std::move(redo)};
    }});
    desc.menus.push_back({"Help", [] {
        return std::vector<prism::MenuItem>{
            prism::MenuItem::Item("A Pose Database lists the clips to search and the channels that describe a pose.", {}).disabled(),
            prism::MenuItem::Item("Pick an animation library for the clips, then Build Database.", {}).disabled()};
    }});
    return Editor::BuildEditorHeader(std::move(desc));
}

prism::Ref<prism::Widget> PoseDatabaseWindow::BuildToolbar() {
    auto row = prism::hbox(4.0F);
    row->setPadding(prism::Margin(6.0F, 1.0F, 6.0F, 1.0F));

    m_saveButton = Editor::ToolButton(prism::Icon::Save, "Save the database (Ctrl+S)", "Save");
    m_saveButton->onClick = [this] { Save(); };
    row->add(m_saveButton, Centre());
    m_undoButton = Editor::ToolButton(prism::Icon::Undo, "Undo the last edit");
    m_undoButton->onClick = [this] {
        if (m_document.Undo()) { ++m_revision; }
    };
    row->add(m_undoButton, Centre());
    m_redoButton = Editor::ToolButton(prism::Icon::Redo, "Redo");
    m_redoButton->onClick = [this] {
        if (m_document.Redo()) { ++m_revision; }
    };
    row->add(m_redoButton, Centre());
    row->add(prism::make<prism::Separator>(), prism::Slot{0.0F, prism::Margin(4.0F, 2.0F, 4.0F, 2.0F)});

    m_buildButton = prism::make<prism::Button>("Build Database", prism::Icon::Play, prism::ButtonStyle::Primary);
    m_buildButton->setTooltip("Reads the enabled clips and writes the search database beside this asset");
    m_buildButton->onClick = [this] {
        if (IsBuilding()) {
            CancelBuild();
        } else {
            StartBuild();
        }
    };
    row->add(m_buildButton, Centre());
    m_progress = prism::make<prism::ProgressBar>();
    row->add(m_progress, prism::Slot{0.0F, prism::Margin(6.0F, 0.0F, 6.0F, 0.0F), prism::HAlign::Left, prism::VAlign::Center});
    m_progressText = Dim("");
    row->add(m_progressText, Centre());
    return row;
}

prism::Ref<prism::Widget> PoseDatabaseWindow::BuildLeft() {
    auto column = prism::vbox(6.0F);
    column->setPadding(prism::Margin(8.0F));

    column->add(Heading("Animation Library"));
    auto slot = prism::hbox(4.0F);
    m_libraryButton = prism::make<prism::Button>("Choose animation library...", prism::Icon::AnimLibrary);
    m_libraryButton->setTooltip("The clips of this library are the clips the database searches");
    m_libraryButton->onClick = [this] { ShowLibraryMenu(m_libraryButton->rect()); };
    slot->add(m_libraryButton, prism::Slot{1.0F, {}, prism::HAlign::Fill, prism::VAlign::Center});
    auto clear = Editor::ToolButton(prism::Icon::Close, "Remove the animation library");
    clear->onClick = [this] {
        m_document.ClearAnimationLibrary();
        ++m_revision;
    };
    slot->add(clear, Centre());
    column->add(slot);

    column->add(Heading("Clips"));
    auto tools = prism::hbox(4.0F);
    auto filter = prism::make<prism::TextInput>("", "Filter clips");
    filter->setLeadingIcon(prism::Icon::Search);
    filter->setClearable(true);
    filter->onChanged = [this](const std::string& text) {
        m_filter = text;
        m_shownRevision = 0U;
    };
    tools->add(filter, prism::Slot{1.0F, {}, prism::HAlign::Fill, prism::VAlign::Center});
    auto all = prism::make<prism::Button>("All");
    all->setTooltip("Search every clip");
    all->onClick = [this] {
        if (m_document.SetAllClipsEnabled(true)) { ++m_revision; }
    };
    tools->add(all, Centre());
    auto none = prism::make<prism::Button>("None");
    none->setTooltip("Search no clip");
    none->onClick = [this] {
        if (m_document.SetAllClipsEnabled(false)) { ++m_revision; }
    };
    tools->add(none, Centre());
    column->add(tools);

    m_clips = prism::make<ClipTable>();
    m_clips->addColumn({"on", "On", 44.0F, 36.0F, false, false, prism::HAlign::Center});
    m_clips->addColumn({"clip", "Clip", 240.0F, 80.0F});
    m_clips->addColumn({"loop", "Loop", 52.0F, 40.0F, false, false, prism::HAlign::Center});
    m_clips->addColumn({"tags", "Tags", 200.0F, 60.0F});
    m_clips->cellText = [this](const int row, const int col) -> std::string {
        if (row < 0 || row >= static_cast<int>(m_visible.size())) {
            return {};
        }
        const DocumentClip& clip = m_document.Clips()[static_cast<std::size_t>(m_visible[static_cast<std::size_t>(row)])];
        switch (col) {
        case 0: return clip.enabled ? "1" : "0";
        case 1: return clip.name;
        case 2: return clip.looping ? "1" : "0";
        default: return JoinStrings(clip.tags);
        }
    };
    m_clips->paintCell = [this](prism::Canvas& canvas, const int row, const int col, const prism::Rect cell, bool) {
        if (row < 0 || row >= static_cast<int>(m_visible.size())) {
            return;
        }
        const DocumentClip& clip = m_document.Clips()[static_cast<std::size_t>(m_visible[static_cast<std::size_t>(row)])];
        const prism::Theme& theme = prism::theme();
        if (col == 0 || col == 2) {
            const bool on = col == 0 ? clip.enabled : clip.looping;
            const prism::Rect box(cell.x + cell.w * 0.5F - 7.0F, cell.y + cell.h * 0.5F - 7.0F, 14.0F, 14.0F);
            canvas.fillRoundRect(box, 3.0F, on ? theme.accent : theme.field);
            canvas.strokeRoundRect(box, 3.0F, on ? theme.accent : theme.border);
            if (on) {
                canvas.line({box.x + 3.0F, box.y + 7.0F}, {box.x + 6.0F, box.y + 10.0F}, theme.accentText, 1.6F);
                canvas.line({box.x + 6.0F, box.y + 10.0F}, {box.x + 11.0F, box.y + 4.0F}, theme.accentText, 1.6F);
            }
            return;
        }
        const prism::Color color = clip.missing ? theme.error : (clip.enabled ? theme.text : theme.textDisabled);
        const std::string text = col == 1 ? (clip.missing ? clip.name + "  (missing)" : clip.name) : JoinStrings(clip.tags);
        canvas.textIn(prism::fontFor(col == 3 ? prism::FontRole::Small : prism::FontRole::Regular),
                      {cell.x + 6.0F, cell.y, cell.w - 8.0F, cell.h}, text, col == 3 ? theme.textDim : color);
    };
    m_clips->onCellClick = [this](const int row, const int col) {
        if (row < 0 || row >= static_cast<int>(m_visible.size())) {
            return;
        }
        const DocumentClip& clip = m_document.Clips()[static_cast<std::size_t>(m_visible[static_cast<std::size_t>(row)])];
        if (col == 0 && m_document.SetClipEnabled(clip.clip, !clip.enabled)) {
            ++m_revision;
        } else if (col == 2 && m_document.SetClipLooping(clip.clip, !clip.looping)) {
            ++m_revision;
        }
    };
    m_clips->onActivate = [this](const int) { EditTags(SelectedClips()); };
    m_clips->onContext = [this](const int, const prism::Vec2 at) { ShowClipMenu(at); };
    column->add(m_clips, prism::Slot{1.0F});

    m_clipSummary = Dim("");
    column->add(m_clipSummary);
    return column;
}

prism::Ref<prism::Widget> PoseDatabaseWindow::BuildRight() {
    auto column = prism::vbox(6.0F);
    column->setPadding(prism::Margin(8.0F));

    // The field's text goes to the document on Enter or when the field loses the keyboard.
    const auto field = [this](const std::string& placeholder, std::function<bool(const std::string&)> apply) {
        auto input = prism::make<prism::TextInput>("", placeholder);
        std::weak_ptr<prism::TextInput> weak = input;
        const auto commit = [this, weak, apply](const std::string&) {
            if (auto w = weak.lock()) {
                if (apply(w->text())) {
                    ++m_revision;
                } else {
                    m_shownRevision = 0U;   // put the shown value back
                }
            }
        };
        input->onCommit = commit;
        input->onBlur = [commit] { commit({}); };
        return input;
    };

    m_idField = field("Database id", [this](const std::string& text) {
        const std::string id = Trim(text);
        if (id.empty() || id == m_document.Schema().id) {
            return false;
        }
        m_document.EditSchema([&id](PoseSchema& schema) { schema.id = id; });
        return true;
    });
    m_rateField = field("Samples per second", [this](const std::string& text) {
        float rate = 0.0F;
        if (!ParseFloat(text, rate) || rate == m_document.Schema().sampleRate) {
            return false;
        }
        m_document.EditSchema([rate](PoseSchema& schema) { schema.sampleRate = rate; });
        return true;
    });
    m_rootField = field("Root joint", [this](const std::string& text) {
        const std::string joint = Trim(text);
        if (joint == m_document.Schema().rootJoint) {
            return false;
        }
        m_document.EditSchema([&joint](PoseSchema& schema) { schema.rootJoint = joint; });
        return true;
    });
    m_forwardField = field("x, y, z", [this](const std::string& text) {
        const std::vector<std::string> parts = SplitList(text);
        float v[3] = {};
        if (parts.size() != 3U || !ParseFloat(parts[0], v[0]) || !ParseFloat(parts[1], v[1]) || !ParseFloat(parts[2], v[2])) {
            return false;
        }
        const Math::Vector3 axis{v[0], v[1], v[2]};
        if (axis == m_document.Schema().forwardAxis) {
            return false;
        }
        m_document.EditSchema([axis](PoseSchema& schema) { schema.forwardAxis = axis; });
        return true;
    });
    m_tagsField = field("comma separated, e.g. walk, run, turn", [this](const std::string& text) {
        std::vector<std::string> tags = SplitList(text);
        if (tags == m_document.Schema().tags) {
            return false;
        }
        m_document.EditSchema([&tags](PoseSchema& schema) { schema.tags = std::move(tags); });
        return true;
    });

    column->add(Heading("Database Details"));
    auto grid = prism::make<prism::PropertyGrid>();
    const int category = grid->addCategory("Identity", true);
    grid->addRow(category, "Id", m_idField, "The id nodes and the runtime refer to this database by");
    grid->addRow(category, "Sample rate", m_rateField, "Poses are sampled from each clip at this rate");
    grid->addRow(category, "Root joint", m_rootField, "Ground position and facing are taken from this joint");
    grid->addRow(category, "Forward axis", m_forwardField, "The root joint's own axis that points where the character faces");
    grid->addRow(category, "Tags", m_tagsField, "Names a clip may carry; searches can ask for or avoid them");
    column->add(grid);


    column->add(Heading("Build"));
    auto options = prism::make<prism::PropertyGrid>();
    const int buildCategory = options->addCategory("Output", true);
    m_quantization = prism::make<prism::ComboBox>(std::vector<std::string>(kQuantizationNames.begin(), kQuantizationNames.end()));
    m_quantization->onChange = [this](const int selected) {
        if (selected >= 0 && selected < static_cast<int>(kQuantizationNames.size()) &&
            m_document.SetQuantization(kQuantizationNames[static_cast<std::size_t>(selected)])) {
            ++m_revision;
        }
    };
    options->addRow(buildCategory, "Quantization", m_quantization, "float32 is exact; float16 and uint8 are smaller and faster");
    m_index = prism::make<prism::ComboBox>(std::vector<std::string>(kIndexNames.begin(), kIndexNames.end()));
    m_index->onChange = [this](const int selected) {
        if (selected >= 0 && selected < static_cast<int>(kIndexNames.size()) &&
            m_document.SetIndex(kIndexNames[static_cast<std::size_t>(selected)])) {
            ++m_revision;
        }
    };
    options->addRow(buildCategory, "Index", m_index, "auto times each exact index on this database and keeps the fastest");
    column->add(options);
    m_buildSummary = Dim("");
    column->add(m_buildSummary);
    return column;
}

prism::Ref<prism::Widget> PoseDatabaseWindow::BuildCenter() {
    auto column = prism::vbox(0.0F);
    auto bottom = prism::vbox(0.0F);

    m_viewport = prism::make<prism::EngineView>();
    m_viewport->mode = prism::EngineView::Mode::Hole;
    m_viewport->onInput = [](const prism::EngineInput&) {};
    column->add(m_viewport, prism::Slot{1.0F});

    // Transport: play / pause, the scrubber and the clock.
    auto transport = prism::hbox(6.0F);
    transport->setPadding(prism::Margin(8.0F, 4.0F, 8.0F, 4.0F));
    m_playButton = Editor::ToolButton(prism::Icon::Pause, "Play or pause the preview");
    m_playButton->onClick = [this] { m_playing = !m_playing; };
    transport->add(m_playButton, Centre());
    m_scrubber = prism::make<prism::Slider>(0.0F, 1.0F, 0.0F);
    m_scrubber->setDecimals(2);
    m_scrubber->onChange = [this](const float value) {
        m_seeking = true;
        m_time = static_cast<double>(value) * (m_previewClip ? m_previewClip->durationSeconds : 0.0);
    };
    m_scrubber->onCommit = [this](float) { m_seeking = false; };
    transport->add(m_scrubber, prism::Slot{1.0F, {}, prism::HAlign::Fill, prism::VAlign::Center});
    m_clock = Dim("0.00 / 0.00 s", prism::FontRole::Mono);
    transport->add(m_clock, Centre());
    column->add(transport);

    // The panels under the viewport: one at a time, chosen by the tabs.
    m_bottomTabs = prism::make<prism::Segmented>();
    m_bottomTabs->add("Channels", prism::Icon::Layers, "The numbers that describe a pose");
    m_bottomTabs->add("Statistics", prism::Icon::Info, "What the database holds");
    m_bottomTabs->onSelect = [this](const int tab) { ShowBottomTab(tab); };
    auto tabRow = prism::hbox(0.0F);
    tabRow->setPadding(prism::Margin(8.0F, 2.0F, 8.0F, 2.0F));
    tabRow->add(m_bottomTabs, Centre());
    bottom->add(tabRow);

    m_bottomPanes.clear();
    m_bottomPanes.push_back(BuildChannelsPane());
    m_bottomPanes.push_back(BuildStatisticsPane());
    auto stack = prism::make<prism::Overlay>();
    for (const auto& pane : m_bottomPanes) {
        stack->add(pane);
    }
    bottom->add(Editor::Panel(stack), prism::Slot{1.0F});
    ShowBottomTab(0);
    auto split = prism::make<prism::Splitter>(prism::Orientation::Vertical);
    split->add(column, prism::Splitter::Pane{0.0F, 240.0F, 1e9F, true});
    split->add(bottom, prism::Splitter::Pane{250.0F, 120.0F, 600.0F, false});
    return split;
}

prism::Ref<prism::Widget> PoseDatabaseWindow::BuildStatisticsPane() {
    auto column = prism::vbox(4.0F);
    column->setPadding(prism::Margin(10.0F, 8.0F, 10.0F, 8.0F));
    m_statRows.clear();
    for (int i = 0; i < 6; ++i) {
        auto row = prism::make<prism::Label>("", prism::FontRole::Regular);
        m_statRows.push_back(row);
        column->add(row);
    }
    return column;
}

void PoseDatabaseWindow::ShowBottomTab(const int tab) {
    for (std::size_t i = 0U; i < m_bottomPanes.size(); ++i) {
        m_bottomPanes[i]->setVisible(static_cast<int>(i) == tab);
    }
    if (m_bottomTabs) {
        m_bottomTabs->setSelected(tab);
    }
}

prism::Ref<prism::Widget> PoseDatabaseWindow::BuildChannelsPane() {
    auto column = prism::vbox(4.0F);
    column->setPadding(prism::Margin(8.0F, 4.0F, 8.0F, 6.0F));
    auto channelsHeader = prism::hbox(4.0F);
    channelsHeader->add(Heading("Channels"), prism::Slot{1.0F, {}, prism::HAlign::Fill, prism::VAlign::Center});
    auto add = Editor::ToolButton(prism::Icon::Plus, "Add a channel", "Add");
    add->onClick = [this] { EditChannel(-1); };
    channelsHeader->add(add, Centre());
    column->add(channelsHeader);

    m_channels = prism::make<prism::TableView>();
    m_channels->addColumn({"id", "Id", 120.0F, 60.0F, false});
    m_channels->addColumn({"kind", "Kind", 120.0F, 60.0F, false});
    m_channels->addColumn({"joint", "Joint", 90.0F, 50.0F, false});
    m_channels->addColumn({"offsets", "Offsets (s)", 100.0F, 50.0F, false});
    m_channels->addColumn({"weight", "Weight", 56.0F, 40.0F, false});
    m_channels->cellText = [this](const int row, const int col) -> std::string {
        const auto& channels = m_document.Schema().channels;
        if (row < 0 || row >= static_cast<int>(channels.size())) {
            return {};
        }
        const FeatureChannel& channel = channels[static_cast<std::size_t>(row)];
        switch (col) {
        case 0: return channel.id;
        case 1: return std::string(ChannelKindName(channel.kind));
        case 2: return channel.joint;
        case 3: return JoinFloats(channel.offsetsSeconds);
        default: return FormatFloat(channel.weight);
        }
    };
    m_channels->onActivate = [this](const int row) { EditChannel(row); };
    m_channels->onContext = [this](const int row, const prism::Vec2 at) {
        std::vector<prism::MenuItem> items;
        items.push_back(prism::MenuItem::Item("Edit...", [this, row] { EditChannel(row); }, "", prism::Icon::Settings));
        items.push_back(prism::MenuItem::Item("Duplicate", [this, row] { DuplicateChannel(row); }, "", prism::Icon::Copy));
        items.push_back(prism::MenuItem::Sep());
        items.push_back(prism::MenuItem::Item("Remove", [this, row] { RemoveChannel(row); }, "Del", prism::Icon::Trash));
        prism::showContextMenu(std::move(items), at);
    };
    column->add(m_channels, prism::Slot{1.0F});

    m_problem = prism::make<prism::Label>("", prism::FontRole::Small);
    m_problem->setColor(prism::ThemeColor(&prism::Theme::error));
    column->add(m_problem);
    return column;
}

// ---------------------------------------------------------------------------------------------- refresh

void PoseDatabaseWindow::Refresh() {
    const bool building = IsBuilding();
    if (m_saveButton) {
        m_saveButton->setEnabled(m_document.IsDirty());
    }
    if (m_undoButton) {
        m_undoButton->setEnabled(m_document.CanUndo() && !building);
    }
    if (m_redoButton) {
        m_redoButton->setEnabled(m_document.CanRedo() && !building);
    }
    if (m_buildButton) {
        m_buildButton->setText(building ? "Cancel Build" : "Build Database");
        m_buildButton->setIcon(building ? prism::Icon::Stop : prism::Icon::Play);
    }
    if (m_tab) {
        m_tab->setName(Utf8(m_path.stem()));
        m_tab->setDirty(m_document.IsDirty());
    }
    if (m_shownRevision == m_revision && m_filter == m_shownFilter) {
        return;
    }
    m_shownRevision = m_revision;
    m_shownFilter = m_filter;

    const PoseSchema& schema = m_document.Schema();
    const auto show = [](const std::shared_ptr<prism::TextInput>& input, const std::string& text) {
        if (input && input->text() != text) {
            input->setText(text);
        }
    };
    show(m_idField, schema.id);
    show(m_rateField, FormatFloat(schema.sampleRate));
    show(m_rootField, schema.rootJoint);
    show(m_forwardField, FormatFloat(schema.forwardAxis.x) + ", " + FormatFloat(schema.forwardAxis.y) + ", " +
                             FormatFloat(schema.forwardAxis.z));
    show(m_tagsField, JoinStrings(schema.tags));
    if (m_quantization) {
        m_quantization->setSelected(IndexOf(kQuantizationNames.data(), kQuantizationNames.size(), m_document.Quantization()));
    }
    if (m_index) {
        m_index->setSelected(IndexOf(kIndexNames.data(), kIndexNames.size(), m_document.Index()));
    }
    if (m_problem) {
        m_problem->setText(m_document.SchemaProblem());
    }
    if (m_libraryButton) {
        std::string label = "Choose animation library...";
        if (!(m_document.AnimationLibrary() == Asset::AssetGuid{})) {
            const std::filesystem::path path =
                m_editor.GetActiveServices().GetAssetDatabase().Resolve(m_document.AnimationLibrary());
            label = path.empty() ? "Library not found" : Utf8(path.stem());
        }
        m_libraryButton->setText(std::move(label));
    }
    RefreshClips();
    RefreshChannels();
    RefreshStatistics();
}

void PoseDatabaseWindow::RefreshStatistics() {
    if (m_statRows.size() < 6U) {
        return;
    }
    const PoseSchema& schema = m_document.Schema();
    std::uint32_t dimensions = 0U;
    for (const FeatureChannel& channel : schema.channels) {
        dimensions += ChannelKindDimensions(channel.kind) * static_cast<std::uint32_t>(channel.offsetsSeconds.size());
    }
    std::error_code error;
    const std::filesystem::path output = m_document.OutputPath();
    const bool built = std::filesystem::is_regular_file(output, error);
    const std::uintmax_t bytes = built ? std::filesystem::file_size(output, error) : 0U;
    m_statRows[0]->setText("Clips searched: " + std::to_string(m_document.EnabledClipCount()) + " of " +
                           std::to_string(m_document.Clips().size()));
    m_statRows[1]->setText("Channels: " + std::to_string(schema.channels.size()) + "   Dimensions: " +
                           std::to_string(dimensions) + " of " + std::to_string(kMaximumFeatureDimensions));
    m_statRows[2]->setText("Sample rate: " + FormatFloat(schema.sampleRate) + " poses per second");
    m_statRows[3]->setText("Tags: " + (schema.tags.empty() ? std::string("none") : JoinStrings(schema.tags)));
    m_statRows[4]->setText("Quantization: " + m_document.Quantization() + "   Index: " + m_document.Index());
    m_statRows[5]->setText(built ? "Built database: " + Utf8(output.filename()) + ", " + std::to_string(bytes / 1024U) + " KiB"
                                 : "Built database: not built yet");
}

void PoseDatabaseWindow::RefreshClips() {
    m_visible.clear();
    std::string needle = m_filter;
    std::ranges::transform(needle, needle.begin(), [](const unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const auto& clips = m_document.Clips();
    for (std::size_t i = 0U; i < clips.size(); ++i) {
        if (!needle.empty()) {
            std::string name = clips[i].name;
            std::ranges::transform(name, name.begin(), [](const unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (name.find(needle) == std::string::npos) {
                continue;
            }
        }
        m_visible.push_back(static_cast<int>(i));
    }
    if (m_clips) {
        m_clips->setRowCount(static_cast<int>(m_visible.size()));
    }
    if (m_clipSummary) {
        m_clipSummary->setText(std::to_string(m_document.EnabledClipCount()) + " of " + std::to_string(clips.size()) +
                               " clips searched" + (m_visible.size() != clips.size() ? "  -  " + std::to_string(m_visible.size()) + " shown" : ""));
    }
}

void PoseDatabaseWindow::RefreshChannels() {
    if (m_channels) {
        m_channels->setRowCount(static_cast<int>(m_document.Schema().channels.size()));
    }
}

// ----------------------------------------------------------------------------------------------- actions

void PoseDatabaseWindow::Save() {
    const DocumentResult result = m_document.Save();
    ++m_revision;
    SetStatus(result.IsOk() ? "Saved." : result.message, !result.IsOk());
}

void PoseDatabaseWindow::StartBuild() {
    if (IsBuilding()) {
        return;
    }
    DocumentBuildPlan plan;
    const DocumentResult prepared = m_document.PrepareBuild(plan);
    if (!prepared.IsOk()) {
        SetStatus(prepared.message, true);
        return;
    }
    auto job = std::make_shared<Job>();
    job->job = DatabaseBuildJob::StartBuild(m_editor.GetActiveServices().GetThreadPool(), std::move(plan.schema),
                                            std::move(plan.clips), plan.options);
    if (!job->job) {
        SetStatus("The build could not be started.", true);
        return;
    }
    job->name = m_document.Id();
    m_job = std::move(job);
    SetStatus("Building...");
}

void PoseDatabaseWindow::CancelBuild() {
    if (IsBuilding()) {
        m_job->job->Cancel();
        SetStatus("Cancelling...");
    }
}

void PoseDatabaseWindow::FollowBuild() {
    if (!IsBuilding()) {
        if (m_progress) {
            m_progress->setValue(0.0F);
        }
        return;
    }
    const JobProgress progress = m_job->job->Progress();
    if (m_progress) {
        m_progress->setValue(progress.clipsTotal == 0U ? 0.0F : static_cast<float>(progress.clipsDone) / static_cast<float>(progress.clipsTotal));
    }
    if (m_progressText) {
        m_progressText->setText(std::to_string(progress.clipsDone) + " / " + std::to_string(progress.clipsTotal) + " clips");
    }
    if (!m_job->job->IsFinished()) {
        return;
    }
    BuildResult result;
    PoseDatabase database;
    const bool taken = m_job->job->Take(result, database);
    m_job.reset();
    if (m_progressText) {
        m_progressText->setText("");
    }
    if (!taken) {
        SetStatus("The build produced nothing.", true);
        return;
    }
    if (!result.IsOk()) {
        SetStatus(result.message.empty() ? "The build failed." : result.message, true);
        return;
    }
    const DocumentResult written = m_document.WriteBuilt(database);
    if (!written.IsOk()) {
        SetStatus(written.message, true);
        return;
    }
    const std::string summary = std::to_string(database.SampleCount()) + " poses, " + std::to_string(database.Dimensions()) +
                                " dimensions, written to " + Utf8(m_document.OutputPath().filename());
    ++m_revision;
    SetStatus("Built: " + summary + ".");
    if (m_buildSummary) {
        m_buildSummary->setText("Last build: " + summary + (result.droppedSamples != 0U ? ", " + std::to_string(result.droppedSamples) + " left out at clip ends" : ""));
    }
}

void PoseDatabaseWindow::RequestClose() {
    if (m_closeAsked) {
        return;
    }
    if (!m_document.IsDirty() && !IsBuilding()) {
        m_gone = true;
        return;
    }
    m_closeAsked = true;
    auto content = prism::make<prism::Label>(IsBuilding() ? "A build is running. Closing cancels it." : "This database has unsaved changes.");
    content->setPadding(prism::Margin(8.0F));
    std::vector<prism::DialogButton> buttons;
    buttons.push_back({"Cancel", false, [this] { m_closeAsked = false; }});
    buttons.push_back({"Don't Save", false, [this] {
        m_closeAsked = false;
        CancelBuild();
        m_gone = true;
    }});
    if (m_document.IsDirty()) {
        buttons.push_back({"Save", true, [this] {
            m_closeAsked = false;
            Save();
            if (!m_document.IsDirty()) {
                CancelBuild();
                m_gone = true;
            }
        }});
    }
    prism::showDialog("Close Pose Database", content, std::move(buttons), 420.0F);
}

void PoseDatabaseWindow::ShowLibraryMenu(const prism::Rect anchor) {
    std::vector<prism::MenuItem> items;
    const Asset::ProjectFileSnapshot snapshot = m_editor.GetActiveServices().GetProjectFileIndex().GetSnapshot();
    for (const Asset::ProjectFileEntry& entry : snapshot.entries) {
        if (entry.kind != Asset::ProjectFileEntryKind::File || !entry.registeredAssetGuid.has_value() ||
            entry.relativePath.extension() != ".aeanimlib") {
            continue;
        }
        const Asset::AssetGuid guid = *entry.registeredAssetGuid;
        const std::filesystem::path absolute = snapshot.contentRoot / entry.relativePath;
        items.push_back(prism::MenuItem::Item(Utf8(entry.relativePath), [this, guid, absolute] {
            const DocumentResult result = m_document.SetAnimationLibrary(guid, absolute);
            ++m_revision;
            SetStatus(result.IsOk() ? "Animation library set." : result.message, !result.IsOk());
        }, "", prism::Icon::AnimLibrary));
    }
    if (items.empty()) {
        items.push_back(prism::MenuItem::Item("No Animation Library in the project. Create one from + Add > Animation.", {}).disabled());
    }
    prism::showSearchMenu(std::move(items), anchor, prism::PopupPlacement::Below, "Search animation libraries");
}

std::vector<std::size_t> PoseDatabaseWindow::SelectedClips() const {
    std::vector<std::size_t> out;
    if (!m_clips) {
        return out;
    }
    for (const int row : m_clips->selection()) {
        if (row >= 0 && row < static_cast<int>(m_visible.size())) {
            out.push_back(static_cast<std::size_t>(m_visible[static_cast<std::size_t>(row)]));
        }
    }
    return out;
}

void PoseDatabaseWindow::ShowClipMenu(const prism::Vec2 at) {
    const std::vector<std::size_t> picked = SelectedClips();
    if (picked.empty()) {
        return;
    }
    const auto apply = [this, picked](const std::function<void(const DocumentClip&)>& change) {
        const std::vector<DocumentClip> clips = m_document.Clips();   // the edits below change the document's own list
        for (const std::size_t index : picked) {
            if (index < clips.size()) {
                change(clips[index]);
            }
        }
        ++m_revision;
    };
    std::vector<prism::MenuItem> items;
    items.push_back(prism::MenuItem::Item("Search these clips", [apply, this] {
        apply([this](const DocumentClip& c) { (void)m_document.SetClipEnabled(c.clip, true); });
    }));
    items.push_back(prism::MenuItem::Item("Skip these clips", [apply, this] {
        apply([this](const DocumentClip& c) { (void)m_document.SetClipEnabled(c.clip, false); });
    }));
    items.push_back(prism::MenuItem::Sep());
    items.push_back(prism::MenuItem::Item("Mark as looping", [apply, this] {
        apply([this](const DocumentClip& c) { (void)m_document.SetClipLooping(c.clip, true); });
    }));
    items.push_back(prism::MenuItem::Item("Mark as not looping", [apply, this] {
        apply([this](const DocumentClip& c) { (void)m_document.SetClipLooping(c.clip, false); });
    }));
    items.push_back(prism::MenuItem::Sep());
    items.push_back(prism::MenuItem::Item("Tags...", [this, picked] { EditTags(picked); }));
    prism::showContextMenu(std::move(items), at);
}

void PoseDatabaseWindow::EditTags(std::vector<std::size_t> clips) {
    const auto& all = m_document.Clips();
    clips.erase(std::remove_if(clips.begin(), clips.end(), [&all](const std::size_t i) { return i >= all.size(); }), clips.end());
    if (clips.empty()) {
        return;
    }
    const std::vector<std::string>& names = m_document.Schema().tags;
    if (names.empty()) {
        SetStatus("The schema has no tags yet. Add some under Schema > Tags.", true);
        return;
    }
    auto boxes = std::make_shared<std::vector<std::shared_ptr<prism::CheckBox>>>();
    auto content = prism::vbox(4.0F);
    content->setPadding(prism::Margin(8.0F));
    for (const std::string& name : names) {
        bool every = true;
        for (const std::size_t index : clips) {
            const auto& tags = all[index].tags;
            every = every && std::ranges::find(tags, name) != tags.end();
        }
        auto box = prism::make<prism::CheckBox>(name, every);
        boxes->push_back(box);
        content->add(box);
    }
    std::vector<Asset::AssetGuid> guids;
    guids.reserve(clips.size());
    for (const std::size_t index : clips) {
        guids.push_back(all[index].clip);
    }
    prism::showDialog(clips.size() == 1U ? "Tags of " + all[clips.front()].name : "Tags of " + std::to_string(clips.size()) + " clips",
                      content,
                      {{"Cancel", false, {}},
                       {"Apply", true, [this, guids, boxes, names] {
                           std::vector<std::string> chosen;
                           for (std::size_t i = 0U; i < names.size(); ++i) {
                               if ((*boxes)[i]->checked()) {
                                   chosen.push_back(names[i]);
                               }
                           }
                           for (const Asset::AssetGuid guid : guids) {
                               (void)m_document.SetClipTags(guid, chosen);
                           }
                           ++m_revision;
                       }}},
                      360.0F);
}

void PoseDatabaseWindow::EditChannel(const int index) {
    const auto& channels = m_document.Schema().channels;
    const bool isNew = index < 0 || index >= static_cast<int>(channels.size());
    FeatureChannel channel;
    if (isNew) {
        channel.id = "channel" + std::to_string(channels.size() + 1U);
        channel.joint = "";
    } else {
        channel = channels[static_cast<std::size_t>(index)];
    }
    std::vector<std::string> kindNames;
    int kindSelected = 0;
    for (std::size_t i = 0U; i < kChannelKinds.size(); ++i) {
        kindNames.emplace_back(ChannelKindName(kChannelKinds[i]));
        if (kChannelKinds[i] == channel.kind) {
            kindSelected = static_cast<int>(i);
        }
    }
    auto id = prism::make<prism::TextInput>(channel.id, "Channel id");
    auto kind = prism::make<prism::ComboBox>(kindNames, kindSelected);
    auto joint = prism::make<prism::TextInput>(channel.joint, "Joint (position and velocity channels)");
    auto offsets = prism::make<prism::TextInput>(JoinFloats(channel.offsetsSeconds), "Seconds, comma separated");
    auto weight = prism::make<prism::TextInput>(FormatFloat(channel.weight), "Weight");
    auto grid = prism::make<prism::PropertyGrid>();
    const int category = grid->addCategory("Channel", true);
    grid->addRow(category, "Id", id);
    grid->addRow(category, "Kind", kind, "What the channel measures");
    grid->addRow(category, "Joint", joint, "Only joint position and joint velocity read a joint");
    grid->addRow(category, "Offsets", offsets, "When to read it: 0 is now, negative is the past");
    grid->addRow(category, "Weight", weight, "How much it counts in a distance, relative to the others");
    prism::showDialog(isNew ? "Add Channel" : "Edit Channel", grid,
                      {{"Cancel", false, {}},
                       {isNew ? "Add" : "Apply", true, [this, index, isNew, id, kind, joint, offsets, weight] {
                           FeatureChannel edited;
                           edited.id = Trim(id->text());
                           edited.kind = kChannelKinds[static_cast<std::size_t>(std::clamp(kind->selected(), 0, static_cast<int>(kChannelKinds.size()) - 1))];
                           edited.joint = Trim(joint->text());
                           edited.offsetsSeconds.clear();
                           for (const std::string& item : SplitList(offsets->text())) {
                               float value = 0.0F;
                               if (ParseFloat(item, value)) {
                                   edited.offsetsSeconds.push_back(value);
                               }
                           }
                           if (edited.offsetsSeconds.empty()) {
                               edited.offsetsSeconds.push_back(0.0F);
                           }
                           if (!ParseFloat(weight->text(), edited.weight)) {
                               edited.weight = 1.0F;
                           }
                           m_document.EditSchema([&](PoseSchema& schema) {
                               if (isNew) {
                                   schema.channels.push_back(std::move(edited));
                               } else if (index >= 0 && index < static_cast<int>(schema.channels.size())) {
                                   schema.channels[static_cast<std::size_t>(index)] = std::move(edited);
                               }
                           });
                           ++m_revision;
                       }}},
                      460.0F);
}

void PoseDatabaseWindow::RemoveChannel(const int index) {
    if (index < 0 || index >= static_cast<int>(m_document.Schema().channels.size())) {
        return;
    }
    m_document.EditSchema([index](PoseSchema& schema) { schema.channels.erase(schema.channels.begin() + index); });
    ++m_revision;
}

void PoseDatabaseWindow::DuplicateChannel(const int index) {
    const auto& channels = m_document.Schema().channels;
    if (index < 0 || index >= static_cast<int>(channels.size())) {
        return;
    }
    FeatureChannel copy = channels[static_cast<std::size_t>(index)];
    copy.id += "_copy";
    m_document.EditSchema([&copy](PoseSchema& schema) { schema.channels.push_back(std::move(copy)); });
    ++m_revision;
}

} // namespace AE::PoseDrive
