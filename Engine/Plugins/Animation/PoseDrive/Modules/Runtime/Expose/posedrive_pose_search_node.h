// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_library.h"
#include "posedrive_search.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace AE::PoseDrive {

// The Pose Search graph node. It is a node of the type "posedrive.pose_search" in the plugin SDK's graph service
// (ae_graph.h): each step it decides which clip of a pose database the character should be playing and
// where in it, and the engine plays that clip, fades between switches, and mixes root motion and events as it does
// for any clip. The node holds no pose of its own.
//
// What the node does is set by its parameters, never by code:
//   database             Text   name of a database in the `PoseDatabaseLibrary` (required)
//   bind.<channelId>     Text   the graph's Vector3 parameter that supplies that schema channel's values; for a channel
//                               with several offsets the parameters are `<name>.0`, `<name>.1`, ... (one per offset).
//                               Position and velocity channels read (x, y, z); trajectory channels read (x, z).
//                               A channel without a binding keeps the values of the pose being played (the
//                               "continuing pose"), so it never pulls a switch.
//   predict.velocity     Text   the graph's Vector3 parameter with the velocity the player asks for (x and z, metres per
//                               second, in the character's frame). With it, every trajectory channel without a binding is
//                               filled from the path the character will take (see posedrive_trajectory.h), so a character
//                               asked to run forward looks for the poses that lead to running forward.
//   predict.current      Text   the parameter with the velocity now (without it the character is taken to move as asked)
//   predict.facing       Text   the parameter with the way to face (without it: toward the velocity)
//   predict.halflife     Float  seconds for the velocity and facing to cover half the way to what is asked (default 0.3)
//   searchInterval       Float  seconds between searches while a clip plays (default 0.1)
//   minimumImprovement   Float  how much better (0..1, a fraction of the continuing pose's cost) a candidate must be
//                               to switch (default 0.1)
//   minimumSwitch        Float  seconds the node plays a clip before it may switch again (default 0.2)
//   neighborhood         Float  seconds either side of the playing time within the same clip that count as "already
//                               there", so the best candidate is not the pose being played (default 0.2)
//   candidates           Float  how many nearest rows are asked for (1..64, default 4)
//   blend                Float  seconds to fade on a switch (default 0.2)
//   playbackSpeed        Float  playback rate of the chosen clip (default 1)
//   requireTags / requireAnyTags / forbidTags   Text   comma separated schema tag names: hard filters applied before
//                               any ranking
//   cache                Bool   reuse recent answers (default true); cacheCapacity and cacheMaxAgeFrames (Float) size it
//
// Every choice carries a reason (`PoseSearchReason`) and the costs that decided it, read through `Explain()` or the
// instance's `LastDecision()`.

inline constexpr std::string_view kPoseSearchNodeType = "posedrive.pose_search";

/// Why the node did what it did on its last search.
enum class PoseSearchReason : std::uint8_t {
    /// It has not searched yet.
    None = 0,
    /// Nothing was playing: took the best match.
    Initial,
    /// The playing clip ran out of rows: took the best match.
    ClipEnded,
    /// A candidate beat the playing pose by the required margin.
    BetterMatch,
    /// Nothing beat the playing pose by enough, or it switched too recently.
    KeepCurrent,
    /// The playing pose was the best there was (every candidate was in its neighborhood).
    AlreadyBest,
    /// The filter let no row through.
    NoCandidate,
    /// The named database is not in the library.
    NoDatabase,
    /// The node's settings cannot be used with the database (see the message).
    InvalidSettings,
};

[[nodiscard]] std::string_view PoseSearchReasonName(PoseSearchReason reason) noexcept;

struct PoseSearchDecision final {
    PoseSearchReason reason = PoseSearchReason::None;
    /// The row the node switched to, or the row it is staying on (-1 when none).
    std::int64_t row = -1;
    std::string clipId;
    float timeSeconds = 0.0F;
    /// Squared distance of the best candidate and of the playing pose to the query (negative: not known).
    float candidateCost = -1.0F;
    float currentCost = -1.0F;
    std::uint32_t candidatesConsidered = 0U;
    std::uint32_t rowsEvaluated = 0U;
    bool fromCache = false;
    bool switched = false;
    std::string message;
};

/// One setting of a node: what the graph author typed.
enum class SettingKind : std::uint8_t { Float, Bool, Text };

struct NodeSetting final {
    std::string name;
    SettingKind kind = SettingKind::Float;
    /// Float and Bool (0 or 1).
    float value = 0.0F;
    /// Text.
    std::string text;
};

/// What the graph tells the node each step.
struct StepInput final {
    float deltaSeconds = 0.0F;
    /// What the node is playing now: a clip's asset guid and where in it.
    bool playing = false;
    ClipGuid playingClip = 0U;
    double playingTimeSeconds = 0.0;
    /// The graph's Vector3 parameter of that name, or false when it has none.
    std::function<bool(const std::string& name, Math::Vector3& out)> vectorParameter;
};

/// What the node asks the graph to play.
struct Playback final {
    ClipGuid clip = 0U;
    double timeSeconds = 0.0;
    float speed = 1.0F;
    bool loop = false;
    float fadeSeconds = 0.0F;
};

/// One node of the type. It decides, the graph plays.
class PoseSearchNode {
public:
    virtual ~PoseSearchNode() = default;
    [[nodiscard]] virtual std::unique_ptr<PoseSearchNode> Clone() const = 0;
    /// A change to play, or none to carry on.
    [[nodiscard]] virtual std::optional<Playback> Step(const StepInput& input) = 0;
    [[nodiscard]] virtual std::string Explain() const = 0;
    [[nodiscard]] virtual const PoseSearchDecision& LastDecision() const noexcept = 0;
    [[nodiscard]] virtual std::uint64_t Searches() const noexcept = 0;
    [[nodiscard]] virtual std::uint64_t CacheHits() const noexcept = 0;
};

/// Why `settings` cannot be used (empty: they can). Names that need the database are checked once it is in `library`.
[[nodiscard]] std::string ValidatePoseSearchSettings(const std::vector<NodeSetting>& settings, const PoseDatabaseLibrary& library,
                                                     const SearchSettings& defaults);
/// A node for `settings`, or null when they cannot be used.
[[nodiscard]] std::unique_ptr<PoseSearchNode> CreatePoseSearchNode(const std::vector<NodeSetting>& settings,
                                                                   std::shared_ptr<PoseDatabaseLibrary> library,
                                                                   const SearchSettings& defaults);

} // namespace AE::PoseDrive
