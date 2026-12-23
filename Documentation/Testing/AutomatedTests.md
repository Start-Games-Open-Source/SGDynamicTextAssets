# Automated Tests

[Back to Table of Contents](../TableOfContents.md)

## Overview

The plugin includes a comprehensive suite of unit tests built on Unreal's Automation Framework. Tests cover core types, serialization (JSON, binary, XML, YAML), file management, type registration, provider interfaces, hard reference validation, and Blueprint statics.

## Running Tests

1. Open **Window > Developer Tools > Session Frontend**.
2. Go to the **Automation** tab.
3. Expand **Plugins > StartGames** and select the **SGDynamicTextAssets** subtree.
4. Click **Start Tests**. The full run must select at least one test.

From the editor console or `UnrealEditor-Cmd` use `Automation RunTests StartsWith:Plugins.StartGames.SGDynamicTextAssets`. Update saved filters by replacing the leading `SGDynamicTextAssets.` with `Plugins.StartGames.SGDynamicTextAssets.`. There are no aliases under the old root.

Some former leaves now run as named cases within one test. For example, `Runtime.Serialization.JsonSerializer.ValidateStructure.Inputs` runs valid, missing-field, unparseable, empty and GUID-type inputs. To rerun a failed case, select its grouped test; the failure identifies the input. If an old exact selector no longer matches, look under the feature rather than relying on its old parent. For example, all three formats' explicit and missing version reads now run under `Editor.FormatVersion.ReadFormatVersion.ExplicitAndMissing`, not the individual format branches. The full plugin selector has not changed.

To compare full-suite time on a single worker, measure the interval from `Sending StartTestSession` to `Sending StopTestSession` in the controller log. Record startup and discovery separately. Per-test durations omit gaps between tests.

## Test Location

All plugin automation tests and fixtures live in the Editor-only `SGDynamicTextAssetsTests` module.

```
Source/SGDynamicTextAssetsTests/Private/Tests/
  SGDynamicTextAssetUnitTest.h                    # Minimal concrete subclass for testing
  SGDTAXmlUnitTest.h                 # Base test class for XML serializer tests
  SGDTAYamlUnitTest.h                # Base test class for YAML serializer tests
  SGDTAVersionTests.cpp
  SGDTAValidationResultTests.cpp
  SGDTADataValidationTests.cpp
  SGDTADataValidationTestTypes.h     # Test DTA and editor validator
  SGDTARefTests.cpp
  SGDTAJsonSerializerTests.cpp
  SGDTABinarySerializerTests.cpp
  SGDTAXmlSerializerTests.cpp
  SGDTAYamlSerializerTests.cpp
  SGDTAFileManagerTests.cpp
  SGDTACookManifestTests.cpp
  SGDTACookGateTests.cpp
  SGDTACookUtilsTests.cpp
  SGDTAStaticsTests.cpp
  SGDTATypeIdTests.cpp
  SGDTATypeManifestTests.cpp
  SGDTATypeRegistryTests.cpp
  SGDTAProviderTests.cpp
  SGDTARegistryRegistrationTests.cpp
  SGDTASubsystemClassResolutionTests.cpp
  SGDTAHardReferenceTests.cpp
  SGDTASerializerRegistryTests.cpp
  SGDTAServerNullInterfaceTests.cpp
```

## Test Data Objects

### USGDynamicTextAssetUnitTest

`USGDynamicTextAssetUnitTest` is a minimal concrete subclass used by general-purpose tests:

```cpp
/**
 * Minimal concrete subclass of USGDynamicTextAsset for unit testing.
 * Editor-only, not exposed to Blueprint.
 */
UCLASS(NotBlueprintable, NotBlueprintType, MinimalAPI, Hidden)
class USGDynamicTextAssetUnitTest : public USGDynamicTextAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere)
    float TestDamage = 0.0f;
    UPROPERTY(EditAnywhere)
    FString TestName;
    UPROPERTY(EditAnywhere)
    int32 TestCount = 0;
};
```

### USGDynamicTextAssetXmlUnitTest

`USGDynamicTextAssetXmlUnitTest` is a base test class used by XML serializer tests. Provides helper utilities for constructing XML test fixtures and validating XML output.

### USGDynamicTextAssetYamlUnitTest

`USGDynamicTextAssetYamlUnitTest` is a base test class used by YAML serializer tests. Provides helper utilities for constructing YAML test fixtures and validating YAML output via fkYAML integration.

## Test Coverage

### SGDynamicTextAssetVersionTests

Construction, `ParseString`, `ToString`, comparison operators, `IsCompatibleWith`, clamping behavior.

### SGDynamicTextAssetValidationResultTests

Entry routing by severity, `AddError`/`AddWarning`/`AddInfo`, `HasErrors`/`HasWarnings`/`HasInfos`, `IsEmpty`, `IsValid`, `GetTotalCount`, `Append`, `Reset`, `ToFormattedString`.

### SGDTADataValidationTests

