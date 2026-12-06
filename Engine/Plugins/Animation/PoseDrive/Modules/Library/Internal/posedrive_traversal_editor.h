// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "ae_plugin.hpp"
#include "posedrive_traversal_document.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace AE::PoseDrive {

/// The Traversal Rules editor, built out of the engine's widgets (ae.ui.v1) and shown by a window of its own.
///
///   [ Save | Undo Redo | + Rule ]
///   [ the rules: name, when it fits, the tags that serve it, what the test says | the numbers the rules read ]
///   [ test: a value per number, and which rules fit | problems, checked against a pose database of the project ]
///   [ status ]
///
/// A click on a cell opens a menu for it. The document (`TraversalDocument`) holds every edit; this class shows it and
/// sends edits to it. Every callback it gives the editor holds a weak reference to it, so a widget outliving the editor
/// answers nothing.
class TraversalEditor final : public std::enable_shared_from_this<TraversalEditor> {
public:
    explicit TraversalEditor(std::string path);
    ~TraversalEditor();
    TraversalEditor(const TraversalEditor&) = delete;
    TraversalEditor& operator=(const TraversalEditor&) = delete;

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
    [[nodiscard]] ae::Widget BuildRulesPane();
    [[nodiscard]] ae::Widget BuildNumbersPane();
    [[nodiscard]] ae::Widget BuildTestPane();
    [[nodiscard]] ae::Widget BuildProblemsPane();

    void Refresh();
    void RebuildTestStrip();
    void RunTest();
    void SetStatus(const std::string& text, bool problem = false);
    void Changed() {
        ++m_revision;
    }
    /// What an edit of the document answered: a refusal goes to the status line, an accepted edit shows.
    void Report(const std::string& refusal);

    [[nodiscard]] std::string CellText(int row, int column) const;
    void CellClicked(int row, int column, float x, float y);
    void ShowRuleMenu(int row, float x, float y);
    void ShowConditionsMenu(int row, float x, float y);
    void ShowTagsMenu(int row, float x, float y);

    void AskText(const std::string& title, const std::string& label, const std::string& initial, const std::string& accept,
                 std::function<void(const std::string&)> onAccepted);
    void AddRuleDialog(int after);
    /// `condition` of `rule`, or a new one when `condition` is -1.
    void ConditionDialog(int rule, int condition);
    void AddTagDialog(int rule);

    /// The pose databases of the project (by id) and the loaded entry of the one chosen to check against.
    [[nodiscard]] std::vector<std::string> ProjectDatabases() const;
    [[nodiscard]] std::shared_ptr<const LibraryEntry> CheckedEntry() const;
    /// Every number the rules read, once each, in the order they first appear.
    [[nodiscard]] std::vector<std::string> NumbersRead() const;

    std::string m_path;
    TraversalDocument m_document;
    std::string m_error;
    std::function<void()> m_onClosed;
    std::function<void(bool)> m_onDirty;
    bool m_closeAsked = false;
    bool m_shownDirty = false;

    std::uint64_t m_revision = 1U;
    std::uint64_t m_shownRevision = 0U;
    /// What the test strip was built from (the numbers the rules read); a change rebuilds it.
    std::string m_structure;
    bool m_testStale = true;

    // The numbers the test gives; one missing from the map is "not set".
    std::map<std::string, double> m_testNumbers;
    TraversalTestResult m_test;
    std::vector<TraversalProblem> m_problemList;
    std::vector<std::string> m_databases;
    std::string m_checkAgainst;

    ae::Widget m_saveButton;
    ae::Widget m_undoButton;
    ae::Widget m_redoButton;
    ae::Table m_rules;
    ae::Table m_numbers;
    ae::Widget m_testRows;
    ae::Widget m_testResult;
    ae::Table m_problems;
    ae::Widget m_problemSummary;
    ae::Widget m_databaseCombo;
    ae::Widget m_status;
};

} // namespace AE::PoseDrive
