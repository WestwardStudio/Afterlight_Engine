// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_router.h"

#include "posedrive_json.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace AE::PoseDrive {

namespace {

constexpr std::size_t kMaximumNameBytes = 64U;
constexpr double kValueTolerance = 1.0e-6;
constexpr std::size_t kMaximumAnalysisCombinations = 200000U;

[[nodiscard]] bool IsName(const std::string_view value) noexcept {
    if (value.empty() || value.size() > kMaximumNameBytes) {
        return false;
    }
    return std::all_of(value.begin(), value.end(), [](const char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
    });
}

[[nodiscard]] bool UsesNames(const RouterCellOp op) noexcept {
    return op == RouterCellOp::Is || op == RouterCellOp::Not || op == RouterCellOp::OneOf || op == RouterCellOp::NoneOf;
}

[[nodiscard]] bool UsesRange(const RouterCellOp op) noexcept {
    return op == RouterCellOp::Range || op == RouterCellOp::Outside;
}

[[nodiscard]] const char* OpName(const RouterCellOp op) noexcept {
    switch (op) {
    case RouterCellOp::Any:
        return "any";
    case RouterCellOp::Is:
        return "is";
    case RouterCellOp::Not:
        return "not";
    case RouterCellOp::OneOf:
        return "oneOf";
    case RouterCellOp::NoneOf:
        return "noneOf";
    case RouterCellOp::Range:
        return "range";
    case RouterCellOp::Outside:
        return "outside";
    }
    return "any";
}

[[nodiscard]] bool OpFromName(const std::string_view name, RouterCellOp& out) noexcept {
    for (const RouterCellOp op : {RouterCellOp::Any, RouterCellOp::Is, RouterCellOp::Not, RouterCellOp::OneOf, RouterCellOp::NoneOf,
                                  RouterCellOp::Range, RouterCellOp::Outside}) {
        if (name == OpName(op)) {
            out = op;
            return true;
        }
    }
    return false;
}

[[nodiscard]] const char* KindName(const RouterInputKind kind) noexcept {
    switch (kind) {
    case RouterInputKind::Enum:
        return "enum";
    case RouterInputKind::Number:
        return "number";
    case RouterInputKind::Flag:
        return "flag";
    }
    return "enum";
}

[[nodiscard]] RouterResult Fail(const RouterCode code, std::string field, std::string message) {
    return RouterResult{code, std::move(field), std::move(message)};
}

[[nodiscard]] RouterResult FromJson(const Json::Status& status) {
    if (!status) {
        return RouterResult{RouterCode::Valid, {}, {}};
    }
    switch (status->kind) {
    case Json::ErrorKind::Missing:
        return Fail(RouterCode::MissingField, status->field, status->message);
    case Json::ErrorKind::OutOfRange:
        return Fail(RouterCode::OutOfRange, status->field, status->message);
    case Json::ErrorKind::Unknown:
        return Fail(RouterCode::UnknownField, status->field, status->message);
    case Json::ErrorKind::WrongType:
        break;
    }
    return Fail(RouterCode::WrongType, status->field, status->message);
}

/// The enum value name's number, or false.
[[nodiscard]] bool Resolve(const RouterInput& input, const std::string& name, double& out) noexcept {
    return RouterValueOf(input, name, out);
}

[[nodiscard]] bool SameValue(const double a, const double b) noexcept {
    return std::fabs(a - b) <= kValueTolerance;
}

/// Whether `value` satisfies `cell` of `input`.
[[nodiscard]] bool CellHolds(const RouterInput& input, const RouterCell& cell, const double value) {
    switch (cell.op) {
    case RouterCellOp::Any:
        return true;
    case RouterCellOp::Is:
    case RouterCellOp::OneOf:
    case RouterCellOp::Not:
    case RouterCellOp::NoneOf: {
        bool found = false;
        for (const std::string& name : cell.names) {
            double number = 0.0;
            if (Resolve(input, name, number) && SameValue(number, value)) {
                found = true;
                break;
            }
        }
        return (cell.op == RouterCellOp::Is || cell.op == RouterCellOp::OneOf) ? found : !found;
    }
    case RouterCellOp::Range:
        return value >= cell.min && value <= cell.max;
    case RouterCellOp::Outside:
        return value < cell.min || value > cell.max;
    }
    return false;
}

[[nodiscard]] RouterRowCheck CheckRow(const Router& router, const RouterRoute& route, const RouterNumberFn& number) {
    RouterRowCheck check;
    for (std::size_t column = 0U; column < route.cells.size() && column < router.inputs.size(); ++column) {
        const RouterCell& cell = route.cells[column];
        if (cell.op == RouterCellOp::Any) {
            continue;
        }
        double value = 0.0;
        if (!number || !number(router.inputs[column].name, value) || !std::isfinite(value)) {
            check.failedInput = router.inputs[column].name;
            check.inputMissing = true;
            return check;
        }
        if (!CellHolds(router.inputs[column], cell, value)) {
            check.failedInput = router.inputs[column].name;
            return check;
        }
    }
    check.holds = true;
    return check;
}

void Walk(const Router& router, const RouterNumberFn& number, const RouterLookupFn& lookup, std::vector<std::string>& stack,
          RouterMatch& match) {
    stack.push_back(router.id);
    for (std::size_t index = 0U; index < router.routes.size(); ++index) {
        const RouterRoute& route = router.routes[index];
        const RouterRowCheck check = CheckRow(router, route, number);
        if (!check.holds) {
            if (check.inputMissing &&
                std::find(match.missingInputs.begin(), match.missingInputs.end(), check.failedInput) == match.missingInputs.end()) {
                match.missingInputs.push_back(check.failedInput);
            }
            continue;
        }
        if (!route.database.empty()) {
            match.route = static_cast<int>(index);
            match.routeId = route.id;
            match.database = route.database;
            match.path = stack;
            return;
        }
        if (std::find(stack.begin(), stack.end(), route.router) != stack.end()) {
            match.problem = "the router \"" + route.router + "\" is reached from itself";
            continue;
        }
        if (stack.size() >= kMaximumRouterDepth) {
            match.problem = "routers are nested deeper than " + std::to_string(kMaximumRouterDepth);
            continue;
        }
        const std::shared_ptr<const Router> nested = lookup ? lookup(route.router) : nullptr;
        if (nested == nullptr) {
            match.problem = "the router \"" + route.router + "\" is not loaded";
            continue;
        }
        Walk(*nested, number, lookup, stack, match);
        if (match.Found()) {
            return;
        }
    }
    stack.pop_back();
}

} // namespace

