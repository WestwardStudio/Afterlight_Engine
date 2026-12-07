// Copyright (c) 2026 Westward Studio. All Rights Reserved.

using System;
using System.Collections.Generic;

namespace AEBuildTool
{
    public enum ModuleType
    {
        StaticLibrary,
        SharedLibrary,
        HeaderOnly,
        Executable,
        /// <summary>A plugin: its own shared library, built against the PluginSDK headers alone and shipped in its plugin folder.</summary>
        Plugin,
        /// <summary>Engine-free code of a plugin, built like one (SDK headers only) as a static library the plugin links and tests may use.</summary>
        PluginCore
    }

    /// <summary>
    /// Base class for all AfterlightEngine engine module build descriptors ([Module].Build.cs).
    /// Modeled on established engine build tools' ModuleRules.
    /// </summary>
    public abstract class ModuleRules
    {
        public string Name { get; set; } = string.Empty;
        public string Directory { get; set; } = string.Empty;
        public ModuleType Type { get; set; } = ModuleType.StaticLibrary;

        /// <summary>A Plugin module's own Rust crate, relative to the module: built as a static library and linked into its library.</summary>
        public string RustCrate { get; set; } = string.Empty;

        public ReadOnlyTargetRules Target { get; }

        /// <summary>
        /// Modules whose public interfaces and symbols are exported to any dependent module.
        /// </summary>
        public List<string> PublicDependencyModuleNames { get; set; } = new List<string>();

        /// <summary>
        /// Modules used internally within this module's implementation files only.
        /// </summary>
        public List<string> PrivateDependencyModuleNames { get; set; } = new List<string>();

        /// <summary>
        /// Public include directories (relative to module directory) exported to dependents.
        /// </summary>
        public List<string> PublicIncludePaths { get; set; } = new List<string>();

        /// <summary>
        /// Private include directories (relative to module directory) visible only to this module.
        /// </summary>
        public List<string> PrivateIncludePaths { get; set; } = new List<string>();

        /// <summary>
        /// Preprocessor definitions exported to dependents.
        /// </summary>
        public List<string> PublicDefinitions { get; set; } = new List<string>();

        /// <summary>
        /// Preprocessor definitions visible only to this module.
        /// </summary>
        public List<string> PrivateDefinitions { get; set; } = new List<string>();

        /// <summary>
        /// External system or vendor libraries to link (e.g. pthread, dl, GL, vulkan).
        /// </summary>
        public List<string> PublicSystemLibraries { get; set; } = new List<string>();
        public List<string> PrivateSystemLibraries { get; set; } = new List<string>();

        /// <summary>
        /// Specific source files to exclude from auto-discovery if needed.
        /// </summary>
        public List<string> ExcludedFiles { get; set; } = new List<string>();

        /// <summary>
        /// Additional source directories outside the module root to scan for implementation files.
        /// </summary>
        public List<string> ExtraSourceDirectories { get; set; } = new List<string>();

        protected ModuleRules(ReadOnlyTargetRules target)
        {
            Target = target;
            // Default AfterlightEngine convention: Expose/ contains exported headers
            PublicIncludePaths.Add("Expose");
            PrivateIncludePaths.Add("Internal");
        }
    }
}
