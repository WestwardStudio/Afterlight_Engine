// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "ae_plugin.hpp"
#include "posedrive_api.h"
#include "posedrive_graph_node.h"

namespace {

const char* const kCapabilities[] = {"ae.runtime.graph", "ae.runtime.animation"};

int Initialize() {
    if (!AE::PoseDrive::RegisterPoseSearchGraphNode()) {
        ae::Plugin::Log(AE_LOG_ERROR, "PoseDrive", "The Pose Search graph node could not be registered.");
        return 1;
    }
    ae::Plugin::Log(AE_LOG_INFO, "PoseDrive", "PoseDrive loaded.");
    return 0;
}

void Shutdown() {
    // A build's thread runs this library's code: none may be left when it unmaps.
    AE::PoseDrive::Api::WaitForBuilds();
}

} // namespace

AE_DEFINE_PLUGIN("ae.posedrive", "PoseDrive", 0U, 1U, 0U, kCapabilities, Initialize, Shutdown)