bool RouterValueOf(const RouterInput& input, const std::string_view name, double& out) noexcept {
    for (const RouterValue& value : input.values) {
        if (value.name == name) {
            out = value.value;
            return true;
        }
    }
    return false;
}

std::string ValidateRouter(const Router& router) {
    if (!IsName(router.id)) {
        return "the router id must be 1 to 64 letters, digits, '_', '-' or '.'";
    }
    if (router.inputs.empty() || router.inputs.size() > kMaximumRouterInputs) {
        return "a router needs 1 to " + std::to_string(kMaximumRouterInputs) + " inputs";
    }
    if (router.routes.size() > kMaximumRouterRoutes) {
        return "a router holds at most " + std::to_string(kMaximumRouterRoutes) + " routes";
    }
    std::set<std::string> names;
    for (const RouterInput& input : router.inputs) {
        if (!IsName(input.name)) {
            return "input \"" + input.name + "\" is not a valid name";
        }
        if (!names.insert(input.name).second) {
            return "the input \"" + input.name + "\" is declared twice";
        }
        if (input.kind == RouterInputKind::Number) {
            if (!input.values.empty()) {
                return "the number input \"" + input.name + "\" cannot have named values";
            }
            continue;
        }
        if (input.values.empty() || input.values.size() > kMaximumRouterValues) {
            return "the input \"" + input.name + "\" needs 1 to " + std::to_string(kMaximumRouterValues) + " values";
        }
        std::set<std::string> valueNames;
        for (const RouterValue& value : input.values) {
            if (!IsName(value.name) || !std::isfinite(value.value)) {
                return "the input \"" + input.name + "\" has an invalid value";
            }
            if (!valueNames.insert(value.name).second) {
                return "the input \"" + input.name + "\" has the value \"" + value.name + "\" twice";
            }
        }
        for (std::size_t a = 0U; a < input.values.size(); ++a) {
            for (std::size_t b = a + 1U; b < input.values.size(); ++b) {
                if (SameValue(input.values[a].value, input.values[b].value)) {
                    return "the input \"" + input.name + "\" gives \"" + input.values[a].name + "\" and \"" + input.values[b].name +
                           "\" the same number";
                }
            }
        }
        if (input.kind == RouterInputKind::Flag &&
            (input.values.size() != 2U || input.values[0] != RouterValue{"off", 0.0} || input.values[1] != RouterValue{"on", 1.0})) {
            return "the flag input \"" + input.name + "\" has the values off=0 and on=1";
        }
    }
    std::set<std::string> ids;
    for (const RouterRoute& route : router.routes) {
        if (!IsName(route.id)) {
            return "route \"" + route.id + "\" is not a valid name";
        }
        if (!ids.insert(route.id).second) {
            return "the route \"" + route.id + "\" is declared twice";
        }
        if (route.database.empty() == route.router.empty()) {
            return "the route \"" + route.id + "\" needs exactly one result: a database or a router";
        }
        if (!route.router.empty() && !IsName(route.router)) {
            return "the route \"" + route.id + "\" names a router that is not a valid name";
        }
        if (route.router == router.id) {
            return "the route \"" + route.id + "\" names its own router";
        }
        if (route.cells.size() != router.inputs.size()) {
            return "the route \"" + route.id + "\" needs one cell per input";
        }
        for (std::size_t column = 0U; column < route.cells.size(); ++column) {
            const RouterCell& cell = route.cells[column];
            const RouterInput& input = router.inputs[column];
            const std::string where = "the route \"" + route.id + "\", input \"" + input.name + "\"";
            if (cell.op == RouterCellOp::Any) {
                continue;
            }
            if (input.kind == RouterInputKind::Number) {
                if (!UsesRange(cell.op)) {
                    return where + ": a number takes range or outside";
                }
                if (!std::isfinite(cell.min) || !std::isfinite(cell.max) || cell.min > cell.max) {
                    return where + ": the range needs min <= max";
                }
                continue;
            }
            if (!UsesNames(cell.op)) {
                return where + ": an enum or flag takes is, not, oneOf or noneOf";
            }
            if (cell.names.empty() || ((cell.op == RouterCellOp::Is || cell.op == RouterCellOp::Not) && cell.names.size() != 1U)) {
                return where + ": the cell lists the wrong number of values";
            }
            for (const std::string& name : cell.names) {
                double ignored = 0.0;
                if (!Resolve(input, name, ignored)) {
                    return where + ": \"" + name + "\" is not a value of the input";
                }
            }
        }
    }
    return {};
}

