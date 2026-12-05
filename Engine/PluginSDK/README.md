# Engine/PluginSDK - plugin host and SDK

How a plugin, in this repository or outside it, reaches the engine: through one C ABI, never through engine headers.

## Layers

| Where | What |
|---|---|
| `Engine/PluginSDK/Expose/` | The SDK. Plain C headers, no engine includes. A plugin built outside this repository vendors this folder. |
| `Engine/Plugins/` | The host. Loads a plugin library, checks its manifest and capabilities, gives it an `AeHost` table, keeps the engine's service registry, and cleans up after it on unload. |
| Engine modules (runtime, editor) | Implement the service tables (assets, windows, widgets, graph nodes, viewport, project data) and register them with the host at startup. |
| The plugin | One shared library per platform that exports `AeNativePluginEntry`. |

A plugin includes `ae_plugin_abi.h` and the service headers it uses. It never includes an engine header, never links an engine library and never sees a C++ type of the engine.

## ABI rules

- Plain C: fixed-width integers, pointers, structs of function pointers. No exceptions, no standard-library types across the boundary.
- Every struct starts with its own size (or an `AeServiceHeader`). Either side grows a struct by appending fields; a reader checks `structSize` before it touches a field added later.
- A service id carries its major version (`ae.assets.v1`). A breaking change is a new id (`ae.assets.v2`); the engine may offer both.
- What a plugin may find is decided by the capabilities its descriptor declares. A service names the capability it needs; `getService` returns null and logs which one was missing.
- The plugin's resources (windows, asset types, widgets, graph nodes) are owned by the host per plugin. `AeHost::onUnload` and the engine's own cleanups run after `shutdown`, last added first, while the library is still mapped, so an unload leaves nothing of the plugin behind.
- Threading: the host is called from the thread that called `initialize` (the editor's UI thread) unless a function says otherwise. `log`, `allocate`, `deallocate`, `monotonicTimeNs` are safe from any thread.
- Platforms that cannot load a library at run time (iOS, consoles) link the plugin in and register its descriptor through the same entry; the ABI is the same.

## Services (planned order)

1. **Core** (done): `AeHost` with log, memory, time, `getService`, `onUnload`; descriptor ABI 3; per-plugin context with capability checks and cleanups; the engine's service registry.
2. **ae.assets.v1**: register an asset type (extension, label, Add-menu group, icon, create, open), query the project's files, resolve an asset's file from its GUID.
3. **ae.ui.v1**: retained widgets by handle (box, label, button, table, text input, combo, slider, splitter, property grid, scroll area, tabs, 3D view) with callbacks, drawn by the engine's UI so a plugin looks like the editor.
4. **ae.windows.v1**: open an OS window, add a dockable panel, add a tab to an entity editor's tab row, add an entry to a menu.
5. **ae.graph.v1** (runtime): register an animation graph node type (pins, settings, evaluate, palette entry).
6. **ae.viewport.v1 / ae.project.v1**: a studio preview view (lines, bones, meshes), the thread pool, settings, the project's content root.
7. **PoseDrive** moves onto the SDK as a real plugin library; the seams it needed in the engine are replaced by the services above.

## Capabilities

`ae.editor.assets`, `ae.editor.ui`, `ae.editor.windows`, `ae.runtime.graph`, `ae.editor.viewport`, `ae.project.read`. A plugin declares what it needs in its descriptor; the editor's plugin window shows them.
