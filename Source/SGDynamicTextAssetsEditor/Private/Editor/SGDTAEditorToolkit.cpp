// Copyright Start Games, Inc. All Rights Reserved.

#include "Editor/SGDTAEditorToolkit.h"

#include "Browser/SSGDTABrowser.h"
#include "SGDTAScanSubsystem.h"
#include "CoreGlobals.h"
#include "Core/ISGDynamicTextAssetProvider.h"
#include "Core/SGDynamicTextAssetTypeId.h"
#include "Core/SGDTAValidationResult.h"
#include "Editor.h"
#include "Editor/SGDTABundleRowExtension.h"
#include "Editor/SGDTAEditorCommands.h"
#include "Editor/SGDTAInstanceLoader.h"
#include "Editor/SGDTAOpenInstanceRegistry.h"
#include "Editor/SGDTAPropertyMatrixToolkit.h"
#include "Editor/SGDTAWritePipeline.h"
#include "Editor/SGDTABatchDialog.h"
#include "Editor/SSGDTASaveDialog.h"
#include "Interfaces/IMainFrameModule.h"
#include "Editor/SSGDTARawView.h"
#include "Editor/SSGDynamicTextAssetIcon.h"
#include "Browser/SSGDTASCCBadge.h"
#include "IDetailsView.h"
#include "ISourceControlModule.h"
#include "ISourceControlProvider.h"
#include "ISourceControlState.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Notifications/NotificationManager.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Management/SGDTAFileManager.h"
#include "Management/SGDynamicTextAssetFileInfo.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DataValidation.h"
#include "Misc/ITransaction.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"
#include "Misc/TransactionObjectEvent.h"
#include "Modules/ModuleManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "PropertyEditorModule.h"
#include "ReferenceViewer/SSGDTAReferenceViewer.h"
#include "RevisionControlStyle/RevisionControlStyle.h"
#include "Serialization/SGDTAJsonSerializer.h"
#include "SGDTAEditorLogs.h"
#include "SourceCodeNavigation.h"
#include "Statics/SGDynamicTextAssetStatics.h"
#include "Styling/AppStyle.h"
#include "UObject/Package.h"
#include "Utilities/SGDTASCCStatusCache.h"
#include "Utilities/SGDTAValidationBridge.h"
#include "Utilities/SGDTASourceControl.h"
#include "Utilities/SGDTAEditorStatics.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/SWindow.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SHyperlink.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

TMap<FString, TWeakPtr<FSGDynamicTextAssetEditorToolkit>> FSGDynamicTextAssetEditorToolkit::OPEN_EDITORS;
FSGDynamicTextAssetEditorToolkit::FDirtyObjectCacheFacade FSGDynamicTextAssetEditorToolkit::DIRTY_OBJECT_CACHE;
FDelegateHandle FSGDynamicTextAssetEditorToolkit::REGISTRY_CHANGED_HANDLE;
FDelegateHandle FSGDynamicTextAssetEditorToolkit::REGISTRY_RESET_HANDLE;

FOnDirtyStateChanged FSGDynamicTextAssetEditorToolkit::OnDirtyStateChanged;

namespace
{
    /**
     * Depth of registry calls the toolkit makes itself. The toolkit already broadcasts OnDirtyStateChanged
     * at its own moments, so the registry's dirty changes are not forwarded a second time inside these calls.
     */
    int32 DIRTY_FORWARD_SUPPRESSION_DEPTH = 0;
    int32 PENDING_DELETED_DIRTY_FILE_COUNT = 0;
    FDelegateHandle DELETED_DIRTY_NOTIFICATION_HANDLE;

    void QueueDeletedDirtyNotification()
    {
        ++PENDING_DELETED_DIRTY_FILE_COUNT;
        if (DELETED_DIRTY_NOTIFICATION_HANDLE.IsValid())
        {
            return;
        }

        DELETED_DIRTY_NOTIFICATION_HANDLE = FCoreDelegates::OnEndFrame.AddLambda([]()
        {
            FCoreDelegates::OnEndFrame.Remove(DELETED_DIRTY_NOTIFICATION_HANDLE);
            DELETED_DIRTY_NOTIFICATION_HANDLE.Reset();

            const int32 deletedDirtyFileCount = PENDING_DELETED_DIRTY_FILE_COUNT;
            PENDING_DELETED_DIRTY_FILE_COUNT = 0;
            if (deletedDirtyFileCount == 0)
            {
                return;
            }
            if (!FSlateApplication::IsInitialized())
            {
                return;
            }

            FNotificationInfo notificationInfo(FText::Format(
                INVTEXT("Unsaved edits were discarded for {0} deleted file(s)."),
                FText::AsNumber(deletedDirtyFileCount)));
            notificationInfo.ExpireDuration = 5.0f;
            notificationInfo.Image = FAppStyle::GetBrush(TEXT("Icons.WarningWithColor"));
            FSlateNotificationManager::Get().AddNotification(notificationInfo);
        });
    }

    /** Suppresses forwarding of registry dirty changes for the lifetime of the scope. */
    struct FScopedDirtyForwardSuppression
    {
        FScopedDirtyForwardSuppression()
        {
            ++DIRTY_FORWARD_SUPPRESSION_DEPTH;
        }

        ~FScopedDirtyForwardSuppression()
        {
            --DIRTY_FORWARD_SUPPRESSION_DEPTH;
        }

        FScopedDirtyForwardSuppression(const FScopedDirtyForwardSuppression&) = delete;
        FScopedDirtyForwardSuppression& operator=(const FScopedDirtyForwardSuppression&) = delete;
    };
}

static FString GetEditorPathKey(FString FilePath)
{
    return FSGDTAOpenInstanceRegistry::MakePathKey(FilePath);
}

static bool DoesAssetMatchOnDiskIdentity(const FString& FilePath, UObject* Asset)
{
    return FSGDTAInstanceLoader::DoesObjectMatchDiskIdentity(FilePath, Asset);
}

FSGDynamicTextAssetEditorToolkit::FSGDynamicTextAssetEditorToolkit()
{
}

FSGDynamicTextAssetEditorToolkit::~FSGDynamicTextAssetEditorToolkit()
{
    if (GEditor)
    {
        GEditor->UnregisterForUndo(this);
    }

    // Guarded: the module can tear the SCC status cache down before this toolkit is destroyed during shutdown
    if (SCCStatusChangedHandle.IsValid() && FSGDynamicTextAssetSCCStatusCache::IsAvailable())
    {
        FSGDynamicTextAssetSCCStatusCache::Get().OnStatusChanged.Remove(SCCStatusChangedHandle);
        SCCStatusChangedHandle.Reset();
    }

    Internal_UnsubscribeRegistry();

    // An empty path means a delete detached this toolkit, so it must not cache or unregister anything.
    if (!FilePath.IsEmpty())
    {
        // A toolkit given its object without an acquisition still leaves its dirty edit behind, as a
        // dirty registry entry, so it survives GC until the editor is reopened or changes are discarded.
        if (!InstanceHandle.IsValid())
        {
            if (bHasUnsavedChanges && EditedDynamicTextAssetStrong.IsValid())
            {
                if (!Internal_EnsureInstance(/*bSubscribe*/ false))
                {
                    Internal_WarnIfClosingEditDropped();
                }
            }
        }
    }

    // A dirty entry stays cached for reopen and the shutdown dialog; a clean one is removed.
    Internal_ReleaseInstance();

    if (!FilePath.IsEmpty())
    {
        TWeakPtr<FSGDynamicTextAssetEditorToolkit>* existing = OPEN_EDITORS.Find(FilePath);
        if (existing)
        {
            TSharedPtr<FSGDynamicTextAssetEditorToolkit> registeredToolkit = existing->Pin();
            if (!registeredToolkit.IsValid())
            {
                OPEN_EDITORS.Remove(FilePath);
            }
            else if (registeredToolkit.Get() == this)
            {
                OPEN_EDITORS.Remove(FilePath);
            }
        }
    }

    // Note: FSGDynamicTextAssetEditorCommands are NOT unregistered here.
    // The commands singleton is owned by the editor module (Register in StartupModule,
    // Unregister in ShutdownModule). Per-instance Unregister() would destroy the singleton
    // while other toolkit instances still reference it, since TCommands is not ref-counted.
}

FName FSGDynamicTextAssetEditorToolkit::GetToolkitFName() const
{
    return FName("SGDynamicTextAssetEditor");
}

FText FSGDynamicTextAssetEditorToolkit::GetBaseToolkitName() const
{
    return INVTEXT("Dynamic Text Asset Editor");
}

FText FSGDynamicTextAssetEditorToolkit::GetToolkitName() const
{
    return GetWindowTitle();
}

FString FSGDynamicTextAssetEditorToolkit::GetWorldCentricTabPrefix() const
{
    return TEXT("DynamicTextAsset");
}

FLinearColor FSGDynamicTextAssetEditorToolkit::GetWorldCentricTabColorScale() const
{
    return FLinearColor::White;
}

void FSGDynamicTextAssetEditorToolkit::RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
    FAssetEditorToolkit::RegisterTabSpawners(InTabManager);

    InTabManager->RegisterTabSpawner(
        SGDynamicTextAssetEditorTabs::DetailsTabId,
        FOnSpawnTab::CreateSP(this, &FSGDynamicTextAssetEditorToolkit::SpawnTab_Details))
        .SetDisplayName(INVTEXT("Details"))
        .SetGroup(USGDynamicTextAssetEditorStatics::GetPluginLocalWorkspaceMenuCategory())
    .SetCanSidebarTab(false);

    InTabManager->RegisterTabSpawner(
        SGDynamicTextAssetEditorTabs::RawViewTabId,
        FOnSpawnTab::CreateSP(this, &FSGDynamicTextAssetEditorToolkit::SpawnTab_RawView))
        .SetDisplayName(INVTEXT("Raw View"))
        .SetGroup(USGDynamicTextAssetEditorStatics::GetPluginLocalWorkspaceMenuCategory())
    .SetCanSidebarTab(true);

    // Start on the details tab
    InTabManager->SetMainTab(SGDynamicTextAssetEditorTabs::DetailsTabId);
}

void FSGDynamicTextAssetEditorToolkit::UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
    InTabManager->UnregisterTabSpawner(SGDynamicTextAssetEditorTabs::DetailsTabId);
    InTabManager->UnregisterTabSpawner(SGDynamicTextAssetEditorTabs::RawViewTabId);
    FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);
}

