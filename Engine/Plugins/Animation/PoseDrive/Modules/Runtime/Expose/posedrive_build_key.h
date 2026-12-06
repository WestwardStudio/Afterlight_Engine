// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_database_builder.h"
#include "posedrive_feature_vector.h"
#include "posedrive_mirror_table.h"

#include <cstdint>
#include <span>
#include <string>

namespace AE::PoseDrive {

// A build key says "this database was made from exactly these inputs": the schema (channels, weights, tags, rate), how
// the database is packed and indexed, and every clip as it is sampled (its id, loop flag, tags, tag ranges and the
// posed skeleton at each sample time). A builder writes the key into the database it makes; asking for the key of the
// inputs of a later build tells, without building, whether the file on disk is still what a build would produce.
//
// The key does not cover what the builder does with the numbers, so `kBuilderKeyVersion` goes up whenever extraction,
// normalization or packing change meaning: every database then reads as out of date once.

inline constexpr std::uint32_t kBuilderKeyVersion = 1U;

/// Takes the pieces of a key one at a time, so the builder can feed it the clips it samples anyway and
/// `ComputeBuildKey` can feed it clips it samples only for the key. Both orders of calls give the same key.
class BuildKeyHasher final {
public:
    BuildKeyHasher(const PoseSchema& schema, const BuildOptions& options);
    /// The clip and what sampling it gave.
    void AddClip(const BuildClip& clip, const SampledClip& sampled, const ClipVariant& variant = {});
    /// The key; never 0 (0 means "no key" in a database).
    [[nodiscard]] std::uint64_t Result() const noexcept;

private:
    void Bytes(const void* data, std::size_t size) noexcept;
    template <class T>
    void Value(const T& value) noexcept {
        Bytes(&value, sizeof(T));
    }
    void Text(const std::string& text) noexcept;

    std::uint64_t m_hash = 0xCBF29CE484222325ULL;
};

struct BuildKeyResult final {
    bool ok = false;
    std::uint64_t key = 0U;
    /// Why the key could not be made (a clip that cannot be sampled, a schema that does not compile).
    std::string problem;
};

/// The key a build of these inputs would write. Samples every clip, which is much less than a build costs.
[[nodiscard]] BuildKeyResult ComputeBuildKey(const PoseSchema& schema, const BuildOptions& options, std::span<const BuildClip> clips);

} // namespace AE::PoseDrive
