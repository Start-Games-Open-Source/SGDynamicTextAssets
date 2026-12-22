// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_WORKER

#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"

#include "Management/SGDTAFileManager.h"
#include "Management/SGDTASCCBridge.h"
#include "Management/SGDynamicTextAssetFileInfo.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Core/ISGDynamicTextAssetProvider.h"
#include "Core/SGDynamicTextAssetId.h"
#include "Editor.h"
#include "Editor/SGDTAEditorToolkit.h"
#include "Editor/SGDTAOpenInstanceRegistry.h"
#include "SGDTAScanSubsystem.h"
#include "Statics/SGDTAConstants.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Templates/UnrealTemplate.h"
#include "Utilities/SGDTAEditorStatics.h"
#include "Utilities/SGDTASourceControl.h"

#include "SGDynamicTextAssetUnitTest.h"

/**
 * SCC-contract automation suite.
 *
 * Locks down two provider-independent guarantees the hardened file manager makes:
 *   1. Every mutation still succeeds and attempts no source-control op when SCC is
 *      opted out (bAutoCheckOut=false / bHandleSourceControl=false).
 *   2. Every successful mutation broadcasts ON_FILE_CHANGED with the correct kind,
 *      independent of source-control state.
 *
 * A counting fake installed on SOURCE_CONTROL_BRIDGE verifies that opting out makes
 * no bridge calls, without relying on ISourceControlModule state. Real provider
 * operations (mark for add, delete, checkout) are tested manually.
 *
 * All tests run in the editor automation context and clean up their own temp files.
 */
namespace SGDTASCCContractTestUtils
{
    /**
     * Test-local ISGDTASourceControlBridge that counts each command and always succeeds.
     * Installed onto FSGDynamicTextAssetFileManager::SOURCE_CONTROL_BRIDGE via FScopedBridge
     * so a test can assert the exact number of bridge calls a mutation makes.
     */
    class FCountingSourceControlBridge final : public ISGDTASourceControlBridge
    {
    public:
        int32 CheckOutCount = 0;
        int32 MarkForAddCount = 0;
        int32 MarkForDeleteCount = 0;

        /** Total of all recorded bridge calls. Zero means the mutation attempted no SCC op. */
        int32 TotalCalls() const
        {
            return CheckOutCount + MarkForAddCount + MarkForDeleteCount;
        }

        // ISGDTASourceControlBridge interface
        virtual bool CheckOutFile(const FString& FilePath) override
        {
            ++CheckOutCount;
            return true;
        }

        virtual bool MarkForAdd(const FString& FilePath) override
        {
            ++MarkForAddCount;
            return true;
        }

        virtual bool MarkForDelete(const FString& FilePath) override
        {
            ++MarkForDeleteCount;
            return true;
        }
        // ~ISGDTASourceControlBridge interface
    };

    /**
     * RAII guard that installs a bridge on the file manager's public SOURCE_CONTROL_BRIDGE
     * pointer and restores the previously registered bridge (the real editor default) on
     * scope exit, so each test leaves the global pointer exactly as it found it.
     */
    class FScopedBridge
    {
    public:
        explicit FScopedBridge(ISGDTASourceControlBridge* NewBridge)
            : PreviousBridge(FSGDynamicTextAssetFileManager::SOURCE_CONTROL_BRIDGE)
        {
            FSGDynamicTextAssetFileManager::SOURCE_CONTROL_BRIDGE = NewBridge;
        }

        ~FScopedBridge()
        {
            FSGDynamicTextAssetFileManager::SOURCE_CONTROL_BRIDGE = PreviousBridge;
        }

        FScopedBridge(const FScopedBridge&) = delete;
        FScopedBridge& operator=(const FScopedBridge&) = delete;

    private:
        ISGDTASourceControlBridge* PreviousBridge = nullptr;
    };

    /** A single recorded ON_FILE_CHANGED event. */
    struct FRecordedChange
    {
        ESGDynamicTextAssetFileChangeKind Kind = ESGDynamicTextAssetFileChangeKind::Created;
        FString FilePath;
        FGuid Guid;
    };

    static bool RewriteFileFormatVersionWithoutBroadcast(const FString& FilePath,
        const FSGDynamicTextAssetVersion& PreviousVersion, const FSGDynamicTextAssetVersion& NewVersion)
    {
        FString contents;
        if (!FFileHelper::LoadFileToString(contents, *FilePath))
        {
            return false;
        }

        const FString oldVersionField = FString::Printf(TEXT("\"fileFormatVersion\": \"%s\""), *PreviousVersion.ToString());
        const FString newVersionField = FString::Printf(TEXT("\"fileFormatVersion\": \"%s\""), *NewVersion.ToString());
        if (!contents.Contains(oldVersionField))
        {
            return false;
        }

        contents.ReplaceInline(*oldVersionField, *newVersionField);
        return FFileHelper::SaveStringToFile(contents, *FilePath);
    }

    /**
     * RAII recorder that subscribes to ON_FILE_CHANGED on construction and unsubscribes
     * on destruction, capturing every broadcast as an FRecordedChange. Lets a test assert
     * the kind/path/GUID of each event without leaking a subscription between tests.
     */
    class FFileChangeRecorder
    {
    public:
        FFileChangeRecorder()
        {
            Handle = FSGDynamicTextAssetFileManager::ON_FILE_CHANGED.AddRaw(this, &FFileChangeRecorder::OnFileChanged);
        }

        ~FFileChangeRecorder()
        {
            FSGDynamicTextAssetFileManager::ON_FILE_CHANGED.Remove(Handle);
        }

        FFileChangeRecorder(const FFileChangeRecorder&) = delete;
        FFileChangeRecorder& operator=(const FFileChangeRecorder&) = delete;

        /** Number of recorded events. */
        int32 Num() const
        {
            return Events.Num();
        }

        const FRecordedChange& operator[](int32 Index) const
        {
            return Events[Index];
        }

        /** Discards recorded events so a recorder can be reused after fixture setup. */
        void Reset()
        {
            Events.Reset();
        }

        /**
         * Returns the first recorded event whose path matches the given path
         * (case-insensitive, full-path comparison), or nullptr if none matches.
         * Used for order-independent per-path assertions on rename/convert.
         */
        const FRecordedChange* FindByPath(const FString& InPath) const
        {
            for (const FRecordedChange& Event : Events)
            {
                if (FPaths::IsSamePath(Event.FilePath, InPath))
                {
                    return &Event;
                }
            }
            return nullptr;
        }

    private:
        void OnFileChanged(ESGDynamicTextAssetFileChangeKind Kind, const FString& FilePath, const FGuid& Guid)
        {
            FRecordedChange& recorded = Events.AddDefaulted_GetRef();
            recorded.Kind = Kind;
            recorded.FilePath = FilePath;
            recorded.Guid = Guid;
        }

        FDelegateHandle Handle;
        TArray<FRecordedChange> Events;
    };

