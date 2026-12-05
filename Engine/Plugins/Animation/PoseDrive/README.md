# PoseDrive

Animation search and movement intelligence for Afterlight Engine. Plan, audit and roadmap: `Documentation/Audit.md`.

```
PoseDrive/
  plugin.json          identity of the plugin; its presence makes this folder a plugin root (AEBT never gives its
                       files to the "Plugins" module that contains it)
  Config/              data files: posedrive.config.json (search cache, database limits, per-platform tiers)
  Rust/                the Rust search core (and StaticLib/, the plugin's own staticlib)
  Modules/
    Runtime/           PoseDriveRuntime (PluginCore): schema, database, builder, search, the Pose Search node's
                       decisions and the Pose Database document; built against the plugin SDK only
    Library/           PoseDriveLibrary (Plugin): the shared library. Its graph node (ae.graph), its editor (asset type,
                       windows, entity tab; ae.assets / ae.ui / ae.windows / ae.viewport) and the entry point
  Tests/               GoogleTest files, compiled into AETests through CoreTests.Build.cs
  Documentation/
```

PoseDrive talks to the engine only through the plugin SDK (`Engine/PluginSDK`).
