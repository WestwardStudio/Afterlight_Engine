// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "posedrive_takedown_commands.h"

#include "posedrive_json.h"
#include "posedrive_takedown_replay.h"

#include <cstdint>
#include <limits>
#include <utility>

namespace AE::PoseDrive {

namespace {

using Json::Value;

constexpr const char* kNames[] = {"start", "interrupt", "state", "recording", "explain"};

std::string Failure(const std::string& error) {
    Value answer = Value::object();
    answer["ok"] = false;
    answer["error"] = error;
    return answer.dump();
}

/// The text field `key` of `object`: false (with `problem`) when it is present and not text; `out` untouched when absent.
bool ReadText(const Value& object, const char* key, std::string& out, std::string& problem) {
    const auto it = object.find(key);
    if (it == object.end()) {
        return true;
    }
    if (!it->is_string()) {
        problem = std::string("\"") + key + "\" must be text.";
        return false;
    }
    out = it->get<std::string>();
    return true;
}

/// A character: a whole number (an entity id) or its decimal text; stored as the text.
bool ReadCharacter(const Value& object, const char* key, std::string& out, std::string& problem) {
    const auto it = object.find(key);
    if (it == object.end()) {
        problem = std::string("\"") + key + "\" is missing.";
        return false;
    }
    if (it->is_number_unsigned()) {
        out = std::to_string(it->get<std::uint64_t>());
        return true;
    }
    if (it->is_string() && !it->get<std::string>().empty()) {
        out = it->get<std::string>();
        return true;
    }
    problem = std::string("\"") + key + "\" must be an entity id.";
    return false;
}

bool ReadId(const Value& object, std::uint64_t& id, std::string& problem) {
    const auto it = object.find("id");
    if (it == object.end() || !it->is_number_unsigned()) {
        problem = "\"id\" must be the number start answered with.";
        return false;
    }
    id = it->get<std::uint64_t>();
    return true;
}

} // namespace

TakedownCommands::TakedownCommands(std::shared_ptr<TakedownSessions> sessions, PrepareLibraryFn prepare)
    : m_sessions(std::move(sessions)), m_prepare(std::move(prepare)) {}

const char* const* TakedownCommands::Names(std::size_t& count) noexcept {
    count = sizeof(kNames) / sizeof(kNames[0]);
    return kNames;
}

std::string TakedownCommands::Run(const std::string& command, const std::string& argumentsJson) {
    if (!m_sessions) {
        return Failure("takedowns are not set up");
    }
    if (argumentsJson.size() > kMaximumArgumentBytes) {
        return Failure("the arguments are too large");
    }
    Value arguments = argumentsJson.empty() ? Value::object() : Value::parse(argumentsJson, nullptr, false);
    if (arguments.is_discarded() || !arguments.is_object()) {
        return Failure("the arguments must be one JSON object");
    }
    std::string problem;
    Value answer = Value::object();
    if (command == "start") {
        StartRequest request;
        std::string library;
        if (!ReadText(arguments, "set", request.set, problem) || !ReadText(arguments, "row", request.row, problem) ||
            !ReadText(arguments, "library", library, problem) || !ReadCharacter(arguments, "attacker", request.attacker, problem) ||
            !ReadCharacter(arguments, "victim", request.victim, problem)) {
            return Failure(problem);
        }
        if (request.set.empty()) {
            return Failure("\"set\" is missing.");
        }
        if (m_prepare) {
            if (std::string unready = m_prepare(request.set, library, request.attacker, request.victim); !unready.empty()) {
                return Failure(unready);
            }
        }
        const SessionStart start = m_sessions->Start(request);
        if (start.id == 0U) {
            return Failure(start.problem);
        }
        answer["ok"] = true;
        answer["id"] = start.id;
        answer["row"] = start.row;
        return answer.dump();
    }
    if (command == "interrupt") {
        std::uint64_t id = 0U;
        std::string reason = "interrupted by the game";
        if (!ReadId(arguments, id, problem) || !ReadText(arguments, "reason", reason, problem)) {
            return Failure(problem);
        }
        if (!m_sessions->Interrupt(id, reason)) {
            return Failure("no takedown is running with that id");
        }
        answer["ok"] = true;
        return answer.dump();
    }
    if (command == "state") {
        answer["ok"] = true;
        if (arguments.find("id") == arguments.end()) {
            answer["active"] = m_sessions->Active();
            return answer.dump();
        }
        std::uint64_t id = 0U;
        if (!ReadId(arguments, id, problem)) {
            return Failure(problem);
        }
        const std::optional<SessionInfo> info = m_sessions->Info(id);
        if (!info) {
            return Failure("no takedown has that id");
        }
        answer["id"] = info->id;
        answer["set"] = info->set;
        answer["row"] = info->row;
        answer["attacker"] = info->attacker;
        answer["victim"] = info->victim;
        answer["state"] = FlowStateName(info->state);
        answer["finished"] = info->finished;
        answer["reason"] = info->reason;
        answer["ragdollUnavailable"] = info->ragdollUnavailable;
        return answer.dump();
    }
    if (command == "recording" || command == "explain") {
        std::uint64_t id = 0U;
        if (!ReadId(arguments, id, problem)) {
            return Failure(problem);
        }
        const std::shared_ptr<const TakedownRecording> recording = m_sessions->Recording(id);
        if (!recording) {
            return Failure("no recording is kept for that takedown");
        }
        answer["ok"] = true;
        if (command == "explain") {
            answer["lines"] = ExplainTakedown(*recording);
            return answer.dump();
        }
        const std::string text = WriteTakedownRecordingJson(*recording);
        if (text.size() > TakedownRecording::kMaximumBytes) {
            return Failure("the recording is too large to hand over");
        }
        answer["recording"] = Value::parse(text, nullptr, false);
        return answer.dump();
    }
    return Failure("unknown command \"" + command + "\"");
}

} // namespace AE::PoseDrive
