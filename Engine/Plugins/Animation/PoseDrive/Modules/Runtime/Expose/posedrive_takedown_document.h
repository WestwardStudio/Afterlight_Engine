// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_document.h"
#include "posedrive_takedown_contact.h"
#include "posedrive_takedown_search.h"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace AE::PoseDrive {

// The takedown set as the editor edits it, with no user interface in it: the open `.aetakedown`, every edit as one undo
// step applied to a copy and checked before it is kept, the problems of the set (against the clips of an animation
// library when one is given) and a test that says which rows fit two characters standing where they are, why the others
// do not and whether the characters are in place to start.

/// The asset kind of a `.aetakedown` file (the engine's `.ae*` envelope kinds, ae_assets.h).
inline constexpr std::uint32_t kPoseTakedownKind = 25U;

/// A new, valid `.aetakedown` at `path`: the id taken from the file name and one row to start from (the victim within
/// two and a half metres, each character playing a clip of the name `takedown_attacker` / `takedown_victim`, to be
/// replaced by the author's own).
[[nodiscard]] bool CreateStarterTakedownSet(const DocumentIo& io, const std::filesystem::path& path);

/// Which of the two characters of a row.
enum class TakedownWho : std::uint8_t { Attacker, Victim };
/// Which end of a row.
enum class HandoffSlot : std::uint8_t { Exit, Interrupted };

/// What the numbers say about one row.
struct TakedownTestRow final {
    std::size_t row = 0U;
    bool fits = false;
    /// How comfortably it fits (see `TakedownCandidate`); 0 when it does not.
    double margin = 0.0;
    /// When it does not fit: the first start condition that fails, in words ("partner.distance is 4.2, needs 0 to 2.5").
    std::string reason;
    /// When it fits: whether both characters stand where the clips want them, and how far each is from there.
    bool ready = false;
    float attackerGround = 0.0F;
    float victimGround = 0.0F;
};

struct TakedownTestResult final {
    /// One per row, in order.
    std::vector<TakedownTestRow> rows;
    /// The rows that fit, the most comfortable first.
    std::vector<std::size_t> ranked;
    /// Set when a pose is not finite.
    std::string problem;
};

/// One thing wrong or worth knowing about the set.
struct TakedownProblem final {
    enum class Kind : std::uint8_t { Invalid, Repeated, ClipMissing };
    Kind kind = Kind::Invalid;
    /// The row it is about, or -1.
    int row = -1;
    std::string text;
};

class TakedownDocument final {
public:
    explicit TakedownDocument(DocumentIo io);

    [[nodiscard]] DocumentResult Open(const std::filesystem::path& path);
    [[nodiscard]] DocumentResult Save();
    [[nodiscard]] bool IsOpen() const noexcept {
        return m_open;
    }
    [[nodiscard]] bool IsDirty() const noexcept {
        return m_open && m_set != m_saved;
    }
    [[nodiscard]] const std::filesystem::path& Path() const noexcept {
        return m_path;
    }
    [[nodiscard]] const TakedownSet& Set() const noexcept {
        return m_set;
    }

    // Edits. Each is one undo step and returns the reason it was refused (the set is then unchanged), or empty.
    [[nodiscard]] std::string SetId(const std::string& id);
    /// The animation library the roles' clips are in (a project path; empty for none). Refused when `LibraryPathProblem` says so.
    [[nodiscard]] std::string SetLibrary(const std::string& path);
    /// A new row after `after` (-1: at the top), a copy of the starter row under `id`.
    [[nodiscard]] std::string AddRow(int after, const std::string& id);
    [[nodiscard]] std::string DuplicateRow(std::size_t row);
    /// Refused for the last row.
    [[nodiscard]] std::string RemoveRow(std::size_t row);
    /// Moves a row so it ends at index `to`.
    [[nodiscard]] std::string MoveRow(std::size_t from, std::size_t to);
    /// Renames a row (its pair follows).
    [[nodiscard]] std::string RenameRow(std::size_t row, const std::string& id);
    [[nodiscard]] std::string SetAnchorSide(std::size_t row, AnchorSide side);
    [[nodiscard]] std::string SetTolerance(std::size_t row, float ground, float turn);
    /// The clip a character plays in the row.
    [[nodiscard]] std::string SetClip(std::size_t row, TakedownWho who, const std::string& clip);
    /// The place and facing the character's clip is built around, in the clip's root frame.
    [[nodiscard]] std::string SetRoleAnchor(std::size_t row, TakedownWho who, const PlanarPose& anchor);
    [[nodiscard]] std::string AddStartCondition(std::size_t row, const TraversalCondition& condition);
    [[nodiscard]] std::string SetStartCondition(std::size_t row, std::size_t condition, const TraversalCondition& value);
    /// A row with none fits wherever the characters stand.
    [[nodiscard]] std::string RemoveStartCondition(std::size_t row, std::size_t condition);
    [[nodiscard]] std::string SetHandoff(std::size_t row, HandoffSlot slot, TakedownWho who, const Handoff& handoff);

    [[nodiscard]] bool CanUndo() const noexcept {
        return !m_undo.empty();
    }
    [[nodiscard]] bool CanRedo() const noexcept {
        return !m_redo.empty();
    }
    bool Undo();
    bool Redo();

    /// What is wrong with the set, then the rows that repeat the start conditions of an earlier one (the earlier is
    /// always tried first on a tie, so the later adds nothing); with `clipExists`, the clips the rows name that the
    /// animation library does not have.
    [[nodiscard]] std::vector<TakedownProblem> Problems(const std::function<bool(const std::string& clip)>& clipExists = {}) const;
    /// Which rows fit an attacker and a victim standing at these poses (`graphNumbers` supplies every number that is not
    /// about the partner), and for each that does not, why.
    [[nodiscard]] TakedownTestResult Test(const PlanarPose& attacker, const PlanarPose& victim, const TraversalNumberFn& graphNumbers) const;

private:
    [[nodiscard]] std::string Apply(const std::function<std::string(TakedownSet&)>& edit);

    DocumentIo m_io;
    bool m_open = false;
    std::filesystem::path m_path;
    TakedownSet m_set;
    TakedownSet m_saved;
    std::vector<TakedownSet> m_undo;
    std::vector<TakedownSet> m_redo;
};

} // namespace AE::PoseDrive
