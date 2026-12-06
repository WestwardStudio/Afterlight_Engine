// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_document.h"
#include "posedrive_traversal_library.h"
#include "posedrive_traversal_rules.h"

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace AE::PoseDrive {

// The traversal rules as the editor edits them, with no user interface in it: the open `.aetraversal`, every edit as one
// undo step applied to a copy and checked before it is kept, the problems of the rules (against a pose database when
// one is given) and a test that says which rules fit for given numbers and why the others do not.

/// The asset kind of a `.aetraversal` file (the engine's `.ae*` envelope kinds, ae_assets.h).
inline constexpr std::uint32_t kPoseTraversalKind = 22U;

/// A new, valid `.aetraversal` at `path`: the id taken from the file name and one rule to start from (a condition on the
/// obstacle's height and one tag), to be edited.
[[nodiscard]] bool CreateStarterTraversalRules(const DocumentIo& io, const std::filesystem::path& path);

/// What the numbers say about one rule.
struct TraversalTestRow final {
    std::size_t rule = 0U;
    bool fits = false;
    /// How comfortably it fits (see `TraversalMatch`); 0 when it does not.
    double margin = 0.0;
    /// When it does not fit: the first condition that fails, in words ("obstacle.height is 2.1, needs 0.5 to 1.4"), or
    /// the number that was not given.
    std::string reason;
};

struct TraversalTestResult final {
    /// One per rule, in order.
    std::vector<TraversalTestRow> rows;
    /// The rules that fit, the most comfortable first.
    std::vector<TraversalMatch> ranked;
};

/// One thing wrong or worth knowing about the rules.
struct TraversalProblem final {
    enum class Kind : std::uint8_t { Invalid, Repeated, TagMissing, Unserved, Conflicting };
    Kind kind = Kind::Invalid;
    /// The rule it is about, or -1.
    int rule = -1;
    std::string text;
};

class TraversalDocument final {
public:
    explicit TraversalDocument(DocumentIo io);

    [[nodiscard]] DocumentResult Open(const std::filesystem::path& path);
    [[nodiscard]] DocumentResult Save();
    [[nodiscard]] bool IsOpen() const noexcept {
        return m_open;
    }
    [[nodiscard]] bool IsDirty() const noexcept {
        return m_open && m_rules != m_saved;
    }
    [[nodiscard]] const std::filesystem::path& Path() const noexcept {
        return m_path;
    }
    [[nodiscard]] const TraversalRules& Rules() const noexcept {
        return m_rules;
    }

    // Edits. Each is one undo step and returns the reason it was refused (the rules are then unchanged), or empty.
    [[nodiscard]] std::string SetId(const std::string& id);
    /// A new rule after `after` (-1: at the top) with its first condition and tag (a rule needs both to be valid).
    [[nodiscard]] std::string AddRule(int after, const std::string& id, const TraversalCondition& condition, const std::string& tag);
    [[nodiscard]] std::string DuplicateRule(std::size_t rule);
    /// Refused for the last rule.
    [[nodiscard]] std::string RemoveRule(std::size_t rule);
    /// Moves a rule so it ends at index `to`.
    [[nodiscard]] std::string MoveRule(std::size_t from, std::size_t to);
    [[nodiscard]] std::string RenameRule(std::size_t rule, const std::string& id);
    [[nodiscard]] std::string AddCondition(std::size_t rule, const TraversalCondition& condition);
    [[nodiscard]] std::string SetCondition(std::size_t rule, std::size_t condition, const TraversalCondition& value);
    /// Refused for a rule's last condition.
    [[nodiscard]] std::string RemoveCondition(std::size_t rule, std::size_t condition);
    [[nodiscard]] std::string AddTag(std::size_t rule, const std::string& tag);
    /// Refused for a rule's last tag.
    [[nodiscard]] std::string RemoveTag(std::size_t rule, const std::string& tag);
    /// Renames a tag in every rule that has it.
    [[nodiscard]] std::string RenameTag(const std::string& from, const std::string& to);

    [[nodiscard]] bool CanUndo() const noexcept {
        return !m_undo.empty();
    }
    [[nodiscard]] bool CanRedo() const noexcept {
        return !m_redo.empty();
    }
    bool Undo();
    bool Redo();

    /// What is wrong with the rules, then the rules that repeat an earlier one; with `entry` (a loaded pose database), the
    /// tags it does not have, the rules no clip serves and the clips whose requirements contradict their rule.
    [[nodiscard]] std::vector<TraversalProblem> Problems(const LibraryEntry* entry = nullptr) const;
    /// Which rules fit for `numbers` and, for every rule, why it does not.
    [[nodiscard]] TraversalTestResult Test(const TraversalNumberFn& numbers) const;

private:
    [[nodiscard]] std::string Apply(const std::function<std::string(TraversalRules&)>& edit);

    DocumentIo m_io;
    bool m_open = false;
    std::filesystem::path m_path;
    TraversalRules m_rules;
    TraversalRules m_saved;
    std::vector<TraversalRules> m_undo;
    std::vector<TraversalRules> m_redo;
};

} // namespace AE::PoseDrive
