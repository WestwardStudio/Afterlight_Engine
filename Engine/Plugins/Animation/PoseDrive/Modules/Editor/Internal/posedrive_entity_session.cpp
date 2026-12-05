// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_entity_session.h"

#include "editor.h"
#include "posedrive_database_window.h"
#include "posedrive_editor.h"
#include "prism/Controls.h"
#include "prism/Menu.h"
#include "prism/SearchMenu.h"

#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace AE::PoseDrive {

namespace {

std::string Utf8(const std::filesystem::path& path) {
    const auto text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}

/// A Pose Database open as a tab of an Entity Editor.
class PoseDatabaseWorkspace final : public Editor::IEntityWorkspace {
public:
    PoseDatabaseWorkspace(Editor::Editor& editor, Editor::EditorHost& host, const std::filesystem::path& path)
        : m_path(path), m_window(std::make_unique<PoseDatabaseWindow>(editor, host, path)) {}

    [[nodiscard]] bool Start() {
        return m_window->StartEmbedded();
    }
    [[nodiscard]] const std::filesystem::path& Path() const noexcept {
        return m_path;
    }
    [[nodiscard]] std::string Id() const override {
        return Utf8(m_path);
    }
    [[nodiscard]] std::string Name() const override {
        return Utf8(m_path.stem());
    }
    [[nodiscard]] prism::Icon TabIcon() const override {
        return prism::Icon::PoseDatabase;
    }
    [[nodiscard]] bool Dirty() const override {
        return m_window->Document().IsDirty();
    }
    [[nodiscard]] prism::Ref<prism::Widget> Root() override {
        if (!m_root) {
            m_root = m_window->BuildEmbedded();
        }
        return m_root;
    }
    void Update(const int window, const bool) override {
        if (m_root) {
            m_window->Update(window);
        }
    }
    void CollectViews(const int window, std::vector<Editor::EditorHost::ViewImage>& views) override {
        m_window->CollectViews(window, views);
    }
    void Save() override {
        m_window->Save();
    }
    void RequestClose() override {
        m_window->RequestClose();
    }
    [[nodiscard]] bool Closed() const override {
        return m_window->Gone();
    }

private:
    std::filesystem::path m_path;
    std::unique_ptr<PoseDatabaseWindow> m_window;
    prism::Ref<prism::Widget> m_root;
};

class PoseDriveEntitySession final : public Editor::IEntityEditorSession {
public:
    PoseDriveEntitySession(Editor::Editor& editor, Editor::EditorHost& host, const std::filesystem::path& entityAsset)
        : m_editor(editor), m_host(host), m_entity(entityAsset) {
        const std::string link = ReadEntityDatabaseLink(entityAsset);
        if (!link.empty()) {
            m_linked = ContentRoot() / link;
            if (std::filesystem::exists(m_linked)) {
                Open(m_linked, false);
            }
        }
        m_button = prism::make<prism::Button>("", prism::Icon::PoseDatabase, prism::ButtonStyle::Toolbar);
        m_button->setTooltip("The Pose Database this entity searches: pick one, or open the linked one");
        m_button->onClick = [this] { ShowMenu(); };
        UpdateLabel();
    }

    [[nodiscard]] prism::Ref<prism::Widget> SlotWidget() override {
        return m_button;
    }

    [[nodiscard]] std::vector<std::shared_ptr<Editor::IEntityWorkspace>> Workspaces() override {
        if (m_workspace && m_workspace->Closed()) {
            m_workspace.reset();
            UpdateLabel();
        }
        std::vector<std::shared_ptr<Editor::IEntityWorkspace>> list;
        if (m_workspace) {
            list.push_back(m_workspace);
        }
        return list;
    }

    [[nodiscard]] std::shared_ptr<Editor::IEntityWorkspace> TakeActivation() override {
        return std::exchange(m_activate, nullptr);
    }

private:
    [[nodiscard]] std::filesystem::path ContentRoot() const {
        return m_editor.GetActiveServices().GetProjectFileIndex().GetSnapshot().contentRoot;
    }

