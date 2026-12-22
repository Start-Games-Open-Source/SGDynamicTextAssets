// Copyright Start Games, Inc. All Rights Reserved.

#include "Editor/SGDTAInstanceLoader.h"

#include "Core/ISGDynamicTextAssetProvider.h"
#include "Engine/Engine.h"
#include "Management/SGDTAFileManager.h"
#include "Management/SGDynamicTextAssetFileInfo.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Serialization/SGDTASerializer.h"
#include "SGDTAEditorLogs.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

FSGDTAInstanceLoadResult FSGDTAInstanceLoader::Load(const FString& FilePath, UObject* ReusableObject)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(FSGDTAInstanceLoader::Load);

    FSGDTAInstanceLoadResult result;
    const TStrongObjectPtr<UObject> reusableObject(ReusableObject);

    if (FilePath.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("Cannot load: empty file path"));
        result.Failure = ESGDTAInstanceLoadFailure::EmptyPath;
        result.Reason = INVTEXT("There is no file path to load.");
        return result;
    }

    FString fileContents;
    if (!FSGDynamicTextAssetFileManager::ReadRawFileContents(FilePath, fileContents))
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("Failed to read file: %s"), *FilePath);
        result.Failure = ESGDTAInstanceLoadFailure::UnreadableFile;
        result.Reason = INVTEXT("The file could not be read.");
        return result;
    }

    const FSGDynamicTextAssetFileInfo fileInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(FilePath);
    if (!fileInfo.bIsValid)
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("Failed to extract file info for: %s"), *FilePath);
        result.Failure = ESGDTAInstanceLoadFailure::InvalidFileInfo;
        result.Reason = INVTEXT("The file has no readable file information.");
        return result;
    }

    // The file's format version lets a later save detect a minor auto-upgrade
    result.FileFormatVersion = fileInfo.FileFormatVersion;
    result.ClassName = fileInfo.ClassName;
    result.bReadFileInfo = true;

    UClass* classToUse = FindFirstObject<UClass>(*fileInfo.ClassName, EFindFirstObjectOptions::EnsureIfAmbiguous);
    if (classToUse && !classToUse->ImplementsInterface(USGDynamicTextAssetProvider::StaticClass()))
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
            TEXT("Resolved class fileInfo.ClassName(%s) does not implement ISGDynamicTextAssetProvider, ignoring"), *fileInfo.ClassName);
        classToUse = nullptr;
    }

    if (!classToUse)
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("Failed to determine class for: %s"), *FilePath);
        result.Failure = ESGDTAInstanceLoadFailure::UnresolvedClass;
        result.Reason = FText::Format(
            INVTEXT("The class fileInfo.ClassName({0}) could not be found, or it is not a dynamic text asset."),
            FText::FromString(fileInfo.ClassName));
        return result;
    }

    // A file that references an abstract class would crash NewObject below (StaticAllocateObject
    // rejects abstract classes), so fail with a reason instead. Every open path funnels through here.
    if (classToUse->HasAnyClassFlags(CLASS_Abstract))
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Error,
            TEXT("Cannot open file FilePath(%s): fileInfo.ClassName(%s) is abstract and cannot be instantiated"),
            *FilePath, *fileInfo.ClassName);
        result.Failure = ESGDTAInstanceLoadFailure::AbstractClass;
        result.Reason = FText::Format(
            INVTEXT("The file references the abstract class fileInfo.ClassName({0}), which cannot be instantiated."),
            FText::FromString(fileInfo.ClassName));
        return result;
    }

    const TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForFile(FilePath);
    if (!serializer.IsValid())
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("No serializer found for: FilePath(%s)"), *FilePath);
        result.Failure = ESGDTAInstanceLoadFailure::NoSerializer;
        result.Reason = INVTEXT("No serializer handles this file extension.");
        return result;
    }

    const bool bReuseObject = ReusableObject && ReusableObject->GetClass() == classToUse;
    TStrongObjectPtr<UObject> stagedObject(
        NewObject<UObject>(GetTransientPackage(), classToUse, NAME_None, RF_Transactional));

    ISGDynamicTextAssetProvider* provider = Cast<ISGDynamicTextAssetProvider>(stagedObject.Get());
    if (!provider)
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("Loaded object does not implement ISGDynamicTextAssetProvider: FilePath(%s)"), *FilePath);
        result.Failure = ESGDTAInstanceLoadFailure::NotAProvider;
        result.Reason = INVTEXT("The loaded object is not a dynamic text asset.");
        return result;
    }

    UEngine::FCopyPropertiesForUnrelatedObjectsParams copyParams;
    copyParams.bDoDelta = false;
    copyParams.bCopyDeprecatedProperties = true;
    copyParams.bNotifyObjectReplacement = false;

    // Start from current values so a field missing from the file keeps its edited value.
    // The engine also copies owned subobjects; the scratch object must not borrow the live ones.
    // Runs only once the serializer and provider are known, so a failure above wastes no copy.
    if (bReuseObject)
    {
        UEngine::CopyPropertiesForUnrelatedObjects(ReusableObject, stagedObject.Get(), copyParams);
    }

    bool bMigrated = false;
    // A serializer can write several fields before failing. Keep all those writes off the live object.
    if (!serializer->DeserializeProvider(fileContents, provider, bMigrated))
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("Failed to deserialize: FilePath(%s)"), *FilePath);
        result.Failure = ESGDTAInstanceLoadFailure::DeserializeFailed;
        result.Reason = INVTEXT("The file contents could not be read.");
        return result;
    }

    if (bMigrated)
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Migrated dynamic text asset to current version: FilePath(%s)"), *FilePath);
    }

    if (provider->GetUserFacingId().IsEmpty() && !fileInfo.UserFacingId.IsEmpty())
    {
        provider->SetUserFacingId(fileInfo.UserFacingId);
    }

    if (bReuseObject)
    {
        // Copy full values, including defaults, and remap instanced children under the live object.
        // A shallow property copy would leave the editor pointing into the discarded scratch object.
        UEngine::CopyPropertiesForUnrelatedObjects(stagedObject.Get(), ReusableObject, copyParams);
        ReusableObject->SetFlags(RF_Transactional);
        result.Object = reusableObject;
    }
    else
    {
        result.Object = MoveTemp(stagedObject);
    }

    UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Loaded dynamic text asset from: FilePath(%s) | UserFacingId(%s)"),
        *FilePath, *provider->GetUserFacingId());

    return result;
}

bool FSGDTAInstanceLoader::DoesObjectMatchDiskIdentity(const FString& FilePath, UObject* Asset)
{
    if (!FSGDynamicTextAssetFileManager::FileExists(FilePath))
    {
        return true;
    }

    const FSGDynamicTextAssetFileInfo fileInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(FilePath);
    if (!fileInfo.Id.IsValid())
    {
        return true;
    }

    ISGDynamicTextAssetProvider* provider = Cast<ISGDynamicTextAssetProvider>(Asset);
    return provider && provider->GetDynamicTextAssetId() == fileInfo.Id;
}