void FSGDynamicTextAssetEditorToolkit::PostRegenerateMenusAndToolbars()
{
    FAssetEditorToolkit::PostRegenerateMenusAndToolbars();

    // Draw the file type with question mark
    TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForFile(FilePath);
    if (!serializer.IsValid())
    {
        return;
    }
    const FText description = serializer->GetFormatDescription();

    // Compute the current source control tooltip once, at build time. PostRegenerateMenusAndToolbars
    // rebuilds this widget on every toolbar regeneration, and the source control status-cache subscription
    // triggers a regeneration whenever the file's source control status changes, so a build-time
    // tooltip stays current without any per-paint bound attribute. Empty means no hover text (a clean
    // file or source control disabled).
    FText sourceControlTooltip = FText::GetEmpty();
    if (FSGDynamicTextAssetSourceControl::IsSourceControlEnabled())
    {
        const FSourceControlStatePtr sourceControlState =
            ISourceControlModule::Get().GetProvider().GetState(FilePath, EStateCacheUsage::Use);
        if (sourceControlState.IsValid())
        {
            sourceControlTooltip = sourceControlState->GetDisplayTooltip();
        }
    }

    AddToolbarWidget(
        SNew(SHorizontalBox)

        // File type and version text.
        + SHorizontalBox::Slot()
        .AutoWidth()
        .VAlign(VAlign_Center)
        [
            SNew(SVerticalBox)

            + SVerticalBox::Slot()
            .AutoHeight()
            .Padding(0.0f, 0.0f, 0.0f, 0.0f)
            [
                SNew(SHorizontalBox)

                // "File Type:" text
                + SHorizontalBox::Slot()
                .AutoWidth()
                .VAlign(VAlign_Center)
                .Padding(0)
                [
                    SNew(STextBlock)
                    .Text(INVTEXT("File Type: "))
                    .ColorAndOpacity(FSlateColor::UseSubduedForeground())
                ]

                // File type format text
                + SHorizontalBox::Slot()
                .AutoWidth()
                .VAlign(VAlign_Center)
                .Padding(0)
                [
                  SNew(STextBlock)
                  .Text(serializer->GetFormatName())
                  .ColorAndOpacity(FSlateColor::UseForeground())
                ]

                // Help icon to signal hover will tell you what it is
                + SHorizontalBox::Slot()
                .AutoWidth()
                .VAlign(VAlign_Center)
                .Padding(5.0f, 0.0f, 0.0f, 0.0f)
                [
                    SNew(SImage)
                    .Image(FAppStyle::GetBrush("Icons.Help"))
                    .ColorAndOpacity(FSlateColor::UseSubduedForeground())
                    .ToolTipText(description)
                ]
            ]

            // Print the version below the type and help icon
            + SVerticalBox::Slot()
            .AutoHeight()
            .HAlign(HAlign_Right)
            .Padding(0.0f, 0.0f, 0.0f, 0.0f)
            [
                SNew(STextBlock)
                .Font(FCoreStyle::GetDefaultFontStyle("Italic", 8))
                .ColorAndOpacity(FSlateColor::UseSubduedForeground())
                .Text(FText::Format(INVTEXT("Version: {0}"), serializer->GetFileFormatVersion().ToText()))
                .ToolTipText(INVTEXT("The latest file format version that this file type is at.\nThis may be different from this specific DTA's file format version."))
            ]
        ]

        // Source control status icon, placed after the file type information. Standalone (no file-type
        // icon): the badge renders the provider status icon and self-collapses for a clean or untracked
        // file. The build-time tooltip reads out the current status on hover.
        + SHorizontalBox::Slot()
        .AutoWidth()
        .VAlign(VAlign_Center)
        .Padding(5.0f, 0.0f)
        [
            SNew(SSGDynamicTextAssetSCCBadge)
            .FilePath(FilePath)
            .ToolTipText(sourceControlTooltip)
        ]
    );

    // GenerateToolbar() already ran before PostRegenerateMenusAndToolbars() was called,
    // so we must regenerate now that the widget has been added to ToolbarWidgets.
    GenerateToolbar();
}

void FSGDynamicTextAssetEditorToolkit::NotifyPostChange(const FPropertyChangedEvent& InPropertyChangedEvent,
    FProperty* InPropertyThatChanged)
{
    FNotifyHook::NotifyPostChange(InPropertyChangedEvent, InPropertyThatChanged);
    MarkDirty();
}

bool FSGDynamicTextAssetEditorToolkit::MatchesContext(const FTransactionContext& InContext,
    const TArray<TPair<UObject*, FTransactionObjectEvent>>& TransactionObjectContexts) const
{
    PendingUndoRedoOperationId.Invalidate();
    if (!IsValid(EditedDynamicTextAsset))
    {
        return false;
    }

    for (const TPair<UObject*, FTransactionObjectEvent>& transactionObjectContext : TransactionObjectContexts)
    {
        UObject* transactionObject = transactionObjectContext.Key;
        if (!IsValid(transactionObject))
        {
            continue;
        }

        for (UObject* changedObject = transactionObject; changedObject; changedObject = changedObject->GetOuter())
        {
            if (changedObject == EditedDynamicTextAsset)
            {
                PendingUndoRedoOperationId = InContext.OperationId;
                return true;
            }
        }
    }

    return false;
}

void FSGDynamicTextAssetEditorToolkit::PostUndo(bool bSuccess)
{
    if (bSuccess)
    {
        MarkDirty(&PendingUndoRedoOperationId);
    }
    PendingUndoRedoOperationId.Invalidate();
}

void FSGDynamicTextAssetEditorToolkit::PostRedo(bool bSuccess)
{
    if (bSuccess)
    {
        MarkDirty(&PendingUndoRedoOperationId);
    }
    PendingUndoRedoOperationId.Invalidate();
}

bool FSGDynamicTextAssetEditorToolkit::DiscardEditorStateForPath(const FString& PathKey, bool bLogWarning)
{
    TSharedPtr<FSGDynamicTextAssetEditorToolkit> toolkit = OPEN_EDITORS.FindRef(PathKey).Pin();

    // Drop the shared entry, held or not. The toolkit announces the change itself.
    bool bDiscardedState = false;
    if (FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        FScopedDirtyForwardSuppression suppression;
        bDiscardedState = FSGDTAOpenInstanceRegistry::Get().NotifyDeleted(PathKey);
    }
    OPEN_EDITORS.Remove(PathKey);

    if (toolkit.IsValid())
    {
        // CloseWindow can defer destruction. Detach first so teardown cannot re-cache this state
        // or unregister a replacement asset that later occupies the same path.
        toolkit->Internal_ReleaseInstance();
        toolkit->bHasUnsavedChanges = false;
        toolkit->FilePath.Reset();
        toolkit->CloseWindow(EAssetEditorCloseReason::AssetUnloadingOrInvalid);
        bDiscardedState = true;
    }

    if (bDiscardedState && bLogWarning)
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
            TEXT("FSGDynamicTextAssetEditorToolkit::DiscardEditorStateForPath: Discarded stale state FilePath(%s)"),
            *PathKey);
    }

    return bDiscardedState;
}

bool FSGDynamicTextAssetEditorToolkit::TryAdoptCachedDirtyEdit()
{
    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        return false;
    }

    FSGDTAOpenInstanceRegistry& registry = FSGDTAOpenInstanceRegistry::Get();
    const TSharedPtr<FSGDTAOpenInstance> cachedInstance = registry.FindInstance(FilePath);
    if (!cachedInstance.IsValid())
    {
        return false;
    }

    if (!cachedInstance->IsDirty())
    {
        return false;
    }

    if (!DoesAssetMatchOnDiskIdentity(FilePath, cachedInstance->GetEditedObject()))
    {
        if (DiscardEditorStateForPath(FilePath, true))
        {
            OnDirtyStateChanged.Broadcast();
        }
        return false;
    }

    // Acquiring keeps the same object, so its transaction buffer and edits carry over.
    TSharedPtr<FSGDTAOpenInstanceHandle> handle = nullptr;
    {
        FScopedDirtyForwardSuppression suppression;
        FText reason;
        handle = registry.Acquire(FilePath, reason);
    }

    if (!handle.IsValid())
    {
        return false;
    }

    Internal_BindInstance(handle, /*bSubscribe*/ true);
    bHasUnsavedChanges = true;
    return true;
}

void FSGDynamicTextAssetEditorToolkit::InitEditor(EToolkitMode::Type Mode,
    const TSharedPtr<IToolkitHost>& InitToolkitHost,
    USGDynamicTextAssetEditorProxy* Proxy)
{
    check(Proxy);
    FilePath = GetEditorPathKey(Proxy->FilePath);
    AssetTypeId = Proxy->AssetTypeId;

    // Create the details view
    FPropertyEditorModule& propertyModule =
        FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");

    FDetailsViewArgs detailsViewArgs;
    detailsViewArgs.bAllowSearch       = true;
    detailsViewArgs.bShowOptions       = true;
    detailsViewArgs.bHideSelectionTip  = true;
    detailsViewArgs.bUpdatesFromSelection = false;
    // The engine's Property Matrix button would open the engine's own matrix window on this
    // transient object, bypassing DTA dirty tracking and saving.
    detailsViewArgs.bShowPropertyMatrixButton = false;
    detailsViewArgs.NotifyHook         = this;

    DetailsView = propertyModule.CreateDetailView(detailsViewArgs);

    // Set extension handler for asset bundle icons on soft reference properties
    DetailsView->SetExtensionHandler(MakeShared<FSGDynamicTextAssetPropertyExtensionHandler>());

    // Wire property-change callback
    DetailsView->OnFinishedChangingProperties().AddSP(
        this, &FSGDynamicTextAssetEditorToolkit::OnPropertyChanged);

    // Reuse cached edits only when the file at this path still has the same asset identity.
    if (TryAdoptCachedDirtyEdit())
    {
        if (DetailsView.IsValid())
        {
            DetailsView->SetObject(EditedDynamicTextAsset);
        }
    }
    else
    {
        // Load data from disk, need to do this first to avoid dependent UI not having any data loaded
        LoadFromFile();
    }

    // Build the default layout: Details area and RawView Stacked
    // Don't forget to increment the version number if its layout is changed due to editor caching!
    const TSharedRef<FTabManager::FLayout> defaultLayout =
        FTabManager::NewLayout("SGDynamicTextAssetEditor_v2")
        ->AddArea
        (
            FTabManager::NewPrimaryArea()
            ->SetOrientation(Orient_Vertical)
            ->Split
            (
                FTabManager::NewStack()
                ->SetSizeCoefficient(1.0f)
                ->AddTab(SGDynamicTextAssetEditorTabs::DetailsTabId, ETabState::OpenedTab)
                ->AddTab(SGDynamicTextAssetEditorTabs::RawViewTabId, ETabState::OpenedTab)
                ->SetForegroundTab(SGDynamicTextAssetEditorTabs::DetailsTabId)
            )
        );

    // Initialise via toolkit framework (creates window, toolbar, tab manager)
    FAssetEditorToolkit::InitAssetEditor(
        Mode,
        InitToolkitHost,
        FName("SGDynamicTextAssetEditorApp"),
        defaultLayout,
        /*bCreateDefaultStandaloneMenu*/ true,
        /*bCreateDefaultToolbar*/        true,
        Proxy
    );

    // Focus SGDynamicTextAssetEditorTabs::DetailsTabId but keep the tab ordering of [Details] | [Raw View]
    TabManager->TryInvokeTab(SGDynamicTextAssetEditorTabs::DetailsTabId);

    // Register for undo after toolkit is initialized
    if (GEditor)
    {
        GEditor->RegisterForUndo(this);
    }

    // Extend the standard toolbar with our custom buttons
    ExtendToolbar();

    // Add the parent class hyperlink
    ConstructParentClassHyperlink();

    RegenerateMenusAndToolbars();

    UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Opened dynamic text asset editor for: %s"), *FilePath);
}