RouterResult ParseRouter(const std::string_view jsonText, Router& out) {
    if (jsonText.size() > kMaximumRouterFileBytes) {
        return Fail(RouterCode::FileTooLarge, {}, "The router is larger than " + std::to_string(kMaximumRouterFileBytes) + " bytes.");
    }
    const Json::Value root = Json::Value::parse(jsonText.begin(), jsonText.end(), nullptr, /*allow_exceptions=*/false);
    if (root.is_discarded()) {
        return Fail(RouterCode::ParseError, {}, "The router is not valid JSON.");
    }
    if (!root.is_object()) {
        return Fail(RouterCode::WrongType, {}, "Expected a JSON object at the top level.");
    }
    RouterResult result = FromJson(Json::RejectUnknownFields(root, {}, {"schemaVersion", "id", "inputs", "routes"}));
    if (!result.IsValid()) {
        return result;
    }
    Router router;
    std::uint32_t version = 0U;
    result = FromJson(Json::ReadUnsigned32(root, {}, "schemaVersion", true, version));
    if (!result.IsValid()) {
        return result;
    }
    if (version != kRouterSchemaVersion) {
        return Fail(RouterCode::OutOfRange, "schemaVersion", "Only router schema version 1 is supported.");
    }
    result = FromJson(Json::ReadString(root, {}, "id", true, router.id));
    if (!result.IsValid()) {
        return result;
    }

    const Json::Value* list = nullptr;
    result = FromJson(Json::ReadArray(root, {}, "inputs", true, list));
    if (!result.IsValid()) {
        return result;
    }
    for (std::size_t i = 0U; i < list->size(); ++i) {
        const Json::Value& json = (*list)[i];
        const std::string path = "inputs[" + std::to_string(i) + "]";
        if (!json.is_object()) {
            return Fail(RouterCode::WrongType, path, "Expected an object.");
        }
        result = FromJson(Json::RejectUnknownFields(json, path, {"name", "kind", "values"}));
        if (!result.IsValid()) {
            return result;
        }
        RouterInput input;
        std::string kind;
        result = FromJson(Json::ReadString(json, path, "name", true, input.name));
        if (result.IsValid()) {
            result = FromJson(Json::ReadString(json, path, "kind", true, kind));
        }
        if (!result.IsValid()) {
            return result;
        }
        if (kind == "enum") {
            input.kind = RouterInputKind::Enum;
        } else if (kind == "number") {
            input.kind = RouterInputKind::Number;
        } else if (kind == "flag") {
            input.kind = RouterInputKind::Flag;
        } else {
            return Fail(RouterCode::OutOfRange, Json::Join(path, "kind"), "The kind is enum, number or flag.");
        }
        const Json::Value* values = nullptr;
        result = FromJson(Json::ReadArray(json, path, "values", false, values));
        if (!result.IsValid()) {
            return result;
        }
        if (values != nullptr) {
            for (std::size_t v = 0U; v < values->size(); ++v) {
                const Json::Value& item = (*values)[v];
                const std::string valuePath = Json::Join(path, "values") + "[" + std::to_string(v) + "]";
                if (!item.is_object()) {
                    return Fail(RouterCode::WrongType, valuePath, "Expected an object.");
                }
                result = FromJson(Json::RejectUnknownFields(item, valuePath, {"name", "value"}));
                RouterValue value;
                if (result.IsValid()) {
                    result = FromJson(Json::ReadString(item, valuePath, "name", true, value.name));
                }
                if (result.IsValid()) {
                    result = FromJson(Json::ReadNumber(item, valuePath, "value", true, -1.0e9, true, 1.0e9, value.value));
                }
                if (!result.IsValid()) {
                    return result;
                }
                input.values.push_back(std::move(value));
            }
        }
        if (input.kind == RouterInputKind::Flag && input.values.empty()) {
            input.values = {RouterValue{"off", 0.0}, RouterValue{"on", 1.0}};
        }
        router.inputs.push_back(std::move(input));
    }

    result = FromJson(Json::ReadArray(root, {}, "routes", true, list));
    if (!result.IsValid()) {
        return result;
    }
    for (std::size_t i = 0U; i < list->size(); ++i) {
        const Json::Value& json = (*list)[i];
        const std::string path = "routes[" + std::to_string(i) + "]";
        if (!json.is_object()) {
            return Fail(RouterCode::WrongType, path, "Expected an object.");
        }
        result = FromJson(Json::RejectUnknownFields(json, path, {"id", "database", "router", "cells"}));
        if (!result.IsValid()) {
            return result;
        }
        RouterRoute route;
        result = FromJson(Json::ReadString(json, path, "id", true, route.id));
        if (result.IsValid()) {
            result = FromJson(Json::ReadString(json, path, "database", false, route.database));
        }
        if (result.IsValid()) {
            result = FromJson(Json::ReadString(json, path, "router", false, route.router));
        }
        const Json::Value* cells = nullptr;
        if (result.IsValid()) {
            result = FromJson(Json::ReadObject(json, path, "cells", cells));
        }
        if (!result.IsValid()) {
            return result;
        }
        route.cells.assign(router.inputs.size(), RouterCell{});
        if (cells != nullptr) {
            for (auto it = cells->begin(); it != cells->end(); ++it) {
                const std::string cellPath = Json::Join(Json::Join(path, "cells"), it.key());
                const auto column = std::find_if(router.inputs.begin(), router.inputs.end(),
                                                 [&](const RouterInput& input) { return input.name == it.key(); });
                if (column == router.inputs.end()) {
                    return Fail(RouterCode::UnknownField, cellPath, "No input has this name.");
                }
                const Json::Value& item = it.value();
                if (!item.is_object()) {
                    return Fail(RouterCode::WrongType, cellPath, "Expected an object.");
                }
                result = FromJson(Json::RejectUnknownFields(item, cellPath, {"op", "values", "min", "max"}));
                std::string opName;
                RouterCell cell;
                if (result.IsValid()) {
                    result = FromJson(Json::ReadString(item, cellPath, "op", true, opName));
                }
                if (!result.IsValid()) {
                    return result;
                }
                if (!OpFromName(opName, cell.op)) {
                    return Fail(RouterCode::OutOfRange, Json::Join(cellPath, "op"), "Unknown operation \"" + opName + "\".");
                }
                const Json::Value* names = nullptr;
                result = FromJson(Json::ReadArray(item, cellPath, "values", false, names));
                if (result.IsValid() && names != nullptr) {
                    for (const Json::Value& name : *names) {
                        if (!name.is_string()) {
                            return Fail(RouterCode::WrongType, Json::Join(cellPath, "values"), "Expected strings.");
                        }
                        cell.names.push_back(name.get<std::string>());
                    }
                }
                if (result.IsValid()) {
                    result = FromJson(Json::ReadNumber(item, cellPath, "min", false, -1.0e9, true, 1.0e9, cell.min));
                }
                if (result.IsValid()) {
                    result = FromJson(Json::ReadNumber(item, cellPath, "max", false, -1.0e9, true, 1.0e9, cell.max));
                }
                if (!result.IsValid()) {
                    return result;
                }
                route.cells[static_cast<std::size_t>(column - router.inputs.begin())] = std::move(cell);
            }
        }
        router.routes.push_back(std::move(route));
    }
    if (std::string problem = ValidateRouter(router); !problem.empty()) {
        return Fail(RouterCode::Invalid, {}, std::move(problem));
    }
    out = std::move(router);
    return RouterResult{RouterCode::Valid, {}, {}};
}

