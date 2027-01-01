// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_library.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace AE::PoseDrive {

namespace {

// Decode three representative headings once per immutable library generation.
// Reject turning loops and missing channels instead of inferring roles from names.
void CacheLoopTravel(LibraryEntry& entry, const FeatureChannel& path) {
    const auto& db = *entry.database;

    float horizon = 0.F;
    std::uint32_t first = 0;
    for (const auto& span : entry.spans) {
        if (span.channelId != path.id || span.dimensions != 2U) continue;
        const float t = path.offsetsSeconds[span.offsetIndex];
        if (t > horizon) { horizon = t; first = span.firstDimension; }
    }
    if (horizon <= 0.F) return;
    const auto x = db.Dimension(first), z = db.Dimension(first+1);
    if (x.weight <= 0.F || z.weight <= 0.F) return;
    struct Travel { float x,y,z; };
    const auto speed = [](Travel v) -> double { return std::hypot(v.x,v.z); };
    std::vector<float> row(db.Dimensions());
    for (std::size_t i = 0; i < db.Clips().size(); ++i) {
        if (!db.Clips()[i].looping || db.Clips()[i].mirrored) continue;
        const auto start = entry.clipFirstRow[i], count = entry.clipEndRow[i] - start;
        if (!count) continue;
        Travel sum{};
        for (unsigned j = 1; j <= 3; ++j) {
            if (!db.ReadRow(start + count*j/4, row)) break;
            const Travel v{(row[first]*x.std/x.weight+x.mean)/horizon, 0.F,
                                  (row[first+1]*z.std/z.weight+z.mean)/horizon};
            if (j > 1 && (speed(sum) > .05 || speed(v) > .05) &&
                static_cast<double>(sum.x)*v.x + static_cast<double>(sum.z)*v.z <
                    .866025403784*speed(sum)*speed(v)) break;
            sum.x += v.x; sum.z += v.z;
            if (j == 3) {
                const float vx=sum.x/3, vz=sum.z/3;
                entry.loops.push_back({vx,vz,std::hypot(vx,vz),static_cast<std::uint32_t>(i),db.Sample(start).tags});
            }
        }
    }
}

// At registration, classify only clips with bounded ground travel, no
// substantial vertical root speed and predominantly one-way authored yaw.
// The conservative heuristic does not replace explicit motion-phase rules.
void CacheStationaryTurns(LibraryEntry& entry, const FeatureChannel& path) {
    const auto& db=*entry.database;
    const auto& schema=db.Schema();
    const auto facing=std::ranges::find(schema.channels,ChannelKind::TrajectoryFacing,&FeatureChannel::kind);
    const auto velocity=std::ranges::find(schema.channels,ChannelKind::RootVelocity,&FeatureChannel::kind);
    if (facing==schema.channels.end() || velocity==schema.channels.end() ||
        facing->weight<=0.F || velocity->weight<=0.F) return;
    const ChannelSpan* look=nullptr,*travel=nullptr,*speed=nullptr;
    float horizon=0.F;
    for (const auto& span:entry.spans) {
        if (span.channelId==facing->id && span.dimensions==2U) {
            const float t=facing->offsetsSeconds[span.offsetIndex];
            if (t>horizon && std::ranges::find(path.offsetsSeconds,t)!=path.offsetsSeconds.end()) {
                horizon=t; look=&span;
            }
        }
        if (span.channelId==velocity->id && span.dimensions==3U &&
            std::abs(velocity->offsetsSeconds[span.offsetIndex])<1.e-6F) speed=&span;
    }
    if (!look || !speed || horizon<.05F) return;
    for (const auto& span:entry.spans)
        if (span.channelId==path.id && span.dimensions==2U &&
            path.offsetsSeconds[span.offsetIndex]==horizon) travel=&span;
    if (!travel) return;
    const std::array dims{look->firstDimension,look->firstDimension+1,travel->firstDimension,
                          travel->firstDimension+1,speed->firstDimension+1};
    for (auto d:dims) if (db.Dimension(d).weight<=0.F) return;
    const auto stride=static_cast<std::uint32_t>(std::max(1L,std::lround(horizon*schema.sampleRate)));
    std::vector<float> row(db.Dimensions());
    const auto raw=[&](std::uint32_t d) {
        const auto dim=db.Dimension(d);
        return row[d]*dim.std/dim.weight+dim.mean;
    };
    const auto yaw=[&] { return std::atan2(raw(dims[0]),raw(dims[1]))*180.F/std::numbers::pi_v<float>; };
    for (std::uint32_t i=0;i<db.Clips().size();++i) {
        const auto& clip=db.Clips()[i];
        if (clip.looping || clip.mirrored || !entry.clipGuids[i] ||
            std::ranges::any_of(entry.clipRequirements[i],[](const auto& c){return c.parameter=="motion.phase";})) continue;
        const auto start=entry.clipFirstRow[i],end=entry.clipEndRow[i];
        if (end<=start+1) continue;
        // Cheap rejection before scanning the full candidate. A stationary
        // turn must show meaningful facing change in at least one horizon.
        bool showsTurn=false;
        for (std::uint32_t j=0;j<5;++j) {
            const auto at=start+(end-start-1)*j/4;
            if (db.ReadRow(at,row) && std::abs(yaw())>=8.F) showsTurn=true;
        }
        if (!showsTurn) continue;
        bool valid=true;
        for(auto at=start;at<end;++at) {
            if (!db.ReadRow(at,row) || !std::isfinite(raw(dims[4])) || std::abs(raw(dims[4]))>.65F ||
                !std::isfinite(raw(dims[2])) || !std::isfinite(raw(dims[3])) ||
                std::hypot(raw(dims[2]),raw(dims[3]))>.45F*horizon) {valid=false;break;}
        }
        if (!valid) continue;
        float sum=0.F,total=0.F;
        auto at=start;
        for (;;) {
            if (!db.ReadRow(at,row)) {valid=false;break;}
            const float delta=yaw();
            if (!std::isfinite(delta)) {valid=false;break;}
            sum+=delta;total+=std::abs(delta);
            if (end-1-at<stride) {
                // The last baked horizon extends past the last searchable row.
                // Approximate only its nonoverlapping suffix.
                if (at!=end-1) {
                    if (!db.ReadRow(end-1,row)) {valid=false;break;}
                    const float suffix=yaw()*static_cast<float>(end-1-at)/static_cast<float>(stride);
                    sum+=suffix;total+=std::abs(suffix);
                }
                break;
            }
            at+=stride;
        }
        if (!valid || !std::isfinite(sum) || std::abs(sum)<20.F || std::abs(sum)>200.F ||
            total>1.35F*std::abs(sum)+10.F) continue;
        entry.stationaryTurns.push_back({i,sum,(db.Sample(end-1).time+horizon)*clip.speed});
        if (entry.stationaryTurnMask.empty()) entry.stationaryTurnMask.resize(db.Clips().size());
        entry.stationaryTurnMask[i]=1;
    }
}

[[nodiscard]] LibraryResult Fail(const LibraryCode code, std::string message) {
    LibraryResult result;
    result.code = code;
    result.message = std::move(message);
    return result;
}

/// Checks `database` and `clips` and works out what searching needs. On success `out` is filled.
[[nodiscard]] LibraryResult MakeEntry(std::shared_ptr<const PoseDatabase> database, const std::span<const LibraryClip> clips,
                                      const std::span<const LibraryCategory> categories, LibraryEntry& out) {
    if (database == nullptr || !database->IsLoaded()) {
        return Fail(LibraryCode::NotLoaded, "The database is not loaded.");
    }
    MovementSelector selector;
    for (const LibraryCategory& category : categories) {
        MovementParseResult parsed = ParseMovementCategory(category.id, category.text);
        std::string problem = parsed.problem;
        if (problem.empty()) {
            static_cast<void>(selector.Add(std::move(parsed.category), problem));
        }
        if (!problem.empty()) {
            return Fail(LibraryCode::InvalidCategory, "The movement category \"" + category.id + "\": " + problem);
        }
    }
    const std::vector<DatabaseClip>& databaseClips = database->Clips();
    std::unordered_map<std::string, ClipGuid> byId;
    std::unordered_map<std::string, std::vector<MovementCondition>> requirementsById;
    std::unordered_set<std::uint64_t> usedGuids;
    std::unordered_set<std::string_view> knownIds;
    knownIds.reserve(databaseClips.size());
    for (const auto& clip : databaseClips) knownIds.insert(clip.id);
    for (const LibraryClip& clip : clips) {
        if (!knownIds.contains(clip.clipId)) {
            return Fail(LibraryCode::UnknownClip, "The database has no clip \"" + clip.clipId + "\".");
        }
        std::vector<MovementCondition> conditions;
        for (const std::string& requirement : clip.requirements) {
            MovementConditionResult parsed = ParseRequirement(requirement);
            if (!parsed.problem.empty()) {
                return Fail(LibraryCode::InvalidRequirement, "The clip \"" + clip.clipId + "\": " + parsed.problem);
            }
            conditions.push_back(std::move(parsed.condition));
        }
        requirementsById[clip.clipId] = std::move(conditions);
        if (!byId.emplace(clip.clipId, clip.guid).second) {
            return Fail(LibraryCode::UnknownClip, "The clip \"" + clip.clipId + "\" is bound twice.");
        }
        if (clip.guid == 0U || !usedGuids.insert(clip.guid).second) {
            return Fail(LibraryCode::DuplicateGuid, "The clip \"" + clip.clipId + "\" has no asset, or shares its asset with another clip.");
        }
    }
    LibraryEntry entry;
    entry.database = std::move(database);
    entry.clipGuids.reserve(databaseClips.size());
    for (const DatabaseClip& clip : databaseClips) {
        const auto found = byId.find(clip.id);
        if (found == byId.end()) {
            return Fail(LibraryCode::UnboundClip, "The database clip \"" + clip.id + "\" has no asset bound to it.");
        }
        entry.clipGuids.push_back(found->second);
        entry.clipRequirements.push_back(requirementsById[clip.id]);
        entry.hasMirrored = entry.hasMirrored || clip.mirrored;
        entry.hasRequirements = entry.hasRequirements || !entry.clipRequirements.back().empty();
    }

    // The rows of each clip must be one run, in time order: that is how the builder writes them, and it lets a
    // (clip, time) pair be found by bisection.
    const PoseDatabase& db = *entry.database;
    entry.clipFirstRow.assign(databaseClips.size(), 0U);
    entry.clipEndRow.assign(databaseClips.size(), 0U);
    std::vector<bool> seen(databaseClips.size(), false);
    std::int64_t current = -1;
    float lastTime = 0.0F;
    // Piggyback on the required run validation. Small/packed banks retain
    // their original startup cost. Never use partial or non-finite bounds.
    const std::size_t dims = db.Dimensions();
    constexpr std::size_t maxBoundsBytes = 4U*1024U*1024U;
    if (db.SampleCount() >= 16384U && db.Info().quantization == Native::Quantization::Float32 &&
        dims && databaseClips.size() <= maxBoundsBytes/(2*dims*sizeof(float)) &&
        std::ranges::any_of(db.Schema().channels, [](const auto& channel) {
            return channel.kind==ChannelKind::TrajectoryPosition &&
                std::ranges::count_if(channel.offsetsSeconds, [](float t){return t>0.F;})==5;
        })) entry.travelBounds.resize(databaseClips.size()*2*dims);
    std::vector<float> rowValues(dims);
    for (std::uint32_t row = 0U; row < db.SampleCount(); ++row) {
        const DatabaseSample sample = db.Sample(row);
        if (sample.clip >= databaseClips.size()) {
            return Fail(LibraryCode::RowsNotGroupedByClip, "A sample names a clip the database does not have.");
        }
        if (static_cast<std::int64_t>(sample.clip) != current) {
            if (seen[sample.clip]) {
                return Fail(LibraryCode::RowsNotGroupedByClip, "The rows of clip \"" + databaseClips[sample.clip].id + "\" are not one run.");
            }
            seen[sample.clip] = true;
            current = sample.clip;
            entry.clipFirstRow[sample.clip] = row;
        } else if (sample.time < lastTime) {
            return Fail(LibraryCode::RowsNotGroupedByClip, "The rows of clip \"" + databaseClips[sample.clip].id + "\" are not in time order.");
        }
        if (!entry.travelBounds.empty()) {
            auto* low = entry.travelBounds.data()+sample.clip*2*dims;
            auto* high = low+dims;
            if (!db.ReadRow(row,rowValues)) {
                entry.travelBounds.clear();
            } else {
                const bool first = row==entry.clipFirstRow[sample.clip];
                for (std::size_t d=0; d<dims; ++d) {
                    const float x=rowValues[d];
                    if (!std::isfinite(x)) { entry.travelBounds.clear(); break; }
                    low[d]=first ? x : std::min(low[d],x);
                    high[d]=first ? x : std::max(high[d],x);
                }
            }
        }
        lastTime = sample.time;
        entry.clipEndRow[sample.clip] = row + 1U;
    }

    // Where each schema block sits in a row.
    const PoseSchema& schema = db.Schema();
    // Alignment pads take dimensions but belong to no channel, so they get no span.
    const CompiledSchema& compiled = db.Compiled();
    std::uint32_t dimension = 0U;
    std::vector<std::uint32_t> offsetsSeen(schema.channels.size(), 0U);
    bool same = true;
    for (const FeatureBlock& block : compiled.blocks) {
        if (block.kind != ChannelKind::AlignmentPad) {
            if (block.channelIndex < 0 || static_cast<std::size_t>(block.channelIndex) >= schema.channels.size()) {
                same = false;
                break;
            }
            const FeatureChannel& channel = schema.channels[static_cast<std::size_t>(block.channelIndex)];
            ChannelSpan span;
            span.channelId = channel.id;
            span.kind = block.kind;
            span.offsetIndex = offsetsSeen[static_cast<std::size_t>(block.channelIndex)]++;
            span.offsetCount = static_cast<std::uint32_t>(channel.offsetsSeconds.size());
            span.firstDimension = dimension;
            span.dimensions = ChannelKindDimensions(block.kind);
            entry.spans.push_back(std::move(span));
        }
        dimension += ChannelKindDimensions(block.kind);
    }
    same = same && dimension == db.Dimensions();
    if (!same) {
        return Fail(LibraryCode::SchemaMismatch, "The database's schema does not describe its rows.");
    }
    const auto path = std::ranges::find(schema.channels,ChannelKind::TrajectoryPosition,&FeatureChannel::kind);
    if (path != schema.channels.end() && path->weight > 0.F) {
        CacheLoopTravel(entry,*path);
        CacheStationaryTurns(entry,*path);
    }
    entry.playable.resize(databaseClips.size());
    for (std::size_t i=0; i<databaseClips.size(); ++i)
        entry.playable[i] = !databaseClips[i].mirrored && entry.clipGuids[i];
    entry.categories = selector.Categories();
    out = std::move(entry);
    return LibraryResult{LibraryCode::Ok, {}};
}

} // namespace