void FSGDynamicTextAssetEditorToolkit::ExtendToolbar()
{
    // Safety net: no-op if already registered by the module's StartupModule().
    FSGDynamicTextAssetEditorCommands::Register();

    const TSharedRef<FUICommandList> commands = GetToolkitCommands();

    commands->MapAction(
        FSGDynamicTextAssetEditorCommands::Get().ShowInExplorer,
        FExecuteAction::CreateLambda([this]()
        {
            if (!FilePath.IsEmpty())
            {
                FPlatformProcess::ExploreFolder(*FilePath);
            }
        }));


    commands->MapAction(
        FSGDynamicTextAssetEditorCommands::Get().OpenReferenceViewer,
        FExecuteAction::CreateLambda([this]()
        {
            if (ISGDynamicTextAssetProvider* provider = Cast<ISGDynamicTextAssetProvider>(EditedDynamicTextAsset))
            {
                SSGDynamicTextAssetReferenceViewer::OpenViewer(
                    provider->GetDynamicTextAssetId(),
                    provider->GetUserFacingId());
            }
        }));

    commands->MapAction(
        FSGDynamicTextAssetEditorCommands::Get().SourceControlCheckOut,
        FExecuteAction::CreateSP(this, &FSGDynamicTextAssetEditorToolkit::Internal_CheckOutFile),
        FCanExecuteAction::CreateSP(this, &FSGDynamicTextAssetEditorToolkit::CanCheckOutFile));

    commands->MapAction(
        FSGDynamicTextAssetEditorCommands::Get().SourceControlMarkForAdd,
        FExecuteAction::CreateSP(this, &FSGDynamicTextAssetEditorToolkit::Internal_MarkForAddFile),
        FCanExecuteAction::CreateSP(this, &FSGDynamicTextAssetEditorToolkit::CanMarkForAddFile));

    commands->MapAction(
        FSGDynamicTextAssetEditorCommands::Get().SourceControlRevert,
        FExecuteAction::CreateSP(this, &FSGDynamicTextAssetEditorToolkit::Internal_RevertFile),
        FCanExecuteAction::CreateSP(this, &FSGDynamicTextAssetEditorToolkit::CanRevertFile));

    // Subscribe to the shared SCC status cache so Check Out enables/disables live as the cache changes,
    // without the toolbar being reopened. AddSP binds weakly; the handle is removed in the destructor.
    if (FSGDynamicTextAssetSCCStatusCache::IsAvailable())
    {
        SCCStatusChangedHandle = FSGDynamicTextAssetSCCStatusCache::Get().OnStatusChanged.AddSP(
            this, &FSGDynamicTextAssetEditorToolkit::HandleSCCStatusChanged);
    }

    TSharedPtr<FExtender> toolbarExtender = MakeShared<FExtender>();
    toolbarExtender->AddToolBarExtension(
        "Asset",
        EExtensionHook::After,
        commands,
        FToolBarExtensionDelegate::CreateSP(this, &FSGDynamicTextAssetEditorToolkit::FillToolbar));

    AddToolbarExtender(toolbarExtender);
}

void FSGDynamicTextAssetEditorToolkit::FillToolbar(FToolBarBuilder& ToolbarBuilder)
{
    ToolbarBuilder.BeginSection("DynamicTextAsset");
    {
        ToolbarBuilder.AddToolBarButton(FSGDynamicTextAssetEditorCommands::Get().ShowInExplorer,
            NAME_None, TAttribute<FText>(), TAttribute<FText>(),
            FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.FolderOpen"));

        ToolbarBuilder.AddToolBarButton(FSGDynamicTextAssetEditorCommands::Get().OpenReferenceViewer,
            NAME_None, TAttribute<FText>(), TAttribute<FText>(),
            FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Search"));
    }
    ToolbarBuilder.EndSection();

    // Source control affordances. The whole section is skipped (not merely disabled) when source
    // control is off, mirroring how the browser omits its source-control submenu entirely.
    if (FSGDynamicTextAssetSourceControl::IsSourceControlEnabled())
    {
        ToolbarBuilder.BeginSection("RevisionControl");
        {
            // Check Out is a checkout / lock-model action. It is omitted (not merely disabled) on
            // modify-in-place providers such as Git, where there is nothing to check out; Perforce
            // and Subversion still show it. Revert stays for every provider.
            if (FSGDynamicTextAssetSourceControl::ProviderUsesCheckout())
            {
                ToolbarBuilder.AddToolBarButton(FSGDynamicTextAssetEditorCommands::Get().SourceControlCheckOut,
                    NAME_None, TAttribute<FText>(), TAttribute<FText>(),
                    FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.Actions.CheckOut"));
            }

            // Mark For Add is emitted unconditionally: staging / adding an untracked file applies to
            // every provider, including modify-in-place providers such as Git where Check Out is omitted.
            // Its enablement (CanMarkForAddFile) gates on the file being NotInSourceControl.
            ToolbarBuilder.AddToolBarButton(FSGDynamicTextAssetEditorCommands::Get().SourceControlMarkForAdd,
                NAME_None, TAttribute<FText>(), TAttribute<FText>(),
                FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.Actions.Add"));

            ToolbarBuilder.AddToolBarButton(FSGDynamicTextAssetEditorCommands::Get().SourceControlRevert,
                NAME_None, TAttribute<FText>(), TAttribute<FText>(),
                FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.Actions.Revert"));
        }
        ToolbarBuilder.EndSection();
    }
}

void FSGDynamicTextAssetEditorToolkit::Internal_CheckOutFile()
{
    if (FilePath.IsEmpty())
    {
        return;
    }

    // CheckOutFile runs the provider operation synchronously, so we can act on the real result here.
    const bool bSucceeded = FSGDynamicTextAssetSourceControl::CheckOutFile(FilePath);

    // Invalidate the cached status so the next CanExecute evaluation reflects the new state. The cache
    // broadcast from this invalidation also refreshes the toolbar, disabling Check Out once checked out.
    if (FSGDynamicTextAssetSCCStatusCache::IsAvailable())
    {
        FSGDynamicTextAssetSCCStatusCache::Get().InvalidateCachePath(FilePath);
    }

    FNotificationInfo notification(bSucceeded
        ? INVTEXT("Checked out file from source control.")
        : INVTEXT("Failed to check out file from source control. Check the log for details."));
    notification.ExpireDuration = 4.0f;
    notification.Image = bSucceeded
        ? FAppStyle::GetBrush("Icons.SuccessWithColor")
        : FAppStyle::GetBrush("Icons.ErrorWithColor");
    FSlateNotificationManager::Get().AddNotification(notification);

    if (bSucceeded)
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Checked out file from source control: %s"), *FilePath);
    }
    else
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning, TEXT("Failed to check out file from source control: %s"), *FilePath);
    }
}

bool FSGDynamicTextAssetEditorToolkit::CanCheckOutFile() const
{
    // Read the live cache each evaluation so enablement tracks the file's current status.
    if (!FSGDynamicTextAssetSourceControl::IsSourceControlEnabled())
    {
        return false;
    }

    if (!FSGDynamicTextAssetSCCStatusCache::IsAvailable())
    {
        return false;
    }

    return FSGDynamicTextAssetSCCStatusCache::Get().GetCachedStatus(FilePath)
        == ESGDynamicTextAssetSourceControlStatus::NotCheckedOut;
}

void FSGDynamicTextAssetEditorToolkit::Internal_MarkForAddFile()
{
    if (FilePath.IsEmpty())
    {
        return;
    }

    // MarkForAdd runs the provider operation synchronously, so we can act on the real result here.
    const bool bSucceeded = FSGDynamicTextAssetSourceControl::MarkForAdd(FilePath);

    // Invalidate the cached status so the next CanExecute evaluation reflects the new state. The cache
    // broadcast from this invalidation also refreshes the toolbar, disabling Mark For Add once added.
    if (FSGDynamicTextAssetSCCStatusCache::IsAvailable())
    {
        FSGDynamicTextAssetSCCStatusCache::Get().InvalidateCachePath(FilePath);
    }

    FNotificationInfo notification(bSucceeded
        ? INVTEXT("Marked file for add in source control.")
        : INVTEXT("Failed to mark file for add in source control. Check the log for details."));
    notification.ExpireDuration = 4.0f;
    notification.Image = bSucceeded
        ? FAppStyle::GetBrush("Icons.SuccessWithColor")
        : FAppStyle::GetBrush("Icons.ErrorWithColor");
    FSlateNotificationManager::Get().AddNotification(notification);

    if (bSucceeded)
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Marked file for add in source control: %s"), *FilePath);
    }
    else
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning, TEXT("Failed to mark file for add in source control: %s"), *FilePath);
    }
}

bool FSGDynamicTextAssetEditorToolkit::CanMarkForAddFile() const
{
    // Read the live cache each evaluation so enablement tracks the file's current status. Untracked-only:
    // Mark For Add lights up only for a NotInSourceControl file, matching the browser Mark For Add enable
    // condition so the two surfaces stay consistent.
    if (!FSGDynamicTextAssetSourceControl::IsSourceControlEnabled())
    {
        return false;
    }

    if (!FSGDynamicTextAssetSCCStatusCache::IsAvailable())
    {
        return false;
    }

    return FSGDynamicTextAssetSCCStatusCache::Get().GetCachedStatus(FilePath)
        == ESGDynamicTextAssetSourceControlStatus::NotInSourceControl;
}

void FSGDynamicTextAssetEditorToolkit::Internal_RevertFile()
{
    if (FilePath.IsEmpty())
    {
        return;
    }

    // Confirmation dialog naming the file; bail if the user declines. Copy is kept consistent with the
    // browser Revert confirmation so the two surfaces do not drift.
    const FText confirmMessage = FText::Format(
        INVTEXT("Revert {0}? This discards all local changes and cannot be undone."),
        FText::FromString(FPaths::GetCleanFilename(FilePath)));
    const EAppReturnType::Type choice = FMessageDialog::Open(EAppMsgType::YesNo,
        confirmMessage, INVTEXT("Revert File"));
    if (choice != EAppReturnType::Yes)
    {
        return;
    }

    // RevertFile runs the provider operation synchronously, so we can act on the real result here.
    const bool bSucceeded = FSGDynamicTextAssetSourceControl::RevertFile(FilePath);

    if (bSucceeded)
    {
        // This toolkit is the open editor for the file, so reload it directly rather than routing through
        // the static NotifyFileReverted (which only exists to find an open editor from an out-of-editor
        // caller). ReloadFromDisk re-reads disk, rebinds the Details view, refreshes the raw view, and
        // clears the dirty flag with no save prompt.
        ReloadFromDisk();

        // Invalidate the cached status so the next CanExecute evaluation reflects the reverted state. The
        // cache broadcast from this invalidation also refreshes the toolbar, disabling Revert once reverted.
        if (FSGDynamicTextAssetSCCStatusCache::IsAvailable())
        {
            FSGDynamicTextAssetSCCStatusCache::Get().InvalidateCachePath(FilePath);
        }
    }

    FNotificationInfo notification(bSucceeded
        ? INVTEXT("Reverted file to the depot version.")
        : INVTEXT("Failed to revert file. Check the log for details."));
    notification.ExpireDuration = 4.0f;
    notification.Image = bSucceeded
        ? FAppStyle::GetBrush("Icons.SuccessWithColor")
        : FAppStyle::GetBrush("Icons.ErrorWithColor");
    FSlateNotificationManager::Get().AddNotification(notification);

    if (bSucceeded)
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Reverted file to the depot version: %s"), *FilePath);
    }
    else
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning, TEXT("Failed to revert file: %s"), *FilePath);
    }
}

bool FSGDynamicTextAssetEditorToolkit::CanRevertFile() const
{
    // Read the live cache each evaluation so enablement tracks the file's current status. The Revert set is
    // {Added, ModifiedLocally}: the file must have actual local changes to revert. A clean checkout now maps
    // to CheckedOut (see GetFileStatus) and is deliberately excluded so Revert does not light up with nothing
    // to discard; a genuinely modified checked-out file maps to ModifiedLocally and still enables.
    // MarkedForDelete is omitted here because a single open-file editor never reaches that state.
    if (!FSGDynamicTextAssetSourceControl::IsSourceControlEnabled())
    {
        return false;
    }

    if (!FSGDynamicTextAssetSCCStatusCache::IsAvailable())
    {
        return false;
    }

    const ESGDynamicTextAssetSourceControlStatus status =
        FSGDynamicTextAssetSCCStatusCache::Get().GetCachedStatus(FilePath);

    if (status == ESGDynamicTextAssetSourceControlStatus::Added)
    {
        return true;
    }

    return status == ESGDynamicTextAssetSourceControlStatus::ModifiedLocally;
}

void FSGDynamicTextAssetEditorToolkit::HandleSCCStatusChanged()
{
    // Regenerate the toolbar so Check Out, Mark For Add, and Revert re-evaluate their CanExecute predicates against the fresh cache.
    RegenerateMenusAndToolbars();
}