`Plugins.StartGames.SGDynamicTextAssets.Editor.DataValidation` contains seven tests for [engine data validation](../Core/Validation.md#validation-flow):

| Test | Coverage |
|------|----------|
| `Bridge.SeverityMapping` | Engine severities, issue origin, `Invalid` without an error and `NotValidated` without issues. |
| `Bridge.ProjectValidatorBlocks` | A native test validator fails or passes the test DTA and declines another DTA class. |
| `Bridge.FallbackWithoutSubsystem` | A missing validator subsystem logs a warning and preserves the direct `IsDataValid()` error. |
| `ReverseAdapter.ReportsPluginValidation` | Direct `IsDataValid()` reports a plugin failure and accepts a valid DTA. |
| `ReverseAdapter.GuardPreventsDuplicates` | A plugin error appears once alongside an independent engine error. |
| `Usecase.PerTrigger` | In-memory write preparation passes `Save`; file validation passes `Manual` and `Commandlet`. |
| `Changelist.PreSubmit` | A hand-built changelist passes `PreSubmit` to each modified DTA, retains an earlier failure after a valid file, ignores deleted and non-DTA files, and passes with only valid DTAs. |

Only the last two tests create temporary files. The changelist test calls the plugin validator directly, not a live source-control provider or the submit UI. The test validator declines all objects by default. `Bridge.ProjectValidatorBlocks`, `Usecase.PerTrigger` and `Changelist.PreSubmit` use the production bridge, which enumerates **all enabled validators**. Project rules that accept transient DTAs can affect these tests. See [Project Editor Validators](../Core/Validation.md#project-editor-validators).

### SGDynamicTextAssetRefTests

`IdLifecycle` checks default state, `SetId`, construction with an ID, and `Reset`. `EqualityAndHash.ById` checks both comparison operators on same, different and default refs, and equal hashes for the same ID.

### SGDynamicTextAssetJsonSerializerTests

`ValidateJsonStructure`, `ExtractClassName`, `ExtractGuid`, `ExtractVersion`, serialization/deserialization roundtrip.

### SGDynamicTextAssetBinarySerializerTests

Header reading, `JsonToBinary`/`BinaryToJson` roundtrip, compression method roundtrips (Zlib, Gzip, LZ4, None), content hash verification, `ExtractGuid`, `IsValidBinaryData`.

### SGDynamicTextAssetXmlSerializerTests

XML serialization/deserialization roundtrip, schema validation, element and attribute mapping, nested property handling, XML declaration and encoding verification.

### SGDynamicTextAssetYamlSerializerTests

YAML serialization/deserialization roundtrip, fkYAML integration, scalar and sequence mapping, flow vs block style handling, multi-document support.

### SGDynamicTextAssetFileManagerTests

`SanitizeUserFacingId`, `ExtractUserFacingIdFromPath`, `IsDynamicTextAssetFile`, `GetDynamicTextAssetsRootPath`, `BuildFilePath`, `ReadRawFileContents` for both JSON and binary files, cooked path helpers.

### SGDynamicTextAssetCookManifestTests

Content hash written on save, content hash validates on load, tamper detection, missing hash rejection, deterministic hash output, byte-identical output regardless of entry insertion order with entries stored in ascending Id order, full roundtrip (save/load/query).

### SGDTACookUtilsTests

Cook pipeline safety in `FSGDynamicTextAssetCookUtils`. The tests write and delete only inside `Saved/SGDynamicTextAssetTests/CookUtils/`; the refusal test passes real protected directories, which are refused before anything is deleted, and no test touches `Content/_SGDynamicTextAssetsCooked`. Covered: `CleanCookedDirectory(OutputDirectory)` deletes only the given directory's cooked files; it leaves unrelated files and nested `.dta.bin` files in the target alone; it refuses the DTA source root, a directory inside it, the source root spelled with a duplicate slash before its root segments, a parent of the project, the internal files root, `ProjectContentDir`, `ProjectDir`, both of those with a trailing `/.`, the source root with a trailing dot or space, and a path with an uncollapsible `..` above the drive root, without deleting anything; the cook path's pre-clean empties the directory it cooks into; a class filter with no matches deletes nothing, with the pre-clean setting forced on for the test; on Windows, a read-only `.dta.bin` makes the clean return false; a refused pre-clean aborts the cook with an error; the cooked directory is in `DirectoriesToAlwaysStageAsUFS` from config alone (the plugin's `Config/Game.ini`); a validation failure in `CookDynamicTextAssetFiles` fails the cook and leaves the previous output unchanged even with the pre-clean enabled; and a well-formed but unresolved TypeId is reported by value ("does not resolve to a registered DTA class") instead of "Empty type field" for `.dta.json`, `.dta.xml` and `.dta.yaml`.

The `CookUtils.ClassFilter.*` tests cover class-filtered (incremental) cooks, in the same temp folder: the merge carries over another class's entry with its ClassName, UserFacingId and AssetTypeId unchanged and leaves its binary alone; it drops another class's entry whose binary is missing; an Id re-cooked under the filtered class after being listed under another class appears once, with the new values; a filtered-class entry that was not re-cooked is dropped, and its binary is deleted only when stale deletion is requested, while the re-cooked binaries survive in both modes; an Id listed under both the filtered class and another class keeps its binary and the other class's entry in either entry order; an Id listed twice under another class is carried over once, as its last entry; the class match ignores case and a leading `U` followed by an uppercase letter on either name, keeps a `U` followed by a lowercase letter (`UnitData`), rejects a longer name, and the merge uses the same match; source selection keeps the filtered class's file and every unreadable file (an unresolved TypeId, a mistyped type value that names no class, a type value that names a class that is not a DTA class, malformed JSON), skips the file of another existing DTA class when selecting either of two classes, and selects nothing when no file of the class matched; a filtered cook with a readable manifest and the pre-clean on leaves another class's binary and the manifest byte-identical (it cooks an empty source list, so it stops before the cook pass); a filtered cook of a real source (the first registered DTA class whose default file validates, or a logged skip when there is none) merges and saves the manifest in both stale modes, carrying over the other class's entry and dropping the stale one, and deletes the stale binary only when cleaning; a filtered cook with the pre-clean on refuses a protected output directory, and the merge refuses stale deletion there; and a filtered cook with an unreadable existing manifest (one flipped byte, so the content hash fails) returns false with an error and leaves the manifest file byte-identical.

The `CookUtils.TypeManifestCopy.*` tests cover `CopyTypeManifestsToCookedOutput`, in the same temp folder: it writes the base root's manifest as `_TypeManifests/{RootTypeId}.json`, which loads with the registry's root TypeId; a directory blocking that file makes it return false with exactly one error naming the root class, and the blocking directory is left alone; a file in place of the `_TypeManifests` directory makes it return false with exactly one error; and a real cook (the first registered DTA class whose default file validates, or a logged skip) with that file blocked returns false with the copy failure as its only error. `ClassFilter.CookMergesAndSavesManifest` also checks that its cooks copy the root type manifest to `_Generated/_TypeManifests`.

### SGDTACookGateTests

The automatic cook gate (`FSGDynamicTextAssetCookUtils::ShouldRunAutomaticCook`): multi-process cook (MPCook) workers and DLC cooks skip, single-process and director by-the-book cooks run, and single-process cook-on-the-fly runs. Run cases check that the reason names the cook type and process type. A table test asserts the expected decision and a non-empty reason for every reported combination, plus the never-reported values (`AllMPCook`, `ECookType::Unknown`, `ECookingDLC::Unknown`), which run.

### SGDynamicTextAssetStaticsTests

`IsValidDynamicTextAssetRef`, `SetDynamicTextAssetRefById`, `ClearDynamicTextAssetRef`, `MakeDynamicTextAssetRef`, `IdToString`/`StringToId`, `GetDynamicTextAssetRefUserFacingId`, validation-result severity queries, entry arrays and formatted text.

### SGDynamicTextAssetTypeIdTests

`FSGDynamicTextAssetTypeId` construction, validity checks, equality and inequality operators, hashing for use in `TMap`/`TSet`, serialization to and from strings.

### SGDynamicTextAssetTypeManifestTests

Manifest load/save roundtrip, entry addition and removal, type resolution by class name, manifest merging, duplicate entry handling.

### SGDynamicTextAssetTypeRegistryTests

Class registration and unregistration, instantiable vs non-instantiable class filtering, class hierarchy traversal, subclass enumeration, registry reset behavior.

### SGDynamicTextAssetProviderTests

`ISGDynamicTextAssetProvider` interface implementation, asset ID, user-facing ID and version roundtrips, default version components and migration, plus registry admission and rejection cases.

### SGDTARegistryRegistrationTests

The registry exists once the engine has initialized (`GEngine` and `USGDynamicTextAssetRegistry::Get()` are non-null), and the documented class registration sequence works for an independent root (a class implementing `ISGDynamicTextAssetProvider` directly): register, verify it is valid and listed as a registered base class, unregister, verify it is gone. The pre-engine-init crash is not automated because `GEngine` cannot be safely nulled inside a running editor.

### SGDynamicTextAssetHardReferenceTests

`PropertyAndProviderCases` checks the runtime property validator on clean, hard-reference, soft-reference and provider classes, including diagnostic text and the suggested soft pointer replacement. The null-class expected error remains a separate test.

### SGDynamicTextAssetSerializerRegistryTests

Multi-format serializer registration, extension-based routing (`.dta.json`, `.dta.bin`, `.dta.xml`, `.dta.yaml`), serializer lookup by format, duplicate registration handling, unregistration.

### SGDynamicTextAssetServerNullInterfaceTests

Null server interface no-op behavior, all interface methods return expected defaults, delegate firing on simulated operations, safe usage when no server is configured.

## Conventions

- **Test class naming**: `FClassName_FunctionName_ExpectedBehavior`
- **Test path**: `Plugins.StartGames.SGDynamicTextAssets.Module.Class.Function`
- **Guard**: `Editor.DataValidation` uses `#if WITH_DEV_AUTOMATION_TESTS`; other suites may use `#if WITH_AUTOMATION_WORKER`.
- **Test flags**: `EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter`

[Back to Table of Contents](../TableOfContents.md)
