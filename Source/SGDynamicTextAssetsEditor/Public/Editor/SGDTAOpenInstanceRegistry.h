// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/SGDynamicTextAssetVersion.h"
#include "Editor/SGDTAInstanceLoader.h"
#include "Modules/ModuleManager.h"
#include "Types/SGDTAOpenInstanceHandle.h"
#include "UObject/StrongObjectPtr.h"

class UObject;

/** What changed about an open instance, so a window can refresh the right part of itself. */
enum class ESGDTAOpenInstanceChange : uint8
{
    /**
     * The dirty flag flipped, or an explicit lifecycle removal dropped an instance. Ordinary clean, unheld
     * cache eviction does not emit this change. Observers re-query the registry and entry.
     */
    DirtyChanged,

    /** The file was reloaded into the same object. The object pointer is unchanged and the instance is clean. */
    ReloadedInPlace,

    /** The file's class changed, so the instance now holds a new object. Holders must rebuild what they show. */
    Replaced
};

/**
 * Broadcast with the path key of the instance that changed. A clean drop is included only when requested
 * by explicit state deletion or replacement, stale rename-destination cleanup or class-module unload.
 */
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnOpenInstanceChanged, const FString& /*PathKey*/, ESGDTAOpenInstanceChange /*Change*/);

/** Broadcast after a rename, with stable copies of the old and new normalized paths. */
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnOpenInstanceRenamed, const FString& /*OldPathKey*/, const FString& /*NewPathKey*/);

/** Broadcast after Reset dropped every instance. Carries no payload; every earlier entry view is now empty. */
DECLARE_MULTICAST_DELEGATE(FOnOpenInstancesReset);

/**
 * The shared in-memory state of one dynamic text asset file: its object, how many windows hold it,
 * whether it has unsaved edits and how many times it changed. Only the registry changes an instance,
 * so every change reaches the change delegate.
 *
 * An entry reference is only a view, not an acquisition. Acquire and Adopt return separate release
 * handles. Once the registry drops an instance, an entry reference left over reports no object.
 */
class SGDYNAMICTEXTASSETSEDITOR_API FSGDTAOpenInstance
{
public:
    /** Creates an empty entry; only the registry can register it or issue acquisitions for it. */
    FSGDTAOpenInstance() = default;

    /** Entry identity and holder counts cannot be copied or assigned through an inspection reference. */
    FSGDTAOpenInstance(const FSGDTAOpenInstance&) = delete;
    FSGDTAOpenInstance& operator=(const FSGDTAOpenInstance&) = delete;
    FSGDTAOpenInstance(FSGDTAOpenInstance&&) = delete;
    FSGDTAOpenInstance& operator=(FSGDTAOpenInstance&&) = delete;

    /** @return The shared object, or null once the registry dropped this instance. */
    UObject* GetEditedObject() const { return Object.Get(); }

    /** @return The normalized path key this instance is registered under. Follows a rename. */
    const FString& GetPathKey() const { return PathKey; }

    /** @return How many distinct acquisitions have not been released. Handle aliases count only once. */
    int32 GetHolderCount() const { return HolderCount; }

    /**
     * @return A number that grows with every dirty mark and every reload. A save compares the value it
     *         prepared against with this one to tell whether the object changed in between.
     */
    uint32 GetRevision() const { return Revision; }

    /** @return The file format version the file had when it was loaded, adopted or renamed. */
    const FSGDynamicTextAssetVersion& GetLoadedFileFormatVersion() const { return LoadedFileFormatVersion; }

    /**
     * Records the file's format version, for callers that learn it after a save, rename or convert.
     *
     * @param InVersion The file format version now on disk
     */
    void SetLoadedFileFormatVersion(const FSGDynamicTextAssetVersion& InVersion) { LoadedFileFormatVersion = InVersion; }

    /** @return True when the object has edits that are not on disk. */
    bool IsDirty() const { return bDirty; }

private:
    friend class FSGDTAOpenInstanceRegistry;

    /** Keeps the object alive against garbage collection while the instance is registered. */
    TStrongObjectPtr<UObject> Object;

    /** The normalized path key this instance is registered under. */
    FString PathKey;

    /** The file format version of the file as last loaded, adopted or renamed. */
    FSGDynamicTextAssetVersion LoadedFileFormatVersion;

    /** Grows with every dirty mark and every reload. */
    uint32 Revision = 0;

    /** Prevents multiple editor undo clients from advancing this entry twice for one operation. */
    FGuid LastUndoRedoOperationId = {};

