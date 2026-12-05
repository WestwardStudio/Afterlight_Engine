// Copyright (c) 2026 Westward Studio. All Rights Reserved.

using AEBuildTool;

// The plugin system: the SDK a plugin builds against (the plain C headers `ae_*.h` in Expose/, which an outside plugin
// vendors) and the host that loads plugins, checks their manifests and capabilities and serves the engine's services
// to them. Plugins themselves live in Engine/Plugins/.
public class PluginSDKModule : ModuleRules
{
    public PluginSDKModule(ReadOnlyTargetRules Target) : base(Target)
    {
        Type = ModuleType.StaticLibrary;

        PublicDependencyModuleNames.AddRange(new string[] {
            "Asset",
            "Blueprint",
        });
    }
}