std::string WriteRouterJson(const Router& router) {
    Json::Value root = Json::Value::object();
    root["schemaVersion"] = kRouterSchemaVersion;
    root["id"] = router.id;
    Json::Value inputs = Json::Value::array();
    for (const RouterInput& input : router.inputs) {
        Json::Value json = Json::Value::object();
        json["name"] = input.name;
        json["kind"] = KindName(input.kind);
        if (input.kind == RouterInputKind::Enum) {
            Json::Value values = Json::Value::array();
            for (const RouterValue& value : input.values) {
                Json::Value item = Json::Value::object();
                item["name"] = value.name;
                item["value"] = value.value;
                values.push_back(std::move(item));
            }
            json["values"] = std::move(values);
        }
        inputs.push_back(std::move(json));
    }
    root["inputs"] = std::move(inputs);
    Json::Value routes = Json::Value::array();
    for (const RouterRoute& route : router.routes) {
        Json::Value json = Json::Value::object();
        json["id"] = route.id;
        if (!route.database.empty()) {
            json["database"] = route.database;
        } else {
            json["router"] = route.router;
        }
        Json::Value cells = Json::Value::object();
        for (std::size_t column = 0U; column < route.cells.size() && column < router.inputs.size(); ++column) {
            const RouterCell& cell = route.cells[column];
            if (cell.op == RouterCellOp::Any) {
                continue;
            }
            Json::Value item = Json::Value::object();
            item["op"] = OpName(cell.op);
            if (UsesNames(cell.op)) {
                item["values"] = cell.names;
            } else {
                item["min"] = cell.min;
                item["max"] = cell.max;
            }
            cells[router.inputs[column].name] = std::move(item);
        }
        json["cells"] = std::move(cells);
        routes.push_back(std::move(json));
    }
    root["routes"] = std::move(routes);
    return root.dump(2);
}

