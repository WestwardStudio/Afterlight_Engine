// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_interaction_set.h"

#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace AE::PoseDrive {

/// Interaction sets by id: what the project's `.aeinteraction` files loaded as. Thread-safe; entries are shared, so a
/// search holding one is not disturbed by a replacement.
class InteractionLibrary final {
public:
    /// Adds or replaces the set under its own id after `ValidateInteractionSet`; the problem, or empty.
    [[nodiscard]] std::string Set(const InteractionSet& set);
    bool Remove(const std::string& id);
    [[nodiscard]] std::shared_ptr<const InteractionSet> Find(const std::string& id) const;
    /// Every set, ordered by id, so a search that walks them gives the same answer every time.
    [[nodiscard]] std::vector<std::shared_ptr<const InteractionSet>> All() const;
    [[nodiscard]] std::size_t Count() const;

private:
    mutable std::mutex m_mutex;
    std::unordered_map<std::string, std::shared_ptr<const InteractionSet>> m_sets;
};

} // namespace AE::PoseDrive
