// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Containers/StringConv.h"
#include "Core/SGDynamicTextAssetBundleData.h"
#include "Core/SGDynamicTextAssetRef.h"
#include "Engine/GameInstance.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Logging/LogMacros.h"
#include "Management/SGDTAFileManager.h"
#include "Misc/Paths.h"
#include "Serialization/Archive.h"
#include "Serialization/SGDTABinaryEncodeParams.h"
#include "Serialization/SGDTABinarySerializer.h"
#include "Serialization/SGDTAJsonSerializer.h"
#include "Subsystem/SGDynamicTextAssetSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "Tests/SGDynamicTextAssetClassResolutionTestAsset.h"
#include "UObject/GarbageCollection.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

DEFINE_LOG_CATEGORY_STATIC(LogSGDTASubsystemAsyncLoadTests, Log, All);

namespace
{
    /** Longest time that a test in this file waits for a callback. */
    constexpr float ASYNC_LOAD_TIMEOUT_SECONDS = 10.0f;

    /** Cases of the by-path test. Each one is a test of its own and can run alone. */
    const TCHAR* const RESOLVED_TYPE_CASE = TEXT("ResolvedType");
    const TCHAR* const UNRESOLVED_TYPE_CASE = TEXT("UnresolvedType");

    /**
     * Owns one file in a directory of its own, and removes both when it is destroyed.
     * The delegate of an async load retains the derived state after a timeout so cleanup cannot race file I/O.
     */
    struct FSGDTAAsyncLoadTestFile
    {
        ~FSGDTAAsyncLoadTestFile()
        {
            if (!Cleanup())
            {
                UE_LOG(LogSGDTASubsystemAsyncLoadTests, Warning,
                    TEXT("FSGDTAAsyncLoadTestFile::Cleanup: Could not remove owned test resources Directory(%s)"),
                    *Directory);
            }
        }

        /** Creates the directory in the DTA content root, the only place that a load by Id searches. */
        bool MakeContentDirectory(FAutomationTestBase& Test)
        {
            const FString rootPath = FSGDynamicTextAssetFileManager::GetDynamicTextAssetsRootPath();
            if (!Test.TestTrue(TEXT("The existing DTA content root must be available"), IFileManager::Get().DirectoryExists(*rootPath)))
            {
                return false;
            }
            return MakeOwnedDirectory(Test, rootPath);
        }

        /** Creates the directory in the automation folder, which is enough for a load by path. */
        bool MakeTransientDirectory(FAutomationTestBase& Test)
        {
            const FString parentPath = FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir());
            if (!Test.TestTrue(TEXT("The automation folder must be available"), IFileManager::Get().MakeDirectory(*parentPath, true)))
            {
                return false;
            }
            return MakeOwnedDirectory(Test, parentPath);
        }

        /** Creates only an isolated child directory of ParentDirectory. */
        bool MakeOwnedDirectory(FAutomationTestBase& Test, const FString& ParentDirectory)
        {
            IFileManager& fileManager = IFileManager::Get();
            Directory = FPaths::Combine(ParentDirectory, UniqueName);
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
            return true;
        }

        /** No registry or manifest mutation: this unique legacy name cannot resolve to a loaded class. */
        FString MakeMissingTypeName() const
        {
            return TEXT("MissingClass_") + UniqueName;
        }

        /** Returns a minimal JSON DTA of the type TypeName, with the Id and the name of this state. */
        FString MakeFileContents(const FString& TypeName) const
        {
            return FString::Printf(
                TEXT("{\"sgFileInformation\":{\"type\":\"%s\",\"version\":\"1.0.0\",\"id\":\"%s\",\"userfacingid\":\"%s\",\"fileFormatVersion\":\"2.0.0\"},\"data\":{}}"),
                *TypeName, *Id.ToString(), *UniqueName);
        }

        /** Writes a JSON DTA of the type TypeName. */
        bool WriteJsonFile(FAutomationTestBase& Test, const TCHAR* FileName, const FString& TypeName)
        {
            const FString contents = MakeFileContents(TypeName);
            FTCHARToUTF8 utf8Contents(*contents);
            TArray<uint8> fileBytes;
            fileBytes.Append(reinterpret_cast<const uint8*>(utf8Contents.Get()), utf8Contents.Length());
            return WriteOwnedFile(Test, FileName, MoveTemp(fileBytes));
        }

