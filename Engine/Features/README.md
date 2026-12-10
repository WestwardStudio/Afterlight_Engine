# Engine Features

Engine capability packs use versioned `.feature` JSON manifests. A feature describes its identity,
platform availability, feature dependencies, and required plugins; it does not contain executable
code. Runtime implementation stays in engine modules, while optional extensions stay in `.plugin`
packages.

Schema version 1 fields:
- `id`, `displayName`, `version` (required)
- `description`, `enabledByDefault`, `experimental`
- `platforms`, `dependencies`, `requiredPlugins`

Feature dependencies are resolved before activation. Required plugin IDs are exposed to the host so
the project feature workflow can validate or enable the corresponding plugins.
