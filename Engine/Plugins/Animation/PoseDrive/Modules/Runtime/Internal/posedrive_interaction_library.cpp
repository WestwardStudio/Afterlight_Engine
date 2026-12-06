// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_interaction_library.h"

#include <algorithm>
#include <utility>

namespace AE::PoseDrive {

std::string InteractionLibrary::Set(const InteractionSet& set) {
    if (std::string problem = ValidateInteractionSet(set); !problem.empty()) {
        return problem;
    }
    auto shared = std::make_shared<const InteractionSet>(set);
    const std::scoped_lock lock(m_mutex);
    m_sets[set.id] = std::move(shared);
    return {};
}

bool InteractionLibrary::Remove(const std::string& id) {
    const std::scoped_lock lock(m_mutex);
    return m_sets.erase(id) != 0U;
}

std::shared_ptr<const InteractionSet> InteractionLibrary::Find(const std::string& id) const {
    const std::scoped_lock lock(m_mutex);
    const auto found = m_sets.find(id);
    return found == m_sets.end() ? nullptr : found->second;
}

std::vector<std::shared_ptr<const InteractionSet>> InteractionLibrary::All() const {
    std::vector<std::shared_ptr<const InteractionSet>> sets;
    {
        const std::scoped_lock lock(m_mutex);
        sets.reserve(m_sets.size());
        for (const auto& entry : m_sets) {
            sets.push_back(entry.second);
        }
    }
    std::ranges::sort(sets, [](const auto& a, const auto& b) { return a->id < b->id; });
    return sets;
}

std::size_t InteractionLibrary::Count() const {
    const std::scoped_lock lock(m_mutex);
    return m_sets.size();
}

} // namespace AE::PoseDrive
