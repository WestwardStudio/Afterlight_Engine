# Afterlight Extension Catalog Contract v1

The public extension catalog is UTF-8 JSON served from an HTTPS URL configured by the Hub or editor. It is data only: the catalog never executes code and never grants a plugin capability.

```json
{
  "format": "aeextensioncatalog",
  "schemaVersion": 1,
  "extensions": [
    {
      "id": "ae.animation.fbx",
      "displayName": "FBX Animation Importer",
      "description": "Imports skeletal animation clips.",
      "category": "Animation",
      "version": "1.2.0",
      "minimumEngineVersion": "1.0.0",
      "author": "Westward Studio",
      "homepage": "https://example.org/fbx-importer",
      "packages": [
        {
          "platform": "android-arm64-v8a",
          "url": "https://cdn.example.org/fbx-android.aepkg",
          "sha256": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
          "bytes": 1048576
        },
        {
          "platform": "windows-x64",
          "url": "https://cdn.example.org/fbx-windows.aepkg",
          "sha256": "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",
          "bytes": 2097152
        },
        {
          "platform": "linux-x64",
          "url": "https://cdn.example.org/fbx-linux.aepkg",
          "sha256": "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc",
          "bytes": 2097152
        }
      ]
    }
  ]
}
```

## Validation rules

- The envelope format and schema version must match exactly.
- Catalog response is limited to 2 MiB and 512 extension entries.
- IDs use lowercase letters, digits, dot, dash and underscore, up to 96 bytes.
- Display names and versions are required; all metadata strings are bounded and NUL-free.
- Package URLs and optional homepages must use HTTPS. Credentials are never sent.
- A package requires a 64-character SHA-256 hex digest and a size from 1 byte to 8 GiB.
- Duplicate package entries for one platform are ignored after the first valid entry.
- Only entries with a valid package for the running platform are returned.
- Invalid entries are skipped; an invalid catalog envelope fails closed.

## Package installation boundary

Catalog discovery is implemented separately from package installation. A catalog entry is not trusted merely because it was listed. Before installation, the downloaded archive must be size-bounded, SHA-256 verified, safely extracted into staging, and its plugin manifest and platform ABI validated before publication. The installer must preserve the previous installation until the replacement is fully validated and must support rollback.

The initial supported platform identifiers are `android-arm64-v8a`, `windows-x64`, and `linux-x64`. The catalog parser accepts an explicit platform string so tests and future targets do not depend on host detection.
