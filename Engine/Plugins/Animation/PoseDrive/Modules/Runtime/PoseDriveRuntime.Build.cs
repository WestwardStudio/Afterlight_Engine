// Copyright (c) 2026 Westward Studio. All Rights Reserved.

using AEBuildTool;

// PoseDrive's runtime core: configuration, the pose schema, the pose database, its builder, search and the Pose Search
// node's decisions. It is built like an outside plugin: against the plugin SDK headers and nothing of the engine
// (PluginCore), so the same objects go into the plugin's library and into the tests.
public class PoseDriveRuntimeModule : ModuleRules
{
    public PoseDriveRuntimeModule(ReadOnlyTargetRules Target) : base(Target)
    {
        Type = ModuleType.PluginCore;

        PublicIncludePaths.Add("../../../../../PluginSDK/Expose");
    }
}
