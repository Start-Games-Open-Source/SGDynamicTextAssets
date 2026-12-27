// Copyright Start Games, Inc. All Rights Reserved.

#include "SGDTAScanSubsystem.h"

#include "Async/Async.h"
#include "Editor.h"
#include "Management/SGDTAExtenderManifest.h"
#include "Management/SGDTASerializerExtenderRegistry.h"
#include "Management/SGDTAFileManager.h"
#include "Management/SGDTAManifestSavePolicy.h"
#include "Management/SGDynamicTextAssetFileInfo.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Serialization/AssetBundleExtenders/SGDTAAssetBundleExtender.h"
#include "Serialization/SGDTASerializer.h"
#include "SGDTAEditorLogs.h"
#include "SGDTATickerSubsystem.h"
#include "Statics/SGDTAConstants.h"
#include "Utilities/SGDTAScanPriorities.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"

void USGDynamicTextAssetScanSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	Collection.InitializeDependency<USGDynamicTextAssetTickerSubsystem>();

	bScanningInProgress = false;
	bForceFullRescan = false;
	bHasCompletedProjectInfoScan = false;

	// Load project manifest from disk
	ProjectManifestPath = FSGDTAProjectManifest::GetDefaultManifestPath();
	ProjectManifest.LoadFromFile(ProjectManifestPath);

	// Check organization version and migrate if needed. A manifest file that cannot be used is left alone, and a process
	// that may not save manifests works with what is on disk.
	const bool bIsOutdated = !ProjectManifest.IsLoaded() || !ProjectManifest.IsCurrentVersion();
	const bool bCanMigrate = !ProjectManifest.IsUnusable() && FSGDTAManifestSavePolicy::CanSaveManifests();
	if (bIsOutdated && bCanMigrate)
	{
		const int32 loadedVersion = ProjectManifest.GetOrganizationVersion();
		UE_LOG(LogSGDynamicTextAssetsEditor, Log,
			TEXT("Project manifest organizationVersion %d != current %d, running migration"),
			loadedVersion, FSGDTAProjectManifest::CURRENT_ORGANIZATION_VERSION);

		if (loadedVersion < 1)
		{
			MigrateOrganizationV0ToV1();
		}

		ProjectManifest.SetOrganizationVersion(FSGDTAProjectManifest::CURRENT_ORGANIZATION_VERSION);
		ProjectManifest.SaveToFile(ProjectManifestPath);
	}

	// Register the built-in extender discovery scan phase
	FSGDynamicTextAssetScanPhase extenderDiscoveryPhase;
	extenderDiscoveryPhase.PhaseId = FName(TEXT("ExtenderDiscovery"));
	extenderDiscoveryPhase.DisplayName = INVTEXT("Extender Discovery");
	extenderDiscoveryPhase.Priority = SGDynamicTextAssetScanPriorities::EXTENDER_DISCOVERY;
	extenderDiscoveryPhase.SetupPhase = [this]() { SetupExtenderDiscoveryPhase(); };
	extenderDiscoveryPhase.ProcessOneItem = [this]() { return ProcessOneExtenderDiscoveryItem(); };
	extenderDiscoveryPhase.OnPhaseComplete = [this]() { OnExtenderDiscoveryPhaseComplete(); };
	extenderDiscoveryPhase.GetRemainingCount = [this]() { return PendingExtenderClasses.Num(); };
	RegisterScanPhase(extenderDiscoveryPhase);

	// Register the built-in project info scan phase
	FSGDynamicTextAssetScanPhase projectInfoPhase;
	projectInfoPhase.PhaseId = FName(TEXT("ProjectInfo"));
	projectInfoPhase.DisplayName = INVTEXT("Project Info");
	projectInfoPhase.Priority = SGDynamicTextAssetScanPriorities::PROJECT_INFO;
	projectInfoPhase.SetupPhase = [this]() { SetupProjectInfoPhase(); };
	projectInfoPhase.ProcessOneItem = [this]() { return ProcessOneProjectInfoItem(); };
	projectInfoPhase.OnPhaseComplete = [this]() { OnProjectInfoPhaseComplete(); };
	projectInfoPhase.GetRemainingCount = [this]() { return PendingProjectInfoFiles.Num(); };
	RegisterScanPhase(projectInfoPhase);

	// Keep per-file format version tracking keyed to the current path when files are renamed or converted
	FileChangedDelegateHandle = FSGDynamicTextAssetFileManager::ON_FILE_CHANGED.AddUObject(
		this, &USGDynamicTextAssetScanSubsystem::HandleDTAFileChanged);

	UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("USGDynamicTextAssetScanSubsystem initialized"));
}

