// Copyright Start Games, Inc. All Rights Reserved.

#include "SGDTAEditorModule.h"

#include "Browser/SSGDTABrowser.h"
#include "CoreGlobals.h"
#include "Core/SGDynamicTextAsset.h"
#include "Customization/SGDTAIdCustomization.h"
#include "Editor/SGDTADetailCustomization.h"
#include "Customization/SGDTAAssetTypeIdCustomization.h"
#include "Customization/SGDTAClassIdCustomization.h"
#include "Customization/SGDTASerializerFormatCustomization.h"
#include "Browser/SGDTABrowserCommands.h"
#include "Editor/SGDTAEditorCommands.h"
#include "Customization/SGDTARefCustomization.h"
#include "Editor/SGDTAEditorToolkit.h"
#include "Editor/SGDTAPropertyMatrixToolkit.h"
#include "Editor/SGDTAOpenInstanceRegistry.h"
#include "SGDTAScanSubsystem.h"
#include "ReferenceViewer/SSGDTAReferenceViewer.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "PropertyEditorModule.h"
#include "Widgets/Docking/SDockTab.h"
#include "Framework/Docking/TabManager.h"
#include "Commandlets/SGDTAFormatVersionCommandlet.h"
#include "Management/SGDTAProjectManifest.h"
#include "Statics/SGDTAConstants.h"
#include "Utilities/SGDTACookUtils.h"
#include "Utilities/SGDTASourceControl.h"
#include "Utilities/SGDTASCCStatusCache.h"
#include "Utilities/SGDTADefaultSCCBridge.h"
#include "Management/SGDTASCCBridge.h"
#include "Misc/ScopedSlowTask.h"
#include "Misc/DataValidation.h"
#include "Misc/MessageDialog.h"
#include "ToolMenus.h"
#include "Editor.h"
#include "SGDTAEditorLogs.h"
#include "UObject/ICookInfo.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Management/SGDTAFileManager.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Interfaces/IMainFrameModule.h"

#define LOCTEXT_NAMESPACE "FSGDynamicTextAssetsEditorModule"

/**
 * Implementation of the SGDynamicTextAssetsEditor module.
 * Handles initialization and shutdown of the dynamic text asset editor tools.
 */