        /** Creates the exclusively owned file and writes FileBytes to it. */
        bool WriteOwnedFile(FAutomationTestBase& Test, const TCHAR* FileName, TArray<uint8> FileBytes)
        {
            FilePath = FPaths::Combine(Directory, FileName);
            TUniquePtr<FArchive> fileWriter(IFileManager::Get().CreateFileWriter(*FilePath, FILEWRITE_NoReplaceExisting));
            if (!Test.TestTrue(TEXT("Exclusively create the test DTA without overwriting"), fileWriter.IsValid()))
            {
                return false;
            }
            bOwnsFile = true; // Also clean up a partial write on failure.
            fileWriter->Serialize(FileBytes.GetData(), FileBytes.Num());
            const bool bClosed = fileWriter->Close();
            return Test.TestTrue(TEXT("Write and close the test DTA"), bClosed && !fileWriter->IsError());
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

        FString UniqueName = TEXT("AsyncLoad_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        FString Directory = TEXT("");
        FString FilePath = TEXT("");
        FSGDynamicTextAssetId Id = FSGDynamicTextAssetId::NewGeneratedId();
        uint8 bOwnsDirectory : 1 = false;
        uint8 bOwnsFile : 1 = false;
    };

    /** Owns the file and the transient objects of an async load, and records its callback. */
    struct FSGDTASubsystemAsyncLoadState : public FSGDTAAsyncLoadTestFile
    {
        /** Writes a readable file whose type matches no loaded class, where a load by Id finds it. */
        bool Initialize(FAutomationTestBase& Test)
        {
            if (!MakeContentDirectory(Test))
            {
                return false;
            }
            if (!WriteJsonFile(Test, TEXT("Unresolved.dta.json"), MakeMissingTypeName()))
            {
                return false;
            }
            CreateSubsystem();
            return true;
        }

        /** Writes a binary file that a load by Id finds through its header, but whose payload cannot be read. */
        bool InitializeUnreadable(FAutomationTestBase& Test)
        {
            if (!MakeContentDirectory(Test))
            {
                return false;
            }

            FSGDTABinaryEncodeParams encodeParams;
            encodeParams.Id = Id;
            encodeParams.SerializerFormat = FSGDynamicTextAssetJsonSerializer::FORMAT;
            TArray<uint8> fileBytes;
            if (!Test.TestTrue(TEXT("Encode the binary test DTA"), FSGDynamicTextAssetBinarySerializer::StringToBinary(
                MakeFileContents(MakeMissingTypeName()), encodeParams, fileBytes)))
            {
                return false;
            }

            const int32 payloadOffset = FSGDTABinaryHeader::HEADER_SIZE;
            if (!Test.TestTrue(TEXT("The binary test DTA has a payload"), fileBytes.IsValidIndex(payloadOffset)))
            {
                return false;
            }

            // Break only the payload, so that the search still finds the Id in the header
            fileBytes[payloadOffset] = static_cast<uint8>(~fileBytes[payloadOffset]);
            if (!WriteOwnedFile(Test, TEXT("Unreadable.dta.bin"), MoveTemp(fileBytes)))
            {
                return false;
            }
            CreateSubsystem();
            return true;
        }

        /** Writes a file of the type TypeName into the automation folder, for a load by path. */
        bool InitializeTransient(FAutomationTestBase& Test, const FString& TypeName)
        {
            if (!MakeTransientDirectory(Test))
            {
                return false;
            }
            if (!WriteJsonFile(Test, TEXT("ByPath.dta.json"), TypeName))
            {
                return false;
            }
            CreateSubsystem();
            return true;
        }

        /** No world, subsystem collection initialization, or live game instance is needed. */
        void CreateSubsystem()
        {
            GameInstance.Reset(NewObject<UGameInstance>(GetTransientPackage(), NAME_None, RF_Transient));
            Subsystem.Reset(NewObject<USGDynamicTextAssetSubsystem>(GameInstance.Get(), NAME_None, RF_Transient));
            WeakSubsystem = Subsystem.Get();
        }

        TStrongObjectPtr<UGameInstance> GameInstance{ nullptr };
        TStrongObjectPtr<USGDynamicTextAssetSubsystem> Subsystem{ nullptr };
        TWeakObjectPtr<USGDynamicTextAssetSubsystem> WeakSubsystem = nullptr;
        TWeakObjectPtr<UObject> LoadedObject = nullptr;
        int32 StartingPendingCount = 0;
        int32 CallbackCount = 0;
        int32 PendingCountInCallback = INDEX_NONE;
        uint8 bLoadStarted : 1 = false;
        uint8 bCallbackSucceeded : 1 = true;
        uint8 bProviderWasEmpty : 1 = false;
        uint8 bCallbackOnGameThread : 1 = false;
        uint8 bSubsystemValidInCallback : 1 = false;
        uint8 bInProgressInCallback : 1 = true;
    };

    /** Records the completion in State; the delegate captures no test or stack references. */
    FOnDynamicTextAssetLoaded MakeLoadCallback(const TSharedRef<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe>& State)
    {
        return FOnDynamicTextAssetLoaded::CreateLambda(
            [State](const TScriptInterface<ISGDynamicTextAssetProvider>& Provider, bool bSuccess)
            {
                ++State->CallbackCount;
                State->bCallbackSucceeded = bSuccess;
                State->bProviderWasEmpty = Provider.GetObject() == nullptr && Provider.GetInterface() == nullptr;
                State->LoadedObject = Provider.GetObject();
                State->bCallbackOnGameThread = IsInGameThread();
                if (USGDynamicTextAssetSubsystem* subsystem = State->WeakSubsystem.Get())
                {
                    State->bSubsystemValidInCallback = true;
                    State->PendingCountInCallback = subsystem->GetPendingAsyncLoadCount();
                    State->bInProgressInCallback = subsystem->IsAsyncLoadInProgress();
                }
            });
    }

    /** Runs Dispatch and checks that it starts exactly one load without completing it. */
    void StartLoad(FAutomationTestBase& Test,
        const TSharedRef<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe>& State,
        TFunctionRef<void(FOnDynamicTextAssetLoaded)> Dispatch)
    {
        State->bLoadStarted = true;
        State->CallbackCount = 0;
        State->StartingPendingCount = State->Subsystem->GetPendingAsyncLoadCount();
        Test.TestEqual(TEXT("No loads are pending before dispatch"), State->StartingPendingCount, 0);
        Test.TestFalse(TEXT("No load is in progress before dispatch"), State->Subsystem->IsAsyncLoadInProgress());
        Dispatch(MakeLoadCallback(State));

        // The game-thread continuation cannot run until this game-thread command yields.
        Test.TestEqual(TEXT("Completion is not synchronous"), State->CallbackCount, 0);
        Test.TestEqual(TEXT("Dispatch adds exactly one pending load"),
            State->Subsystem->GetPendingAsyncLoadCount(), State->StartingPendingCount + 1);
        Test.TestTrue(TEXT("The dispatched load is in progress"), State->Subsystem->IsAsyncLoadInProgress());
    }

    /** Starts a real by-Id load without a class. */
    void StartAsyncLoad(FAutomationTestBase& Test,
        const TSharedRef<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe>& State)
    {
        StartLoad(Test, State, [&State](FOnDynamicTextAssetLoaded OnComplete)
        {
            State->Subsystem->LoadDynamicTextAssetAsync(State->Id, nullptr, OnComplete);
        });
    }

    /** Starts a real by-path load. A null Class leaves the class to the file. */
    void StartAsyncLoadByPath(FAutomationTestBase& Test,
        const TSharedRef<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe>& State,
        UClass* Class)
    {
        StartLoad(Test, State, [&State, Class](FOnDynamicTextAssetLoaded OnComplete)
        {
            State->Subsystem->LoadDynamicTextAssetFromFileAsync(State->FilePath, Class, OnComplete);
        });
    }

    /**
     * Invalidates only our unrooted transient subsystem before yielding to its continuation.
     * MarkAsGarbage makes the production weak pointer fail without a global GC or timing race.
     */
    void InvalidateSubsystem(FAutomationTestBase& Test,
        const TSharedRef<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe>& State)
    {
        State->Subsystem->MarkAsGarbage();
        State->Subsystem.Reset();
        Test.TestFalse(TEXT("The test subsystem is invalid before the continuation"), State->WeakSubsystem.IsValid());
    }

    /** Waits for a load that must succeed, then checks what it delivered. Keeps the file for another load. */
    void QueueLoadedChecks(FAutomationTestBase& Test,
        const TSharedRef<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe>& State)
    {
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
            [State]()
            {
                if (!State->bLoadStarted)
                {
                    return true;
                }
                return State->CallbackCount > 0;
            },
            [&Test]()
            {
                Test.AddError(TEXT("Timed out after 10 seconds waiting for the async load callback"));
                return true;
            },
            ASYNC_LOAD_TIMEOUT_SECONDS));
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, State]()
        {
            if (State->CallbackCount == 0)
            {
                return true;
            }

            Test.TestEqual(TEXT("The callback fires exactly once"), State->CallbackCount, 1);
            Test.TestTrue(TEXT("The callback reports success"), State->bCallbackSucceeded != 0);
            Test.TestTrue(TEXT("The callback runs on the game thread"), State->bCallbackOnGameThread != 0);
            Test.TestEqual(TEXT("The pending count is balanced before the callback"),
                State->PendingCountInCallback, State->StartingPendingCount);
            Test.TestTrue(TEXT("The loaded DTA is cached"), State->Subsystem->IsDynamicTextAssetCached(State->Id));

            const UObject* loadedObject = State->LoadedObject.Get();
            if (Test.TestNotNull(TEXT("The callback delivers the DTA"), loadedObject))
            {
                Test.TestTrue(TEXT("The DTA has exactly the class that its file names"),
                    loadedObject->GetClass() == USGDynamicTextAssetClassResolutionTestAsset::StaticClass());
            }
            return true;
        }));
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
            // A setup that failed has already reported why, and started nothing
            if (!State->bLoadStarted)
            {
                return true;
            }

            if (State->CallbackCount == 0)
            {
                if (GetCurrentRunTime() < ASYNC_LOAD_TIMEOUT_SECONDS)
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
        uint8 bExpectSubsystemGone : 1 = false;
    };

    /** What a bundle load told its caller. It keeps no pointer, because the DTA may already be destroyed. */
    struct FSGDTABundleLoadResult
    {
        int32 CallbackCount = 0;
        uint8 bHadProvider : 1 = false;
        uint8 bSucceeded : 1 = false;
    };

    /** Records the completion in Result. It calls nothing on the provider, which may point to a destroyed DTA. */
    TFunction<void(TScriptInterface<ISGDynamicTextAssetProvider>, bool)> MakeBundleCallback(
        const TSharedRef<FSGDTABundleLoadResult, ESPMode::ThreadSafe>& Result)
    {
        return [Result](TScriptInterface<ISGDynamicTextAssetProvider> Provider, bool bSuccess)
        {
            ++Result->CallbackCount;
            Result->bHadProvider = Provider.GetObject() != nullptr;
            Result->bSucceeded = bSuccess;
        };
    }

    /**
     * Owns a game world whose subsystem caches one DTA from a file in the automation folder.
     * FSGDynamicTextAssetRef::LoadAsync finds the subsystem through a world with a game instance.
     */
    struct FSGDTABundleLoadState : public FSGDTAAsyncLoadTestFile
    {
        bool Initialize(FAutomationTestBase& Test)
        {
            UClass* testClass = USGDynamicTextAssetClassResolutionTestAsset::StaticClass();
            if (!MakeTransientDirectory(Test))
            {
                return false;
            }
            if (!WriteJsonFile(Test, TEXT("Bundle.dta.json"), testClass->GetName()))
            {
                return false;
            }
            if (!Test.TestTrue(TEXT("Create the test world"), World.CreateTestWorld(EWorldType::Game)))
            {
                World.ForwardErrorMessages(&Test);
                return false;
            }

            const UGameInstance* gameInstance = World.GetTestWorld()->GetGameInstance();
            if (!Test.TestNotNull(TEXT("The test world has a game instance"), gameInstance))
            {
                return false;
            }
            Subsystem = gameInstance->GetSubsystem<USGDynamicTextAssetSubsystem>();
            if (!Test.TestTrue(TEXT("The game instance has a DTA subsystem"), Subsystem.IsValid()))
            {
                return false;
            }

            CachedObject = Subsystem->LoadDynamicTextAssetFromFile(FilePath, testClass).GetObject();
            return Test.TestTrue(TEXT("The test DTA is cached"), CachedObject.IsValid());
        }

        /** Adds a bundle to the cached DTA. A load extracts the bundles again, so the file cannot carry a null path. */
        void AddBundle(FName BundleName, const TArray<FSoftObjectPath>& Paths)
        {
            ISGDynamicTextAssetProvider* provider = Cast<ISGDynamicTextAssetProvider>(CachedObject.Get());
            FSGDynamicTextAssetBundle& bundle = provider->GetSGDTAssetBundleData_Mutable().Bundles.AddDefaulted_GetRef();
            bundle.BundleName = BundleName;
            for (const FSoftObjectPath& path : Paths)
            {
                bundle.Entries.Emplace(path, NAME_None);
            }
        }

        FTestWorldWrapper World;
        TWeakObjectPtr<USGDynamicTextAssetSubsystem> Subsystem = nullptr;
        TWeakObjectPtr<UObject> CachedObject = nullptr;
    };

    /** Waits for the bundle callback, then checks it. The commands hold State, so its world outlives the load. */
    void QueueBundleChecks(FAutomationTestBase& Test,
        const TSharedRef<FSGDTABundleLoadState, ESPMode::ThreadSafe>& State,
        const TSharedRef<FSGDTABundleLoadResult, ESPMode::ThreadSafe>& Result,
        bool bExpectSuccess)
    {
        ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
            [Result]() { return Result->CallbackCount > 0; },
            [&Test]()
            {
                Test.AddError(TEXT("Timed out after 10 seconds waiting for the bundle callback"));
                return true;
            },
            ASYNC_LOAD_TIMEOUT_SECONDS));
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([&Test, State, Result, bExpectSuccess]()
        {
            if (Result->CallbackCount > 0)
            {
                Test.TestEqual(TEXT("The bundle callback fires exactly once"), Result->CallbackCount, 1);
                Test.TestTrue(TEXT("The callback gets a provider only while the DTA exists"),
                    (Result->bHadProvider != 0) == bExpectSuccess);
                Test.TestTrue(TEXT("The callback reports success only while the DTA exists"),
                    (Result->bSucceeded != 0) == bExpectSuccess);
            }
            Test.TestTrue(TEXT("Remove only the owned file and empty test directory"), State->Cleanup());
            return true;
        }));
    }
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

    // The search by Id and the read after it each report the broken payload once
    AddExpectedError(
        TEXT("Content hash mismatch for ID("),
        EAutomationExpectedErrorFlags::Contains, 2, false /* IsRegex */);
    AddExpectedError(
        TEXT("ReadRawFileContents: Failed to decompress binary file"),
        EAutomationExpectedErrorFlags::Contains, 1, false /* IsRegex */);
    AddExpectedError(
        TEXT("Async load failed to read FilePath("),
        EAutomationExpectedErrorFlags::Contains, 1, false /* IsRegex */);

    // A search reads every DTA file, so the broken file must not exist before the first load has finished
    const TSharedRef<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe> unreadableState =
        MakeShared<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe>();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, unreadableState]()
    {
        if (unreadableState->InitializeUnreadable(*this))
        {
            StartAsyncLoad(*this, unreadableState);
        }
        return true;
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FSGDTAWaitForAsyncLoad(*this, unreadableState, false));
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
    InvalidateSubsystem(*this, state);
    ADD_LATENT_AUTOMATION_COMMAND(FSGDTAWaitForAsyncLoad(*this, state, true));

    AddExpectedError(
        TEXT("Async load failed: Could not find file for Id("),
        EAutomationExpectedErrorFlags::Contains, 1, false /* IsRegex */);

    // No file has the Id of this state, so the search ends without a file after the subsystem is gone
    const TSharedRef<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe> unknownIdState =
        MakeShared<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe>();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, unknownIdState]()
    {
        unknownIdState->CreateSubsystem();
        StartAsyncLoad(*this, unknownIdState);
        InvalidateSubsystem(*this, unknownIdState);
        return true;
    }));
    ADD_LATENT_AUTOMATION_COMMAND(FSGDTAWaitForAsyncLoad(*this, unknownIdState, true));
    return true;
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(
    FSubsystemAsyncLoad_ByPath_ResolvesClass,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Subsystem.AsyncLoad.ByPathResolvesClass",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

void FSubsystemAsyncLoad_ByPath_ResolvesClass::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
    OutBeautifiedNames.Add(RESOLVED_TYPE_CASE);
    OutTestCommands.Add(RESOLVED_TYPE_CASE);
    OutBeautifiedNames.Add(UNRESOLVED_TYPE_CASE);
    OutTestCommands.Add(UNRESOLVED_TYPE_CASE);
}

