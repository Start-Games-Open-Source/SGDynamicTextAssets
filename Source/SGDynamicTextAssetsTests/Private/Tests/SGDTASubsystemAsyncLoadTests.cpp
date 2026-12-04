// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Containers/StringConv.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Logging/LogMacros.h"
#include "Management/SGDTAFileManager.h"
#include "Misc/Paths.h"
#include "Serialization/Archive.h"
#include "Subsystem/SGDynamicTextAssetSubsystem.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

DEFINE_LOG_CATEGORY_STATIC(LogSGDTASubsystemAsyncLoadTests, Log, All);

namespace
{
    /**
     * Owns one discoverable file and transient objects for an async failure test.
     * The delegate retains this state after a timeout so cleanup cannot race file I/O.
     */
    struct FSGDTASubsystemAsyncLoadState
    {
        ~FSGDTASubsystemAsyncLoadState()
        {
            if (!Cleanup())
            {
                UE_LOG(LogSGDTASubsystemAsyncLoadTests, Warning,
                    TEXT("FSGDTASubsystemAsyncLoadState::Cleanup: Could not remove owned test resources Directory(%s)"),
                    *Directory);
            }
        }

        /** Creates only an isolated child directory and an exclusively owned file. */
        bool Initialize(FAutomationTestBase& Test)
        {
            IFileManager& fileManager = IFileManager::Get();
            const FString rootPath = FSGDynamicTextAssetFileManager::GetDynamicTextAssetsRootPath();
            if (!Test.TestTrue(TEXT("The existing DTA content root must be available"), fileManager.DirectoryExists(*rootPath)))
            {
                return false;
            }

            const FString uniqueName = TEXT("STORY042_AsyncLoad_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
            Directory = FPaths::Combine(rootPath, uniqueName);
            if (fileManager.DirectoryExists(*Directory) || fileManager.FileExists(*Directory))
            {
                Test.AddError(TEXT("Refusing to reuse an existing async-load test location"));
                return false;
            }
            if (!Test.TestTrue(TEXT("Create the isolated test directory"), fileManager.MakeDirectory(*Directory, false)))
            {
                return false;
            }
            bOwnsDirectory = true;
            FilePath = FPaths::Combine(Directory, TEXT("Unresolved.dta.json"));

            // No registry or manifest mutation: this unique legacy name cannot resolve to a loaded class.
            const FString contents = FString::Printf(
                TEXT("{\"sgFileInformation\":{\"type\":\"MissingClass_%s\",\"version\":\"1.0.0\",\"id\":\"%s\",\"userfacingid\":\"%s\",\"fileFormatVersion\":\"2.0.0\"},\"data\":{}}"),
                *uniqueName, *Id.ToString(), *uniqueName);
            TUniquePtr<FArchive> fileWriter(fileManager.CreateFileWriter(*FilePath, FILEWRITE_NoReplaceExisting));
            if (!Test.TestTrue(TEXT("Exclusively create the test DTA without overwriting"), fileWriter.IsValid()))
            {
                return false;
            }
            bOwnsFile = true; // Also clean up a partial write on failure.
            FTCHARToUTF8 utf8Contents(*contents);
            TArray<uint8> fileBytes;
            fileBytes.Append(reinterpret_cast<const uint8*>(utf8Contents.Get()), utf8Contents.Length());
            fileWriter->Serialize(fileBytes.GetData(), fileBytes.Num());
            const bool bClosed = fileWriter->Close();
            if (!Test.TestTrue(TEXT("Write and close the test DTA"), bClosed && !fileWriter->IsError()))
            {
                return false;
            }
            fileWriter.Reset();

            // No world, subsystem collection initialization, or live game instance is needed.
            GameInstance.Reset(NewObject<UGameInstance>(GetTransientPackage(), NAME_None, RF_Transient));
            Subsystem.Reset(NewObject<USGDynamicTextAssetSubsystem>(GameInstance.Get(), NAME_None, RF_Transient));
            WeakSubsystem = Subsystem.Get();
            return true;
        }

        /** Deletes only our file and then our empty directory, never recursively. */
        bool Cleanup()
        {
            if (bOwnsFile)
            {
                if (!IFileManager::Get().Delete(*FilePath, true, false, true))
                {
                    return false;
                }
                bOwnsFile = false;
            }
            if (bOwnsDirectory)
            {
                if (!IFileManager::Get().DeleteDirectory(*Directory, false, false))
                {
                    return false;
                }
                bOwnsDirectory = false;
            }
            return true;
        }

        FString Directory = TEXT("");
        FString FilePath = TEXT("");
        TStrongObjectPtr<UGameInstance> GameInstance{ nullptr };
        TStrongObjectPtr<USGDynamicTextAssetSubsystem> Subsystem{ nullptr };
        TWeakObjectPtr<USGDynamicTextAssetSubsystem> WeakSubsystem = nullptr;
        FSGDynamicTextAssetId Id = FSGDynamicTextAssetId::NewGeneratedId();
        int32 StartingPendingCount = 0;
        int32 CallbackCount = 0;
        int32 PendingCountInCallback = INDEX_NONE;
        uint8 bOwnsDirectory : 1 = false;
        uint8 bOwnsFile : 1 = false;
        uint8 bCallbackSucceeded : 1 = true;
        uint8 bProviderWasEmpty : 1 = false;
        uint8 bCallbackOnGameThread : 1 = false;
        uint8 bSubsystemValidInCallback : 1 = false;
        uint8 bInProgressInCallback : 1 = true;
    };