void USGDynamicTextAssetScanSubsystem::Deinitialize()
{
	FSGDynamicTextAssetFileManager::ON_FILE_CHANGED.Remove(FileChangedDelegateHandle);
	FileChangedDelegateHandle.Reset();
	{
		FScopeLock lock(&PendingRenameLock);
		PendingRenameSourcePaths.Empty();
	}

	RegisteredPhases.Empty();
	DiscoveredDTAFiles.Empty();
	PendingExtenderClasses.Empty();
	PendingProjectInfoFiles.Empty();
	PendingProjectInfoChangePaths.Empty();

	// Unbind from ticker subsystem
	if (AllWorkCompleteDelegateHandle.IsValid())
	{
		if (USGDynamicTextAssetTickerSubsystem* tickerSubsystem = GEditor->GetEditorSubsystem<USGDynamicTextAssetTickerSubsystem>())
		{
			tickerSubsystem->OnAllWorkComplete.Remove(AllWorkCompleteDelegateHandle);
		}
		AllWorkCompleteDelegateHandle.Reset();
	}

	bScanningInProgress = false;

	Super::Deinitialize();
}

void USGDynamicTextAssetScanSubsystem::RegisterScanPhase(const FSGDynamicTextAssetScanPhase& Phase)
{
	if (!Phase.PhaseId.IsValid())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("USGDynamicTextAssetScanSubsystem::RegisterScanPhase: Phase has invalid PhaseId, ignoring"));
		return;
	}

	// Replace existing phase with same ID
	RegisteredPhases.RemoveAll([&Phase](const FSGDynamicTextAssetScanPhase& Existing)
	{
		return Existing.PhaseId == Phase.PhaseId;
	});

	RegisteredPhases.Add(Phase);

	UE_LOG(LogSGDynamicTextAssetsEditor, Verbose,
		TEXT("USGDynamicTextAssetScanSubsystem: Registered scan phase '%s' (Priority=%d)"),
		*Phase.PhaseId.ToString(), Phase.Priority);
}

void USGDynamicTextAssetScanSubsystem::UnregisterScanPhase(FName PhaseId)
{
	RegisteredPhases.RemoveAll([PhaseId](const FSGDynamicTextAssetScanPhase& Phase)
	{
		return Phase.PhaseId == PhaseId;
	});
}

void USGDynamicTextAssetScanSubsystem::StartScan(uint8 bInForceFullRescan)
{
	if (bScanningInProgress)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Verbose,
			TEXT("USGDynamicTextAssetScanSubsystem::StartScan: Scan already in progress, ignoring"));
		return;
	}

	USGDynamicTextAssetTickerSubsystem* tickerSubsystem = GEditor->GetEditorSubsystem<USGDynamicTextAssetTickerSubsystem>();
	if (!tickerSubsystem)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error,
			TEXT("USGDynamicTextAssetScanSubsystem::StartScan: Ticker subsystem not available"));
		return;
	}

	if (RegisteredPhases.IsEmpty())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Verbose,
			TEXT("USGDynamicTextAssetScanSubsystem::StartScan: No phases registered, nothing to do"));
		return;
	}

	bScanningInProgress = true;
	bForceFullRescan = bInForceFullRescan;

	// Discover all DTA files once, shared across phases
	DiscoveredDTAFiles.Empty();
	FSGDynamicTextAssetFileManager::FindAllDynamicTextAssetFiles(DiscoveredDTAFiles);

	UE_LOG(LogSGDynamicTextAssetsEditor, Log,
		TEXT("USGDynamicTextAssetScanSubsystem: Starting scan with %d phases, %d DTA files discovered"),
		RegisteredPhases.Num(), DiscoveredDTAFiles.Num());

	// Bind completion callback
	if (!AllWorkCompleteDelegateHandle.IsValid())
	{
		AllWorkCompleteDelegateHandle = tickerSubsystem->OnAllWorkComplete.AddUObject(
			this, &USGDynamicTextAssetScanSubsystem::OnTickerAllWorkComplete);
	}

	// Queue each registered phase as a ticker work item
	for (const FSGDynamicTextAssetScanPhase& phase : RegisteredPhases)
	{
		tickerSubsystem->QueueWork(ConvertPhaseToWorkItem(phase));
	}

	tickerSubsystem->StartProcessing();
}

