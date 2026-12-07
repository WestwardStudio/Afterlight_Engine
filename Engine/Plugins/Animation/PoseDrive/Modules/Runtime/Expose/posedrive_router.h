// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace AE::PoseDrive {

// A Pose Router is a table that says which pose database a character searches, from its state. Each column reads one
// named input of the graph (an enum such as stance or gait, a flag, or a number); each row (a route) holds one cell per
// column and a result, either a database or another router. Rows are tried from the top and the first row whose cells all
// hold decides. A cell can be left open ("any"). Nothing here knows what a state is called: the enum values, their
// numbers and the inputs are all in the asset, and the graph supplies each input as a number (an enum is the number of
// its value, a flag is 0 or 1).

inline constexpr std::uint32_t kRouterSchemaVersion = 1U;
inline constexpr std::size_t kMaximumRouterInputs = 16U;
inline constexpr std::size_t kMaximumRouterRoutes = 1024U;
inline constexpr std::size_t kMaximumRouterValues = 64U;
inline constexpr std::size_t kMaximumRouterDepth = 8U;
inline constexpr std::size_t kMaximumRouterFileBytes = 4U * 1024U * 1024U;

enum class RouterInputKind : std::uint8_t {
    /// Named values, each a number the graph supplies.
    Enum,
    /// A number; its cells are ranges.
    Number,
    /// 0 or 1; the values are `off` and `on`.
    Flag,
};

struct RouterValue final {
    std::string name;
    double value = 0.0;
    [[nodiscard]] bool operator==(const RouterValue&) const noexcept = default;
};

struct RouterInput final {
    /// The graph's number parameter this column reads.
    std::string name;
    RouterInputKind kind = RouterInputKind::Enum;
    /// Enum: the values. Flag: filled in as off=0, on=1. Number: empty.
    std::vector<RouterValue> values;
    [[nodiscard]] bool operator==(const RouterInput&) const noexcept = default;
};

enum class RouterCellOp : std::uint8_t {
    /// The cell is open: any value (also the input missing).
    Any = 0,
    /// Enum and flag: the value is `names[0]`.
    Is,
    Not,
    /// The value is one of `names`.
    OneOf,
    NoneOf,
    /// Number: `min <= value <= max`.
    Range,
    /// Number: outside `min..max`.
    Outside,
};

struct RouterCell final {
    RouterCellOp op = RouterCellOp::Any;
    std::vector<std::string> names;
    double min = 0.0;
    double max = 0.0;
    [[nodiscard]] bool operator==(const RouterCell&) const noexcept = default;
};

struct RouterRoute final {
    std::string id;
    /// One per input, in order; an open cell is `Any`.
    std::vector<RouterCell> cells;
    /// The result: a database name or a router name (exactly one is set).
    std::string database;
    std::string router;
    [[nodiscard]] bool operator==(const RouterRoute&) const noexcept = default;
};

struct Router final {
    std::string id;
    std::vector<RouterInput> inputs;
    std::vector<RouterRoute> routes;
    [[nodiscard]] bool operator==(const Router&) const noexcept = default;
};

enum class RouterCode : std::uint8_t {
    Valid = 0,
    FileTooLarge,
    ParseError,
    WrongType,
    MissingField,
    UnknownField,
    OutOfRange,
    Invalid,
};

struct RouterResult final {
    RouterCode code = RouterCode::Invalid;
    /// The offending field, as a path, when there is one.
    std::string field;
    std::string message;
    [[nodiscard]] bool IsValid() const noexcept {
        return code == RouterCode::Valid;
    }
};

/// Why a router cannot be used (empty: it can): names, duplicate ids, cells that do not fit their column, a route
/// without exactly one result, limits.
[[nodiscard]] std::string ValidateRouter(const Router& router);

/// Strict: unknown fields, wrong types and everything `ValidateRouter` refuses are errors.
[[nodiscard]] RouterResult ParseRouter(std::string_view jsonText, Router& out);
/// The router as the JSON `ParseRouter` reads (it must be valid).
[[nodiscard]] std::string WriteRouterJson(const Router& router);

/// The number of `input` value `name`, or false.
[[nodiscard]] bool RouterValueOf(const RouterInput& input, std::string_view name, double& out) noexcept;

using RouterNumberFn = std::function<bool(const std::string& name, double& out)>;
/// The router of that name, or null (for a route whose result is a router).
using RouterLookupFn = std::function<std::shared_ptr<const Router>(const std::string& id)>;

struct RouterMatch final {
    /// Index of the route that decided, in the router it was found in; -1 when none did.
    int route = -1;
    /// The database the matching route names.
    std::string database;
    /// The routers entered, outermost first, ending with the one the route was found in; with `route` it says which row.
    std::vector<std::string> path;
    /// The id of the route that decided.
    std::string routeId;
    /// Inputs the graph did not have that a row needed (those rows were skipped).
    std::vector<std::string> missingInputs;
    /// What went wrong (a nested router that does not exist, nesting too deep or in a loop); empty otherwise.
    std::string problem;
    [[nodiscard]] bool Found() const noexcept {
        return route >= 0;
    }
};

/// Walks the router's rows from the top. A row whose nested router matches nothing falls through to the next row.
[[nodiscard]] RouterMatch EvaluateRouter(const Router& router, const RouterNumberFn& number, const RouterLookupFn& lookup);

/// Whether row `routeIndex` holds, and why not when it does not (the first column that failed).
struct RouterRowCheck final {
    bool holds = false;
    std::string failedInput;
    bool inputMissing = false;
};
[[nodiscard]] RouterRowCheck CheckRouterRow(const Router& router, std::size_t routeIndex, const RouterNumberFn& number);

struct RouterAnalysis final {
    /// Rows no combination of inputs ever reaches (an earlier row always wins).
    std::vector<std::size_t> unreachable;
    /// Examples of input combinations no row accepts, as text ("stance=Crouch, gait=Run"); at most 8.
    std::vector<std::string> uncovered;
    std::size_t uncoveredCount = 0U;
    /// The table had too many combinations to look at; nothing above is reliable.
    bool skipped = false;
};

/// Looks at every combination of the enum and flag values (and, for numbers, of values around every range edge) and
/// reports rows that can never win and combinations that nothing accepts. A row whose result is a router counts as
/// accepting what its cells accept.
[[nodiscard]] RouterAnalysis AnalyzeRouter(const Router& router);

/// Routers by id. Thread-safe; entries are shared, so a node holding one is not disturbed by a replacement.
class RouterLibrary final {
public:
    /// Adds or replaces the router under its own id after `ValidateRouter`; the problem, or empty.
    [[nodiscard]] std::string Set(const Router& router);
    bool Remove(const std::string& id);
    [[nodiscard]] std::shared_ptr<const Router> Find(const std::string& id) const;
    [[nodiscard]] std::size_t Count() const;
    /// The ids held, in alphabetical order.
    [[nodiscard]] std::vector<std::string> Ids() const;
    [[nodiscard]] RouterLookupFn Lookup() const;

private:
    mutable std::mutex m_mutex;
    std::unordered_map<std::string, std::shared_ptr<const Router>> m_routers;
};

} // namespace AE::PoseDrive
