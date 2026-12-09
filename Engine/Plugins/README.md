# Engine/Plugins

The plugins themselves, one folder each (`Animation/PoseDrive`). A plugin folder holds a `<name>.uplugin` JSON descriptor, its sources and its config. Legacy `plugin.json` descriptors remain supported during migration. How a plugin reaches the engine, and the host that loads it, is in `Engine/PluginSDK`.
