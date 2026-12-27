# Cook Pipeline

[Back to Table of Contents](../TableOfContents.md)

## Overview

The cook pipeline converts `.dta.json` source files into flat GUID-named `.dta.bin` binary files plus a `dta_manifest.bin` for packaged builds. This eliminates the hierarchical directory structure and enables O(1) GUID-based lookups at runtime.

### Before (Source)

```
Content/SGDynamicTextAssets/
  WeaponData/
    excalibur.dta.json
    iron_sword.dta.json
  QuestData/
    main_quest_001.dta.json
```

### After (Cooked)

```
Content/_SGDynamicTextAssetsCooked/
  A1B2C3D4-E5F6-7890-ABCD-EF1234567890.dta.bin
  B2C3D4E5-F6A7-8901-BCDE-F12345678901.dta.bin
  C3D4E5F6-A7B8-9012-CDEF-123456789012.dta.bin
  _Generated/
    dta_manifest.bin
    DTA_{FrameworkKey}_Extenders.dta.bin
    _TypeManifests/
      {RootTypeId}.json
```

## Cook Triggers

### 1. Automatic (Editor Packaging)

When you use File > Package Project or BuildCookRun, the editor module's cook delegate fires automatically:

- The editor module (`FSGDynamicTextAssetsEditorModule`) subscribes to `UE::Cook::FDelegates::CookStarted`.
- It asks `FSGDynamicTextAssetCookUtils::ShouldRunAutomaticCook()` whether this process should write the cooked output. The decision uses the cook's `ICookInfo` process type and DLC state; the cook type only appears in the log line.
- If so, it calls `FSGDynamicTextAssetCookUtils::CookAllDynamicTextAssets()`.
- Failures are logged at Error, with a summary and every per-file reason. **A DTA cook failure fails the UE cook:** the cook commandlet exits non-zero when errors were logged, so packaging stops instead of shipping without DTA data.

**Which process runs it.** Every cook process broadcasts `CookStarted`, but they all share one output directory, so the automatic cook runs in at most one process per cook session, and in none for a DLC cook:

| Process | Automatic DTA cook |
|---------|--------------------|
| Single-process cook (by-the-book or cook-on-the-fly), not DLC | Runs, and logs the cook type and process type |
| Multi-process cook (MPCook) director, not DLC | Runs, and logs the cook type and process type |
| MPCook worker | Skipped with a Display line. The director writes the output. |
| DLC cook (`-dlcname=<Plugin>`), in any process | Skipped with a Display line naming the DLC. DLC staging does not stage the project-level cooked directory, so DTA data is not included in DLC. |

MPCook applies only to by-the-book cooks that run in a separate cook process (a commandlet cook, including the one File > Package Project launches), when the process count is greater than 1. The count comes from `-CookProcessCount=N` on the command line, then `CookProcessCountFromEditor` in the editor ini's `[CookSettings]` section when the cook was launched from the editor UI, then `[CookSettings] CookProcessCount`. The engine default is 1, which means a single process.

A skipped process leaves `Content/_SGDynamicTextAssetsCooked` untouched: it does not clean or write it.

### 2. Manual (Commandlet)

