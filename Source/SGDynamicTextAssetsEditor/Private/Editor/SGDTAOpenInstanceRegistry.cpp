// Copyright Start Games, Inc. All Rights Reserved.

#include "Editor/SGDTAOpenInstanceRegistry.h"

#include "Core/ISGDynamicTextAssetProvider.h"
#include "Editor/SGDTAInstanceLoader.h"
#include "Misc/Paths.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "SGDTAEditorLogs.h"
#include "UObject/Class.h"
#include "UObject/Package.h"

FSGDTAOpenInstanceRegistry* FSGDTAOpenInstanceRegistry::MODULE_INSTANCE = nullptr;

FSGDTAOpenInstanceRegistry::FSGDTAOpenInstanceRegistry()
{
    ModulesChangedHandle = FModuleManager::Get().OnModulesChanged().AddRaw(
        this, &FSGDTAOpenInstanceRegistry::Internal_HandleModulesChanged);
}

FSGDTAOpenInstanceRegistry::~FSGDTAOpenInstanceRegistry()
{
    if (ModulesChangedHandle.IsValid())
    {
        FModuleManager::Get().OnModulesChanged().Remove(ModulesChangedHandle);
        ModulesChangedHandle.Reset();
    }

    Reset();

    if (MODULE_INSTANCE == this)
    {
        MODULE_INSTANCE = nullptr;
    }
}

FSGDTAOpenInstanceRegistry& FSGDTAOpenInstanceRegistry::Get()
{
    checkf(MODULE_INSTANCE != nullptr,
        TEXT("FSGDTAOpenInstanceRegistry::Get() called outside the editor module's lifetime"));
    return *MODULE_INSTANCE;
}

bool FSGDTAOpenInstanceRegistry::IsAvailable()
{
    return MODULE_INSTANCE != nullptr;
}

void FSGDTAOpenInstanceRegistry::SetModuleInstance(FSGDTAOpenInstanceRegistry* Registry)
{
    if (Registry != nullptr)
    {
        checkf(MODULE_INSTANCE == nullptr,
            TEXT("FSGDTAOpenInstanceRegistry is module-owned and must only be published once"));
    }
    MODULE_INSTANCE = Registry;
}

FString FSGDTAOpenInstanceRegistry::MakePathKey(const FString& FilePath)
{
    FString pathKey = FilePath;
    if (pathKey.IsEmpty())
    {
        return pathKey;
    }

    FPaths::NormalizeFilename(pathKey);
    const bool bNetworkPath = pathKey.StartsWith(TEXT("//"));
    FPaths::RemoveDuplicateSlashes(pathKey);
    if (bNetworkPath)
    {
        pathKey.InsertAt(0, TEXT('/')); // Retain the UNC prefix.
    }
    return FPaths::ConvertRelativePathToFull(MoveTemp(pathKey));
}

TSharedPtr<FSGDTAOpenInstanceHandle> FSGDTAOpenInstanceRegistry::Acquire(const FString& FilePath, FText& OutReason)
{
    ESGDTAInstanceLoadFailure failure = ESGDTAInstanceLoadFailure::None;
    FString className;
    return Acquire(FilePath, OutReason, failure, className);
}