RouterMatch EvaluateRouter(const Router& router, const RouterNumberFn& number, const RouterLookupFn& lookup) {
    RouterMatch match;
    std::vector<std::string> stack;
    Walk(router, number, lookup, stack, match);
    if (match.Found()) {
        match.problem.clear();
    }
    return match;
}

RouterRowCheck CheckRouterRow(const Router& router, const std::size_t routeIndex, const RouterNumberFn& number) {
    if (routeIndex >= router.routes.size()) {
        return {};
    }
    return CheckRow(router, router.routes[routeIndex], number);
}

RouterAnalysis AnalyzeRouter(const Router& router) {
    RouterAnalysis analysis;
    if (!ValidateRouter(router).empty()) {
        analysis.skipped = true;
        return analysis;
    }
    // The values worth trying for each column: every named value, or for a number the edges of its ranges, the points
    // between them and one point beyond each end. A column no row looks at has a single point.
    std::vector<std::vector<double>> points(router.inputs.size());
    for (std::size_t column = 0U; column < router.inputs.size(); ++column) {
        const RouterInput& input = router.inputs[column];
        const bool read = std::any_of(router.routes.begin(), router.routes.end(), [&](const RouterRoute& route) {
            return route.cells[column].op != RouterCellOp::Any;
        });
        if (!read) {
            points[column] = {0.0};
            continue;
        }
        if (input.kind != RouterInputKind::Number) {
            for (const RouterValue& value : input.values) {
                points[column].push_back(value.value);
            }
            continue;
        }
        std::set<double> edges;
        for (const RouterRoute& route : router.routes) {
            if (UsesRange(route.cells[column].op)) {
                edges.insert(route.cells[column].min);
                edges.insert(route.cells[column].max);
            }
        }
        const std::vector<double> sorted(edges.begin(), edges.end());
        points[column].push_back(sorted.front() - 1.0);
        for (std::size_t i = 0U; i < sorted.size(); ++i) {
            points[column].push_back(sorted[i]);
            points[column].push_back(i + 1U < sorted.size() ? 0.5 * (sorted[i] + sorted[i + 1U]) : sorted[i] + 1.0);
        }
    }
    std::size_t combinations = 1U;
    for (const std::vector<double>& column : points) {
        if (combinations > kMaximumAnalysisCombinations / column.size()) {
            analysis.skipped = true;
            return analysis;
        }
        combinations *= column.size();
    }
    std::vector<bool> reached(router.routes.size(), false);
    std::vector<std::size_t> at(points.size(), 0U);
    for (std::size_t n = 0U; n < combinations; ++n) {
        std::size_t winner = router.routes.size();
        for (std::size_t r = 0U; r < router.routes.size() && winner == router.routes.size(); ++r) {
            bool holds = true;
            for (std::size_t column = 0U; column < points.size() && holds; ++column) {
                holds = CellHolds(router.inputs[column], router.routes[r].cells[column], points[column][at[column]]);
            }
            if (holds) {
                winner = r;
            }
        }
        if (winner < router.routes.size()) {
            reached[winner] = true;
        } else {
            ++analysis.uncoveredCount;
            if (analysis.uncovered.size() < 8U) {
                std::string text;
                for (std::size_t column = 0U; column < points.size(); ++column) {
                    if (router.inputs[column].kind != RouterInputKind::Number && points[column].size() == 1U &&
                        std::none_of(router.routes.begin(), router.routes.end(), [&](const RouterRoute& route) {
                            return route.cells[column].op != RouterCellOp::Any;
                        })) {
                        continue;
                    }
                    if (!text.empty()) {
                        text += ", ";
                    }
                    text += router.inputs[column].name + "=";
                    const double value = points[column][at[column]];
                    const auto named = std::find_if(router.inputs[column].values.begin(), router.inputs[column].values.end(),
                                                    [&](const RouterValue& v) { return SameValue(v.value, value); });
                    text += named != router.inputs[column].values.end() ? named->name : std::to_string(value);
                }
                analysis.uncovered.push_back(std::move(text));
            }
        }
        for (std::size_t column = 0U; column < points.size(); ++column) {
            if (++at[column] < points[column].size()) {
                break;
            }
            at[column] = 0U;
        }
    }
    for (std::size_t r = 0U; r < reached.size(); ++r) {
        if (!reached[r]) {
            analysis.unreachable.push_back(r);
        }
    }
    return analysis;
}