void FSGDynamicTextAssetEditorToolkit::ConstructParentClassHyperlink()
{
    SetMenuOverlay(SNew(SBox)
        .VAlign(VAlign_Center)
        .Padding(FMargin(10.0f, 0.0f, 10.0f, 0.0f))
        [
            SNew(SHorizontalBox)

            // Class Label
            + SHorizontalBox::Slot()
            .AutoWidth()
            .VAlign(VAlign_Center)
            .Padding(0.0f, 0.0f, 4.0f, 0.0f)
            [
                SNew(STextBlock)
                .Text(INVTEXT("Class:"))
                .ColorAndOpacity(FSlateColor::UseSubduedForeground())
            ]

            // Hyperlink to C++ class
            + SHorizontalBox::Slot()
            .AutoWidth()
            .VAlign(VAlign_Center)
            [
                SNew(SHyperlink)
                .Text(GetClassDisplayText())
                .ToolTipText(INVTEXT("Open Dynamic Text Asset class in C++ source"))
                .OnNavigate(this, &FSGDynamicTextAssetEditorToolkit::OnClassLinkClicked)
            ]
        ]);
}

bool FSGDynamicTextAssetEditorToolkit::LoadFromFile()
{
    // A toolkit given its object directly joins the registry first, so a reload keeps that object.
    if (!InstanceHandle.IsValid())
    {
        if (EditedDynamicTextAsset)
        {
            Internal_EnsureInstance(/*bSubscribe*/ true);
        }
    }

    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
            TEXT("FSGDynamicTextAssetEditorToolkit::LoadFromFile: The open instance registry is unavailable, FilePath(%s)"), *FilePath);
        return false;
    }

    FSGDTAOpenInstanceRegistry& registry = FSGDTAOpenInstanceRegistry::Get();
    ESGDTAInstanceLoadFailure failure = ESGDTAInstanceLoadFailure::None;
    FString className;
    bool bSucceeded = false;
    bool bAcquiredDirtyEntry = false;

    if (InstanceHandle.IsValid())
    {
        // Reload the held entry. The registry keeps the live object when the file still holds the same
        // asset, and preserves the edits when the reload fails.
        bApplyingOwnReload = true;
        {
            FScopedDirtyForwardSuppression suppression;
            bSucceeded = registry.NotifyReverted(FilePath, failure, className);
        }
        bApplyingOwnReload = false;
    }
    else
    {
        TSharedPtr<FSGDTAOpenInstanceHandle> handle = nullptr;
        {
            FScopedDirtyForwardSuppression suppression;
            FText reason;
            handle = registry.Acquire(FilePath, reason, failure, className);
        }

        if (handle.IsValid())
        {
            Internal_BindInstance(handle, /*bSubscribe*/ true);
            const TSharedPtr<FSGDTAOpenInstance> instance = handle->GetInstance();
            bAcquiredDirtyEntry = instance.IsValid() && instance->IsDirty();
            bSucceeded = true;
        }
    }

    if (failure == ESGDTAInstanceLoadFailure::AbstractClass)
    {
        FNotificationInfo notification(FText::Format(
            INVTEXT("Cannot open this file: it references the abstract class '{0}', which cannot be instantiated."),
            FText::FromString(className)));
        notification.ExpireDuration = 6.0f;
        notification.Image = FAppStyle::GetBrush("Icons.ErrorWithColor");
        FSlateNotificationManager::Get().AddNotification(notification);
    }

    if (!bSucceeded)
    {
        return false;
    }

    // Commit the view only after success. A failed revert must keep the previous edits.
    Internal_SyncObjectFromInstance();

    if (DetailsView.IsValid())
    {
        DetailsView->SetObject(EditedDynamicTextAsset);
    }

    // Another window on this file can hold unsaved edits; joining it keeps them rather than discarding them.
    if (bAcquiredDirtyEntry)
    {
        bHasUnsavedChanges = true;
        RegenerateMenusAndToolbars();
        OnDirtyStateChanged.Broadcast();
        return true;
    }

    MarkClean();
    return true;
}

/** Checkout can clear the read-only attribute before the user needs to decide. */
static bool CheckOutForInteractiveSave(const FString& FilePath)
{
    FString otherUser;
    if (!FSGDynamicTextAssetWritePipeline::RunSourceControlPreflight(FilePath, otherUser))
    {
        FMessageDialog::Open(EAppMsgType::Ok,
            FText::Format(INVTEXT("Cannot save because the file is checked out by {0}."), FText::FromString(otherUser)),
            INVTEXT("Source Control"));
        return false;
    }

    if (!FSGDynamicTextAssetSourceControl::CheckOutFile(FilePath))
    {
        FText checkoutReason = INVTEXT("Source control could not check out the file.");
        if (!FSGDynamicTextAssetWritePipeline::RunSourceControlPreflight(FilePath, otherUser))
        {
            checkoutReason = FText::Format(
                INVTEXT("The file is checked out by {0}."),
                FText::FromString(otherUser));
        }
        FMessageDialog::Open(EAppMsgType::Ok,
            FText::Format(
                INVTEXT("Cannot save {0}: {1}"),
                FText::FromString(FilePath),
                checkoutReason),
            INVTEXT("Source Control"));
        return false;
    }

    if (FSGDynamicTextAssetWritePipeline::QueryWritePermission(FilePath) == ESGDTAWritePermission::ReadOnlyOnDisk)
    {
        TArray<FString> readOnlyFiles;
        readOnlyFiles.Add(FilePath);
        TArray<FString> makeWritablePaths;
        const ESGDTAReadOnlyChoice choice =
            FSGDTABatchDialog::ShowReadOnlyFiles(readOnlyFiles, makeWritablePaths);
        if (choice != ESGDTAReadOnlyChoice::MakeWritable)
        {
            return false;
        }

        if (!makeWritablePaths.Contains(FilePath))
        {
            return false;
        }

        IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
        if (!platformFile.SetReadOnly(*FilePath, false))
        {
            FMessageDialog::Open(EAppMsgType::Ok,
                FText::Format(INVTEXT("Could not make {0} writable."), FText::FromString(FilePath)),
                INVTEXT("Save Failed"));
            return false;
        }
    }

    return true;
}

/** Writes a live or cached provider without changing ownership or dirty state on failure. */
static bool WriteEditedAsset(const FString& FilePath, UObject* EditedDynamicTextAsset,
    FSGDynamicTextAssetVersion& LoadedFileFormatVersion, bool bSkipValidation, bool bPromptForReadOnly)
{
    FSGDTAWritePolicy policy;
    policy.bSkipValidation = bSkipValidation;

    const FSGDTAPreparedWrite prepared = FSGDynamicTextAssetWritePipeline::Prepare(
        FilePath, EditedDynamicTextAsset, LoadedFileFormatVersion, policy, EDataValidationUsecase::Save);

    if (prepared.Outcome == ESGDTAPrepareOutcome::SkippedValidationError)
    {
        FString errorMessage = TEXT("Validation failed with the following issues:\n\n");
        errorMessage += prepared.Validation.ToFormattedString();
        errorMessage += TEXT("\nPlease fix the error(s) before saving.");

        FMessageDialog::Open(EAppMsgType::Ok,
            FText::FromString(errorMessage),
            INVTEXT("Validation Failed"));

        return false;
    }

    if (!prepared.IsReady())
    {
        return false;
    }

    // Show warnings to the user and let them decide whether to proceed
    if (prepared.HasWarnings())
    {
        FString warningMessage = TEXT("Validation produced the following warnings:\n\n");
        warningMessage += prepared.Validation.ToFormattedString();
        warningMessage += TEXT("\nDo you want to save anyway?");

        EAppReturnType::Type userChoice = FMessageDialog::Open(EAppMsgType::YesNo,
            FText::FromString(warningMessage),
            INVTEXT("Validation Warnings"));

        if (userChoice != EAppReturnType::Yes)
        {
            return false;
        }
    }

    // Only a read-only prompt needs checkout before Commit. Other saves keep the file manager's best-effort checkout.
    const bool bCanPromptForReadOnly = bPromptForReadOnly && !FApp::IsUnattended();
    if (bCanPromptForReadOnly && prepared.WritePermission == ESGDTAWritePermission::ReadOnlyOnDisk)
    {
        if (!CheckOutForInteractiveSave(FilePath))
        {
            return false;
        }
        policy.bRunSourceControlPreflight = false;
        policy.bAutoCheckOut = false;
    }

    const FSGDTACommitResult committed = FSGDynamicTextAssetWritePipeline::Commit(prepared, policy);

    // A dialog is more helpful here than a silent log.
    if (committed.Outcome == ESGDTACommitOutcome::SkippedCheckedOutByOther)
    {
        FString errorMessage = FString::Printf(TEXT("Cannot save: file is checked out by %s"), *committed.CheckedOutByUser);
        FMessageDialog::Open(EAppMsgType::Ok,
            FText::FromString(errorMessage),
            FText::FromString(TEXT("Source Control")));
        return false;
    }

    if (!committed.WasWritten())
    {
        return false;
    }

    LoadedFileFormatVersion = committed.FormatVersionAfterWrite;
    return true;
}

bool FSGDynamicTextAssetEditorToolkit::SaveToFile(bool bSkipValidation, bool bPromptForReadOnly)
{
    // A toolkit given its object directly joins the registry so the saved state is shared.
    Internal_EnsureInstance(/*bSubscribe*/ true);

    uint32 saveRevision = 0;
    if (InstanceHandle.IsValid())
    {
        const TSharedPtr<FSGDTAOpenInstance> instance = InstanceHandle->GetInstance();
        if (instance.IsValid())
        {
            saveRevision = instance->GetRevision();
        }
    }

    FSGDynamicTextAssetVersion formatVersion = Internal_GetLoadedFileFormatVersion();
    if (!WriteEditedAsset(FilePath, EditedDynamicTextAsset, formatVersion, bSkipValidation, bPromptForReadOnly))
    {
        return false;
    }
    Internal_SetLoadedFileFormatVersion(formatVersion);

    // Without a held entry, drop any closed window's copy so it cannot shadow the saved file.
    if (!InstanceHandle.IsValid())
    {
        Internal_RemoveCachedDirtyEdit(FilePath);
    }
    MarkCleanIfRevisionMatches(saveRevision);
    RefreshRawView();

    UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("FSGDynamicTextAssetEditorToolkit::SaveToFile: Saved FilePath(%s)"), *FilePath);
    return true;
}

void FSGDynamicTextAssetEditorToolkit::MarkCleanIfRevisionMatches(uint32 ExpectedRevision)
{
    if (Internal_EnsureInstance(/*bSubscribe*/ true))
    {
        FScopedDirtyForwardSuppression suppression;
        FSGDTAOpenInstanceRegistry::Get().MarkCleanIfRevisionMatches(
            InstanceHandle->GetInstance(), ExpectedRevision);
        const TSharedPtr<FSGDTAOpenInstance> instance = InstanceHandle->GetInstance();
        bHasUnsavedChanges = instance.IsValid() && instance->IsDirty();
    }
    else
    {
        bHasUnsavedChanges = false;
    }

    RegenerateMenusAndToolbars();
    OnDirtyStateChanged.Broadcast();
}

void FSGDynamicTextAssetEditorToolkit::Internal_CommitFocusedEdit()
{
    // A field may only publish its first change on focus loss. Do not move focus in unrelated editors.
    FSlateApplication& slate = FSlateApplication::Get();
    const int32 keyboardUser = slate.GetUserIndexForKeyboard();
    for (auto itr = OPEN_EDITORS.CreateConstIterator(); itr; ++itr)
    {
        const TSharedPtr<FSGDynamicTextAssetEditorToolkit> toolkit = itr.Value().Pin();
        if (!toolkit.IsValid())
        {
            continue;
        }
        if (toolkit->DetailsView.IsValid() && toolkit->DetailsView->HasUserFocusedDescendants(keyboardUser))
        {
            slate.ClearKeyboardFocus();
            return;
        }
    }
    FSGDTAPropertyMatrixToolkit::CommitFocusedMatrixEdit();
}