TSharedPtr<FSGDTAOpenInstanceHandle> FSGDTAOpenInstanceRegistry::Acquire(const FString& FilePath, FText& OutReason,
    ESGDTAInstanceLoadFailure& OutFailure, FString& OutClassName)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(FSGDTAOpenInstanceRegistry::Acquire);

    OutReason = FText::GetEmpty();
    OutFailure = ESGDTAInstanceLoadFailure::None;
    OutClassName.Reset();
    const FString pathKey = MakePathKey(FilePath);
    if (pathKey.IsEmpty())
    {
        OutReason = INVTEXT("There is no file path to open.");
        OutFailure = ESGDTAInstanceLoadFailure::EmptyPath;
        return nullptr;
    }

    if (const TSharedPtr<FSGDTAOpenInstance> existing = FindInstance(pathKey))
    {
        if (FSGDTAInstanceLoader::DoesObjectMatchDiskIdentity(pathKey, existing->GetEditedObject()))
        {
            return Internal_AddHolder(existing.ToSharedRef());
        }

        // The file at this path is now a different asset than the one registered.
        if (existing->HolderCount > 0)
        {
            OutReason = INVTEXT("The file on disk is a different dynamic text asset than the one a window has open.");
            return nullptr;
        }

        if (existing->bDirty)
        {
            UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
                TEXT("FSGDTAOpenInstanceRegistry::Acquire: Discarded stale instance FilePath(%s) and dropped its unsaved edits"), *pathKey);
        }
        else
        {
            UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
                TEXT("FSGDTAOpenInstanceRegistry::Acquire: Discarded stale instance FilePath(%s)"), *pathKey);
        }
        Internal_Remove(pathKey);
    }

    // Removing a dirty stale entry can call observers. Do not overwrite an entry they just registered.
    if (Instances.Contains(pathKey))
    {
        OutReason = INVTEXT("The open instance changed while the file was being opened. Try opening it again.");
        return nullptr;
    }

    FSGDTAInstanceLoadResult loaded = FSGDTAInstanceLoader::Load(pathKey, nullptr);
    if (!loaded.Succeeded())
    {
        OutReason = loaded.Reason;
        OutFailure = loaded.Failure;
        OutClassName = loaded.ClassName;
        return nullptr;
    }

    if (Instances.Contains(pathKey))
    {
        OutReason = INVTEXT("The open instance changed while the file was being loaded. Try opening it again.");
        return nullptr;
    }

    const TSharedRef<FSGDTAOpenInstance> instance = MakeShared<FSGDTAOpenInstance>();
    instance->Object = MoveTemp(loaded.Object);
    instance->PathKey = pathKey;
    instance->LoadedFileFormatVersion = loaded.FileFormatVersion;
    Instances.Add(pathKey, instance);
    return Internal_AddHolder(instance);
}

TSharedPtr<FSGDTAOpenInstanceHandle> FSGDTAOpenInstanceRegistry::Adopt(const FString& FilePath, UObject* BuiltObject,
    const FSGDynamicTextAssetVersion& LoadedFormatVersion)
{
    const FString pathKey = MakePathKey(FilePath);
    if (pathKey.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
            TEXT("FSGDTAOpenInstanceRegistry::Adopt: Rejected empty FilePath"));
        return nullptr;
    }

    if (!Cast<ISGDynamicTextAssetProvider>(BuiltObject))
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
            TEXT("FSGDTAOpenInstanceRegistry::Adopt: Rejected FilePath(%s), the object is not a dynamic text asset"),
            *pathKey);
        return nullptr;
    }

    if (const TSharedRef<FSGDTAOpenInstance>* found = Instances.Find(pathKey))
    {
        const TSharedRef<FSGDTAOpenInstance> existing = *found;
        if (existing->GetEditedObject() != BuiltObject)
        {
            UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
                TEXT("FSGDTAOpenInstanceRegistry::Adopt: Rejected FilePath(%s), the path already holds a different object"),
                *pathKey);
            return nullptr;
        }

        return Internal_AddHolder(existing);
    }

    // One object under two keys would give one asset two dirty flags that can disagree.
    for (auto itr = Instances.CreateConstIterator(); itr; ++itr)
    {
        if (itr.Value()->GetEditedObject() != BuiltObject)
        {
            continue;
        }

        UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
            TEXT("FSGDTAOpenInstanceRegistry::Adopt: Rejected FilePath(%s), the object is already registered under FilePath(%s)"),
            *pathKey, *itr.Key());
        return nullptr;
    }

    // Documented on Adopt: a registered object must be transactional so editor undo can record it.
    BuiltObject->SetFlags(RF_Transactional);
    const TSharedRef<FSGDTAOpenInstance> instance = MakeShared<FSGDTAOpenInstance>();
    instance->Object = TStrongObjectPtr<UObject>(BuiltObject);
    instance->PathKey = pathKey;
    instance->LoadedFileFormatVersion = LoadedFormatVersion;
    Instances.Add(pathKey, instance);
    return Internal_AddHolder(instance);
}

void FSGDTAOpenInstanceRegistry::Release(const TSharedPtr<FSGDTAOpenInstanceHandle>& Handle)
{
    if (!Handle.IsValid())
    {
        return;
    }

    if (Handle->bReleased)
    {
        return;
    }

    const TSharedPtr<FSGDTAOpenInstance> instance = Handle->Instance;
    if (!Internal_IsRegistered(*instance))
    {
        return;
    }

    // Check registry ownership before consuming the token. A wrong-registry call must not steal it.
    Handle->bReleased = true;
    check(instance->HolderCount > 0);
    --instance->HolderCount;

    if (instance->HolderCount == 0 && !instance->bDirty)
    {
        Internal_Remove(instance->PathKey);
    }
}