std::string RouterLibrary::Set(const Router& router) {
    if (std::string problem = ValidateRouter(router); !problem.empty()) {
        return problem;
    }
    const std::lock_guard lock(m_mutex);
    m_routers[router.id] = std::make_shared<const Router>(router);
    return {};
}

bool RouterLibrary::Remove(const std::string& id) {
    const std::lock_guard lock(m_mutex);
    return m_routers.erase(id) > 0U;
}

std::shared_ptr<const Router> RouterLibrary::Find(const std::string& id) const {
    const std::lock_guard lock(m_mutex);
    const auto found = m_routers.find(id);
    return found == m_routers.end() ? nullptr : found->second;
}

std::size_t RouterLibrary::Count() const {
    const std::lock_guard lock(m_mutex);
    return m_routers.size();
}

std::vector<std::string> RouterLibrary::Ids() const {
    std::vector<std::string> ids;
    {
        const std::scoped_lock lock(m_mutex);
        ids.reserve(m_routers.size());
        for (const auto& entry : m_routers) {
            ids.push_back(entry.first);
        }
    }
    std::ranges::sort(ids);
    return ids;
}

RouterLookupFn RouterLibrary::Lookup() const {
    return [this](const std::string& id) { return Find(id); };
}

} // namespace AE::PoseDrive