For CI/CD pipelines, use the `USGDynamicTextAssetCookCommandlet`. It waits for a complete Asset Registry before validating; see [Commandlets](../Reference/Commandlets.md#asset-registry).

```bash
# Cook all dynamic text assets
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook

# Validate only (no binary output)
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -validate

# Cook to custom output directory
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -output=Saved/Cooked/DynamicTextAssets

# Re-cook only one class, keeping every other class's output
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -class=UWeaponData

# Clean cooked directory without cooking (CI/CD cleanup step)
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -clean

# Cook without pre-clean (iterative build machine reuse)
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -noclean
```

**Return codes:** 0 = success, 1 = failure.

## FSGDynamicTextAssetCookUtils

Shared utility class used by both the cook delegate and commandlet:

```cpp
// Clean one cooked output directory: root-level .dta.bin files and the entire _Generated/ directory.
// If the directory is protected (equals, contains or is inside the DTA source root or internal files root,
// or equals ProjectContentDir or ProjectDir), nothing is deleted and it returns false.
// It also returns false if any delete fails.
static bool CleanCookedDirectory(const FString& OutputDirectory);
static bool CleanCookedDirectory(); // Cleans GetCookedOutputRootPath()

// Validate a single file
static bool ValidateDynamicTextAssetFile(const FString& FilePath, TArray<FString>& OutErrors);

// Cook a single file to binary + manifest entry
static bool CookDynamicTextAssetFile(const FString& JsonFilePath, const FString& OutputDir,
    ESGDynamicTextAssetCompressionMethod Compression, FSGDynamicTextAssetCookManifest& OutManifest);

// Collect all dynamic text asset files and cook them into OutputDir (bSkipPreClean=true skips pre-cook
// directory cleaning). A non-empty ClassFilter makes it an incremental re-cook of that class
// (see Class-Filtered Cooks). Returns false whenever OutErrors is non-empty.
static bool CookAllDynamicTextAssets(const FString& OutputDir,
    const FString& ClassFilter, TArray<FString>& OutErrors, bool bSkipPreClean = false);

// Validate, then (optionally) clean OutputDir, then cook an explicit file list.
// A validation failure returns false without touching OutputDir.
// With a ClassFilter, SourceFiles are that class's files and the cook is incremental.
static bool CookDynamicTextAssetFiles(const TArray<FString>& SourceFiles, const FString& OutputDir,
    TArray<FString>& OutErrors, bool bCleanBeforeCook, const FString& ClassFilter = FString());

// Copy every registered root's type manifest, as this process has it in memory, to
// GeneratedDir/_TypeManifests/{RootTypeId}.json. Every failure (registry unavailable, directory not creatable,
// source manifest that cannot be used, invalid root TypeId, failed copy) is an Error in OutErrors, so the cook
// fails; a failed copy also attempts to delete any partial file
static bool CopyTypeManifestsToCookedOutput(const FString& GeneratedDir, TArray<FString>& OutErrors);

// The source files a cook processes: with a ClassFilter, that class's files plus (when any matched) every file
// whose class or Id cannot be read, so validation rejects those instead of the merge treating their DTAs as deleted
static void SelectSourceFilesForCook(const TArray<FString>& AllFiles, const FString& ClassFilter,
    TArray<FString>& OutSourceFiles);

// The class match used by class-filtered cooks: ignores a leading U followed by an uppercase letter,
// otherwise case-insensitive, no subclasses
static bool DoesClassNameMatchFilter(const FString& ClassName, const FString& ClassFilter);

// Carries the previous manifest's other-class entries into a class-filtered cook's manifest
// and drops (optionally deleting) the filtered class's stale entries
static bool MergeExistingManifestForClassFilter(const FSGDynamicTextAssetCookManifest& ExistingManifest,
    const FString& OutputDir, const FString& ClassFilter, bool bDeleteStaleFilteredBinaries,
    FSGDynamicTextAssetCookManifest& InOutManifest);

// Default output path
static FString GetCookedOutputRootPath();
// Returns: Content/_SGDynamicTextAssetsCooked/

// Whether the automatic cook should run in this cook process (false for multi-process cook (MPCook) workers and DLC cooks).
// OutReason explains the decision either way.
static bool ShouldRunAutomaticCook(UE::Cook::EProcessType ProcessType, UE::Cook::ECookType CookType,
    UE::Cook::ECookingDLC CookingDLC, FString& OutReason);
```

## Cook Process

**Order.** All source files are collected and validated first. Only when every file passes does the pre-cook clean run (when enabled), on the output directory being cooked into, followed by the cook pass. A validation failure is logged at Error, returns false and leaves the existing output untouched. A validation error for a type field that holds a well-formed TypeId with no registered class names that TypeId and says it "does not resolve to a registered DTA class".

After validation of every file (structure, GUID, type, version, and deep validation including soft references) and the clean, for each file:

1. **Read**: Load the source content.
2. **Compress**: Convert to binary format using the configured compression method.
3. **Write**: Save as `{GUID}.dta.bin` in the output directory.
4. **Record**: Add an entry to the cook manifest (GUID, ClassName, UserFacingId).

With no source files, a full cook stops after the optional clean and writes no manifests. A class filter with no matches stops before the clean and leaves existing output untouched.

For a nonempty input, the cook writes `_Generated/dta_manifest.bin` with an integrity hash only if at least one asset was cooked. A manifest write failure stops the cook. Otherwise it bakes any registered extender manifests into `_Generated/` and writes the type manifests from memory into `_Generated/_TypeManifests/`, even if none of the input files cooked successfully.

**Source manifests.** A cook never writes the manifests under `Content/_SGDynamicTextAssets/`. A type or extender manifest file that cannot be used fails the cook before validation, with an Error that names the file, and leaves the existing output untouched. A missing type manifest does not fail it: classes without a saved TypeId get a new one in every cook, and one Warning lists them. Open the editor once and submit the changed type manifests to give them a fixed TypeId. See [When Manifests Are Saved](../Advanced/TypeManifestSystem.md#when-manifests-are-saved).

## Pak Inclusion

The cooked output directory is staged into the pak through `DirectoriesToAlwaysStageAsUFS` in `UProjectPackagingSettings`. The plugin ships this entry in its own `Config/Game.ini`, so projects need no setup and the plugin never writes to the project's `DefaultGame.ini`:

```ini
[/Script/UnrealEd.ProjectPackagingSettings]
+DirectoriesToAlwaysStageAsUFS=(Path="_SGDynamicTextAssetsCooked")
```

A plugin's `Config/Game.ini` modifies the project's Game config. The editor merges it at startup, and packaging reads it too: UAT includes the `Config/Game.ini` of every plugin enabled for the game when it stages files, as long as the plugin is under `Engine/Plugins`, the project's `Plugins` folder or its `Mods` folder (see the troubleshooting steps below for other locations).

Older versions of the plugin wrote this line into the project's `DefaultGame.ini` on every editor start. The editor can also write it there: changing an array setting on the **Project Settings > Packaging** page (for example the list of maps to cook) saves every packaging setting that differs from the defaults into `DefaultGame.ini`, and the plugin's entry counts as one of them. Either way the project keeps working: UAT then lists the directory twice, and staging simply adds the same files twice to the same place. The line can be removed.

### Verifying Pak Inclusion

To confirm the cooked directory is being staged correctly:

1. Open **Project Settings > Packaging > Packaging** section.
2. Look for `DirectoriesToAlwaysStageAsUFS` (under "Advanced").
3. Verify that `_SGDynamicTextAssetsCooked` appears in the list. It comes from the plugin's `Config/Game.ini`.
4. After packaging, list the pak with `UnrealPak <pak> -List` and check for `Content/_SGDynamicTextAssetsCooked/` entries.

### Troubleshooting: Cooked Directory Not Staged

If `_SGDynamicTextAssetsCooked` is missing from the staging list or from the pak:

1. **Check that the plugin is enabled.** Its `Config/Game.ini` only applies while the plugin is enabled.
2. **Check that `Plugins/SGDynamicTextAssets/Config/Game.ini` exists** and contains the entry above. As a fallback, the same two lines can be added to the project's `DefaultGame.ini`.
3. **Check where the plugin is installed.** Packaging reads plugin config only from plugins under `Engine/Plugins`, the project's `Plugins` folder (subfolders such as `Plugins/GameFeatures/` included) and its `Mods` folder. A plugin loaded from any other folder, for example through `AdditionalPluginDirectories` in the `.uproject`, shows the entry in the editor, but the package ships without the DTA data. Move the plugin into a standard folder, or add the two lines above to the project's `DefaultGame.ini`.
4. **Verify the cooked directory exists.** The directory `Content/_SGDynamicTextAssetsCooked/` must contain cooked `.dta.bin` files and `_Generated/dta_manifest.bin` before packaging. Run the cook commandlet or trigger a cook via File > Package Project to populate it.

If the directory is registered but files are still missing from the packaged build, confirm that the cook delegate or commandlet ran successfully by checking the Output Log for `LogSGDynamicTextAssetsEditor` messages during the cook.

## Soft Reference Cook Inclusion

### Problem

Dynamic Text Assets are external JSON files  - they are not UAssets in the Unreal asset registry. When a DTA has a `TSoftObjectPtr` or `TSoftClassPtr` property referencing a regular Unreal asset (mesh, material, texture, blueprint, etc.), the cooker cannot follow that reference the way it does for normal UObjects. If nothing else in the project hard-references that asset, the cooker excludes it from the packaged build. At runtime, the soft reference resolves to `nullptr`.

### Solution

The plugin subscribes to `UE::Cook::FDelegates::ModifyCook`, a multicast delegate that fires during `CollectFilesToCook`. This allows the plugin to declare additional packages the cooker should include.

**Flow:**

1. Cook starts → `CollectFilesToCook` → `ModifyCook` fires
2. Plugin callback calls `FSGDynamicTextAssetCookUtils::GatherSoftReferencesFromAllFiles()`
3. For each DTA file on disk:
   - Deserialize into a transient UObject using the existing serializer pipeline
   - Recursively walk all UProperties to find soft reference values
   - Collect the package name from each valid soft reference path
4. For each unique package name, add a `FPackageCookRule` with `EPackageCookRule::AddToCook`
5. The cooker now includes those packages in the build

### What Gets Gathered

The property walker finds soft references in:

- `TSoftObjectPtr<T>` / `FSoftObjectPath` properties
- `TSoftClassPtr<T>` / `FSoftClassPath` properties
- Nested inside `USTRUCT` properties (recursive)
- Elements of `TArray` properties
- Keys and values of `TMap` properties

### What Gets Skipped

- Empty/invalid soft reference paths
- `/Script/` paths (native C++ classes are always available at runtime)
- Duplicate package names (deduplicated via `TSet<FName>`)

### Troubleshooting

**Check cook log for added packages:**

Look for the `SGDynamicTextAssets` instigator in the Output Log during a cook:

```
LogSGDynamicTextAssetsEditor: Added N soft-referenced packages to cook from DTA files
```

Where `N` is the number of unique packages added.

**Verify a specific asset was included:**

If a soft-referenced asset is still missing from a packaged build:

1. Confirm the DTA file exists on disk and contains the soft reference path
2. Check that the soft reference path is valid (e.g., `/Game/Weapons/Sword.Sword`)
3. Verify the DTA's class is registered and can be deserialized
4. Look for warnings in the cook log from `GatherSoftReferencesFromAllFiles`

## Source Control

The `Content/_SGDynamicTextAssetsCooked/` directory contains generated binary files that should NOT be committed to source control. These are build artifacts regenerated each time you package the project.

Add the following to your project's `.gitignore`:

```
Content/_SGDynamicTextAssetsCooked/
```

The plugin displays an editor warning notification on startup if cooked `.dta.bin` files are detected in source control. This helps catch cases where the directory was accidentally committed.

## Cooked Directory Lifecycle

The cooked output directory (`Content/_SGDynamicTextAssetsCooked/`) contains generated binary artifacts. Without lifecycle management, stale root-level `.dta.bin` files from deleted dynamic text assets can survive across cooks and be packaged into builds.

### Pre-Cook Cleaning

After every source file passes validation, and before the cook pass writes anything, the cook calls `CleanCookedDirectory(OutputDirectory)` to delete root-level `.dta.bin` files and the entire `_Generated/` directory in the output directory being cooked into. This ensures only freshly cooked files from the current source set are present.

- The clean acts only on the output directory being cooked into, never on another directory.
- A validation failure aborts the cook before the clean, so the previous output stays in place.
- A class-filtered cook never runs this clean. It re-cooks incrementally instead; see [Class-Filtered Cooks](#class-filtered-cooks).
- The clean refuses protected locations (the DTA source root and internal files root, anything containing or inside them, and `ProjectContentDir` or `ProjectDir`): it logs an Error and deletes nothing, which fails the cook. Paths are compared in absolute form with duplicate slashes, trailing `/.` segments and the trailing dots and spaces of every segment removed (stricter than Windows, which ignores them), and a path that still contains a `..` segment that cannot be collapsed (for example above the drive root) is refused as well.
- A failed delete makes the clean, and therefore the cook, fail.

- **Setting:** `bCleanCookedDirectoryBeforeCook` (default: `true`). Disable for build machines reusing cached output.
- **Commandlet:** `-noclean` flag skips pre-cook cleaning regardless of the setting.
- **Commandlet:** `-clean` flag performs standalone cleanup without cooking. With `-output=<Path>` it cleans `<Path>` only.

### Class-Filtered Cooks

A cook with a class filter (the commandlet's `-class=Name`) is an incremental re-cook of that one class. It replaces only that class's output and keeps everything else in the output directory:

1. It selects that class's source files and, when there is at least one, every source whose class or Id cannot be read (a malformed file, a type that resolves to no DTA class, including a mistyped TypeId, or a missing or malformed Id). Validation rejects those, so the cook fails before writing anything, as a full cook would. Skipping them would make their DTAs look deleted. `-validate -class` does not do this: it skips unreadable sources, so run `-validate` without `-class` to catch everything a `-class` cook can fail on.
2. It never runs the whole-directory clean. If the pre-clean is enabled and the output directory is a protected location, the cook fails before writing anything, as an unfiltered cook would.
3. Before writing anything, it loads the existing `_Generated/dta_manifest.bin`. If the file exists but cannot be loaded (for example after a content hash mismatch), the cook fails with an Error that asks for a full cook, and nothing is written. If there is no manifest yet, a Warning says the new manifest lists only this class.
4. It cooks the class's files, then merges the previous manifest into the new one:
   - Another class's entry is carried over unchanged when its `{Id}.dta.bin` is still in the output directory, and dropped when the binary is missing.
   - An entry re-cooked in this run appears once, with the new values, even if it was listed under another class before.
   - An entry of the filtered class that was not re-cooked (its source was deleted, moved or changed class, or it failed to cook in this run) is dropped. Its binary is deleted when the pre-clean is enabled (the setting is on and `-noclean` is not set), after the same protected-location check the clean uses, unless a carried-over entry of another class has the same Id. These stale entries are handled after every carry-over, so the result never depends on entry order. A failed delete fails the cook, but the merged manifest is still saved, because it is correct either way.
5. The log reports the re-cooked, carried-over, dropped and deleted counts.

The class match ignores a leading `U` followed by an uppercase letter, on both the filter and the class name, and is otherwise case-insensitive, so `-class=UWeaponData` and `-class=WeaponData` are the same cook. For a class whose own name starts with `U` and an uppercase letter, such as `UIThemeData`, pass the name without the C++ prefix. Subclasses are not included. A DTA whose class changed from X to Y drops out of a `-class=X` cook, because its old binary holds X data; a `-class=Y` cook or a full cook restores it. Carried-over entries and binaries keep the cook settings they were made with (`bStripUserFacingIdFromCookedManifest`, the compression method), so run a full cook after changing either. A class that matches no files cooks and deletes nothing.

### Post-Package Cleanup

After the packaging process completes (after pak file staging), cooked directory contents are automatically deleted. This is handled by a UAT (Unreal Automation Tool) plugin using `CustomDeploymentHandler.PostPackage()`, which fires after `Platform.Package()` completes, ensuring cooked files are safely staged into the pak before deletion.

**Implementation:** `SGDynamicTextAssetsPostPackageCleanup` (C# class in `Plugins/SGDynamicTextAssets/Build/`), discovered automatically by UAT via the plugin's `.automation.csproj` project file.

**Configuration:**
- **INI:** `CustomDeployment=SGDynamicTextAssetsCleanup` in `DefaultEngine.ini` under `[/Script/WindowsTargetPlatform.WindowsTargetSettings]`
- **Setting:** `bDeleteCookedAssetsAfterPackaging` in `DefaultGame.ini` under `[/Script/SGDynamicTextAssetsRuntime.SGDynamicTextAssetSettings]` (default: `true`). Set to `false` to disable post-package cleanup.

**Note:** The `CustomDeploymentHandler` mechanism currently supports one handler per platform. If the project requires an additional custom deployment handler, a composite handler pattern would be needed to chain both handlers.

## See Also

- [Binary Format](BinaryFormat.md): Details of the `.dta.bin` file format.
- [Cook Manifest](CookManifest.md): Details of the `dta_manifest.bin` format and runtime usage.
- [Commandlets](../Reference/Commandlets.md): Full commandlet reference.

## Post-Package Cleanup Details

The UAT handler `SGDynamicTextAssetsPostPackageCleanup` is a C# class located in `Plugins/SGDynamicTextAssets/Build/`. It is discovered automatically by UAT via the plugin's `.automation.csproj` project file.

### What Gets Deleted

After pak staging, the handler deletes:
- Root-level `.dta.bin` files in the cooked directory
- The entire `_Generated/` directory, including the cook manifest, extender binaries, and type manifests

### Configuration

| Setting | Location | Default | Description |
|---------|----------|---------|-------------|
| `CustomDeployment` | `DefaultEngine.ini` under platform target settings | - | Set to `SGDynamicTextAssetsCleanup` to activate the handler |
| `bDeleteCookedAssetsAfterPackaging` | `DefaultGame.ini` under `[/Script/SGDynamicTextAssetsRuntime.SGDynamicTextAssetSettings]` | `true` | Set to `false` to disable cleanup |

### Platform Support

The `CustomDeploymentHandler` mechanism currently supports one handler per platform target configuration. If the project requires an additional custom deployment handler alongside this one, a composite handler pattern would be needed to chain both handlers.

The handler includes read-only file attribute handling for C# `File.Delete()` compatibility on Windows.

[Back to Table of Contents](../TableOfContents.md)
