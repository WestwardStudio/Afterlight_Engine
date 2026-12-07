// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#pragma once

namespace AE::PoseDrive {

/// Puts PoseDrive's takedowns at the game's disposal: the commands "ae.posedrive.takedown.start", ".interrupt" and
/// ".state" (see `TakedownCommands`) and the per-frame update that runs the takedowns. Returns false, and registers
/// nothing, when the host lacks a service this needs (`ae.character.v1`, `ae.update.v1` or `ae.commands.v1`) or the plugin
/// lacks its capability: the rest of PoseDrive works without it.
bool RegisterTakedownRuntime();

/// Interrupts nothing (the host removes the plugin's updates and commands on unload) but drops what the runtime holds.
void ShutdownTakedownRuntime();

} // namespace AE::PoseDrive