    /** Distinct acquisition handles that have not been released. */
    int32 HolderCount = 0;

    /** True when the object has edits that are not on disk. */
    uint8 bDirty : 1 = false;
};

/**
 * Keeps exactly one in-memory object per dynamic text asset file, keyed by the normalized path key, so
 * every window editing a file edits the same object and sees one dirty flag.
 *
 * An instance stays registered while a window holds it or while it has unsaved edits, so a closed
 * window's edits survive until they are saved or discarded. A clean instance nobody holds is dropped.
 * Lifecycle events (rename, delete, revert) arrive through the Notify functions.
 *
 * Free of UI. Game thread only. The editor module owns one instance and publishes it through Get();
 * a test can build its own and stay off the module's state.
 *
 * Limits of a same-class reload (NotifyReverted, see FSGDTAInstanceLoader::Load):
 * - Reflection copying keeps only reflected properties. Non-reflected members and caches built after
 *   load are not carried over.
 * - A reference to an owned subobject that is not marked Instanced is nulled.
 * - Instanced children get new identities on every reload. Only the root object pointer is stable, so
 *   ReloadedInPlace refers to the root only.
 * - No undo transaction is recorded for the reload.
 * Holders must refresh their details views after a reload or replacement.
 */
class SGDYNAMICTEXTASSETSEDITOR_API FSGDTAOpenInstanceRegistry
{
public:

    /** Subscribes to module unloads so an instance never outlives its class. */
    FSGDTAOpenInstanceRegistry();

    /** Drops every instance and unsubscribes. */
    ~FSGDTAOpenInstanceRegistry();

    // Non-copyable and non-movable: owns a delegate handle and strong object references.
    FSGDTAOpenInstanceRegistry(const FSGDTAOpenInstanceRegistry&) = delete;
    FSGDTAOpenInstanceRegistry& operator=(const FSGDTAOpenInstanceRegistry&) = delete;
    FSGDTAOpenInstanceRegistry(FSGDTAOpenInstanceRegistry&&) = delete;
    FSGDTAOpenInstanceRegistry& operator=(FSGDTAOpenInstanceRegistry&&) = delete;

    /** @return The module-owned registry. Only valid while the editor module is loaded; check IsAvailable() first. */
    static FSGDTAOpenInstanceRegistry& Get();

    /** @return True while the editor module has published a registry. */
    static bool IsAvailable();

    /**
     * Publishes or clears the module-owned registry that Get() returns. Called by the editor module only.
     *
     * @param Registry The registry to publish, or null to clear it
     */
    static void SetModuleInstance(FSGDTAOpenInstanceRegistry* Registry);

    /**
     * The one definition of the path key: the normalized absolute path every open-file lookup uses.
     * Never compare raw paths. Safe to call on an already normalized key.
     *
     * @param FilePath A path in any form (relative, mixed slashes, duplicate slashes, network path)
     * @return The normalized absolute path, or an empty string when FilePath is empty
     */
    static FString MakePathKey(const FString& FilePath);

    /**
     * Returns a new acquisition handle for a file and adds one holder. Loads on first use by the same
     * rules as the single editor's load (JSON, XML and YAML all work). An existing instance whose object is
     * no longer the asset the file holds is dropped and reloaded when nobody holds it, and refused when a
     * window still does.
     *
     * Because a stale entry a window still holds is refused, a caller that may be acquiring over such an
     * entry (for example after a file was deleted and recreated as a different asset at the same path) must
     * discard the stale held entry first, through NotifyDeleted, and close or detach the windows holding it.
     *
     * @param FilePath Absolute path of the file
     * @param OutReason Why no instance was returned
     * @return A distinct handle, or null when the file cannot be loaded or the registered instance is stale
     * @see FSGDTAOpenInstanceHandle
     */
    TSharedPtr<FSGDTAOpenInstanceHandle> Acquire(const FString& FilePath, FText& OutReason);

    /**
     * Same as Acquire, and also reports why a load failed so a caller can show a specific message
     * (for example, the abstract class notification). Refuses a stale held entry the same way, so the
     * caller must discard it first.
     *
     * @param FilePath Absolute path of the file
     * @param OutReason Why no instance was returned
     * @param OutFailure The load failure kind; None when the load succeeded or no load was attempted
     * @param OutClassName The class name the file asked for, when the file information was read
     * @return A distinct handle, or null when the file cannot be loaded or the registered instance is stale
     */
    TSharedPtr<FSGDTAOpenInstanceHandle> Acquire(const FString& FilePath, FText& OutReason,
        ESGDTAInstanceLoadFailure& OutFailure, FString& OutClassName);

