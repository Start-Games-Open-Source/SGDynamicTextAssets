// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Misc/NotifyHook.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "Core/SGDynamicTextAssetVersion.h"
#include "Editor/SGDTAEditorProxy.h"
#include "EditorUndoClient.h"
#include "UObject/StrongObjectPtr.h"

class IDetailsView;
class SSGDynamicTextAssetRawView;
class FSGDTAOpenInstanceHandle;
enum class ESGDTAOpenInstanceChange : uint8;

struct FSGDynamicTextAssetId;
struct FSGDynamicTextAssetTypeId;

/**
 * Coarse "the dirty state changed somewhere, re-query" refresh signal.
 *
 * Carries no payload by design: observers (e.g. browser tile badges) re-run the
 * authoritative path-keyed HasOpenEditorWithUnsavedChanges() query on broadcast
 * rather than trusting a pushed value. The dirty state itself lives in the
 * open-instance registry, one entry per file, read through live toolkits.
 */
DECLARE_MULTICAST_DELEGATE(FOnDirtyStateChanged);

/**
 * Tab ID for the Details panel inside the dynamic text asset editor.
 */
namespace SGDynamicTextAssetEditorTabs
{
    static const FName DetailsTabId("Details");
    static const FName RawViewTabId("RawView");
}

/**
 * Standalone asset editor toolkit for editing a single dynamic text asset.
 *
 * Replaces SSGDynamicTextAssetEditor. Because dynamic text assets are plain JSON files
 * (not UAssets), a transient USGDynamicTextAssetEditorProxy is provided as the
 * asset handle. The toolkit owns the window lifecycle, layout persistence,
 * and toolbar via the standard FAssetEditorToolkit machinery.
 *
 * Layout:
 * +---------------------------------------------------------+
 * | Standard toolbar (Save, Revert, Copy Raw, ...)          |
 * +---------------------------------------------------------+
 * | Info bar (class link, GUID)                             |
 * +---------------------------------------------------------+
 * | Details view (IDetailsView)                             |
 * +---------------------------------------------------------+
 * | Status bar (Saved / Unsaved Changes)                    |
 * +---------------------------------------------------------+
 *
 * Call OpenEditor() or OpenEditorForFile() to open or focus a window.
 */
