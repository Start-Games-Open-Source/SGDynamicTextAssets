# Settings

[Back to Table of Contents](../TableOfContents.md)

## USGDynamicTextAssetSettingsAsset

A `UDataAsset` containing runtime configuration for the plugin. Using a Data Asset instead of INI files prevents players from modifying settings in shipped builds.

### Creating the Asset

1. In the Content Browser, right click > Miscellaneous > Data Asset.
2. Select `SGDynamicTextAssetSettingsAsset` as the class.
3. Configure the properties and save.
4. Assign it in Project Settings > Start Games > SG Dynamic Text Assets.

### Properties

| Property | Type | Default | Description                                                                                      |
|----------|------|---------|--------------------------------------------------------------------------------------------------|
| `bEnableServerOverride` | `uint8 : 1` | `false` | Enable server side data override for live games                                                  |
| `bDeleteLocalOnServerMismatch` | `uint8 : 1` | `false` | Delete local files when server reports object as deleted                                         |
| `ServerRequestTimeoutSeconds` | `float` | `5.0` | Timeout for server requests (clamped 1-60 seconds)                                               |
| `ServerCacheFilename` | `FString` | `"SGDynamicTextAssetServerCache"` | SaveGame slot name for the server cache                                                          |
| `AssetBundleExtenderOverrides` | `TSet<FSGAssetBundleExtenderMapping>` | Empty | Per-format [asset bundle extender](../Serialization/AssetBundleExtenders.md) overrides. Each mapping ties a serializer format bitmask to an extender class via `FSGDTAClassId`. |

> **Note:** Cooking settings (`DefaultCompressionMethod`, `CustomCompressionName`, `bStripUserFacingIdFromCookedManifest`, `bCleanCookedDirectoryBeforeCook`, `bDeleteCookedAssetsAfterPackaging`) have been moved to `USGDynamicTextAssetSettings` (Project Settings > Start Games > SG Dynamic Text Assets) for INI backing. See the Cooking Settings section below.

### Compression Methods

| Method | Description                                                                                                                      |
|--------|----------------------------------------------------------------------------------------------------------------------------------|
| **None** | No compression. Fastest loading, largest files.                                                                                  |
| **Zlib** | Default. Good balance of compression ratio and speed.                                                                            |
| **Gzip** | Slightly better ratio, slower decompression.                                                                                     |
| **LZ4** | Very fast decompression, moderate ratio. Best for load time sensitive projects.                                                  |
| **Custom** | Uses a named compression format registered with Unreal's `FCompression` system. Set `CustomCompressionName` to the format FName. |

### Custom Compression

The `CustomCompressionName` property uses `EditCondition` metadata to only be editable when `Custom` is selected:

```cpp
UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cooking",
    meta = (EditCondition = "DefaultCompressionMethod == ESGDynamicTextAssetCompressionMethod::Custom"))
FName CustomCompressionName = NAME_None;
```

## USGDynamicTextAssetSettings

A `UDeveloperSettings` subclass (`Config = "Game"`) that appears in Project Settings > Start Games > SG Dynamic Text Assets. It holds a soft reference to the `USGDynamicTextAssetSettingsAsset` and all cooking/packaging settings. Because cooking settings are `Config` properties on this class, they serialize to `DefaultGame.ini` and can be overridden per-platform or via INI without the editor.

### Cooking Settings

