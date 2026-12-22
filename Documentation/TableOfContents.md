# SGDynamicTextAssets Plugin Documentation

## Table of Contents

### Getting Started
- [Overview](Overview.md): What the plugin does and core design principles
- [Quick Start Guide](QuickStartGuide.md): Step-by-step setup and first dynamic text asset

### Core Concepts
- [Dynamic Text Assets](Core/DynamicTextAssets.md): USGDynamicTextAsset base class, GUIDs, UserFacingId, versioning
- [Dynamic Text Asset References](Core/DynamicTextAssetReferences.md): FSGDynamicTextAssetRef, resolving, type filters
- [Versioning and Migration](Core/VersioningAndMigration.md): Semantic versioning, MigrateFromVersion, compatibility
- [Asset Bundles](Core/AssetBundles.md): Named bundle groups, property tagging, extraction, runtime loading
- [Validation](Core/Validation.md): FSGDynamicTextAssetValidationResult, custom validation hooks, severity levels
- [UHT Plugin](Core/UhtPlugin.md): Compile-time validation plugin setup, file structure, distribution

### Runtime API
- [Subsystem](Runtime/Subsystem.md): USGDynamicTextAssetSubsystem: loading, caching, async operations
- [Registry](Runtime/Registry.md): USGDynamicTextAssetRegistry: class registration, discovery
- [File Manager](Runtime/FileManager.md): FSGDynamicTextAssetFileManager: file paths, scanning, I/O, serializer registry
- [Blueprint Statics](Runtime/BlueprintStatics.md): USGDynamicTextAssetStatics: Blueprint function library

### Editor Tools
- [Dynamic Text Asset Browser](Editor/DynamicTextAssetBrowser.md): Browsing, creating, duplicating, renaming, deleting, validation, source-control visuals and Revision Control submenu
  - [Property Matrix](Editor/DynamicTextAssetBrowser.md#property-matrix): Open mixed DTA selections, pin columns, open selected rows in DTA editors, Save All and Revert
  - [Tile Status Overlays](Editor/DynamicTextAssetBrowser.md#tile-status-overlays): Source-control badge and unsaved-change star on each tile
  - [Revision Control Submenu](Editor/DynamicTextAssetBrowser.md#revision-control-submenu): Refresh, Mark For Add, Check In, History, Diff Against Depot, Revert
- [Dynamic Text Asset Editor](Editor/DynamicTextAssetEditor.md): Property editing, saving, reverting, Raw View, Revision Control toolbar and status indicator
  - [Source Control Status Indicator](Editor/DynamicTextAssetEditor.md#source-control-status-indicator): Always-visible provider status icon in the toolkit header
  - [Revision Control](Editor/DynamicTextAssetEditor.md#revision-control): Toolbar section with Check Out, Mark For Add, and Revert
- [Reference Viewer](Editor/ReferenceViewer.md): Viewing referencers and dependencies
- [Property Customizations](Editor/PropertyCustomizations.md): FSGDynamicTextAssetRef picker, identity display and multi-object Details behavior
- [Source Control](Editor/SourceControl.md): Tile status badges and the unsaved-change star, Revision Control affordances, automatic status refresh, Diff Against Depot, and author-level auto source control
  - [Source Control Workflow](Editor/SourceControl.md#source-control-workflow): The check out, edit, diff, revert, and check in loop
  - [Tile Status Visuals](Editor/SourceControl.md#tile-status-visuals): Provider badge, unsaved-change star, and tile tooltip
  - [Automatic Status Refresh](Editor/SourceControl.md#automatic-status-refresh): Focus-gain and post-write triggers that keep status current
  - [Diff Against Depot vs Planned Semantic Diff](Editor/SourceControl.md#diff-against-depot-vs-planned-semantic-diff): Interim raw text diff and the later semantic diff
  - [File Manager Auto Source Control (Author Level)](Editor/SourceControl.md#file-manager-auto-source-control-author-level): Automatic checkout, add, and delete on file mutations
  - [Provider Awareness](Editor/SourceControl.md#provider-awareness): Checkout versus modify-in-place handling across providers
  - [Presentation vs Gating](Editor/SourceControl.md#presentation-vs-gating): Provider state for visuals, plugin enum for action enablement

### Serialization and Cooking
- [Serializer Interface](Serialization/SerializerInterface.md): ISGDynamicTextAssetSerializer contract, custom serializer guide
- [JSON Format](Serialization/JsonFormat.md): .dta.json schema, metadata fields, data section
- [XML Format](Serialization/XmlFormat.md): .dta.xml schema, FXmlFile integration
- [YAML Format](Serialization/YamlFormat.md): .dta.yaml schema, fkYAML integration
- [Binary Format](Serialization/BinaryFormat.md): .dta.bin header, compression, content hashes
- [Serializer Extenders](Serialization/SerializerExtenders.md): Extender framework, registry, manifests, automatic discovery
- [Asset Bundle Extenders](Serialization/AssetBundleExtenders.md): Custom bundle storage strategies, built-in extenders, resolution order
- [Cook Pipeline](Serialization/CookPipeline.md): Cook commandlet, cook delegate, flat GUID output, manifest
- [Cook Manifest](Serialization/CookManifest.md): Manifest format, integrity hash, runtime lookups

### Server Integration
- [Server Interface](Server/ServerInterface.md): ISGDynamicTextAssetServerInterface, implementing a backend
- [Server Cache](Server/ServerCache.md): USGDynamicTextAssetServerCache, persistent caching

### Configuration
- [Settings](Configuration/Settings.md): USGDynamicTextAssetSettings, USGDynamicTextAssetSettingsAsset, editor settings

### Testing
- [Automated Tests](Testing/AutomatedTests.md): Unit test coverage, running tests, test dynamic text assets

### Advanced Topics
- [Type Manifest System](Advanced/TypeManifestSystem.md): FSGDynamicTextAssetTypeId, type manifests, server type overrides
- [Error Handling and Debugging](Advanced/ErrorHandlingAndDebugging.md): ESGLoadResult codes, log categories, debugging workflows
- [Async Loading and Threading](Advanced/AsyncLoadingAndThreading.md): Threading model, async pipeline, cache architecture, memory management
- [Custom Serializer Guide](Advanced/CustomSerializerGuide.md): Implementing custom formats, serializer registration, format conversion

### Reference
- [Class Reference](Reference/ClassReference.md): All classes, structs, and enums at a glance
- [File Structure](Reference/FileStructure.md): Plugin directory layout and module organization
- [Commandlets](Reference/Commandlets.md): Cook and validation commandlets, CLI usage