TSharedPtr<FSGDTAOpenInstance> FSGDTAOpenInstanceRegistry::FindInstance(const FString& FilePath) const
{
    if (const TSharedRef<FSGDTAOpenInstance>* found = Instances.Find(MakePathKey(FilePath)))
    {
        return *found;
    }
    return nullptr;
}

TSharedPtr<FSGDTAOpenInstance> FSGDTAOpenInstanceRegistry::FindInstanceForObject(const UObject* Object) const
{
    if (!IsValid(Object))
    {
        return nullptr;
    }

    for (auto itr = Instances.CreateConstIterator(); itr; ++itr)
    {
        if (itr.Value()->GetEditedObject() == Object)
        {
            return itr.Value();
        }
    }

    return nullptr;
}

TArray<TSharedRef<FSGDTAOpenInstance>> FSGDTAOpenInstanceRegistry::GetDirtyInstances() const
{
    TArray<TSharedRef<FSGDTAOpenInstance>> dirtyInstances;
    for (auto itr = Instances.CreateConstIterator(); itr; ++itr)
    {
        if (itr.Value()->bDirty)
        {
            dirtyInstances.Add(itr.Value());
        }
    }
    return dirtyInstances;
}

void FSGDTAOpenInstanceRegistry::MarkDirty(TSharedPtr<FSGDTAOpenInstance> Instance)
{
    if (!Instance.IsValid())
    {
        return;
    }

    if (!Internal_IsRegistered(*Instance))
    {
        return;
    }

    ++Instance->Revision;
    if (!Instance->bDirty)
    {
        Instance->bDirty = true;
        const FString pathKey = Instance->PathKey;
        const TStrongObjectPtr<UObject> dispatchObject(Instance->GetEditedObject());
        InstanceChanged.Broadcast(pathKey, ESGDTAOpenInstanceChange::DirtyChanged);
    }
}

void FSGDTAOpenInstanceRegistry::MarkDirtyForUndoRedo(
    TSharedPtr<FSGDTAOpenInstance> Instance,
    const FGuid& OperationId)
{
    if (!Instance.IsValid())
    {
        return;
    }

    if (!Internal_IsRegistered(*Instance))
    {
        return;
    }

    if (!OperationId.IsValid())
    {
        MarkDirty(Instance);
        return;
    }

    if (Instance->LastUndoRedoOperationId == OperationId)
    {
        return;
    }

    Instance->LastUndoRedoOperationId = OperationId;
    MarkDirty(Instance);
}

void FSGDTAOpenInstanceRegistry::MarkClean(TSharedPtr<FSGDTAOpenInstance> Instance)
{
    if (!Instance.IsValid())
    {
        return;
    }

    if (!Internal_IsRegistered(*Instance))
    {
        return;
    }

    if (!Instance->bDirty)
    {
        return;
    }

    Instance->bDirty = false;
    const FString pathKey = Instance->PathKey;
    const uint32 cleanRevision = Instance->Revision;
    const TStrongObjectPtr<UObject> dispatchObject(Instance->GetEditedObject());
    InstanceChanged.Broadcast(pathKey, ESGDTAOpenInstanceChange::DirtyChanged);
    Internal_RemoveIfUnheld(Instance.ToSharedRef(), cleanRevision);
}

bool FSGDTAOpenInstanceRegistry::MarkCleanIfRevisionMatches(
    TSharedPtr<FSGDTAOpenInstance> Instance,
    uint32 ExpectedRevision)
{
    if (!Instance.IsValid())
    {
        return false;
    }

    if (!Internal_IsRegistered(*Instance))
    {
        return false;
    }

    if (Instance->GetRevision() != ExpectedRevision)
    {
        return !Instance->IsDirty();
    }

    MarkClean(Instance);
    return !Instance->IsDirty();
}