bool FSGDynamicTextAssetEditorToolkit::HandleCanCloseEditor()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(FSGDynamicTextAssetEditorToolkit::HandleCanCloseEditor);

    if (FApp::IsUnattended())
    {
        return true;
    }
    if (GIsRunningUnattendedScript)
    {
        return true;
    }
    if (IsRunningCommandlet())
    {
        return true;
    }
    if (IsEngineExitRequested())
    {
        return true;
    }
    if (!GEditor)
    {
        return true;
    }
    if (!FSlateApplication::IsInitialized())
    {
        return true;
    }
    if (FSlateApplication::Get().GetActiveModalWindow().IsValid())
    {
        return false;
    }

    Internal_CommitFocusedEdit();
    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        return true;
    }

    const TArray<TSharedRef<FSGDTAOpenInstance>> dirtyInstances = FSGDTAOpenInstanceRegistry::Get().GetDirtyInstances();
    if (dirtyInstances.IsEmpty())
    {
        return true;
    }
    if (!FSlateApplication::Get().CanAddModalWindow())
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
            TEXT("FSGDynamicTextAssetEditorToolkit::HandleCanCloseEditor: Cannot show the unsaved changes dialog, cancelling shutdown"));
        return false;
    }

    /** A replacement at the same path can have the same revision, so keep the entry identity too. */
    struct FShutdownEdit
    {
        TSharedPtr<FSGDTAOpenInstance> Instance = nullptr;
        uint32 Revision = 0;
    };

    TMap<FString, FShutdownEdit> pendingEdits;
    pendingEdits.Reserve(dirtyInstances.Num());
    const FString contentDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir());
    TSharedRef<SSGDynamicTextAssetSaveDialog> dialog = SNew(SSGDynamicTextAssetSaveDialog);
    for (const TSharedRef<FSGDTAOpenInstance>& instance : dirtyInstances)
    {
        const FString pathKey = instance->GetPathKey();
        pendingEdits.Add(pathKey, FShutdownEdit{instance, instance->GetRevision()});

        UObject* object = instance->GetEditedObject();
        const ISGDynamicTextAssetProvider* provider = Cast<ISGDynamicTextAssetProvider>(object);
        FString assetName = provider ? provider->GetUserFacingId() : FString();
        if (assetName.IsEmpty())
        {
            assetName = FPaths::GetCleanFilename(pathKey);
        }
        const FString typeName = object ? object->GetClass()->GetName() : INVTEXT("Unknown").ToString();
        FString displayPath = pathKey;
        if (FPaths::IsUnderDirectory(pathKey, contentDir))
        {
            FPaths::MakePathRelativeTo(displayPath, *contentDir);
        }
        dialog->AddItem(assetName, displayPath, typeName, pathKey);
    }

    TSharedRef<SWindow> modalWindow = SNew(SWindow)
        .Title(INVTEXT("Save Content"))
        .ClientSize(FVector2D(640, 492))
        .SupportsMinimize(false)
        .SupportsMaximize(false);

    modalWindow->SetContent(dialog);
    dialog->SetParentWindow(modalWindow);

    GEditor->EditorAddModalWindow(modalWindow);

    // Dialogs, validation and writes can all run callbacks that replace or edit a displayed file.
    const auto findPendingEdit = [&pendingEdits](const FString& PathKey) -> TSharedPtr<FSGDTAOpenInstance>
    {
        const FShutdownEdit* edit = pendingEdits.Find(PathKey);
        if (edit && FSGDTAOpenInstanceRegistry::IsAvailable())
        {
            const TSharedPtr<FSGDTAOpenInstance> current = FSGDTAOpenInstanceRegistry::Get().FindInstance(PathKey);
            if (current == edit->Instance && current->GetRevision() == edit->Revision)
            {
                return current;
            }
        }

        UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
            TEXT("FSGDynamicTextAssetEditorToolkit::HandleCanCloseEditor: Cancelled shutdown because pending edits changed for FilePath(%s)"),
            *PathKey);
        return nullptr;
    };

    switch (dialog->GetResult())
    {
        case ESGDTASaveDialogResult::SaveSelected:
        {
            const TArray<TSharedPtr<FSGDTASaveDialogItem>> checkedItems = dialog->GetCheckedItems();

            // Phase 1: Pre-validate all checked items and separate into passed/failed
            TArray<TSharedPtr<FSGDTASaveDialogItem>> validItems;
            validItems.Reserve(checkedItems.Num());
            int32 validationFailCount = 0;

            for (const TSharedPtr<FSGDTASaveDialogItem>& item : checkedItems)
            {
                const TSharedPtr<FSGDTAOpenInstance> instance = findPendingEdit(item->AbsoluteFilePath);
                if (!instance.IsValid())
                {
                    return false;
                }
                const TStrongObjectPtr<UObject> object(instance->GetEditedObject());
                const ISGDynamicTextAssetProvider* provider = Cast<ISGDynamicTextAssetProvider>(object.Get());
                if (!provider)
                {
                    ++validationFailCount;
                    UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
                        TEXT("FSGDynamicTextAssetEditorToolkit::HandleCanCloseEditor: Cannot validate FilePath(%s), no provider found"),
                        *item->AbsoluteFilePath);
                    continue;
                }
                FSGDynamicTextAssetValidationResult validationResult;
                if (FSGDTAValidationBridge::Validate(
                    object.Get(), EDataValidationUsecase::Save, validationResult))
                {
                    validItems.Add(item);
                }
                else
                {
                    ++validationFailCount;
                    UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
                        TEXT("FSGDynamicTextAssetEditorToolkit::HandleCanCloseEditor: Validation failed for UserFacingId(%s) FilePath(%s) IssueCount(%d)"),
                        *item->AssetName,
                        *item->AbsoluteFilePath,
                        validationResult.GetTotalCount());

                    for (const FSGDynamicTextAssetValidationEntry& error : validationResult.Errors)
                    {
                        UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
                            TEXT("FSGDynamicTextAssetEditorToolkit::HandleCanCloseEditor: Validation error PropertyPath(%s) Message(%s)"),
                            *error.PropertyPath,
                            *error.Message.ToString());
                    }
                }
            }

            // Phase 2: Save all items that passed validation (skip re-validation)
            int32 writeFailCount = 0;

            for (const TSharedPtr<FSGDTASaveDialogItem>& item : validItems)
            {
                if (!findPendingEdit(item->AbsoluteFilePath).IsValid())
                {
                    return false;
                }
                if (!SavePendingEdits(item->AbsoluteFilePath, /*bSkipValidation*/ true))
                {
                    ++writeFailCount;
                    UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
                        TEXT("FSGDynamicTextAssetEditorToolkit::HandleCanCloseEditor: Failed to save FilePath(%s)"), *item->AbsoluteFilePath);
                    continue;
                }
                // SavePendingEdits clears the saved revision. No remaining edit at this path is covered.
                pendingEdits.Remove(item->AbsoluteFilePath);
            }

            // Phase 3: Handle validation failures
            if (validationFailCount > 0)
            {
                const FText message = FText::Format(
                    INVTEXT("{0} asset(s) failed validation and could not be saved.\n"
                            "Refer to the log or re-run validation for details.\n\n"
                            "Assets that passed validation have been saved.\n\n"
                            "Discard changes to the failed asset(s) and close the editor?"),
                    validationFailCount);

                const EAppReturnType::Type choice = FMessageDialog::Open(
                    EAppMsgType::YesNo, message, INVTEXT("Validation Failed"));

                if (choice != EAppReturnType::Yes)
                {
                    // User chose Don't Discard - cancel shutdown so they can fix validation
                    return false;
                }
            }

            // Phase 4: Handle write failures
            if (writeFailCount > 0)
            {
                const FText message = FText::Format(
                    INVTEXT("{0} file(s) failed to save properly.\n"
                            "Please refer to logs for information on the failure reason.\n\n"
                            "Continue closing editor?"),
                    writeFailCount);

                const EAppReturnType::Type choice = FMessageDialog::Open(
                    EAppMsgType::YesNo, message, INVTEXT("Save Failed"));

                if (choice != EAppReturnType::Yes)
                {
                    return false;
                }
            }

            break;
        }
        case ESGDTASaveDialogResult::DontSave:
        {
            break;
        }
        // ESGDTASaveDialogResult::Cancelled
        default:
        {
            return false;
        }
    }

    // A later shutdown check can still cancel. Leave declined edits pending until registry teardown
    // and veto shutdown if a callback introduced an edit the user did not agree to leave unsaved.
    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
            TEXT("FSGDynamicTextAssetEditorToolkit::HandleCanCloseEditor: Cannot recheck pending edits, cancelling shutdown"));
        return false;
    }
    for (const TSharedRef<FSGDTAOpenInstance>& instance : FSGDTAOpenInstanceRegistry::Get().GetDirtyInstances())
    {
        if (!findPendingEdit(instance->GetPathKey()).IsValid())
        {
            return false;
        }
    }
    return true;
}

bool FSGDynamicTextAssetEditorToolkit::CanSaveAsset() const
{
    // Always allow saving so the user can force re-serialization
    // without requiring property modifications (e.g., testing serialization changes).
    return true;
}

void FSGDynamicTextAssetEditorToolkit::SaveAsset_Execute()
{
    SaveToFile(/*bSkipValidation*/ false, /*bPromptForReadOnly*/ true);
}

void FSGDynamicTextAssetEditorToolkit::FindInContentBrowser_Execute()
{
    if (ISGDynamicTextAssetProvider* provider = Cast<ISGDynamicTextAssetProvider>(EditedDynamicTextAsset))
    {
        SSGDynamicTextAssetBrowser::OpenAndSelect(provider->GetDynamicTextAssetId());
    }
}

void FSGDynamicTextAssetEditorToolkit::MarkDirty(const FGuid* TransactionOperationId)
{
    const bool bWasDirty = HasUnsavedChanges();
    bHasUnsavedChanges = true;

    // Ordinary edits advance every time; undo and redo use the shared operation ID to coalesce editor clients.
    if (Internal_EnsureInstance(/*bSubscribe*/ true))
    {
        FScopedDirtyForwardSuppression suppression;
        if (TransactionOperationId && TransactionOperationId->IsValid())
        {
            FSGDTAOpenInstanceRegistry::Get().MarkDirtyForUndoRedo(
                InstanceHandle->GetInstance(), *TransactionOperationId);
        }
        else
        {
            FSGDTAOpenInstanceRegistry::Get().MarkDirty(InstanceHandle->GetInstance());
        }
    }

    if (bWasDirty)
    {
        return;
    }

    RegenerateMenusAndToolbars();

    // Notify observers (browser tile dirty badges) to re-query on the clean->dirty transition
    OnDirtyStateChanged.Broadcast();
}

void FSGDynamicTextAssetEditorToolkit::MarkClean()
{
    bHasUnsavedChanges = false;

    if (Internal_EnsureInstance(/*bSubscribe*/ true))
    {
        FScopedDirtyForwardSuppression suppression;
        FSGDTAOpenInstanceRegistry::Get().MarkClean(InstanceHandle->GetInstance());
    }

    RegenerateMenusAndToolbars();

    // Notify observers (browser tile dirty badges) to re-query on the transition to clean
    OnDirtyStateChanged.Broadcast();
}

void FSGDynamicTextAssetEditorToolkit::OnPropertyChanged(const FPropertyChangedEvent& PropertyChangedEvent)
{
    MarkDirty();
}

