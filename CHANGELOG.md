# Changelog

## 1.4.0

### Added

- Added [engine data validation](Documentation/Core/Validation.md#when-validation-runs) for DTA saves, browser validation, cooks and changelist pre-submit, including `IsDataValid()` and enabled project validators. **Behavior change:** Project validators with catch-all `CanValidateAsset` rules now see transient DTAs. Engine errors now block DTA saves and fail cook validation. Addresses [issue #6](https://github.com/Start-Games-Open-Source/SGDynamicTextAssets/issues/6).

## 1.3.0

### Added

- Added the DTA Property Matrix for bulk editing selections across asset classes and JSON, XML or YAML formats. The matrix shares editor instances, dirty state, save and revert behavior with single-asset editors. See [Property Matrix](Documentation/Editor/DynamicTextAssetBrowser.md#property-matrix). Addresses [issue #25](https://github.com/Start-Games-Open-Source/SGDynamicTextAssets/issues/25).
- Added **Edit in Property Matrix** to the DTA browser context menu and toolbar, and the `SGDTA.PropertyMatrix <path>` developer console command.
- Added **Save All**, **Save Selected**, **Revert Selected** and **Revert All** to the matrix. Save All reports validation errors and warnings in one dialog grouped by file, runs one source-control preflight and batch checkout, and resolves files that are read-only on disk in one Make Writable, Skip or Cancel dialog. Saving is partial-success, and the result notification reports **Saved X of Y** with per-file details.
- Added a close prompt for matrices with unsaved DTAs that offers Save All, Revert or Cancel.
- Added **Open Selected** to the matrix toolbar. It opens each selected row in its own DTA editor, or focuses the editor already open for it, and the editor shows the matrix's unsaved edits. Opening more than 10 DTAs asks for confirmation, as the browser's Open action does.
- Added multi-object support to the plugin's property customizations (DTA reference, asset type ID, class ID, serializer format and DTA ID), so the matrix Details view edits every selected DTA. Identity fields stay read-only and show **Multiple values** when they differ.
- Added Property Matrix automation tests under `Plugins.StartGames.SGDynamicTextAssets.Editor.PropertyMatrix`.

### Changed

- A DTA open in a single editor and in a Property Matrix now shares one in-memory object. Edits, dirty state, saves, reverts, renames, deletes, format conversions, and undo and redo stay consistent across both windows.
- The editor shutdown dialog lists each unsaved DTA once, even when it is dirty in both a single editor and a matrix.
- The single DTA editor hides the engine's Property Matrix button in its Details panel. Open a matrix from the DTA browser instead.
- `SGDynamicTextAssetsEditor` now lists `UnrealEd` as a public dependency because its public toolkit headers include `UnrealEd` types. Modules that depend on `SGDynamicTextAssetsEditor` receive it transitively.

### Known limitations

- The browser toolbar enables **Edit in Property Matrix** for one or more selected DTAs. The intended rule requires two or more.
- Save writability checks use only the file's on-disk read-only attribute.
