// Copyright (c) 2026 Westward Studio. All Rights Reserved.

// Fixture for the runtime's plugin services tests: a plugin that runs something over time through "ae.update.v1" and
// acts on a character through "ae.character.v1". The character is the test's (its entity id is the report's argument).
// Plain C ABI only.

#include "ae_character.h"
#include "ae_commands.h"
#include "ae_update.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

struct ReportService {
    AeServiceHeader header;
    void (*note)(const char* what);
    const char* (*argument)();
};

const ReportService* g_report = nullptr;
const AeHost* g_host = nullptr;
const AeCharacterService* g_character = nullptr;
const AeUpdateService* g_update = nullptr;
uint64_t g_entity = 0U;
uint64_t g_handle = 0U;
uint64_t g_second = 0U;
int g_ticks = 0;

void Note(const std::string& what) {
    if (g_report != nullptr && g_report->note != nullptr) {
        g_report->note(what.c_str());
    }
}

void Tick(void*, const float deltaSeconds) {
    ++g_ticks;
    char text[80];
    std::snprintf(text, sizeof(text), "tick %d dt=%.3f", g_ticks, static_cast<double>(deltaSeconds));
    Note(text);
    if (g_ticks == 1) {
        AeCharacterPose pose{sizeof(AeCharacterPose), {4.0F, 0.0F, 2.0F}, 1.0F};
        Note(g_character->setPose(g_host, g_entity, &pose) == AE_OK ? "pose set" : "pose refused");
        AeCharacterClipRequest request{sizeof(AeCharacterClipRequest), 77U, 0.5, 1.0F, 0, 0.25F};
        Note(g_character->playClip(g_host, g_entity, &request) == AE_OK ? "clip asked" : "clip refused");
    }
    if (g_ticks == 2) {
        // The second callback unregisters itself, and the frame's other callbacks still run.
        Note(g_update->unregisterUpdate(g_host, g_second) == AE_OK ? "second removed" : "second not removed");
    }
}

void SecondTick(void*, float) {
    Note("second ran");
}

void Idle(void*, float) {}

// A command that echoes its arguments; with "big" in them its answer is far larger than a first buffer.
uint32_t Echo(void*, const char* arguments, char* buffer, const uint32_t capacity) {
    std::string answer = std::string("{\"ok\":true,\"echo\":") + arguments + "}";
    if (std::strstr(arguments, "big") != nullptr) {
        answer = "{\"ok\":true,\"pad\":\"" + std::string(3000U, 'x') + "\"}";
    }
    const uint32_t needed = static_cast<uint32_t>(answer.size()) + 1U;
    if (buffer != nullptr && capacity > 0U) {
        const uint32_t copy = needed - 1U < capacity - 1U ? needed - 1U : capacity - 1U;
        std::memcpy(buffer, answer.data(), copy);
        buffer[copy] = '\0';
    }
    return needed;
}

uint32_t Broken(void*, const char*, char*, uint32_t) {
    return 0U;
}

const char* const kCapabilities[] = {"ae.runtime.update", "ae.character.control", "ae.runtime.commands"};

int32_t Initialize(const AeHost* host) {
    g_host = host;
    g_report = static_cast<const ReportService*>(host->getService(host, "ae.report.v1"));
    g_update = static_cast<const AeUpdateService*>(host->getService(host, AE_SERVICE_UPDATE));
    g_character = static_cast<const AeCharacterService*>(host->getService(host, AE_SERVICE_CHARACTER));
    if (g_report == nullptr || g_update == nullptr || g_character == nullptr) {
        return 1;
    }
    g_entity = std::strtoull(g_report->argument != nullptr ? g_report->argument() : "0", nullptr, 10);
    Note(g_character->isCharacter(host, g_entity) != 0U ? "is a character" : "not a character");
    uint64_t handle = 0U;
    Note(g_update->registerUpdate(host, nullptr, nullptr, &handle) == AE_ERR_INVALID_ARGUMENT ? "no callback refused" : "no callback accepted");
    Note(g_update->registerUpdate(host, &Tick, nullptr, nullptr) == AE_ERR_INVALID_ARGUMENT ? "no handle refused" : "no handle accepted");
    Note(g_update->registerUpdate(host, &Tick, nullptr, &g_handle) == AE_OK && g_handle != 0U ? "registered" : "not registered");
    Note(g_update->registerUpdate(host, &SecondTick, nullptr, &g_second) == AE_OK && g_second != 0U ? "second registered" : "second not registered");
    Note(g_update->unregisterUpdate(host, 9999U) == AE_ERR_NOT_FOUND ? "unknown handle refused" : "unknown handle accepted");
    // The limit is 32 per plugin; two are in.
    int accepted = 2;
    uint64_t extra = 0U;
    while (g_update->registerUpdate(host, &Idle, nullptr, &extra) == AE_OK) {
        ++accepted;
        if (accepted > 100) {
            break;
        }
    }
    Note("accepted " + std::to_string(accepted));
    const auto* commands = static_cast<const AeCommandsService*>(host->getService(host, AE_SERVICE_COMMANDS));
    if (commands == nullptr) {
        return 1;
    }
    Note(commands->registerCommand(host, "ae.test-character.echo", &Echo, nullptr) == AE_OK ? "echo registered" : "echo not registered");
    Note(commands->registerCommand(host, "ae.test-character.echo", &Echo, nullptr) == AE_ERR_BUSY ? "duplicate refused" : "duplicate accepted");
    Note(commands->registerCommand(host, "ae.test-character.broken", &Broken, nullptr) == AE_OK ? "broken registered" : "broken not registered");
    Note(commands->registerCommand(host, "other.plugin.steal", &Echo, nullptr) == AE_ERR_INVALID_ARGUMENT ? "another plugin's name refused" : "another plugin's name accepted");
    Note(commands->registerCommand(host, "ae.test-character.", &Echo, nullptr) == AE_ERR_INVALID_ARGUMENT ? "empty command refused" : "empty command accepted");
    Note(commands->registerCommand(host, "AE.Test-Character.up", &Echo, nullptr) == AE_ERR_INVALID_ARGUMENT ? "bad characters refused" : "bad characters accepted");
    Note(commands->registerCommand(host, "ae.test-character.none", nullptr, nullptr) == AE_ERR_INVALID_ARGUMENT ? "no handler refused" : "no handler accepted");
    Note(commands->unregisterCommand(host, "ae.test-character.nothing") == AE_ERR_NOT_FOUND ? "unknown command refused" : "unknown command accepted");
    return 0;
}

void Shutdown(const AeHost*) {}

const AePluginDescriptor kDescriptor{
    AE_PLUGIN_ABI_VERSION,
    static_cast<uint32_t>(sizeof(AePluginDescriptor)),
    "ae.test-character",
    "Character Fixture Plugin",
    1U,
    0U,
    0U,
    0U,
    AE_ENGINE_PROTOCOL_VERSION,
    kCapabilities,
    3U,
    &Initialize,
    &Shutdown,
};

} // namespace

extern "C" AE_PLUGIN_EXPORT const AePluginDescriptor* AeNativePluginEntry() {
    return &kDescriptor;
}