    /** Starts a real by-Id load; the callback captures no test or stack references. */
    void StartAsyncLoad(FAutomationTestBase& Test,
        const TSharedRef<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe>& State)
    {
        State->StartingPendingCount = State->Subsystem->GetPendingAsyncLoadCount();
        Test.TestEqual(TEXT("No loads are pending before dispatch"), State->StartingPendingCount, 0);
        Test.TestFalse(TEXT("No load is in progress before dispatch"), State->Subsystem->IsAsyncLoadInProgress());
        State->Subsystem->LoadDynamicTextAssetAsync(State->Id, nullptr, FOnDynamicTextAssetLoaded::CreateLambda(
            [State](const TScriptInterface<ISGDynamicTextAssetProvider>& Provider, bool bSuccess)
            {
                ++State->CallbackCount;
                State->bCallbackSucceeded = bSuccess;
                State->bProviderWasEmpty = Provider.GetObject() == nullptr && Provider.GetInterface() == nullptr;
                State->bCallbackOnGameThread = IsInGameThread();
                if (USGDynamicTextAssetSubsystem* subsystem = State->WeakSubsystem.Get())
                {
                    State->bSubsystemValidInCallback = true;
                    State->PendingCountInCallback = subsystem->GetPendingAsyncLoadCount();
                    State->bInProgressInCallback = subsystem->IsAsyncLoadInProgress();
                }
            }));

        // The game-thread continuation cannot run until this game-thread command yields.
        Test.TestEqual(TEXT("Completion is not synchronous"), State->CallbackCount, 0);
        Test.TestEqual(TEXT("Dispatch adds exactly one pending load"),
            State->Subsystem->GetPendingAsyncLoadCount(), State->StartingPendingCount + 1);
        Test.TestTrue(TEXT("The dispatched load is in progress"), State->Subsystem->IsAsyncLoadInProgress());
    }

    /** Polls only the async completion, with no sleeps or busy waits. */
    class FSGDTAWaitForAsyncLoad final : public IAutomationLatentCommand
    {
    public:
        FSGDTAWaitForAsyncLoad(FAutomationTestBase& InTest,
            const TSharedRef<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe>& InState,
            bool bExpectGone)
            : Test(InTest), State(InState), bExpectSubsystemGone(bExpectGone)
        {
        }

