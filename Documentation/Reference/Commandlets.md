# Commandlets

[Back to Table of Contents](../TableOfContents.md)

## Cook Commandlet

`USGDynamicTextAssetCookCommandlet` converts DTA source files to compressed `.dta.bin` binary files for packaged builds.

### Usage

```bash
UnrealEditor-Cmd.exe <ProjectPath> -run=SGDynamicTextAssetCook [options]
```

### Asset Registry

Validation checks every soft reference against the Asset Registry, so cook and `-validate` modes wait for the full Asset Registry search before validating. No project setup is needed: the plugin's `Config/Engine.ini` adds

```ini
[AssetRegistry]
+CommandletsUsingAR=SGDynamicTextAssetCook
```

to the project's Engine config (a plugin's `Config/{TYPE}.ini` modifies the project's config of that type). That makes the engine start the full search when the commandlet launches, the same way it does for the UE cook and the `DataValidation` commandlet. The engine matches the entry by commandlet name, so the search also starts for `-clean`, which exits without waiting for it.

If the search did not start at launch, because the plugin's `Config/Engine.ini` entry is missing, the search at launch was turned off (`-AssetGatherAll=false`) or the gatherer runs synchronously (`-AssetGatherSync=true`), the commandlet still validates correctly. It logs a Warning and runs a synchronous search instead, and the engine can then save a pruned Asset Registry cache (`Intermediate/CachedAssetRegistry_*.bin`), so the next editor start re-gathers most packages.

### Options