| Property | Type | Default | Description |
|----------|------|---------|-------------|
| `DefaultCompressionMethod` | `ESGDynamicTextAssetCompressionMethod` | `Zlib` | Compression method for binary cooking |
| `CustomCompressionName` | `FName` | `NAME_None` | FName of a custom compression format. Only editable when `DefaultCompressionMethod` is `Custom`. |
| `bStripUserFacingIdFromCookedManifest` | `uint8 : 1` | `false` | When enabled, UserFacingId is omitted from the cook manifest. Reduces manifest size by removing debug IDs. |
| `bCleanCookedDirectoryBeforeCook` | `uint8 : 1` | `true` | After every source file passes validation, deletes root-level `.dta.bin` files and the entire `_Generated/` directory in the output directory being cooked into. Prevents stale `.dta.bin` files from deleted assets. A class-filtered cook (the cook commandlet's `-class`) never deletes the whole output; it deletes only the stale `.dta.bin` files of that class (see [Class-Filtered Cooks](../Serialization/CookPipeline.md#class-filtered-cooks)). |
| `bDeleteCookedAssetsAfterPackaging` | `uint8 : 1` | `true` | Deletes root-level `.dta.bin` files and the entire `_Generated/` directory after packaging completes. Prevents generated files from cluttering the Content Browser. |

### Accessing Settings

```cpp
// Cooking settings are on USGDynamicTextAssetSettings (always valid, never null)
USGDynamicTextAssetSettings* settings = USGDynamicTextAssetSettings::Get();
ESGDynamicTextAssetCompressionMethod compression = settings->GetDefaultCompressionMethod();
bool bStripIds = settings->ShouldStripUserFacingIdFromCookedManifest();

// Server/runtime settings are on the data asset (may be nullptr)
USGDynamicTextAssetSettingsAsset* asset = USGDynamicTextAssetSettings::GetSettings();
if (asset)
{
    float timeout = asset->GetServerRequestTimeoutSeconds();
    bool bServerEnabled = asset->IsServerOverrideEnabled();
}
```

## USGDynamicTextAssetEditorSettings

A separate `UDeveloperSettings` for editor specific configuration. Accessible in Editor Preferences > Start Games > SGDynamic Text Asset Editor Settings.

### Properties

| Property | Type | Default | Description |
|----------|------|---------|-------------|
| `CacheRootFolderPath` | `FString` | `"SGDynamicTextAssets"` | Root folder for the plugin's cache files, relative to `Saved/` |
| `bScanEngineContent` | `bool` | `false` | Whether to scan Engine content when finding references |
| `bScanPluginContent` | `bool` | `true` | Whether to scan Plugin content when finding references |
| `ReferenceCacheFolderPath` | `FString` | `"ReferenceCache"` | Folder for reference cache files, relative to `Saved/<CacheRootFolderPath>/` |
| `bShowAssetBundleIcons` | `bool` | `true` | Shows or hides the asset bundle icon next to soft references, and containers of soft references, that have the `AssetBundles` metadata in the details panel of the DTA editor. Close and reopen an open DTA to see the change. |

`bScanEngineContent` and `bScanPluginContent` affect the Reference Viewer's scanning behavior. Enabling Engine content scanning increases scan time but finds references in engine level assets.

```cpp
USGDynamicTextAssetEditorSettings* editorSettings = USGDynamicTextAssetEditorSettings::Get();
```

See [Reference Viewer](../Editor/ReferenceViewer.md) for how `bScanEngineContent` and `bScanPluginContent` affect scanning.

## Build and Packaging Settings

### Post-Package Cleanup

The `bDeleteCookedAssetsAfterPackaging` setting controls whether cooked binary files are deleted after pak file staging:

```ini
; DefaultGame.ini
[/Script/SGDynamicTextAssetsRuntime.SGDynamicTextAssetSettings]
bDeleteCookedAssetsAfterPackaging=True
```

When enabled (default), the UAT handler `SGDynamicTextAssetsPostPackageCleanup` deletes root-level `.dta.bin` files and the entire `_Generated/` directory after they have been staged into the pak. See [Cook Pipeline](../Serialization/CookPipeline.md) for details.

## Source Control Guidance

### Recommended .gitignore Entries

```gitignore
# SGDynamicTextAssets generated files
Content/_SGDynamicTextAssetsCooked/
```

The `Content/_SGDynamicTextAssetsCooked/` directory contains generated binary artifacts that should not be committed to source control. Source type manifests are stored at `Content/_SGDynamicTextAssets/TypeManifests/{RootClassName}_TypeManifest.json` and **should** be committed, as they provide stable TypeId mappings across team members.

[Back to Table of Contents](../TableOfContents.md)
