// Copyright (c) 2026 Westward Studio. All Rights Reserved.

using AEBuildTool;

// The plugin SDK: plain C headers (no engine includes, no C++ types on the ABI) that a plugin built outside this
// repository copies or vendors. The engine's own host (Engine/Plugins) includes the same headers, so the two sides
// cannot drift.
public class PluginSDKModule : ModuleRules
{
    public PluginSDKModule(ReadOnlyTargetRules Target) : base(Target)
    {
        Type = ModuleType.HeaderOnly;
    }
}
