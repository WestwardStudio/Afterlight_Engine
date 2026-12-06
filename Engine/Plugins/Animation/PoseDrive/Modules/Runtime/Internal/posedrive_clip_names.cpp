// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_clip_names.h"

#include "posedrive_config.h"

#include <nlohmann/json.hpp>

#include <exception>
#include <unordered_set>
#include <utility>

namespace AE::PoseDrive {

namespace {

constexpr std::size_t kMaximumPayloadBytes = 16U * 1024U * 1024U;
constexpr std::size_t kMaximumEntries = 4096U;

[[nodiscard]] bool GoodName(const std::string& name) noexcept {
    return !name.empty() && name.size() <= kMaximumIdentifierBytes && name.find('\0') == std::string::npos;
}

} // namespace

bool ParseClipNames(const std::string& payload, std::vector<ClipName>& out) {
    using Json = nlohmann::json;
    if (payload.empty() || payload.size() > kMaximumPayloadBytes) {
        return false;
    }
    try {
        const Json document = Json::parse(payload);
        if (!document.is_object() || document.value("schema", std::string{}) != "ae-animation-library-v1") {
            return false;
        }
        const Json& entries = document.at("entries");
        if (!entries.is_array() || entries.size() > kMaximumEntries) {
            return false;
        }
        std::vector<ClipName> parsed;
        std::unordered_set<std::uint64_t> seen;
        for (const Json& value : entries) {
            ClipName entry;
            entry.clip = value.at("clip").get<std::uint64_t>();
            entry.name = value.at("name").get<std::string>();
            if (entry.clip == 0U || !seen.insert(entry.clip).second || !GoodName(entry.name)) {
                return false;
            }
            parsed.push_back(std::move(entry));
        }
        out = std::move(parsed);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

std::uint64_t ClipOfName(const std::vector<ClipName>& names, const std::string& name) noexcept {
    for (const ClipName& entry : names) {
        if (entry.name == name) {
            return entry.clip;
        }
    }
    return 0U;
}

} // namespace AE::PoseDrive