class FSGDynamicTextAssetsEditorModule : public ISGDynamicTextAssetsEditorModule
{
public:
    /** Called when the module is loaded into memory. */
    virtual void StartupModule() override
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("SGDynamicTextAssetsEditor module initialized"));

        // Register the source-control bridge so the Runtime file manager can auto-checkout
        // files on write without linking the editor source-control wrapper.
        SourceControlBridge = MakeUnique<FSGDTADefaultSourceControlBridge>();
        FSGDynamicTextAssetFileManager::SOURCE_CONTROL_BRIDGE = SourceControlBridge.Get();

        // Create the SCC status cache after the bridge so both source-control seams are
        // live before any UI queries status. Its constructor registers the provider
        // state-changed and ON_FILE_CHANGED subscriptions; destroyed first in
        // ShutdownModule (reverse order of construction).
        SCCStatusCache = MakeUnique<FSGDynamicTextAssetSCCStatusCache>();

        // The open-instance registry owns the one in-memory object per file. It is torn down in
        // ShutdownModule after the shutdown save hook is unregistered.
        OpenInstanceRegistry = MakeUnique<FSGDTAOpenInstanceRegistry>();
        FSGDTAOpenInstanceRegistry::SetModuleInstance(OpenInstanceRegistry.Get());

        PropertyMatrixConsoleCommand = MakeUnique<FAutoConsoleCommand>(
            TEXT("SGDTA.PropertyMatrix"),
            TEXT("Open a DTA property matrix. Accepts project-relative or absolute file paths."),
            FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
            {
                const TArray<FString> skippedFiles = FSGDTAPropertyMatrixToolkit::OpenPropertyMatrix(Args);
                for (const FString& skippedFile : skippedFiles)
                {
                    UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
                        TEXT("FSGDTAPropertyMatrixToolkit::OpenPropertyMatrix: SkippedFile(%s)"), *skippedFile);
                }
            }));

        // Forward the registry's dirty changes to the toolkit's browser badge refresh signal.
        FSGDynamicTextAssetEditorToolkit::BindOpenInstanceRegistry();

        // Register TCommands singletons (must outlive all widget/toolkit instances)
        FSGDynamicTextAssetEditorCommands::Register();
        FSGDynamicTextAssetBrowserCommands::Register();

        // Register tab spawner
        RegisterTabSpawner();

        // Register menu extensions
        RegisterMenuExtensions();

        // Register detail customizations
        RegisterDetailCustomizations();

        // Start async DTA scan after Asset Registry finishes loading
        // This runs in background without blocking the editor
        FAssetRegistryModule& assetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
        IAssetRegistry& assetRegistry = assetRegistryModule.Get();
        
        if (assetRegistry.IsLoadingAssets())
        {
            // Asset registry still loading - wait for completion
            assetRegistry.OnFilesLoaded().AddLambda([]()
            {
                if (GEditor)
                {
                    if (USGDynamicTextAssetScanSubsystem* scanSubsystem = GEditor->GetEditorSubsystem<USGDynamicTextAssetScanSubsystem>())
                    {
                        scanSubsystem->OnFormatVersionScanComplete.AddStatic(&FSGDynamicTextAssetsEditorModule::CheckForMajorVersionUpgrade);
                        scanSubsystem->StartScan();
                        UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Started async DTA scan after Asset Registry ready"));
                    }
                }
            });
        }
        else
        {
            // Asset registry already loaded - start scan after a short delay to let editor finish initializing
            FCoreDelegates::OnPostEngineInit.AddLambda([]()
            {
                if (GEditor)
                {
                    GEditor->GetTimerManager()->SetTimerForNextTick([]()
                    {
                        if (GEditor)
                        {
                            if (USGDynamicTextAssetScanSubsystem* scanSubsystem = GEditor->GetEditorSubsystem<USGDynamicTextAssetScanSubsystem>())
                            {
                                scanSubsystem->OnFormatVersionScanComplete.AddStatic(&FSGDynamicTextAssetsEditorModule::CheckForMajorVersionUpgrade);
                                scanSubsystem->StartScan();
                                UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Started async DTA scan on editor startup"));
                            }
                        }
                    });
                }
            });
        }

        // Subscribe to cook delegate for automatic dynamic text asset cooking during packaging
        CookStartedHandle = UE::Cook::FDelegates::CookStarted.AddRaw(this, &FSGDynamicTextAssetsEditorModule::OnCookStarted);

        // Subscribe to ModifyCook delegate to ensure DTA soft references are included in cooked builds
        ModifyCookHandle = UE::Cook::FDelegates::ModifyCook.AddRaw(this, &FSGDynamicTextAssetsEditorModule::OnModifyCook);

        // Warn if cooked files are tracked by source control (runs after editor finishes initializing)
        FCoreDelegates::OnPostEngineInit.AddLambda([]()
        {
            if (GEditor)
            {
                GEditor->GetTimerManager()->SetTimerForNextTick([]()
                {
                    WarnIfCookedFilesInSourceControl();
                });
            }
        });

        // The editor module can start before MainFrame. Do not miss its only DTA shutdown hook.
        if (GIsEditor && !IsRunningCommandlet())
        {
            IMainFrameModule& mainFrameModule = FModuleManager::LoadModuleChecked<IMainFrameModule>("MainFrame");
            CanCloseEditorDelegateHandle = mainFrameModule.RegisterCanCloseEditor(
                IMainFrameModule::FMainFrameCanCloseEditor::CreateStatic(&FSGDynamicTextAssetEditorToolkit::HandleCanCloseEditor));
        }
    }

    /** Called when the module is unloaded from memory. */
    virtual void ShutdownModule() override
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("SGDynamicTextAssetsEditor module shutdown"));

        PropertyMatrixConsoleCommand.Reset();

        // Destroy the SCC status cache first (reverse order of construction) so both of
        // its subscriptions are unregistered and no late OnStatusChanged broadcast can
        // reach dying UI while the rest of the module unwinds.
        SCCStatusCache.Reset();

        // Clear the static bridge pointer BEFORE destroying the instance so a late
        // write never dereferences a stale pointer.
        FSGDynamicTextAssetFileManager::SOURCE_CONTROL_BRIDGE = nullptr;
        SourceControlBridge.Reset();

        // Unregister shutdown save dialog hook
        if (CanCloseEditorDelegateHandle.IsValid() && FModuleManager::Get().IsModuleLoaded("MainFrame"))
        {
            IMainFrameModule& mainFrameModule = FModuleManager::LoadModuleChecked<IMainFrameModule>("MainFrame");
            mainFrameModule.UnregisterCanCloseEditor(CanCloseEditorDelegateHandle);
            CanCloseEditorDelegateHandle.Reset();
        }

        // Release the registry's strong object references once the shutdown save hook can no longer run
        FSGDynamicTextAssetEditorToolkit::UnbindOpenInstanceRegistry();
        FSGDTAOpenInstanceRegistry::SetModuleInstance(nullptr);
        OpenInstanceRegistry.Reset();

        // Unsubscribe from cook delegates
        UE::Cook::FDelegates::CookStarted.Remove(CookStartedHandle);
        UE::Cook::FDelegates::ModifyCook.Remove(ModifyCookHandle);

        // Unregister TCommands singletons
        FSGDynamicTextAssetEditorCommands::Unregister();
        FSGDynamicTextAssetBrowserCommands::Unregister();

        // Unregister detail customizations
        UnregisterDetailCustomizations();

        // Unregister tab spawner
        UnregisterTabSpawner();

        // Cleanup menu extensions
        UToolMenus::UnRegisterStartupCallback(this);
        UToolMenus::UnregisterOwner(this);
    }

    /**
     * Returns whether this is a gameplay module (true) or editor-only module (false).
     * Gameplay modules are loaded in packaged builds.
     */
    virtual bool IsGameModule() const override
    {
        return false;  // Editor-only module
    }