TSharedRef<SDockTab> FSGDynamicTextAssetEditorToolkit::SpawnTab_Details(const FSpawnTabArgs& Args)
{
    return SNew(SDockTab)
        .Label(INVTEXT("Details"))
        [
            DetailsView.IsValid() ? DetailsView.ToSharedRef() : SNullWidget::NullWidget
        ];
}

TSharedRef<SDockTab> FSGDynamicTextAssetEditorToolkit::SpawnTab_RawView(const FSpawnTabArgs& Args)
{
    FText dataObjectId = FText::GetEmpty();
    FText userFacingId = FText::GetEmpty();
    FText version = FText::GetEmpty();
    FText fileFormatVersion = FText::GetEmpty();
    FText rawText = FText::GetEmpty();

    // Retrieve values from the DTA
    if (ISGDynamicTextAssetProvider* provider = Cast<ISGDynamicTextAssetProvider>(EditedDynamicTextAsset))
    {
        dataObjectId = FText::FromString(provider->GetDynamicTextAssetId().ToString());
        userFacingId = FText::FromString(provider->GetUserFacingId());
        version = FText::FromString(provider->GetVersion().ToString());
        if (TSharedPtr<ISGDynamicTextAssetSerializer> serializer = USGDynamicTextAssetStatics::FindSerializerForDynamicTextAssetId(provider->GetDynamicTextAssetId()))
        {
            fileFormatVersion = serializer->GetFileFormatVersion().ToText();
        }
    }

    return SNew(SDockTab)
        .Label(INVTEXT("Raw View"))
        [
            SAssignNew(RawView, SSGDynamicTextAssetRawView)
            .DynamicTextAssetId(dataObjectId)
            .UserFacingId(userFacingId)
            .Version(version)
            .JsonText(GetRawText())
            .FileFormatVersion(fileFormatVersion)
            .OnRefreshRequested(FSimpleDelegate::CreateSP(this, &FSGDynamicTextAssetEditorToolkit::RefreshRawView))
        ];
}

bool FSGDynamicTextAssetEditorToolkit::TryFocusExistingEditor(const FString& PathKey)
{
    if (TWeakPtr<FSGDynamicTextAssetEditorToolkit>* existing = OPEN_EDITORS.Find(PathKey))
    {
        TSharedPtr<FSGDynamicTextAssetEditorToolkit> pinned = existing->Pin();
        if (pinned.IsValid())
        {
            if (DoesAssetMatchOnDiskIdentity(PathKey, pinned->EditedDynamicTextAsset))
            {
                pinned->BringToolkitToFront();
                UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Focused existing editor for: %s"), *PathKey);
                return true;
            }

            if (DiscardEditorStateForPath(PathKey, true))
            {
                OnDirtyStateChanged.Broadcast();
            }
        }
        else
        {
            OPEN_EDITORS.Remove(PathKey);
        }
    }

    return false;
}

void FSGDynamicTextAssetEditorToolkit::OpenEditor(const FString& InFilePath, UClass* InDynamicTextAssetClass,
    const FSGDynamicTextAssetTypeId& InAssetTypeId)
{
    if (InFilePath.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning, TEXT("OpenEditor: invalid arguments (empty path or null class)"));
        return;
    }

    if (!InDynamicTextAssetClass)
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning, TEXT("OpenEditor: invalid arguments (empty path or null class)"));
        return;
    }

    // Focus the existing editor only when its provider still owns the file identity.
    const FString pathKey = GetEditorPathKey(InFilePath);
    if (TryFocusExistingEditor(pathKey))
    {
        return;
    }

    // Create proxy and toolkit
    USGDynamicTextAssetEditorProxy* proxy = USGDynamicTextAssetEditorProxy::Create(pathKey, InDynamicTextAssetClass, InAssetTypeId);

    TSharedRef<FSGDynamicTextAssetEditorToolkit> toolkit = MakeShared<FSGDynamicTextAssetEditorToolkit>();
    toolkit->InitEditor(EToolkitMode::Standalone, TSharedPtr<IToolkitHost>(), proxy);

    OPEN_EDITORS.Add(pathKey, toolkit);
}

void FSGDynamicTextAssetEditorToolkit::OpenEditorForFile(const FString& InFilePath)
{
    if (InFilePath.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning, TEXT("OpenEditorForFile: empty file path"));
        return;
    }

    FSGDynamicTextAssetFileInfo fileInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(InFilePath);
    if (!fileInfo.bIsValid)
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning, TEXT("OpenEditorForFile: failed to extract file info %s"), *InFilePath);
        return;
    }

    // Resolve class via Asset Type ID (O(1) map lookup), with fallback to class name for legacy files
    UClass* dataObjectClass = nullptr;
    FSGDynamicTextAssetTypeId resolvedTypeId = fileInfo.AssetTypeId;
    if (USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
    {
        if (fileInfo.AssetTypeId.IsValid())
        {
            dataObjectClass = registry->ResolveClassForTypeId(fileInfo.AssetTypeId);
        }

        // Fallback: resolve by class name for legacy files without a valid Asset Type ID
        if (!dataObjectClass && !fileInfo.ClassName.IsEmpty())
        {
            TArray<UClass*> allClasses;
            registry->GetAllInstantiableClasses(allClasses);
            for (UClass* registeredClass : allClasses)
            {
                if (registeredClass && registeredClass->GetName() == fileInfo.ClassName)
                {
                    dataObjectClass = registeredClass;
                    resolvedTypeId = registry->GetTypeIdForClass(registeredClass);
                    break;
                }
            }
        }
    }

    if (!dataObjectClass)
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
            TEXT("OpenEditorForFile: failed to resolve class for AssetTypeId '%s' (ClassName '%s') in %s"),
            *fileInfo.AssetTypeId.ToString(), *fileInfo.ClassName, *InFilePath);
        return;
    }

    OpenEditor(InFilePath, dataObjectClass, resolvedTypeId);
}

void FSGDynamicTextAssetEditorToolkit::NotifyFileRenamed(const FString& OldFilePath, const FString& NewFilePath)
{
    const FString oldKey = GetEditorPathKey(OldFilePath);
    const FString newKey = GetEditorPathKey(NewFilePath);
    bool bDiscardedDestinationState = false;
    if (oldKey != newKey)
    {
        bDiscardedDestinationState = DiscardEditorStateForPath(newKey, true);
    }

    TSharedPtr<FSGDynamicTextAssetEditorToolkit> toolkit = OPEN_EDITORS.FindRef(oldKey).Pin();

    // A window given its object directly joins the registry first, so its entry moves with it.
    if (toolkit.IsValid())
    {
        toolkit->Internal_EnsureInstance(/*bSubscribe*/ true);
    }

    // Move the shared entry. Its holders follow through OnInstanceRenamed, which moves their window
    // registration and FilePath.
    bool bMovedInstance = false;
    if (FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        if (oldKey != newKey)
        {
            FScopedDirtyForwardSuppression suppression;
            bMovedInstance = FSGDTAOpenInstanceRegistry::Get().NotifyRenamed(oldKey, newKey);
        }
    }

    if (toolkit.IsValid())
    {
        // A window without an entry, or whose entry could not move, still follows its file.
        if (toolkit->FilePath != newKey)
        {
            const TSharedPtr<FSGDynamicTextAssetEditorToolkit> registeredToolkit = OPEN_EDITORS.FindRef(oldKey).Pin();
            if (registeredToolkit == toolkit)
            {
                OPEN_EDITORS.Remove(oldKey);
            }
            toolkit->FilePath = newKey;
            OPEN_EDITORS.Add(newKey, toolkit);
        }
        toolkit->Internal_RealignInstanceKey();
    }

    TSharedPtr<FSGDTAOpenInstance> movedInstance = nullptr;
    if (FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        if (bMovedInstance)
        {
            movedInstance = FSGDTAOpenInstanceRegistry::Get().FindInstance(newKey);
        }
        else if (oldKey == newKey)
        {
            movedInstance = FSGDTAOpenInstanceRegistry::Get().FindInstance(newKey);
        }
    }

    UObject* editedObject = nullptr;
    if (toolkit.IsValid())
    {
        editedObject = toolkit->EditedDynamicTextAsset;
    }
    else if (movedInstance.IsValid())
    {
        editedObject = movedInstance->GetEditedObject();
    }
    else
    {
        if (bDiscardedDestinationState)
        {
            OnDirtyStateChanged.Broadcast();
        }
        return;
    }

    // The disk move changes identity metadata, not the user's pending property edits.
    const FSGDynamicTextAssetFileInfo renamedFileInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(NewFilePath);
    if (renamedFileInfo.bIsValid)
    {
        // Convert changes the serializer, so the next save must compare against the new file's format version.
        if (movedInstance.IsValid())
        {
            movedInstance->SetLoadedFileFormatVersion(renamedFileInfo.FileFormatVersion);
        }
        if (toolkit.IsValid())
        {
            toolkit->Internal_SetLoadedFileFormatVersion(renamedFileInfo.FileFormatVersion);
        }

        ISGDynamicTextAssetProvider* provider = Cast<ISGDynamicTextAssetProvider>(editedObject);
        if (provider && !renamedFileInfo.UserFacingId.IsEmpty())
        {
            provider->SetUserFacingId(renamedFileInfo.UserFacingId);
        }
    }

    if (toolkit.IsValid())
    {
        toolkit->RegenerateMenusAndToolbars();
        toolkit->RefreshRawView();
    }
    OnDirtyStateChanged.Broadcast();

    UE_LOG(LogSGDynamicTextAssetsEditor, Log,
        TEXT("FSGDynamicTextAssetEditorToolkit::NotifyFileRenamed: OldFilePath(%s) NewFilePath(%s)"), *OldFilePath, *NewFilePath);
}

void FSGDynamicTextAssetEditorToolkit::NotifyFileDeleted(const FString& InFilePath)
{
    const FString pathKey = GetEditorPathKey(InFilePath);
    if (HasOpenEditorWithUnsavedChanges(pathKey))
    {
        QueueDeletedDirtyNotification();
    }
    if (DiscardEditorStateForPath(pathKey, false))
    {
        OnDirtyStateChanged.Broadcast();
    }
}

void FSGDynamicTextAssetEditorToolkit::NotifyFileReverted(const FString& InFilePath)
{
    const FString pathKey = GetEditorPathKey(InFilePath);
    if (FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        const TSharedPtr<FSGDTAOpenInstance> instance = FSGDTAOpenInstanceRegistry::Get().FindInstance(pathKey);
        if (instance.IsValid())
        {
            if (FSGDTAOpenInstanceRegistry::Get().NotifyReverted(pathKey))
            {
                UE_LOG(LogSGDynamicTextAssetsEditor, Log,
                    TEXT("FSGDynamicTextAssetEditorToolkit::NotifyFileReverted: reloaded editor for %s"), *InFilePath);
            }
            return;
        }
    }

    TWeakPtr<FSGDynamicTextAssetEditorToolkit>* existing = OPEN_EDITORS.Find(pathKey);
    if (!existing)
    {
        return;
    }
    if (!existing->IsValid())
    {
        return;
    }

    TSharedPtr<FSGDynamicTextAssetEditorToolkit> toolkit = existing->Pin();
    if (!toolkit.IsValid())
    {
        return;
    }

    toolkit->ReloadFromDisk();

    UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("NotifyFileReverted: reloaded editor for %s"), *InFilePath);
}

void FSGDynamicTextAssetEditorToolkit::ReloadFromDisk()
{
    // Re-read FilePath through the registry. The held entry keeps its object when the file still holds the
    // same asset, and the reload clears the entry's dirty flag. The registry logs a failed reload, so it is
    // not logged a second time here.
    if (!LoadFromFile())
    {
        return;
    }

    // Force the Details view to rebind to the reloaded object. LoadFromFile calls SetObject without
    // a forced refresh, so when the object identity is unchanged the panel would keep stale values.
    if (DetailsView.IsValid())
    {
        DetailsView->SetObject(EditedDynamicTextAsset, /*bForceRefresh=*/true);
    }

    // Refresh the raw text tab so it reflects the reverted-to disk contents.
    RefreshRawView();

    // Ensure the dirty flag is clear; the reload matches disk exactly, so there is no save prompt.
    MarkClean();
}

