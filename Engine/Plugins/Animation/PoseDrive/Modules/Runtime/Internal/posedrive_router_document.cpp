// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_router_document.h"

#include <algorithm>
#include <set>
#include <utility>

namespace AE::PoseDrive {
namespace {

constexpr std::size_t kMaximumUndoSteps = 200U;

[[nodiscard]] DocumentResult Fail(const DocumentCode code, std::string message) {
    return DocumentResult{code, std::move(message)};
}

[[nodiscard]] std::string ReplaceAll(std::string text, const std::string& from, const std::string& to) {
    for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
    return text;
}

/// A route id not used yet, starting from `stem`.
[[nodiscard]] std::string UniqueRouteId(const Router& router, const std::string& stem) {
    const auto used = [&](const std::string& id) {
        return std::ranges::any_of(router.routes, [&](const RouterRoute& r) { return r.id == id; });
    };
    if (!stem.empty() && !used(stem)) {
        return stem;
    }
    const std::string base = stem.empty() ? "route" : stem;
    for (std::size_t n = 2U;; ++n) {
        std::string candidate = base + "_" + std::to_string(n);
        if (!used(candidate)) {
            return candidate;
        }
    }
}

[[nodiscard]] RouterRoute OpenRow(const Router& router, std::string id, const std::string& database, const std::string& nested) {
    RouterRoute route;
    route.id = std::move(id);
    route.cells.assign(router.inputs.size(), RouterCell{});
    route.database = database;
    route.router = nested;
    return route;
}

} // namespace

bool CreateStarterPoseRouter(const DocumentIo& io, const std::filesystem::path& path) {
    Router router;
    router.id = PathToUtf8(path.stem());
    router.inputs.push_back(RouterInput{"state", RouterInputKind::Enum, {{"Default", 0.0}}});
    return io.write && ValidateRouter(router).empty() && io.write(PathToUtf8(path), kPoseRouterKind, WriteRouterJson(router));
}

RouterDocument::RouterDocument(DocumentIo io) : m_io(std::move(io)) {}

DocumentResult RouterDocument::Open(const std::filesystem::path& path) {
    const std::optional<std::string> payload = m_io.read ? m_io.read(PathToUtf8(path), kPoseRouterKind) : std::nullopt;
    Router router;
    if (!payload.has_value()) {
        return Fail(DocumentCode::CannotRead, PathToUtf8(path.filename()) + " is not a readable Pose Router.");
    }
    if (const RouterResult parsed = ParseRouter(*payload, router); !parsed.IsValid()) {
        return Fail(DocumentCode::CannotRead, PathToUtf8(path.filename()) + ": " + (parsed.field.empty() ? parsed.message : parsed.field + ": " + parsed.message));
    }
    m_open = true;
    m_path = path;
    m_router = router;
    m_saved = std::move(router);
    m_undo.clear();
    m_redo.clear();
    return {};
}

DocumentResult RouterDocument::Save() {
    if (!m_open) {
        return Fail(DocumentCode::CannotWrite, "There is no Pose Router open.");
    }
    if (const std::string problem = ValidateRouter(m_router); !problem.empty()) {
        return Fail(DocumentCode::InvalidSchema, "The router is not valid, so it is not saved: " + problem);
    }
    if (!m_io.write || !m_io.write(PathToUtf8(m_path), kPoseRouterKind, WriteRouterJson(m_router))) {
        return Fail(DocumentCode::CannotWrite, "Could not write " + PathToUtf8(m_path.filename()) + ".");
    }
    m_saved = m_router;
    return {};
}

std::string RouterDocument::Apply(const std::function<std::string(Router&)>& edit) {
    if (!m_open) {
        return "There is no Pose Router open.";
    }
    Router copy = m_router;
    if (std::string problem = edit(copy); !problem.empty()) {
        return problem;
    }
    if (std::string problem = ValidateRouter(copy); !problem.empty()) {
        return problem;
    }
    if (copy == m_router) {
        return {};
    }
    m_undo.push_back(std::move(m_router));
    if (m_undo.size() > kMaximumUndoSteps) {
        m_undo.erase(m_undo.begin());
    }
    m_router = std::move(copy);
    m_redo.clear();
    return {};
}

bool RouterDocument::Undo() {
    if (m_undo.empty()) {
        return false;
    }
    m_redo.push_back(std::move(m_router));
    m_router = std::move(m_undo.back());
    m_undo.pop_back();
    return true;
}

bool RouterDocument::Redo() {
    if (m_redo.empty()) {
        return false;
    }
    m_undo.push_back(std::move(m_router));
    m_router = std::move(m_redo.back());
    m_redo.pop_back();
    return true;
}

std::string RouterDocument::AddInput(const std::string& name, const RouterInputKind kind) {
    return Apply([&](Router& router) -> std::string {
        RouterInput input{name, kind, {}};
        if (kind == RouterInputKind::Enum) {
            input.values = {{"Default", 0.0}};
        } else if (kind == RouterInputKind::Flag) {
            input.values = {{"off", 0.0}, {"on", 1.0}};
        }
        router.inputs.push_back(std::move(input));
        for (RouterRoute& route : router.routes) {
            route.cells.emplace_back();
        }
        return {};
    });
}

std::string RouterDocument::RemoveInput(const std::size_t input) {
    return Apply([&](Router& router) -> std::string {
        if (input >= router.inputs.size()) {
            return "There is no such input.";
        }
        router.inputs.erase(router.inputs.begin() + static_cast<std::ptrdiff_t>(input));
        for (RouterRoute& route : router.routes) {
            route.cells.erase(route.cells.begin() + static_cast<std::ptrdiff_t>(input));
        }
        return {};
    });
}

std::string RouterDocument::RenameInput(const std::size_t input, const std::string& name) {
    return Apply([&](Router& router) -> std::string {
        if (input >= router.inputs.size()) {
            return "There is no such input.";
        }
        router.inputs[input].name = name;
        return {};
    });
}

std::string RouterDocument::AddValue(const std::size_t input, const std::string& name, const double value) {
    return Apply([&](Router& router) -> std::string {
        if (input >= router.inputs.size() || router.inputs[input].kind != RouterInputKind::Enum) {
            return "Only an enum input has values to add.";
        }
        router.inputs[input].values.push_back(RouterValue{name, value});
        return {};
    });
}

std::string RouterDocument::RenameValue(const std::size_t input, const std::string& from, const std::string& to) {
    return Apply([&](Router& router) -> std::string {
        if (input >= router.inputs.size() || router.inputs[input].kind != RouterInputKind::Enum) {
            return "Only an enum input has values to rename.";
        }
        const auto value = std::ranges::find_if(router.inputs[input].values, [&](const RouterValue& v) { return v.name == from; });
        if (value == router.inputs[input].values.end()) {
            return "There is no value \"" + from + "\".";
        }
        value->name = to;
        for (RouterRoute& route : router.routes) {
            for (std::string& name : route.cells[input].names) {
                if (name == from) {
                    name = to;
                }
            }
        }
        return {};
    });
}

std::string RouterDocument::RemoveValue(const std::size_t input, const std::string& name) {
    return Apply([&](Router& router) -> std::string {
        if (input >= router.inputs.size() || router.inputs[input].kind != RouterInputKind::Enum) {
            return "Only an enum input has values to remove.";
        }
        for (const RouterRoute& route : router.routes) {
            if (std::ranges::find(route.cells[input].names, name) != route.cells[input].names.end()) {
                return "The row \"" + route.id + "\" uses the value \"" + name + "\".";
            }
        }
        std::erase_if(router.inputs[input].values, [&](const RouterValue& v) { return v.name == name; });
        return {};
    });
}

std::string RouterDocument::SetCell(const std::size_t route, const std::size_t input, const RouterCell& cell) {
    return Apply([&](Router& router) -> std::string {
        if (route >= router.routes.size() || input >= router.inputs.size()) {
            return "There is no such cell.";
        }
        router.routes[route].cells[input] = cell;
        return {};
    });
}

std::string RouterDocument::AddRoute(const int after, const std::string& database, const std::string& nested) {
    return Apply([&](Router& router) -> std::string {
        if (after < -1 || after >= static_cast<int>(router.routes.size())) {
            return "There is no such row to add after.";
        }
        router.routes.insert(router.routes.begin() + (after + 1), OpenRow(router, UniqueRouteId(router, "route"), database, nested));
        return {};
    });
}

std::string RouterDocument::DuplicateRoute(const std::size_t route) {
    return Apply([&](Router& router) -> std::string {
        if (route >= router.routes.size()) {
            return "There is no such row.";
        }
        RouterRoute copy = router.routes[route];
        copy.id = UniqueRouteId(router, copy.id);
        router.routes.insert(router.routes.begin() + static_cast<std::ptrdiff_t>(route) + 1, std::move(copy));
        return {};
    });
}

std::string RouterDocument::RemoveRoute(const std::size_t route) {
    return Apply([&](Router& router) -> std::string {
        if (route >= router.routes.size()) {
            return "There is no such row.";
        }
        router.routes.erase(router.routes.begin() + static_cast<std::ptrdiff_t>(route));
        return {};
    });
}

std::string RouterDocument::MoveRoute(const std::size_t from, const std::size_t to) {
    return Apply([&](Router& router) -> std::string {
        if (from >= router.routes.size() || to >= router.routes.size()) {
            return "There is no such row.";
        }
        RouterRoute moved = std::move(router.routes[from]);
        router.routes.erase(router.routes.begin() + static_cast<std::ptrdiff_t>(from));
        router.routes.insert(router.routes.begin() + static_cast<std::ptrdiff_t>(to), std::move(moved));
        return {};
    });
}

std::string RouterDocument::RenameRoute(const std::size_t route, const std::string& id) {
    return Apply([&](Router& router) -> std::string {
        if (route >= router.routes.size()) {
            return "There is no such row.";
        }
        router.routes[route].id = id;
        return {};
    });
}

std::string RouterDocument::SetResult(const std::size_t route, const std::string& database, const std::string& nested) {
    return Apply([&](Router& router) -> std::string {
        if (route >= router.routes.size()) {
            return "There is no such row.";
        }
        router.routes[route].database = database;
        router.routes[route].router = nested;
        return {};
    });
}

std::string RouterDocument::BulkFill(const std::vector<std::size_t>& inputs, const std::string& nameTemplate, const std::string& database,
                                     const std::string& nested, const std::size_t maximumRows, std::size_t* const added) {
    if (added != nullptr) {
        *added = 0U;
    }
    std::size_t count = 0U;
    const std::string problem = Apply([&](Router& router) -> std::string {
        if (inputs.empty()) {
            return "Choose at least one input to fill from.";
        }
        std::set<std::size_t> chosen(inputs.begin(), inputs.end());
        std::size_t combinations = 1U;
        for (const std::size_t input : chosen) {
            if (input >= router.inputs.size() || router.inputs[input].kind == RouterInputKind::Number) {
                return "Only enum and flag inputs can be filled from.";
            }
            combinations *= router.inputs[input].values.size();
            if (combinations > maximumRows || combinations > kMaximumRouterRoutes) {
                return "That makes more than " + std::to_string(std::min(maximumRows, kMaximumRouterRoutes)) + " rows.";
            }
        }
        // The value picked for each chosen column in turn, like the digits of a counter.
        const std::vector<std::size_t> columns(chosen.begin(), chosen.end());
        std::vector<std::size_t> pick(columns.size(), 0U);
        for (std::size_t n = 0U; n < combinations; ++n) {
            RouterRoute row = OpenRow(router, {}, database, nested);
            std::string name = nameTemplate.empty() ? std::string{} : nameTemplate;
            std::string defaultName;
            for (std::size_t c = 0U; c < columns.size(); ++c) {
                const RouterInput& input = router.inputs[columns[c]];
                const std::string& value = input.values[pick[c]].name;
                row.cells[columns[c]] = RouterCell{RouterCellOp::Is, {value}, 0.0, 0.0};
                name = ReplaceAll(name, "{" + input.name + "}", value);
                defaultName += (defaultName.empty() ? "" : "_") + value;
            }
            if (nameTemplate.empty()) {
                name = defaultName;
            }
            const bool exists = std::ranges::any_of(router.routes, [&](const RouterRoute& r) { return r.cells == row.cells; });
            if (!exists) {
                row.id = UniqueRouteId(router, name);
                router.routes.push_back(std::move(row));
                ++count;
            }
            for (std::size_t c = columns.size(); c-- > 0U;) {
                if (++pick[c] < router.inputs[columns[c]].values.size()) {
                    break;
                }
                pick[c] = 0U;
            }
        }
        return {};
    });
    if (problem.empty() && added != nullptr) {
        *added = count;
    }
    return problem;
}

std::vector<RouterProblem> RouterDocument::Problems() const {
    std::vector<RouterProblem> problems;
    if (!m_open) {
        return problems;
    }
    if (const std::string invalid = ValidateRouter(m_router); !invalid.empty()) {
        problems.push_back(RouterProblem{RouterProblem::Kind::Invalid, -1, invalid});
        return problems;
    }
    const RouterAnalysis analysis = AnalyzeRouter(m_router);
    if (analysis.skipped) {
        problems.push_back(RouterProblem{RouterProblem::Kind::TooLarge, -1, "The table has too many combinations to check for gaps."});
        return problems;
    }
    for (const std::size_t route : analysis.unreachable) {
        problems.push_back(RouterProblem{RouterProblem::Kind::Unreachable, static_cast<int>(route),
                                         "Row \"" + m_router.routes[route].id + "\" is never reached: a row above it always wins."});
    }
    for (const std::string& example : analysis.uncovered) {
        problems.push_back(RouterProblem{RouterProblem::Kind::Uncovered, -1, "No row accepts " + example + "."});
    }
    if (analysis.uncoveredCount > analysis.uncovered.size()) {
        problems.push_back(RouterProblem{RouterProblem::Kind::Uncovered, -1,
                                         std::to_string(analysis.uncoveredCount - analysis.uncovered.size()) + " more combinations are not accepted."});
    }
    return problems;
}

RouterTestResult RouterDocument::Test(const std::map<std::string, double>& inputs, const RouterLookupFn& lookup) const {
    RouterTestResult result;
    if (!m_open) {
        return result;
    }
    const RouterNumberFn number = [&](const std::string& name, double& out) {
        const auto found = inputs.find(name);
        if (found == inputs.end()) {
            return false;
        }
        out = found->second;
        return true;
    };
    result.match = EvaluateRouter(m_router, number, lookup);
    for (std::size_t route = 0U; route < m_router.routes.size(); ++route) {
        const RouterRowCheck check = CheckRouterRow(m_router, route, number);
        result.rows.push_back(RouterTestRow{route, check.holds, check.failedInput, check.inputMissing});
    }
    return result;
}

} // namespace AE::PoseDrive
