// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_router.h"

#include <map>

#include <gtest/gtest.h>

namespace AE::PoseDrive {
namespace {

RouterCell Is(std::string name) {
    return RouterCell{RouterCellOp::Is, {std::move(name)}, 0.0, 0.0};
}
RouterCell Not(std::string name) {
    return RouterCell{RouterCellOp::Not, {std::move(name)}, 0.0, 0.0};
}
RouterCell OneOf(std::vector<std::string> names) {
    return RouterCell{RouterCellOp::OneOf, std::move(names), 0.0, 0.0};
}
RouterCell Range(const double min, const double max) {
    return RouterCell{RouterCellOp::Range, {}, min, max};
}

RouterRoute Route(std::string id, std::vector<RouterCell> cells, std::string database, std::string router = {}) {
    RouterRoute route;
    route.id = std::move(id);
    route.cells = std::move(cells);
    route.database = std::move(database);
    route.router = std::move(router);
    return route;
}

/// stance (Stand/Crouch), gait (Walk/Run/Sprint), airborne flag, speed number.
Router Locomotion() {
    Router router;
    router.id = "locomotion";
    router.inputs = {
        RouterInput{"stance", RouterInputKind::Enum, {{"Stand", 0.0}, {"Crouch", 1.0}}},
        RouterInput{"gait", RouterInputKind::Enum, {{"Walk", 0.0}, {"Run", 1.0}, {"Sprint", 2.0}}},
        RouterInput{"airborne", RouterInputKind::Flag, {{"off", 0.0}, {"on", 1.0}}},
        RouterInput{"speed", RouterInputKind::Number, {}},
    };
    const RouterCell any;
    router.routes = {
        Route("air", {any, any, Is("on"), any}, "in_air"),
        Route("crouch", {Is("Crouch"), any, any, any}, "crouch_loops"),
        Route("sprint", {Is("Stand"), Is("Sprint"), any, any}, "sprint_loops"),
        Route("run", {Is("Stand"), OneOf({"Run", "Walk"}), any, Range(2.0, 10.0)}, "run_loops"),
        Route("idle", {Is("Stand"), any, any, any}, "idle_loops"),
    };
    return router;
}

struct Inputs {
    std::map<std::string, double> values;
    RouterNumberFn Fn() const {
        return [this](const std::string& name, double& out) {
            const auto found = values.find(name);
            if (found == values.end()) {
                return false;
            }
            out = found->second;
            return true;
        };
    }
};

TEST(PoseDriveRouter, TheFirstRowThatHoldsDecides) {
    const Router router = Locomotion();
    ASSERT_EQ(ValidateRouter(router), "");
    Inputs inputs{{{"stance", 0.0}, {"gait", 2.0}, {"airborne", 0.0}, {"speed", 7.0}}};
    RouterMatch match = EvaluateRouter(router, inputs.Fn(), {});
    EXPECT_EQ(match.database, "sprint_loops");
    EXPECT_EQ(match.routeId, "sprint");
    EXPECT_EQ(match.route, 2);
    // Airborne beats everything below it, whatever the rest says.
    inputs.values["airborne"] = 1.0;
    EXPECT_EQ(EvaluateRouter(router, inputs.Fn(), {}).database, "in_air");
    inputs.values["airborne"] = 0.0;
    inputs.values["stance"] = 1.0;
    EXPECT_EQ(EvaluateRouter(router, inputs.Fn(), {}).database, "crouch_loops");
    // A running stand with a speed in range, then out of range falls to the idle row.
    inputs.values = {{"stance", 0.0}, {"gait", 1.0}, {"airborne", 0.0}, {"speed", 5.0}};
    EXPECT_EQ(EvaluateRouter(router, inputs.Fn(), {}).database, "run_loops");
    inputs.values["speed"] = 12.0;
    EXPECT_EQ(EvaluateRouter(router, inputs.Fn(), {}).database, "idle_loops");
}

TEST(PoseDriveRouter, NotAndNoneOfAndOutsideHold) {
    Router router = Locomotion();
    router.routes = {Route("notstand", {Not("Stand"), {}, {}, {}}, "a"),
                     Route("outside", {{}, {}, {}, RouterCell{RouterCellOp::Outside, {}, 1.0, 2.0}}, "b"),
                     Route("rest", {{}, {}, {}, {}}, "c")};
    ASSERT_EQ(ValidateRouter(router), "");
    Inputs inputs{{{"stance", 1.0}, {"speed", 1.5}}};
    EXPECT_EQ(EvaluateRouter(router, inputs.Fn(), {}).database, "a");
    inputs.values = {{"stance", 0.0}, {"speed", 1.5}};
    EXPECT_EQ(EvaluateRouter(router, inputs.Fn(), {}).database, "c") << "inside the range";
    inputs.values["speed"] = 3.0;
    EXPECT_EQ(EvaluateRouter(router, inputs.Fn(), {}).database, "b");
}

TEST(PoseDriveRouter, AMissingInputSkipsTheRowsThatNeedItAndIsReported) {
    const Router router = Locomotion();
    // No "airborne" at all: the first row is skipped, not satisfied.
    Inputs inputs{{{"stance", 0.0}, {"gait", 0.0}, {"speed", 5.0}}};
    const RouterMatch match = EvaluateRouter(router, inputs.Fn(), {});
    EXPECT_EQ(match.database, "run_loops");
    ASSERT_EQ(match.missingInputs.size(), 1U);
    EXPECT_EQ(match.missingInputs[0], "airborne");
    // Nothing known: only a row with all cells open could hold, and there is none.
    EXPECT_FALSE(EvaluateRouter(router, {}, {}).Found());
}

TEST(PoseDriveRouter, ARowCanNameAnotherRouterAndFallsThroughWhenThatOneMatchesNothing) {
    Router inner;
    inner.id = "inner";
    inner.inputs = {RouterInput{"gait", RouterInputKind::Enum, {{"Walk", 0.0}, {"Run", 1.0}}}};
    inner.routes = {Route("run", {Is("Run")}, "inner_run")};
    Router outer;
    outer.id = "outer";
    outer.inputs = {RouterInput{"stance", RouterInputKind::Enum, {{"Stand", 0.0}, {"Crouch", 1.0}}}};
    outer.routes = {Route("stand", {Is("Stand")}, {}, "inner"), Route("any", {{}}, "fallback")};
    ASSERT_EQ(ValidateRouter(outer), "");

    RouterLibrary library;
    EXPECT_EQ(library.Set(inner), "");
    EXPECT_EQ(library.Set(outer), "");
    Inputs inputs{{{"stance", 0.0}, {"gait", 1.0}}};
    RouterMatch match = EvaluateRouter(outer, inputs.Fn(), library.Lookup());
    EXPECT_EQ(match.database, "inner_run");
    EXPECT_EQ(match.path, (std::vector<std::string>{"outer", "inner"}));

    inputs.values["gait"] = 0.0;   // the inner router has no row for it: carry on with the next row of the outer one
    match = EvaluateRouter(outer, inputs.Fn(), library.Lookup());
    EXPECT_EQ(match.database, "fallback");
    EXPECT_EQ(match.path, (std::vector<std::string>{"outer"}));

    // A router that is not loaded is reported, and the next row still gets its turn.
    library.Remove("inner");
    match = EvaluateRouter(outer, inputs.Fn(), library.Lookup());
    EXPECT_EQ(match.database, "fallback");
}

TEST(PoseDriveRouter, NestingInALoopOrTooDeepIsStopped) {
    Router a;
    a.id = "a";
    a.inputs = {RouterInput{"x", RouterInputKind::Number, {}}};
    a.routes = {Route("to_b", {{}}, {}, "b")};
    Router b = a;
    b.id = "b";
    b.routes = {Route("to_a", {{}}, {}, "a")};
    RouterLibrary library;
    ASSERT_EQ(library.Set(a), "");
    ASSERT_EQ(library.Set(b), "");
    const RouterMatch match = EvaluateRouter(a, {}, library.Lookup());
    EXPECT_FALSE(match.Found());
    EXPECT_NE(match.problem.find("itself"), std::string::npos) << match.problem;
}

TEST(PoseDriveRouter, ValidationRefusesWhatCannotWork) {
    const auto problem = [](const auto& edit) {
        Router router = Locomotion();
        edit(router);
        return ValidateRouter(router);
    };
    EXPECT_EQ(problem([](Router&) {}), "");
    EXPECT_NE(problem([](Router& r) { r.id = "bad name"; }), "");
    EXPECT_NE(problem([](Router& r) { r.inputs.clear(); }), "");
    EXPECT_NE(problem([](Router& r) { r.inputs[1].name = "stance"; }), "") << "duplicate input";
    EXPECT_NE(problem([](Router& r) { r.inputs[1].values[1].value = 0.0; }), "") << "two values with one number";
    EXPECT_NE(problem([](Router& r) { r.routes[1].id = "air"; }), "") << "duplicate route";
    EXPECT_NE(problem([](Router& r) { r.routes[0].database.clear(); }), "") << "no result";
    EXPECT_NE(problem([](Router& r) { r.routes[0].router = "other"; }), "") << "two results";
    EXPECT_NE(problem([](Router& r) { r.routes[1].cells.pop_back(); }), "") << "cell count";
    EXPECT_NE(problem([](Router& r) { r.routes[1].cells[0] = Is("Walk"); }), "") << "value of another input";
    EXPECT_NE(problem([](Router& r) { r.routes[1].cells[0] = Range(0, 1); }), "") << "range on an enum";
    EXPECT_NE(problem([](Router& r) { r.routes[3].cells[3] = Range(5, 1); }), "") << "min above max";
    EXPECT_NE(problem([](Router& r) { r.routes[3].cells[3] = Is("x"); }), "") << "name on a number";
    EXPECT_NE(problem([](Router& r) { r.routes[0].router = "locomotion"; r.routes[0].database.clear(); }), "") << "its own router";
    EXPECT_NE(problem([](Router& r) { r.inputs[2].values = {{"no", 0.0}, {"yes", 1.0}}; }), "") << "a flag is off and on";
}

TEST(PoseDriveRouter, JsonRoundTripsAndIsStrict) {
    const Router router = Locomotion();
    const std::string text = WriteRouterJson(router);
    Router back;
    const RouterResult result = ParseRouter(text, back);
    ASSERT_TRUE(result.IsValid()) << result.field << ": " << result.message;
    EXPECT_EQ(back, router);
    EXPECT_EQ(WriteRouterJson(back), text);

    Router ignored;
    EXPECT_EQ(ParseRouter("not json", ignored).code, RouterCode::ParseError);
    EXPECT_EQ(ParseRouter("[]", ignored).code, RouterCode::WrongType);
    EXPECT_EQ(ParseRouter("{\"schemaVersion\":1,\"id\":\"r\",\"inputs\":[],\"routes\":[],\"extra\":1}", ignored).code,
              RouterCode::UnknownField);
    EXPECT_EQ(ParseRouter("{\"schemaVersion\":2,\"id\":\"r\",\"inputs\":[],\"routes\":[]}", ignored).code, RouterCode::OutOfRange);
    EXPECT_EQ(ParseRouter("{\"schemaVersion\":1,\"id\":\"r\",\"routes\":[]}", ignored).code, RouterCode::MissingField);
    // A cell naming an input that does not exist.
    const std::string bad = "{\"schemaVersion\":1,\"id\":\"r\",\"inputs\":[{\"name\":\"a\",\"kind\":\"number\"}],"
                            "\"routes\":[{\"id\":\"x\",\"database\":\"d\",\"cells\":{\"b\":{\"op\":\"range\",\"min\":0,\"max\":1}}}]}";
    const RouterResult unknown = ParseRouter(bad, ignored);
    EXPECT_EQ(unknown.code, RouterCode::UnknownField);
    EXPECT_NE(unknown.field.find("cells.b"), std::string::npos) << unknown.field;
    // A semantic problem comes back as Invalid with the reason.
    const std::string empty = "{\"schemaVersion\":1,\"id\":\"r\",\"inputs\":[{\"name\":\"a\",\"kind\":\"number\"}],"
                              "\"routes\":[{\"id\":\"x\",\"cells\":{}}]}";
    EXPECT_EQ(ParseRouter(empty, ignored).code, RouterCode::Invalid);
    // A flag needs no values in the file.
    const std::string flag = "{\"schemaVersion\":1,\"id\":\"r\",\"inputs\":[{\"name\":\"f\",\"kind\":\"flag\"}],"
                             "\"routes\":[{\"id\":\"x\",\"database\":\"d\",\"cells\":{\"f\":{\"op\":\"is\",\"values\":[\"on\"]}}}]}";
    EXPECT_TRUE(ParseRouter(flag, ignored).IsValid());
}

TEST(PoseDriveRouter, AnalysisFindsRowsThatCanNeverWinAndCombinationsNothingAccepts) {
    Router router;
    router.id = "r";
    router.inputs = {RouterInput{"stance", RouterInputKind::Enum, {{"Stand", 0.0}, {"Crouch", 1.0}}},
                     RouterInput{"gait", RouterInputKind::Enum, {{"Walk", 0.0}, {"Run", 1.0}}}};
    const RouterCell any;
    router.routes = {Route("stand", {Is("Stand"), any}, "a"),
                     Route("stand_run", {Is("Stand"), Is("Run")}, "b"),   // the row above already takes every stand
                     Route("crouch_walk", {Is("Crouch"), Is("Walk")}, "c")};
    const RouterAnalysis analysis = AnalyzeRouter(router);
    EXPECT_FALSE(analysis.skipped);
    EXPECT_EQ(analysis.unreachable, (std::vector<std::size_t>{1U}));
    EXPECT_EQ(analysis.uncoveredCount, 1U);
    ASSERT_EQ(analysis.uncovered.size(), 1U);
    EXPECT_EQ(analysis.uncovered[0], "stance=Crouch, gait=Run");

    router.routes.push_back(Route("rest", {any, any}, "d"));
    const RouterAnalysis covered = AnalyzeRouter(router);
    EXPECT_EQ(covered.uncoveredCount, 0U);
    EXPECT_EQ(covered.unreachable, (std::vector<std::size_t>{1U}));
}

TEST(PoseDriveRouter, AnalysisReadsNumberRangesAroundTheirEdges) {
    Router router;
    router.id = "r";
    router.inputs = {RouterInput{"speed", RouterInputKind::Number, {}}};
    router.routes = {Route("slow", {Range(0.0, 2.0)}, "a"), Route("fast", {Range(2.0, 6.0)}, "b"), Route("never", {Range(1.0, 1.5)}, "c")};
    const RouterAnalysis analysis = AnalyzeRouter(router);
    EXPECT_EQ(analysis.unreachable, (std::vector<std::size_t>{2U}));
    EXPECT_GT(analysis.uncoveredCount, 0U) << "below 0 and above 6 are accepted by no row";
    ASSERT_FALSE(analysis.uncovered.empty());
}

TEST(PoseDriveRouter, AnalysisGivesUpOnAHugeTable) {
    Router router;
    router.id = "r";
    for (int i = 0; i < 8; ++i) {
        RouterInput input{"in" + std::to_string(i), RouterInputKind::Enum, {}};
        for (int v = 0; v < 12; ++v) {
            input.values.push_back({"v" + std::to_string(v), static_cast<double>(v)});
        }
        router.inputs.push_back(std::move(input));
    }
    RouterRoute route;
    route.id = "r0";
    route.database = "d";
    route.cells.assign(8U, RouterCell{});
    for (RouterCell& cell : route.cells) {
        cell = Is("v1");
    }
    router.routes = {route};
    EXPECT_TRUE(AnalyzeRouter(router).skipped);
}

TEST(PoseDriveRouter, TheLibraryHoldsAndReplacesRouters) {
    RouterLibrary library;
    Router router = Locomotion();
    EXPECT_EQ(library.Set(router), "");
    EXPECT_EQ(library.Count(), 1U);
    const std::shared_ptr<const Router> first = library.Find("locomotion");
    ASSERT_NE(first, nullptr);
    router.routes.pop_back();
    EXPECT_EQ(library.Set(router), "");
    EXPECT_EQ(library.Find("locomotion")->routes.size(), 4U);
    EXPECT_EQ(first->routes.size(), 5U) << "a holder of the old one is not disturbed";
    Router bad = router;
    bad.id = "bad id";
    EXPECT_NE(library.Set(bad), "");
    EXPECT_EQ(library.Count(), 1U);
    EXPECT_TRUE(library.Remove("locomotion"));
    EXPECT_EQ(library.Find("locomotion"), nullptr);
}

} // namespace
} // namespace AE::PoseDrive