    /**
     * Registers an object the caller already built and adds a holder, so tests and flows that already hold
     * an object can use the registry without disk. Adopting the object a path already holds adds a holder
     * and returns a new acquisition handle for that instance.
     *
     * A newly registered object gets RF_Transactional set, so editor undo can record changes to it.
     * One object is never registered under two path keys; adopting an object another path already holds
     * is refused with a warning.
     *
     * @param FilePath Absolute path the object belongs to
     * @param BuiltObject The object to register. Must implement ISGDynamicTextAssetProvider.
     * @param LoadedFormatVersion The file format version to record for the object. Ignored when the path
     *                            already holds this object.
     * @return A distinct handle, or null when the object is invalid, the path already holds a different
     *         object, or another path already holds this object
     */
    TSharedPtr<FSGDTAOpenInstanceHandle> Adopt(const FString& FilePath, UObject* BuiltObject,
        const FSGDynamicTextAssetVersion& LoadedFormatVersion);

    /**
     * Releases this acquisition once, including all copies of its shared pointer. A clean instance
     * with no holders is removed; a dirty one stays. Stale handles and wrong-registry calls do nothing.
     * Inspection results from FindInstance and GetDirtyInstances cannot be passed here.
     *
     * @param Handle The acquisition returned by Acquire or Adopt
     * @see FSGDTAOpenInstanceHandle
     */
    void Release(const TSharedPtr<FSGDTAOpenInstanceHandle>& Handle);

    /**
     * Looks an instance up without adding a holder or granting a release handle.
     *
     * @param FilePath Absolute path of the file
     * @return The instance, or null when the path has none
     */
    TSharedPtr<FSGDTAOpenInstance> FindInstance(const FString& FilePath) const;

    /**
     * Finds the registered path for an object without adding a holder.
     *
     * @param Object The dynamic text asset object to locate
     * @return Its open instance, or null when the object is not registered
     */
    TSharedPtr<FSGDTAOpenInstance> FindInstanceForObject(const UObject* Object) const;

    /** Returns entry views with unsaved edits, one per file. These do not hold or release acquisitions. */
    TArray<TSharedRef<FSGDTAOpenInstance>> GetDirtyInstances() const;

    /** @return True when no instance is registered. A cheap early out for per-path queries. */
    bool IsEmpty() const { return Instances.IsEmpty(); }

    /**
     * Records an edit: grows the revision and, on the clean to dirty flip, broadcasts DirtyChanged.
     * Does nothing for an instance the registry no longer holds.
     *
     * @param Instance The instance that was edited
     */
    void MarkDirty(TSharedPtr<FSGDTAOpenInstance> Instance);

    /**
     * Marks an entry dirty once for a shared editor undo or redo operation.
     *
     * @param Instance The registered entry to mark dirty
     * @param OperationId The engine operation ID shared by all undo clients for this operation
     */
    void MarkDirtyForUndoRedo(TSharedPtr<FSGDTAOpenInstance> Instance, const FGuid& OperationId);

    /**
     * Clears the dirty flag and, on the dirty to clean flip, broadcasts DirtyChanged. A clean instance
     * nobody holds is then removed unless a callback edited it. A callback that renamed it does not keep
     * it cached; the check runs against its current key. Does nothing for a dropped instance.
     *
     * @param Instance The instance whose edits were saved or discarded
     */
    void MarkClean(TSharedPtr<FSGDTAOpenInstance> Instance);

    /**
     * Clears dirty state only when no edit occurred after the supplied revision was prepared.
     *
     * @param Instance The instance whose prepared write completed
     * @param ExpectedRevision The revision serialized by that write
     * @return True when the instance was clean after this call
     */
    bool MarkCleanIfRevisionMatches(TSharedPtr<FSGDTAOpenInstance> Instance, uint32 ExpectedRevision);

    /**
     * Moves an instance without changing its object, dirty flag, holders or revision, then broadcasts
     * OnInstanceRenamed with both normalized paths. Invalid paths, a missing source and equal keys do
     * nothing. A stale destination is dropped first; a destination created by a callback is not overwritten.
     * The caller refreshes the format version and user facing id from the renamed file.
     *
     * @param OldFilePath Previous absolute path
     * @param NewFilePath New absolute path
     * @return True when an instance moved
     */
    bool NotifyRenamed(const FString& OldFilePath, const FString& NewFilePath);

