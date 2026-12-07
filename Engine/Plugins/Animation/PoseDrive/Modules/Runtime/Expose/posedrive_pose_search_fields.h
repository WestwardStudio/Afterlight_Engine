// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <string_view>
#include <vector>

namespace AE::PoseDrive {

/// What an author fills in for a setting of the Pose Search and Traversal Search graph nodes. The kinds that name
/// something in the project are lists the host fills from what the project holds.
enum class SearchFieldKind {
    Number,
    Switch,
    /// Free text: a tag list, or the name of a graph parameter. Empty means "not used".
    Text,
    Database,
    Router,
    TraversalRules,
    EnvironmentProfile,
};

struct SearchField final {
    std::string_view name;
    std::string_view label;
    std::string_view tooltip;
    SearchFieldKind kind = SearchFieldKind::Number;
    /// Number only: the range the node accepts, and the step of the control.
    double minimum = 0.0;
    double maximum = 0.0;
    double step = 0.01;
    /// What a new node starts with. For every field this is what the node does when the setting is absent, so a node
    /// that holds all of them behaves like one that holds none.
    double defaultNumber = 0.0;
};

/// The settings the editor offers for a Pose Search node, in the order they are shown. Not every setting is here: the
/// distances of the probes and the obstacle shape come from an environment profile, and `bind.<channel>` and
/// `category.<id>` are made by the author as needed.
[[nodiscard]] const std::vector<SearchField>& PoseSearchFields();

} // namespace AE::PoseDrive