bool FSGDTAOpenInstanceRegistry::NotifyRenamed(const FString& OldFilePath, const FString& NewFilePath)
{
    const FString oldKey = MakePathKey(OldFilePath);
    const FString newKey = MakePathKey(NewFilePath);
    if (oldKey.IsEmpty())
    {
        return false;
    }

    if (newKey.IsEmpty())
    {
        return false;
    }

    if (FPaths::GetCleanFilename(oldKey).IsEmpty())
    {
        return false;
    }

    if (FPaths::GetCleanFilename(newKey).IsEmpty())
    {
        return false;
    }

    if (!FPaths::ValidatePath(oldKey))
    {
        return false;
    }

    if (!FPaths::ValidatePath(newKey))
    {
        return false;
    }

    if (oldKey == newKey)
    {
        return false;
    }

    const TSharedPtr<FSGDTAOpenInstance> instance = FindInstance(oldKey);
    if (!instance.IsValid())
    {
        return false;
    }

    if (Internal_Remove(newKey, /*bNotifyWhenClean*/ true))
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
            TEXT("FSGDTAOpenInstanceRegistry::NotifyRenamed: Discarded stale instance at the destination FilePath(%s)"), *newKey);
    }

    // A destination-removal callback may have deleted or moved the source, or filled the destination.
    if (!Internal_IsRegistered(*instance))
    {
        return false;
    }

    if (instance->PathKey != oldKey)
    {
        return false;
    }

    if (Instances.Contains(newKey))
    {
        return false;
    }

    Instances.Remove(oldKey);
    instance->PathKey = newKey;
    Instances.Add(newKey, instance.ToSharedRef());

    const TStrongObjectPtr<UObject> dispatchObject(instance->GetEditedObject());
    InstanceRenamed.Broadcast(oldKey, newKey);
    return true;
}

bool FSGDTAOpenInstanceRegistry::NotifyDeleted(const FString& FilePath)
{
    return Internal_Remove(MakePathKey(FilePath), /*bNotifyWhenClean*/ true);
}

bool FSGDTAOpenInstanceRegistry::NotifyReverted(const FString& FilePath)
{
    ESGDTAInstanceLoadFailure failure = ESGDTAInstanceLoadFailure::None;
    FString className;
    return NotifyReverted(FilePath, failure, className);
}

bool FSGDTAOpenInstanceRegistry::NotifyReverted(const FString& FilePath, ESGDTAInstanceLoadFailure& OutFailure,
    FString& OutClassName)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(FSGDTAOpenInstanceRegistry::NotifyReverted);

    OutFailure = ESGDTAInstanceLoadFailure::None;
    OutClassName.Reset();
    const FString pathKey = MakePathKey(FilePath);
    const TSharedPtr<FSGDTAOpenInstance> instance = FindInstance(pathKey);
    if (!instance.IsValid())
    {
        return false;
    }

    // A file recreated as a different asset must not be loaded into the old object, or the window
    // would edit a different asset under the old identity. Load a new object instead (Replaced).
    UObject* liveObject = instance->GetEditedObject();
    UObject* reusableObject = nullptr;
    if (FSGDTAInstanceLoader::DoesObjectMatchDiskIdentity(pathKey, liveObject))
    {
        reusableObject = liveObject;
    }

    FSGDTAInstanceLoadResult loaded = FSGDTAInstanceLoader::Load(pathKey, reusableObject);
    if (!loaded.Succeeded())
    {
        OutFailure = loaded.Failure;
        OutClassName = loaded.ClassName;
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
            TEXT("FSGDTAOpenInstanceRegistry::NotifyReverted: Failed to reload FilePath(%s)"), *pathKey);
        return false;
    }

    if (!Internal_IsRegistered(*instance))
    {
        return false;
    }

    if (instance->PathKey != pathKey)
    {
        return false;
    }

    const bool bReplaced = loaded.Object.Get() != instance->GetEditedObject();
    if (bReplaced)
    {
        instance->Object = MoveTemp(loaded.Object);
    }

    const bool bWasDirty = instance->bDirty;
    instance->LoadedFileFormatVersion = loaded.FileFormatVersion;
    instance->bDirty = false;
    const uint32 loadedRevision = ++instance->Revision;
    const TStrongObjectPtr<UObject> dispatchObject(instance->GetEditedObject());

    InstanceChanged.Broadcast(pathKey,
        bReplaced ? ESGDTAOpenInstanceChange::Replaced : ESGDTAOpenInstanceChange::ReloadedInPlace);

    // A listener can delete, replace or edit the instance. Do not report its old clean state afterward.
    if (!Internal_IsRegistered(*instance))
    {
        return true;
    }

    if (instance->Revision != loadedRevision)
    {
        return true;
    }

    if (bWasDirty)
    {
        const FString dirtyKey = instance->PathKey;
        InstanceChanged.Broadcast(dirtyKey, ESGDTAOpenInstanceChange::DirtyChanged);
    }

    Internal_RemoveIfUnheld(instance.ToSharedRef(), loadedRevision);
    return true;
}

