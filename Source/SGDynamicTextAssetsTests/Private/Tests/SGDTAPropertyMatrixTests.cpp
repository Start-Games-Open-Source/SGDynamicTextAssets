// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_WORKER

#include <type_traits>

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Templates/Function.h"
#include "UObject/Package.h"

#include "Core/ISGDynamicTextAssetProvider.h"
#include "Core/SGDynamicTextAssetId.h"
#include "Core/SGDynamicTextAssetVersion.h"
#include "Editor/SGDTAInstanceLoader.h"
#include "Editor/SGDTAOpenInstanceRegistry.h"
#include "Editor/SGDTAPropertyMatrixToolkit.h"
#include "Editor/SGDTAWritePipeline.h"
#include "Management/SGDTAFileManager.h"
#include "Serialization/SGDTASerializer.h"
#include "Statics/SGDTAConstants.h"
#include "Utilities/SGDTASourceControl.h"

#include "Tests/SGDTAHardReferenceTestTypes.h"
#include "Tests/SGDTAXmlUnitTest.h"
#include "Tests/SGDTAYamlUnitTest.h"
#include "Tests/SGDynamicTextAssetUnitTest.h"

/**
 * Property matrix automation suite (Plugins.StartGames.SGDynamicTextAssets.Editor.PropertyMatrix).
 *
 * Covers the pieces the property matrix is built on, without any window, toolkit or dialog:
 *   - The open-instance registry: one shared object per file, path key normalization, dirty
 *     aggregation across several entries, holder accounting, rename re-keying and reloads.
 *   - The batch save rules: prepare over a batch, the validation and read-only decisions applied
 *     as input values, the identity guard and the round trip through all three file formats.
 *   - The toolkit's static helpers: the shared base class of a mixed selection and the default
 *     pinned columns, called directly without creating a toolkit.
 *
 * Every test that needs a registry builds its own, so the editor module's registry is never read or changed.
 * Only Registry.SharesInstance and BulkSave.MixedFormatRoundTrip touch disk; each writes into its
 * own folder under the automation temp directory and removes it on exit, including on failure.
 * The other tests build every object in memory and never create a file or folder.
 */
