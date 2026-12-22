// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "EditorUndoClient.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "UObject/ObjectKey.h"

class FPropertyPath;
class FReply;
class FSGDTAOpenInstanceHandle;
class IDetailsView;
class IPropertyTable;
class IPropertyTableColumn;
class SDockTab;
class SSGDTAPropertyMatrixPinTree;
class UClass;
class FProperty;
class UObject;
enum class ESGDTAOpenInstanceChange : uint8;
struct FPropertyChangedEvent;

/**
 * Hosts shared DTA registry objects in the public PropertyEditor table and selection details view.
 * The transient proxy identifies the standalone toolkit; matrix rows remain owned by the registry.
 *
 * I figured this would be easier/better than trying to force the engine's property matrix to work with DTA's.
 * Allows for full customization and control of how things are displayed
 * (and for me to later on add extendable functionality to it).
 */
class SGDYNAMICTEXTASSETSEDITOR_API FSGDTAPropertyMatrixToolkit
    : public FAssetEditorToolkit
    , public FEditorUndoClient
{
public:
    /** Creates an uninitialized toolkit; OpenPropertyMatrix owns window creation. */
    FSGDTAPropertyMatrixToolkit();

    /** Releases registry acquisitions and delegate subscriptions during teardown. */
    virtual ~FSGDTAPropertyMatrixToolkit();

    /** Opens the requested path set, returning one path and reason string for each file skipped. */
    static TArray<FString> OpenPropertyMatrix(const TArray<FString>& FilePaths);

    /**
     * Finds the deepest class that is a base of every supplied class without constructing objects.
     * Returns the DTA base class for an empty or unrelated set.
     */
    static UClass* ResolveSharedBaseClass(const TArray<UClass*>& Classes);

    /**
     * Selects supported inline-editable properties declared below USGDynamicTextAsset in declaration order.
     * The permission callback keeps selection independent of the property-table and Slate widgets.
     */
    static TArray<FProperty*> GetDefaultPinnedProperties(
        UClass* PrimaryClass,
        TFunctionRef<bool(const FProperty*)> PropertyPermissionFilter);

    /** Returns the stable toolkit identifier used by editor services. */
    virtual FName GetToolkitFName() const override;

    /** Returns the base label used by the standalone editor host. */
    virtual FText GetBaseToolkitName() const override;

    /** Builds the live row count, shared-base label and dirty marker. */
    virtual FText GetToolkitName() const override;

    /** Returns the prefix used if this toolkit is hosted in a world-centric editor. */
    virtual FString GetWorldCentricTabPrefix() const override;

    /** Keeps the world-centric tab tint consistent with the single DTA editor. */
    virtual FLinearColor GetWorldCentricTabColorScale() const override;

    /** Registers the grid, pin-columns and details tabs. */
    virtual void RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;

    /** Unregisters the matrix tabs before the toolkit host closes. */
    virtual void UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;

    /** Excludes transient matrix rows from the restore-open-assets prompt. */
    virtual bool IncludeAssetInRestoreOpenAssetsPrompt(UObject* Asset) const override;

    /** Route explicit host-close requests through the tab so callers receive the actual close decision. */
    virtual bool CloseWindow(EAssetEditorCloseReason InCloseReason) override;

    /** Releases transient row holds without prompting or saving. */
    virtual void OnClose() override;

    /** Enables the base save command only while the matrix has dirty rows. */
    virtual bool CanSaveAsset() const override;

    /** Routes the toolkit save command, including Ctrl+S, to Save All. */
    virtual void SaveAsset_Execute() override;

private:
    friend class FSGDynamicTextAssetEditorToolkit;

    struct FDirtyRow;

    // FEditorUndoClient overrides
    virtual bool MatchesContext(const FTransactionContext& InContext,
        const TArray<TPair<UObject*, FTransactionObjectEvent>>& TransactionObjectContexts) const override;
    virtual void PostUndo(bool bSuccess) override;
    virtual void PostRedo(bool bSuccess) override;
    // ~FEditorUndoClient overrides

    /** Commit a focused property before the matrix or the editor-wide shutdown hook snapshots dirty files. */
    static void CommitFocusedMatrixEdit(const FSGDTAPropertyMatrixToolkit* ClosingMatrix = nullptr);

    /** Only a direct host close should prompt. Shutdown and menu queries also ask whether the tab can close. */
    virtual bool OnRequestClose(EAssetEditorCloseReason InCloseReason) override;

    void HandleUndoRedo(bool bSuccess);
    bool ConfirmMatrixClose();
    TSharedPtr<SDockTab> GetMatrixHostTab() const;

    /** Slate persists the major tab just before a direct close, but also during ordinary layout saves. */
    void HandleHostTabPersist();

    /** Persisting the nested panels identifies a layout save, not a close of the host tab. */
    void ClearHostTabPersist();

    /** Initializes the table, details panel, registry holds and standalone editor layout. */
    void Initialize(const TArray<TSharedPtr<FSGDTAOpenInstanceHandle>>& Handles);

    /** Assigns the current handle objects and restores any pinned columns. */
    void SetRowsAndRefreshColumns();

    /** Clears the selection and the last click used as the anchor for range selection. */
    void ClearGridSelection();

    /** Only consumes the shortcut when the matrix has selected rows. */
    FReply HandleDeselect();

    /** Restores pins after a table rebuild but respects removals made from the grid header. */
    void HandleColumnsChanged();

    /** Resolves a full property path relative to the current grid breadcrumb. */
    TSharedPtr<FPropertyPath> GetColumnPath(const TSharedRef<FPropertyPath>& PropertyPath) const;

    /** Matches the complete data-source path, including parent properties and array indices. */
    TSharedPtr<IPropertyTableColumn> FindColumn(const TSharedRef<FPropertyPath>& ColumnPath) const;

    /** UE indexes headers by path text, which omits the declaring class. */
    bool CanAddColumn(const TSharedRef<FPropertyPath>& ColumnPath) const;

    bool IsPropertyAvailable(const TSharedRef<FPropertyPath>& PropertyPath) const;
    bool IsPropertyPinned(const TSharedRef<FPropertyPath>& PropertyPath) const;
    void TogglePropertyPin(const TSharedRef<FPropertyPath>& PropertyPath);

    /** Both property views edit the current selection, or all objects when it is empty. */
    void HandleSelectionChanged();
    void RefreshPropertyViews(bool bForceRefresh);

    /** Releases registry handles for rows no longer present in the table. */
    void HandleRowsChanged();

    /** Marks a changed row dirty through its shared registry entry. */
    void HandleObjectPropertyChanged(UObject* Object, FPropertyChangedEvent& Event);

    /** Coalesces multi-object edits and lets table callbacks finish before rebuilding widgets. */
    void RequestDeferredRefresh();
    void HandleDeferredRefresh();

    /** Wakes deferred reset work only when a previously hidden object has a row again. */
    void RequestVisibleGridRebinds();

    /** Rebinds grid cells whose cached class-default comparison predates reset, undo or redo. */
    void RefreshResetIndicators();

    /** Re-queries the path entry after a dirty-state or object lifecycle notification. */
    void HandleRegistryChanged(const FString& PathKey, ESGDTAOpenInstanceChange Change);

    /** Defers matrix row refresh until the rename hook has updated the entry metadata. */
    void HandleRegistryRenamed(const FString& OldPathKey, const FString& NewPathKey);

    /** Updates whether a validation problem should be shown for one registry path. */
    void SetValidationProblemForPath(const FString& PathKey, bool bHasProblem);

    /** Refreshes the toolkit title from the live rows and their shared dirty state. */
    void UpdateWindowTitle();

    /** Saves every dirty row through the shared prepare and commit pipeline. */
    void SaveAll();

    /** Saves only dirty rows in the current selection. */
    void SaveSelected();

    /** Reverts the dirty selected rows by reloading them through the registry. */
    void RevertSelected();

    /** Reverts every dirty row by reloading it through the registry. */
    void RevertAll();

    /**
     * Opens or focuses a single DTA editor for each selected DTA, in grid order. The editor shares the
     * matrix's object, so it shows unsaved matrix edits. Confirms first above the bulk-open threshold.
     */
    void OpenSelected();

    bool CanOpenSelected() const;
    bool CanSaveAll() const;
    bool CanSaveSelected() const;
    bool CanRevertSelected() const;
    bool CanRevertAll() const;

    /** Captures dirty entries and their revisions in the matrix's current stable display order. */
    TArray<FDirtyRow> GetDirtyRows(bool bSelectedOnly) const;

    /** Returns true only if the batch wrote every supplied row. */
    bool SaveRows(const TArray<FDirtyRow>& Rows);

    /** The close prompt already confirmed Revert, so only report failures in that case. */
    bool RevertRows(const TArray<FDirtyRow>& Rows, bool bRevertOnClose = false);

    /** Rebuilds cells after registry save state or per-row result changes. */
    void RefreshSaveState();

    /** Unsubscribes and releases all registry acquisitions, tolerating registry shutdown. */
    void ReleaseRegistryHolds();

    /** Clears all delegates and holds before the registry is unpublished. */
    void HandleRegistryReset();

    TSharedPtr<IPropertyTable> PropertyTable = nullptr;
    TSharedPtr<IDetailsView> DetailsView = nullptr;
    TSharedPtr<SSGDTAPropertyMatrixPinTree> PinTree = nullptr;
    TWeakPtr<IPropertyTableColumn> FrozenHeader = {};
    TArray<TSharedPtr<FSGDTAOpenInstanceHandle>> InstanceHandles = {};
    TSet<FString> SelectedPathKeys = {};
    TArray<TSharedRef<FPropertyPath>> PinnedPaths = {};
    mutable TSet<TObjectKey<UObject>> PendingUndoRows = {};
    mutable FGuid PendingUndoRedoOperationId = {};
    mutable TSet<TObjectKey<UObject>> PendingGridRebinds = {};
    TSharedRef<TSet<FString>> ValidationProblemPaths = MakeShared<TSet<FString>>();
    TSharedRef<TMap<FString, FText>> SaveReasonByPath = MakeShared<TMap<FString, FText>>();
    FTSTicker::FDelegateHandle HostTabPersistExpiry = {};
    uint64 HostTabPersistFrame = MAX_uint64;
    FDelegateHandle RegistryChangedHandle = FDelegateHandle();
    FDelegateHandle RegistryRenamedHandle = FDelegateHandle();
    FDelegateHandle RegistryResetHandle = FDelegateHandle();
    FDelegateHandle ObjectPropertyChangedHandle = FDelegateHandle();
    FDelegateHandle DeferredRefreshHandle = FDelegateHandle();
    uint8 bIsReapplyingPinnedColumns : 1 = false;
    uint8 bIsAssigningRows : 1 = false;
    uint8 bRefreshRows : 1 = false;
    uint8 bHasInitializedDefaultColumns : 1 = false;
    uint8 bHasReleasedRegistryHolds : 1 = false;
    uint8 bIsRegisteredForUndo : 1 = false;

    /** Two open windows can end up with the same file set after a row is removed. */
    static TArray<TWeakPtr<FSGDTAPropertyMatrixToolkit>> OPEN_MATRICES;
};