void FSGDTAOpenInstanceRegistry::Reset()
{
    for (auto itr = Instances.CreateIterator(); itr; ++itr)
    {
        itr.Value()->Object.Reset();
        itr.Value()->HolderCount = 0;
        itr.Value()->bDirty = false;
    }
    Instances.Empty();

    // Entry views handed out earlier now report no object. Let their holders release what they pinned.
    InstancesReset.Broadcast();
}

void FSGDTAOpenInstanceRegistry::Internal_HandleModulesChanged(FName ModuleName, EModuleChangeReason Reason)
{
    if (Reason != EModuleChangeReason::ModuleUnloaded)
    {
        return;
    }

    // Native classes live in the module's script package. An instance must not keep a dead class alive.
    const FString scriptPackageName = FString::Printf(TEXT("/Script/%s"), *ModuleName.ToString());
    TArray<FString> staleKeys;
    for (auto itr = Instances.CreateConstIterator(); itr; ++itr)
    {
        const UObject* object = itr.Value()->GetEditedObject();
        const UClass* objectClass = object ? object->GetClass() : nullptr;
        if (objectClass && objectClass->GetOutermost()->GetName() == scriptPackageName)
        {
            staleKeys.Add(itr.Key());
        }
    }

    for (const FString& staleKey : staleKeys)
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
            TEXT("FSGDTAOpenInstanceRegistry::Internal_HandleModulesChanged: Dropped instance FilePath(%s), module(%s) unloaded"),
            *staleKey, *ModuleName.ToString());
        Internal_Remove(staleKey, /*bNotifyWhenClean*/ true);
    }
}

TSharedPtr<FSGDTAOpenInstanceHandle> FSGDTAOpenInstanceRegistry::Internal_AddHolder(
    const TSharedRef<FSGDTAOpenInstance>& Instance)
{
    ++Instance->HolderCount;
    return MakeShareable(new FSGDTAOpenInstanceHandle(Instance));
}

bool FSGDTAOpenInstanceRegistry::Internal_IsRegistered(const FSGDTAOpenInstance& Instance) const
{
    const TSharedRef<FSGDTAOpenInstance>* found = Instances.Find(Instance.PathKey);
    return found && &found->Get() == &Instance;
}

void FSGDTAOpenInstanceRegistry::Internal_RemoveIfUnheld(const TSharedRef<FSGDTAOpenInstance>& Instance,
    uint32 ExpectedRevision)
{
    // Checks the entry under its current key, so a listener that renamed it cannot leave it cached.
    if (!Internal_IsRegistered(*Instance))
    {
        return;
    }

    if (Instance->Revision != ExpectedRevision)
    {
        return;
    }

    if (Instance->bDirty)
    {
        return;
    }

    if (Instance->HolderCount != 0)
    {
        return;
    }

    Internal_Remove(Instance->PathKey);
}

bool FSGDTAOpenInstanceRegistry::Internal_Remove(const FString& PathKey, bool bNotifyWhenClean)
{
    // The caller may pass an entry's own key. Callbacks can remove or rename entries, so keep the event key stable.
    const FString removedKey = PathKey;
    const TSharedPtr<FSGDTAOpenInstance> instance = FindInstance(removedKey);
    if (!instance.IsValid())
    {
        return false;
    }

    const bool bWasDirty = instance->bDirty;
    Instances.Remove(removedKey);

    // A handle left behind must not keep the object, or its class, alive.
    instance->Object.Reset();
    instance->HolderCount = 0;
    instance->bDirty = false;

    bool bShouldNotify = bWasDirty;
    if (bNotifyWhenClean)
    {
        bShouldNotify = true;
    }

    if (bShouldNotify)
    {
        InstanceChanged.Broadcast(removedKey, ESGDTAOpenInstanceChange::DirtyChanged);
    }
    return true;
}