        // IAutomationLatentCommand overrides
        virtual bool Update() override
        {
            if (State->CallbackCount == 0)
            {
                if (FPlatformTime::Seconds() < Deadline)
                {
                    return false;
                }

                Test.AddError(TEXT("Timed out after 10 seconds waiting for the async failure callback"));
                // Do not remove a file the worker may still be reading. Its delegate owns State too.
                return true;
            }

            Test.TestEqual(TEXT("The failure callback fires exactly once"), State->CallbackCount, 1);
            Test.TestFalse(TEXT("The callback reports failure"), State->bCallbackSucceeded != 0);
            Test.TestTrue(TEXT("The callback returns an empty provider"), State->bProviderWasEmpty != 0);
            Test.TestTrue(TEXT("The callback runs on the game thread"), State->bCallbackOnGameThread != 0);
            if (bExpectSubsystemGone)
            {
                Test.TestFalse(TEXT("The subsystem is invalid during the callback"), State->bSubsystemValidInCallback != 0);
                Test.TestFalse(TEXT("The subsystem remains invalid after completion"), State->WeakSubsystem.IsValid());
            }
            else
            {
                Test.TestTrue(TEXT("The subsystem survives through the callback"), State->bSubsystemValidInCallback != 0);
                Test.TestEqual(TEXT("The pending count is balanced before the failure callback"),
                    State->PendingCountInCallback, State->StartingPendingCount);
                Test.TestFalse(TEXT("No load is in progress inside the failure callback"), State->bInProgressInCallback != 0);
                Test.TestEqual(TEXT("The pending count stays balanced after completion"),
                    State->Subsystem->GetPendingAsyncLoadCount(), State->StartingPendingCount);
                Test.TestFalse(TEXT("No load remains in progress after completion"), State->Subsystem->IsAsyncLoadInProgress());
                Test.TestFalse(TEXT("The failed load is not cached"), State->Subsystem->IsDynamicTextAssetCached(State->Id));
            }
            Test.TestTrue(TEXT("Remove only the owned file and empty test directory"), State->Cleanup());
            return true;
        }
        // ~IAutomationLatentCommand overrides

    private:
        FAutomationTestBase& Test;
        TSharedRef<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe> State;
        double Deadline = FPlatformTime::Seconds() + 10.0;
        uint8 bExpectSubsystemGone : 1 = false;
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSubsystemAsyncLoad_UnresolvedClass_BalancesCounter,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Subsystem.AsyncLoad.UnresolvedClassBalancesCounter",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSubsystemAsyncLoad_UnresolvedClass_BalancesCounter::RunTest(const FString& Parameters)
{
    const TSharedRef<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe> state =
        MakeShared<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe>();
    if (!state->Initialize(*this))
    {
        return false;
    }

    AddExpectedError(
        TEXT("Could not resolve proper class to spawn for file '"),
        EAutomationExpectedErrorFlags::Contains, 1, false /* IsRegex */);
    StartAsyncLoad(*this, state);
    ADD_LATENT_AUTOMATION_COMMAND(FSGDTAWaitForAsyncLoad(*this, state, false));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSubsystemAsyncLoad_SubsystemGone_DeliversFailure,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Subsystem.AsyncLoad.SubsystemGoneDeliversFailure",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSubsystemAsyncLoad_SubsystemGone_DeliversFailure::RunTest(const FString& Parameters)
{
    const TSharedRef<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe> state =
        MakeShared<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe>();
    if (!state->Initialize(*this))
    {
        return false;
    }

    AddExpectedError(
        TEXT("USGDynamicTextAssetSubsystem::LoadDynamicTextAssetAsync: Async load callback: subsystem no longer valid"),
        EAutomationExpectedErrorFlags::Contains, 1, false /* IsRegex */);
    StartAsyncLoad(*this, state);

    // Invalidate only our unrooted transient subsystem before yielding to its continuation.
    // MarkAsGarbage makes the production weak pointer fail without a global GC or timing race.
    state->Subsystem->MarkAsGarbage();
    state->Subsystem.Reset();
    TestFalse(TEXT("The test subsystem is invalid before the continuation"), state->WeakSubsystem.IsValid());

    ADD_LATENT_AUTOMATION_COMMAND(FSGDTAWaitForAsyncLoad(*this, state, true));
    return true;
}
