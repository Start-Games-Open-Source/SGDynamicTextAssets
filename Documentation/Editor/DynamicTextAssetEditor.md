# Dynamic Text Asset Editor

[Back to Table of Contents](../TableOfContents.md)

## Overview

The Dynamic Text Asset Editor (`FSGDynamicTextAssetEditorToolkit`) is a standalone window for editing a single dynamic text asset's properties.
It provides a Details panel for property editing, a Raw View for inspecting the on-disk file content, a toolbar with save, copy, and source-control actions, and an always-visible source-control status indicator in the window header.

## Opening the Editor

- **Double-click** a dynamic text asset in the browser.
- **Context menu > Open** in the browser.
- **Open Editor** button on an `FSGDynamicTextAssetRef` property picker.
- **Open Selected** on the Property Matrix toolbar, for each selected row.

The editor deduplicates windows: if an editor is already open for a file, it will be focused instead of opening a duplicate.

The single editor has no Property Matrix toolbar button. To open a matrix, use **Edit in Property Matrix** from the DTA browser context menu, the browser toolbar, or the `SGDTA.PropertyMatrix <path>` developer console command. The browser toolbar currently opens one or more selected DTAs, although its intended policy is to require multiple selections. The engine's Property Matrix button is hidden in this editor's Details panel.

## Layout

### Info Bar

Displayed at the top of the editor window:

- **Top Row**: Parent class hyperlink. Clicking the class name opens the corresponding C++ source file.
- **Bottom Row**: A copy button followed by the `FSGDynamicTextAssetId` displayed in monospace font.
  Clicking the copy button copies the ID string to the clipboard.

### Source Control Status Indicator

A standalone source-control status icon lives in the top-right of the toolkit header, alongside the "File Type: <format>" text, its help "?" icon, and the "Version: X" line. Because it is part of the toolkit header rather than a tab, it is **always visible regardless of which tab (Details or Raw View) is active**.

- It renders the active provider's own status icon for the file, matching the browser tile badge. See [SourceControl.md](SourceControl.md) for the shared per-provider presentation and badge-drawing model.
- On hover it shows the provider's status tooltip (from `ISourceControlState::GetDisplayTooltip()`).
- It **self-collapses (shows nothing)** for a clean / up-to-date file, an untracked file, or when source control is disabled.
- Its status updates automatically as the file's source-control state changes; see [SourceControl.md](SourceControl.md) for the automatic status refresh triggers.

![Screenshot of the toolkit header showing the File Type / Version text with the source-control status icon to its right.](images/SCCDTAToolkitStatus.png)

### Identity Section

Displayed below the info bar using `FSGDTADetailCustomization`:

- **DynamicTextAssetId**: Read-only, with a copy button to copy to clipboard.
- **UserFacingId**: Read-only display (rename through the browser), with a copy button.
- **Version**: Formatted as `Major.Minor.Patch`, read-only, with a copy button.

### Details Tab

A standard Unreal `IDetailsView` showing all UPROPERTY fields defined on the dynamic text asset subclass.
Properties are organized by category and support all standard property editor features (sliders, color pickers, asset pickers, etc.).

### Raw View Tab

The Raw View tab is stacked with the Details tab. Click the tab header to switch between them.
It shows the **actual on-disk file content** (not the in-memory editor state).

Components:

- **Identity Block** (`SSGDynamicTextAssetIdentityBlock`): Displayed at the top in a bordered box.
  Shows DynamicTextAssetId, UserFacingId, and Version as read-only fields.
- **Notice Banner**: Yellow warning text reading *"If any changes are not saved they will not show up here."*
  Reminds the user that Raw View reflects the disk state, not unsaved editor changes.
- **Text Display**: A read-only `SMultiLineEditableTextBox` with monospace font (size 10) and always-visible scrollbars.
  Displays the full file content as stored on disk.
- **Copy Button**: Floating in the top-right corner. Copies the displayed text to the clipboard.
- **Refresh Button**: Floating next to the Copy button. Re-reads the file from disk and updates both the text display and identity properties. Wired to `FSGDynamicTextAssetEditorToolkit::RefreshRawView()` via the `OnRefreshRequested` delegate.

