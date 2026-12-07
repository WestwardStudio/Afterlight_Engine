// Copyright (c) 2026 Westward Studio. All Rights Reserved.

using AEBuildTool;

// The editor's side of the plugin SDK: the service tables (assets, windows, widgets, viewport, project) that plugins
// find by id through the plugin host, implemented over the editor. EditorCore never includes it; the editor
// application registers it at startup.
public class PluginServicesModule : ModuleRules
{
    public PluginServicesModule(ReadOnlyTargetRules Target) : base(Target)
    {
        Type = ModuleType.StaticLibrary;

        PublicDependencyModuleNames.AddRange(new string[] {
            "PluginSDK",
            "EditorCore",
            "Prism",
            "Asset",
        });
    }
}