| Flag | Description |
|------|-------------|
| `-output=Path` | Override the output directory, relative to the project directory. Default: `Content/_SGDynamicTextAssetsCooked/`. The pre-cook clean and `-clean` act on this directory only. |
| `-class=Name` | Incremental re-cook of one class, for example `-class=WeaponData` or `-class=UWeaponData`. A leading `U` followed by an uppercase letter is ignored, the comparison is otherwise case-insensitive, and subclasses are not included. For a class whose own name starts with `U` and an uppercase letter (such as `UIThemeData`), pass the name without the C++ prefix. Only that class's `.dta.bin` files and manifest entries are replaced, and every other class's output and manifest entries stay. Stale files of that class are deleted unless the pre-clean is off or `-noclean` is set. The existing manifest must be readable, and when the class has files, a source whose class or Id cannot be read (malformed, a type with no DTA class such as a mistyped TypeId, or an invalid Id) fails the cook, as in a full cook. If the output directory has no manifest yet (a fresh workspace, or after `-clean` or the post-package cleanup), the cook still succeeds with a Warning and writes a manifest that lists only that class, so run a full cook first. Carried-over output keeps the cook settings it was made with, so run a full cook after changing them. A class that matches no files cooks and deletes nothing. With `-validate`, only the files readable as that class are validated and nothing is cooked or deleted. Unlike a `-class` cook, `-validate -class` skips sources whose class or Id cannot be read, so run `-validate` without `-class` to catch everything a `-class` cook can fail on. See [Cook Pipeline](../Serialization/CookPipeline.md#class-filtered-cooks). |
| `-validate` | Runs [plugin and engine validation](#dta-validation) without binary output. Checks all files unless `-class` is supplied, in which case only files readable as that class are checked and unreadable sources are skipped. |
| `-clean` | Clean-only mode: deletes root-level `.dta.bin` files and the entire `_Generated/` directory in the output directory, the default or `-output`, without cooking. Refuses protected locations such as the DTA source root. Mutually exclusive with `-validate` |
| `-noclean` | Skips pre-cook directory cleaning. Use for build machines that reuse cooked output for faster iterative builds |

### DTA Validation

Use `-run=SGDynamicTextAssetCook -validate` to check DTA rules without cooking. This mode, the cook commandlet's normal validation pass and the automatic DTA cook all use `EDataValidationUsecase::Commandlet`. For each successfully deserialized DTA, plugin checks run first, then `IsDataValid()` and enabled project editor validators. Engine errors fail validation just like plugin errors. Warnings alone pass and are not listed for passing files.

The cook commandlet requires the Asset Registry module before validation starts. During per-object validation, check the log for **Skipping project validators**. The bridge logs this warning if `GEditor`, `UEditorValidatorSubsystem` or the registry is unavailable, or if the registry is still loading after a wait. Plugin checks and direct `IsDataValid()` still run. A completed registry scan does not guarantee that all validators have registered. See [Validator Availability](../Core/Validation.md#validator-availability).

`-run=SGDynamicTextAssetValidation` checks for broken DTA references in Blueprints and DTA files, not per-DTA validation rules. Unreal's `-run=DataValidation` does not discover loose DTA files.

### Examples

```bash
# Cook all dynamic text assets with default settings
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook

# Validate all dynamic text assets (CI/CD check, no binary output)
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -validate

# Cook to a custom output directory
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -output=Saved/Cooked/DynamicTextAssets

# Re-cook only weapon dynamic text assets, keeping every other class's output
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -class=UWeaponData

# Clean cooked directory without cooking (CI/CD cleanup step)
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -clean

# Clean a custom output directory only
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -clean -output=Saved/Cooked/DynamicTextAssets

# Cook without pre-clean (iterative build machine reuse)
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -noclean
```

### Output

```
{OutputDirectory}/
  {GUID1}.dta.bin
  {GUID2}.dta.bin
  ...
  _Generated/
    dta_manifest.bin
    DTA_{FrameworkKey}_Extenders.dta.bin
    _TypeManifests/
      {RootTypeId}.json
```

### Return Codes

- **0**: Success
- **1**: Failure: validation errors, cook failures, a failed or refused pre-cook clean, or, with `-clean`, a failed delete or a refused protected target

In cook mode every file is validated before the output directory is cleaned, so a validation failure leaves the previous output in place.

### Notes

- The editor packaging flow (File > Package Project) uses a cook delegate that calls the same `FSGDynamicTextAssetCookUtils` functions automatically. The commandlet is for CI/CD pipelines and manual use.
- Cook and `-validate` modes first wait for the Asset Registry search to complete, so soft-reference validation sees every asset, including engine content. See [Asset Registry](#asset-registry). Expect a few extra seconds on large projects. `-clean` skips the wait.
- The commandlet uses `USGDynamicTextAssetSettings::DefaultCompressionMethod` from project settings.
- The manifest includes a SHA-1 integrity hash over the entries array.

## Format Version Commandlet

`USGDynamicTextAssetFormatVersionCommandlet` validates and migrates file format versions across all DTA files. Use this when updating the plugin to a version that changes the serializer file format structure.

### Usage

```bash
UnrealEditor-Cmd.exe <ProjectPath> -run=SGDynamicTextAssetFormatVersion [options]
```

### Options

| Flag | Description |
|------|-------------|
| `-validate` | Scan all DTA files and report version mismatches. Minor mismatches are warnings, major mismatches are errors. Does not modify any files. Default mode if no flag specified. |
| `-migrate` | Scan all DTA files, run `MigrateFileFormat()` and `UpdateFileFormatVersion()` on any files with outdated format versions, and re-save them. |

### Examples

```bash
# Validate all files against current serializer versions
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetFormatVersion -validate

# Migrate all outdated files to current format versions
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetFormatVersion -migrate
```

### Return Codes

- **0**: Success (validate found no major mismatches, or migrate completed without failures)
- **1**: Failure (validate found major mismatches, or migrate had failures)

### Static API

The commandlet exposes static utility functions that can be called from editor code:

```cpp
// Scan all files and return per-file validation results
static void ValidateAllFiles(TArray<FSGFormatVersionValidationResult>& OutResults);

// Migrate all outdated files
static void MigrateAllFiles(TArray<FSGFormatVersionMigrationResult>& OutResults);

// Migrate a single file
static bool MigrateSingleFile(const FString& FilePath, FString& OutError);
```

### Editor Integration

On editor startup, the plugin automatically scans project files via the async scan subsystem. If a major format version mismatch is detected, a dialog prompts the user to run migration. This uses the same static API as the commandlet.

---

## CI/CD Integration

For CI/CD pipelines, combine the commandlet with your build process:

```bash
# Step 1: Validate file format versions
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetFormatVersion -validate
if %ERRORLEVEL% NEQ 0 exit /b 1

# Step 2: Validate dynamic text asset data (catches data errors early)
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -validate
if %ERRORLEVEL% NEQ 0 exit /b 1

# Step 3: Cook dynamic text assets
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook
if %ERRORLEVEL% NEQ 0 exit /b 1

# Step 3: Proceed with normal UE build/cook/package
```

For build machines that reuse cooked output across runs, use `-noclean` to skip pre-cook cleaning:

```bash
# Iterative build: skip pre-clean for faster cooks
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -noclean
```

To clean up cooked files after a build pipeline completes (e.g., disk cleanup):

```bash
# Post-build cleanup
UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -clean
```

The validation step is optional but recommended as it catches data errors before the full build process.

[Back to Table of Contents](../TableOfContents.md)