bool USGDynamicTextAssetScanSubsystem::IsScanningInProgress() const
{
	return bScanningInProgress;
}

FSGDTAProjectManifest& USGDynamicTextAssetScanSubsystem::GetProjectManifest()
{
	return ProjectManifest;
}

const FSGDTAProjectManifest& USGDynamicTextAssetScanSubsystem::GetProjectManifest() const
{
	return ProjectManifest;
}

void USGDynamicTextAssetScanSubsystem::UpdateProjectInfoForFile(const FString& FilePath, const FSGDTASerializerFormat& SerializerFormat, const FSGDynamicTextAssetVersion& FileFormatVersion)
{
	ProjectManifest.RecordFileVersion(FilePath, SerializerFormat, FileFormatVersion);
	ProjectManifest.SaveToFile(ProjectManifestPath);
}

void USGDynamicTextAssetScanSubsystem::UpdateProjectInfoForFile(const FSGDTASerializerFormat& SerializerFormat, const FSGDynamicTextAssetVersion& FileFormatVersion)
{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
	ProjectManifest.RecordFileVersion(SerializerFormat, FileFormatVersion);
PRAGMA_ENABLE_DEPRECATION_WARNINGS
	ProjectManifest.SaveToFile(ProjectManifestPath);
}

const TArray<FString>& USGDynamicTextAssetScanSubsystem::GetDiscoveredDTAFiles() const
{
	return DiscoveredDTAFiles;
}

void USGDynamicTextAssetScanSubsystem::HandleDTAFileChanged(ESGDynamicTextAssetFileChangeKind Kind, const FString& FilePath, const FGuid& Guid)
{
	if (Kind == ESGDynamicTextAssetFileChangeKind::Renamed)
	{
		// Without a GUID the two broadcasts cannot be paired; the next full scan corrects the counts
		if (!Guid.IsValid())
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Verbose,
				TEXT("USGDynamicTextAssetScanSubsystem::HandleDTAFileChanged: Renamed FilePath(%s) has no GUID, skipping tracking update"), *FilePath);
			return;
		}

		// Rename and convert broadcast the old path first, then the new path, with the same GUID
		FString oldFilePath;
		{
			FScopeLock lock(&PendingRenameLock);
			if (!PendingRenameSourcePaths.RemoveAndCopyValue(Guid, oldFilePath))
			{
				PendingRenameSourcePaths.Add(Guid, FilePath);
				return;
			}
		}

		// The broadcast can come from any thread; the manifest is game-thread-only
		if (!IsInGameThread())
		{
			TWeakObjectPtr<USGDynamicTextAssetScanSubsystem> weakThis(this);
			const FString newFilePath = FilePath;
			AsyncTask(ENamedThreads::GameThread, [weakThis, oldFilePath, newFilePath]()
			{
				if (USGDynamicTextAssetScanSubsystem* scanSubsystem = weakThis.Get())
				{
					scanSubsystem->ProcessRenamedFileOnGameThread(oldFilePath, newFilePath);
				}
			});

			return;
		}

		ProcessRenamedFileOnGameThread(oldFilePath, FilePath);
		return;
	}

	// Non-rename events are path-based; their GUID is not needed for manifest tracking.
	if (!IsInGameThread())
	{
		TWeakObjectPtr<USGDynamicTextAssetScanSubsystem> weakThis(this);
		const FString changedFilePath = FilePath;
		AsyncTask(ENamedThreads::GameThread, [weakThis, Kind, changedFilePath]()
		{
			if (USGDynamicTextAssetScanSubsystem* scanSubsystem = weakThis.Get())
			{
				scanSubsystem->ProcessFileChangeOnGameThread(Kind, changedFilePath);
			}
		});
		return;
	}

	ProcessFileChangeOnGameThread(Kind, FilePath);
}

