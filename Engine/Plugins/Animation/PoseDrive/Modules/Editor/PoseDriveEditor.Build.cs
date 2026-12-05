// Copyright (c) 2026 Westward Studio. All Rights Reserved.

using AEBuildTool;

// PoseDrive's editor: the Pose Database editor and what registers it with the editor (asset type, windows). A module of
// its own, like the runtime: the plugin folder holds a plugin.json, so AEBT never gives these files to the "Plugins"
// module that contains the folder.
public class PoseDriveEditorModule : ModuleRules
{
    public PoseDriveEditorModule(ReadOnlyTargetRules Target) : base(Target)
    {
        Type = ModuleType.StaticLibrary;

        PublicDependencyModuleNames.AddRange(new string[] {
            "PoseDriveRuntime",
            "EditorCore",
            "Plugins",
            "Prism",
            "Asset",
            "Threading",
        });
    }
}
