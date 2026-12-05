// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "ae_plugin.hpp"

namespace {

const char* const kCapabilities[] = {"ae.editor.ui"};

int Initialize() {
    ae::Plugin::Log(AE_LOG_INFO, "PoseDrive", "PoseDrive plugin library loaded");
    return 0;
}

void Shutdown() {}

} // namespace

AE_DEFINE_PLUGIN("ae.posedrive", "PoseDrive", 0U, 1U, 0U, kCapabilities, Initialize, Shutdown)