void USGDynamicTextAssetScanSubsystem::ProcessFileChangeOnGameThread(ESGDynamicTextAssetFileChangeKind Kind, const FString& FilePath)
{
	// Incremental counts must cover the same directory as the startup discovery pass.
	const FString sourceRoot = FPaths::ConvertRelativePathToFull(FSGDynamicTextAssetFileManager::GetDynamicTextAssetsRootPath());
	if (!FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(FilePath), sourceRoot))
	{
		return;
	}

	if (bScanningInProgress)
	{
		QueuePendingProjectInfoChangePath(FilePath);
		return;
	}
	if (!bHasCompletedProjectInfoScan)
	{
		QueuePendingProjectInfoChangePath(FilePath);
		return;
	}

	switch (Kind)
	{
	case ESGDynamicTextAssetFileChangeKind::Created:
	case ESGDynamicTextAssetFileChangeKind::Modified:
	case ESGDynamicTextAssetFileChangeKind::Deleted:
		break;
	case ESGDynamicTextAssetFileChangeKind::Renamed:
	default:
		return;
	}

	// Event order is not reliable when broadcasts arrive off-thread. Reconcile from the
	// path's current disk state so a delayed delete cannot remove a recreated file.
	if (ReconcileFilePath(ProjectManifest, FilePath))
	{
		ProjectManifest.SaveToFile(ProjectManifestPath);
	}
}

bool USGDynamicTextAssetScanSubsystem::ReconcileFilePath(
	FSGDTAProjectManifest& Manifest, const FString& FilePath)
{
	const FSGDynamicTextAssetFileInfo fileInfo = FSGDynamicTextAssetFileManager::TryExtractFileInfoFromFile(FilePath);
	if (fileInfo.bIsValid && fileInfo.SerializerFormat.IsValid())
	{
		return Manifest.RecordFileVersionIfChanged(FilePath, fileInfo.SerializerFormat, fileInfo.FileFormatVersion);
	}

	return Manifest.RemoveTrackedFile(FilePath);
}

void USGDynamicTextAssetScanSubsystem::ReconcilePendingProjectInfoChanges()
{
	for (const FString& pendingPath : PendingProjectInfoChangePaths)
	{
		ReconcileFilePath(ProjectManifest, pendingPath);
	}

	PendingProjectInfoChangePaths.Empty();
}

void USGDynamicTextAssetScanSubsystem::QueuePendingProjectInfoChangePath(const FString& FilePath)
{
	for (const FString& pendingPath : PendingProjectInfoChangePaths)
	{
		if (FPaths::IsSamePath(pendingPath, FilePath))
		{
			return;
		}
	}

	PendingProjectInfoChangePaths.Add(FilePath);
}

bool USGDynamicTextAssetScanSubsystem::RemovePendingProjectInfoChangePath(const FString& FilePath)
{
	const int32 removedCount = PendingProjectInfoChangePaths.RemoveAll(
		[&FilePath](const FString& pendingPath)
		{
			return FPaths::IsSamePath(pendingPath, FilePath);
		});

	return removedCount > 0;
}

