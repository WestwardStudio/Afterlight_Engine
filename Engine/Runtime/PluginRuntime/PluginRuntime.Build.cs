// Copyright (c) 2026 Westward Studio. All Rights Reserved.

using AEBuildTool;

// The runtime's side of the plugin SDK: the service tables (animation graph nodes, ...) that plugins find by id through
// the plugin host, implemented over the runtime's own extension points. The engine registers them before plugins load.
public class PluginRuntimeModule : ModuleRules
{
    public PluginRuntimeModule(ReadOnlyTargetRules Target) : base(Target)
    {
        Type = ModuleType.StaticLibrary;

        PublicDependencyModuleNames.AddRange(new string[] {
            "PluginSDK",
            "Asset",
            "Component",
            "Objects3D",
            "Math",
            "Physics",
            "Scene",
        });
    }
}
