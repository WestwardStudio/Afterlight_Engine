// Copyright (c) 2026 Westward Studio. All Rights Reserved.

using AEBuildTool;

// PoseDrive as a plugin of its own: one shared library that talks to the engine only through the PluginSDK's C
// services (ae_*.h). AEBT builds a Plugin module against the SDK headers alone, so a source here that includes
// anything of the engine does not compile. The runtime core (PoseDriveRuntime) is linked in, and the plugin carries
// its own Rust core (RustCrate).
public class PoseDriveLibraryModule : ModuleRules
{
    public PoseDriveLibraryModule(ReadOnlyTargetRules Target) : base(Target)
    {
        Type = ModuleType.Plugin;
        RustCrate = "../../Rust/StaticLib";

        PublicIncludePaths.Add("../../../../../PluginSDK/Expose");

        PrivateDependencyModuleNames.Add("PoseDriveRuntime");
    }
}