void USGDynamicTextAssetScanSubsystem::ProcessRenamedFileOnGameThread(const FString& OldFilePath, const FString& NewFilePath)
{
	const bool bWasTracked = ProjectManifest.RenameTrackedFile(OldFilePath, NewFilePath);
	const FString sourceRoot = FPaths::ConvertRelativePathToFull(
		FSGDynamicTextAssetFileManager::GetDynamicTextAssetsRootPath());
	const FString oldFullPath = FPaths::ConvertRelativePathToFull(OldFilePath);
	const FString newFullPath = FPaths::ConvertRelativePathToFull(NewFilePath);
	const bool bOldPathUnderSourceRoot = FPaths::IsUnderDirectory(oldFullPath, sourceRoot);
	const bool bNewPathUnderSourceRoot = FPaths::IsUnderDirectory(newFullPath, sourceRoot);

	if (bScanningInProgress || !bHasCompletedProjectInfoScan)
	{
		if (bOldPathUnderSourceRoot)
		{
			QueuePendingProjectInfoChangePath(OldFilePath);
		}

		if (bNewPathUnderSourceRoot)
		{
			QueuePendingProjectInfoChangePath(NewFilePath);
		}
	}

	if (bWasTracked)
	{
		// A format conversion changes the serializer, so refresh the moved contribution from the new file's header
		const FSGDynamicTextAssetFileInfo fileInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(NewFilePath);
		if (fileInfo.bIsValid && fileInfo.SerializerFormat.IsValid())
		{
			ProjectManifest.RecordFileVersion(NewFilePath, fileInfo.SerializerFormat, fileInfo.FileFormatVersion);
		}
	}

	if (bScanningInProgress || !bHasCompletedProjectInfoScan)
	{
		if (bWasTracked)
		{
			ProjectManifest.SaveToFile(ProjectManifestPath);
		}

		return;
	}

	// Reconcile both paths from disk. A delayed rename callback may arrive after the scan,
	// or the old path may already have been recreated with a different file.
	bool bManifestChanged = bWasTracked;
	if (bOldPathUnderSourceRoot)
	{
		bManifestChanged |= ReconcileFilePath(ProjectManifest, OldFilePath);
	}

	if (bNewPathUnderSourceRoot)
	{
		bManifestChanged |= ReconcileFilePath(ProjectManifest, NewFilePath);
	}

	if (bManifestChanged)
	{
		ProjectManifest.SaveToFile(ProjectManifestPath);
	}
}

FSGDTATickerWorkItem USGDynamicTextAssetScanSubsystem::ConvertPhaseToWorkItem(const FSGDynamicTextAssetScanPhase& Phase) const
{
	FSGDTATickerWorkItem workItem;
	workItem.WorkId = Phase.PhaseId;
	workItem.DisplayName = Phase.DisplayName;
	workItem.Priority = Phase.Priority;

	// Wrap SetupPhase to return remaining count
	workItem.Setup = [setupFunction = Phase.SetupPhase, remainingFunction = Phase.GetRemainingCount]()
	{
		if (setupFunction)
		{
			setupFunction();
		}
		return remainingFunction ? remainingFunction() : 0;
	};

	workItem.ProcessOne = Phase.ProcessOneItem;
	workItem.OnComplete = Phase.OnPhaseComplete;
	workItem.GetRemainingCount = Phase.GetRemainingCount;

	return workItem;
}

void USGDynamicTextAssetScanSubsystem::OnTickerAllWorkComplete()
{
	bScanningInProgress = false;
	bHasCompletedProjectInfoScan = true;
	ReconcilePendingProjectInfoChanges();
	DiscoveredDTAFiles.Empty();

	UpdateProjectManifestFileLists();

	UE_LOG(LogSGDynamicTextAssetsEditor, Log,
		TEXT("USGDynamicTextAssetScanSubsystem: All scan phases complete"));

	OnScanComplete.Broadcast();
}

void USGDynamicTextAssetScanSubsystem::SetupExtenderDiscoveryPhase()
{
	PendingExtenderClasses.Empty();

	TArray<UClass*> derivedClasses;
	GetDerivedClasses(USGDTAAssetBundleExtender::StaticClass(), derivedClasses);

	for (UClass* derivedClass : derivedClasses)
	{
		if (derivedClass && !derivedClass->HasAnyClassFlags(CLASS_Abstract))
		{
			PendingExtenderClasses.Add(derivedClass);
		}
	}

	UE_LOG(LogSGDynamicTextAssetsEditor, Log,
		TEXT("ExtenderDiscovery: Found %d non-abstract extender classes to process"),
		PendingExtenderClasses.Num());
}