    /**
     * RAII fixture that creates self-contained temp DTA files through the file manager and
     * deletes them through the file manager on scope exit so the manifest sees their removal.
     */
    class FTempFixtures
    {
    public:
        explicit FTempFixtures(const FString& InTestPrefix)
            : TestPrefix(InTestPrefix)
        {
            // Ensure the unit-test provider class is registered so the registry-driven
            // mutations (duplicate resolves class via the registry) can find it. Idempotent.
            if (USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
            {
                TArray<UClass*> registeredBaseClasses;
                registry->GetAllRegisteredBaseClasses(registeredBaseClasses);
                if (!registeredBaseClasses.Contains(USGDynamicTextAssetUnitTest::StaticClass()))
                {
                    bRegisteredUnitTestClass =
                        registry->RegisterDynamicTextAssetClass(USGDynamicTextAssetUnitTest::StaticClass());
                }
            }
        }

        ~FTempFixtures()
        {
            if (bRegisteredUnitTestClass)
            {
                if (USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
                {
                    registry->UnregisterDynamicTextAssetClass(USGDynamicTextAssetUnitTest::StaticClass());
                }
            }

            for (const FString& path : PathsToCleanup)
            {
                const bool bBroadcastChange = FSGDynamicTextAssetFileManager::IsDynamicTextAssetFile(path);
                FSGDynamicTextAssetFileManager::DeleteDynamicTextAssetFile(path, bBroadcastChange);
            }
        }

        FTempFixtures(const FTempFixtures&) = delete;
        FTempFixtures& operator=(const FTempFixtures&) = delete;

        /** Tracks a path for cleanup even if the test did not create it through this fixture. */
        void Track(const FString& Path)
        {
            if (!Path.IsEmpty())
            {
                PathsToCleanup.AddUnique(Path);
            }
        }

        /** Builds a unique UserFacingId for this test run (prefix + a fresh GUID fragment). */
        FString MakeUniqueId(const FString& Suffix) const
        {
            return FString::Printf(TEXT("%s_%s_%s"), *TestPrefix, *Suffix, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
        }

        /**
         * Creates a fresh JSON DTA file through the manager and tracks it for cleanup.
         * Returns true on success and fills OutId / OutPath.
         */
        bool CreateJsonFixture(const FString& Suffix, FSGDynamicTextAssetId& OutId, FString& OutPath)
        {
            const FString userFacingId = MakeUniqueId(Suffix);
            const bool bCreated = FSGDynamicTextAssetFileManager::CreateDynamicTextAssetFile(
                USGDynamicTextAssetUnitTest::StaticClass(),
                userFacingId,
                SGDynamicTextAssetConstants::JSON_FILE_EXTENSION,
                OutId,
                OutPath);

            if (bCreated)
            {
                Track(OutPath);
            }
            return bCreated;
        }

    private:
        FString TestPrefix;
        TArray<FString> PathsToCleanup;
        bool bRegisteredUnitTestClass = false;
    };

    static bool AssertSingleEvent(FAutomationTestBase& Test, const FFileChangeRecorder& Recorder,
        const TCHAR* MutationName, const FString& ExpectedPath, ESGDynamicTextAssetFileChangeKind ExpectedKind,
        const FGuid& ExpectedGuid)
    {
        if (!Test.TestEqual(FString::Printf(TEXT("%s should broadcast exactly one event"), MutationName),
            Recorder.Num(), 1))
        {
            return false;
        }

        const FRecordedChange& event = Recorder[0];
        Test.TestEqual(FString::Printf(TEXT("%s event should contain the exact affected path"), MutationName),
            event.FilePath, ExpectedPath);
        Test.TestTrue(FString::Printf(TEXT("%s event should have the expected kind"), MutationName),
            event.Kind == ExpectedKind);
        Test.TestEqual(FString::Printf(TEXT("%s event should contain the expected GUID"), MutationName),
            event.Guid, ExpectedGuid);
        return true;
    }

    static bool AssertMoveEvents(FAutomationTestBase& Test, const FFileChangeRecorder& Recorder,
        const TCHAR* MutationName, const FString& OldPath, const FString& ExpectedNewPath, const FGuid& ExpectedGuid)
    {
        if (!Test.TestNotEqual(FString::Printf(TEXT("%s expected source and destination paths should differ"), MutationName),
            OldPath, ExpectedNewPath))
        {
            return false;
        }

        if (!Test.TestEqual(FString::Printf(TEXT("%s should broadcast exactly two events"), MutationName),
            Recorder.Num(), 2))
        {
            return false;
        }

        const FRecordedChange* oldEvent = Recorder.FindByPath(OldPath);
        const FRecordedChange* newEvent = Recorder.FindByPath(ExpectedNewPath);
        const bool bHasOldEvent = Test.TestNotNull(
            FString::Printf(TEXT("%s should broadcast for the old path"), MutationName), oldEvent);
        const bool bHasNewEvent = Test.TestNotNull(
            FString::Printf(TEXT("%s should broadcast for the independently expected destination path"), MutationName), newEvent);
        if (!bHasOldEvent || !bHasNewEvent)
        {
            return false;
        }

        Test.TestEqual(FString::Printf(TEXT("%s old event should contain the exact source path"), MutationName),
            oldEvent->FilePath, OldPath);
        Test.TestEqual(FString::Printf(TEXT("%s new event should contain the exact destination path"), MutationName),
            newEvent->FilePath, ExpectedNewPath);
        Test.TestTrue(FString::Printf(TEXT("%s old event should be Renamed"), MutationName),
            oldEvent->Kind == ESGDynamicTextAssetFileChangeKind::Renamed);
        Test.TestTrue(FString::Printf(TEXT("%s new event should be Renamed"), MutationName),
            newEvent->Kind == ESGDynamicTextAssetFileChangeKind::Renamed);
        Test.TestEqual(FString::Printf(TEXT("%s old event should preserve the asset GUID"), MutationName),
            oldEvent->Guid, ExpectedGuid);
        Test.TestEqual(FString::Printf(TEXT("%s new event should preserve the asset GUID"), MutationName),
            newEvent->Guid, ExpectedGuid);
        return true;
    }
}

using namespace SGDTASCCContractTestUtils;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTASCC_WriteExisting_Broadcasts_Modified,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SCCContract.Kind.WriteExistingModified",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASCC_WriteExisting_Broadcasts_Modified::RunTest(const FString& Parameters)
{
    // The fixture create serializes default content for the type-id-less unit-test class.
    AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);

    FCountingSourceControlBridge bridge;
    FScopedBridge scopedBridge(&bridge);
    FTempFixtures fixtures(TEXT("KindWriteExisting"));

    FSGDynamicTextAssetId id;
    FString path;
    if (!TestTrue(TEXT("Fixture create should succeed"), fixtures.CreateJsonFixture(TEXT("src"), id, path)))
    {
        return false;
    }

    FFileChangeRecorder recorder;
    const bool bWrote = FSGDynamicTextAssetFileManager::WriteRawFileContents(path, TEXT("{\"changed\":true}"), false, true);

    TestTrue(TEXT("Overwriting an existing file should succeed"), bWrote);
    TestEqual(TEXT("Overwrite with source-control opt-out should attempt zero bridge calls"), bridge.TotalCalls(), 0);
    AssertSingleEvent(*this, recorder, TEXT("Overwrite"), path,
        ESGDynamicTextAssetFileChangeKind::Modified, FGuid());

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTASCC_WriteNew_Broadcasts_Created,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SCCContract.Kind.WriteNewCreated",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASCC_WriteNew_Broadcasts_Created::RunTest(const FString& Parameters)
{
    FCountingSourceControlBridge bridge;
    FScopedBridge scopedBridge(&bridge);
    FTempFixtures fixtures(TEXT("KindWriteNew"));

    const FString newPath = FSGDynamicTextAssetFileManager::BuildFilePath(
        USGDynamicTextAssetUnitTest::StaticClass(), fixtures.MakeUniqueId(TEXT("file")), SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    fixtures.Track(newPath);

    FFileChangeRecorder recorder;
    const bool bWrote = FSGDynamicTextAssetFileManager::WriteRawFileContents(newPath, TEXT("{}"), false, true);

    TestTrue(TEXT("Writing a new file should succeed"), bWrote);
    TestEqual(TEXT("New-path write with source-control opt-out should attempt zero bridge calls"), bridge.TotalCalls(), 0);
    AssertSingleEvent(*this, recorder, TEXT("New-path write"), newPath,
        ESGDynamicTextAssetFileChangeKind::Created, FGuid());

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTASCC_Create_Broadcasts_Created,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SCCContract.Kind.CreateCreated",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASCC_Create_Broadcasts_Created::RunTest(const FString& Parameters)
{
    // Create serializes default content for the type-id-less unit-test class.
    AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);

    FCountingSourceControlBridge bridge;
    FScopedBridge scopedBridge(&bridge);
    FTempFixtures fixtures(TEXT("KindCreate"));

    FFileChangeRecorder recorder;
    FSGDynamicTextAssetId id;
    FString path;
    if (!TestTrue(TEXT("Create should succeed"), fixtures.CreateJsonFixture(TEXT("file"), id, path)))
    {
        return false;
    }

    TestEqual(TEXT("Create should attempt zero bridge calls"), bridge.TotalCalls(), 0);
    AssertSingleEvent(*this, recorder, TEXT("Create"), path,
        ESGDynamicTextAssetFileChangeKind::Created, id.GetGuid());

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTASCC_Duplicate_Broadcasts_Created,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SCCContract.Kind.DuplicateCreated",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASCC_Duplicate_Broadcasts_Created::RunTest(const FString& Parameters)
{
    // Both the fixture create and the duplicate write serialize the type-id-less class.
    AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);

    FCountingSourceControlBridge bridge;
    FScopedBridge scopedBridge(&bridge);
    FTempFixtures fixtures(TEXT("KindDuplicate"));

    FSGDynamicTextAssetId id;
    FString path;
    if (!TestTrue(TEXT("Fixture create should succeed"), fixtures.CreateJsonFixture(TEXT("src"), id, path)))
    {
        return false;
    }

    FFileChangeRecorder recorder;
    FSGDynamicTextAssetId newId;
    FString newPath;
    const bool bDuplicated = FSGDynamicTextAssetFileManager::DuplicateDynamicTextAsset(
        path, fixtures.MakeUniqueId(TEXT("dup")), newId, newPath, false);
    fixtures.Track(newPath);

    if (!TestTrue(TEXT("Duplicate should succeed"), bDuplicated))
    {
        return false;
    }
    TestEqual(TEXT("Duplicate with source-control opt-out should attempt zero bridge calls"), bridge.TotalCalls(), 0);
    AssertSingleEvent(*this, recorder, TEXT("Duplicate"), newPath,
        ESGDynamicTextAssetFileChangeKind::Created, newId.GetGuid());
    TestNotEqual(TEXT("Duplicate GUID should differ from the source GUID"), newId.GetGuid(), id.GetGuid());

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTASCC_Delete_Broadcasts_Deleted,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SCCContract.Kind.DeleteDeleted",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASCC_Delete_Broadcasts_Deleted::RunTest(const FString& Parameters)
{
    // The fixture create serializes default content; delete itself does not serialize.
    AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);

    FCountingSourceControlBridge bridge;
    FScopedBridge scopedBridge(&bridge);
    FTempFixtures fixtures(TEXT("KindDelete"));

    FSGDynamicTextAssetId id;
    FString path;
    if (!TestTrue(TEXT("Fixture create should succeed"), fixtures.CreateJsonFixture(TEXT("src"), id, path)))
    {
        return false;
    }

    FFileChangeRecorder recorder;
    const bool bDeleted = FSGDynamicTextAssetFileManager::DeleteDynamicTextAssetFile(path, true);

    TestTrue(TEXT("Delete should succeed"), bDeleted);
    TestEqual(TEXT("Delete should attempt zero bridge calls"), bridge.TotalCalls(), 0);
    AssertSingleEvent(*this, recorder, TEXT("Delete"), path,
        ESGDynamicTextAssetFileChangeKind::Deleted, id.GetGuid());

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTASCC_Rename_Broadcasts_BothPaths_WithGuid,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SCCContract.Rename.BroadcastsBothPathsWithGuid",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASCC_Rename_Broadcasts_BothPaths_WithGuid::RunTest(const FString& Parameters)
{
    // Both the fixture create and the rename re-write serialize the type-id-less class.
    AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);

    FCountingSourceControlBridge bridge;
    FScopedBridge scopedBridge(&bridge);
    FTempFixtures fixtures(TEXT("RenameBoth"));

    FSGDynamicTextAssetId id;
    FString path;
    if (!TestTrue(TEXT("Fixture create should succeed"), fixtures.CreateJsonFixture(TEXT("src"), id, path)))
    {
        return false;
    }

    FFileChangeRecorder recorder;
    const FString newUserFacingId = fixtures.MakeUniqueId(TEXT("dst"));
    const FString expectedNewPath = FSGDynamicTextAssetFileManager::BuildFilePath(
        USGDynamicTextAssetUnitTest::StaticClass(), newUserFacingId, SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    fixtures.Track(expectedNewPath);

    FString newPath;
    const bool bRenamed = FSGDynamicTextAssetFileManager::RenameDynamicTextAsset(
        path, newUserFacingId, newPath, false);
    fixtures.Track(newPath);

    if (!TestTrue(TEXT("Rename should succeed"), bRenamed))
    {
        return false;
    }
    TestEqual(TEXT("Rename should return the independently expected destination path"), newPath, expectedNewPath);
    TestEqual(TEXT("Rename with source-control opt-out should attempt zero bridge calls"), bridge.TotalCalls(), 0);
    AssertMoveEvents(*this, recorder, TEXT("Rename"), path, expectedNewPath, id.GetGuid());

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTASCC_Convert_Broadcasts_BothPaths_WithGuid,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SCCContract.Convert.BroadcastsBothPathsWithGuid",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASCC_Convert_Broadcasts_BothPaths_WithGuid::RunTest(const FString& Parameters)
{
    // Both the fixture create and the convert target write serialize the type-id-less class.
    AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);

    FCountingSourceControlBridge bridge;
    FScopedBridge scopedBridge(&bridge);
    FTempFixtures fixtures(TEXT("ConvertBoth"));

    FSGDynamicTextAssetId id;
    FString path;
    if (!TestTrue(TEXT("Fixture create should succeed"), fixtures.CreateJsonFixture(TEXT("src"), id, path)))
    {
        return false;
    }

    FFileChangeRecorder recorder;
    const FSGDynamicTextAssetFileInfo sourceInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(path);
    if (!TestTrue(TEXT("Read the source metadata before conversion"), sourceInfo.bIsValid))
    {
        return false;
    }

    const FString expectedNewPath = FSGDynamicTextAssetFileManager::BuildFilePath(
        USGDynamicTextAssetUnitTest::StaticClass(), sourceInfo.UserFacingId, SGDynamicTextAssetConstants::XML_FILE_EXTENSION);
    fixtures.Track(expectedNewPath);

    FString newPath;
    const bool bConverted = FSGDynamicTextAssetFileManager::ConvertFileFormat(
        path, SGDynamicTextAssetConstants::XML_FILE_EXTENSION, newPath, false);
    fixtures.Track(newPath);

    if (!TestTrue(TEXT("Convert should succeed"), bConverted))
    {
        return false;
    }
    TestEqual(TEXT("Convert should return the independently expected destination path"), newPath, expectedNewPath);
    TestEqual(TEXT("Convert with source-control opt-out should attempt zero bridge calls"), bridge.TotalCalls(), 0);
    AssertMoveEvents(*this, recorder, TEXT("Convert"), path, expectedNewPath, id.GetGuid());

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTASCC_FailedRename_EmitsNoBroadcast,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SCCContract.FailedRename.EmitsNoBroadcast",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASCC_FailedRename_EmitsNoBroadcast::RunTest(const FString& Parameters)
{
    // The two fixture creates (source + destination collision) each serialize default content
    // for the type-id-less unit-test class. The rename itself fails at the "File already exists"
    // guard before any re-serialize, but the up-front creates still emit this warning.
    AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);

    FCountingSourceControlBridge bridge;
    FScopedBridge scopedBridge(&bridge);
    FTempFixtures fixtures(TEXT("FailedRename"));

    // Source to rename.
    FSGDynamicTextAssetId srcId;
    FString srcPath;
    if (!TestTrue(TEXT("Source fixture create should succeed"), fixtures.CreateJsonFixture(TEXT("src"), srcId, srcPath)))
    {
        return false;
    }

    // Destination already occupied by another file: the rename must fail at the
    // "File already exists" guard before any write/delete/broadcast.
    const FString destUserFacingId = fixtures.MakeUniqueId(TEXT("dst"));
    FSGDynamicTextAssetId destId;
    FString destPath;
    const bool bDestCreated = FSGDynamicTextAssetFileManager::CreateDynamicTextAssetFile(
        USGDynamicTextAssetUnitTest::StaticClass(), destUserFacingId, SGDynamicTextAssetConstants::JSON_FILE_EXTENSION, destId, destPath);
    fixtures.Track(destPath);
    if (!TestTrue(TEXT("Destination collision fixture create should succeed"), bDestCreated))
    {
        return false;
    }

    AddExpectedError(TEXT("File already exists"), EAutomationExpectedErrorFlags::Contains, 1);

    FFileChangeRecorder recorder;
    FString outPath;
    const bool bRenamed = FSGDynamicTextAssetFileManager::RenameDynamicTextAsset(srcPath, destUserFacingId, outPath, false);

    TestFalse(TEXT("Renaming onto an existing destination should fail"), bRenamed);
    TestEqual(TEXT("A failed rename should emit zero broadcasts"), recorder.Num(), 0);

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTASCC_WriteExisting_DefaultFlags_ChecksOutOnce,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SCCContract.DefaultFlags.WriteExistingChecksOutOnce",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASCC_WriteExisting_DefaultFlags_ChecksOutOnce::RunTest(const FString& Parameters)
{
    // The fixture create serializes default content for the type-id-less unit-test class.
    AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);

    FCountingSourceControlBridge bridge;
    FScopedBridge scopedBridge(&bridge);
    FTempFixtures fixtures(TEXT("DefWriteExisting"));

    FSGDynamicTextAssetId id;
    FString path;
    if (!TestTrue(TEXT("Fixture create should succeed"), fixtures.CreateJsonFixture(TEXT("src"), id, path)))
    {
        return false;
    }

    // Default bAutoCheckOut=true over an existing file: exactly one checkout, no add/delete.
    const bool bWrote = FSGDynamicTextAssetFileManager::WriteRawFileContents(path, TEXT("{\"changed\":true}"));

    TestTrue(TEXT("Default-flag overwrite should succeed"), bWrote);
    TestEqual(TEXT("Default-flag overwrite should check out exactly once"), bridge.CheckOutCount, 1);
    TestEqual(TEXT("Default-flag overwrite should not mark for add"), bridge.MarkForAddCount, 0);
    TestEqual(TEXT("Default-flag overwrite should not mark for delete"), bridge.MarkForDeleteCount, 0);

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTASCC_Rename_DefaultFlags_DeletesAndAddsOnce,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SCCContract.DefaultFlags.RenameDeletesAndAddsOnce",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASCC_Rename_DefaultFlags_DeletesAndAddsOnce::RunTest(const FString& Parameters)
{
    // Both the fixture create and the rename re-write serialize the type-id-less class.
    AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);

    FCountingSourceControlBridge bridge;
    FScopedBridge scopedBridge(&bridge);
    FTempFixtures fixtures(TEXT("DefRename"));

    FSGDynamicTextAssetId id;
    FString path;
    if (!TestTrue(TEXT("Fixture create should succeed"), fixtures.CreateJsonFixture(TEXT("src"), id, path)))
    {
        return false;
    }

    FString newPath;
    const bool bRenamed = FSGDynamicTextAssetFileManager::RenameDynamicTextAsset(path, fixtures.MakeUniqueId(TEXT("dst")), newPath);
    fixtures.Track(newPath);

    TestTrue(TEXT("Default-flag rename should succeed"), bRenamed);
    TestEqual(TEXT("Default-flag rename should mark old path for delete once"), bridge.MarkForDeleteCount, 1);
    TestEqual(TEXT("Default-flag rename should mark new path for add once"), bridge.MarkForAddCount, 1);
    TestEqual(TEXT("Default-flag rename should not check out (the new file is brand new)"), bridge.CheckOutCount, 0);

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTASCC_Duplicate_DefaultFlags_AddsOnce,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SCCContract.DefaultFlags.DuplicateAddsOnce",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASCC_Duplicate_DefaultFlags_AddsOnce::RunTest(const FString& Parameters)
{
    // Both the fixture create and the duplicate write serialize the type-id-less class.
    AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);

    FCountingSourceControlBridge bridge;
    FScopedBridge scopedBridge(&bridge);
    FTempFixtures fixtures(TEXT("DefDuplicate"));

    FSGDynamicTextAssetId id;
    FString path;
    if (!TestTrue(TEXT("Fixture create should succeed"), fixtures.CreateJsonFixture(TEXT("src"), id, path)))
    {
        return false;
    }

    FSGDynamicTextAssetId newId;
    FString newPath;
    const bool bDuplicated = FSGDynamicTextAssetFileManager::DuplicateDynamicTextAsset(path, fixtures.MakeUniqueId(TEXT("dup")), newId, newPath);
    fixtures.Track(newPath);

    TestTrue(TEXT("Default-flag duplicate should succeed"), bDuplicated);
    TestEqual(TEXT("Default-flag duplicate should mark new path for add once"), bridge.MarkForAddCount, 1);
    TestEqual(TEXT("Default-flag duplicate should not mark for delete"), bridge.MarkForDeleteCount, 0);
    TestEqual(TEXT("Default-flag duplicate should not check out (the new file is brand new)"), bridge.CheckOutCount, 0);

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTASCC_Convert_DefaultFlags_DeletesAndAddsOnce,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SCCContract.DefaultFlags.ConvertDeletesAndAddsOnce",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASCC_Convert_DefaultFlags_DeletesAndAddsOnce::RunTest(const FString& Parameters)
{
    // Both the fixture create and the convert target write serialize the type-id-less class.
    AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);

    FCountingSourceControlBridge bridge;
    FScopedBridge scopedBridge(&bridge);
    FTempFixtures fixtures(TEXT("DefConvert"));

    FSGDynamicTextAssetId id;
    FString path;
    if (!TestTrue(TEXT("Fixture create should succeed"), fixtures.CreateJsonFixture(TEXT("src"), id, path)))
    {
        return false;
    }

    FString newPath;
    const bool bConverted = FSGDynamicTextAssetFileManager::ConvertFileFormat(path, SGDynamicTextAssetConstants::XML_FILE_EXTENSION, newPath);
    fixtures.Track(newPath);

    TestTrue(TEXT("Default-flag convert should succeed"), bConverted);
    TestEqual(TEXT("Default-flag convert should mark old path for delete once"), bridge.MarkForDeleteCount, 1);
    TestEqual(TEXT("Default-flag convert should mark new path for add once"), bridge.MarkForAddCount, 1);
    // The inner write targets a brand-new path, so the bAutoCheckOut=true inner write does not check out.
    TestEqual(TEXT("Default-flag convert should not check out (the target file is brand new)"), bridge.CheckOutCount, 0);

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTASCC_Suite_LeavesNoResidue,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SCCContract.Suite.LeavesNoResidue",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASCC_Suite_LeavesNoResidue::RunTest(const FString& Parameters)
{
    // This test runs create + duplicate + rename + convert, each of which serializes the
    // type-id-less unit-test class. Match-any covers the combined emissions across all mutations.
    AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);

    FCountingSourceControlBridge bridge;
    FScopedBridge scopedBridge(&bridge);

    IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();

    // Run a create + rename + duplicate + convert sequence inside its own scope so the
    // fixture's RAII cleanup runs before we assert nothing is left behind.
    FString createdPath;
    FString renamedPath;
    FString duplicatePath;
    FString convertedPath;
    {
        FTempFixtures fixtures(TEXT("Residue"));

        FSGDynamicTextAssetId id;
        if (!TestTrue(TEXT("Create should succeed"), fixtures.CreateJsonFixture(TEXT("src"), id, createdPath)))
        {
            return false;
        }

        // Duplicate the source first (needs the source to still exist), then rename the source.
        FSGDynamicTextAssetId dupId;
        FSGDynamicTextAssetFileManager::DuplicateDynamicTextAsset(createdPath, fixtures.MakeUniqueId(TEXT("dup")), dupId, duplicatePath, false);
        fixtures.Track(duplicatePath);

        FSGDynamicTextAssetFileManager::RenameDynamicTextAsset(createdPath, fixtures.MakeUniqueId(TEXT("dst")), renamedPath, false);
        fixtures.Track(renamedPath);

        // Convert the renamed file JSON -> XML.
        FSGDynamicTextAssetFileManager::ConvertFileFormat(renamedPath, SGDynamicTextAssetConstants::XML_FILE_EXTENSION, convertedPath, false);
        fixtures.Track(convertedPath);
    }

    // After the fixture's destructor ran, none of the tracked files should remain.
    TestFalse(TEXT("Created/renamed-away source should not remain"), platformFile.FileExists(*createdPath));
    TestFalse(TEXT("Renamed file (converted away) should not remain"), platformFile.FileExists(*renamedPath));
    TestFalse(TEXT("Duplicate file should be cleaned up"), platformFile.FileExists(*duplicatePath));
    TestFalse(TEXT("Converted file should be cleaned up"), platformFile.FileExists(*convertedPath));

    const USGDynamicTextAssetScanSubsystem* scan = GEditor ? GEditor->GetEditorSubsystem<USGDynamicTextAssetScanSubsystem>() : nullptr;
    if (!TestNotNull(TEXT("The scan subsystem is available"), scan))
    {
        return false;
    }
    FSGDTAProjectManifest manifestAfterCleanup = scan->GetProjectManifest();
    TestFalse(TEXT("The manifest no longer counts the duplicate"), manifestAfterCleanup.RemoveTrackedFile(duplicatePath));
    TestFalse(TEXT("The manifest no longer counts the converted file"), manifestAfterCleanup.RemoveTrackedFile(convertedPath));

    return true;
}

#if PLATFORM_WINDOWS
/**
 * Source-delete failure suite.
 *
 * A rename or convert whose source cannot be deleted must fail as a whole: it returns false,
 * leaves the source byte-identical, leaves no file at the destination, makes no bridge call
 * and broadcasts nothing. A read-only source is refused before anything is written. Any other
 * delete failure (modeled by holding a read handle that does not share delete access) rolls
 * back the new file. Windows only, because the lock relies on Windows share-mode semantics.
 */
namespace SGDTASCCContractTestUtils
{
    enum class EBlockedMoveKind : uint8
    {
        Rename,
        Convert
    };

    enum class ESourceDeleteBlock : uint8
    {
        /** The source has the read-only attribute, so the pre-check refuses the move. */
        ReadOnly,
        /** An open read handle blocks the delete while IsReadOnly stays false, forcing the rollback. */
        OpenHandle
    };

    void RunBlockedSourceMove(FAutomationTestBase& Test, const TCHAR* TestPrefix, EBlockedMoveKind MoveKind, ESourceDeleteBlock Block)
    {
        // The fixture create (and Convert's re-serialize) serializes the type-id-less unit-test class.
        Test.AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);

        FCountingSourceControlBridge bridge;
        FScopedBridge scopedBridge(&bridge);
        FTempFixtures fixtures(TestPrefix);

        FSGDynamicTextAssetId id;
        FString sourcePath;
        if (!Test.TestTrue(TEXT("Fixture create should succeed"), fixtures.CreateJsonFixture(TEXT("src"), id, sourcePath)))
        {
            return;
        }

        TArray<uint8> sourceBytesBefore;
        if (!Test.TestTrue(TEXT("Read the source bytes before the move"), FFileHelper::LoadFileToArray(sourceBytesBefore, *sourcePath)))
        {
            return;
        }

        // The function empties its output path on failure, so build the destination it would have used.
        FString expectedNewPath;
        const FString newUserFacingId = fixtures.MakeUniqueId(TEXT("dst"));
        if (MoveKind == EBlockedMoveKind::Rename)
        {
            expectedNewPath = FSGDynamicTextAssetFileManager::BuildFilePath(
                USGDynamicTextAssetUnitTest::StaticClass(), newUserFacingId, SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
        }
        else
        {
            const FSGDynamicTextAssetFileInfo info = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(sourcePath);
            if (!Test.TestTrue(TEXT("Read the source metadata"), info.bIsValid))
            {
                return;
            }
            expectedNewPath = FSGDynamicTextAssetFileManager::BuildFilePath(
                USGDynamicTextAssetUnitTest::StaticClass(), info.UserFacingId, SGDynamicTextAssetConstants::XML_FILE_EXTENSION);
        }
        if (!Test.TestNotEqual(TEXT("The destination differs from the source"), expectedNewPath, sourcePath))
        {
            return;
        }
        fixtures.Track(expectedNewPath);

        IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
        // Declared after the fixture so it runs first on scope exit, letting the fixture delete the source.
        ON_SCOPE_EXIT
        {
            platformFile.SetReadOnly(*sourcePath, false);
        };

        TUniquePtr<IFileHandle> sourceLock;
        if (Block == ESourceDeleteBlock::ReadOnly)
        {
            if (!Test.TestTrue(TEXT("Make only the test source read-only"), platformFile.SetReadOnly(*sourcePath, true)))
            {
                return;
            }
            // Literal match, so the assertion also proves the Error names the source path.
            Test.AddExpectedError(FString::Printf(TEXT("Source file is read-only, check it out or make it writable first. SourceFilePath(%s)"), *sourcePath),
                EAutomationExpectedErrorFlags::Contains, 1, false);
        }
        else
        {
            sourceLock.Reset(platformFile.OpenRead(*sourcePath));
            if (!Test.TestNotNull(TEXT("Hold a read handle that blocks deleting the source"), sourceLock.Get()))
            {
                return;
            }
            Test.TestFalse(TEXT("The held handle does not set the read-only attribute"), platformFile.IsReadOnly(*sourcePath));
            Test.AddExpectedError(TEXT("DeleteDynamicTextAssetFile: Failed to delete file at FilePath"), EAutomationExpectedErrorFlags::Contains, 1);
            // Literal match, so the assertion also proves the Error names both paths.
            Test.AddExpectedError(FString::Printf(TEXT("Failed to delete source file, removed the new file and left the source unchanged. SourceFilePath(%s) NewFilePath(%s)"),
                *sourcePath, *expectedNewPath), EAutomationExpectedErrorFlags::Contains, 1, false);
        }

        const int32 bridgeCallsBefore = bridge.TotalCalls();
        FFileChangeRecorder recorder;
        FString outNewPath;
        const bool bMoved = MoveKind == EBlockedMoveKind::Rename
            ? FSGDynamicTextAssetFileManager::RenameDynamicTextAsset(sourcePath, newUserFacingId, outNewPath)
            : FSGDynamicTextAssetFileManager::ConvertFileFormat(sourcePath, SGDynamicTextAssetConstants::XML_FILE_EXTENSION, outNewPath);
        fixtures.Track(outNewPath);
        sourceLock.Reset();

        Test.TestFalse(TEXT("The move reports failure"), bMoved);
        Test.TestTrue(TEXT("The output path is empty on failure"), outNewPath.IsEmpty());
        Test.TestFalse(TEXT("No file is left at the destination"), platformFile.FileExists(*expectedNewPath));

        TArray<uint8> sourceBytesAfter;
        Test.TestTrue(TEXT("The source still exists and is readable"), FFileHelper::LoadFileToArray(sourceBytesAfter, *sourcePath));
        Test.TestTrue(TEXT("The source is byte-identical"), sourceBytesAfter == sourceBytesBefore);

        Test.TestEqual(TEXT("A failed move makes no source-control call"), bridge.TotalCalls(), bridgeCallsBefore);
        Test.TestEqual(TEXT("A failed move broadcasts nothing"), recorder.Num(), 0);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTASCC_SourceDeleteFailure_RenameRefusesReadOnlySource,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SCCContract.SourceDeleteFailure.RenameRefusesReadOnlySource",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASCC_SourceDeleteFailure_RenameRefusesReadOnlySource::RunTest(const FString& Parameters)
{
    RunBlockedSourceMove(*this, TEXT("ReadOnlyRename"), EBlockedMoveKind::Rename, ESourceDeleteBlock::ReadOnly);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTASCC_SourceDeleteFailure_ConvertRefusesReadOnlySource,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SCCContract.SourceDeleteFailure.ConvertRefusesReadOnlySource",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASCC_SourceDeleteFailure_ConvertRefusesReadOnlySource::RunTest(const FString& Parameters)
{
    RunBlockedSourceMove(*this, TEXT("ReadOnlyConvert"), EBlockedMoveKind::Convert, ESourceDeleteBlock::ReadOnly);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTASCC_SourceDeleteFailure_RenameRollsBackLockedSource,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SCCContract.SourceDeleteFailure.RenameRollsBackLockedSource",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASCC_SourceDeleteFailure_RenameRollsBackLockedSource::RunTest(const FString& Parameters)
{
    RunBlockedSourceMove(*this, TEXT("LockedRename"), EBlockedMoveKind::Rename, ESourceDeleteBlock::OpenHandle);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTASCC_SourceDeleteFailure_ConvertRollsBackLockedSource,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SCCContract.SourceDeleteFailure.ConvertRollsBackLockedSource",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASCC_SourceDeleteFailure_ConvertRollsBackLockedSource::RunTest(const FString& Parameters)
{
    RunBlockedSourceMove(*this, TEXT("LockedConvert"), EBlockedMoveKind::Convert, ESourceDeleteBlock::OpenHandle);
    return true;
}
#endif // PLATFORM_WINDOWS

static bool ShouldSkipDirtyCacheTest(FAutomationTestBase& Test)
{
    if (!FSGDynamicTextAssetSourceControl::IsSourceControlEnabled())
    {
        return false;
    }

    Test.AddInfo(TEXT("Skipped DirtyCache coverage: source control is enabled and the provider is available."));
    return true;
}

/**
 * Dirty-edit cache suite (SGDynamicTextAssets.Editor.Toolkit.DirtyCache).
 *
 * Separate from the SCC contract tests above. Covers how unsaved editor edits follow file
 * operations: a closed dirty tab keeps its edits in the cache, rename and convert move them
 * to the new path, delete discards them, and a failed save keeps them pending. The fixture
 * nulls the file manager's source-control bridge and swaps in a temporary project manifest.
 * Each test skips before fixture construction when a live source-control provider is enabled.
 * This assumes the provider state remains unchanged while an individual test is running.
 * Under that condition, the fixture cannot issue provider operations or open a modal.
 */

/** Uses the real dirty-close destructor, but does not open or close any actual editor windows. */
class FSGDTADirtyEditFixture : public FTempFixtures
{
public:
    class FWindowlessToolkit final : public FSGDynamicTextAssetEditorToolkit
    {
    public:
        virtual bool CloseWindow(EAssetEditorCloseReason InCloseReason) override
        {
            bCloseRequested = true;
            return true;
        }

        uint8 bCloseRequested : 1 = false;
    };

    FSGDTADirtyEditFixture()
        : FTempFixtures(TEXT("DirtyEdit")),
          ScopedBridge(nullptr)
    {
    }

    ~FSGDTADirtyEditFixture()
    {
        Editor.Reset();
        // Even a failing regression test must not leave a fixture in the user's shutdown dialog.
        if (!Path.IsEmpty())
        {
            FSGDynamicTextAssetEditorToolkit::DIRTY_OBJECT_CACHE.Remove(FPaths::ConvertRelativePathToFull(Path));
        }
        if (!NewPath.IsEmpty())
        {
            FSGDynamicTextAssetEditorToolkit::DIRTY_OBJECT_CACHE.Remove(FPaths::ConvertRelativePathToFull(NewPath));
        }
        for (const FString& dirtyPath : DirtyPaths)
        {
            FSGDynamicTextAssetEditorToolkit::DIRTY_OBJECT_CACHE.Remove(dirtyPath);

            TWeakPtr<FSGDynamicTextAssetEditorToolkit>* editorEntry =
                FSGDynamicTextAssetEditorToolkit::OPEN_EDITORS.Find(dirtyPath);
            if (editorEntry && !editorEntry->IsValid())
            {
                FSGDynamicTextAssetEditorToolkit::OPEN_EDITORS.Remove(dirtyPath);
            }
        }
        if (bRestoreScanState && ScanSubsystem)
        {
            ScanSubsystem->bScanningInProgress = bOriginalScanningInProgress;
            ScanSubsystem->bHasCompletedProjectInfoScan = bOriginalHasCompletedProjectInfoScan;
        }
        Track(NewPath);
    }

    bool ArrangeManifestEventFixture(FAutomationTestBase& Test)
    {
        ScanSubsystem = GEditor ? GEditor->GetEditorSubsystem<USGDynamicTextAssetScanSubsystem>() : nullptr;
        if (!Test.TestNotNull(TEXT("The scan subsystem is available"), ScanSubsystem))
        {
            return false;
        }

        const FString manifestPath = FPaths::Combine(FPaths::AutomationTransientDir(),
            MakeUniqueId(TEXT("event-manifest")) + TEXT(".json"));
        Track(manifestPath);
        ScopedManifestPath.Emplace(ScanSubsystem->ProjectManifestPath, manifestPath);
        ScopedManifest.Emplace(ScanSubsystem->GetProjectManifest(), FSGDTAProjectManifest());

        bOriginalScanningInProgress = ScanSubsystem->bScanningInProgress;
        bOriginalHasCompletedProjectInfoScan = ScanSubsystem->bHasCompletedProjectInfoScan;
        bRestoreScanState = true;
        ScanSubsystem->bScanningInProgress = false;
        ScanSubsystem->bHasCompletedProjectInfoScan = true;
        Test.AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);
        return true;
    }

    const FSGDTASerializerFormatVersionInfo* GetInfoForSerializer(const FSGDTASerializerFormat& SerializerFormat) const
    {
        return ScanSubsystem->GetProjectManifest().GetInfoForSerializer(SerializerFormat);
    }

    void BeginProjectInfoPhase(const FString& FilePath)
    {
        TArray<FString> isolatedDiscoveredFiles;
        isolatedDiscoveredFiles.Add(FilePath);
        BeginProjectInfoPhase(isolatedDiscoveredFiles);
    }

    void BeginProjectInfoPhase(const TArray<FString>& DiscoveredFiles)
    {
        TArray<FString> isolatedDiscoveredFiles = DiscoveredFiles;
        ScopedDiscoveredDTAFiles.Emplace(ScanSubsystem->DiscoveredDTAFiles, MoveTemp(isolatedDiscoveredFiles));
        ScopedPendingProjectInfoFiles.Emplace(ScanSubsystem->PendingProjectInfoFiles, TArray<FString>());
        ScopedPendingProjectInfoChangePaths.Emplace(
            ScanSubsystem->PendingProjectInfoChangePaths, TArray<FString>());

        ScanSubsystem->bScanningInProgress = true;
        ScanSubsystem->bHasCompletedProjectInfoScan = false;
        ScanSubsystem->SetupProjectInfoPhase();
    }

    bool ProcessProjectInfoFiles()
    {
        while (ScanSubsystem->ProcessOneProjectInfoItem())
        {
        }
        return true;
    }

    void CompleteProjectInfoPhase()
    {
        ScanSubsystem->ReconcilePendingProjectInfoChanges();
        ScanSubsystem->bHasCompletedProjectInfoScan = true;
    }

    void CompleteAllScanPhases()
    {
        ScanSubsystem->bScanningInProgress = false;
        ScanSubsystem->bHasCompletedProjectInfoScan = true;
        ScanSubsystem->ReconcilePendingProjectInfoChanges();
    }

    static bool ReconcilePathAgainstDisk(FSGDTAProjectManifest& Manifest, const FString& FilePath)
    {
        return USGDynamicTextAssetScanSubsystem::ReconcileFilePath(Manifest, FilePath);
    }

    void BroadcastFileChange(ESGDynamicTextAssetFileChangeKind Kind, const FString& FilePath)
    {
        FSGDynamicTextAssetFileManager::ON_FILE_CHANGED.Broadcast(Kind, FilePath, FGuid());
    }

    bool RemovePendingScanPath(const FString& FilePath)
    {
        return ScanSubsystem->RemovePendingProjectInfoChangePath(FilePath);
    }

    void DeliverFileChange(ESGDynamicTextAssetFileChangeKind Kind, const FString& FilePath)
    {
        ScanSubsystem->ProcessFileChangeOnGameThread(Kind, FilePath);
    }

    void DeliverRename(const FString& OldFilePath, const FString& NewFilePath)
    {
        ScanSubsystem->ProcessRenamedFileOnGameThread(OldFilePath, NewFilePath);
    }

    bool Arrange(FAutomationTestBase& Test, bool bCloseTab)
    {
        UAssetEditorSubsystem* assetEditors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
        USGDynamicTextAssetScanSubsystem* scan = GEditor ? GEditor->GetEditorSubsystem<USGDynamicTextAssetScanSubsystem>() : nullptr;
        if (!Test.TestNotNull(TEXT("The asset editor subsystem is available"), assetEditors) ||
            !Test.TestNotNull(TEXT("The scan subsystem is available"), scan))
        {
            return false;
        }
        const FString manifestPath = FPaths::Combine(FPaths::AutomationTransientDir(), MakeUniqueId(TEXT("manifest")) + TEXT(".json"));
        Track(manifestPath);
        ScopedManifestPath.Emplace(scan->ProjectManifestPath, manifestPath);
        ScopedManifest.Emplace(scan->GetProjectManifest(), FSGDTAProjectManifest());

        Test.AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);
        if (!Test.TestTrue(TEXT("Create an isolated source file"), CreateJsonFixture(TEXT("src"), Id, Path)))
        {
            return false;
        }

        const FSGDynamicTextAssetFileInfo info = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(Path);
        if (!Test.TestTrue(TEXT("Read the fixture metadata"), info.bIsValid))
        {
            return false;
        }
        USGDynamicTextAssetUnitTest* asset = NewObject<USGDynamicTextAssetUnitTest>();
        asset->SetDynamicTextAssetId(Id);
        asset->SetUserFacingId(info.UserFacingId);
        asset->SetVersion(info.Version);
        asset->TestName = TEXT("OnlyInDirtyTab");

        Editor = MakeWindowlessToolkit(Path, asset);
        Editor->EditedDynamicTextAsset = asset;
        Editor->EditedDynamicTextAssetStrong.Reset(asset);
        Editor->LoadedFileFormatVersion = info.FileFormatVersion;
        Editor->bHasUnsavedChanges = true;
        FSGDynamicTextAssetEditorToolkit::OPEN_EDITORS.Add(Editor->FilePath, Editor);
        if (bCloseTab)
        {
            Editor.Reset();
        }
        return Test.TestTrue(TEXT("The path has pending edits before the operation"),
            FSGDynamicTextAssetEditorToolkit::HasOpenEditorWithUnsavedChanges(Path));
    }

    bool AddCachedEdit(FAutomationTestBase& Test, const FString& FilePath, const FSGDynamicTextAssetId& AssetId,
        const FString& PropertyValue)
    {
        const FSGDynamicTextAssetFileInfo info = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(FilePath);
        if (!Test.TestTrue(TEXT("Read the cached edit source metadata"), info.bIsValid))
        {
            return false;
        }

        USGDynamicTextAssetUnitTest* asset = NewObject<USGDynamicTextAssetUnitTest>();
        asset->SetDynamicTextAssetId(AssetId);
        asset->SetUserFacingId(info.UserFacingId);
        asset->SetVersion(info.Version);
        asset->TestName = PropertyValue;

        FSGDynamicTextAssetEditorToolkit::FDirtyObjectCacheEntry cachedEntry;
        cachedEntry.Object.Reset(asset);
        cachedEntry.LoadedFileFormatVersion = info.FileFormatVersion;
        const FString pathKey = FPaths::ConvertRelativePathToFull(FilePath);
        FSGDynamicTextAssetEditorToolkit::DIRTY_OBJECT_CACHE.Add(pathKey, MoveTemp(cachedEntry));
        TrackDirtyPath(pathKey);
        Track(FilePath);
        return true;
    }

    bool ProbeCachedEditAdoption(const FString& FilePath, TSharedPtr<FWindowlessToolkit>& OutToolkit)
    {
        OutToolkit = MakeWindowlessToolkit(FilePath, NewObject<USGDynamicTextAssetUnitTest>());
        return OutToolkit->TryAdoptCachedDirtyEdit();
    }

    bool TryFocusRegisteredEditor(const FString& FilePath)
    {
        return FSGDynamicTextAssetEditorToolkit::TryFocusExistingEditor(
            FPaths::ConvertRelativePathToFull(FilePath));
    }

    bool LoadFileForOpen(const FString& FilePath, TSharedPtr<FWindowlessToolkit>& OutToolkit)
    {
        OutToolkit = MakeWindowlessToolkit(FilePath, NewObject<USGDynamicTextAssetUnitTest>());
        return OutToolkit->LoadFromFile();
    }

    bool LoadedAssetHasIdentity(const TSharedPtr<FWindowlessToolkit>& Toolkit,
        const FSGDynamicTextAssetId& AssetId) const
    {
        const ISGDynamicTextAssetProvider* provider = Toolkit.IsValid()
            ? Cast<ISGDynamicTextAssetProvider>(Toolkit->EditedDynamicTextAsset)
            : nullptr;
        return provider && provider->GetDynamicTextAssetId() == AssetId;
    }

    bool HasCachedEdit(const FString& FilePath) const
    {
        return FSGDynamicTextAssetEditorToolkit::DIRTY_OBJECT_CACHE.Contains(
            FPaths::ConvertRelativePathToFull(FilePath));
    }

    bool CachedEditHasTestName(const FString& FilePath, const FString& ExpectedTestName) const
    {
        const FSGDynamicTextAssetEditorToolkit::FDirtyObjectCacheEntry* cachedEntry =
            FSGDynamicTextAssetEditorToolkit::DIRTY_OBJECT_CACHE.Find(FPaths::ConvertRelativePathToFull(FilePath));
        const USGDynamicTextAssetUnitTest* asset = cachedEntry
            ? Cast<USGDynamicTextAssetUnitTest>(cachedEntry->Object.Get())
            : nullptr;
        return asset && asset->TestName == ExpectedTestName;
    }

    bool CachedEditHasIdentity(const FString& FilePath, const FSGDynamicTextAssetId& AssetId) const
    {
        const FSGDynamicTextAssetEditorToolkit::FDirtyObjectCacheEntry* cachedEntry =
            FSGDynamicTextAssetEditorToolkit::DIRTY_OBJECT_CACHE.Find(FPaths::ConvertRelativePathToFull(FilePath));
        const ISGDynamicTextAssetProvider* provider = cachedEntry
            ? Cast<ISGDynamicTextAssetProvider>(cachedEntry->Object.Get())
            : nullptr;
        return provider && provider->GetDynamicTextAssetId() == AssetId;
    }

    bool HasOpenRegistration(const FString& FilePath) const
    {
        return FSGDynamicTextAssetEditorToolkit::OPEN_EDITORS.Contains(
            FPaths::ConvertRelativePathToFull(FilePath));
    }

    void TrackPathForCleanup(const FString& FilePath)
    {
        TrackDirtyPath(FilePath);
    }

    TSharedPtr<FWindowlessToolkit> RegisterReplacementToolkit()
    {
        USGDynamicTextAssetUnitTest* asset = NewObject<USGDynamicTextAssetUnitTest>();
        asset->SetDynamicTextAssetId(Id);
        TSharedPtr<FWindowlessToolkit> replacement = MakeWindowlessToolkit(Path, asset);
        replacement->EditedDynamicTextAsset = asset;
        replacement->EditedDynamicTextAssetStrong.Reset(asset);
        FSGDynamicTextAssetEditorToolkit::OPEN_EDITORS.Add(replacement->FilePath, replacement);
        return replacement;
    }

    bool IsRegisteredToolkit(const FString& FilePath,
        const TSharedPtr<FSGDynamicTextAssetEditorToolkit>& ExpectedToolkit) const
    {
        const TSharedPtr<FSGDynamicTextAssetEditorToolkit> registeredToolkit =
            FSGDynamicTextAssetEditorToolkit::OPEN_EDITORS.FindRef(FPaths::ConvertRelativePathToFull(FilePath)).Pin();
        return registeredToolkit.Get() == ExpectedToolkit.Get();
    }

    bool SavePendingEdits(const FString& FilePath, bool bSkipValidation) const
    {
        return FSGDynamicTextAssetEditorToolkit::SavePendingEdits(
            FPaths::ConvertRelativePathToFull(FilePath), bSkipValidation);
    }

    void SetEditorLoadedFileFormatVersion(const FSGDynamicTextAssetVersion& Version)
    {
        if (Editor.IsValid())
        {
            Editor->LoadedFileFormatVersion = Version;
        }
    }

    FSGDynamicTextAssetVersion GetEditorLoadedFileFormatVersion() const
    {
        return Editor.IsValid() ? Editor->LoadedFileFormatVersion : FSGDynamicTextAssetVersion();
    }

    bool GetEditorUserFacingId(FString& OutUserFacingId) const
    {
        const ISGDynamicTextAssetProvider* provider = Editor.IsValid()
            ? Cast<ISGDynamicTextAssetProvider>(Editor->EditedDynamicTextAsset)
            : nullptr;
        if (!provider)
        {
            return false;
        }
        OutUserFacingId = provider->GetUserFacingId();
        return true;
    }

    void RemoveOpenRegistration(const FString& FilePath)
    {
        FSGDynamicTextAssetEditorToolkit::OPEN_EDITORS.Remove(
            FPaths::ConvertRelativePathToFull(FilePath));
    }

    void CheckSavedEdit(FAutomationTestBase& Test, const FString& SavedPath) const
    {
        FString contents;
        Test.TestTrue(TEXT("Disk contains the property edit that was only in memory"),
            FSGDynamicTextAssetFileManager::ReadRawFileContents(SavedPath, contents) && contents.Contains(TEXT("OnlyInDirtyTab")));
        const FSGDynamicTextAssetFileInfo info = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(SavedPath);
        Test.TestTrue(TEXT("The saved asset keeps its original GUID"), info.bIsValid && info.Id == Id);
    }

    FString Path;
    FString NewPath;
    FSGDynamicTextAssetId Id;
    TSharedPtr<FWindowlessToolkit> Editor;

private:
    TSharedPtr<FWindowlessToolkit> MakeWindowlessToolkit(const FString& FilePath, UObject* OpenedAsset)
    {
        TSharedPtr<FWindowlessToolkit> toolkit = MakeShared<FWindowlessToolkit>();
        toolkit->FilePath = FPaths::ConvertRelativePathToFull(FilePath);
        TrackDirtyPath(toolkit->FilePath);
        // Even without a Slate window, the base destructor calls NotifyEditorClosed.
        GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->NotifyAssetOpened(OpenedAsset, toolkit.Get());
        return toolkit;
    }

    void TrackDirtyPath(const FString& FilePath)
    {
        DirtyPaths.AddUnique(FPaths::ConvertRelativePathToFull(FilePath));
    }

    FScopedBridge ScopedBridge;
    TOptional<TGuardValue<FString>> ScopedManifestPath;
    TOptional<TGuardValue<FSGDTAProjectManifest>> ScopedManifest;
    TOptional<TGuardValue<TArray<FString>>> ScopedDiscoveredDTAFiles;
    TOptional<TGuardValue<TArray<FString>>> ScopedPendingProjectInfoFiles;
    TOptional<TGuardValue<TArray<FString>>> ScopedPendingProjectInfoChangePaths;
    TArray<FString> DirtyPaths;
    USGDynamicTextAssetScanSubsystem* ScanSubsystem = nullptr;
    bool bOriginalScanningInProgress = false;
    bool bOriginalHasCompletedProjectInfoScan = false;
    bool bRestoreScanState = false;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTAManifestEvent_Created_RecordsVersion,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ScanSubsystem.FileChanges.CreatedRecordsVersion",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAManifestEvent_Created_RecordsVersion::RunTest(const FString& Parameters)
{
    FSGDTADirtyEditFixture fixture;
    if (!fixture.ArrangeManifestEventFixture(*this))
    {
        return false;
    }

    FSGDynamicTextAssetId id;
    FString filePath;
    if (!TestTrue(TEXT("Create a JSON DTA"), fixture.CreateJsonFixture(TEXT("created"), id, filePath)))
    {
        return false;
    }

    const FSGDTASerializerFormat jsonFormat =
        FSGDTASerializerFormat::FromExtension(SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    const FSGDTASerializerFormatVersionInfo* info = fixture.GetInfoForSerializer(jsonFormat);
    TestNotNull(TEXT("Created event should add the JSON serializer entry"), info);
    if (info)
    {
        TestEqual(TEXT("Created event should count the file once"), info->TotalFileCount, 1);
    }

    const FString outsideRoot = FPaths::Combine(FPaths::AutomationTransientDir(),
        fixture.MakeUniqueId(TEXT("outside-root")) + SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    fixture.Track(outsideRoot);
    FString contents;
    if (!TestTrue(TEXT("Read a valid DTA for the out-of-root write"), FFileHelper::LoadFileToString(contents, *filePath)))
    {
        return false;
    }
    if (!TestTrue(TEXT("Write a DTA outside the scanned root"),
        FSGDynamicTextAssetFileManager::WriteRawFileContents(outsideRoot, contents, false, true, id.GetGuid())))
    {
        return false;
    }
    info = fixture.GetInfoForSerializer(jsonFormat);
    if (TestNotNull(TEXT("The in-root contribution is retained"), info))
    {
        TestEqual(TEXT("Writing a DTA outside the source root must not increase the count"), info->TotalFileCount, 1);
    }

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTAManifestEvent_Duplicate_RecordsVersion,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ScanSubsystem.FileChanges.DuplicateRecordsVersion",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAManifestEvent_Duplicate_RecordsVersion::RunTest(const FString& Parameters)
{
    FSGDTADirtyEditFixture fixture;
    if (!fixture.ArrangeManifestEventFixture(*this))
    {
        return false;
    }

    FSGDynamicTextAssetId sourceId;
    FString sourcePath;
    if (!TestTrue(TEXT("Create the source JSON DTA"), fixture.CreateJsonFixture(TEXT("duplicate-source"), sourceId, sourcePath)))
    {
        return false;
    }

    FSGDynamicTextAssetId duplicateId;
    FString duplicatePath;
    if (!TestTrue(TEXT("Duplicate the source DTA"), FSGDynamicTextAssetFileManager::DuplicateDynamicTextAsset(
        sourcePath, fixture.MakeUniqueId(TEXT("duplicate")), duplicateId, duplicatePath, false)))
    {
        return false;
    }
    fixture.Track(duplicatePath);

    const FSGDTASerializerFormat jsonFormat =
        FSGDTASerializerFormat::FromExtension(SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    const FSGDTASerializerFormatVersionInfo* info = fixture.GetInfoForSerializer(jsonFormat);
    TestNotNull(TEXT("Duplicate event should retain the JSON serializer entry"), info);
    if (info)
    {
        TestEqual(TEXT("Source and duplicate should each contribute once"), info->TotalFileCount, 2);
    }

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTAManifestEvent_Deleted_RemovesVersion,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ScanSubsystem.FileChanges.DeletedRemovesVersion",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAManifestEvent_Deleted_RemovesVersion::RunTest(const FString& Parameters)
{
    FSGDTADirtyEditFixture fixture;
    if (!fixture.ArrangeManifestEventFixture(*this))
    {
        return false;
    }

    FSGDynamicTextAssetId id;
    FString filePath;
    if (!TestTrue(TEXT("Create the JSON DTA"), fixture.CreateJsonFixture(TEXT("deleted"), id, filePath)))
    {
        return false;
    }

    TestTrue(TEXT("Delete the JSON DTA"), FSGDynamicTextAssetFileManager::DeleteDynamicTextAssetFile(filePath, true));

    const FSGDTASerializerFormat jsonFormat =
        FSGDTASerializerFormat::FromExtension(SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    TestNull(TEXT("Deleted event should remove the final JSON contribution"),
        fixture.GetInfoForSerializer(jsonFormat));

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTAManifestEvent_Modified_UpdatesWithoutDoubleCount,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ScanSubsystem.FileChanges.ModifiedDoesNotDoubleCount",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAManifestEvent_Modified_UpdatesWithoutDoubleCount::RunTest(const FString& Parameters)
{
    FSGDTADirtyEditFixture fixture;
    if (!fixture.ArrangeManifestEventFixture(*this))
    {
        return false;
    }

    FSGDynamicTextAssetId id;
    FString filePath;
    if (!TestTrue(TEXT("Create the JSON DTA"), fixture.CreateJsonFixture(TEXT("modified"), id, filePath)))
    {
        return false;
    }

    const FSGDynamicTextAssetFileInfo originalInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(filePath);
    if (!TestTrue(TEXT("Read the original file format version"), originalInfo.bIsValid))
    {
        return false;
    }

    FString contents;
    if (!TestTrue(TEXT("Read the original file contents"), FFileHelper::LoadFileToString(contents, *filePath)))
    {
        return false;
    }

    const FSGDynamicTextAssetVersion modifiedVersion(9, 8, 7);
    const FString oldVersionField = FString::Printf(TEXT("\"fileFormatVersion\": \"%s\""),
        *originalInfo.FileFormatVersion.ToString());
    const FString newVersionField = FString::Printf(TEXT("\"fileFormatVersion\": \"%s\""),
        *modifiedVersion.ToString());
    if (!TestTrue(TEXT("The serialized header contains its current version field"), contents.Contains(oldVersionField)))
    {
        return false;
    }
    contents.ReplaceInline(*oldVersionField, *newVersionField);

    if (!TestTrue(TEXT("Write the externally modified file"),
        FSGDynamicTextAssetFileManager::WriteRawFileContents(filePath, contents, false, true, id.GetGuid())))
    {
        return false;
    }

    const FSGDTASerializerFormat jsonFormat =
        FSGDTASerializerFormat::FromExtension(SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    const FSGDTASerializerFormatVersionInfo* info = fixture.GetInfoForSerializer(jsonFormat);
    TestNotNull(TEXT("Modified event should retain the JSON serializer entry"), info);
    if (info)
    {
        TestEqual(TEXT("Modified event should not add a second file count"), info->TotalFileCount, 1);
        TestFalse(TEXT("Modified event should remove the old version bucket"),
            info->CountByVersion.Contains(originalInfo.FileFormatVersion.ToString()));
        const int32* modifiedCount = info->CountByVersion.Find(modifiedVersion.ToString());
        TestEqual(TEXT("Modified event should record the new version once"),
            modifiedCount ? *modifiedCount : 0, 1);
    }

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTAManifestEvent_DelayedDelete_ReconcilesRecreatedPath,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ScanSubsystem.FileChanges.DelayedDeleteReconcilesRecreatedPath",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAManifestEvent_DelayedDelete_ReconcilesRecreatedPath::RunTest(const FString& Parameters)
{
    FSGDTADirtyEditFixture fixture;
    const USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
    if (!registry || !registry->GetTypeIdForClass(USGDynamicTextAssetUnitTest::StaticClass()).IsValid())
    {
        AddExpectedMessage(TEXT("FSGDynamicTextAssetJsonSerializer::GetDefaultFileContent: No valid Asset Type ID found for class 'SGDynamicTextAssetUnitTest', falling back to class name"),
            ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
    }

    FSGDynamicTextAssetId id;
    FString filePath;
    if (!TestTrue(TEXT("Create the source JSON DTA"),
        fixture.CreateJsonFixture(TEXT("delayed-delete"), id, filePath)))
    {
        return false;
    }

    const FSGDynamicTextAssetFileInfo originalInfo =
        FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(filePath);
    if (!TestTrue(TEXT("Read the source file version"), originalInfo.bIsValid))
    {
        return false;
    }
    FString originalContents;
    if (!TestTrue(TEXT("Read the source file contents"),
        FFileHelper::LoadFileToString(originalContents, *filePath)))
    {
        return false;
    }
    const FSGDynamicTextAssetVersion recreatedVersion(8, 7, 6);
    FSGDTAProjectManifest isolatedManifest;
    isolatedManifest.RecordFileVersion(filePath, originalInfo.SerializerFormat, originalInfo.FileFormatVersion);

    if (!TestTrue(TEXT("Delete the source and notify the live manifest"),
        FSGDynamicTextAssetFileManager::DeleteDynamicTextAssetFile(filePath, true)))
    {
        return false;
    }

    if (!TestTrue(TEXT("Recreate the same path before game-thread event processing"),
        FFileHelper::SaveStringToFile(originalContents, *filePath)))
    {
        return false;
    }
    if (!TestTrue(TEXT("Restore the fixture contents with a changed version"),
        RewriteFileFormatVersionWithoutBroadcast(
            filePath, originalInfo.FileFormatVersion, recreatedVersion)))
    {
        return false;
    }

    TestTrue(TEXT("Delayed delete reconciliation should retain a recreated file"),
        FSGDTADirtyEditFixture::ReconcilePathAgainstDisk(isolatedManifest, filePath));
    const FSGDTASerializerFormatVersionInfo* info =
        isolatedManifest.GetInfoForSerializer(originalInfo.SerializerFormat);
    TestNotNull(TEXT("Recreated path should retain its serializer entry"), info);
    if (info)
    {
        TestEqual(TEXT("Delayed delete should retain one file contribution"), info->TotalFileCount, 1);
        TestFalse(TEXT("Delayed delete should remove the old version bucket"),
            info->CountByVersion.Contains(originalInfo.FileFormatVersion.ToString()));
        const int32* recreatedCount = info->CountByVersion.Find(recreatedVersion.ToString());
        TestEqual(TEXT("Delayed delete should refresh the recreated file's current version"),
            recreatedCount ? *recreatedCount : 0, 1);
    }

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTAManifestEvent_CreatedDeliveredAfterConversionDuringScan_TracksDestination,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ScanSubsystem.FileChanges.CreatedDeliveredAfterConversionDuringScanTracksDestination",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAManifestEvent_CreatedDeliveredAfterConversionDuringScan_TracksDestination::RunTest(
    const FString& Parameters)
{
    FSGDTADirtyEditFixture fixture;
    if (!fixture.ArrangeManifestEventFixture(*this))
    {
        return false;
    }

    fixture.BeginProjectInfoPhase(TArray<FString>());

    FSGDynamicTextAssetId id;
    FString jsonPath;
    if (!TestTrue(TEXT("Create a JSON DTA after the empty scan snapshot"),
        fixture.CreateJsonFixture(TEXT("late-create-convert-during-scan"), id, jsonPath)))
    {
        return false;
    }
    if (!TestTrue(TEXT("Hold the created event as if its game-thread callback is still queued"),
        fixture.RemovePendingScanPath(jsonPath)))
    {
        return false;
    }

    FString xmlPath;
    if (!TestTrue(TEXT("Convert the DTA before the created callback is delivered"),
        FSGDynamicTextAssetFileManager::ConvertFileFormat(
            jsonPath, SGDynamicTextAssetConstants::XML_FILE_EXTENSION, xmlPath, false)))
    {
        return false;
    }
    fixture.Track(xmlPath);
    fixture.DeliverFileChange(ESGDynamicTextAssetFileChangeKind::Created, jsonPath);

    TestTrue(TEXT("The empty startup snapshot should finish"), fixture.ProcessProjectInfoFiles());
    fixture.CompleteAllScanPhases();

    const FSGDTASerializerFormat jsonFormat =
        FSGDTASerializerFormat::FromExtension(SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    const FSGDTASerializerFormat xmlFormat =
        FSGDTASerializerFormat::FromExtension(SGDynamicTextAssetConstants::XML_FILE_EXTENSION);
    TestNull(TEXT("The delayed create callback should not leave a JSON contribution"),
        fixture.GetInfoForSerializer(jsonFormat));
    const FSGDTASerializerFormatVersionInfo* xmlInfo = fixture.GetInfoForSerializer(xmlFormat);
    TestNotNull(TEXT("The converted XML path should be tracked after scan reconciliation"), xmlInfo);
    if (xmlInfo)
    {
        TestEqual(TEXT("The converted XML file should contribute exactly once"), xmlInfo->TotalFileCount, 1);
    }

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTAManifestEvent_RecreatedSourceBeforeRenameDelivery_TracksBothPaths,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ScanSubsystem.FileChanges.RecreatedSourceBeforeRenameDeliveryTracksBothPaths",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAManifestEvent_RecreatedSourceBeforeRenameDelivery_TracksBothPaths::RunTest(const FString& Parameters)
{
    FSGDTADirtyEditFixture fixture;
    if (!fixture.ArrangeManifestEventFixture(*this))
    {
        return false;
    }

    fixture.BeginProjectInfoPhase(TArray<FString>());

    FSGDynamicTextAssetId id;
    FString jsonPath;
    if (!TestTrue(TEXT("Create a JSON DTA after the empty scan snapshot"),
        fixture.CreateJsonFixture(TEXT("recreated-source-before-rename"), id, jsonPath)))
    {
        return false;
    }

    FString jsonContents;
    if (!TestTrue(TEXT("Read the source JSON before conversion"),
        FFileHelper::LoadFileToString(jsonContents, *jsonPath)))
    {
        return false;
    }

    FString xmlPath;
    if (!TestTrue(TEXT("Convert JSON to XML while the scan is active"),
        FSGDynamicTextAssetFileManager::ConvertFileFormat(
            jsonPath, SGDynamicTextAssetConstants::XML_FILE_EXTENSION, xmlPath, false)))
    {
        return false;
    }
    fixture.Track(xmlPath);
    TestTrue(TEXT("Undo the immediate callback's queued destination for this fixture"),
        fixture.RemovePendingScanPath(xmlPath));

    if (!TestTrue(TEXT("Recreate the source path before the rename callback is delivered"),
        FFileHelper::SaveStringToFile(jsonContents, *jsonPath)))
    {
        return false;
    }
    fixture.BroadcastFileChange(ESGDynamicTextAssetFileChangeKind::Created, jsonPath);
    fixture.DeliverRename(jsonPath, xmlPath);

    TestTrue(TEXT("The empty startup snapshot should finish"), fixture.ProcessProjectInfoFiles());
    fixture.CompleteAllScanPhases();

    const FSGDTASerializerFormat jsonFormat =
        FSGDTASerializerFormat::FromExtension(SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    const FSGDTASerializerFormat xmlFormat =
        FSGDTASerializerFormat::FromExtension(SGDynamicTextAssetConstants::XML_FILE_EXTENSION);
    const FSGDTASerializerFormatVersionInfo* jsonInfo = fixture.GetInfoForSerializer(jsonFormat);
    TestNotNull(TEXT("The recreated JSON source path should remain tracked"), jsonInfo);
    if (jsonInfo)
    {
        TestEqual(TEXT("The recreated JSON source should contribute exactly once"), jsonInfo->TotalFileCount, 1);
    }
    const FSGDTASerializerFormatVersionInfo* xmlInfo = fixture.GetInfoForSerializer(xmlFormat);
    TestNotNull(TEXT("The converted XML destination should remain tracked"), xmlInfo);
    if (xmlInfo)
    {
        TestEqual(TEXT("The converted XML destination should contribute exactly once"), xmlInfo->TotalFileCount, 1);
    }

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTAManifestEvent_RenameDeliveredAfterScanCompletion_ReconcilesDestination,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ScanSubsystem.FileChanges.RenameDeliveredAfterScanCompletionReconcilesDestination",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAManifestEvent_RenameDeliveredAfterScanCompletion_ReconcilesDestination::RunTest(
    const FString& Parameters)
{
    FSGDTADirtyEditFixture fixture;
    if (!fixture.ArrangeManifestEventFixture(*this))
    {
        return false;
    }

    FSGDynamicTextAssetId id;
    FString jsonPath;
    if (!TestTrue(TEXT("Create a JSON DTA for the startup snapshot"),
        fixture.CreateJsonFixture(TEXT("rename-delivered-after-scan"), id, jsonPath)))
    {
        return false;
    }
    fixture.BeginProjectInfoPhase(jsonPath);

    FString xmlPath;
    if (!TestTrue(TEXT("Convert the discovered file before scan processing"),
        FSGDynamicTextAssetFileManager::ConvertFileFormat(
            jsonPath, SGDynamicTextAssetConstants::XML_FILE_EXTENSION, xmlPath, false)))
    {
        return false;
    }
    fixture.Track(xmlPath);
    TestTrue(TEXT("Undo the immediate callback's queued source for this fixture"),
        fixture.RemovePendingScanPath(jsonPath));
    TestTrue(TEXT("Undo the immediate callback's queued destination for this fixture"),
        fixture.RemovePendingScanPath(xmlPath));

    TestTrue(TEXT("The startup snapshot should finish"), fixture.ProcessProjectInfoFiles());
    fixture.CompleteAllScanPhases();
    const FSGDTASerializerFormat xmlFormat =
        FSGDTASerializerFormat::FromExtension(SGDynamicTextAssetConstants::XML_FILE_EXTENSION);
    TestNull(TEXT("The XML destination must remain untracked before delayed rename delivery"),
        fixture.GetInfoForSerializer(xmlFormat));
    fixture.DeliverRename(jsonPath, xmlPath);

    const FSGDTASerializerFormat jsonFormat =
        FSGDTASerializerFormat::FromExtension(SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    TestNull(TEXT("The removed JSON source should not leave a manifest contribution"),
        fixture.GetInfoForSerializer(jsonFormat));
    const FSGDTASerializerFormatVersionInfo* xmlInfo = fixture.GetInfoForSerializer(xmlFormat);
    TestNotNull(TEXT("The delayed rename callback should track its XML destination"), xmlInfo);
    if (xmlInfo)
    {
        TestEqual(TEXT("The delayed XML destination should contribute exactly once"), xmlInfo->TotalFileCount, 1);
    }

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTAManifestEvent_ScanLifecycle_ReconcilesAfterProjectInfoAndBeforeAllComplete,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ScanSubsystem.FileChanges.ScanLifecycleReconcilesCurrentDiskState",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAManifestEvent_ScanLifecycle_ReconcilesAfterProjectInfoAndBeforeAllComplete::RunTest(
    const FString& Parameters)
{
    FSGDTADirtyEditFixture fixture;
    if (!fixture.ArrangeManifestEventFixture(*this))
    {
        return false;
    }

    FSGDynamicTextAssetId id;
    FString filePath;
    if (!TestTrue(TEXT("Create the JSON DTA"), fixture.CreateJsonFixture(TEXT("scan-reconcile"), id, filePath)))
    {
        return false;
    }

    const FSGDynamicTextAssetFileInfo originalInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(filePath);
    if (!TestTrue(TEXT("Read the source file version"), originalInfo.bIsValid))
    {
        return false;
    }
    FString originalContents;
    if (!TestTrue(TEXT("Read the source file contents"), FFileHelper::LoadFileToString(originalContents, *filePath)))
    {
        return false;
    }

    fixture.BeginProjectInfoPhase(filePath);
    TestTrue(TEXT("Process the startup project-info snapshot"), fixture.ProcessProjectInfoFiles());

    const FSGDynamicTextAssetVersion projectInfoVersion(7, 6, 5);
    TestTrue(TEXT("Delete the path while the project-info phase is active"),
        FSGDynamicTextAssetFileManager::DeleteDynamicTextAssetFile(filePath, false));
    fixture.BroadcastFileChange(ESGDynamicTextAssetFileChangeKind::Deleted, filePath);
    TestTrue(TEXT("Recreate the path before project-info reconciliation"),
        FFileHelper::SaveStringToFile(originalContents, *filePath));
    TestTrue(TEXT("Write a changed header before project-info reconciliation"),
        RewriteFileFormatVersionWithoutBroadcast(filePath, originalInfo.FileFormatVersion, projectInfoVersion));
    fixture.CompleteProjectInfoPhase();

    const FSGDTASerializerFormat jsonFormat =
        FSGDTASerializerFormat::FromExtension(SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    const FSGDTASerializerFormatVersionInfo* phaseInfo = fixture.GetInfoForSerializer(jsonFormat);
    TestNotNull(TEXT("Project-info completion should reconcile the recreated file"), phaseInfo);
    if (phaseInfo)
    {
        const int32* versionCount = phaseInfo->CountByVersion.Find(projectInfoVersion.ToString());
        TestEqual(TEXT("Project-info completion should record the current header"),
            versionCount ? *versionCount : 0, 1);
    }

    const FSGDynamicTextAssetVersion postPhaseVersion(6, 5, 4);
    TestTrue(TEXT("Capture the project-info reconciled contents"),
        FFileHelper::LoadFileToString(originalContents, *filePath));
    TestTrue(TEXT("Delete the path after project-info but before all scan phases complete"),
        FSGDynamicTextAssetFileManager::DeleteDynamicTextAssetFile(filePath, false));
    fixture.BroadcastFileChange(ESGDynamicTextAssetFileChangeKind::Deleted, filePath);
    TestTrue(TEXT("Recreate the path before all-phase reconciliation"),
        FFileHelper::SaveStringToFile(originalContents, *filePath));
    TestTrue(TEXT("Write a changed header before all-phase reconciliation"),
        RewriteFileFormatVersionWithoutBroadcast(filePath, projectInfoVersion, postPhaseVersion));
    fixture.CompleteAllScanPhases();

    const FSGDTASerializerFormatVersionInfo* allPhasesInfo = fixture.GetInfoForSerializer(jsonFormat);
    TestNotNull(TEXT("All-phase completion should retain the recreated file"), allPhasesInfo);
    if (allPhasesInfo)
    {
        TestEqual(TEXT("All-phase reconciliation should retain one file"), allPhasesInfo->TotalFileCount, 1);
        TestFalse(TEXT("All-phase reconciliation should remove the prior header version"),
            allPhasesInfo->CountByVersion.Contains(projectInfoVersion.ToString()));
        const int32* versionCount = allPhasesInfo->CountByVersion.Find(postPhaseVersion.ToString());
        TestEqual(TEXT("All-phase reconciliation should record the final current header"),
            versionCount ? *versionCount : 0, 1);
    }

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSGDTAManifestEvent_CreateAndConvertDuringScan_TracksDestinations,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ScanSubsystem.FileChanges.CreateAndConvertDuringScanTracksDestinations",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAManifestEvent_CreateAndConvertDuringScan_TracksDestinations::RunTest(const FString& Parameters)
{
    FSGDTADirtyEditFixture fixture;
    if (!fixture.ArrangeManifestEventFixture(*this))
    {
        return false;
    }

    FSGDynamicTextAssetId discoveredId;
    FString discoveredJsonPath;
    if (!TestTrue(TEXT("Create a JSON DTA before the scan snapshot"),
        fixture.CreateJsonFixture(TEXT("discovered-convert-during-scan"), discoveredId, discoveredJsonPath)))
    {
        return false;
    }

    TArray<FString> discoveredFiles;
    discoveredFiles.Add(discoveredJsonPath);
    fixture.BeginProjectInfoPhase(discoveredFiles);

    FString discoveredXmlPath;
    if (!TestTrue(TEXT("Convert a discovered but not-yet-scanned JSON DTA to XML"),
        FSGDynamicTextAssetFileManager::ConvertFileFormat(
            discoveredJsonPath, SGDynamicTextAssetConstants::XML_FILE_EXTENSION, discoveredXmlPath, false)))
    {
        return false;
    }
    fixture.Track(discoveredXmlPath);

    FSGDynamicTextAssetId createdId;
    FString createdJsonPath;
    if (!TestTrue(TEXT("Create a second JSON DTA after the scan snapshot"),
        fixture.CreateJsonFixture(TEXT("created-convert-during-scan"), createdId, createdJsonPath)))
    {
        return false;
    }

    FString createdXmlPath;
    if (!TestTrue(TEXT("Convert the untracked JSON DTA to XML during the scan"),
        FSGDynamicTextAssetFileManager::ConvertFileFormat(
            createdJsonPath, SGDynamicTextAssetConstants::XML_FILE_EXTENSION, createdXmlPath, false)))
    {
        return false;
    }
    fixture.Track(createdXmlPath);

    TestTrue(TEXT("The startup snapshot should finish"), fixture.ProcessProjectInfoFiles());
    fixture.CompleteAllScanPhases();

    const FSGDTASerializerFormat jsonFormat =
        FSGDTASerializerFormat::FromExtension(SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    const FSGDTASerializerFormat xmlFormat =
        FSGDTASerializerFormat::FromExtension(SGDynamicTextAssetConstants::XML_FILE_EXTENSION);
    TestNull(TEXT("The removed JSON path should not leave a manifest contribution"),
        fixture.GetInfoForSerializer(jsonFormat));
    const FSGDTASerializerFormatVersionInfo* xmlInfo = fixture.GetInfoForSerializer(xmlFormat);
    TestNotNull(TEXT("Both converted XML paths should be tracked after scan reconciliation"), xmlInfo);
    if (xmlInfo)
    {
        TestEqual(TEXT("Both converted XML files should contribute exactly once"), xmlInfo->TotalFileCount, 2);
    }

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTACache_Rename_MovesClosedEdit,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Toolkit.DirtyCache.RenameMovesClosedEdit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACache_Rename_MovesClosedEdit::RunTest(const FString& Parameters)
{
    if (ShouldSkipDirtyCacheTest(*this))
    {
        return true;
    }

    FSGDTADirtyEditFixture fixture;
    if (!fixture.Arrange(*this, true))
    {
        return false;
    }
    const FString newName = fixture.MakeUniqueId(TEXT("renamed"));
    if (!TestTrue(TEXT("Rename the closed file"), USGDynamicTextAssetEditorStatics::RenameDynamicTextAsset(fixture.Path, newName, fixture.NewPath)))
    {
        return false;
    }
    TestFalse(TEXT("No pending save under the old path"), FSGDynamicTextAssetEditorToolkit::HasOpenEditorWithUnsavedChanges(fixture.Path));
    TestTrue(TEXT("The renamed path is still dirty"), FSGDynamicTextAssetEditorToolkit::HasOpenEditorWithUnsavedChanges(fixture.NewPath));
    TestTrue(TEXT("Save the renamed edit"), FSGDynamicTextAssetEditorToolkit::SaveOpenEditor(fixture.NewPath));
    fixture.CheckSavedEdit(*this, fixture.NewPath);
    TestEqual(TEXT("Saving the edit did not undo the rename"),
        FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(fixture.NewPath).UserFacingId, newName);
    TestFalse(TEXT("The old path was not recreated"), FSGDynamicTextAssetFileManager::FileExists(fixture.Path));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTACache_Rename_MovesOpenEditor,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Toolkit.DirtyCache.RenameMovesOpenEditor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACache_Rename_MovesOpenEditor::RunTest(const FString& Parameters)
{
    if (ShouldSkipDirtyCacheTest(*this))
    {
        return true;
    }

    FSGDTADirtyEditFixture fixture;
    if (!fixture.Arrange(*this, false))
    {
        return false;
    }

    const FString oldPath = fixture.Editor->GetFilePath();
    const FSGDynamicTextAssetFileInfo originalInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(fixture.Path);
    const FSGDynamicTextAssetVersion sentinelVersion(99, 98, 97);
    fixture.SetEditorLoadedFileFormatVersion(sentinelVersion);
    TestTrue(TEXT("The test sentinel differs from the original file header"),
        originalInfo.bIsValid && sentinelVersion != originalInfo.FileFormatVersion);

    const FString newName = fixture.MakeUniqueId(TEXT("renamed"));
    if (!TestTrue(TEXT("Rename the file while its toolkit remains open"),
        USGDynamicTextAssetEditorStatics::RenameDynamicTextAsset(fixture.Path, newName, fixture.NewPath)))
    {
        return false;
    }

    const FString newPath = FPaths::ConvertRelativePathToFull(fixture.NewPath);
    fixture.TrackPathForCleanup(newPath);
    const FSGDynamicTextAssetFileInfo renamedInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(fixture.NewPath);
    FString editedUserFacingId;
    TestFalse(TEXT("The old editor registration is removed"), fixture.HasOpenRegistration(oldPath));
    TestTrue(TEXT("The new editor registration maps to the same toolkit"),
        fixture.IsRegisteredToolkit(newPath, fixture.Editor));
    TestEqual(TEXT("The open toolkit now points at the renamed path"), fixture.Editor->GetFilePath(), newPath);
    TestTrue(TEXT("The renamed toolkit remains dirty"), fixture.Editor->HasUnsavedChanges());
    TestTrue(TEXT("The edited object exposes its renamed identity"), fixture.GetEditorUserFacingId(editedUserFacingId));
    TestEqual(TEXT("The edited object's UserFacingId matches the renamed file"),
        editedUserFacingId, renamedInfo.UserFacingId);
    TestTrue(TEXT("The renamed file header is valid"), renamedInfo.bIsValid);
    TestEqual(TEXT("The toolkit format version matches the renamed file header"),
        fixture.GetEditorLoadedFileFormatVersion().ToString(), renamedInfo.FileFormatVersion.ToString());

    // Only the in-memory object carries the TestName Arrange set, so finding it proves the entry kept its object.
    bool bEntryFollowedRename = false;
    if (FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        const FSGDTAOpenInstanceRegistry& registry = FSGDTAOpenInstanceRegistry::Get();
        const TSharedPtr<FSGDTAOpenInstance> renamedEntry = registry.FindInstance(newPath);
        const USGDynamicTextAssetUnitTest* renamedObject = renamedEntry.IsValid()
            ? Cast<USGDynamicTextAssetUnitTest>(renamedEntry->GetEditedObject())
            : nullptr;
        if (renamedObject && !registry.FindInstance(oldPath).IsValid())
        {
            bEntryFollowedRename = renamedEntry->IsDirty() && renamedObject->TestName == TEXT("OnlyInDirtyTab");
        }
    }
    TestTrue(TEXT("The registry entry was re-keyed and kept its edited object and dirty flag"), bEntryFollowedRename);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTACache_Convert_SavesClosedEditFirst,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Toolkit.DirtyCache.ConvertSavesClosedEditFirst",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACache_Convert_SavesClosedEditFirst::RunTest(const FString& Parameters)
{
    if (ShouldSkipDirtyCacheTest(*this))
    {
        return true;
    }

    FSGDTADirtyEditFixture fixture;
    if (!fixture.Arrange(*this, true))
    {
        return false;
    }
    if (!TestTrue(TEXT("Save pending edits before conversion"), FSGDynamicTextAssetEditorToolkit::SaveOpenEditor(fixture.Path)))
    {
        return false;
    }
    TestFalse(TEXT("Successful pre-save consumed the cache entry"), FSGDynamicTextAssetEditorToolkit::HasOpenEditorWithUnsavedChanges(fixture.Path));
    const FSGDTAProjectManifest& manifest = GEditor->GetEditorSubsystem<USGDynamicTextAssetScanSubsystem>()->GetProjectManifest();
    const FSGDTASerializerFormat json = FSGDTASerializerFormat::FromExtension(SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    const FSGDTASerializerFormatVersionInfo* jsonInfo = manifest.GetInfoForSerializer(json);
    TestTrue(TEXT("Pre-save counts the previously untracked JSON file once"), jsonInfo && jsonInfo->TotalFileCount == 1);
    if (!TestTrue(TEXT("Convert the saved file"), FSGDynamicTextAssetFileManager::ConvertFileFormat(
        fixture.Path, SGDynamicTextAssetConstants::XML_FILE_EXTENSION, fixture.NewPath, false)))
    {
        return false;
    }
    FSGDynamicTextAssetEditorToolkit::NotifyFileRenamed(fixture.Path, fixture.NewPath);
    const FSGDTASerializerFormat xml = FSGDTASerializerFormat::FromExtension(SGDynamicTextAssetConstants::XML_FILE_EXTENSION);
    const FSGDTASerializerFormatVersionInfo* xmlInfo = manifest.GetInfoForSerializer(xml);
    TestTrue(TEXT("Conversion moves the contribution to XML"), xmlInfo && xmlInfo->TotalFileCount == 1);
    TestNull(TEXT("No JSON contribution remains"), manifest.GetInfoForSerializer(json));
    fixture.CheckSavedEdit(*this, fixture.NewPath);
    TestFalse(TEXT("No dirty entry under the old extension"), FSGDynamicTextAssetEditorToolkit::HasOpenEditorWithUnsavedChanges(fixture.Path));
    TestFalse(TEXT("The converted file needs no further save"), FSGDynamicTextAssetEditorToolkit::HasOpenEditorWithUnsavedChanges(fixture.NewPath));
    TestFalse(TEXT("The old format no longer exists"), FSGDynamicTextAssetFileManager::FileExists(fixture.Path));

    // The pre-save already consumed the entry, so the registry must keep nothing under the old extension
    // and must not bring an unsaved edit back under the new one.
    bool bRegistryFollowedConvert = false;
    if (FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        const FSGDTAOpenInstanceRegistry& registry = FSGDTAOpenInstanceRegistry::Get();
        const TSharedPtr<FSGDTAOpenInstance> convertedEntry = registry.FindInstance(fixture.NewPath);
        if (!registry.FindInstance(fixture.Path).IsValid())
        {
            bRegistryFollowedConvert = !convertedEntry.IsValid() || !convertedEntry->IsDirty();
        }
    }
    TestTrue(TEXT("The registry keeps no entry under the old extension and no unsaved edit under the new one"),
        bRegistryFollowedConvert);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTACache_ShutdownSave_RemovesSavedEntry,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Toolkit.DirtyCache.ShutdownSaveRemovesSavedEntry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACache_ShutdownSave_RemovesSavedEntry::RunTest(const FString& Parameters)
{
    if (ShouldSkipDirtyCacheTest(*this))
    {
        return true;
    }

    FSGDTADirtyEditFixture fixture;
    if (!fixture.Arrange(*this, true))
    {
        return false;
    }

    TestTrue(TEXT("The shutdown save path writes the closed dirty edit"),
        fixture.SavePendingEdits(fixture.Path, /*bSkipValidation*/ true));
    TestFalse(TEXT("A successful shutdown save removes the cached entry"), fixture.HasCachedEdit(fixture.Path));
    fixture.CheckSavedEdit(*this, fixture.Path);
    return true;
}

#if PLATFORM_WINDOWS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTACache_PreSaveFailure_RetainsClosedEdit,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Toolkit.DirtyCache.PreSaveFailureRetainsClosedEdit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACache_PreSaveFailure_RetainsClosedEdit::RunTest(const FString& Parameters)
{
    if (ShouldSkipDirtyCacheTest(*this))
    {
        return true;
    }

    FSGDTADirtyEditFixture fixture;
    if (!fixture.Arrange(*this, true))
    {
        return false;
    }
    IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
    if (!TestTrue(TEXT("Protect only the test file from writes"), platformFile.SetReadOnly(*fixture.Path, true)))
    {
        return false;
    }
    AddExpectedError(TEXT("WriteRawFileContents: Failed to write file"), EAutomationExpectedErrorFlags::Contains, 1);
    AddExpectedErrorPlain(FString::Printf(TEXT("Failed to write FilePath(%s)"), *FPaths::ConvertRelativePathToFull(fixture.Path)),
        EAutomationExpectedErrorFlags::Contains, 1);
    const bool bPreSaveSucceeded = FSGDynamicTextAssetEditorToolkit::SaveOpenEditor(fixture.Path);
    platformFile.SetReadOnly(*fixture.Path, false);

    TestFalse(TEXT("Convert's pre-save gate reports failure"), bPreSaveSucceeded);
    TestTrue(TEXT("The failed save leaves the closed edit dirty"), FSGDynamicTextAssetEditorToolkit::HasOpenEditorWithUnsavedChanges(fixture.Path));
    TestTrue(TEXT("The same edit can be saved on retry"), FSGDynamicTextAssetEditorToolkit::SaveOpenEditor(fixture.Path));
    fixture.CheckSavedEdit(*this, fixture.Path);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTACache_FailedRename_KeepsClosedEdit,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Toolkit.DirtyCache.FailedRenameKeepsClosedEdit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACache_FailedRename_KeepsClosedEdit::RunTest(const FString& Parameters)
{
    if (ShouldSkipDirtyCacheTest(*this))
    {
        return true;
    }

    FSGDTADirtyEditFixture fixture;
    if (!fixture.Arrange(*this, true))
    {
        return false;
    }
    const FString newName = fixture.MakeUniqueId(TEXT("renamed"));
    // Tracked through the fixture so a regression that writes the new file still cleans it up.
    fixture.NewPath = FSGDynamicTextAssetFileManager::BuildFilePath(
        USGDynamicTextAssetUnitTest::StaticClass(), newName, SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
    IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
    if (!TestTrue(TEXT("Protect only the test file from deletion"), platformFile.SetReadOnly(*fixture.Path, true)))
    {
        return false;
    }
    ON_SCOPE_EXIT
    {
        platformFile.SetReadOnly(*fixture.Path, false);
    };
    AddExpectedError(TEXT("Source file is read-only, check it out or make it writable first"), EAutomationExpectedErrorFlags::Contains, 1);
    FString outNewPath;
    const bool bRenamed = USGDynamicTextAssetEditorStatics::RenameDynamicTextAsset(fixture.Path, newName, outNewPath);
    platformFile.SetReadOnly(*fixture.Path, false);

    TestFalse(TEXT("The rename of a read-only source fails"), bRenamed);
    TestFalse(TEXT("No file was written at the new path"), FSGDynamicTextAssetFileManager::FileExists(fixture.NewPath));
    TestTrue(TEXT("The closed edit stays at the original path"), FSGDynamicTextAssetEditorToolkit::HasOpenEditorWithUnsavedChanges(fixture.Path));
    TestFalse(TEXT("The closed edit did not move to the new path"), FSGDynamicTextAssetEditorToolkit::HasOpenEditorWithUnsavedChanges(fixture.NewPath));
    TestTrue(TEXT("The edit can still be saved at the original path"), FSGDynamicTextAssetEditorToolkit::SaveOpenEditor(fixture.Path));
    fixture.CheckSavedEdit(*this, fixture.Path);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTACache_ShutdownSaveFailure_RetainsEntry,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Toolkit.DirtyCache.ShutdownSaveFailureRetainsEntry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACache_ShutdownSaveFailure_RetainsEntry::RunTest(const FString& Parameters)
{
    if (ShouldSkipDirtyCacheTest(*this))
    {
        return true;
    }

    FSGDTADirtyEditFixture fixture;
    if (!fixture.Arrange(*this, true))
    {
        return false;
    }

    IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
    if (!TestTrue(TEXT("Protect only the test file from writes"), platformFile.SetReadOnly(*fixture.Path, true)))
    {
        return false;
    }
    ON_SCOPE_EXIT
    {
        platformFile.SetReadOnly(*fixture.Path, false);
    };

    AddExpectedError(TEXT("WriteRawFileContents: Failed to write file"), EAutomationExpectedErrorFlags::Contains, 1);
    AddExpectedErrorPlain(FString::Printf(TEXT("Failed to write FilePath(%s)"), *FPaths::ConvertRelativePathToFull(fixture.Path)),
        EAutomationExpectedErrorFlags::Contains, 1);
    TestFalse(TEXT("A read-only closed edit fails the shutdown save"),
        fixture.SavePendingEdits(fixture.Path, /*bSkipValidation*/ true));
    TestTrue(TEXT("The failed shutdown save retains the cached entry"), fixture.HasCachedEdit(fixture.Path));
    TestTrue(TEXT("The retained cache entry still contains the in-memory edit"),
        fixture.CachedEditHasTestName(fixture.Path, TEXT("OnlyInDirtyTab")));
    return true;
}
#endif // PLATFORM_WINDOWS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTACache_Delete_DiscardsClosedEdit,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Toolkit.DirtyCache.DeleteDiscardsClosedEdit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACache_Delete_DiscardsClosedEdit::RunTest(const FString& Parameters)
{
    if (ShouldSkipDirtyCacheTest(*this))
    {
        return true;
    }

    FSGDTADirtyEditFixture fixture;
    if (!fixture.Arrange(*this, true))
    {
        return false;
    }
    const FString fullPath = FPaths::ConvertRelativePathToFull(fixture.Path);
    FString deletePath = FPaths::GetPath(fullPath) + TEXT("//") + FPaths::GetCleanFilename(fullPath);
#if PLATFORM_WINDOWS
    deletePath.ReplaceInline(TEXT("/"), TEXT("\\"));
#endif
    TestTrue(TEXT("Delete the closed file through an equivalent path"), USGDynamicTextAssetEditorStatics::DeleteDynamicTextAsset(deletePath));
    TestFalse(TEXT("No deleted path in the cache"), FSGDynamicTextAssetEditorToolkit::HasOpenEditorWithUnsavedChanges(fixture.Path));
    TestTrue(TEXT("A subsequent save has nothing to do"), FSGDynamicTextAssetEditorToolkit::SaveOpenEditor(fixture.Path));
    TestFalse(TEXT("The deleted file stays absent"), FSGDynamicTextAssetFileManager::FileExists(fixture.Path));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTACache_Delete_DoesNotRecacheOnClose,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Toolkit.DirtyCache.DeleteDoesNotRecacheOnClose",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACache_Delete_DoesNotRecacheOnClose::RunTest(const FString& Parameters)
{
    if (ShouldSkipDirtyCacheTest(*this))
    {
        return true;
    }

    FSGDTADirtyEditFixture fixture;
    if (!fixture.Arrange(*this, false))
    {
        return false;
    }
    TestTrue(TEXT("Delete the open file"), USGDynamicTextAssetEditorStatics::DeleteDynamicTextAsset(fixture.Path));
    TestTrue(TEXT("The toolkit was asked to close"), fixture.Editor->bCloseRequested);
    fixture.Editor.Reset(); // Delayed teardown must not resurrect the deleted entry.
    TestFalse(TEXT("Destroyed toolkit did not re-cache the deleted path"), FSGDynamicTextAssetEditorToolkit::HasOpenEditorWithUnsavedChanges(fixture.Path));
    TestTrue(TEXT("Saving this path is a no-op"), FSGDynamicTextAssetEditorToolkit::SaveOpenEditor(fixture.Path));
    TestFalse(TEXT("The deleted file stays absent"), FSGDynamicTextAssetFileManager::FileExists(fixture.Path));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTACache_RenameOntoStaleClosedEdit,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Toolkit.DirtyCache.RenameOntoStaleClosedEdit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACache_RenameOntoStaleClosedEdit::RunTest(const FString& Parameters)
{
    if (ShouldSkipDirtyCacheTest(*this))
    {
        return true;
    }

    FSGDTADirtyEditFixture fixture;
    if (!fixture.Arrange(*this, true))
    {
        return false;
    }

    const FSGDynamicTextAssetFileInfo staleInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(fixture.Path);
    if (!TestTrue(TEXT("Read the stale destination identity"), staleInfo.bIsValid))
    {
        return false;
    }

    FSGDynamicTextAssetId sourceId;
    FString sourcePath;
    if (!TestTrue(TEXT("Create the asset being renamed onto the stale path"),
        fixture.CreateJsonFixture(TEXT("renameSource"), sourceId, sourcePath)))
    {
        return false;
    }
    if (!fixture.AddCachedEdit(*this, sourcePath, sourceId, TEXT("RenameSourceEdit")))
    {
        return false;
    }

    IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
    if (!TestTrue(TEXT("Simulate an external delete without notifying the editor"), platformFile.DeleteFile(*fixture.Path)))
    {
        return false;
    }

    int32 dirtyBroadcastCount = 0;
    const FDelegateHandle dirtyStateHandle = FSGDynamicTextAssetEditorToolkit::OnDirtyStateChanged.AddLambda(
        [&dirtyBroadcastCount]() { ++dirtyBroadcastCount; });
    ON_SCOPE_EXIT
    {
        FSGDynamicTextAssetEditorToolkit::OnDirtyStateChanged.Remove(dirtyStateHandle);
    };

    AddExpectedMessagePlain(
        FString::Printf(TEXT("FSGDynamicTextAssetEditorToolkit::DiscardEditorStateForPath: Discarded stale state FilePath(%s)"),
            *FPaths::ConvertRelativePathToFull(fixture.Path)),
        ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
    const FString newName = staleInfo.UserFacingId;
    if (!TestTrue(TEXT("Rename the source onto the reused destination"),
        USGDynamicTextAssetEditorStatics::RenameDynamicTextAsset(sourcePath, newName, fixture.NewPath)))
    {
        return false;
    }

    TestEqual(TEXT("The rename reuses the destination path"),
        FPaths::ConvertRelativePathToFull(fixture.NewPath), FPaths::ConvertRelativePathToFull(fixture.Path));
    TestTrue(TEXT("The renamed source edit is now pending at the destination"),
        FSGDynamicTextAssetEditorToolkit::HasOpenEditorWithUnsavedChanges(fixture.NewPath));
    TestEqual(TEXT("Discard and source move refresh dirty state once"), dirtyBroadcastCount, 1);
    TestTrue(TEXT("Only the renamed source identity remains in the destination cache"),
        fixture.CachedEditHasIdentity(fixture.NewPath, sourceId));

    if (!TestTrue(TEXT("Save the renamed source edit"),
        FSGDynamicTextAssetEditorToolkit::SaveOpenEditor(fixture.NewPath)))
    {
        return false;
    }

    FString contents;
    TestTrue(TEXT("The destination contains the renamed source edit"),
        FSGDynamicTextAssetFileManager::ReadRawFileContents(fixture.NewPath, contents)
            && contents.Contains(TEXT("RenameSourceEdit")));
    TestFalse(TEXT("The discarded edit did not overwrite the destination"), contents.Contains(TEXT("OnlyInDirtyTab")));
    const FSGDynamicTextAssetFileInfo savedInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(fixture.NewPath);
    TestTrue(TEXT("The destination keeps the renamed source GUID"), savedInfo.bIsValid && savedInfo.Id == sourceId);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTACache_RenameOntoStaleOpenEditor,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Toolkit.DirtyCache.RenameOntoStaleOpenEditor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACache_RenameOntoStaleOpenEditor::RunTest(const FString& Parameters)
{
    if (ShouldSkipDirtyCacheTest(*this))
    {
        return true;
    }

    FSGDTADirtyEditFixture fixture;
    if (!fixture.Arrange(*this, false))
    {
        return false;
    }

    const FSGDynamicTextAssetFileInfo staleInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(fixture.Path);
    FSGDynamicTextAssetId sourceId;
    FString sourcePath;
    if (!TestTrue(TEXT("Read the stale destination metadata"), staleInfo.bIsValid)
        || !TestTrue(TEXT("Create the asset being renamed onto the stale path"),
            fixture.CreateJsonFixture(TEXT("openRenameSource"), sourceId, sourcePath)))
    {
        return false;
    }

    IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
    if (!TestTrue(TEXT("Simulate an external delete without notifying the editor"), platformFile.DeleteFile(*fixture.Path)))
    {
        return false;
    }

    int32 dirtyBroadcastCount = 0;
    const FDelegateHandle dirtyStateHandle = FSGDynamicTextAssetEditorToolkit::OnDirtyStateChanged.AddLambda(
        [&dirtyBroadcastCount]() { ++dirtyBroadcastCount; });
    ON_SCOPE_EXIT
    {
        FSGDynamicTextAssetEditorToolkit::OnDirtyStateChanged.Remove(dirtyStateHandle);
    };

    AddExpectedMessagePlain(
        FString::Printf(TEXT("FSGDynamicTextAssetEditorToolkit::DiscardEditorStateForPath: Discarded stale state FilePath(%s)"),
            *FPaths::ConvertRelativePathToFull(fixture.Path)),
        ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
    if (!TestTrue(TEXT("Rename onto the path owned by the stale open toolkit"),
        USGDynamicTextAssetEditorStatics::RenameDynamicTextAsset(sourcePath, staleInfo.UserFacingId, fixture.NewPath)))
    {
        return false;
    }

    TestTrue(TEXT("The stale toolkit was asked to close"), fixture.Editor->bCloseRequested);
    TestTrue(TEXT("The stale toolkit was detached"), fixture.Editor->GetFilePath().IsEmpty());
    TestFalse(TEXT("The stale toolkit cannot remain dirty"), fixture.Editor->HasUnsavedChanges());
    TestFalse(TEXT("No stale destination editor registration remains"),
        fixture.HasOpenRegistration(fixture.Path));
    TestEqual(TEXT("Destination invalidation broadcasts even with no source editor state"), dirtyBroadcastCount, 1);
    const FSGDynamicTextAssetFileInfo renamedInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(fixture.NewPath);
    TestTrue(TEXT("The renamed file keeps the source GUID"), renamedInfo.bIsValid && renamedInfo.Id == sourceId);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTACache_DestructorKeepsReplacementRegistration,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Toolkit.DirtyCache.DestructorKeepsReplacementRegistration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACache_DestructorKeepsReplacementRegistration::RunTest(const FString& Parameters)
{
    if (ShouldSkipDirtyCacheTest(*this))
    {
        return true;
    }

    FSGDTADirtyEditFixture fixture;
    if (!fixture.Arrange(*this, false))
    {
        return false;
    }

    const TSharedPtr<FSGDTADirtyEditFixture::FWindowlessToolkit> replacement = fixture.RegisterReplacementToolkit();

    fixture.Editor.Reset();

    TestTrue(TEXT("The replacement toolkit remains registered after the old toolkit is destroyed"),
        fixture.IsRegisteredToolkit(fixture.Path, replacement));
    fixture.RemoveOpenRegistration(fixture.Path);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTACache_SaveRefusesDifferentGuid,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Toolkit.DirtyCache.SaveRefusesDifferentGuid",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACache_SaveRefusesDifferentGuid::RunTest(const FString& Parameters)
{
    if (ShouldSkipDirtyCacheTest(*this))
    {
        return true;
    }

    FSGDTADirtyEditFixture fixture;
    if (!fixture.Arrange(*this, true))
    {
        return false;
    }

    const FSGDynamicTextAssetFileInfo staleInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(fixture.Path);
    if (!TestTrue(TEXT("Read the original asset metadata"), staleInfo.bIsValid))
    {
        return false;
    }

    IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
    if (!TestTrue(TEXT("Remove the old file before creating a different asset at its path"), platformFile.DeleteFile(*fixture.Path)))
    {
        return false;
    }

    FSGDynamicTextAssetId replacementId;
    FString replacementPath;
    if (!TestTrue(TEXT("Create a different asset at the same path"),
        FSGDynamicTextAssetFileManager::CreateDynamicTextAssetFile(
            USGDynamicTextAssetUnitTest::StaticClass(), staleInfo.UserFacingId,
            SGDynamicTextAssetConstants::JSON_FILE_EXTENSION, replacementId, replacementPath)))
    {
        return false;
    }
    fixture.Track(replacementPath);
    TestTrue(TEXT("The replacement file has a different identity"), replacementId != fixture.Id);

    AddExpectedErrorPlain(
        FString::Printf(TEXT("Refusing to overwrite a different asset FilePath(%s)"),
            *FPaths::ConvertRelativePathToFull(fixture.Path)),
        EAutomationExpectedErrorFlags::Contains, 1);
    TestFalse(TEXT("Saving refuses to overwrite a different asset"),
        FSGDynamicTextAssetEditorToolkit::SaveOpenEditor(fixture.Path));
    TestTrue(TEXT("A refused save retains the pending edit"),
        FSGDynamicTextAssetEditorToolkit::HasOpenEditorWithUnsavedChanges(fixture.Path));

    FSGDynamicTextAssetFileInfo preservedInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(fixture.Path);
    TestTrue(TEXT("The replacement asset GUID remains on disk"), preservedInfo.bIsValid && preservedInfo.Id == replacementId);

    if (!TestTrue(TEXT("Remove the replacement to exercise the allowed missing-file save"), platformFile.DeleteFile(*fixture.Path)))
    {
        return false;
    }
    TestTrue(TEXT("A missing file can still be recreated by saving pending edits"),
        FSGDynamicTextAssetEditorToolkit::SaveOpenEditor(fixture.Path));
    preservedInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(fixture.Path);
    TestTrue(TEXT("The recreated file carries the edited provider GUID"), preservedInfo.bIsValid && preservedInfo.Id == fixture.Id);
    fixture.CheckSavedEdit(*this, fixture.Path);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTACache_OpenEditorDiscardsMismatchedLiveToolkit,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Toolkit.DirtyCache.OpenEditorDiscardsMismatchedLiveToolkit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACache_OpenEditorDiscardsMismatchedLiveToolkit::RunTest(const FString& Parameters)
{
    if (ShouldSkipDirtyCacheTest(*this))
    {
        return true;
    }

    FSGDTADirtyEditFixture fixture;
    if (!fixture.Arrange(*this, false))
    {
        return false;
    }

    const FSGDynamicTextAssetFileInfo staleInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(fixture.Path);
    if (!TestTrue(TEXT("Read the stale live editor metadata"), staleInfo.bIsValid))
    {
        return false;
    }

    IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
    if (!TestTrue(TEXT("Remove the old file before creating a different asset at its path"),
        platformFile.DeleteFile(*fixture.Path)))
    {
        return false;
    }

    FSGDynamicTextAssetId replacementId;
    FString replacementPath;
    if (!TestTrue(TEXT("Create a different asset at the open editor's path"),
        FSGDynamicTextAssetFileManager::CreateDynamicTextAssetFile(
            USGDynamicTextAssetUnitTest::StaticClass(), staleInfo.UserFacingId,
            SGDynamicTextAssetConstants::JSON_FILE_EXTENSION, replacementId, replacementPath)))
    {
        return false;
    }
    fixture.Track(replacementPath);
    TestTrue(TEXT("The replacement file has a different identity"), replacementId != fixture.Id);
    TestEqual(TEXT("The replacement file reuses the live editor's path"),
        FPaths::ConvertRelativePathToFull(replacementPath), FPaths::ConvertRelativePathToFull(fixture.Path));

    AddExpectedMessagePlain(
        FString::Printf(TEXT("FSGDynamicTextAssetEditorToolkit::DiscardEditorStateForPath: Discarded stale state FilePath(%s)"),
            *FPaths::ConvertRelativePathToFull(fixture.Path)),
        ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
    TestFalse(TEXT("OpenEditor does not focus a live toolkit with a different on-disk identity"),
        fixture.TryFocusRegisteredEditor(fixture.Path));
    TestTrue(TEXT("The stale toolkit was asked to close"), fixture.Editor->bCloseRequested);
    TestTrue(TEXT("The stale toolkit was detached"), fixture.Editor->GetFilePath().IsEmpty());
    TestFalse(TEXT("The stale toolkit cannot remain dirty"), fixture.Editor->HasUnsavedChanges());
    TestFalse(TEXT("The stale toolkit registration was removed"), fixture.HasOpenRegistration(fixture.Path));

    TSharedPtr<FSGDTADirtyEditFixture::FWindowlessToolkit> replacementToolkit;
    TestTrue(TEXT("The replacement file proceeds through the normal file-loading method"),
        fixture.LoadFileForOpen(replacementPath, replacementToolkit));
    TestTrue(TEXT("The loaded provider has the replacement file's identity"),
        fixture.LoadedAssetHasIdentity(replacementToolkit, replacementId));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTACache_CreateDoesNotAdoptStaleCachedEdit,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Toolkit.DirtyCache.CreateDoesNotAdoptStaleCachedEdit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACache_CreateDoesNotAdoptStaleCachedEdit::RunTest(const FString& Parameters)
{
    if (ShouldSkipDirtyCacheTest(*this))
    {
        return true;
    }

    FSGDTADirtyEditFixture fixture;
    if (!fixture.Arrange(*this, true))
    {
        return false;
    }

    const FSGDynamicTextAssetFileInfo staleInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(fixture.Path);
    if (!TestTrue(TEXT("Read the stale cached asset metadata"), staleInfo.bIsValid))
    {
        return false;
    }
    IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
    if (!TestTrue(TEXT("Remove the old file before recreating its path"), platformFile.DeleteFile(*fixture.Path)))
    {
        return false;
    }

    FSGDynamicTextAssetId createdId;
    FString createdPath;
    if (!TestTrue(TEXT("Create a new asset using the reused path"),
        FSGDynamicTextAssetFileManager::CreateDynamicTextAssetFile(
            USGDynamicTextAssetUnitTest::StaticClass(), staleInfo.UserFacingId,
            SGDynamicTextAssetConstants::JSON_FILE_EXTENSION, createdId, createdPath)))
    {
        return false;
    }
    fixture.Track(createdPath);

    int32 dirtyBroadcastCount = 0;
    const FDelegateHandle dirtyStateHandle = FSGDynamicTextAssetEditorToolkit::OnDirtyStateChanged.AddLambda(
        [&dirtyBroadcastCount]() { ++dirtyBroadcastCount; });
    ON_SCOPE_EXIT
    {
        FSGDynamicTextAssetEditorToolkit::OnDirtyStateChanged.Remove(dirtyStateHandle);
    };

    AddExpectedMessagePlain(
        FString::Printf(TEXT("FSGDynamicTextAssetEditorToolkit::DiscardEditorStateForPath: Discarded stale state FilePath(%s)"),
            *FPaths::ConvertRelativePathToFull(createdPath)),
        ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
    TSharedPtr<FSGDTADirtyEditFixture::FWindowlessToolkit> probeToolkit;
    TestFalse(TEXT("The Create path does not adopt the old cached provider"),
        fixture.ProbeCachedEditAdoption(createdPath, probeToolkit));
    TestFalse(TEXT("The old cached edit was removed"), fixture.HasCachedEdit(createdPath));
    TestTrue(TEXT("The new file uses a new identity"), createdId != fixture.Id);
    TestEqual(TEXT("Discarding stale Create-path state broadcasts dirty changes"), dirtyBroadcastCount, 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGDTACache_DuplicateDoesNotAdoptStaleCachedEdit,
    "Plugins.StartGames.SGDynamicTextAssets.Editor.Toolkit.DirtyCache.DuplicateDoesNotAdoptStaleCachedEdit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACache_DuplicateDoesNotAdoptStaleCachedEdit::RunTest(const FString& Parameters)
{
    if (ShouldSkipDirtyCacheTest(*this))
    {
        return true;
    }

    FSGDTADirtyEditFixture fixture;
    if (!fixture.Arrange(*this, true))
    {
        return false;
    }

    const FSGDynamicTextAssetFileInfo staleInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(fixture.Path);
    FSGDynamicTextAssetId sourceId;
    FString sourcePath;
    if (!TestTrue(TEXT("Read the stale cached asset metadata"), staleInfo.bIsValid)
        || !TestTrue(TEXT("Create the asset to duplicate"),
            fixture.CreateJsonFixture(TEXT("duplicateSource"), sourceId, sourcePath)))
    {
        return false;
    }

    IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
    if (!TestTrue(TEXT("Remove the old file before duplicating onto its path"), platformFile.DeleteFile(*fixture.Path)))
    {
        return false;
    }

    FSGDynamicTextAssetId duplicateId;
    FString duplicatePath;
    if (!TestTrue(TEXT("Duplicate a different asset using the reused path"),
        FSGDynamicTextAssetFileManager::DuplicateDynamicTextAsset(
            sourcePath, staleInfo.UserFacingId, duplicateId, duplicatePath, false)))
    {
        return false;
    }
    fixture.Track(duplicatePath);

    int32 dirtyBroadcastCount = 0;
    const FDelegateHandle dirtyStateHandle = FSGDynamicTextAssetEditorToolkit::OnDirtyStateChanged.AddLambda(
        [&dirtyBroadcastCount]() { ++dirtyBroadcastCount; });
    ON_SCOPE_EXIT
    {
        FSGDynamicTextAssetEditorToolkit::OnDirtyStateChanged.Remove(dirtyStateHandle);
    };

    AddExpectedMessagePlain(
        FString::Printf(TEXT("FSGDynamicTextAssetEditorToolkit::DiscardEditorStateForPath: Discarded stale state FilePath(%s)"),
            *FPaths::ConvertRelativePathToFull(duplicatePath)),
        ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
    TSharedPtr<FSGDTADirtyEditFixture::FWindowlessToolkit> probeToolkit;
    TestFalse(TEXT("The Duplicate path does not adopt the old cached provider"),
        fixture.ProbeCachedEditAdoption(duplicatePath, probeToolkit));
    TestFalse(TEXT("The old cached edit was removed"), fixture.HasCachedEdit(duplicatePath));
    TestTrue(TEXT("The duplicate uses a new identity"), duplicateId != fixture.Id);
    TestEqual(TEXT("Discarding stale Duplicate-path state broadcasts dirty changes"), dirtyBroadcastCount, 1);
    return true;
}

#endif // WITH_AUTOMATION_WORKER