    /// Shows the database as a tab. `link` writes the choice beside the entity.
    void Open(const std::filesystem::path& path, const bool link) {
        if (m_workspace && m_workspace->Path() == path) {
            m_activate = m_workspace;
            return;
        }
        if (m_workspace && m_workspace->Dirty()) {
            // Its own prompt: save, discard or keep it. The pick is made again afterwards.
            m_workspace->RequestClose();
            return;
        }
        auto workspace = std::make_shared<PoseDatabaseWorkspace>(m_editor, m_host, path);
        if (!workspace->Start()) {
            return;
        }
        m_workspace = std::move(workspace);
        m_linked = path;
        if (link) {
            std::error_code ec;
            WriteEntityDatabaseLink(m_entity, Utf8(std::filesystem::relative(path, ContentRoot(), ec)));
            m_activate = m_workspace;
        }
        UpdateLabel();
    }

    void Unlink() {
        if (m_workspace && m_workspace->Dirty()) {
            m_workspace->RequestClose();
            return;
        }
        m_workspace.reset();
        m_linked.clear();
        WriteEntityDatabaseLink(m_entity, {});
        UpdateLabel();
    }

    void UpdateLabel() {
        if (m_button) {
            m_button->setText(m_linked.empty() ? "Pose Database" : "Pose Database: " + Utf8(m_linked.stem()));
        }
    }

    void ShowMenu() {
        std::vector<prism::MenuItem> items;
        if (!m_linked.empty()) {
            items.push_back(prism::MenuItem::Item("Open " + Utf8(m_linked.filename()), [this] {
                if (m_workspace) {
                    m_activate = m_workspace;
                } else {
                    Open(m_linked, true);
                }
            }, "", prism::Icon::PoseDatabase));
            items.push_back(prism::MenuItem::Item("Clear", [this] { Unlink(); }, "", prism::Icon::Close));
            items.push_back(prism::MenuItem::Sep());
        }
        const Asset::ProjectFileSnapshot snapshot = m_editor.GetActiveServices().GetProjectFileIndex().GetSnapshot();
        bool any = false;
        for (const Asset::ProjectFileEntry& entry : snapshot.entries) {
            if (entry.kind != Asset::ProjectFileEntryKind::File || entry.relativePath.extension() != kPoseDatabaseExtension) {
                continue;
            }
            any = true;
            const std::filesystem::path absolute = snapshot.contentRoot / entry.relativePath;
            items.push_back(prism::MenuItem::Item(Utf8(entry.relativePath), [this, absolute] { Open(absolute, true); },
                                                  "", prism::Icon::PoseDatabase));
        }
        if (!any) {
            items.push_back(prism::MenuItem::Item("No Pose Database in the project. Create one from + Add > Animation.", {}).disabled());
        }
        prism::showSearchMenu(std::move(items), m_button->rect(), prism::PopupPlacement::Below, "Search pose databases");
    }

    Editor::Editor& m_editor;
    Editor::EditorHost& m_host;
    std::filesystem::path m_entity;
    std::filesystem::path m_linked;
    std::shared_ptr<PoseDatabaseWorkspace> m_workspace;
    std::shared_ptr<Editor::IEntityWorkspace> m_activate;
    std::shared_ptr<prism::Button> m_button;
};

std::filesystem::path LinkFile(const std::filesystem::path& entityAsset) {
    std::filesystem::path link = entityAsset;
    link += ".posedrive";
    return link;
}

} // namespace

std::filesystem::path EntityDatabaseLinkPath(const std::filesystem::path& entityAsset) {
    return LinkFile(entityAsset);
}

std::string ReadEntityDatabaseLink(const std::filesystem::path& entityAsset) {
    std::ifstream in(LinkFile(entityAsset));
    std::string line;
    if (!in || !std::getline(in, line)) {
        return {};
    }
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
        line.pop_back();
    }
    return line;
}

bool WriteEntityDatabaseLink(const std::filesystem::path& entityAsset, const std::string& relative) {
    const std::filesystem::path file = LinkFile(entityAsset);
    std::error_code ec;
    if (relative.empty()) {
        std::filesystem::remove(file, ec);
        return !ec;
    }
    std::ofstream out(file, std::ios::trunc);
    out << relative << '\n';
    return static_cast<bool>(out);
}

std::shared_ptr<Editor::IEntityEditorSession> MakePoseDriveEntitySession(Editor::Editor& editor, Editor::EditorHost& host,
                                                                         const std::filesystem::path& entityAsset) {
    return std::make_shared<PoseDriveEntitySession>(editor, host, entityAsset);
}

} // namespace AE::PoseDrive