bool USGDynamicTextAssetScanSubsystem::ProcessOneExtenderDiscoveryItem()
{
	if (PendingExtenderClasses.IsEmpty())
	{
		return false;
	}

	UClass* extenderClass = PendingExtenderClasses.Pop(EAllowShrinking::No);
	if (!extenderClass)
	{
		return PendingExtenderClasses.Num() > 0;
	}

	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	if (!registry)
	{
		return PendingExtenderClasses.Num() > 0;
	}

	TSharedPtr<FSGDTAExtenderManifest> manifest = registry->GetExtenderRegistry().GetOrCreateManifest(
		SGDynamicTextAssetConstants::ASSET_BUNDLE_EXTENDER_FRAMEWORK_KEY);
	if (!manifest.IsValid())
	{
		return PendingExtenderClasses.Num() > 0;
	}

	// The extenders of a manifest that cannot be used get no new ClassId until its file is repaired
	if (manifest->IsUnusable())
	{
		return PendingExtenderClasses.Num() > 0;
	}

	const FString className = extenderClass->GetName();
	const FSoftObjectPath classPath(extenderClass);
	const FString classPathStr = classPath.ToString();

	if (const FSGDTASerializerExtenderRegistryEntry* existing = manifest->FindByClassName(className))
	{
		// Verify class path is current, update if stale
		if (existing->Class.ToString() != classPathStr)
		{
			manifest->AddExtender(existing->ExtenderId, TSoftClassPtr<UObject>(classPath));
			UE_LOG(LogSGDynamicTextAssetsEditor, Log,
				TEXT("ExtenderDiscovery: Updated classPath for '%s'"), *className);
		}
	}
	else
	{
		// New extender class discovered
		FSGDTAClassId newId = FSGDTAClassId::NewGeneratedId();
		manifest->AddExtender(newId, TSoftClassPtr<UObject>(classPath));
		UE_LOG(LogSGDynamicTextAssetsEditor, Log,
			TEXT("ExtenderDiscovery: Discovered new extender '%s', assigned ClassId(%s)"),
			*className, *newId.ToString());
	}

	return PendingExtenderClasses.Num() > 0;
}

void USGDynamicTextAssetScanSubsystem::OnExtenderDiscoveryPhaseComplete()
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	if (!registry)
	{
		return;
	}

	// Save manifest if new extenders were discovered
	if (registry->GetExtenderRegistry().HasAnyDirty())
	{
		const FString directory = FSGDynamicTextAssetFileManager::GetSerializerExtendersPath();
		registry->GetExtenderRegistry().SaveAllManifests(directory);
	}

	UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("ExtenderDiscovery: Phase complete"));
}

void USGDynamicTextAssetScanSubsystem::SetupProjectInfoPhase()
{
	ProjectManifest.ResetFormatVersionData();
	PendingProjectInfoFiles = DiscoveredDTAFiles;

	UE_LOG(LogSGDynamicTextAssetsEditor, Verbose,
		TEXT("USGDynamicTextAssetScanSubsystem: Project info phase setup, %d files to scan"),
		PendingProjectInfoFiles.Num());
}

bool USGDynamicTextAssetScanSubsystem::ProcessOneProjectInfoItem()
{
	if (PendingProjectInfoFiles.IsEmpty())
	{
		return false;
	}

	const FString filePath = PendingProjectInfoFiles.Pop(EAllowShrinking::No);
	const FSGDynamicTextAssetFileInfo fileInfo = FSGDynamicTextAssetFileManager::TryExtractFileInfoFromFile(filePath);

	if (fileInfo.bIsValid && fileInfo.SerializerFormat.IsValid())
	{
		ProjectManifest.RecordFileVersion(filePath, fileInfo.SerializerFormat, fileInfo.FileFormatVersion);
	}

	return !PendingProjectInfoFiles.IsEmpty();
}

void USGDynamicTextAssetScanSubsystem::OnProjectInfoPhaseComplete()
{
	ReconcilePendingProjectInfoChanges();
	bHasCompletedProjectInfoScan = true;
	ProjectManifest.PopulateCurrentSerializerVersions();
	ProjectManifest.SaveToFile(ProjectManifestPath);

	UE_LOG(LogSGDynamicTextAssetsEditor, Log,
		TEXT("USGDynamicTextAssetScanSubsystem: Project info phase complete, cache saved"));

	OnFormatVersionScanComplete.Broadcast();
}