std::int32_t LibraryEntry::ClipOf(const ClipGuid guid) const noexcept {
    for (std::size_t i = 0U; i < clipGuids.size(); ++i) {
        if (clipGuids[i] == guid) {
            return static_cast<std::int32_t>(i);
        }
    }
    return -1;
}

std::int64_t LibraryEntry::NearestRow(const std::uint32_t clip, const double timeSeconds) const noexcept {
    if (clip >= clipFirstRow.size() || clipFirstRow[clip] >= clipEndRow[clip]) {
        return -1;
    }
    std::uint32_t low = clipFirstRow[clip];
    std::uint32_t high = clipEndRow[clip];   // first row whose time is >= timeSeconds
    while (low < high) {
        const std::uint32_t middle = low + (high - low) / 2U;
        if (static_cast<double>(database->Sample(middle).time) < timeSeconds) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    if (low == clipEndRow[clip]) {
        return static_cast<std::int64_t>(low) - 1;
    }
    if (low > clipFirstRow[clip] &&
        timeSeconds - static_cast<double>(database->Sample(low - 1U).time) <=
            static_cast<double>(database->Sample(low).time) - timeSeconds) {
        return static_cast<std::int64_t>(low) - 1;
    }
    return static_cast<std::int64_t>(low);
}

LibraryResult PoseDatabaseLibrary::Add(std::string id, std::shared_ptr<const PoseDatabase> database,
                                       const std::span<const LibraryClip> clips, const std::span<const LibraryCategory> categories) {
    return Add(std::move(id),std::move(database),clips,categories,{});
}

LibraryResult PoseDatabaseLibrary::Add(std::string id, std::shared_ptr<const PoseDatabase> database,
    const std::span<const LibraryClip> clips, const std::span<const LibraryCategory> categories,
    const std::span<const TurnPreset> presets) {
    if (id.empty()) {
        return Fail(LibraryCode::EmptyId, "A database needs a name.");
    }
    LibraryEntry entry;
    if (LibraryResult made = MakeEntry(std::move(database), clips, categories, entry); !made.IsOk()) {
        return made;
    }
    std::lock_guard lock(m_mutex);
    entry.turnPresets.assign(presets.begin(),presets.end());
    if (!m_entries.emplace(std::move(id), std::make_shared<const LibraryEntry>(std::move(entry))).second) {
        return Fail(LibraryCode::DuplicateId, "A database with that name is in the library already.");
    }
    return LibraryResult{LibraryCode::Ok, {}};
}

LibraryResult PoseDatabaseLibrary::Replace(const std::string& id, std::shared_ptr<const PoseDatabase> database,
                                           const std::span<const LibraryClip> clips, const std::span<const LibraryCategory> categories) {
    return Replace(id,std::move(database),clips,categories,{});
}

LibraryResult PoseDatabaseLibrary::Replace(const std::string& id, std::shared_ptr<const PoseDatabase> database,
    const std::span<const LibraryClip> clips, const std::span<const LibraryCategory> categories,
    const std::span<const TurnPreset> presets) {
    LibraryEntry entry;
    if (LibraryResult made = MakeEntry(std::move(database), clips, categories, entry); !made.IsOk()) {
        return made;
    }
    std::lock_guard lock(m_mutex);
    const auto found = m_entries.find(id);
    if (found == m_entries.end()) {
        return Fail(LibraryCode::NotLoaded, "There is no database of that name to replace.");
    }
    entry.turnPresets.assign(presets.begin(),presets.end());
    found->second = std::make_shared<const LibraryEntry>(std::move(entry));
    return LibraryResult{LibraryCode::Ok, {}};
}

bool PoseDatabaseLibrary::Remove(const std::string& id) {
    std::lock_guard lock(m_mutex);
    return m_entries.erase(id) > 0U;
}

std::shared_ptr<const LibraryEntry> PoseDatabaseLibrary::Find(const std::string& id) const {
    std::lock_guard lock(m_mutex);
    const auto found = m_entries.find(id);
    return found == m_entries.end() ? nullptr : found->second;
}

std::size_t PoseDatabaseLibrary::Count() const {
    std::lock_guard lock(m_mutex);
    return m_entries.size();
}

std::vector<std::string> PoseDatabaseLibrary::Ids() const {
    std::vector<std::string> ids;
    {
        const std::scoped_lock lock(m_mutex);
        ids.reserve(m_entries.size());
        for (const auto& entry : m_entries) {
            ids.push_back(entry.first);
        }
    }
    std::ranges::sort(ids);
    return ids;
}

} // namespace AE::PoseDrive
