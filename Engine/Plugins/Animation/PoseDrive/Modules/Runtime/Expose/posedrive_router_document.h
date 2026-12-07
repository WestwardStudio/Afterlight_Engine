// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_document.h"
#include "posedrive_router.h"

#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace AE::PoseDrive {

// The Pose Router as the editor edits it, with no user interface in it: the open `.aeposerouter`, every edit as one undo
// step applied to a copy and checked before it is kept, a bulk fill of rows, the problems of the table and a test that
// says which row wins for given inputs and why the rows above it did not.

/// The asset kind of a `.aeposerouter` file (the engine's `.ae*` envelope kinds, ae_assets.h).
inline constexpr std::uint32_t kPoseRouterKind = 21U;

/// A new, valid `.aeposerouter` at `path`: the id taken from the file name, one enum input and no rows yet.
[[nodiscard]] bool CreateStarterPoseRouter(const DocumentIo& io, const std::filesystem::path& path);

/// What the table says for given inputs.
struct RouterTestRow final {
    std::size_t route = 0U;
    bool holds = false;
    /// The first input that failed, empty when the row holds.
    std::string failedInput;
    bool inputMissing = false;
};

struct RouterTestResult final {
    RouterMatch match;
    /// Every row, in order, with whether it holds for the inputs.
    std::vector<RouterTestRow> rows;
};

/// One thing wrong or worth knowing about the table.
struct RouterProblem final {
    enum class Kind : std::uint8_t { Invalid, Unreachable, Uncovered, TooLarge };
    Kind kind = Kind::Invalid;
    /// The row it is about, or -1.
    int route = -1;
    std::string text;
};

class RouterDocument final {
public:
    explicit RouterDocument(DocumentIo io);

    [[nodiscard]] DocumentResult Open(const std::filesystem::path& path);
    [[nodiscard]] DocumentResult Save();
    [[nodiscard]] bool IsOpen() const noexcept {
        return m_open;
    }
    [[nodiscard]] bool IsDirty() const noexcept {
        return m_open && m_router != m_saved;
    }
    [[nodiscard]] const std::filesystem::path& Path() const noexcept {
        return m_path;
    }
    [[nodiscard]] const Router& Table() const noexcept {
        return m_router;
    }

    // Edits. Each is one undo step and returns the reason it was refused (the table is then unchanged), or empty.
    /// A new column; every row gets an open cell for it. A flag gets off/on, an enum one value named "Default".
    [[nodiscard]] std::string AddInput(const std::string& name, RouterInputKind kind);
    /// Removes a column and the cell of every row in it.
    [[nodiscard]] std::string RemoveInput(std::size_t input);
    [[nodiscard]] std::string RenameInput(std::size_t input, const std::string& name);
    /// Adds a value to an enum column.
    [[nodiscard]] std::string AddValue(std::size_t input, const std::string& name, double value);
    /// Renames a value, in every cell that names it.
    [[nodiscard]] std::string RenameValue(std::size_t input, const std::string& from, const std::string& to);
    /// Refused while a row's cell names the value.
    [[nodiscard]] std::string RemoveValue(std::size_t input, const std::string& name);
    /// Sets one cell. A cell that does not fit its column is refused.
    [[nodiscard]] std::string SetCell(std::size_t route, std::size_t input, const RouterCell& cell);
    /// A new row after `after` (-1: at the top) with open cells and the given result (exactly one of the two).
    [[nodiscard]] std::string AddRoute(int after, const std::string& database, const std::string& router);
    [[nodiscard]] std::string DuplicateRoute(std::size_t route);
    [[nodiscard]] std::string RemoveRoute(std::size_t route);
    /// Moves a row so it ends at index `to`.
    [[nodiscard]] std::string MoveRoute(std::size_t from, std::size_t to);
    [[nodiscard]] std::string RenameRoute(std::size_t route, const std::string& id);
    [[nodiscard]] std::string SetResult(std::size_t route, const std::string& database, const std::string& router);
    /// Adds a row for every combination of the values of `inputs` (enum and flag columns), appended at the end, with an
    /// `Is` cell per chosen column and the given result. Each row is named from `nameTemplate`, where `{input}` stands for
    /// the value chosen for that input ("{stance}_{gait}"). Combinations an existing row already names are skipped.
    /// Refused above `maximumRows` rows (and above the router's limit).
    [[nodiscard]] std::string BulkFill(const std::vector<std::size_t>& inputs, const std::string& nameTemplate, const std::string& database,
                                       const std::string& router, std::size_t maximumRows, std::size_t* added = nullptr);

    [[nodiscard]] bool CanUndo() const noexcept {
        return !m_undo.empty();
    }
    [[nodiscard]] bool CanRedo() const noexcept {
        return !m_redo.empty();
    }
    bool Undo();
    bool Redo();

    /// What is wrong with the table, then the rows that never win and the combinations nothing accepts.
    [[nodiscard]] std::vector<RouterProblem> Problems() const;
    /// Which row wins for `inputs` (an input not in the map is missing) and, for every row, whether it holds.
    [[nodiscard]] RouterTestResult Test(const std::map<std::string, double>& inputs, const RouterLookupFn& lookup = {}) const;

private:
    [[nodiscard]] std::string Apply(const std::function<std::string(Router&)>& edit);

    DocumentIo m_io;
    bool m_open = false;
    std::filesystem::path m_path;
    Router m_router;
    Router m_saved;
    std::vector<Router> m_undo;
    std::vector<Router> m_redo;
};

} // namespace AE::PoseDrive