void USGDynamicTextAssetScanSubsystem::UpdateProjectManifestFileLists()
{
	// Scan TypeManifests directory
	const FString typeManifestsDir = FPaths::Combine(
		FSGDynamicTextAssetFileManager::GetInternalFilesRootPath(), TEXT("TypeManifests"));
	TArray<FString> typeManifestFiles;
	IFileManager::Get().FindFiles(typeManifestFiles,
		*FPaths::Combine(typeManifestsDir, TEXT("*_TypeManifest.json")), true, false);

	TArray<FString> typeManifestRelPaths;
	for (const FString& filename : typeManifestFiles)
	{
		typeManifestRelPaths.Add(FString::Printf(TEXT("TypeManifests/%s"), *filename));
	}
	ProjectManifest.SetTypeManifestPaths(typeManifestRelPaths);

	// Scan SerializerExtenders directory
	const FString extendersDir = FSGDynamicTextAssetFileManager::GetSerializerExtendersPath();
	TArray<FString> extenderFiles;
	IFileManager::Get().FindFiles(extenderFiles,
		*FPaths::Combine(extendersDir, TEXT("*.dta.json")), true, false);

	TArray<FString> extenderRelPaths;
	for (const FString& filename : extenderFiles)
	{
		extenderRelPaths.Add(FString::Printf(TEXT("SerializerExtenders/%s"), *filename));
	}
	ProjectManifest.SetExtenderManifestPaths(extenderRelPaths);

	// Save updated manifest
	ProjectManifest.SaveToFile(ProjectManifestPath);
}

void USGDynamicTextAssetScanSubsystem::MigrateOrganizationV0ToV1()
{
	UE_LOG(LogSGDynamicTextAssetsEditor, Log,
		TEXT("MigrateOrganizationV0ToV1: Starting organization migration from v0 to v1"));

	// Move type manifests from Content/SGDynamicTextAssets/ to Content/_SGDynamicTextAssets/TypeManifests/
	const FString oldRoot = FSGDynamicTextAssetFileManager::GetDynamicTextAssetsRootPath();
	const FString newTypeManifestsDir = FPaths::Combine(
		FSGDynamicTextAssetFileManager::GetInternalFilesRootPath(), TEXT("TypeManifests"));

	// Ensure destination directory exists
	IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
	platformFile.CreateDirectoryTree(*newTypeManifestsDir);

	// Find all type manifests recursively in the old location
	TArray<FString> foundFiles;
	IFileManager::Get().FindFilesRecursive(foundFiles, *oldRoot, TEXT("*_TypeManifest.json"), true, false);

	int32 movedCount = 0;
	for (const FString& oldFilePath : foundFiles)
	{
		// Skip files already in _SGDynamicTextAssets (already migrated)
		if (oldFilePath.Contains(TEXT("_SGDynamicTextAssets")))
		{
			continue;
		}

		const FString filename = FPaths::GetCleanFilename(oldFilePath);
		const FString newFilePath = FPaths::Combine(newTypeManifestsDir, filename);

		// Skip if destination already exists
		if (platformFile.FileExists(*newFilePath))
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Log,
				TEXT("MigrateOrganizationV0ToV1: Skipping '%s' (destination already exists)"), *filename);
			continue;
		}

		if (platformFile.MoveFile(*newFilePath, *oldFilePath))
		{
			movedCount++;
			UE_LOG(LogSGDynamicTextAssetsEditor, Log,
				TEXT("MigrateOrganizationV0ToV1: Moved '%s' to TypeManifests/"), *filename);
		}
		else
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
				TEXT("MigrateOrganizationV0ToV1: Failed to move '%s'"), *oldFilePath);
		}
	}

	UE_LOG(LogSGDynamicTextAssetsEditor, Log,
		TEXT("MigrateOrganizationV0ToV1: Migration complete (%d files moved)"), movedCount);
}