    /**
     * Drops the instance for a deleted file, whether or not it is dirty or held. Holders are expected to
     * close; their later Release calls do nothing.
     *
     * @param FilePath Absolute path of the deleted file
     * @return True when an instance was dropped
     */
    bool NotifyDeleted(const FString& FilePath);

    /**
     * Reloads the instance from disk and clears its dirty flag. The object keeps its pointer when the
     * file's class is unchanged and the file still carries the object's id (ReloadedInPlace). A changed
     * class, or a file recreated as a different asset, gives the instance a new object (Replaced), so a
     * window never edits a different asset under the old identity. Observers are told while the instance
     * is still registered, then a clean instance nobody holds is removed, unless a listener edited it.
     * A failed load preserves the live object, its properties, dirty flag, revision, holders and loaded
     * format version. See the class comment for the limits of an in-place reload.
     *
     * @param FilePath Absolute path of the reverted file
     * @return True when the instance was reloaded
     */
    bool NotifyReverted(const FString& FilePath);

    /**
     * Same as NotifyReverted, and also reports why a reload failed.
     *
     * @param FilePath Absolute path of the reverted file
     * @param OutFailure The load failure kind; None when the reload succeeded or no instance was registered
     * @param OutClassName The class name the file asked for, when the file information was read
     * @return True when the instance was reloaded
     */
    bool NotifyReverted(const FString& FilePath, ESGDTAInstanceLoadFailure& OutFailure, FString& OutClassName);

    /**
     * Drops every instance, dirty or not, without a change or rename notification. Broadcasts
     * OnInstancesReset afterward so holders of entry views can release what they pinned. For shutdown and tests.
     */
    void Reset();

    /**
     * Fires when the dirty flag flips, an instance reloads, or an explicit lifecycle removal drops an
     * instance. Clean-drop notifications are limited to explicit state deletion or replacement, stale
     * destination cleanup during a rename, and class-module unload; ordinary clean, unheld cache eviction is
     * silent. Paths are stable event snapshots; listeners can rename or delete entries, so re-query current
     * state after nested notifications.
     */
    FOnOpenInstanceChanged& OnInstanceChanged() { return InstanceChanged; }

    /**
     * Fires after the map and entry agree on the new key. Both paths remain stable during callbacks.
     * A pure rename does not emit DirtyChanged.
     */
    FOnOpenInstanceRenamed& OnInstanceRenamed() { return InstanceRenamed; }

    /** Fires once Reset has dropped every instance. Not fired by individual removals. */
    FOnOpenInstancesReset& OnInstancesReset() { return InstancesReset; }

private:

    /** Drops instances whose class lives in a module that just unloaded. */
    void Internal_HandleModulesChanged(FName ModuleName, EModuleChangeReason Reason);

    /** Creates a distinct, registry-issued release handle and adds one holder. */
    TSharedPtr<FSGDTAOpenInstanceHandle> Internal_AddHolder(const TSharedRef<FSGDTAOpenInstance>& Instance);

    /** @return True when Instance is the instance currently registered under its own path key. */
    bool Internal_IsRegistered(const FSGDTAOpenInstance& Instance) const;

    /**
     * Removes the entry a notification started with when it is still registered, unedited since the
     * notification, clean and unheld. Checks against the entry's current key, so a callback that renamed
     * the entry cannot leave a clean unheld entry cached.
     */
    void Internal_RemoveIfUnheld(const TSharedRef<FSGDTAOpenInstance>& Instance, uint32 ExpectedRevision);

    /**
     * Removes the instance at a path key and releases its object. Notifies holders when it was dirty or
     * when the caller identifies a lifecycle removal that must also evict clean rows.
     *
     * @param PathKey Normalized path key
     * @param bNotifyWhenClean Whether a clean removal must be sent to holders
     * @return True when an instance was removed
     */
    bool Internal_Remove(const FString& PathKey, bool bNotifyWhenClean = false);

    /** Registered instances by normalized path key. */
    TMap<FString, TSharedRef<FSGDTAOpenInstance>> Instances;

    /** Fires when an instance's dirty flag flips or its object is reloaded or replaced. */
    FOnOpenInstanceChanged InstanceChanged;

    /** Fires once an entry has moved, without pretending its dirty flag changed. */
    FOnOpenInstanceRenamed InstanceRenamed;

    /** Fires once Reset has dropped every instance. */
    FOnOpenInstancesReset InstancesReset;

    /** Handle for the module unload subscription; removed in the destructor. */
    FDelegateHandle ModulesChangedHandle;

    /** The registry the editor module published through SetModuleInstance. */
    static FSGDTAOpenInstanceRegistry* MODULE_INSTANCE;
};
