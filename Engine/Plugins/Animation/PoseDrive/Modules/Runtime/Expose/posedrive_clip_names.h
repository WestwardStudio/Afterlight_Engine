// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace AE::PoseDrive {

// The clips an animation library payload ("ae-animation-library-v1") lists: the name each clip has in the library and
// its asset guid. A pose database, an interaction set and a takedown set name clips this way, so one reader serves them
// all.

struct ClipName final {
    std::uint64_t clip = 0U;
    std::string name;
};

/// The entries of an animation library payload, in file order. False (and `out` untouched) for a payload that is empty,
/// too large, not that schema, has more than 4096 entries, a clip guid of 0 or used twice, or a name that is empty, too
/// long or holds a NUL.
[[nodiscard]] bool ParseClipNames(const std::string& payload, std::vector<ClipName>& out);

/// The guid of the clip called `name`, or 0 when no entry has it (the first entry of that name when several do).
[[nodiscard]] std::uint64_t ClipOfName(const std::vector<ClipName>& names, const std::string& name) noexcept;

} // namespace AE::PoseDrive
