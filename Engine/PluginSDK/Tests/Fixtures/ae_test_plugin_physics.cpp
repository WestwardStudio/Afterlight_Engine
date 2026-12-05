// Copyright (c) 2026 Westward Studio. All Rights Reserved.

// Fixture for the runtime's plugin services tests: an ABI 3 plugin that asks the world questions through
// "ae.physics.v1". The world is the test's: a box one metre in each direction around (5, 0, 0). Plain C ABI only.

#include "ae_physics.h"

#include <cmath>
#include <cstdio>
#include <string>

namespace {

struct ReportService {
    AeServiceHeader header;
    void (*note)(const char* what);
    const char* (*argument)();
};

const ReportService* g_report = nullptr;

void Note(const std::string& what) {
    if (g_report != nullptr && g_report->note != nullptr) {
        g_report->note(what.c_str());
    }
}

std::string Describe(const char* name, const uint32_t found, const AePhysicsHit& hit) {
    if (found == 0U) {
        return std::string(name) + ": none";
    }
    char text[200];
    std::snprintf(text, sizeof(text), "%s: hit d=%.2f p=%.2f,%.2f,%.2f n=%.2f,%.2f,%.2f flags=%u", name, hit.distance, hit.point[0],
                  hit.point[1], hit.point[2], hit.normal[0], hit.normal[1], hit.normal[2], hit.flags);
    return text;
}

const char* const kCapabilities[] = {"ae.physics.query"};

int32_t Initialize(const AeHost* host) {
    g_report = static_cast<const ReportService*>(host->getService(host, "ae.report.v1"));
    const auto* physics = static_cast<const AePhysicsService*>(host->getService(host, AE_SERVICE_PHYSICS));
    if (physics == nullptr || g_report == nullptr) {
        return 1;
    }
    const float origin[3] = {0.0F, 0.0F, 0.0F};
    const float along[3] = {2.0F, 0.0F, 0.0F};   // not a unit vector: the service normalizes
    const float away[3] = {-1.0F, 0.0F, 0.0F};
    AePhysicsHit hit{};

    uint32_t found = physics->raycast(host, origin, along, 100.0F, 0xFFFFFFFFU, &hit);
    Note(Describe("ray", found, hit));
    found = physics->raycast(host, origin, away, 100.0F, 0xFFFFFFFFU, &hit);
    Note(Describe("ray away", found, hit));
    found = physics->raycast(host, origin, along, 3.0F, 0xFFFFFFFFU, &hit);
    Note(Describe("ray too short", found, hit));
    found = physics->raycast(host, origin, along, 100.0F, 0x80000000U, &hit);
    Note(Describe("ray wrong layer", found, hit));
    const float nothing[3] = {0.0F, 0.0F, 0.0F};
    found = physics->raycast(host, origin, nothing, 100.0F, 0xFFFFFFFFU, &hit);
    Note(Describe("ray no direction", found, hit));
    const float bad[3] = {NAN, 0.0F, 0.0F};
    found = physics->raycast(host, bad, along, 100.0F, 0xFFFFFFFFU, &hit);
    Note(Describe("ray not finite", found, hit));
    found = physics->raycast(host, origin, along, -1.0F, 0xFFFFFFFFU, &hit);
    Note(Describe("ray negative distance", found, hit));
    found = physics->raycast(host, origin, along, 100.0F, 0xFFFFFFFFU, nullptr);
    Note(found == 0U ? "ray no output: none" : "ray no output: hit");
    found = physics->sphereCast(host, origin, along, 0.5F, 100.0F, 0xFFFFFFFFU, &hit);
    Note(Describe("sphere", found, hit));
    found = physics->sphereCast(host, origin, along, -0.5F, 100.0F, 0xFFFFFFFFU, &hit);
    Note(Describe("sphere negative radius", found, hit));
    found = physics->capsuleCast(host, origin, along, 0.5F, 1.8F, 100.0F, 0xFFFFFFFFU, &hit);
    Note(Describe("capsule", found, hit));
    const float inside[3] = {5.0F, 0.0F, 0.0F};
    found = physics->raycast(host, inside, along, 100.0F, 0xFFFFFFFFU, &hit);
    Note(Describe("ray from inside", found, hit));
    return 0;
}

void Shutdown(const AeHost*) {}

const AePluginDescriptor kDescriptor{
    AE_PLUGIN_ABI_VERSION,
    static_cast<uint32_t>(sizeof(AePluginDescriptor)),
    "ae.test-physics",
    "Physics Fixture Plugin",
    1U,
    0U,
    0U,
    0U,
    AE_ENGINE_PROTOCOL_VERSION,
    kCapabilities,
    1U,
    &Initialize,
    &Shutdown,
};

} // namespace

extern "C" AE_PLUGIN_EXPORT const AePluginDescriptor* AeNativePluginEntry() {
    return &kDescriptor;
}