namespace SGDTAPropertyMatrixTestUtils
{
    /** @return A unique absolute folder path under the automation temp directory. The folder is not created. */
    static FString MakeUniqueDirectoryPath()
    {
        const FString folderName = TEXT("SGDTAPropertyMatrix_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::AutomationTransientDir(), folderName));
    }

    /** Builds a test asset in memory with a fresh id, a user facing id and a valid version. */
    template<typename TAssetClass>
    static TAssetClass* MakeAsset(const FString& UserFacingId, const FString& TestName)
    {
        TAssetClass* asset = NewObject<TAssetClass>(GetTransientPackage());
        asset->SetDynamicTextAssetId(FSGDynamicTextAssetId::NewGeneratedId());
        asset->SetUserFacingId(UserFacingId);
        asset->SetVersion(FSGDynamicTextAssetVersion(1, 0, 0));
        asset->TestName = TestName;
        return asset;
    }

    /** @return The file format version the serializer for this path writes, so a prepare never migrates. */
    static FSGDynamicTextAssetVersion GetCurrentFormatVersion(const FString& FilePath)
    {
        const TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForFile(FilePath);
        if (!serializer.IsValid())
        {
            return FSGDynamicTextAssetVersion();
        }
        return serializer->GetFileFormatVersion();
    }

    /**
     * Serializes an asset in the format its path names and writes it directly, without the file
     * manager's change broadcast, so a test can set up a file before it starts counting changes.
     */
    static bool WriteAssetFile(const FString& FilePath, UObject* Asset, FString& OutText)
    {
        const TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForFile(FilePath);
        if (!serializer.IsValid())
        {
            return false;
        }

        const ISGDynamicTextAssetProvider* provider = Cast<ISGDynamicTextAssetProvider>(Asset);
        if (!provider)
        {
            return false;
        }

        if (!serializer->SerializeProvider(provider, OutText))
        {
            return false;
        }
        return FFileHelper::SaveStringToFile(OutText, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    }

    /** @return The reason recorded for an index, or an empty string when the index has none. */
    static FString GetReason(const TMap<int32, FText>& Reasons, int32 Index)
    {
        const FText* reason = Reasons.Find(Index);
        if (!reason)
        {
            return FString();
        }
        return reason->ToString();
    }

    /** @return The path keys of every dirty entry, sorted so the result does not depend on map order. */
    static TArray<FString> GetSortedDirtyKeys(const FSGDTAOpenInstanceRegistry& Registry)
    {
        TArray<FString> dirtyKeys;
        for (const TSharedRef<FSGDTAOpenInstance>& dirtyInstance : Registry.GetDirtyInstances())
        {
            dirtyKeys.Add(dirtyInstance->GetPathKey());
        }
        dirtyKeys.Sort();
        return dirtyKeys;
    }

    /** Edits the two plain test properties every test asset class shares. */
    template<typename TAssetClass>
    static bool ApplyEdit(UObject* Asset, const FString& TestName, int32 TestCount)
    {
        TAssetClass* typedAsset = Cast<TAssetClass>(Asset);
        if (!typedAsset)
        {
            return false;
        }

        typedAsset->TestName = TestName;
        typedAsset->TestCount = TestCount;
        return true;
    }

    /** @return True when the object is of the class and carries exactly the edit ApplyEdit made. */
    template<typename TAssetClass>
    static bool HasEdit(const UObject* Asset, const FString& TestName, int32 TestCount)
    {
        const TAssetClass* typedAsset = Cast<TAssetClass>(Asset);
        if (!typedAsset)
        {
            return false;
        }

        if (!typedAsset->TestName.Equals(TestName, ESearchCase::CaseSensitive))
        {
            return false;
        }
        return typedAsset->TestCount == TestCount;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTAPropertyMatrix_Registry_SharesInstance,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.PropertyMatrix.Registry.SharesInstance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAPropertyMatrix_Registry_SharesInstance::RunTest(const FString& Parameters)
{
    using namespace SGDTAPropertyMatrixTestUtils;

    const FString directory = MakeUniqueDirectoryPath();
    ON_SCOPE_EXIT
    {
        IFileManager::Get().DeleteDirectory(*directory, false, true);
    };
    if (!TestTrue(TEXT("Create the temporary folder"), IFileManager::Get().MakeDirectory(*directory, true)))
    {
        return false;
    }

    AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);
    AddExpectedErrorPlain(TEXT("JSON missing KEY_DATA("), EAutomationExpectedErrorFlags::Contains, 1);
    AddExpectedErrorPlain(TEXT("Failed to deserialize: FilePath("), EAutomationExpectedErrorFlags::Contains, 1);
    AddExpectedMessagePlain(TEXT("FSGDTAOpenInstanceRegistry::NotifyReverted: Failed to reload FilePath("),
        ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

    // Listener state is declared before the registry so it outlives every callback.
    int32 reloadedCount = 0;
    int32 replacedCount = 0;
    int32 dirtyChangedCount = 0;
    TFunction<void(const FString&)> reloadAction;
    TFunction<void(const FString&)> dirtyAction;
    TArray<TPair<FString, FString>> renameEvents;
    TArray<const UObject*> renameNewLookupObjects;
    TArray<bool> renameOldLookupFound;
    TSharedPtr<FSGDTAOpenInstance> reloadListenerEntry = nullptr;
    FString reloadListenerName;
    TSharedPtr<FSGDTAOpenInstanceHandle> listenerHold = nullptr;
    bool bReentrantRenameMoved = false;
    TSharedPtr<FSGDTAOpenInstanceHandle> unrelatedHandle = nullptr;

    FSGDTAOpenInstanceRegistry registry;

    // Each action runs at most once, for the next matching change only.
    registry.OnInstanceChanged().AddLambda(
        [&reloadedCount, &replacedCount, &dirtyChangedCount, &reloadAction, &dirtyAction](
            const FString& PathKey, ESGDTAOpenInstanceChange Change)
        {
            TFunction<void(const FString&)> pendingAction;
            if (Change == ESGDTAOpenInstanceChange::ReloadedInPlace)
            {
                ++reloadedCount;
                pendingAction = MoveTemp(reloadAction);
                reloadAction = nullptr;
            }
            else if (Change == ESGDTAOpenInstanceChange::Replaced)
            {
                ++replacedCount;
            }
            else if (Change == ESGDTAOpenInstanceChange::DirtyChanged)
            {
                ++dirtyChangedCount;
                pendingAction = MoveTemp(dirtyAction);
                dirtyAction = nullptr;
            }

            if (pendingAction)
            {
                pendingAction(PathKey);
            }
        });
    registry.OnInstanceRenamed().AddLambda(
        [&registry, &renameEvents, &renameNewLookupObjects, &renameOldLookupFound](
            const FString& OldPathKey, const FString& NewPathKey)
        {
            renameEvents.Emplace(OldPathKey, NewPathKey);
            const TSharedPtr<FSGDTAOpenInstance> newEntry = registry.FindInstance(NewPathKey);
            renameNewLookupObjects.Add(newEntry.IsValid() ? newEntry->GetEditedObject() : nullptr);
            renameOldLookupFound.Add(registry.FindInstance(OldPathKey).IsValid());
        });

    // Two acquirers that spell the same file differently share one object.
    const FString filePath = FPaths::Combine(directory, TEXT("Shared") + SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    FString fileText;
    if (!TestTrue(TEXT("Write the shared JSON file"),
        WriteAssetFile(filePath, MakeAsset<USGDynamicTextAssetUnitTest>(TEXT("PropertyMatrixShared"), TEXT("OnDisk")), fileText)))
    {
        return false;
    }

    const FString pathKey = FSGDTAOpenInstanceRegistry::MakePathKey(filePath);
    const FString backslashPath = filePath.Replace(TEXT("/"), TEXT("\\"));
    const FString doubledSlashPath = FPaths::GetPath(filePath) + TEXT("//") + FPaths::GetCleanFilename(filePath);
    FText reason;
    const TSharedPtr<FSGDTAOpenInstanceHandle> firstHandle = registry.Acquire(backslashPath, reason);
    if (!TestTrue(TEXT("The first acquirer opens the file through a backslash path"), firstHandle.IsValid()))
    {
        return false;
    }
    const TSharedPtr<FSGDTAOpenInstanceHandle> secondHandle = registry.Acquire(doubledSlashPath, reason);
    if (!TestTrue(TEXT("The second acquirer opens the file through a doubled slash path"), secondHandle.IsValid()))
    {
        return false;
    }

    const TSharedPtr<FSGDTAOpenInstance> instance = firstHandle->GetInstance();
    UObject* sharedObject = instance->GetEditedObject();
    USGDynamicTextAssetUnitTest* sharedAsset = Cast<USGDynamicTextAssetUnitTest>(sharedObject);
    if (!TestNotNull(TEXT("The shared object is the unit test class"), sharedAsset))
    {
        return false;
    }
    TestTrue(TEXT("Both acquirers share one entry"), secondHandle->GetInstance() == instance);
    TestTrue(TEXT("Each acquisition is a distinct handle"), firstHandle != secondHandle);
    TestEqual(TEXT("Both acquirers are counted as holders"), instance->GetHolderCount(), 2);
    TestEqual(TEXT("The entry is keyed by the normalized path key"), instance->GetPathKey(), pathKey);
    TestTrue(TEXT("A lookup that differs only in case finds the same entry"),
        registry.FindInstance(filePath.ToUpper()) == instance);
    TestEqual(TEXT("The shared object carries the file's values"), sharedAsset->TestName, TEXT("OnDisk"));
    TestTrue(TEXT("The entry records the file's format version"),
        instance->GetLoadedFileFormatVersion() == GetCurrentFormatVersion(filePath));

    registry.Release(firstHandle);
    TestEqual(TEXT("Releasing one acquirer leaves one holder"), instance->GetHolderCount(), 1);
    TestTrue(TEXT("The entry stays while the other acquirer holds it"), registry.FindInstance(pathKey) == instance);

    // An unsaved edit keeps the entry after its last holder goes.
    sharedAsset->TestName = TEXT("EditedInMemory");
    registry.MarkDirty(instance);
    registry.Release(secondHandle);
    TestTrue(TEXT("A dirty entry stays after its last holder releases"), registry.FindInstance(pathKey) == instance);
    TestEqual(TEXT("The retained dirty entry has no holders"), instance->GetHolderCount(), 0);

    // A successful reload shows the listener a registered object, and an edit made there survives cleanup.
    reloadAction = [&registry, &reloadListenerEntry, &reloadListenerName](const FString& PathKey)
    {
        reloadListenerEntry = registry.FindInstance(PathKey);
        const USGDynamicTextAssetUnitTest* reloadedAsset = reloadListenerEntry.IsValid()
            ? Cast<USGDynamicTextAssetUnitTest>(reloadListenerEntry->GetEditedObject())
            : nullptr;
        reloadListenerName = reloadedAsset ? reloadedAsset->TestName : FString();
        registry.MarkDirty(reloadListenerEntry);
    };
    TestTrue(TEXT("A readable file reloads"), registry.NotifyReverted(pathKey));
    TestEqual(TEXT("The reload is reported in place once"), reloadedCount, 1);
    TestEqual(TEXT("A same-class reload never replaces the object"), replacedCount, 0);
    TestTrue(TEXT("The reload listener finds the entry still registered"), reloadListenerEntry == instance);
    TestEqual(TEXT("The reload listener sees the file's values"), reloadListenerName, TEXT("OnDisk"));
    TestTrue(TEXT("The reload keeps the object's pointer"), instance->GetEditedObject() == sharedObject);
    TestTrue(TEXT("An edit made inside the reload listener keeps the entry"), registry.FindInstance(pathKey) == instance);
    TestTrue(TEXT("An edit made inside the reload listener keeps the entry dirty"), instance->IsDirty());

    // An acquisition made inside the reload listener survives cleanup.
    reloadAction = [&registry, &listenerHold](const FString& PathKey)
    {
        FText listenerReason;
        listenerHold = registry.Acquire(PathKey, listenerReason);
    };
    TestTrue(TEXT("The file reloads again"), registry.NotifyReverted(pathKey));
    if (!TestTrue(TEXT("The reload listener acquires the entry"), listenerHold.IsValid()))
    {
        return false;
    }
    TestTrue(TEXT("The listener's acquisition holds the same entry"), listenerHold->GetInstance() == instance);
    TestTrue(TEXT("An acquisition made inside the reload listener keeps the entry"), registry.FindInstance(pathKey) == instance);
    TestFalse(TEXT("The reload clears the dirty flag"), instance->IsDirty());
    TestEqual(TEXT("The listener's acquisition is the only holder"), instance->GetHolderCount(), 1);

    // A readable file whose data fails to deserialize leaves the live entry exactly as it was.
    sharedAsset->TestName = TEXT("KeptAfterFailedReload");
    registry.MarkDirty(instance);
    const FSGDynamicTextAssetVersion sentinelFormatVersion(9, 8, 7);
    instance->SetLoadedFileFormatVersion(sentinelFormatVersion);
    const FSGDynamicTextAssetId idBeforeFailure = sharedAsset->GetDynamicTextAssetId();
    const uint32 revisionBeforeFailure = instance->GetRevision();
    const int32 reloadedBeforeFailure = reloadedCount;
    const int32 replacedBeforeFailure = replacedCount;
    const int32 dirtyChangedBeforeFailure = dirtyChangedCount;

    FString corruptText = fileText;
    const FString dataKey = FString::Printf(TEXT("\"%s\""), *ISGDynamicTextAssetSerializer::KEY_DATA);
    const FString renamedDataKey = FString::Printf(TEXT("\"%sRemoved\""), *ISGDynamicTextAssetSerializer::KEY_DATA);
    if (!TestEqual(TEXT("The data block key appears once in the file"),
        corruptText.ReplaceInline(*dataKey, *renamedDataKey, ESearchCase::CaseSensitive), 1))
    {
        return false;
    }
    if (!TestTrue(TEXT("Write a file whose data block cannot be read"),
        FFileHelper::SaveStringToFile(corruptText, *filePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)))
    {
        return false;
    }

    TestFalse(TEXT("A file whose data fails to deserialize does not reload"), registry.NotifyReverted(pathKey));
    TestEqual(TEXT("A failed reload reports no reload"), reloadedCount, reloadedBeforeFailure);
    TestEqual(TEXT("A failed reload reports no replacement"), replacedCount, replacedBeforeFailure);
    TestEqual(TEXT("A failed reload reports no dirty change"), dirtyChangedCount, dirtyChangedBeforeFailure);
    TestTrue(TEXT("A failed reload keeps the entry"), registry.FindInstance(pathKey) == instance);
    TestTrue(TEXT("A failed reload keeps the object's pointer"), instance->GetEditedObject() == sharedObject);
    TestEqual(TEXT("A failed reload keeps the edited value"), sharedAsset->TestName, TEXT("KeptAfterFailedReload"));
    TestTrue(TEXT("A failed reload keeps the object's id"), sharedAsset->GetDynamicTextAssetId() == idBeforeFailure);
    TestTrue(TEXT("A failed reload keeps the entry dirty"), instance->IsDirty());
    TestTrue(TEXT("A failed reload keeps the revision"), instance->GetRevision() == revisionBeforeFailure);
    TestTrue(TEXT("A failed reload keeps the loaded format version"),
        instance->GetLoadedFileFormatVersion() == sentinelFormatVersion);
    TestEqual(TEXT("A failed reload keeps the holders"), instance->GetHolderCount(), 1);

    // A rename re-keys the entry and keeps its object, dirty flag, holder and revision.
    const FString renamedPath = FPaths::Combine(directory, TEXT("Renamed") + SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    const FString renamedKey = FSGDTAOpenInstanceRegistry::MakePathKey(renamedPath);
    const uint32 revisionBeforeRename = instance->GetRevision();
    const int32 dirtyChangedBeforeRename = dirtyChangedCount;
    if (!TestTrue(TEXT("A rename given a backslash path moves the entry"), registry.NotifyRenamed(backslashPath, renamedPath)))
    {
        return false;
    }
    if (!TestEqual(TEXT("A rename broadcasts one rename event"), renameEvents.Num(), 1))
    {
        return false;
    }
    TestEqual(TEXT("The rename event carries the old normalized key"), renameEvents[0].Key, pathKey);
    TestEqual(TEXT("The rename event carries the new normalized key"), renameEvents[0].Value, renamedKey);
    TestTrue(TEXT("During the rename callback the new key finds the retained object"),
        renameNewLookupObjects[0] == sharedObject);
    TestFalse(TEXT("During the rename callback the old key finds nothing"), renameOldLookupFound[0]);
    TestTrue(TEXT("After the rename the new path finds the entry"), registry.FindInstance(renamedPath) == instance);
    TestEqual(TEXT("The entry reports its new key"), instance->GetPathKey(), renamedKey);
    TestFalse(TEXT("After the rename the old key finds nothing"), registry.FindInstance(pathKey).IsValid());
    TestTrue(TEXT("The renamed entry keeps its object"), instance->GetEditedObject() == sharedObject);
    TestTrue(TEXT("The renamed entry stays dirty"), instance->IsDirty());
    TestEqual(TEXT("The renamed entry keeps its holder"), instance->GetHolderCount(), 1);
    TestTrue(TEXT("A rename keeps the revision"), instance->GetRevision() == revisionBeforeRename);
    TestEqual(TEXT("A rename reports no dirty change"), dirtyChangedCount, dirtyChangedBeforeRename);
    TestTrue(TEXT("The listener's handle follows the renamed entry"), listenerHold->GetInstance() == instance);

    // A rename made while the clear is reported must not let cleanup touch an unrelated entry at the vacated key.
    registry.Release(listenerHold);
    TestTrue(TEXT("The dirty renamed entry stays after its last holder releases"),
        registry.FindInstance(renamedPath) == instance);

    const FString movedAgainPath = FPaths::Combine(directory, TEXT("MovedAgain") + SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    USGDynamicTextAssetUnitTest* unrelatedAsset = MakeAsset<USGDynamicTextAssetUnitTest>(TEXT("PropertyMatrixUnrelated"), TEXT("Unrelated"));
    const FSGDynamicTextAssetVersion formatVersion = GetCurrentFormatVersion(filePath);
    dirtyAction = [&registry, &bReentrantRenameMoved, &unrelatedHandle, movedAgainPath, unrelatedAsset, formatVersion](
        const FString& PathKey)
    {
        bReentrantRenameMoved = registry.NotifyRenamed(PathKey, movedAgainPath);
        unrelatedHandle = registry.Adopt(PathKey, unrelatedAsset, formatVersion);
    };
    registry.MarkClean(instance);

    TestTrue(TEXT("A rename made inside the dirty change callback moves the entry"), bReentrantRenameMoved);
    TestEqual(TEXT("The reentrant rename broadcasts one more rename event"), renameEvents.Num(), 2);
    if (!TestTrue(TEXT("An unrelated object is adopted at the vacated key inside the callback"), unrelatedHandle.IsValid()))
    {
        return false;
    }
    const TSharedPtr<FSGDTAOpenInstance> unrelatedEntry = registry.FindInstance(renamedPath);
    if (!TestTrue(TEXT("Cleanup leaves the unrelated entry at the vacated key"), unrelatedEntry.IsValid()))
    {
        return false;
    }
    TestTrue(TEXT("The unrelated entry keeps its own object"), unrelatedEntry->GetEditedObject() == unrelatedAsset);
    TestEqual(TEXT("The unrelated entry keeps its holder"), unrelatedEntry->GetHolderCount(), 1);
    TestFalse(TEXT("The clean, unheld entry is removed under its current key"),
        registry.FindInstance(movedAgainPath).IsValid());
    TestNull(TEXT("The removed entry no longer reports an object"), instance->GetEditedObject());

    // The last hold on a clean entry removes it.
    registry.Release(unrelatedHandle);
    TestTrue(TEXT("Releasing the last hold on a clean entry empties the registry"), registry.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTAPropertyMatrix_Registry_DirtyAggregation,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.PropertyMatrix.Registry.DirtyAggregation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAPropertyMatrix_Registry_DirtyAggregation::RunTest(const FString& Parameters)
{
    using namespace SGDTAPropertyMatrixTestUtils;

    // A lookup result is an entry view, so it can never be passed where an acquisition is expected.
    static_assert(!std::is_convertible_v<TSharedPtr<FSGDTAOpenInstance>, TSharedPtr<FSGDTAOpenInstanceHandle>>,
        "An entry view must not convert to an acquisition handle");
    static_assert(!std::is_convertible_v<TSharedRef<FSGDTAOpenInstance>, TSharedPtr<FSGDTAOpenInstanceHandle>>,
        "An entry reference must not convert to an acquisition handle");
    static_assert(!std::is_constructible_v<FSGDTAOpenInstanceHandle, const TSharedRef<FSGDTAOpenInstance>&>,
        "Only the registry can turn an entry into an acquisition handle");

    // Paths only. This test never creates the folder or any file.
    const FString directory = MakeUniqueDirectoryPath();
    const FString pathA = FPaths::Combine(directory, TEXT("DirtyA") + SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    const FString pathB = FPaths::Combine(directory, TEXT("DirtyB") + SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    const FString pathC = FPaths::Combine(directory, TEXT("DirtyC") + SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    const FString keyA = FSGDTAOpenInstanceRegistry::MakePathKey(pathA);
    const FString keyB = FSGDTAOpenInstanceRegistry::MakePathKey(pathB);
    const FString keyC = FSGDTAOpenInstanceRegistry::MakePathKey(pathC);
    const FSGDynamicTextAssetVersion formatVersion = GetCurrentFormatVersion(pathA);

    TMap<FString, int32> dirtyChangeCounts;
    FSGDTAOpenInstanceRegistry registry;
    registry.OnInstanceChanged().AddLambda(
        [&dirtyChangeCounts](const FString& PathKey, ESGDTAOpenInstanceChange Change)
        {
            if (Change == ESGDTAOpenInstanceChange::DirtyChanged)
            {
                ++dirtyChangeCounts.FindOrAdd(PathKey);
            }
        });

    USGDynamicTextAssetUnitTest* assetA = MakeAsset<USGDynamicTextAssetUnitTest>(TEXT("DirtyA"), TEXT("A"));
    USGDynamicTextAssetUnitTest* assetB = MakeAsset<USGDynamicTextAssetUnitTest>(TEXT("DirtyB"), TEXT("B"));
    USGDynamicTextAssetUnitTest* assetC = MakeAsset<USGDynamicTextAssetUnitTest>(TEXT("DirtyC"), TEXT("C"));
    const TSharedPtr<FSGDTAOpenInstanceHandle> handleA1 = registry.Adopt(pathA, assetA, formatVersion);
    const TSharedPtr<FSGDTAOpenInstanceHandle> handleA2 = registry.Adopt(pathA, assetA, formatVersion);
    const TSharedPtr<FSGDTAOpenInstanceHandle> handleB = registry.Adopt(pathB, assetB, formatVersion);
    const TSharedPtr<FSGDTAOpenInstanceHandle> handleC = registry.Adopt(pathC, assetC, formatVersion);
    if (!TestTrue(TEXT("The first adoption of A succeeds"), handleA1.IsValid()))
    {
        return false;
    }
    if (!TestTrue(TEXT("The second adoption of A succeeds"), handleA2.IsValid()))
    {
        return false;
    }
    if (!TestTrue(TEXT("The adoption of B succeeds"), handleB.IsValid()))
    {
        return false;
    }
    if (!TestTrue(TEXT("The adoption of C succeeds"), handleC.IsValid()))
    {
        return false;
    }

    const TSharedPtr<FSGDTAOpenInstance> instanceA = handleA1->GetInstance();
    const TSharedPtr<FSGDTAOpenInstance> instanceB = handleB->GetInstance();
    TestTrue(TEXT("Adopting the same object twice shares one entry"), handleA2->GetInstance() == instanceA);
    TestTrue(TEXT("Adopting the same object twice gives distinct handles"), handleA1 != handleA2);
    TestEqual(TEXT("The object held twice has two holders"), instanceA->GetHolderCount(), 2);
    TestTrue(TEXT("Nothing is dirty after adoption"), registry.GetDirtyInstances().IsEmpty());

    // Edits through both handles of A and through B.
    registry.MarkDirty(handleA1->GetInstance());
    registry.MarkDirty(handleA2->GetInstance());
    registry.MarkDirty(handleB->GetInstance());
    TArray<FString> expectedDirtyKeys = {keyA, keyB};
    expectedDirtyKeys.Sort();
    TestTrue(TEXT("The dirty keys are exactly A and B"), GetSortedDirtyKeys(registry) == expectedDirtyKeys);
    TestFalse(TEXT("The aggregate dirty flag is set"), registry.GetDirtyInstances().IsEmpty());
    TestEqual(TEXT("A reports one dirty change for edits through two handles"), dirtyChangeCounts.FindRef(keyA), 1);
    TestEqual(TEXT("B reports one dirty change"), dirtyChangeCounts.FindRef(keyB), 1);
    TestEqual(TEXT("C reports no dirty change"), dirtyChangeCounts.FindRef(keyC), 0);

    // A clear is refused when the entry changed after the revision a save prepared.
    const uint32 preparedRevision = instanceA->GetRevision();
    registry.MarkDirty(instanceA);
    TestFalse(TEXT("A clear at a stale prepared revision is refused"),
        registry.MarkCleanIfRevisionMatches(instanceA, preparedRevision));
    TestTrue(TEXT("A stays dirty after the refused clear"), instanceA->IsDirty());
    TestEqual(TEXT("The refused clear reports no dirty change"), dirtyChangeCounts.FindRef(keyA), 1);
    TestTrue(TEXT("A clear at the current revision succeeds"),
        registry.MarkCleanIfRevisionMatches(instanceA, instanceA->GetRevision()));
    TestEqual(TEXT("A reports its clear"), dirtyChangeCounts.FindRef(keyA), 2);
    TestTrue(TEXT("A held entry stays after its clear"), registry.FindInstance(pathA) == instanceA);
    TestTrue(TEXT("Only B is dirty"), GetSortedDirtyKeys(registry) == TArray<FString>{keyB});

    registry.MarkClean(instanceB);
    TestTrue(TEXT("The aggregate dirty flag clears with the last dirty entry"), registry.GetDirtyInstances().IsEmpty());
    TestEqual(TEXT("B reports its clear"), dirtyChangeCounts.FindRef(keyB), 2);
    registry.MarkDirty(instanceB);
    TestEqual(TEXT("B reports its next edit"), dirtyChangeCounts.FindRef(keyB), 3);

    // Releasing one acquisition twice, and again through a copy of its pointer, removes one holder only.
    const TSharedPtr<FSGDTAOpenInstanceHandle> aliasA1 = handleA1;
    registry.Release(handleA1);
    registry.Release(handleA1);
    registry.Release(aliasA1);
    TestEqual(TEXT("One acquisition releases one holder however often it is released"), instanceA->GetHolderCount(), 1);
    TestTrue(TEXT("The second acquisition still owns A's object"), handleA2->GetInstance()->GetEditedObject() == assetA);
    TestTrue(TEXT("A stays registered for the second acquisition"), registry.FindInstance(pathA) == instanceA);

    // A different registry cannot consume the hold.
    {
        FSGDTAOpenInstanceRegistry otherRegistry;
        otherRegistry.Release(handleA2);
    }
    TestEqual(TEXT("Releasing through a different registry keeps the hold"), instanceA->GetHolderCount(), 1);

    registry.Release(handleA2);
    TestFalse(TEXT("Releasing the last hold on a clean entry removes it"), registry.FindInstance(pathA).IsValid());
    TestNull(TEXT("A removed entry view reports no object"), instanceA->GetEditedObject());
    TestEqual(TEXT("A clean, unheld removal reports no dirty change"), dirtyChangeCounts.FindRef(keyA), 2);

    // An old acquisition cannot release a new entry adopted at the same path after a delete.
    TestTrue(TEXT("Deleting C drops its entry"), registry.NotifyDeleted(pathC));
    TestEqual(TEXT("Deleting a clean entry still reports it"), dirtyChangeCounts.FindRef(keyC), 1);
    USGDynamicTextAssetUnitTest* replacementC = MakeAsset<USGDynamicTextAssetUnitTest>(TEXT("DirtyCReplacement"), TEXT("C2"));
    const TSharedPtr<FSGDTAOpenInstanceHandle> handleC2 = registry.Adopt(pathC, replacementC, formatVersion);
    if (!TestTrue(TEXT("A different object is adopted at the deleted path"), handleC2.IsValid()))
    {
        return false;
    }
    const TSharedPtr<FSGDTAOpenInstance> instanceC2 = handleC2->GetInstance();
    registry.Release(handleC);
    TestTrue(TEXT("Releasing the old acquisition leaves the new entry registered"), registry.FindInstance(pathC) == instanceC2);
    TestTrue(TEXT("The new entry keeps its object"), instanceC2->GetEditedObject() == replacementC);
    TestEqual(TEXT("The new entry keeps its holder"), instanceC2->GetHolderCount(), 1);
    TestNull(TEXT("The deleted entry view reports no object"), handleC->GetInstance()->GetEditedObject());

    // Last holds: a dirty entry stays, a clean one goes, and clearing an unheld entry removes it.
    registry.Release(handleB);
    TestTrue(TEXT("A dirty entry stays after its last holder releases"), registry.FindInstance(pathB) == instanceB);
    TestEqual(TEXT("The retained dirty entry has no holders"), instanceB->GetHolderCount(), 0);
    registry.Release(handleC2);
    TestFalse(TEXT("A clean entry goes with its last holder"), registry.FindInstance(pathC).IsValid());
    registry.MarkClean(instanceB);
    TestFalse(TEXT("Clearing an unheld dirty entry removes it"), registry.FindInstance(pathB).IsValid());
    TestEqual(TEXT("B reports its final clear"), dirtyChangeCounts.FindRef(keyB), 4);
    TestEqual(TEXT("C reports only its deletion"), dirtyChangeCounts.FindRef(keyC), 1);
    TestTrue(TEXT("Nothing is left registered"), registry.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTAPropertyMatrix_BulkSave_PrepareErrorsAndWarnings,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.PropertyMatrix.BulkSave.PrepareErrorsAndWarnings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAPropertyMatrix_BulkSave_PrepareErrorsAndWarnings::RunTest(const FString& Parameters)
{
    using namespace SGDTAPropertyMatrixTestUtils;

    AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);
    AddExpectedMessagePlain(TEXT("FSGDynamicTextAssetWritePipeline::PrepareWithTargetState: Validation error FilePath("),
        ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
    AddExpectedMessagePlain(TEXT("validation failed with IssueCount("),
        ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

    int32 fileChangedCount = 0;
    const FDelegateHandle fileChangedHandle = FSGDynamicTextAssetFileManager::ON_FILE_CHANGED.AddLambda(
        [&fileChangedCount](ESGDynamicTextAssetFileChangeKind, const FString&, const FGuid&)
        {
            ++fileChangedCount;
        });
    ON_SCOPE_EXIT
    {
        FSGDynamicTextAssetFileManager::ON_FILE_CHANGED.Remove(fileChangedHandle);
    };

    // Paths only. This test never creates the folder or any file.
    const FString directory = MakeUniqueDirectoryPath();
    const TArray<FString> paths = {
        FPaths::Combine(directory, TEXT("BatchClean") + SGDynamicTextAssetConstants::JSON_FILE_EXTENSION),
        FPaths::Combine(directory, TEXT("BatchWarned") + SGDynamicTextAssetConstants::JSON_FILE_EXTENSION),
        FPaths::Combine(directory, TEXT("BatchBroken") + SGDynamicTextAssetConstants::JSON_FILE_EXTENSION)
    };
    const FSGDynamicTextAssetVersion formatVersion = GetCurrentFormatVersion(paths[0]);

    // An empty user facing id is a validation error.
    const TArray<UObject*> assets = {
        MakeAsset<USGDynamicTextAssetUnitTest>(TEXT("BatchClean"), TEXT("Clean")),
        MakeAsset<USGDynamicTextAssetUnitTest>(TEXT("BatchWarned"), TEXT("Warned")),
        MakeAsset<USGDynamicTextAssetUnitTest>(FString(), TEXT("Broken"))
    };

    FSGDTAOpenInstanceRegistry registry;
    TArray<TSharedPtr<FSGDTAOpenInstanceHandle>> handles;
    TArray<FSGDTAPreparedWrite> prepared;
    for (int32 index = 0; index < paths.Num(); ++index)
    {
        const TSharedPtr<FSGDTAOpenInstanceHandle> handle = registry.Adopt(paths[index], assets[index], formatVersion);
        if (!TestTrue(FString::Printf(TEXT("Adopt batch row %d"), index), handle.IsValid()))
        {
            return false;
        }

        const TSharedPtr<FSGDTAOpenInstance> rowInstance = handle->GetInstance();
        registry.MarkDirty(rowInstance);
        FSGDTAPreparedWrite write = FSGDynamicTextAssetWritePipeline::PrepareWithTargetState(rowInstance->GetPathKey(),
            rowInstance->GetEditedObject(), rowInstance->GetLoadedFileFormatVersion(), FSGDTAWritePolicy(), FSGDTAWriteTargetState());
        write.PreparedRevision = rowInstance->GetRevision();
        prepared.Add(MoveTemp(write));
        handles.Add(handle);
    }

    TestTrue(TEXT("The clean file is ready"), prepared[0].IsReady());
    TestTrue(TEXT("The file that will carry a warning is ready"), prepared[1].IsReady());
    TestTrue(TEXT("The file with an error is skipped by validation"),
        prepared[2].Outcome == ESGDTAPrepareOutcome::SkippedValidationError);
    TestEqual(TEXT("The skipped file gives its reason"), prepared[2].Reason.ToString(), TEXT("Validation reported errors."));
    TestTrue(TEXT("The skipped file carries no text"), prepared[2].SerializedText.IsEmpty());

    // The existing test classes report no validation warnings, so the warned row gets one here.
    prepared[1].Validation.AddWarning(INVTEXT("Injected warning for the batch decision."));

    const FSGDTABatchWriteDecision saveAll = FSGDynamicTextAssetWritePipeline::SelectBatchWrites(
        prepared, ESGDTABatchValidationAction::SaveAll);
    TestTrue(TEXT("Save All saves the clean and warned files"), saveAll.EligibleIndices == TArray<int32>{0, 1});
    TestEqual(TEXT("Save All skips only the file with errors"), saveAll.SkippedReasons.Num(), 1);
    TestEqual(TEXT("Save All gives the error reason"), GetReason(saveAll.SkippedReasons, 2), TEXT("Validation reported errors."));
    TestEqual(TEXT("Save All fails no file"), saveAll.FailedReasons.Num(), 0);

    const FSGDTABatchWriteDecision withoutWarned = FSGDynamicTextAssetWritePipeline::SelectBatchWrites(
        prepared, ESGDTABatchValidationAction::SaveWithoutWarnedFiles);
    TestTrue(TEXT("Save Without Warned Files saves only the clean file"), withoutWarned.EligibleIndices == TArray<int32>{0});
    TestTrue(TEXT("Save Without Warned Files names the warning it skipped"),
        GetReason(withoutWarned.SkippedReasons, 1).Contains(TEXT("Injected warning")));
    TestEqual(TEXT("Save Without Warned Files still skips the file with errors"),
        GetReason(withoutWarned.SkippedReasons, 2), TEXT("Validation reported errors."));

    const FSGDTABatchWriteDecision cancelled = FSGDynamicTextAssetWritePipeline::SelectBatchWrites(
        prepared, ESGDTABatchValidationAction::Cancel);
    TestTrue(TEXT("Cancel is reported"), cancelled.bCancelled);
    TestTrue(TEXT("Cancel saves nothing"), cancelled.EligibleIndices.IsEmpty());
    TestEqual(TEXT("Cancel skips the whole batch"), cancelled.SkippedReasons.Num(), 3);
    TestEqual(TEXT("Cancel gives its reason"), GetReason(cancelled.SkippedReasons, 0), TEXT("The batch save was cancelled."));

    const TArray<FSGDTAPreparedWrite> cleanAndErrorRows = {prepared[0], prepared[2]};
    const FSGDTABatchWriteDecision remaining = FSGDynamicTextAssetWritePipeline::SelectBatchWrites(
        cleanAndErrorRows, ESGDTABatchValidationAction::SaveRemainingFiles);
    TestTrue(TEXT("Save Remaining Files saves the file without errors"), remaining.EligibleIndices == TArray<int32>{0});
    TestEqual(TEXT("Save Remaining Files skips the file with errors"),
        GetReason(remaining.SkippedReasons, 1), TEXT("Validation reported errors."));

    // Clearing only the Save All selection at its prepared revisions leaves the file with errors dirty.
    for (const int32 eligibleIndex : saveAll.EligibleIndices)
    {
        registry.MarkCleanIfRevisionMatches(handles[eligibleIndex]->GetInstance(), prepared[eligibleIndex].PreparedRevision);
    }
    const TSharedPtr<FSGDTAOpenInstance> brokenInstance = handles[2]->GetInstance();
    TestTrue(TEXT("Only the file with errors stays dirty"),
        GetSortedDirtyKeys(registry) == TArray<FString>{brokenInstance->GetPathKey()});
    TestTrue(TEXT("The file with errors keeps its revision"), brokenInstance->GetRevision() == prepared[2].PreparedRevision);
    TestEqual(TEXT("Prepare and the decisions broadcast no file change"), fileChangedCount, 0);
    TestFalse(TEXT("Prepare and the decisions create no folder"), IFileManager::Get().DirectoryExists(*directory));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTAPropertyMatrix_BulkSave_IdentityGuard,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.PropertyMatrix.BulkSave.IdentityGuard",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAPropertyMatrix_BulkSave_IdentityGuard::RunTest(const FString& Parameters)
{
    using namespace SGDTAPropertyMatrixTestUtils;

    AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);
    AddExpectedErrorPlain(TEXT("FSGDynamicTextAssetWritePipeline::PrepareWithTargetState: Refusing to overwrite a different asset"),
        EAutomationExpectedErrorFlags::Contains, 1);

    // Paths only. This test never creates the folder or any file.
    const FString directory = MakeUniqueDirectoryPath();
    const FString newFilePath = FPaths::Combine(directory, TEXT("GuardNewFile") + SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    const FString otherAssetPath = FPaths::Combine(directory, TEXT("GuardOtherAsset") + SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    const FString sameAssetPath = FPaths::Combine(directory, TEXT("GuardSameAsset") + SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    const FSGDynamicTextAssetVersion formatVersion = GetCurrentFormatVersion(newFilePath);

    USGDynamicTextAssetUnitTest* newFileAsset = MakeAsset<USGDynamicTextAssetUnitTest>(TEXT("GuardNewFile"), TEXT("New"));
    USGDynamicTextAssetUnitTest* otherAsset = MakeAsset<USGDynamicTextAssetUnitTest>(TEXT("GuardOtherAsset"), TEXT("Other"));
    USGDynamicTextAssetUnitTest* sameAsset = MakeAsset<USGDynamicTextAssetUnitTest>(TEXT("GuardSameAsset"), TEXT("Same"));

    // The disk state is supplied, so the guard runs without reading any file.
    const FSGDTAWriteTargetState newFileState = FSGDTAWriteTargetState();
    FSGDTAWriteTargetState otherAssetState;
    otherAssetState.DiskId = FSGDynamicTextAssetId::NewGeneratedId();
    FSGDTAWriteTargetState sameAssetState;
    sameAssetState.DiskId = sameAsset->GetDynamicTextAssetId();

    TArray<FSGDTAPreparedWrite> prepared;
    prepared.Add(FSGDynamicTextAssetWritePipeline::PrepareWithTargetState(
        newFilePath, newFileAsset, formatVersion, FSGDTAWritePolicy(), newFileState));
    prepared.Add(FSGDynamicTextAssetWritePipeline::PrepareWithTargetState(
        otherAssetPath, otherAsset, formatVersion, FSGDTAWritePolicy(), otherAssetState));
    prepared.Add(FSGDynamicTextAssetWritePipeline::PrepareWithTargetState(
        sameAssetPath, sameAsset, formatVersion, FSGDTAWritePolicy(), sameAssetState));

    TestTrue(TEXT("A file with no id on disk is ready"), prepared[0].IsReady());
    TestFalse(TEXT("A ready file carries its text"), prepared[0].SerializedText.IsEmpty());
    TestTrue(TEXT("A file owned by another asset is rejected by the identity guard"),
        prepared[1].Outcome == ESGDTAPrepareOutcome::SkippedIdentityMismatch);
    TestEqual(TEXT("The rejected file gives its reason"),
        prepared[1].Reason.ToString(), TEXT("The file on disk belongs to a different dynamic text asset."));
    TestTrue(TEXT("The rejected file carries no text"), prepared[1].SerializedText.IsEmpty());
    TestTrue(TEXT("The rejected file still names its own asset"), prepared[1].AssetId == otherAsset->GetDynamicTextAssetId());
    TestTrue(TEXT("A file that carries the asset's own id is ready"), prepared[2].IsReady());
    TestFalse(TEXT("The other ready file carries its text"), prepared[2].SerializedText.IsEmpty());

    const FSGDTABatchWriteDecision decision = FSGDynamicTextAssetWritePipeline::SelectBatchWrites(
        prepared, ESGDTABatchValidationAction::SaveAll);
    TestTrue(TEXT("The rest of the batch is saved"), decision.EligibleIndices == TArray<int32>{0, 2});
    TestEqual(TEXT("Only the rejected file is skipped"), decision.SkippedReasons.Num(), 1);
    TestEqual(TEXT("The skip keeps the identity reason"),
        GetReason(decision.SkippedReasons, 1), TEXT("The file on disk belongs to a different dynamic text asset."));
    TestEqual(TEXT("No file fails"), decision.FailedReasons.Num(), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTAPropertyMatrix_BulkSave_ReadOnlyHandling,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.PropertyMatrix.BulkSave.ReadOnlyHandling",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAPropertyMatrix_BulkSave_ReadOnlyHandling::RunTest(const FString& Parameters)
{
    using namespace SGDTAPropertyMatrixTestUtils;

    AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);
    AddExpectedMessagePlain(TEXT("it sits in a read-only content root"),
        ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

    // Paths only. This test never creates the folder, any file, or changes a file attribute.
    const FString directory = MakeUniqueDirectoryPath();
    const TArray<ESGDTAWritePermission> permissions = {
        ESGDTAWritePermission::Writable,
        ESGDTAWritePermission::BlockedByReadOnlyRoot,
        ESGDTAWritePermission::ReadOnlyOnDisk,
        ESGDTAWritePermission::ReadOnlyOnDisk
    };

    TArray<FSGDTAPreparedWrite> prepared;
    for (int32 index = 0; index < permissions.Num(); ++index)
    {
        const FString rowName = FString::Printf(TEXT("ReadOnlyRow%d"), index);
        const FString rowPath = FPaths::Combine(directory, rowName + SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
        FSGDTAWriteTargetState targetState;
        targetState.WritePermission = permissions[index];
        prepared.Add(FSGDynamicTextAssetWritePipeline::PrepareWithTargetState(rowPath,
            MakeAsset<USGDynamicTextAssetUnitTest>(rowName, rowName), GetCurrentFormatVersion(rowPath), FSGDTAWritePolicy(), targetState));
    }

    TestTrue(TEXT("A writable file is ready"), prepared[0].IsReady());
    TestTrue(TEXT("A file in a read-only content root is skipped"),
        prepared[1].Outcome == ESGDTAPrepareOutcome::SkippedBlockedByRoot);
    TestEqual(TEXT("The read-only root file gives its reason"),
        prepared[1].Reason.ToString(), TEXT("The file is in a read-only content root."));
    TestTrue(TEXT("A file read-only on disk is still ready"), prepared[2].IsReady());
    TestTrue(TEXT("A file read-only on disk reports the attribute for the batch to resolve"),
        prepared[2].WritePermission == ESGDTAWritePermission::ReadOnlyOnDisk);

    const FSGDTABatchWriteDecision validationDecision = FSGDynamicTextAssetWritePipeline::SelectBatchWrites(
        prepared, ESGDTABatchValidationAction::SaveAll);
    TestTrue(TEXT("Only the read-only root file is left out before the read-only choice"),
        validationDecision.EligibleIndices == TArray<int32>{0, 2, 3});
    TestEqual(TEXT("The batch keeps the read-only root reason"),
        GetReason(validationDecision.SkippedReasons, 1), TEXT("The file is in a read-only content root."));

    TSet<int32> readOnlyIndices;
    for (const int32 eligibleIndex : validationDecision.EligibleIndices)
    {
        if (prepared[eligibleIndex].WritePermission == ESGDTAWritePermission::ReadOnlyOnDisk)
        {
            readOnlyIndices.Add(eligibleIndex);
        }
    }
    const TSet<int32> makeWritableIndices = {2};

    // The Make Writable action is injected and only records which files it was asked to change. The
    // toolkit composes the same steps around its real attribute change, so the madeWritable checks
    // below describe that intended composition rather than exercise the toolkit itself.
    TArray<int32> madeWritable;
    const TFunction<void(int32)> makeWritableAction = [&madeWritable](int32 Index)
    {
        madeWritable.Add(Index);
    };
    auto applyReadOnlyChoice = [&validationDecision, &readOnlyIndices, &makeWritableIndices, &madeWritable, &makeWritableAction](
        ESGDTABatchReadOnlyAction Action)
    {
        madeWritable.Reset();
        const FSGDTABatchReadOnlyDecision readOnlyDecision = FSGDynamicTextAssetWritePipeline::ResolveReadOnlyBatch(
            validationDecision.EligibleIndices, readOnlyIndices, makeWritableIndices, Action);
        for (const int32 keptIndex : readOnlyDecision.EligibleIndices)
        {
            if (readOnlyIndices.Contains(keptIndex))
            {
                makeWritableAction(keptIndex);
            }
        }
        return readOnlyDecision;
    };

    const FSGDTABatchReadOnlyDecision makeWritableDecision = applyReadOnlyChoice(ESGDTABatchReadOnlyAction::MakeWritable);
    TestTrue(TEXT("Make Writable saves the writable file and the checked read-only file"),
        makeWritableDecision.EligibleIndices == TArray<int32>{0, 2});
    TestEqual(TEXT("Make Writable skips only the unchecked read-only file"), makeWritableDecision.SkippedReasons.Num(), 1);
    TestEqual(TEXT("Make Writable gives the unchecked file its reason"),
        GetReason(makeWritableDecision.SkippedReasons, 3), TEXT("The file remains read-only."));
    TestTrue(TEXT("The injected action runs only for the checked read-only file"), madeWritable == TArray<int32>{2});

    const FSGDTABatchReadOnlyDecision skip = applyReadOnlyChoice(ESGDTABatchReadOnlyAction::Skip);
    TestTrue(TEXT("Skip saves only the writable file"), skip.EligibleIndices == TArray<int32>{0});
    TestEqual(TEXT("Skip leaves both read-only files out"), skip.SkippedReasons.Num(), 2);
    TestEqual(TEXT("Skip gives the checked file its reason too"),
        GetReason(skip.SkippedReasons, 2), TEXT("The file remains read-only."));
    TestTrue(TEXT("Skip makes nothing writable"), madeWritable.IsEmpty());

    const FSGDTABatchReadOnlyDecision cancel = applyReadOnlyChoice(ESGDTABatchReadOnlyAction::Cancel);
    TestTrue(TEXT("Cancel at the read-only choice is reported"), cancel.bCancelled);
    TestTrue(TEXT("Cancel at the read-only choice saves nothing"), cancel.EligibleIndices.IsEmpty());
    TestEqual(TEXT("Cancel at the read-only choice skips every remaining file"), cancel.SkippedReasons.Num(), 3);
    TestEqual(TEXT("Cancel at the read-only choice gives its reason"),
        GetReason(cancel.SkippedReasons, 0), TEXT("The batch was cancelled at the read-only prompt."));
    TestTrue(TEXT("Cancel makes nothing writable"), madeWritable.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTAPropertyMatrix_BulkSave_MixedFormatRoundTrip,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.PropertyMatrix.BulkSave.MixedFormatRoundTrip",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAPropertyMatrix_BulkSave_MixedFormatRoundTrip::RunTest(const FString& Parameters)
{
    using namespace SGDTAPropertyMatrixTestUtils;

    // A write broadcasts a file change, and with source control enabled the status cache answers it with a
    // provider request. Skip under the same condition the dirty cache tests use.
    if (FSGDynamicTextAssetSourceControl::IsSourceControlEnabled())
    {
        AddInfo(TEXT("Skipped PropertyMatrix save coverage: source control is enabled and the provider is available."));
        return true;
    }

    const FString directory = MakeUniqueDirectoryPath();
    ON_SCOPE_EXIT
    {
        IFileManager::Get().DeleteDirectory(*directory, false, true);
    };
    if (!TestTrue(TEXT("Create the temporary folder"), IFileManager::Get().MakeDirectory(*directory, true)))
    {
        return false;
    }

    AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);

    int32 fileChangedCount = 0;
    const FDelegateHandle fileChangedHandle = FSGDynamicTextAssetFileManager::ON_FILE_CHANGED.AddLambda(
        [&fileChangedCount](ESGDynamicTextAssetFileChangeKind, const FString&, const FGuid&)
        {
            ++fileChangedCount;
        });
    ON_SCOPE_EXIT
    {
        FSGDynamicTextAssetFileManager::ON_FILE_CHANGED.Remove(fileChangedHandle);
    };

    // One small file per format, written before the change counter matters.
    const FString jsonPath = FPaths::Combine(directory, TEXT("MixedJson") + SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    const FString xmlPath = FPaths::Combine(directory, TEXT("MixedXml") + SGDynamicTextAssetConstants::XML_FILE_EXTENSION);
    const FString yamlPath = FPaths::Combine(directory, TEXT("MixedYaml") + SGDynamicTextAssetConstants::YAML_FILE_EXTENSION);
    FString setupText;
    if (!TestTrue(TEXT("Write the JSON file"),
        WriteAssetFile(jsonPath, MakeAsset<USGDynamicTextAssetUnitTest>(TEXT("MixedJson"), TEXT("JsonOnDisk")), setupText)))
    {
        return false;
    }
    if (!TestTrue(TEXT("Write the XML file"),
        WriteAssetFile(xmlPath, MakeAsset<USGDynamicTextAssetXmlUnitTest>(TEXT("MixedXml"), TEXT("XmlOnDisk")), setupText)))
    {
        return false;
    }
    if (!TestTrue(TEXT("Write the YAML file"),
        WriteAssetFile(yamlPath, MakeAsset<USGDynamicTextAssetYamlUnitTest>(TEXT("MixedYaml"), TEXT("YamlOnDisk")), setupText)))
    {
        return false;
    }

    FSGDTAOpenInstanceRegistry registry;
    const TArray<FString> paths = {jsonPath, xmlPath, yamlPath};
    TArray<TSharedPtr<FSGDTAOpenInstanceHandle>> handles;
    for (const FString& path : paths)
    {
        FText reason;
        const TSharedPtr<FSGDTAOpenInstanceHandle> handle = registry.Acquire(path, reason);
        if (!TestTrue(FString::Printf(TEXT("Open %s"), *FPaths::GetCleanFilename(path)), handle.IsValid()))
        {
            return false;
        }
        handles.Add(handle);
    }

    // Edit each object in memory.
    if (!TestTrue(TEXT("Edit the JSON object"),
        ApplyEdit<USGDynamicTextAssetUnitTest>(handles[0]->GetInstance()->GetEditedObject(), TEXT("JsonEdited"), 11)))
    {
        return false;
    }
    if (!TestTrue(TEXT("Edit the XML object"),
        ApplyEdit<USGDynamicTextAssetXmlUnitTest>(handles[1]->GetInstance()->GetEditedObject(), TEXT("XmlEdited"), 22)))
    {
        return false;
    }
    if (!TestTrue(TEXT("Edit the YAML object"),
        ApplyEdit<USGDynamicTextAssetYamlUnitTest>(handles[2]->GetInstance()->GetEditedObject(), TEXT("YamlEdited"), 33)))
    {
        return false;
    }

    // Prepare against the disk state, then apply the batch decisions as values.
    TArray<FSGDTAPreparedWrite> prepared;
    for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : handles)
    {
        const TSharedPtr<FSGDTAOpenInstance> rowInstance = handle->GetInstance();
        registry.MarkDirty(rowInstance);
        FSGDTAPreparedWrite write = FSGDynamicTextAssetWritePipeline::Prepare(rowInstance->GetPathKey(),
            rowInstance->GetEditedObject(), rowInstance->GetLoadedFileFormatVersion(), FSGDTAWritePolicy());
        write.PreparedRevision = rowInstance->GetRevision();
        TestTrue(FString::Printf(TEXT("%s is ready to save"), *FPaths::GetCleanFilename(write.FilePath)), write.IsReady());
        prepared.Add(MoveTemp(write));
    }

    const FSGDTABatchWriteDecision validationDecision = FSGDynamicTextAssetWritePipeline::SelectBatchWrites(
        prepared, ESGDTABatchValidationAction::SaveAll);
    TestTrue(TEXT("Save All selects every file"), validationDecision.EligibleIndices == TArray<int32>{0, 1, 2});

    TSet<int32> readOnlyIndices;
    for (const int32 eligibleIndex : validationDecision.EligibleIndices)
    {
        if (FSGDynamicTextAssetWritePipeline::QueryWritePermission(prepared[eligibleIndex].FilePath) == ESGDTAWritePermission::ReadOnlyOnDisk)
        {
            readOnlyIndices.Add(eligibleIndex);
        }
    }
    TestTrue(TEXT("No file in the temporary folder is read-only"), readOnlyIndices.IsEmpty());
    const FSGDTABatchReadOnlyDecision readOnlyDecision = FSGDynamicTextAssetWritePipeline::ResolveReadOnlyBatch(
        validationDecision.EligibleIndices, readOnlyIndices, TSet<int32>(), ESGDTABatchReadOnlyAction::MakeWritable);
    TestTrue(TEXT("The read-only step keeps every file"), readOnlyDecision.EligibleIndices == validationDecision.EligibleIndices);

    // The batch commit policy: the guard repeats, and no source control step runs inside the write.
    FSGDTAWritePolicy batchPolicy;
    batchPolicy.bRepeatIdentityGuard = true;
    batchPolicy.bRunSourceControlPreflight = false;
    batchPolicy.bAutoCheckOut = false;
    for (const int32 writeIndex : readOnlyDecision.EligibleIndices)
    {
        const FString fileName = FPaths::GetCleanFilename(prepared[writeIndex].FilePath);
        const FSGDTACommitResult result = FSGDynamicTextAssetWritePipeline::Commit(prepared[writeIndex], batchPolicy);
        if (!TestTrue(FString::Printf(TEXT("%s is written"), *fileName), result.WasWritten()))
        {
            continue;
        }

        const TSharedPtr<FSGDTAOpenInstance> writtenInstance = handles[writeIndex]->GetInstance();
        writtenInstance->SetLoadedFileFormatVersion(result.FormatVersionAfterWrite);
        TestTrue(FString::Printf(TEXT("%s is clean after its write"), *fileName),
            registry.MarkCleanIfRevisionMatches(writtenInstance, prepared[writeIndex].PreparedRevision));
    }
    TestEqual(TEXT("Each write broadcasts one file change"), fileChangedCount, 3);
    TestTrue(TEXT("No file is left dirty"), registry.GetDirtyInstances().IsEmpty());

    // Each file keeps its own format.
    FString jsonText;
    FString xmlText;
    FString yamlText;
    if (!TestTrue(TEXT("Read the JSON file back"), FFileHelper::LoadFileToString(jsonText, *jsonPath)))
    {
        return false;
    }
    if (!TestTrue(TEXT("Read the XML file back"), FFileHelper::LoadFileToString(xmlText, *xmlPath)))
    {
        return false;
    }
    if (!TestTrue(TEXT("Read the YAML file back"), FFileHelper::LoadFileToString(yamlText, *yamlPath)))
    {
        return false;
    }
    const FString yamlFileInfoKey = ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION + TEXT(":");
    TestTrue(TEXT("The JSON file is still JSON"), jsonText.TrimStart().StartsWith(TEXT("{")));
    TestTrue(TEXT("The XML file is still XML"), xmlText.TrimStart().StartsWith(TEXT("<")));
    TestTrue(TEXT("The YAML file is still YAML"), yamlText.Contains(yamlFileInfoKey));
    TestFalse(TEXT("The YAML file was not written as JSON"), yamlText.TrimStart().StartsWith(TEXT("{")));
    TestFalse(TEXT("The YAML file was not written as XML"), yamlText.TrimStart().StartsWith(TEXT("<")));

    // A fresh load of each file shows its edit.
    const FSGDTAInstanceLoadResult jsonLoad = FSGDTAInstanceLoader::Load(jsonPath, nullptr);
    const FSGDTAInstanceLoadResult xmlLoad = FSGDTAInstanceLoader::Load(xmlPath, nullptr);
    const FSGDTAInstanceLoadResult yamlLoad = FSGDTAInstanceLoader::Load(yamlPath, nullptr);
    TestTrue(TEXT("Reloading the JSON file shows its edit"),
        HasEdit<USGDynamicTextAssetUnitTest>(jsonLoad.Object.Get(), TEXT("JsonEdited"), 11));
    TestTrue(TEXT("Reloading the XML file shows its edit"),
        HasEdit<USGDynamicTextAssetXmlUnitTest>(xmlLoad.Object.Get(), TEXT("XmlEdited"), 22));
    TestTrue(TEXT("Reloading the YAML file shows its edit"),
        HasEdit<USGDynamicTextAssetYamlUnitTest>(yamlLoad.Object.Get(), TEXT("YamlEdited"), 33));

    for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : handles)
    {
        registry.Release(handle);
    }
    TestTrue(TEXT("Releasing every hold on the saved files empties the registry"), registry.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTAPropertyMatrix_Helpers_Pure,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.PropertyMatrix.Helpers.Pure",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAPropertyMatrix_Helpers_Pure::RunTest(const FString& Parameters)
{
    UClass* dtaClass = USGDynamicTextAsset::StaticClass();
    UClass* jsonClass = USGDynamicTextAssetUnitTest::StaticClass();
    UClass* xmlClass = USGDynamicTextAssetXmlUnitTest::StaticClass();
    UClass* yamlClass = USGDynamicTextAssetYamlUnitTest::StaticClass();

    // Shared base class. The window title and the matrix columns are built from this class.
    TestTrue(TEXT("An empty selection falls back to the DTA base class"),
        FSGDTAPropertyMatrixToolkit::ResolveSharedBaseClass({}) == dtaClass);
    TestTrue(TEXT("A single class is its own shared base"),
        FSGDTAPropertyMatrixToolkit::ResolveSharedBaseClass({ xmlClass }) == xmlClass);
    TestTrue(TEXT("A same-class selection keeps that class"),
        FSGDTAPropertyMatrixToolkit::ResolveSharedBaseClass({ yamlClass, yamlClass, yamlClass }) == yamlClass);
    TestTrue(TEXT("The JSON, XML and YAML test classes share the DTA base class"),
        FSGDTAPropertyMatrixToolkit::ResolveSharedBaseClass({ jsonClass, xmlClass, yamlClass }) == dtaClass);
    TestTrue(TEXT("A null entry falls back to the DTA base class"),
        FSGDTAPropertyMatrixToolkit::ResolveSharedBaseClass({ jsonClass, nullptr }) == dtaClass);
    TestTrue(TEXT("A null first entry falls back to the DTA base class"),
        FSGDTAPropertyMatrixToolkit::ResolveSharedBaseClass({ nullptr, jsonClass }) == dtaClass);

    // A deeper hierarchy shows the walk stops at the nearest shared parent instead of the fallback.
    UClass* providerClass = USGDTATestCustomProvider::StaticClass();
    UClass* providerChildClass = USGDTATestCustomProviderChild::StaticClass();
    TestTrue(TEXT("A child and its parent share the parent"),
        FSGDTAPropertyMatrixToolkit::ResolveSharedBaseClass({ providerChildClass, providerClass }) == providerClass);
    TestTrue(TEXT("The shared parent does not depend on selection order"),
        FSGDTAPropertyMatrixToolkit::ResolveSharedBaseClass({ providerClass, providerChildClass }) == providerClass);
    TestTrue(TEXT("Classes with no shared parent below UObject fall back to the DTA base class"),
        FSGDTAPropertyMatrixToolkit::ResolveSharedBaseClass({ providerChildClass, jsonClass }) == dtaClass);

    // Default pinned columns. Null, non-DTA and base-class inputs pin nothing. The three test classes
    // declare no editable property, so their pinned sets are empty today; the loop below only guards
    // against a base-class field being pinned later. Positive selection is checked by hand.
    const auto permitAll = [](const FProperty*) { return true; };
    TestEqual(TEXT("A null class pins nothing"),
        FSGDTAPropertyMatrixToolkit::GetDefaultPinnedProperties(nullptr, permitAll).Num(), 0);
    TestEqual(TEXT("A provider that is not a DTA class pins nothing"),
        FSGDTAPropertyMatrixToolkit::GetDefaultPinnedProperties(providerClass, permitAll).Num(), 0);
    TestEqual(TEXT("The DTA base class pins nothing"),
        FSGDTAPropertyMatrixToolkit::GetDefaultPinnedProperties(dtaClass, permitAll).Num(), 0);

    const TArray<UClass*> testClasses = { jsonClass, xmlClass, yamlClass };
    for (UClass* testClass : testClasses)
    {
        const TArray<FProperty*> pinned = FSGDTAPropertyMatrixToolkit::GetDefaultPinnedProperties(testClass, permitAll);
        for (const FProperty* property : pinned)
        {
            TestFalse(FString::Printf(TEXT("%s pins no property declared on the DTA base class (%s)"),
                    *testClass->GetName(), *property->GetName()),
                property->GetOwnerClass() == dtaClass);
        }
    }
    return true;
}

#endif // WITH_AUTOMATION_WORKER