bool FSubsystemAsyncLoad_ByPath_ResolvesClass::RunTest(const FString& Parameters)
{
    const TSharedRef<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe> state =
        MakeShared<FSGDTASubsystemAsyncLoadState, ESPMode::ThreadSafe>();

    if (Parameters == UNRESOLVED_TYPE_CASE)
    {
        if (!state->InitializeTransient(*this, state->MakeMissingTypeName()))
        {
            return false;
        }

        AddExpectedError(
            TEXT("Could not resolve proper class to spawn for file '"),
            EAutomationExpectedErrorFlags::Contains, 1, false /* IsRegex */);
        StartAsyncLoadByPath(*this, state, nullptr);
        ADD_LATENT_AUTOMATION_COMMAND(FSGDTAWaitForAsyncLoad(*this, state, false));
        return true;
    }

    UClass* testClass = USGDynamicTextAssetClassResolutionTestAsset::StaticClass();
    if (!state->InitializeTransient(*this, testClass->GetName()))
    {
        return false;
    }

    StartAsyncLoadByPath(*this, state, testClass);
    QueueLoadedChecks(*this, state);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, state]()
    {
        if (state->CallbackCount == 0)
        {
            // A late callback of the first load must not count for a second one
            state->bLoadStarted = false;
            return true;
        }

        // A cached DTA is returned before its class matters
        state->Subsystem->ClearCache();
        StartAsyncLoadByPath(*this, state, nullptr);
        return true;
    }));
    QueueLoadedChecks(*this, state);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, state]()
    {
        // After a timeout the worker may still read the file. Its delegate owns the state too.
        if (state->CallbackCount > 0)
        {
            TestTrue(TEXT("Remove only the owned file and empty test directory"), state->Cleanup());
        }
        return true;
    }));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSubsystemAsyncLoad_BundleOfRemovedDTA_DeliversFailure,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Subsystem.AsyncLoad.BundleOfRemovedDTADeliversFailure",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSubsystemAsyncLoad_BundleOfRemovedDTA_DeliversFailure::RunTest(const FString& Parameters)
{
    const TSharedRef<FSGDTABundleLoadState, ESPMode::ThreadSafe> state = MakeShared<FSGDTABundleLoadState, ESPMode::ThreadSafe>();
    if (!state->Initialize(*this))
    {
        return false;
    }

    const FName bundleName(TEXT("Visual"));
    state->AddBundle(bundleName, { FSoftObjectPath(TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial")) });

    const TSharedRef<FSGDTABundleLoadResult, ESPMode::ThreadSafe> result = MakeShared<FSGDTABundleLoadResult, ESPMode::ThreadSafe>();
    const FSGDynamicTextAssetRef reference(state->Id);
    reference.LoadAsync(state->World.GetTestWorld(), MakeBundleCallback(result), TArray<FName>{ bundleName });
    TestEqual(TEXT("The bundle load does not complete at once"), result->CallbackCount, 0);

    // The delegate of a bundle load runs at least one frame after its request, so the DTA goes away in between
    TestTrue(TEXT("The DTA leaves the cache"), state->Subsystem->RemoveFromCache(state->Id));
    CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
    TestFalse(TEXT("The DTA is destroyed before the bundle load completes"), state->CachedObject.IsValid());

    QueueBundleChecks(*this, state, result, false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FSubsystemAsyncLoad_NullOnlyBundle_CallsBack,
    "Plugins.StartGames.SGDynamicTextAssets.Runtime.Subsystem.AsyncLoad.NullOnlyBundleCallsBack",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSubsystemAsyncLoad_NullOnlyBundle_CallsBack::RunTest(const FString& Parameters)
{
    const TSharedRef<FSGDTABundleLoadState, ESPMode::ThreadSafe> state = MakeShared<FSGDTABundleLoadState, ESPMode::ThreadSafe>();
    if (!state->Initialize(*this))
    {
        return false;
    }

    const FName nullOnlyBundleName(TEXT("NullOnly"));
    const FName mixedBundleName(TEXT("Mixed"));
    state->AddBundle(nullOnlyBundleName, { FSoftObjectPath(), FSoftObjectPath() });
    state->AddBundle(mixedBundleName,
        { FSoftObjectPath(), FSoftObjectPath(TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial")) });
    const FSGDynamicTextAssetRef reference(state->Id);

    // A bundle without a path to load is complete at once
    const TSharedRef<FSGDTABundleLoadResult, ESPMode::ThreadSafe> nullOnlyResult = MakeShared<FSGDTABundleLoadResult, ESPMode::ThreadSafe>();
    reference.LoadAsync(state->World.GetTestWorld(), MakeBundleCallback(nullOnlyResult), TArray<FName>{ nullOnlyBundleName });
    TestEqual(TEXT("A null-only bundle calls back exactly once"), nullOnlyResult->CallbackCount, 1);
    TestTrue(TEXT("The callback gets the DTA of a null-only bundle"), nullOnlyResult->bHadProvider != 0);
    TestTrue(TEXT("The callback reports success for a null-only bundle"), nullOnlyResult->bSucceeded != 0);

    const TSharedRef<FSGDTABundleLoadResult, ESPMode::ThreadSafe> forAllResult = MakeShared<FSGDTABundleLoadResult, ESPMode::ThreadSafe>();
    const int32 loadedCount = state->Subsystem->LoadSGDTAssetBundleForAll(nullOnlyBundleName,
        FStreamableDelegate::CreateLambda([forAllResult]() { ++forAllResult->CallbackCount; }));
    TestEqual(TEXT("No DTA has a path to load in the null-only bundle"), loadedCount, 0);
    TestEqual(TEXT("The load for all DTAs calls back exactly once"), forAllResult->CallbackCount, 1);

    const TSharedRef<FSGDTABundleLoadResult, ESPMode::ThreadSafe> singleResult = MakeShared<FSGDTABundleLoadResult, ESPMode::ThreadSafe>();
    const bool bSingleStarted = state->Subsystem->LoadSGDTAssetBundle(state->Id, nullOnlyBundleName,
        FStreamableDelegate::CreateLambda([singleResult]() { ++singleResult->CallbackCount; }));
    TestFalse(TEXT("The load for one DTA does not start for a null-only bundle"), bSingleStarted);
    TestEqual(TEXT("A load that does not start never calls back"), singleResult->CallbackCount, 0);

    // The return value counts what each call adds, not what the array already holds
    const FSGDynamicTextAssetBundleData* bundleData = state->Subsystem->GetSGDTAssetBundleData(state->Id);
    if (TestNotNull(TEXT("The cached DTA has bundle data"), bundleData))
    {
        TArray<FSoftObjectPath> paths;
        TestTrue(TEXT("The mixed bundle adds a path"), bundleData->GetPathsForBundle(mixedBundleName, paths));
        TestEqual(TEXT("The mixed bundle adds only its valid path"), paths.Num(), 1);
        TestFalse(TEXT("The null-only bundle adds no path"), bundleData->GetPathsForBundle(nullOnlyBundleName, paths));
        TestEqual(TEXT("The null-only bundle leaves the array as it is"), paths.Num(), 1);
    }

    const TSharedRef<FSGDTABundleLoadResult, ESPMode::ThreadSafe> mixedResult = MakeShared<FSGDTABundleLoadResult, ESPMode::ThreadSafe>();
    reference.LoadAsync(state->World.GetTestWorld(), MakeBundleCallback(mixedResult), TArray<FName>{ mixedBundleName });
    TestEqual(TEXT("The mixed bundle does not complete at once"), mixedResult->CallbackCount, 0);
    QueueBundleChecks(*this, state, mixedResult, true);
    return true;
}