private:

    /** Registers the browser and editor tab spawners */
    void RegisterTabSpawner()
    {
        FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
            SSGDynamicTextAssetBrowser::GetTabId(),
            FOnSpawnTab::CreateRaw(this, &FSGDynamicTextAssetsEditorModule::SpawnBrowserTab))
            .SetDisplayName(SSGDynamicTextAssetBrowser::GetTabDisplayName())
            .SetTooltipText(SSGDynamicTextAssetBrowser::GetTabTooltip())
            .SetMenuType(ETabSpawnerMenuType::Hidden)
            .SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.ContentBrowser"));

        // Register the reference viewer tab spawner
        FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
            SSGDynamicTextAssetReferenceViewer::GetTabId(),
            FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&) -> TSharedRef<SDockTab>
            {
                // Default spawner - actual tabs are created by SSGDynamicTextAssetReferenceViewer::OpenViewer
                return SNew(SDockTab).TabRole(ETabRole::NomadTab);
            }))
            .SetDisplayName(SSGDynamicTextAssetReferenceViewer::GetTabDisplayName())
            .SetTooltipText(SSGDynamicTextAssetReferenceViewer::GetTabTooltip())
            .SetMenuType(ETabSpawnerMenuType::Hidden);

        UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Registered Dynamic Text Asset Browser and Reference Viewer tab spawners"));
    }

    /** Unregisters the browser, editor, and reference viewer tab spawners */
    void UnregisterTabSpawner()
    {
        FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(SSGDynamicTextAssetBrowser::GetTabId());
        FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(SSGDynamicTextAssetReferenceViewer::GetTabId());
    }

    /** Spawns the browser tab */
    TSharedRef<SDockTab> SpawnBrowserTab(const FSpawnTabArgs& Args)
    {
        return SNew(SDockTab)
            .Clipping(EWidgetClipping::ClipToBounds)
            .TabRole(ETabRole::NomadTab)
            .ToolTipText(SSGDynamicTextAssetBrowser::GetTabTooltip())
            [
                SNew(SSGDynamicTextAssetBrowser)
            ];
    }

    /** Registers menu extensions for the Window menu */
    void RegisterMenuExtensions()
    {
        UToolMenus::RegisterStartupCallback(
            FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FSGDynamicTextAssetsEditorModule::RegisterMenus));
    }

    /** Called when menus are ready to be extended */
    void RegisterMenus()
    {
        // Owner for unregistration purposes
        FToolMenuOwnerScoped ownerScoped(this);

        // Extend the Level Editor's main menu bar
        if (UToolMenu* mainMenu = UToolMenus::Get()->ExtendMenu("MainFrame.MainMenu"))
        {
            // We want to insert our menu after the "Help" menu
            FToolMenuInsert insertPos("Help", EToolMenuInsertType::After);

            // Add the new "Start Games" pull-down menu
            FToolMenuSection& startGamesSection = mainMenu->FindOrAddSection("StartGamesSection");
            startGamesSection.AddSubMenu(
                "StartGamesMenu",
                INVTEXT("Start Games"),
                INVTEXT("Start Games specific tools and editors"),
                FNewToolMenuDelegate::CreateLambda([](UToolMenu* Menu)
                {
                    FToolMenuSection& section = Menu->AddSection("DataManagement", INVTEXT("Data Management"));
                    section.AddMenuEntry(
                        "OpenDynamicTextAssetBrowser",
                        INVTEXT("Dynamic Text Asset Browser"),
                        INVTEXT("Opens the Dynamic Text Asset Browser window"),
                        FSlateIcon(FAppStyle::GetAppStyleSetName(), "LevelEditor.Tabs.ContentBrowser"),
                        FUIAction(FExecuteAction::CreateLambda([]()
                        {
                            FGlobalTabmanager::Get()->TryInvokeTab(SSGDynamicTextAssetBrowser::GetTabId());
                        }))
                    );
                }),
                false, // bInOpenSubMenuOnClick
                FSlateIcon(),
                false // bInShouldCloseWindowAfterMenuSelection
            ).InsertPosition = insertPos; // Tell the system to place this SubMenu before "Help"
        }

        UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Registered menu extensions"));
    }

    /** Registers detail customizations for dynamic text asset classes */
    void RegisterDetailCustomizations()
    {
        FPropertyEditorModule& propertyModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");

        // Class layout customization for USGDynamicTextAsset (identity section)
        propertyModule.RegisterCustomClassLayout(
            USGDynamicTextAsset::StaticClass()->GetFName(),
            FOnGetDetailCustomizationInstance::CreateStatic(&FSGDTADetailCustomization::MakeInstance));

        // Property type customization for FSGDynamicTextAssetId (read-only ID display)
        propertyModule.RegisterCustomPropertyTypeLayout(
            TEXT("SGDynamicTextAssetId"),
            FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FSGDynamicTextAssetIdCustomization::MakeInstance));

        // Property type customization for FSGDynamicTextAssetRef (picker widget)
        propertyModule.RegisterCustomPropertyTypeLayout(
            TEXT("SGDynamicTextAssetRef"),
            FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FSGDynamicTextAssetRefCustomization::MakeInstance));

        // Property type customization for FSGDynamicTextAssetTypeId (searchable type picker)
        propertyModule.RegisterCustomPropertyTypeLayout(
            TEXT("SGDynamicTextAssetTypeId"),
            FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FSGDTAAssetTypeIdCustomization::MakeInstance));

        // Property type customization for FSGDTASerializerFormat (serializer format dropdown)
        propertyModule.RegisterCustomPropertyTypeLayout(
            TEXT("SGDTASerializerFormat"),
            FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FSGDTASerializerFormatCustomization::MakeInstance));

        // Property type customization for FSGDTAClassId (class picker with GUID controls)
        propertyModule.RegisterCustomPropertyTypeLayout(
            TEXT("SGDTAClassId"),
            FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FSGDTAClassIdCustomization::MakeInstance));

        UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Registered detail customizations"));
    }

    /** Unregisters detail customizations */
    void UnregisterDetailCustomizations()
    {
        if (FModuleManager::Get().IsModuleLoaded("PropertyEditor"))
        {
            FPropertyEditorModule& propertyModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
            propertyModule.UnregisterCustomClassLayout(USGDynamicTextAsset::StaticClass()->GetFName());
            propertyModule.UnregisterCustomPropertyTypeLayout(TEXT("SGDynamicTextAssetId"));
            propertyModule.UnregisterCustomPropertyTypeLayout(TEXT("SGDynamicTextAssetRef"));
            propertyModule.UnregisterCustomPropertyTypeLayout(TEXT("SGDynamicTextAssetTypeId"));
            propertyModule.UnregisterCustomPropertyTypeLayout(TEXT("SGDTASerializerFormat"));
            propertyModule.UnregisterCustomPropertyTypeLayout(TEXT("SGDTAClassId"));
        }
    }

    /**
     * Callback invoked when the engine's cook process starts.
     * Automatically cooks all dynamic text assets to flat ID-named binary files with manifest.
     * Skipped in multi-process cook (MPCook) workers and DLC cooks (see FSGDynamicTextAssetCookUtils::ShouldRunAutomaticCook).
     * Failures are logged at Error with every per-file reason. That fails the UE cook: the cook commandlet
     * exits non-zero when errors were logged, and packaging stops.
     */
    void OnCookStarted(UE::Cook::ICookInfo& CookInfo)
    {
        FString decisionReason;
        if (!FSGDynamicTextAssetCookUtils::ShouldRunAutomaticCook(
            CookInfo.GetProcessType(), CookInfo.GetCookType(), CookInfo.GetCookingDLC(), decisionReason))
        {
            if (CookInfo.GetCookingDLC() == UE::Cook::ECookingDLC::Yes)
            {
                UE_LOG(LogSGDynamicTextAssetsEditor, Display,
                    TEXT("FSGDynamicTextAssetsEditorModule::OnCookStarted: Automatic Dynamic Text Asset Cook skipped for DLC(%s): %s"),
                    *CookInfo.GetDLCName(), *decisionReason);
            }
            else
            {
                UE_LOG(LogSGDynamicTextAssetsEditor, Display,
                    TEXT("FSGDynamicTextAssetsEditorModule::OnCookStarted: Automatic Dynamic Text Asset Cook skipped: %s"),
                    *decisionReason);
            }
            return;
        }

        UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("=== Automatic Dynamic Text Asset Cook Started ==="));
        UE_LOG(LogSGDynamicTextAssetsEditor, Log,
            TEXT("FSGDynamicTextAssetsEditorModule::OnCookStarted: Running: %s"), *decisionReason);

        FString outputDirectory = FSGDynamicTextAssetCookUtils::GetCookedOutputRootPath();
        TArray<FString> errors;

        bool bSuccess = FSGDynamicTextAssetCookUtils::CookAllDynamicTextAssets(
            outputDirectory, FString(), errors, EDataValidationUsecase::Commandlet);

        if (bSuccess)
        {
            UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("=== Automatic Dynamic Text Asset Cook Finished Successfully ==="));
        }
        else
        {
            UE_LOG(LogSGDynamicTextAssetsEditor, Error,
                TEXT("FSGDynamicTextAssetsEditorModule::OnCookStarted: Automatic dynamic text asset cook failed, ErrorCount(%d):"), errors.Num());
            for (const FString& error : errors)
            {
                UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("  - %s"), *error);
            }
            UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("=== Automatic Dynamic Text Asset Cook Finished With Errors ==="));
        }
    }

    /**
     * Callback invoked during CollectFilesToCook to add soft-referenced packages from DTA files.
     * Scans all DTA files, deserializes them, walks properties to find TSoftObjectPtr/TSoftClassPtr
     * references, and adds those packages to the cook via FPackageCookRule.
     */
    void OnModifyCook(UE::Cook::ICookInfo& CookInfo, TArray<UE::Cook::FPackageCookRule>& InOutPackageCookRules)
    {
        TArray<FName> packageNames;
        int32 count = FSGDynamicTextAssetCookUtils::GatherSoftReferencesFromAllFiles(packageNames);

        for (const FName& packageName : packageNames)
        {
            UE::Cook::FPackageCookRule rule;
            rule.PackageName = packageName;
            rule.CookRule = UE::Cook::EPackageCookRule::AddToCook;
            rule.InstigatorName = FName(TEXT("SGDynamicTextAssets"));
            InOutPackageCookRules.Add(rule);
        }

        UE_LOG(LogSGDynamicTextAssetsEditor, Log,
            TEXT("Added %d soft-referenced packages to cook from DTA files"), count);
    }

    /**
     * Checks whether any DTA files need a major format version migration.
     * Called after the project info scan phase completes on editor startup.
     * If outdated files are found, prompts the user and runs migration.
     */
    static void CheckForMajorVersionUpgrade()
    {
        if (!GEditor)
        {
            UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("CheckForMajorVersionUpgrade:: NULL GEditor!"));
            return;
        }

        USGDynamicTextAssetScanSubsystem* scanSubsystem = GEditor->GetEditorSubsystem<USGDynamicTextAssetScanSubsystem>();
        if (!scanSubsystem)
        {
            UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("CheckForMajorVersionUpgrade:: NULL USGDynamicTextAssetScanSubsystem!"));
            return;
        }

        const FSGDTAProjectManifest& manifest = scanSubsystem->GetProjectManifest();
        const TMap<FSGDTASerializerFormat, FSGDTASerializerFormatVersionInfo>& allVersions = manifest.GetAllFormatVersions();

        // Collect serializers that need a major version upgrade
        struct FUpgradeInfo
        {
            FString SerializerName;
            FString FileExtension;
            FSGDynamicTextAssetVersion CurrentVersion;
            int32 OutdatedFileCount;
        };
        TArray<FUpgradeInfo> upgradesNeeded;

        for (const TPair<FSGDTASerializerFormat, FSGDTASerializerFormatVersionInfo>& pair : allVersions)
        {
            const FSGDTASerializerFormatVersionInfo& info = pair.Value;
            if (info.TotalFileCount > 0
                && info.CurrentSerializerVersion.Major > info.LowestFound.Major)
            {
                // Count only files whose major version is outdated
                int32 outdatedCount = 0;
                for (const TPair<FString, int32>& versionEntry : info.CountByVersion)
                {
                    FSGDynamicTextAssetVersion fileVersion = FSGDynamicTextAssetVersion::ParseFromString(versionEntry.Key);
                    if (fileVersion.Major < info.CurrentSerializerVersion.Major)
                    {
                        outdatedCount += versionEntry.Value;
                    }
                }

                if (outdatedCount > 0)
                {
                    FUpgradeInfo upgrade;
                    upgrade.SerializerName = info.SerializerName;
                    upgrade.FileExtension = info.FileExtension;
                    upgrade.CurrentVersion = info.CurrentSerializerVersion;
                    upgrade.OutdatedFileCount = outdatedCount;
                    upgradesNeeded.Add(MoveTemp(upgrade));
                }
            }
        }

        if (upgradesNeeded.IsEmpty())
        {
            return;
        }

        // Build the notification message:
        //
        // The following DTA file formats have been updated:
        // -----------
        //
        // [List the Serializer types and files to migrate to current]
        //
        // -----------
        // Migrate now?
        // This will update file structure only. Asset data is preserved.
        //
        // WARNING: This is a blocking operation.
        //
        FString message = TEXT("The following DTA file formats have been updated:"
            "\n-----------\n\n");
        for (const FUpgradeInfo& upgrade : upgradesNeeded)
        {
            message += FString::Printf(
                TEXT("%s (%s): %d %s need migration (current: %s)\n"),
                *upgrade.SerializerName,
                *upgrade.FileExtension,
                upgrade.OutdatedFileCount,
                upgrade.OutdatedFileCount == 1 ? TEXT("file") : TEXT("files"),
                *upgrade.CurrentVersion.ToString());
        }
        message += TEXT("\n-----------\n"
            "Migrate now?\n"
            "This will update file structure only. Asset data is preserved.\n\n"
            "WARNING: This is a blocking operation.");
        // End of building notification message

        UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Major format version upgrade detected. Prompting user."));

        EAppReturnType::Type userChoice = FMessageDialog::Open(
            EAppMsgType::YesNo,
            FText::FromString(message),
            INVTEXT("Migrate Dynamic Text Asset Format"));

        if (userChoice != EAppReturnType::Yes)
        {
            UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("User skipped format version migration."));
            return;
        }

        // Run migration using the commandlet's static API
        TArray<FSGFormatVersionValidationResult> validationResults;
        USGDynamicTextAssetFormatVersionCommandlet::ValidateAllFiles(validationResults);

        // Filter to major mismatches only
        TArray<const FSGFormatVersionValidationResult*> majorOnly;
        for (const FSGFormatVersionValidationResult& result : validationResults)
        {
            if (result.bIsMajorMismatch)
            {
                majorOnly.Add(&result);
            }
        }

        FScopedSlowTask slowTask(static_cast<float>(majorOnly.Num()),
            INVTEXT("Migrating DTA file format versions..."));
        slowTask.MakeDialog();

        int32 successCount = 0;
        int32 failCount = 0;

        for (const FSGFormatVersionValidationResult* validation : majorOnly)
        {
            slowTask.EnterProgressFrame(1.0f,
                FText::Format(INVTEXT("DTA Migrating: {0}"),
                    FText::FromString(FPaths::GetCleanFilename(validation->FilePath))));

            FString error;
            if (USGDynamicTextAssetFormatVersionCommandlet::MigrateSingleFile(validation->FilePath, error))
            {
                successCount++;
            }
            else
            {
                failCount++;
                UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("DTA Migration failed for %s: %s"), *validation->FilePath, *error);
            }
        }

        UE_LOG(LogSGDynamicTextAssetsEditor, Log,
            TEXT("Format version migration complete: %d succeeded, %d failed"), successCount, failCount);

        // Rescan project info cache to reflect migrated state
        scanSubsystem->StartScan(true);

        // Show completion notification
        FString resultMessage = FString::Printf(TEXT("Dynamic Text Asset format migration complete.\n%d files migrated successfully."), successCount);
        if (failCount > 0)
        {
            resultMessage += FString::Printf(TEXT("\n%d files failed - check the log for details."), failCount);
        }

        FNotificationInfo notificationInfo(FText::FromString(resultMessage));
        notificationInfo.bFireAndForget = true;
        notificationInfo.ExpireDuration = 8.0f;
        notificationInfo.bUseThrobber = false;
        notificationInfo.Image = failCount > 0
            ? FAppStyle::GetBrush(TEXT("Icons.WarningWithColor"))
            : FAppStyle::GetBrush(TEXT("Icons.SuccessWithColor"));
        FSlateNotificationManager::Get().AddNotification(notificationInfo);
    }

    /**
     * Checks if cooked binary files are tracked by source control and warns the user.
     * These are generated artifacts and should be excluded via .gitignore.
     */
    static void WarnIfCookedFilesInSourceControl()
    {
        FString cookedRoot = FSGDynamicTextAssetFileManager::GetCookedDynamicTextAssetsRootPath();

        // Check if the cooked directory exists
        if (!IFileManager::Get().DirectoryExists(*cookedRoot))
        {
            return;
        }

        // Check if source control is enabled
        if (!FSGDynamicTextAssetSourceControl::IsSourceControlEnabled())
        {
            return;
        }

        // Scan for .dta.bin files
        TArray<FString> cookedFiles;
        IFileManager::Get().FindFiles(cookedFiles, *FPaths::Combine(cookedRoot, TEXT("*") + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION), true, false);

        if (cookedFiles.IsEmpty())
        {
            return;
        }

        // Check if any cooked file is tracked by source control
        bool bFoundTrackedFile = false;
        for (const FString& filename : cookedFiles)
        {
            FString fullPath = FPaths::Combine(cookedRoot, filename);
            ESGDynamicTextAssetSourceControlStatus status = FSGDynamicTextAssetSourceControl::GetFileStatus(fullPath);

            if (status == ESGDynamicTextAssetSourceControlStatus::Added
                || status == ESGDynamicTextAssetSourceControlStatus::CheckedOut
                || status == ESGDynamicTextAssetSourceControlStatus::NotCheckedOut
                || status == ESGDynamicTextAssetSourceControlStatus::ModifiedLocally)
            {
                bFoundTrackedFile = true;
                break;
            }
        }

        if (bFoundTrackedFile)
        {
            UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
                TEXT("Cooked dynamic text asset binaries in '%s' are tracked by source control. "
                     "These are generated artifacts and should be excluded. "
                     "Add 'Content/_SGDynamicTextAssetsCooked/' to your source control's ignore file."),
                *cookedRoot);

            FNotificationInfo notificationInfo(INVTEXT("SGDynamicTextAssets: Cooked binary files are tracked by source control.\n"
                "Add 'Content/_SGDynamicTextAssetsCooked/' to your source control's ignore file."));
            notificationInfo.bFireAndForget = true;
            notificationInfo.ExpireDuration = 10.0f;
            notificationInfo.bUseThrobber = false;
            notificationInfo.Image = FAppStyle::GetBrush(TEXT("Icons.WarningWithColor"));
            FSlateNotificationManager::Get().AddNotification(notificationInfo);
        }
    }

    /** Handle for the cook started delegate subscription */
    FDelegateHandle CookStartedHandle;

    /** Handle for the ModifyCook delegate subscription (soft reference cook inclusion) */
    FDelegateHandle ModifyCookHandle;

    /** Handle for the CanCloseEditor delegate (DTA shutdown save dialog) */
    FDelegateHandle CanCloseEditorDelegateHandle;

    /** Owns the single source-control bridge instance registered on FSGDynamicTextAssetFileManager. */
    TUniquePtr<FSGDTADefaultSourceControlBridge> SourceControlBridge;

    /** Owns the single SCC status cache instance published through FSGDynamicTextAssetSCCStatusCache::Get(). */
    TUniquePtr<FSGDynamicTextAssetSCCStatusCache> SCCStatusCache;

    /** Owns the single open-instance registry published through FSGDTAOpenInstanceRegistry::Get(). */
    TUniquePtr<FSGDTAOpenInstanceRegistry> OpenInstanceRegistry;

    /** Developer console entry point for opening a property matrix from file paths. */
    TUniquePtr<FAutoConsoleCommand> PropertyMatrixConsoleCommand = nullptr;
};

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FSGDynamicTextAssetsEditorModule, SGDynamicTextAssetsEditor)