class SGDYNAMICTEXTASSETSEDITOR_API FSGDynamicTextAssetEditorToolkit
    : public FAssetEditorToolkit
    , public FNotifyHook
    , public FEditorUndoClient
{
public:

    FSGDynamicTextAssetEditorToolkit();
    virtual ~FSGDynamicTextAssetEditorToolkit();

    // FAssetEditorToolkit overrides
    virtual FName GetToolkitFName() const override;
    virtual FText GetBaseToolkitName() const override;
    virtual FText GetToolkitName() const override;   // returns UserFacingId [*] dynamically
    virtual FString GetWorldCentricTabPrefix() const override;
    virtual FLinearColor GetWorldCentricTabColorScale() const override;
    virtual void RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;
    virtual void UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;
    virtual void PostRegenerateMenusAndToolbars() override;
    // ~FAssetEditorToolkit overrides

    // FNotifyHook overrides
    virtual void NotifyPostChange(const FPropertyChangedEvent& InPropertyChangedEvent,
                                  FProperty* InPropertyThatChanged) override;
    // ~FNotifyHook overrides

    // FEditorUndoClient overrides
    virtual bool MatchesContext(const FTransactionContext& InContext,
        const TArray<TPair<UObject*, FTransactionObjectEvent>>& TransactionObjectContexts) const override;
    virtual void PostUndo(bool bSuccess) override;
    virtual void PostRedo(bool bSuccess) override;
    // ~FEditorUndoClient overrides

    /**
     * Initialises this toolkit ready to edit the given proxy asset.
     * Called immediately after construction.
     */
    void InitEditor(EToolkitMode::Type Mode,
                    const TSharedPtr<IToolkitHost>& InitToolkitHost,
                    USGDynamicTextAssetEditorProxy* Proxy);

    /**
     * Opens (or focuses) a dynamic text asset editor for the given file and class.
     *
     * @param FilePath              Absolute path to the .dta.json file
     * @param DynamicTextAssetClass ISGDynamicTextAssetProvider implementor class
     * @param AssetTypeId           The asset type ID for the class
     */
    static void OpenEditor(const FString& FilePath, UClass* DynamicTextAssetClass,
        const FSGDynamicTextAssetTypeId& AssetTypeId);

    /**
     * Opens (or focuses) a dynamic text asset editor, resolving the class from file.
     *
     * @param FilePath  Absolute path to the .dta.json file
     */
    static void OpenEditorForFile(const FString& FilePath);

    /**
     * Moves open or cached edits to the new path and updates the provider's displayed ID.
     * Unsaved property changes remain dirty.
     *
     * @param OldFilePath  Previous absolute file path
     * @param NewFilePath  New absolute file path
     */
    static void NotifyFileRenamed(const FString& OldFilePath, const FString& NewFilePath);

    /**
     * Discards cached edits and detaches any open editor before closing its window.
     * Call only after a successful delete.
     *
     * @param FilePath  Absolute file path of the deleted file
     */
    static void NotifyFileDeleted(const FString& FilePath);

    /**
     * Notifies any open editor that a file has been reverted on disk.
     * Looks up the open editor for the path and reloads it via ReloadFromDisk() so its
     * displayed content matches the reverted-to disk state and its dirty flag clears.
     * No-op if no editor is open for that path.
     *
     * @param FilePath  Absolute file path of the reverted file
     */
    static void NotifyFileReverted(const FString& FilePath);

    /**
     * Returns true for unsaved edits in either a live toolkit or a closed tab's cache entry.
     *
     * @param FilePath  Absolute file path to check
     */
    static bool HasOpenEditorWithUnsavedChanges(const FString& FilePath);

    /**
     * Saves live or cached edits for this path. Returns true if nothing needs saving.
     * On failure or declined validation warnings, returns false and retains dirty edits.
     *
     * @param FilePath  Absolute file path of the editor to save
     */
    static bool SaveOpenEditor(const FString& FilePath);

    /**
     * Refreshes an open single-editor view after another holder wrote the shared object.
     *
     * @param FilePath Absolute file path that was saved
     * @param FormatVersion The serializer format version now on disk
     */
    static void NotifyFileSaved(const FString& FilePath, const FSGDynamicTextAssetVersion& FormatVersion);

    /**
     * Registered with IMainFrameModule::RegisterCanCloseEditor to intercept editor shutdown.
     * Lists each dirty registry entry once. Cancelling or making newer edits blocks shutdown.
     * Unsaved edits stay pending until teardown in case another shutdown check cancels.
     */
    static bool HandleCanCloseEditor();

    /**
     * Re-deserializes the file from FilePath into the in-memory asset, forces the Details view
     * to rebind, refreshes the raw view, and clears the dirty flag via MarkClean() without any
     * save prompt. Leaves bHasUnsavedChanges cleared so the reloaded state matches disk exactly.
     *
     * Operates on this toolkit's own FilePath, so it is browser-agnostic: both the browser's
     * revision-control Revert and the in-editor toolbar can call it identically.
     */
    void ReloadFromDisk();

    /** Returns the absolute path of the file being edited. */
    const FString& GetFilePath() const { return FilePath; }

    /**
     * @return True when the edited object has edits that are not on disk. Reads the shared registry
     *         entry while this toolkit holds one, so every window on a file reports the same flag.
     */
    bool HasUnsavedChanges() const;

    /**
     * Subscribes OnDirtyStateChanged to the module registry's dirty changes, so a dirty flip made by
     * any registry holder refreshes the browser badges. Also subscribes to the registry's reset so the
     * dirty cache facade releases its pinned lookup. Called by the editor module after it publishes
     * the registry.
     */
    static void BindOpenInstanceRegistry();

    /** Undoes BindOpenInstanceRegistry. Called by the editor module before it destroys the registry. */
    static void UnbindOpenInstanceRegistry();

    /**
     * Broadcast whenever an asset's dirty state may have changed (any dirty/clean transition).
     *
     * This is a coarse, parameterless re-query signal: on broadcast, observers should re-run
     * HasOpenEditorWithUnsavedChanges(FilePath) for the paths they care about rather than
     * assume a specific asset changed. This includes path moves, deletes and successful saves
     * of open or cached edits, including saves at shutdown.
     */
    static FOnDirtyStateChanged OnDirtyStateChanged;

private:

#if WITH_AUTOMATION_WORKER
    // Arrange a dirty toolkit without creating Slate windows. Tests drive the public operations.
    friend class FSGDTADirtyEditFixture;
#endif

    // FAssetEditorToolkit overrides
    virtual bool CanSaveAsset() const override;
    virtual void SaveAsset_Execute() override;
    virtual void FindInContentBrowser_Execute() override;
    // ~FAssetEditorToolkit overrides

    TSharedRef<SDockTab> SpawnTab_Details(const FSpawnTabArgs& Args);
    TSharedRef<SDockTab> SpawnTab_RawView(const FSpawnTabArgs& Args);

    /** Registers editor commands and adds a toolbar extension. */
    void ExtendToolbar();

    /** Populates the toolbar extension section. */
    void FillToolbar(FToolBarBuilder& ToolbarBuilder);

    /**
     * Checks the edited file out of source control, invalidates its cached status,
     * and toasts the real result of the operation.
     */
    void Internal_CheckOutFile();

    /** Returns true when Check Out is currently allowed for the edited file. */
    bool CanCheckOutFile() const;

    /**
     * Marks the edited file for add in source control, invalidates its cached status,
     * and toasts the real result of the operation.
     */
    void Internal_MarkForAddFile();

    /** Returns true when Mark For Add is currently allowed for the edited file. */
    bool CanMarkForAddFile() const;

    /**
     * Confirms with the user, reverts the edited file to the depot version via the shared
     * source-control wrapper, reloads this toolkit from disk on success, invalidates the
     * cached status, and toasts the real result of the operation.
     */
    void Internal_RevertFile();

    /** Returns true when Revert is currently allowed for the edited file. */
    bool CanRevertFile() const;

    /** SCC status cache change handler: regenerates the toolbar so Check Out re-evaluates its enablement. */
    void HandleSCCStatusChanged();

    /**
     * Restores a closed window's unsaved edit from the registry, where it lives as a dirty entry, by
     * acquiring that entry. Only adopts when its provider identity still matches the file at FilePath;
     * a mismatched entry is discarded instead.
     */
    bool TryAdoptCachedDirtyEdit();

    /** Focuses a registered editor only when its asset identity still matches the file at PathKey. */
    static bool TryFocusExistingEditor(const FString& PathKey);

    /**
     * Removes cached and live editor state for a normalized path, detaching a live toolkit before close.
     * @param PathKey Normalized absolute path key
     * @param bLogWarning Whether discarded state should be reported as a warning
     * @return True when cached or live editor state was discarded
     */
    static bool DiscardEditorStateForPath(const FString& PathKey, bool bLogWarning);

    /** Constructs the parent class hyperlink in the top-right corner of the editor's menu bar. */
    void ConstructParentClassHyperlink();

    /**
     * Loads the dynamic text asset at FilePath. Acquires the shared object from the registry on first
     * load, or reloads the held entry from disk through the registry when this toolkit already holds one.
     */
    bool LoadFromFile();

    /**
     * Saves the in-memory dynamic text asset to its file on disk.
     *
     * @param bSkipValidation  If true, bypasses validation and warning dialogs.
     *                         Used during shutdown saves where validation is handled externally.
     * @param bPromptForReadOnly Only an explicit editor save may offer to make a file writable.
     */
    bool SaveToFile(bool bSkipValidation, bool bPromptForReadOnly);

    /**
     * Saves the open or cached edit for a normalized absolute path. Returns true when nothing is pending.
     * A failed save keeps the edit pending.
     * @param bSkipValidation True only when the caller already validated the edit, as the shutdown dialog does.
     *                        SaveOpenEditor passes false so validation errors and warnings still prompt.
     */
    static bool SavePendingEdits(const FString& PathKey, bool bSkipValidation);

    /** Commit the focused DTA field before taking the editor-wide dirty snapshot. */
    static void Internal_CommitFocusedEdit();

    void MarkDirty(const FGuid* TransactionOperationId = nullptr);
    void MarkClean();
    void MarkCleanIfRevisionMatches(uint32 ExpectedRevision);

    void OnPropertyChanged(const FPropertyChangedEvent& PropertyChangedEvent);

    FText GetWindowTitle() const;
    FText GetStatusBarText() const;
    FSlateColor GetStatusBarColor() const;
    FText GetIdDisplayText() const;
    FText GetClassDisplayText() const;
    FText GetRawText() const;
    void  OnClassLinkClicked();

    /** Re-reads the file from disk and updates the raw view widget with fresh text and identity properties. */
    void RefreshRawView();

    FReply OnCopyToClipboard(const FString& TextToCopy) const;

    /**
     * Makes sure this toolkit holds the registry entry for its edited object. A toolkit that was given an
     * object without an acquisition adopts it into the registry, pushing its own format version into the
     * new entry, and a dirty toolkit marks the entry dirty. Does nothing when already bound, when there is
     * no path or object, or when the path already holds a different object.
     *
     * @param bSubscribe Whether to subscribe to registry notifications. False only from the destructor.
     * @return True when this toolkit holds an entry afterward
     */
    bool Internal_EnsureInstance(bool bSubscribe);

    /**
     * Called by the destructor when a dirty window could not leave its edit behind. Logs a warning naming
     * the path when a different object holds it, because this window's unsaved edits are dropped.
     */
    void Internal_WarnIfClosingEditDropped() const;

    /**
     * Takes ownership of an acquisition and mirrors the entry's object, format version and dirty flag.
     *
     * @param Handle The acquisition returned by the registry
     * @param bSubscribe Whether to subscribe to registry notifications
     */
    void Internal_BindInstance(const TSharedPtr<FSGDTAOpenInstanceHandle>& Handle, bool bSubscribe);

    /** Releases this toolkit's acquisition, if any. A dirty entry stays cached; a clean one is removed. */
    void Internal_ReleaseInstance();

    /**
     * Re-acquires under FilePath when the held entry ended up under a different key. When a different
     * object already holds FilePath, keeps the entry under its old key and logs a warning instead.
     */
    void Internal_RealignInstanceKey();

    /** Subscribes to the registry's change and rename notifications once. */
    void Internal_SubscribeRegistry();

    /** Removes the registry subscriptions made by Internal_SubscribeRegistry. */
    void Internal_UnsubscribeRegistry();

    /**
     * @return The held registry entry's format version while this window is bound to a live entry. Falls back
     *         to this toolkit's own LoadedFileFormatVersion only while unbound (or after the entry was dropped).
     */
    FSGDynamicTextAssetVersion Internal_GetLoadedFileFormatVersion() const;

    /**
     * Records a format version on this toolkit and, while bound, on the held entry, so both copies stay
     * in sync. A version written to the toolkit copy before binding reaches the entry when Internal_EnsureInstance
     * adopts the object.
     */
    void Internal_SetLoadedFileFormatVersion(const FSGDynamicTextAssetVersion& InVersion);

    /** Mirrors the held entry's object into the edited object pointers. */
    void Internal_SyncObjectFromInstance();

    /** Registry change handler: mirrors dirty flips and rebinds after a reload made by another holder. */
    void Internal_HandleInstanceChanged(const FString& PathKey, ESGDTAOpenInstanceChange Change);

    /** Registry rename handler: moves this toolkit's window registration and FilePath with its entry. */
    void Internal_HandleInstanceRenamed(const FString& OldPathKey, const FString& NewPathKey);

    /**
     * Forwards the registry's dirty changes to OnDirtyStateChanged unless the toolkit drove the change.
     * Also releases the object pinned by the dirty cache facade's last Find on every registry change.
     */
    static void Internal_ForwardRegistryChange(const FString& PathKey, ESGDTAOpenInstanceChange Change);

    /** Registry reset handler: releases the object pinned by the dirty cache facade's last Find. */
    static void Internal_HandleRegistryReset();

    /** Registers an object as a closed window's dirty edit: a dirty registry entry with no holders. */
    static void Internal_AddCachedDirtyEdit(const FString& PathKey, UObject* Object,
        const FSGDynamicTextAssetVersion& InLoadedFileFormatVersion);

    /**
     * Reads a closed window's dirty edit: a dirty registry entry with no holders.
     * @return True when one exists; OutObject and OutVersion are set only then
     */
    static bool Internal_FindCachedDirtyEdit(const FString& PathKey, TStrongObjectPtr<UObject>& OutObject,
        FSGDynamicTextAssetVersion& OutVersion);

    /** Drops a closed window's dirty edit. @return 1 when an unheld entry was dropped, otherwise 0 */
    static int32 Internal_RemoveCachedDirtyEdit(const FString& PathKey);

    /** Normalized absolute path to the file being edited, in any serializer format. Empty once a delete detaches this toolkit. */
    FString FilePath;

    /** The asset type ID for the file's class. */
    FSGDynamicTextAssetTypeId AssetTypeId;

    /** The IDetailsView displaying the in-memory dynamic text asset. */
    TSharedPtr<IDetailsView> DetailsView = nullptr;

    /**
     * Live in-memory provider instance.
     * Typed as UObject* because the provider may not be a USGDynamicTextAsset.
     */
    TObjectPtr<UObject> EditedDynamicTextAsset = nullptr;

    /** Keeps EditedDynamicTextAsset alive against GC. */
    TStrongObjectPtr<UObject> EditedDynamicTextAssetStrong = nullptr;

    TSharedPtr<SSGDynamicTextAssetRawView> RawView = nullptr;

    /**
     * This window's acquisition of the shared registry entry for FilePath. Null until the toolkit loads,
     * adopts or is first edited, and again after a delete detaches it. The edited object, format version
     * and dirty flag below mirror the entry while this is set.
     */
    TSharedPtr<FSGDTAOpenInstanceHandle> InstanceHandle = nullptr;

    /** Format version of the file as it was last loaded from disk. Used to detect upgrades on save. */
    FSGDynamicTextAssetVersion LoadedFileFormatVersion;

    /** This window's copy of the dirty flag. The held registry entry is authoritative while bound. */
    uint8 bHasUnsavedChanges : 1 = 0;

    /** Set while this toolkit reloads its own entry, so its change handler does not rebind twice. */
    uint8 bApplyingOwnReload : 1 = 0;
    mutable FGuid PendingUndoRedoOperationId = {};

    /** Handle for the SCC status cache subscription that drives live Check Out enablement; removed in the destructor. */
    FDelegateHandle SCCStatusChangedHandle;

    /** Handle for the registry change subscription; removed in the destructor. */
    FDelegateHandle InstanceChangedHandle;

    /** Handle for the registry rename subscription; removed in the destructor. */
    FDelegateHandle InstanceRenamedHandle;

    /**
     * Window lookup: weak references to the live toolkit for each file, keyed by normalized absolute path.
     * Used to focus an open window and to find the window a lifecycle notification should update. Object
     * ownership and dirty state live in the open-instance registry.
     */
    static TMap<FString, TWeakPtr<FSGDynamicTextAssetEditorToolkit>> OPEN_EDITORS;

    /** A copy of a closed window's dirty edit: the object and the format version it was loaded with. */
    struct FDirtyObjectCacheEntry
    {
        TStrongObjectPtr<UObject> Object;
        FSGDynamicTextAssetVersion LoadedFileFormatVersion;
    };

    /**
     * Map-shaped view of closed windows' dirty edits. They are stored as registry entries that are dirty
     * with no holders; this view keeps the map vocabulary (Add, Find, Contains, Remove) for existing callers.
     *
     * The two writers are not symmetric:
     * - Add replaces a different object at the same key by calling the registry's NotifyDeleted on it, even
     *   when an open window still holds that entry.
     * - Remove only drops an entry that no window holds; a held entry is left alone and reports 0.
     */
    class FDirtyObjectCacheFacade
    {
    public:
        /**
         * Stores Entry as a closed window's dirty edit. A different object already at the path is deleted
         * from the registry first, whether or not a window holds it.
         */
        void Add(const FString& PathKey, FDirtyObjectCacheEntry&& Entry)
        {
            ResetView();
            Internal_AddCachedDirtyEdit(PathKey, Entry.Object.Get(), Entry.LoadedFileFormatVersion);
        }

        /**
         * Test-oriented lookup that keeps the map-style signature the existing tests use. Prefer the registry
         * for production code.
         *
         * The result points into a view slot that holds a strong reference to the object. The slot is cleared
         * by the next call on this object, by any registry change notification (including drops when a module
         * unloads), by a registry Reset and by UnbindOpenInstanceRegistry, so read the result immediately.
         *
         * @return A view of the closed window's dirty edit at the path, or null when there is none.
         */
        const FDirtyObjectCacheEntry* Find(const FString& PathKey)
        {
            ResetView();
            if (!Internal_FindCachedDirtyEdit(PathKey, FoundView.Object, FoundView.LoadedFileFormatVersion))
            {
                return nullptr;
            }
            return &FoundView;
        }

        /** @return True when the path has a closed window's dirty edit. */
        bool Contains(const FString& PathKey) const
        {
            TStrongObjectPtr<UObject> probeObject;
            FSGDynamicTextAssetVersion probeVersion;
            return Internal_FindCachedDirtyEdit(PathKey, probeObject, probeVersion);
        }

        /**
         * Drops the closed window's dirty edit at the path. Only an entry no window holds is dropped.
         * @return The number of entries dropped
         */
        int32 Remove(const FString& PathKey)
        {
            ResetView();
            return Internal_RemoveCachedDirtyEdit(PathKey);
        }

        /** Releases the object held by the last Find. */
        void ResetView()
        {
            FoundView.Object.Reset();
            FoundView.LoadedFileFormatVersion = FSGDynamicTextAssetVersion();
        }

    private:
        /** The slot Find returns a pointer to. */
        FDirtyObjectCacheEntry FoundView;
    };

    /** Closed windows' dirty edits, keyed by normalized absolute path. Served by the open-instance registry. */
    static FDirtyObjectCacheFacade DIRTY_OBJECT_CACHE;

    /** Handle for the registry change subscription made by BindOpenInstanceRegistry. */
    static FDelegateHandle REGISTRY_CHANGED_HANDLE;

    /** Handle for the registry reset subscription made by BindOpenInstanceRegistry. */
    static FDelegateHandle REGISTRY_RESET_HANDLE;
};