The Raw View **auto-updates when the file is saved**. After a successful save, `RefreshRawView()` is called to reload the disk content. Users can also manually refresh at any time using the Refresh button.

The Raw View can also be opened in a sidebar panel (`.SetCanSidebarTab(true)`).

### Toolbar

| Button | Action |
|--------|--------|
| **Save** | Validates and saves the dynamic text asset to its file |
| **Copy Raw** | Copies the serialized file content to the clipboard |
| **Reference Viewer** | Opens the Reference Viewer for this asset |
| **Show in Explorer** | Opens the file location in the OS file browser |

Protection against losing unsaved changes is handled by the close-time confirmation prompt (see [Unsaved Changes Tracking](#unsaved-changes-tracking)), not by a toolbar button.

### Revision Control

When source control is enabled, the toolbar adds a separate **Revision Control** section after the buttons above. The whole section is **omitted entirely (not greyed out) when source control is disabled**, mirroring how the browser hides its source-control submenu. It contains, in order, up to three buttons. Each button's enabled state updates live as the file's source-control status changes, without reopening the toolbar. For the shared per-provider model and automatic status refresh, see [SourceControl.md](SourceControl.md).

- **Check Out**: Shown **only on providers that use a checkout / lock model** (Perforce, Subversion). It is **omitted entirely, not merely disabled**, on modify-in-place providers such as Git, where there is nothing to check out. Enabled when the file is tracked but not currently checked out. On success it shows a toast (`Checked out file from source control.`).
- **Mark For Add**: Shown on **every provider** (including Git). Enabled **only when the file is untracked** (not in source control), matching the browser Mark For Add condition. On invoke it marks the file for add and shows a toast (`Marked file for add in source control.` on success).
- **Revert**: Shown on every provider. Enabled **only when the file has actual local changes** (marked for add, or locally modified); a clean checked-out-but-unmodified file does not enable it. On invoke it opens a confirmation dialog (titled "Revert File", message "Revert <filename>? This discards all local changes and cannot be undone."). If confirmed, it reverts the file to the depot version, reloads the editor from disk so the Details and Raw views show the reverted content with the dirty star cleared and no save prompt, and shows a toast (`Reverted file to the depot version.` on success).

![Screenshot of the toolbar Revision Control section on a checkout provider showing Mark For Add, and Revert.](images/SCCDTAToolkitToolbar.png)
*Checkout would show up in an appropriate Revision Control Provider like Perforce. This screenshot is from using GitHub.*

## Save Workflow

When the Save button is clicked:

1. **Validate**: `Native_ValidateDynamicTextAsset()` runs built-in and custom validation. Errors prevent the save. Warnings ask whether to save anyway.
2. **Serialize**: The registered serializer converts the object to its file format.
3. **Migrate format**: If the file was loaded with an older file format version of the same major version, the output is upgraded to the serializer's current version. A failed migration prevents the save.
4. **Source control check**: If source control is enabled and another user has the file checked out, a dialog explains why and the save stops.
5. **Write**: `FSGDynamicTextAssetFileManager::WriteRawFileContents()` checks out the file when source control is enabled, then writes to disk.
6. **Update project manifest**: The file's serializer format and file format version are recorded in the project manifest.
7. **Update Raw View**: If the Raw View tab is open, its content refreshes to reflect the new file.
8. **Mark clean**: The unsaved changes indicator is cleared.

A failed save at any step leaves the file unchanged and keeps the edits unsaved.

## Unsaved Changes Tracking

The editor implements `FNotifyHook` to detect property changes.
When any UPROPERTY is modified through the Details panel, the editor is marked dirty.
A visual indicator shows that unsaved changes exist.
Closing a dirty asset tab keeps its edits in memory. Quitting Unreal Editor prompts you to save or discard pending edits from both open and closed tabs.

## File Rename Notification

Renaming a file in the browser also moves its unsaved edits to the new path, even if you closed the asset tab. Rename does not save those edits. Reopen the renamed file to continue editing, or save it under its new name in the shutdown dialog.

## File Deletion Notification

A successful browser deletion discards any pending edits for that file and closes its asset tab if open. The shutdown dialog will not offer to save the deleted file. If deletion fails, the tab and edits are retained.

## Static Helper Methods

The toolkit provides several static helper methods for managing editor instances:

- `OpenEditor()`: Opens or focuses an editor for a given file path and class.
- `OpenEditorForFile()`: Opens or focuses an editor, resolving the class from the file.
- `NotifyFileRenamed()`: Moves the open editor or closed tab's pending edits to the destination path.
- `NotifyFileDeleted()`: Discards pending edits and detaches the open editor after a successful delete.
- `HasOpenEditorWithUnsavedChanges()`: Checks both open editors and the closed-tab cache for the given path.
- `SaveOpenEditor()`: Saves pending edits for that path without reopening the tab. A failed save retains the edits and returns `false`.

## Undo/Redo

The toolkit implements `FEditorUndoClient`. The `PostUndo()` and `PostRedo()` callbacks mark the editor as dirty when undo/redo operations affect the edited object. The undo client is registered with `GEditor` during toolkit initialization and unregistered during destruction.

## Window Deduplication

The editor module's open-instance registry owns the shared DTA object and dirty state, keyed by the normalized absolute editor path. The matrix and single editor acquire the same object for a file. A static `OPEN_EDITORS` compatibility facade tracks live windows by normalized path; it is not the owner of the DTA object.

- Opening a file already shown in a single editor focuses that window.
- Reopening a matrix for the same set of normalized file paths focuses that matrix.
- `NotifyFileRenamed()` updates registry path identity and the live editor presentation.
- `NotifyFileDeleted()` removes the registry entry and closes or detaches affected editor views after a successful delete.
- Dirty edits remain in the registry after a window closes. The `DIRTY_OBJECT_CACHE` compatibility facade exposes this state to older callers; it is not a separate dirty-object cache.

## Editor Proxy Pattern

`USGDynamicTextAssetEditorProxy` is a transient `UObject` created per editor window to bridge JSON files to `FAssetEditorToolkit`, which requires a `UObject` as the edited asset.

The proxy carries:
- `FilePath`: Path to the source `.dta.json` file
- `DynamicTextAssetClass`: Weak reference to the UClass
- `AssetTypeId`: The `FSGDynamicTextAssetTypeId` for the asset type

Created via `USGDynamicTextAssetEditorProxy::Create()`, the proxy lives in the transient package and is destroyed when the editor closes. The editable DTA object is acquired from the open-instance registry and can also be held by the Property Matrix.

## Property Matrix

The Property Matrix is a separate editor window for comparing and editing several DTAs. Its grid, **Pinned Columns** tree and **Details** view share the same registry instances used by this editor. Editing or saving a DTA from either window updates the other window's values and dirty state. The matrix toolbar's **Open Selected** button opens or focuses this editor for each selected row, showing any unsaved matrix edits.

The matrix offers **Save All**, **Save Selected**, **Revert Selected** and **Revert All**. Revert confirms the number of dirty files before reloading them from disk. Save All prepares all dirty rows first, reports validation errors and warnings together, then performs one source-control preflight and batch checkout. Files that cannot save remain dirty while other eligible files may save. The result notification reports **Saved X of Y** and provides **View details** for per-file outcomes and reasons. Files read-only on disk are handled in one Make Writable, Skip or Cancel dialog. Cancel does not undo checkouts already completed during the earlier source-control preflight. Read-only content-root detection is not implemented yet; the write-permission check currently handles the on-disk read-only attribute only. Each file saves through its own serializer, so mixed JSON, XML and YAML selections retain their formats.

The matrix's grid uses the engine's mixed-class rules. Every DTA gets a row, and a cell is empty when a row's class does not define that column's property. The selected rows are edited together in Details and Pinned Columns; with no selection, both views target all rows. Identity fields remain read-only, and a multi-object identity display uses **Multiple values** when selected values differ.

For browser entry points, default columns, large-selection behavior and skipped-file reasons, see [Dynamic Text Asset Browser](DynamicTextAssetBrowser.md#property-matrix). The matrix has one shared Unreal undo and redo stack with this editor, not a separate history per window.

[Back to Table of Contents](../TableOfContents.md)