bool FSGDynamicTextAssetEditorToolkit::HasOpenEditorWithUnsavedChanges(const FString& InFilePath)
{
    const bool bRegistryAvailable = FSGDTAOpenInstanceRegistry::IsAvailable();
    if (OPEN_EDITORS.IsEmpty())
    {
        if (!bRegistryAvailable)
        {
            return false;
        }
        if (FSGDTAOpenInstanceRegistry::Get().IsEmpty())
        {
            return false;
        }
    }
    const FString pathKey = GetEditorPathKey(InFilePath);
    TWeakPtr<FSGDynamicTextAssetEditorToolkit>* existing = OPEN_EDITORS.Find(pathKey);
    if (existing && existing->IsValid())
    {
        TSharedPtr<FSGDynamicTextAssetEditorToolkit> toolkit = existing->Pin();
        if (toolkit.IsValid())
        {
            return toolkit->HasUnsavedChanges();
        }
    }

    // Also check the registry for closed-but-dirty editors
    if (!bRegistryAvailable)
    {
        return false;
    }
    const TSharedPtr<FSGDTAOpenInstance> instance = FSGDTAOpenInstanceRegistry::Get().FindInstance(pathKey);
    return instance.IsValid() && instance->IsDirty();
}

bool FSGDynamicTextAssetEditorToolkit::SaveOpenEditor(const FString& InFilePath)
{
    return SavePendingEdits(GetEditorPathKey(InFilePath), /*bSkipValidation*/ false);
}

bool FSGDynamicTextAssetEditorToolkit::SavePendingEdits(const FString& PathKey, bool bSkipValidation)
{
    if (TSharedPtr<FSGDynamicTextAssetEditorToolkit> toolkit = OPEN_EDITORS.FindRef(PathKey).Pin())
    {
        if (!toolkit->HasUnsavedChanges())
        {
            return true;
        }
        return toolkit->SaveToFile(bSkipValidation, /*bPromptForReadOnly*/ false);
    }

    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        return true;
    }

    const TSharedPtr<FSGDTAOpenInstance> instance = FSGDTAOpenInstanceRegistry::Get().FindInstance(PathKey);
    if (!instance.IsValid())
    {
        return true;
    }
    if (!instance->IsDirty())
    {
        return true;
    }

    // Validation dialogs and write delegates can run other editor code. Keep the object alive and
    // copy the version so nothing is borrowed from the registry across the save.
    TStrongObjectPtr<UObject> cachedObject(instance->GetEditedObject());
    const uint32 saveRevision = instance->GetRevision();
    FSGDynamicTextAssetVersion cachedVersion = instance->GetLoadedFileFormatVersion();
    if (!WriteEditedAsset(PathKey, cachedObject.Get(), cachedVersion, bSkipValidation, /*bPromptForReadOnly*/ false))
    {
        return false;
    }

    if (FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        FScopedDirtyForwardSuppression suppression;
        instance->SetLoadedFileFormatVersion(cachedVersion);
        // Clean and unheld, so the registry drops the entry unless a callback edited it again.
        FSGDTAOpenInstanceRegistry::Get().MarkCleanIfRevisionMatches(instance, saveRevision);
    }
    OnDirtyStateChanged.Broadcast();
    return true;
}

void FSGDynamicTextAssetEditorToolkit::NotifyFileSaved(
    const FString& InFilePath,
    const FSGDynamicTextAssetVersion& FormatVersion)
{
    const FString pathKey = GetEditorPathKey(InFilePath);
    if (TWeakPtr<FSGDynamicTextAssetEditorToolkit>* existing = OPEN_EDITORS.Find(pathKey))
    {
        if (TSharedPtr<FSGDynamicTextAssetEditorToolkit> toolkit = existing->Pin())
        {
            toolkit->Internal_SetLoadedFileFormatVersion(FormatVersion);
            toolkit->RefreshRawView();
            toolkit->RegenerateMenusAndToolbars();
        }
    }
}

FText FSGDynamicTextAssetEditorToolkit::GetWindowTitle() const
{
    FString displayName = TEXT("Dynamic Text Asset");

    if (ISGDynamicTextAssetProvider* provider = Cast<ISGDynamicTextAssetProvider>(EditedDynamicTextAsset))
    {
        displayName = provider->GetUserFacingId();
    }

    return FText::Format(INVTEXT("{0}{1}"),
        FText::FromString(displayName),
        HasUnsavedChanges() ? INVTEXT(" *") : INVTEXT(""));
}

bool FSGDynamicTextAssetEditorToolkit::HasUnsavedChanges() const
{
    if (InstanceHandle.IsValid())
    {
        const TSharedPtr<FSGDTAOpenInstance> instance = InstanceHandle->GetInstance();
        if (instance.IsValid())
        {
            // A dropped entry reports no object; this window's own flag is the answer then.
            if (instance->GetEditedObject())
            {
                return instance->IsDirty();
            }
        }
    }
    return bHasUnsavedChanges;
}

void FSGDynamicTextAssetEditorToolkit::BindOpenInstanceRegistry()
{
    if (REGISTRY_CHANGED_HANDLE.IsValid())
    {
        return;
    }
    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        return;
    }

    REGISTRY_CHANGED_HANDLE = FSGDTAOpenInstanceRegistry::Get().OnInstanceChanged().AddStatic(
        &FSGDynamicTextAssetEditorToolkit::Internal_ForwardRegistryChange);
    REGISTRY_RESET_HANDLE = FSGDTAOpenInstanceRegistry::Get().OnInstancesReset().AddStatic(
        &FSGDynamicTextAssetEditorToolkit::Internal_HandleRegistryReset);
}

void FSGDynamicTextAssetEditorToolkit::UnbindOpenInstanceRegistry()
{
    if (REGISTRY_RESET_HANDLE.IsValid())
    {
        if (FSGDTAOpenInstanceRegistry::IsAvailable())
        {
            FSGDTAOpenInstanceRegistry::Get().OnInstancesReset().Remove(REGISTRY_RESET_HANDLE);
        }
        REGISTRY_RESET_HANDLE.Reset();
    }

    if (REGISTRY_CHANGED_HANDLE.IsValid())
    {
        if (FSGDTAOpenInstanceRegistry::IsAvailable())
        {
            FSGDTAOpenInstanceRegistry::Get().OnInstanceChanged().Remove(REGISTRY_CHANGED_HANDLE);
        }
        REGISTRY_CHANGED_HANDLE.Reset();
    }

    // Release the object the last facade lookup kept alive before the registry goes away.
    DIRTY_OBJECT_CACHE.ResetView();
}

bool FSGDynamicTextAssetEditorToolkit::Internal_EnsureInstance(bool bSubscribe)
{
    if (InstanceHandle.IsValid())
    {
        return true;
    }
    if (FilePath.IsEmpty())
    {
        return false;
    }
    if (!EditedDynamicTextAsset)
    {
        return false;
    }
    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        return false;
    }

    FSGDTAOpenInstanceRegistry& registry = FSGDTAOpenInstanceRegistry::Get();

    // Another object owns this path (for example a closed window's cached edit). Leave it alone; the
    // lifecycle paths decide which one survives. A closing window reports its dropped edits itself.
    const TSharedPtr<FSGDTAOpenInstance> existing = registry.FindInstance(FilePath);
    if (existing.IsValid())
    {
        if (existing->GetEditedObject() != EditedDynamicTextAsset)
        {
            return false;
        }
    }

    TSharedPtr<FSGDTAOpenInstanceHandle> handle = nullptr;
    {
        FScopedDirtyForwardSuppression suppression;
        handle = registry.Adopt(FilePath, EditedDynamicTextAsset, LoadedFileFormatVersion);
        if (!handle.IsValid())
        {
            return false;
        }

        if (bHasUnsavedChanges)
        {
            registry.MarkDirty(handle->GetInstance());
        }
    }

    Internal_BindInstance(handle, bSubscribe);
    return true;
}

void FSGDynamicTextAssetEditorToolkit::Internal_WarnIfClosingEditDropped() const
{
    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        return;
    }

    const TSharedPtr<FSGDTAOpenInstance> existing = FSGDTAOpenInstanceRegistry::Get().FindInstance(FilePath);
    if (!existing.IsValid())
    {
        return;
    }

    if (existing->GetEditedObject() == EditedDynamicTextAsset)
    {
        return;
    }

    UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
        TEXT("FSGDynamicTextAssetEditorToolkit::~FSGDynamicTextAssetEditorToolkit: Dropped unsaved edits for FilePath(%s), the path already holds a different object"),
        *FilePath);
}

void FSGDynamicTextAssetEditorToolkit::Internal_BindInstance(const TSharedPtr<FSGDTAOpenInstanceHandle>& Handle,
    bool bSubscribe)
{
    if (!Handle.IsValid())
    {
        return;
    }

    InstanceHandle = Handle;
    Internal_SyncObjectFromInstance();

    const TSharedPtr<FSGDTAOpenInstance> instance = Handle->GetInstance();
    if (instance.IsValid())
    {
        bHasUnsavedChanges = instance->IsDirty();
    }

    if (bSubscribe)
    {
        Internal_SubscribeRegistry();
    }
}

void FSGDynamicTextAssetEditorToolkit::Internal_ReleaseInstance()
{
    TSharedPtr<FSGDTAOpenInstanceHandle> handle = MoveTemp(InstanceHandle);
    InstanceHandle.Reset();
    if (!handle.IsValid())
    {
        return;
    }
    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        return;
    }

    FScopedDirtyForwardSuppression suppression;
    FSGDTAOpenInstanceRegistry::Get().Release(handle);
}

void FSGDynamicTextAssetEditorToolkit::Internal_RealignInstanceKey()
{
    if (!InstanceHandle.IsValid())
    {
        return;
    }
    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        return;
    }

    const TSharedPtr<FSGDTAOpenInstance> instance = InstanceHandle->GetInstance();
    if (!instance.IsValid())
    {
        return;
    }

    const FString staleKey = instance->GetPathKey();
    if (staleKey == FilePath)
    {
        return;
    }

    FSGDTAOpenInstanceRegistry& registry = FSGDTAOpenInstanceRegistry::Get();

    // Check the new key before giving up the old entry. When a different object holds it, re-registering
    // would fail and drop this window's edits, so the entry stays under its old key.
    const TSharedPtr<FSGDTAOpenInstance> occupant = registry.FindInstance(FilePath);
    if (occupant.IsValid())
    {
        if (occupant->GetEditedObject() != EditedDynamicTextAsset)
        {
            UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
                TEXT("FSGDynamicTextAssetEditorToolkit::Internal_RealignInstanceKey: Kept the entry under OldFilePath(%s), NewFilePath(%s) holds a different object"),
                *staleKey, *FilePath);
            return;
        }
    }

    // The entry could not follow the file (for example a callback took the destination). Re-register
    // this window's object under its new path and drop the copy left at the old one.
    const bool bWasDirty = instance->IsDirty();
    Internal_ReleaseInstance();

    const TSharedPtr<FSGDTAOpenInstance> leftover = registry.FindInstance(staleKey);
    if (leftover == instance)
    {
        if (leftover->GetHolderCount() == 0)
        {
            FScopedDirtyForwardSuppression suppression;
            registry.NotifyDeleted(staleKey);
        }
    }

    bHasUnsavedChanges = bWasDirty;
    Internal_EnsureInstance(/*bSubscribe*/ true);
}

