// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

#include "posedrive_interaction_library.h"
#include "posedrive_interaction_search.h"
#include "posedrive_pair_sync.h"

#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace AE::PoseDrive {

// The place where characters that can act together are known and pairs are started and ended. The hub holds the
// characters (an id and where each stands), finds a partner for one that asks (`Request`) or starts a chosen set between
// two characters (`Begin`), keeps the running pairs (`PairSync` over a `PairGroup`) and, each frame, says what every
// pair's characters should do. It plays nothing and knows no engine type: the caller reads the directives and plays the
// clips, and says how long a clip is.

/// How long a clip lasts, in seconds; false when the clip is not known.
using ClipDurationFn = std::function<bool(const std::string& clipId, double& seconds)>;
/// A graph number of a character (anything a set's start condition names that is not `partner.*`).
using CharacterNumberFn = std::function<bool(const std::string& character, const std::string& name, double& value)>;

struct HubOptions final {
    /// A partner must stand within this many metres (straight line) of the character that asks.
    float searchRadius = 4.0F;
    /// Seconds a character is left alone after a pair it was in ends.
    double cooldownSeconds = 1.0;
    /// Whether the partner may be the one to lead (the set is also tried with the roles' characters swapped).
    bool eitherLeads = true;
    PairSyncOptions sync;
};

/// The answer to `Request` and `Begin`.
struct HubStart final {
    /// Empty when nothing started.
    std::string pairId;
    std::shared_ptr<const PairGroup> group;
    /// Why nothing started (empty when it did).
    std::string problem;
    /// What was tried and left out on the way, one line each (a partner whose clip is unknown, and so on).
    std::vector<std::string> notes;
    [[nodiscard]] bool Started() const noexcept {
        return !pairId.empty();
    }
};

/// What a pair does this frame.
struct PairFrame final {
    std::string pairId;
    PairState state = PairState::Running;
    std::string reason;
    std::vector<RoleDirective> roles;
};

class InteractionHub final {
public:
    InteractionHub(std::shared_ptr<const InteractionLibrary> library, ClipDurationFn clipDuration, const HubOptions& options = {});

    /// Adds a character or moves it. A character in a pair is also reported to the pair (it breaks it when pushed too far,
    /// if the options say so).
    void SetCharacter(const std::string& id, const PlanarPose& pose);
    /// Takes a character away; the pair it is in ends at the next `Update`.
    void RemoveCharacter(const std::string& id);
    [[nodiscard]] bool HasCharacter(std::string_view id) const noexcept;

    /// Finds the best set and partner for `requester` among the other free characters in reach and starts it, the
    /// requester playing the role the set gives it. `graphNumbers` gives the numbers a start condition may name beyond
    /// `partner.*` (about the character that leads; may be empty).
    [[nodiscard]] HubStart Request(const std::string& requester, double now, const CharacterNumberFn& graphNumbers = {});
    /// Starts the set `setId` with `leader` playing its leader's role and `partner` the other, whether or not its start
    /// conditions hold (the caller decides).
    [[nodiscard]] HubStart Begin(const std::string& setId, const std::string& leader, const std::string& partner, double now);

    /// Where a character's clip actually is (forwarded to its pair).
    void ReportClipTime(const std::string& character, double clipTime);
    /// Ends the pair a character is in, for a reason of the caller's.
    void Cancel(const std::string& character, const std::string& reason);

    /// The id of the pair a character is in, or empty.
    [[nodiscard]] std::string PairOf(std::string_view character) const;
    [[nodiscard]] std::size_t PairCount() const noexcept {
        return m_pairs.size();
    }

    /// One frame: the directives of every running pair, and the end of those that ended (their characters are let go and
    /// left alone for the cooldown). Pairs come in the order they started.
    [[nodiscard]] std::vector<PairFrame> Update(double now);

private:
    struct Character final {
        PlanarPose pose;
        double cooldownUntil = -std::numeric_limits<double>::infinity();
        std::string pair;
    };
    struct Pair final {
        std::string id;
        std::shared_ptr<PairSync> sync;
    };

    [[nodiscard]] bool Free(const Character& character, double now) const noexcept;
    [[nodiscard]] HubStart StartPair(const std::shared_ptr<const InteractionSet>& set, const std::string& leader, const std::string& partner,
                                     const std::string& leaderRole, const std::string& partnerRole, double now);

    std::shared_ptr<const InteractionLibrary> m_library;
    ClipDurationFn m_clipDuration;
    HubOptions m_options;
    std::map<std::string, Character, std::less<>> m_characters;
    std::vector<Pair> m_pairs;
    std::size_t m_counter = 0U;
};

} // namespace AE::PoseDrive