void FSGDynamicTextAssetEditorToolkit::Internal_SubscribeRegistry()
{
    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        return;
    }

    FSGDTAOpenInstanceRegistry& registry = FSGDTAOpenInstanceRegistry::Get();
    if (!InstanceChangedHandle.IsValid())
    {
        InstanceChangedHandle = registry.OnInstanceChanged().AddRaw(
            this, &FSGDynamicTextAssetEditorToolkit::Internal_HandleInstanceChanged);
    }
    if (!InstanceRenamedHandle.IsValid())
    {
        InstanceRenamedHandle = registry.OnInstanceRenamed().AddRaw(
            this, &FSGDynamicTextAssetEditorToolkit::Internal_HandleInstanceRenamed);
    }
}

void FSGDynamicTextAssetEditorToolkit::Internal_UnsubscribeRegistry()
{
    if (FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        FSGDTAOpenInstanceRegistry& registry = FSGDTAOpenInstanceRegistry::Get();
        if (InstanceChangedHandle.IsValid())
        {
            registry.OnInstanceChanged().Remove(InstanceChangedHandle);
        }
        if (InstanceRenamedHandle.IsValid())
        {
            registry.OnInstanceRenamed().Remove(InstanceRenamedHandle);
        }
    }
    InstanceChangedHandle.Reset();
    InstanceRenamedHandle.Reset();
}

FSGDynamicTextAssetVersion FSGDynamicTextAssetEditorToolkit::Internal_GetLoadedFileFormatVersion() const
{
    // The held entry is authoritative while bound. A dropped entry reports no object, so this window's
    // own copy is the answer then, as it is while unbound.
    if (InstanceHandle.IsValid())
    {
        const TSharedPtr<FSGDTAOpenInstance> instance = InstanceHandle->GetInstance();
        if (instance.IsValid())
        {
            if (instance->GetEditedObject())
            {
                return instance->GetLoadedFileFormatVersion();
            }
        }
    }
    return LoadedFileFormatVersion;
}

void FSGDynamicTextAssetEditorToolkit::Internal_SetLoadedFileFormatVersion(const FSGDynamicTextAssetVersion& InVersion)
{
    LoadedFileFormatVersion = InVersion;
    if (!InstanceHandle.IsValid())
    {
        return;
    }

    const TSharedPtr<FSGDTAOpenInstance> instance = InstanceHandle->GetInstance();
    if (instance.IsValid())
    {
        instance->SetLoadedFileFormatVersion(InVersion);
    }
}

void FSGDynamicTextAssetEditorToolkit::Internal_SyncObjectFromInstance()
{
    if (!InstanceHandle.IsValid())
    {
        return;
    }

    const TSharedPtr<FSGDTAOpenInstance> instance = InstanceHandle->GetInstance();
    if (!instance.IsValid())
    {
        return;
    }

    UObject* object = instance->GetEditedObject();
    if (!object)
    {
        return;
    }

    if (EditedDynamicTextAssetStrong.Get() != object)
    {
        EditedDynamicTextAssetStrong.Reset(object);
    }
    EditedDynamicTextAsset = object;
    LoadedFileFormatVersion = instance->GetLoadedFileFormatVersion();
}

void FSGDynamicTextAssetEditorToolkit::Internal_HandleInstanceChanged(const FString& PathKey,
    ESGDTAOpenInstanceChange Change)
{
    if (!InstanceHandle.IsValid())
    {
        return;
    }
    if (PathKey != FilePath)
    {
        return;
    }

    const TSharedPtr<FSGDTAOpenInstance> instance = InstanceHandle->GetInstance();
    if (!instance.IsValid())
    {
        return;
    }
    if (instance->GetPathKey() != PathKey)
    {
        return;
    }

    if (Change == ESGDTAOpenInstanceChange::DirtyChanged)
    {
        // Mirror a flip made by another holder. This window's own flips already updated its flag.
        const bool bDirty = HasUnsavedChanges();
        if (bDirty == static_cast<bool>(bHasUnsavedChanges))
        {
            return;
        }
        bHasUnsavedChanges = bDirty;
        RegenerateMenusAndToolbars();
        return;
    }

    // This window's own reload rebinds itself once it knows the result.
    if (bApplyingOwnReload)
    {
        return;
    }

    // Another holder reloaded the shared entry; show the reloaded or replacement object.
    Internal_SyncObjectFromInstance();
    bHasUnsavedChanges = instance->IsDirty();
    if (DetailsView.IsValid())
    {
        DetailsView->SetObject(EditedDynamicTextAsset, /*bForceRefresh=*/true);
    }
    RefreshRawView();
    RegenerateMenusAndToolbars();
}

void FSGDynamicTextAssetEditorToolkit::Internal_HandleInstanceRenamed(const FString& OldPathKey,
    const FString& NewPathKey)
{
    if (!InstanceHandle.IsValid())
    {
        return;
    }
    if (FilePath != OldPathKey)
    {
        return;
    }

    const TSharedPtr<FSGDTAOpenInstance> instance = InstanceHandle->GetInstance();
    if (!instance.IsValid())
    {
        return;
    }
    if (instance->GetPathKey() != NewPathKey)
    {
        return;
    }

    // Move the window registration only when it is this window; a replacement keeps its own.
    const TSharedPtr<FSGDynamicTextAssetEditorToolkit> registeredToolkit = OPEN_EDITORS.FindRef(OldPathKey).Pin();
    if (registeredToolkit.Get() == this)
    {
        OPEN_EDITORS.Remove(OldPathKey);
        OPEN_EDITORS.Add(NewPathKey, registeredToolkit);
    }
    FilePath = NewPathKey;
}

void FSGDynamicTextAssetEditorToolkit::Internal_ForwardRegistryChange(const FString& PathKey,
    ESGDTAOpenInstanceChange Change)
{
    // Any change can drop or replace the entry the facade's last Find pinned, including drops when a
    // module unloads. Release it so the facade never keeps a dropped object, or its class, alive.
    DIRTY_OBJECT_CACHE.ResetView();

    if (Change != ESGDTAOpenInstanceChange::DirtyChanged)
    {
        return;
    }

    // The toolkit broadcasts its own changes at its own moments.
    if (DIRTY_FORWARD_SUPPRESSION_DEPTH > 0)
    {
        return;
    }

    OnDirtyStateChanged.Broadcast();
}

void FSGDynamicTextAssetEditorToolkit::Internal_HandleRegistryReset()
{
    // Reset drops every entry without a change notification, so release the facade's pinned lookup here.
    DIRTY_OBJECT_CACHE.ResetView();
}

void FSGDynamicTextAssetEditorToolkit::Internal_AddCachedDirtyEdit(const FString& PathKey, UObject* Object,
    const FSGDynamicTextAssetVersion& InLoadedFileFormatVersion)
{
    if (!Object)
    {
        return;
    }
    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        return;
    }

    FSGDTAOpenInstanceRegistry& registry = FSGDTAOpenInstanceRegistry::Get();
    const FString pathKey = FSGDTAOpenInstanceRegistry::MakePathKey(PathKey);
    FScopedDirtyForwardSuppression suppression;

    // Adding replaces whatever the path held, like a map insert.
    const TSharedPtr<FSGDTAOpenInstance> existing = registry.FindInstance(pathKey);
    if (existing.IsValid())
    {
        if (existing->GetEditedObject() != Object)
        {
            registry.NotifyDeleted(pathKey);
        }
    }

    const TSharedPtr<FSGDTAOpenInstanceHandle> handle = registry.Adopt(pathKey, Object, InLoadedFileFormatVersion);
    if (!handle.IsValid())
    {
        return;
    }

    const TSharedPtr<FSGDTAOpenInstance> instance = handle->GetInstance();
    if (instance.IsValid())
    {
        instance->SetLoadedFileFormatVersion(InLoadedFileFormatVersion);
        registry.MarkDirty(instance);
    }

    // Dirty with no holders: a closed window's cached edit.
    registry.Release(handle);
}

bool FSGDynamicTextAssetEditorToolkit::Internal_FindCachedDirtyEdit(const FString& PathKey,
    TStrongObjectPtr<UObject>& OutObject, FSGDynamicTextAssetVersion& OutVersion)
{
    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        return false;
    }

    const TSharedPtr<FSGDTAOpenInstance> instance =
        FSGDTAOpenInstanceRegistry::Get().FindInstance(FSGDTAOpenInstanceRegistry::MakePathKey(PathKey));
    if (!instance.IsValid())
    {
        return false;
    }
    if (!instance->IsDirty())
    {
        return false;
    }

    // A held entry belongs to an open window, not the closed window cache.
    if (instance->GetHolderCount() != 0)
    {
        return false;
    }

    UObject* object = instance->GetEditedObject();
    if (!object)
    {
        return false;
    }

    OutObject.Reset(object);
    OutVersion = instance->GetLoadedFileFormatVersion();
    return true;
}

int32 FSGDynamicTextAssetEditorToolkit::Internal_RemoveCachedDirtyEdit(const FString& PathKey)
{
    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        return 0;
    }

    FSGDTAOpenInstanceRegistry& registry = FSGDTAOpenInstanceRegistry::Get();
    const FString pathKey = FSGDTAOpenInstanceRegistry::MakePathKey(PathKey);
    const TSharedPtr<FSGDTAOpenInstance> instance = registry.FindInstance(pathKey);
    if (!instance.IsValid())
    {
        return 0;
    }

    // A held entry belongs to an open window, not the closed window cache.
    if (instance->GetHolderCount() != 0)
    {
        return 0;
    }

    FScopedDirtyForwardSuppression suppression;
    return registry.NotifyDeleted(pathKey) ? 1 : 0;
}

FText FSGDynamicTextAssetEditorToolkit::GetClassDisplayText() const
{
    if (EditedDynamicTextAsset)
    {
        return FText::FromString(EditedDynamicTextAsset->GetClass()->GetName());
    }
    return INVTEXT("Unknown");
}

FText FSGDynamicTextAssetEditorToolkit::GetRawText() const
{
    FText rawText = INVTEXT("");

    if (!FilePath.IsEmpty())
    {
        FString rawOutput;
        if (FSGDynamicTextAssetFileManager::ReadRawFileContents(FilePath, rawOutput))
        {
            rawText = FText::FromString(rawOutput);
        }
    }

    return rawText;
}

void FSGDynamicTextAssetEditorToolkit::OnClassLinkClicked()
{
    if (!EditedDynamicTextAsset)
    {
        return;
    }

    if (UClass* dataClass = EditedDynamicTextAsset->GetClass())
    {
        FString classHeaderPath;
        if (FSourceCodeNavigation::FindClassHeaderPath(dataClass, classHeaderPath))
        {
            FSourceCodeNavigation::OpenSourceFile(classHeaderPath);
        }
        else
        {
            UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
                TEXT("Could not find source file for class: %s"), *dataClass->GetName());
        }
    }
}

FReply FSGDynamicTextAssetEditorToolkit::OnCopyToClipboard(const FString& TextToCopy) const
{
    FPlatformApplicationMisc::ClipboardCopy(*TextToCopy);
    UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Copied to clipboard: %s"), *TextToCopy);
    return FReply::Handled();
}

void FSGDynamicTextAssetEditorToolkit::RefreshRawView()
{
    if (!RawView.IsValid())
    {
        return;
    }

    // Re-read the file from disk and update the text content
    RawView->SetRawText(GetRawText());

    // Update identity properties from the in-memory provider
    if (ISGDynamicTextAssetProvider* provider = Cast<ISGDynamicTextAssetProvider>(EditedDynamicTextAsset))
    {
        RawView->SetIdentityProperties(
            FText::FromString(provider->GetDynamicTextAssetId().ToString()),
            FText::FromString(provider->GetUserFacingId()),
            FText::FromString(provider->GetVersion().ToString()));
    }
}
