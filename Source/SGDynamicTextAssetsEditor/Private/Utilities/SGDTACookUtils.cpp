// Copyright Start Games, Inc. All Rights Reserved.

#include "Utilities/SGDTACookUtils.h"

#include "SGDTAEditorLogs.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "Management/SGDTACookManifest.h"
#include "Management/SGDTACookManifestBinaryHeader.h"
#include "Management/SGDTAFileManager.h"
#include "Statics/SGDTAConstants.h"
#include "Management/SGDynamicTextAssetFileInfo.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Management/SGDTASerializerExtenderRegistry.h"
#include "Management/SGDTATypeManifest.h"
#include "Serialization/SGDTABinaryEncodeParams.h"
#include "Serialization/SGDTABinarySerializer.h"
#include "Serialization/SGDTASerializer.h"
#include "Settings/SGDTASettings.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/DataValidation.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Core/SGDynamicTextAsset.h"
#include "Core/SGDynamicTextAssetBundleData.h"
#include "Utilities/SGDTAValidationBridge.h"

bool FSGDynamicTextAssetCookUtils::CleanCookedDirectory()
{
	return CleanCookedDirectory(GetCookedOutputRootPath());
}

bool FSGDynamicTextAssetCookUtils::CleanCookedDirectory(const FString& OutputDirectory)
{
	FString protectedReason;
	if (IsProtectedCleanTarget(OutputDirectory, protectedReason))
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error,
			TEXT("FSGDynamicTextAssetCookUtils::CleanCookedDirectory: Refusing to clean OutputDirectory(%s) because %s. Nothing was deleted."),
			*OutputDirectory, *protectedReason);
		return false;
	}

	const FString& cookedDir = OutputDirectory;
	IFileManager& fileManager = IFileManager::Get();

	// If the directory doesn't exist, it's already clean
	if (!fileManager.DirectoryExists(*cookedDir))
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("FSGDynamicTextAssetCookUtils: Cooked directory does not exist, nothing to clean: %s"), *cookedDir);
		return true;
	}

	// Collect .dta.bin files from root (individual cooked DTAs)
	TArray<FString> binFiles;
	fileManager.FindFiles(binFiles, *FPaths::Combine(cookedDir, TEXT("*") + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION), true, false);

	int32 deletedCount = 0;
	bool bAllDeleted = true;

	// Delete .dta.bin files from root
	for (const FString& binFile : binFiles)
	{
		FString fullPath = FPaths::Combine(cookedDir, binFile);
		if (fileManager.Delete(*fullPath))
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Verbose, TEXT("  Deleted: %s"), *binFile);
			deletedCount++;
		}
		else
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("FSGDynamicTextAssetCookUtils::CleanCookedDirectory: Failed to delete File(%s)"), *fullPath);
			bAllDeleted = false;
		}
	}

	// Delete _Generated/ subdirectory (manifest, extenders, type manifests)
	FString generatedDir = FPaths::Combine(cookedDir, TEXT("_Generated"));
	if (fileManager.DirectoryExists(*generatedDir))
	{
		if (fileManager.DeleteDirectory(*generatedDir, false, true))
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Verbose, TEXT("  Deleted _Generated/ directory and contents"));
		}
		else
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("FSGDynamicTextAssetCookUtils::CleanCookedDirectory: Failed to delete GeneratedDirectory(%s)"), *generatedDir);
			bAllDeleted = false;
		}
	}

	// Remove the directory itself only if nothing else is left in it
	fileManager.DeleteDirectory(*cookedDir);

	if (bAllDeleted)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("FSGDynamicTextAssetCookUtils::CleanCookedDirectory: Cleaned OutputDirectory(%s), DeletedCount(%d)"), *cookedDir, deletedCount);
	}
	else
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDynamicTextAssetCookUtils::CleanCookedDirectory: Clean of OutputDirectory(%s) is incomplete, DeletedCount(%d); see the errors above"),
			*cookedDir, deletedCount);
	}

	return bAllDeleted;
}

namespace
{
bool Internal_ValidateDynamicTextAssetFile(
	const FString& FilePath,
	TArray<FString>& OutErrors,
	const EDataValidationUsecase* Usecase)
{
	OutErrors.Reset();

	TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForFile(FilePath);
	if (!serializer.IsValid())
	{
		OutErrors.Add(FString::Printf(TEXT("No registered serializer found for file: %s"), *FilePath));
		return false;
	}

	// Read file contents
	FString fileContents;
	if (!FSGDynamicTextAssetFileManager::ReadRawFileContents(FilePath, fileContents))
	{
		OutErrors.Add(FString::Printf(TEXT("Failed to read file: %s"), *FilePath));
		return false;
	}

	// Validate structure
	FString structureError;
	if (!serializer->ValidateStructure(fileContents, structureError))
	{
		OutErrors.Add(FString::Printf(TEXT("Invalid file structure: %s"), *structureError));
		return false;
	}

	// Extract file information
	FSGDynamicTextAssetFileInfo fileInfo;
	if (!serializer->ExtractFileInfo(fileContents, fileInfo))
	{
		OutErrors.Add(TEXT("Failed to extract file information"));
	}
	else
	{
		if (!fileInfo.Id.IsValid())
		{
			OutErrors.Add(TEXT("ID is not valid"));
		}
		if (fileInfo.ClassName.IsEmpty())
		{
			if (fileInfo.AssetTypeId.IsValid())
			{
				// The serializers leave ClassName empty when a well-formed TypeId is not in any type manifest
				OutErrors.Add(FString::Printf(
					TEXT("The %s field value '%s' does not resolve to a registered DTA class (the class may be deleted, renamed, deprecated or hidden, or its module is not loaded)"),
					*ISGDynamicTextAssetSerializer::KEY_TYPE, *fileInfo.AssetTypeId.ToString()));
			}
			else
			{
				OutErrors.Add(FString::Printf(TEXT("Empty %s field"), *ISGDynamicTextAssetSerializer::KEY_TYPE));
			}
		}
		if (!fileInfo.Version.IsValid())
		{
			OutErrors.Add(FString::Printf(TEXT("Empty %s field"), *ISGDynamicTextAssetSerializer::KEY_VERSION));
		}
	}

    // Attempt to instantiate and deep validate if basic structure holds
    if (OutErrors.IsEmpty())
    {
        UClass* actualClass = FindFirstObject<UClass>(*fileInfo.ClassName, EFindFirstObjectOptions::EnsureIfAmbiguous);
        if (!actualClass)
        {
            OutErrors.Add(FString::Printf(TEXT("Failed to find UClass for type: %s"), *fileInfo.ClassName));
        }
        else
        {
            TScriptInterface<ISGDynamicTextAssetProvider> tempObject = NewObject<UObject>(GetTransientPackage(), actualClass);
            if (!tempObject)
            {
                OutErrors.Add(FString::Printf(TEXT("Failed to instantiate UClass: %s"), *fileInfo.ClassName));
            }
            else
            {
                bool bMigrated;
                if (!serializer->DeserializeProvider(fileContents, tempObject.GetInterface(), bMigrated))
                {
                    OutErrors.Add(TEXT("Failed to deserialize properties into object provider"));
                }
                else
                {
                    FSGDynamicTextAssetValidationResult validationResult;
                    const bool bValidationPassed = Usecase == nullptr
                        ? tempObject->Native_ValidateDynamicTextAsset(validationResult)
                        : FSGDTAValidationBridge::Validate(tempObject.GetObject(), *Usecase, validationResult);
                    if (!bValidationPassed)
                    {
                        OutErrors.Add(validationResult.ToFormattedString());
                    }
                }
            }
        }
    }

	return OutErrors.IsEmpty();
}
}

bool FSGDynamicTextAssetCookUtils::ValidateDynamicTextAssetFile(const FString& FilePath, TArray<FString>& OutErrors)
{
	return Internal_ValidateDynamicTextAssetFile(FilePath, OutErrors, nullptr);
}

bool FSGDynamicTextAssetCookUtils::ValidateDynamicTextAssetFile(
	const FString& FilePath,
	TArray<FString>& OutErrors,
	EDataValidationUsecase Usecase)
{
	return Internal_ValidateDynamicTextAssetFile(FilePath, OutErrors, &Usecase);
}

bool FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFile(
	const FString& JsonFilePath,
	const FString& OutputDirectory,
	ESGDynamicTextAssetCompressionMethod CompressionMethod,
	FSGDynamicTextAssetCookManifest& OutManifest)
{
	TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForFile(JsonFilePath);
	if (!serializer.IsValid())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("FSGDynamicTextAssetCookUtils: No serializer found for: %s"), *JsonFilePath);
		return false;
	}

	// Read file
	FString fileContents;
	if (!FSGDynamicTextAssetFileManager::ReadRawFileContents(JsonFilePath, fileContents))
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("FSGDynamicTextAssetCookUtils: Failed to read file: %s"), *JsonFilePath);
		return false;
	}

	// Extract file information
	FSGDynamicTextAssetFileInfo cookFileInfo;
	if (!serializer->ExtractFileInfo(fileContents, cookFileInfo) || !cookFileInfo.Id.IsValid())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("FSGDynamicTextAssetCookUtils: Failed to extract file info or ID from: %s"), *JsonFilePath);
		return false;
	}

	if (cookFileInfo.ClassName.IsEmpty())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("FSGDynamicTextAssetCookUtils: Failed to extract ClassName from: %s"), *JsonFilePath);
		return false;
	}

	if (cookFileInfo.UserFacingId.IsEmpty())
	{
		cookFileInfo.UserFacingId = FSGDynamicTextAssetFileManager::ExtractUserFacingIdFromPath(JsonFilePath);
	}

	// Build flat ID-named output path: {OutputDirectory}/{Id}.dta.bin
	FString binaryFilePath = FPaths::Combine(
		OutputDirectory,
		cookFileInfo.Id.ToString() + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);

	// Ensure output directory exists
	IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
	if (!platformFile.DirectoryExists(*OutputDirectory))
	{
		if (!platformFile.CreateDirectoryTree(*OutputDirectory))
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("FSGDynamicTextAssetCookUtils: Failed to create output directory: %s"), *OutputDirectory);
			return false;
		}
	}

	// Convert string to binary, storing the serializer's type ID and asset type ID for routing on load
	FSGDTABinaryEncodeParams encodeParams;
	encodeParams.Id = cookFileInfo.Id;
	encodeParams.SerializerFormat = serializer->GetSerializerFormat();
	encodeParams.AssetTypeId = cookFileInfo.AssetTypeId;
	encodeParams.CompressionMethod = CompressionMethod;

	TArray<uint8> binaryData;
	if (!FSGDynamicTextAssetBinarySerializer::StringToBinary(fileContents, encodeParams, binaryData))
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("FSGDynamicTextAssetCookUtils: Failed to convert to binary: %s"), *JsonFilePath);
		return false;
	}

	// Write binary file
	if (!FSGDynamicTextAssetBinarySerializer::WriteBinaryFile(binaryFilePath, binaryData))
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("FSGDynamicTextAssetCookUtils: Failed to write binary file: %s"), *binaryFilePath);
		return false;
	}

	// Add entry to manifest (strip UserFacingId if setting is enabled)
	FString manifestUserFacingId = cookFileInfo.UserFacingId;
	if (USGDynamicTextAssetSettings::Get()->ShouldStripUserFacingIdFromCookedManifest())
	{
		manifestUserFacingId.Empty();
	}
	OutManifest.AddEntry(cookFileInfo.Id, cookFileInfo.ClassName, manifestUserFacingId, cookFileInfo.AssetTypeId);

	FString relativeOutput = binaryFilePath;
	FPaths::MakePathRelativeTo(relativeOutput, *FPaths::ProjectDir());
	UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("  Cooked: %s"), *relativeOutput);

	return true;
}

bool FSGDynamicTextAssetCookUtils::Internal_CookAllDynamicTextAssets(
	const FString& OutputDirectory,
	const FString& ClassFilter,
	TArray<FString>& OutErrors,
	bool bSkipPreClean,
	const EDataValidationUsecase* Usecase)
{
	OutErrors.Reset();

	// Collect all dynamic text asset files
	TArray<FString> allFiles;
	FSGDynamicTextAssetFileManager::FindAllDynamicTextAssetFiles(allFiles);

	// Filter to supported files only and apply class filter
	TArray<FString> rawFilePaths;
	SelectSourceFilesForCook(allFiles, ClassFilter, rawFilePaths);

	// A class filter that matches nothing must not wipe the output of every other class
	if (rawFilePaths.IsEmpty() && !ClassFilter.IsEmpty())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDynamicTextAssetCookUtils::CookAllDynamicTextAssets: No files match ClassFilter(%s). Nothing was cooked or deleted."),
			*ClassFilter);
		return true;
	}

	bool bCleanBeforeCook = false;
	if (bSkipPreClean)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("FSGDynamicTextAssetCookUtils::CookAllDynamicTextAssets: Pre-cook clean skipped (-noclean)"));
	}
	else
	{
		bCleanBeforeCook = USGDynamicTextAssetSettings::Get()->ShouldCleanCookedDirectoryBeforeCook();
	}

	if (Usecase == nullptr)
	{
		return CookDynamicTextAssetFiles(rawFilePaths, OutputDirectory, OutErrors, bCleanBeforeCook, ClassFilter);
	}

	return CookDynamicTextAssetFiles(
		rawFilePaths, OutputDirectory, OutErrors, bCleanBeforeCook, ClassFilter, *Usecase);
}

bool FSGDynamicTextAssetCookUtils::CookAllDynamicTextAssets(
	const FString& OutputDirectory,
	const FString& ClassFilter,
	TArray<FString>& OutErrors,
	bool bSkipPreClean)
{
	return Internal_CookAllDynamicTextAssets(
		OutputDirectory, ClassFilter, OutErrors, bSkipPreClean, nullptr);
}

bool FSGDynamicTextAssetCookUtils::CookAllDynamicTextAssets(
	const FString& OutputDirectory,
	const FString& ClassFilter,
	TArray<FString>& OutErrors,
	EDataValidationUsecase Usecase,
	bool bSkipPreClean)
{
	return Internal_CookAllDynamicTextAssets(
		OutputDirectory, ClassFilter, OutErrors, bSkipPreClean, &Usecase);
}

bool FSGDynamicTextAssetCookUtils::Internal_CookDynamicTextAssetFiles(
	const TArray<FString>& SourceFiles,
	const FString& OutputDirectory,
	TArray<FString>& OutErrors,
	bool bCleanBeforeCook,
	const FString& ClassFilter,
	const EDataValidationUsecase* Usecase)
{
	OutErrors.Reset();

	UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles: SourceFileCount(%d) to cook"), SourceFiles.Num());

	// A manifest that cannot be used has no TypeIds or ClassIds, so a build made with it would not find its classes
	if (const USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
	{
		const TArray<FString> unusableManifestPaths = registry->GetUnusableManifestPaths();
		if (!unusableManifestPaths.IsEmpty())
		{
			for (const FString& unusableManifestPath : unusableManifestPaths)
			{
				OutErrors.Add(FString::Printf(TEXT("Manifest cannot be used: %s"), *unusableManifestPath));
			}

			UE_LOG(LogSGDynamicTextAssetsEditor, Error,
				TEXT("FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles: Nothing was cooked, because these manifests cannot be used: %s. Repair them or restore them from source control, restart the editor if it is open, then cook again."),
				*FString::Join(unusableManifestPaths, TEXT(", ")));
			return false;
		}
	}

	// Validation pass: OutputDirectory is not touched until every file passes
	int32 filesWithErrors = 0;
	for (const FString& filePath : SourceFiles)
	{
		TArray<FString> errors;
		const bool bFileValid = Usecase == nullptr
			? FSGDynamicTextAssetCookUtils::ValidateDynamicTextAssetFile(filePath, errors)
			: FSGDynamicTextAssetCookUtils::ValidateDynamicTextAssetFile(filePath, errors, *Usecase);
		if (!bFileValid)
		{
			filesWithErrors++;

			FString relativePath = filePath;
			FPaths::MakePathRelativeTo(relativePath, *FPaths::ProjectDir());

			for (const FString& error : errors)
			{
				OutErrors.Add(FString::Printf(TEXT("%s: %s"), *relativePath, *error));
			}
		}
	}

	if (filesWithErrors > 0)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error,
			TEXT("FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles: FilesWithErrors(%d) failed validation, cook aborted. OutputDirectory(%s) was not modified."),
			filesWithErrors, *OutputDirectory);
		return false;
	}

	const bool bIsClassFilteredCook = !ClassFilter.IsEmpty();
	const FString generatedDir = FPaths::Combine(OutputDirectory, TEXT("_Generated"));
	FSGDynamicTextAssetCookManifest existingManifest;

	if (bIsClassFilteredCook)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Log,
			TEXT("FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles: Incremental cook for ClassFilter(%s): only that class's binaries and manifest entries in OutputDirectory(%s) are replaced, DeleteStaleBinaries(%s)"),
			*ClassFilter, *OutputDirectory, bCleanBeforeCook ? TEXT("true") : TEXT("false"));

		// Same outcome as an unfiltered cook, whose refused pre-clean aborts it before anything is written
		FString protectedReason;
		if (bCleanBeforeCook && IsProtectedCleanTarget(OutputDirectory, protectedReason))
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Error,
				TEXT("FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles: Refusing to cook ClassFilter(%s) into OutputDirectory(%s) because %s. Nothing was written."),
				*ClassFilter, *OutputDirectory, *protectedReason);
			OutErrors.Add(FString::Printf(TEXT("Refusing to cook into a protected output directory: %s"), *OutputDirectory));
			return false;
		}

		// Loaded before anything is written, so an unreadable manifest stops the cook with the output unchanged
		const FString existingManifestPath = FPaths::Combine(generatedDir, FSGDynamicTextAssetCookManifestBinaryHeader::BINARY_MANIFEST_FILENAME);
		if (IFileManager::Get().FileExists(*existingManifestPath))
		{
			if (!existingManifest.LoadFromFileBinary(generatedDir))
			{
				UE_LOG(LogSGDynamicTextAssetsEditor, Error,
					TEXT("FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles: The existing manifest File(%s) cannot be loaded, so a cook with ClassFilter(%s) cannot keep the other classes' entries. Run a full cook without a class filter. Nothing was written."),
					*existingManifestPath, *ClassFilter);
				OutErrors.Add(FString::Printf(TEXT("Existing cook manifest cannot be loaded, run a full cook: %s"), *existingManifestPath));
				return false;
			}
		}
		else
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
				TEXT("FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles: OutputDirectory(%s) has no manifest yet, so the new manifest lists only ClassFilter(%s). Run a full cook to include every class."),
				*OutputDirectory, *ClassFilter);
		}
	}
	// Pre-cook clean runs only after validation passed, so a failed validation keeps the previous output
	else if (bCleanBeforeCook)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles: Pre-cook clean enabled, cleaning OutputDirectory(%s)"), *OutputDirectory);
		if (!CleanCookedDirectory(OutputDirectory))
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Error,
				TEXT("FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles: Failed to clean OutputDirectory(%s), cook aborted"), *OutputDirectory);
			OutErrors.Add(FString::Printf(TEXT("Failed to clean output directory: %s"), *OutputDirectory));
			return false;
		}
	}

	if (SourceFiles.IsEmpty())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning, TEXT("FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles: No files found to cook"));
		return true;
	}

	// Get compression method from settings
	ESGDynamicTextAssetCompressionMethod compressionMethod = ESGDynamicTextAssetCompressionMethod::Zlib;
	compressionMethod = USGDynamicTextAssetSettings::Get()->GetDefaultCompressionMethod();

	// Cook pass
	FSGDynamicTextAssetCookManifest manifest;
	int32 filesCooked = 0;
	int32 filesFailed = 0;

	for (const FString& filePath : SourceFiles)
	{
		if (CookDynamicTextAssetFile(filePath, OutputDirectory, compressionMethod, manifest))
		{
			filesCooked++;
		}
		else
		{
			filesFailed++;

			FString relativePath = filePath;
			FPaths::MakePathRelativeTo(relativePath, *FPaths::ProjectDir());

			OutErrors.Add(FString::Printf(TEXT("Cook failed: %s"), *relativePath));
		}
	}

	// Save manifest and metadata to _Generated/ subdirectory
	if (filesCooked > 0)
	{
		// Merged only when something was cooked, so a cook that wrote nothing also deletes nothing
		if (bIsClassFilteredCook && !MergeExistingManifestForClassFilter(existingManifest, OutputDirectory, ClassFilter, bCleanBeforeCook, manifest))
		{
			// The merged manifest is still saved: it is correct, and the undeleted binaries are only orphans
			OutErrors.Add(FString::Printf(TEXT("Failed to delete stale cooked files for class %s in: %s"), *ClassFilter, *OutputDirectory));
		}

		if (!manifest.SaveToFileBinary(generatedDir))
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("FSGDynamicTextAssetCookUtils: Failed to save cook manifest to: %s"), *generatedDir);
			OutErrors.Add(TEXT("Failed to save cook manifest"));
			return false;
		}

		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("FSGDynamicTextAssetCookUtils: Manifest saved with %d entries"), manifest.Num());
	}

	// Bake extender manifests to binary
	if (USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
	{
		FSGDTASerializerExtenderRegistry& extenderRegistry = registry->GetExtenderRegistry();
		if (!extenderRegistry.IsEmptyManfiests())
		{
			if (!extenderRegistry.BakeAllManifests(generatedDir))
			{
				UE_LOG(LogSGDynamicTextAssetsEditor, Error,
					TEXT("FSGDynamicTextAssetCookUtils: Failed to bake extender manifests"));
				OutErrors.Add(TEXT("Failed to bake extender manifests"));
			}
			else
			{
				UE_LOG(LogSGDynamicTextAssetsEditor, Log,
					TEXT("FSGDynamicTextAssetCookUtils: Baked %d extender manifest(s)"),
					extenderRegistry.NumManifests());
			}
		}
	}

	// Copy each root's type manifest to _Generated/_TypeManifests/; every failure is added to OutErrors
	CopyTypeManifestsToCookedOutput(generatedDir, OutErrors);

	UE_LOG(LogSGDynamicTextAssetsEditor, Log,
		TEXT("FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles: Cook complete, FilesCooked(%d) of SourceFileCount(%d), FilesFailed(%d)"),
		filesCooked, SourceFiles.Num(), filesFailed);

	// Any recorded error, including an extender-bake failure, fails the cook
	return OutErrors.IsEmpty();
}

bool FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles(
	const TArray<FString>& SourceFiles,
	const FString& OutputDirectory,
	TArray<FString>& OutErrors,
	bool bCleanBeforeCook,
	const FString& ClassFilter)
{
	return Internal_CookDynamicTextAssetFiles(
		SourceFiles, OutputDirectory, OutErrors, bCleanBeforeCook, ClassFilter, nullptr);
}

bool FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles(
	const TArray<FString>& SourceFiles,
	const FString& OutputDirectory,
	TArray<FString>& OutErrors,
	bool bCleanBeforeCook,
	const FString& ClassFilter,
	EDataValidationUsecase Usecase)
{
	return Internal_CookDynamicTextAssetFiles(
		SourceFiles, OutputDirectory, OutErrors, bCleanBeforeCook, ClassFilter, &Usecase);
}

bool FSGDynamicTextAssetCookUtils::CopyTypeManifestsToCookedOutput(const FString& GeneratedDirectory, TArray<FString>& OutErrors)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	if (!registry)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error,
			TEXT("FSGDynamicTextAssetCookUtils::CopyTypeManifestsToCookedOutput: The registry is unavailable, so no type manifest was copied to GeneratedDirectory(%s)"),
			*GeneratedDirectory);
		OutErrors.Add(FString::Printf(TEXT("Registry unavailable, type manifests not copied to: %s"), *GeneratedDirectory));
		return false;
	}

	TArray<UClass*> rootClasses;
	registry->GetAllRegisteredBaseClasses(rootClasses);
	if (rootClasses.IsEmpty())
	{
		return true;
	}

	const FString typeManifestsDir = FPaths::Combine(GeneratedDirectory, TEXT("_TypeManifests"));
	IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();

	// CreateDirectoryTree also succeeds when a file already holds the path (on Windows, CreateDirectory accepts
	// ERROR_ALREADY_EXISTS), so the directory itself is checked too
	if (!platformFile.CreateDirectoryTree(*typeManifestsDir) || !platformFile.DirectoryExists(*typeManifestsDir))
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error,
			TEXT("FSGDynamicTextAssetCookUtils::CopyTypeManifestsToCookedOutput: Failed to create Directory(%s), so no type manifest was copied"),
			*typeManifestsDir);
		OutErrors.Add(FString::Printf(TEXT("Failed to create type manifest directory: %s"), *typeManifestsDir));
		return false;
	}

	bool bSuccess = true;
	int32 manifestsCopied = 0;
	TArray<FString> unsavedClassNames;
	for (const UClass* rootClass : rootClasses)
	{
		if (!rootClass)
		{
			continue;
		}

		const FString rootClassName = rootClass->GetName();
		const FSGDynamicTextAssetTypeManifest* typeManifest = registry->GetManifestForRootClass(rootClass);
		if (!typeManifest)
		{
			// A root that derives from another root with a manifest (for example a USGDynamicTextAsset subclass registered
			// as a root) is covered by that manifest; an independent root without one loses its TypeIds in cooked builds
			const bool bCoveredByAnotherRoot = rootClasses.ContainsByPredicate([registry, rootClass](const UClass* OtherRoot)
			{
				return OtherRoot && OtherRoot != rootClass && rootClass->IsChildOf(OtherRoot) && registry->GetManifestForRootClass(OtherRoot);
			});
			if (bCoveredByAnotherRoot)
			{
				UE_LOG(LogSGDynamicTextAssetsEditor, Log,
					TEXT("FSGDynamicTextAssetCookUtils::CopyTypeManifestsToCookedOutput: RootClass(%s) has no type manifest of its own; the manifest of a root it derives from covers it"),
					*rootClassName);
			}
			else
			{
				UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
					TEXT("FSGDynamicTextAssetCookUtils::CopyTypeManifestsToCookedOutput: RootClass(%s) has no type manifest in memory, so none is copied for it"),
					*rootClassName);
			}
			continue;
		}

		// The manifest in memory is what this cook used, so it is written instead of the source file, which can be missing
		// or older. A source file that cannot be used leaves nothing in memory to write.
		if (typeManifest->IsUnusable())
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Error,
				TEXT("FSGDynamicTextAssetCookUtils::CopyTypeManifestsToCookedOutput: RootClass(%s) has no TypeIds, because its type manifest File(%s) cannot be used"),
				*rootClassName, *typeManifest->GetUnusableFilePath());
			OutErrors.Add(FString::Printf(TEXT("Type manifest of %s cannot be used: %s"), *rootClassName, *typeManifest->GetUnusableFilePath()));
			bSuccess = false;
			continue;
		}

		// Destination is _TypeManifests/{RootTypeId}.json
		const FSGDynamicTextAssetTypeId rootTypeId = typeManifest->GetRootTypeId();
		if (!rootTypeId.IsValid())
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Error,
				TEXT("FSGDynamicTextAssetCookUtils::CopyTypeManifestsToCookedOutput: RootClass(%s) has an invalid root TypeId, so its type manifest cannot be copied"),
				*rootClassName);
			OutErrors.Add(FString::Printf(TEXT("Invalid root TypeId for %s, type manifest not copied"), *rootClassName));
			bSuccess = false;
			continue;
		}

		const FString destManifestPath = FPaths::Combine(typeManifestsDir, rootTypeId.ToString() + TEXT(".json"));
		FString manifestText;
		const bool bIsCopied = typeManifest->ToJsonString(manifestText)
			&& FFileHelper::SaveStringToFile(manifestText, *destManifestPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		if (bIsCopied)
		{
			manifestsCopied++;
			for (const FSGDynamicTextAssetTypeManifestEntry& unsavedType : typeManifest->GetUnsavedTypes())
			{
				unsavedClassNames.AddUnique(unsavedType.ClassName);
			}

			UE_LOG(LogSGDynamicTextAssetsEditor, Log,
				TEXT("  Copied type manifest: %s -> %s.json"), *rootClassName, *rootTypeId.ToString());
		}
		else
		{
			// A copy that fails mid-write can leave a truncated file, which a cooked build would try to load
			if (platformFile.FileExists(*destManifestPath) && !platformFile.DeleteFile(*destManifestPath))
			{
				UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
					TEXT("FSGDynamicTextAssetCookUtils::CopyTypeManifestsToCookedOutput: Failed to delete the partial or stale File(%s) after the failed copy"),
					*destManifestPath);
			}

			UE_LOG(LogSGDynamicTextAssetsEditor, Error,
				TEXT("FSGDynamicTextAssetCookUtils::CopyTypeManifestsToCookedOutput: Failed to copy the type manifest of RootClass(%s) to File(%s)"),
				*rootClassName, *destManifestPath);
			OutErrors.Add(FString::Printf(TEXT("Failed to copy type manifest of %s to: %s"), *rootClassName, *destManifestPath));
			bSuccess = false;
		}
	}

	if (manifestsCopied > 0)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Log,
			TEXT("FSGDynamicTextAssetCookUtils: Copied %d type manifest(s) to _Generated/_TypeManifests/"), manifestsCopied);
	}

	if (!unsavedClassNames.IsEmpty())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDynamicTextAssetCookUtils::CopyTypeManifestsToCookedOutput: These classes have no saved TypeId, so every cook gives them a new one: %s. Open the editor once and submit the changed type manifests."),
			*FString::Join(unsavedClassNames, TEXT(", ")));
	}

	return bSuccess;
}

void FSGDynamicTextAssetCookUtils::SelectSourceFilesForCook(const TArray<FString>& AllFiles, const FString& ClassFilter, TArray<FString>& OutSourceFiles)
{
	OutSourceFiles.Reset();
	int32 matchedCount = 0;

	for (const FString& filePath : AllFiles)
	{
		if (FSGDynamicTextAssetFileManager::GetSupportedExtensionForFile(filePath).IsEmpty())
		{
			continue;
		}

		if (!ClassFilter.IsEmpty())
		{
			// A file whose class or Id cannot be read is kept so validation rejects it; skipped, the merge would treat its DTA as deleted
			const FSGDynamicTextAssetFileInfo fileInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(filePath);
			if (fileInfo.bIsValid && !fileInfo.ClassName.IsEmpty())
			{
				if (DoesClassNameMatchFilter(fileInfo.ClassName, ClassFilter))
				{
					matchedCount++;
				}
				// Skipped as another class's file only when that class exists and is a DTA class. A type value that is not
				// a GUID reaches ClassName as a legacy class name, so a mistyped TypeId, or one that names a class that is
				// not a DTA class, is kept like an unreadable file.
				else if (const UClass* existingClass = FindFirstObject<UClass>(*fileInfo.ClassName, EFindFirstObjectOptions::None);
					existingClass && existingClass->ImplementsInterface(USGDynamicTextAssetProvider::StaticClass()))
				{
					continue;
				}
			}
		}

		OutSourceFiles.Add(filePath);
	}

	// Nothing of the class matched, so nothing is cooked or merged and the unreadable files are not at risk
	if (!ClassFilter.IsEmpty() && matchedCount == 0)
	{
		OutSourceFiles.Reset();
	}
}

bool FSGDynamicTextAssetCookUtils::DoesClassNameMatchFilter(const FString& ClassName, const FString& ClassFilter)
{
	auto stripPrefix = [](const FString& Name)
	{
		return (Name.Len() > 1 && Name[0] == TEXT('U') && FChar::IsUpper(Name[1])) ? Name.RightChop(1) : Name;
	};

	return stripPrefix(ClassName).Equals(stripPrefix(ClassFilter), ESearchCase::IgnoreCase);
}

bool FSGDynamicTextAssetCookUtils::MergeExistingManifestForClassFilter(
	const FSGDynamicTextAssetCookManifest& ExistingManifest,
	const FString& OutputDirectory,
	const FString& ClassFilter,
	bool bDeleteStaleFilteredBinaries,
	FSGDynamicTextAssetCookManifest& InOutManifest)
{
	IFileManager& fileManager = IFileManager::Get();
	bool bSuccess = true;
	bool bDeleteStale = bDeleteStaleFilteredBinaries;

	FString protectedReason;
	if (bDeleteStale && IsProtectedCleanTarget(OutputDirectory, protectedReason))
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error,
			TEXT("FSGDynamicTextAssetCookUtils::MergeExistingManifestForClassFilter: Refusing to delete stale binaries in OutputDirectory(%s) because %s. Nothing was deleted."),
			*OutputDirectory, *protectedReason);
		bDeleteStale = false;
		bSuccess = false;
	}

	const int32 reCookedCount = InOutManifest.Num();
	int32 carriedOverCount = 0;
	int32 droppedCount = 0;
	int32 deletedCount = 0;

	TSet<FSGDynamicTextAssetId> reCookedIds;
	for (const FSGDynamicTextAssetCookManifestEntry& entry : InOutManifest.GetEntries())
	{
		reCookedIds.Add(entry.Id);
	}

	// Pass 1 carries over the other classes' entries. The filtered class's stale entries wait for pass 2, so whether
	// a stale binary is deleted never depends on the order of the entries. Pass 1 walks from the end: of two entries
	// with one Id the last is kept, which is the one the binary (written by the last cooked source) and FindById match.
	TArray<const FSGDynamicTextAssetCookManifestEntry*> staleEntries;
	const TArray<FSGDynamicTextAssetCookManifestEntry>& existingEntries = ExistingManifest.GetEntries();
	for (int32 index = existingEntries.Num() - 1; index >= 0; --index)
	{
		const FSGDynamicTextAssetCookManifestEntry& entry = existingEntries[index];

		// Re-cooked in this run: the new entry wins, and AddEntry does not deduplicate
		if (reCookedIds.Contains(entry.Id))
		{
			continue;
		}

		if (DoesClassNameMatchFilter(entry.ClassName, ClassFilter))
		{
			staleEntries.Add(&entry);
			continue;
		}

		// Already carried over from another entry with the same Id
		if (InOutManifest.FindById(entry.Id))
		{
			continue;
		}

		const FString binaryPath = FPaths::Combine(OutputDirectory, entry.Id.ToString() + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
		if (fileManager.FileExists(*binaryPath))
		{
			InOutManifest.AddEntry(entry.Id, entry.ClassName, entry.UserFacingId, entry.AssetTypeId);
			carriedOverCount++;
		}
		else
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Verbose,
				TEXT("FSGDynamicTextAssetCookUtils::MergeExistingManifestForClassFilter: Dropped Id(%s) ClassName(%s): its binary is missing"),
				*entry.Id.ToString(), *entry.ClassName);
			droppedCount++;
		}
	}

	// Pass 2: the filtered class but not re-cooked (source deleted, moved, changed class or failed to cook in this run)
	for (const FSGDynamicTextAssetCookManifestEntry* entry : staleEntries)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Verbose,
			TEXT("FSGDynamicTextAssetCookUtils::MergeExistingManifestForClassFilter: Dropped Id(%s) ClassName(%s): not re-cooked in this run (source deleted, moved, changed class or failed to cook)"),
			*entry->Id.ToString(), *entry->ClassName);
		droppedCount++;

		// A carried-over entry of another class with the same Id still uses the binary
		const FString binaryPath = FPaths::Combine(OutputDirectory, entry->Id.ToString() + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
		if (!bDeleteStale || InOutManifest.FindById(entry->Id) || !fileManager.FileExists(*binaryPath))
		{
			continue;
		}

		if (fileManager.Delete(*binaryPath))
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Verbose,
				TEXT("FSGDynamicTextAssetCookUtils::MergeExistingManifestForClassFilter: Deleted stale File(%s)"), *binaryPath);
			deletedCount++;
		}
		else
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Error,
				TEXT("FSGDynamicTextAssetCookUtils::MergeExistingManifestForClassFilter: Failed to delete stale File(%s)"), *binaryPath);
			bSuccess = false;
		}
	}

	UE_LOG(LogSGDynamicTextAssetsEditor, Log,
		TEXT("FSGDynamicTextAssetCookUtils::MergeExistingManifestForClassFilter: ClassFilter(%s) ReCookedCount(%d), CarriedOverCount(%d), DroppedCount(%d), DeletedStaleCount(%d)"),
		*ClassFilter, reCookedCount, carriedOverCount, droppedCount, deletedCount);

	return bSuccess;
}

FString FSGDynamicTextAssetCookUtils::GetCookedOutputRootPath()
{
	return FSGDynamicTextAssetFileManager::GetCookedDynamicTextAssetsRootPath();
}

bool FSGDynamicTextAssetCookUtils::IsProtectedCleanTarget(const FString& Directory, FString& OutReason)
{
	struct FProtectedDirectory
	{
		const TCHAR* Name = nullptr;
		FString Path;
	};

	// Absolute, forward slashes, relative segments collapsed where possible, no duplicate slashes,
	// no trailing dots or spaces in segments and no trailing '/.', so different spellings of the same folder compare equal
	auto toComparablePath = [](const FString& Path)
	{
		FString comparable = FPaths::ConvertRelativePathToFull(Path);
		FPaths::RemoveDuplicateSlashes(comparable);

		// Windows drops a trailing dot from a segment ("Content." opens "Content") and trailing dots and spaces from the
		// last segment. Trimming both from every segment is stricter than that, which only makes the refusal refuse more.
		TArray<FString> segments;
		comparable.ParseIntoArray(segments, TEXT("/"), false);
		for (FString& segment : segments)
		{
			if (segment != TEXT(".") && segment != TEXT(".."))
			{
				while (segment.EndsWith(TEXT(".")) || segment.EndsWith(TEXT(" ")))
				{
					segment.LeftChopInline(1);
				}
			}
		}
		comparable = FString::Join(segments, TEXT("/"));

		// CollapseRelativeDirectories removes './' segments but leaves a trailing '/.'
		while (comparable.EndsWith(TEXT("/.")))
		{
			comparable.LeftChopInline(2);
		}
		return comparable;
	};

	const FString target = toComparablePath(Directory);

	// A '..' that could not be collapsed (for example above the drive root) makes string comparison unreliable
	if (target.Contains(TEXT("/../")) || target.EndsWith(TEXT("/..")))
	{
		OutReason = FString::Printf(TEXT("its path (%s) still contains relative segments after normalization"), *target);
		return true;
	}

	// Cleaning a directory that equals, contains or sits inside a DTA root would delete source or internal files.
	// FPaths::IsUnderDirectory treats equal paths as "under".
	const FProtectedDirectory protectedRoots[] =
	{
		{ TEXT("the DTA source root"), toComparablePath(FSGDynamicTextAssetFileManager::GetDynamicTextAssetsRootPath()) },
		{ TEXT("the DTA internal files root"), toComparablePath(FSGDynamicTextAssetFileManager::GetInternalFilesRootPath()) }
	};
	for (const FProtectedDirectory& root : protectedRoots)
	{
		if (FPaths::IsUnderDirectory(root.Path, target) || FPaths::IsUnderDirectory(target, root.Path))
		{
			OutReason = FString::Printf(TEXT("it equals, contains or is inside %s (%s)"), root.Name, *root.Path);
			return true;
		}
	}

	// Cleaning the project or content directory itself would take unrelated files with it
	const FProtectedDirectory protectedDirectories[] =
	{
		{ TEXT("ProjectContentDir"), toComparablePath(FPaths::ProjectContentDir()) },
		{ TEXT("ProjectDir"), toComparablePath(FPaths::ProjectDir()) }
	};
	for (const FProtectedDirectory& directory : protectedDirectories)
	{
		// Under each other both ways means the same directory, ignoring a trailing slash
		if (FPaths::IsUnderDirectory(target, directory.Path) && FPaths::IsUnderDirectory(directory.Path, target))
		{
			OutReason = FString::Printf(TEXT("it equals %s (%s)"), directory.Name, *directory.Path);
			return true;
		}
	}

	return false;
}

bool FSGDynamicTextAssetCookUtils::ShouldRunAutomaticCook(
	UE::Cook::EProcessType ProcessType,
	UE::Cook::ECookType CookType,
	UE::Cook::ECookingDLC CookingDLC,
	FString& OutReason)
{
	const TCHAR* processTypeName = TEXT("unknown process type");
	switch (ProcessType)
	{
		case UE::Cook::EProcessType::SingleProcess:
		{
			processTypeName = TEXT("single process");
			break;
		}
		case UE::Cook::EProcessType::Director:
		{
			processTypeName = TEXT("MPCook director");
			break;
		}
		case UE::Cook::EProcessType::Worker:
		{
			OutReason = TEXT("MPCook worker process. The MPCook director writes the cooked dynamic text asset output.");
			return false;
		}
		// UE::Cook::EProcessType::AllMPCook: a filter value matching any multi-process cook (MPCook) process, never reported by ICookInfo
		default:
		{
			break;
		}
	}

	if (CookingDLC == UE::Cook::ECookingDLC::Yes)
	{
		OutReason = TEXT("DLC cook. DLC staging does not stage the project-level cooked dynamic text asset directory.");
		return false;
	}

	const TCHAR* cookTypeName = TEXT("unknown cook type");
	switch (CookType)
	{
		case UE::Cook::ECookType::ByTheBook:
		{
			cookTypeName = TEXT("by-the-book cook");
			break;
		}
		case UE::Cook::ECookType::OnTheFly:
		{
			// Allowed: cook-on-the-fly never creates multi-process cook (MPCook) workers, so this process is the only writer
			cookTypeName = TEXT("cook-on-the-fly session");
			break;
		}
		// UE::Cook::ECookType::Unknown (ICookInfo::GetCookType never reports it)
		default:
		{
			break;
		}
	}

	OutReason = FString::Printf(TEXT("%s, %s"), cookTypeName, processTypeName);
	return true;
}

void FSGDynamicTextAssetCookUtils::GatherSoftReferencesFromProperty(const FProperty* Property, const void* ContainerPtr, TSet<FName>& OutPackageNames)
{
	if (!Property || !ContainerPtr)
	{
		return;
	}

	// Instanced object properties own sub-objects whose properties may contain soft references.
	// Walk into the sub-object and recurse on its properties.
	if (const FObjectProperty* objectProp = CastField<FObjectProperty>(Property))
	{
		if (Property->HasAllPropertyFlags(CPF_InstancedReference))
		{
			const void* valuePtr = objectProp->ContainerPtrToValuePtr<void>(ContainerPtr);
			if (const UObject* subObject = objectProp->GetObjectPropertyValue(valuePtr))
			{
				for (TFieldIterator<FProperty> innerIt(subObject->GetClass()); innerIt; ++innerIt)
				{
					GatherSoftReferencesFromProperty(*innerIt, subObject, OutPackageNames);
				}
			}
			return;
		}
	}

	if (const FSoftObjectProperty* softObjProp = CastField<FSoftObjectProperty>(Property))
	{
		const void* valuePtr = softObjProp->ContainerPtrToValuePtr<void>(ContainerPtr);
		if (const FSoftObjectPtr* softPtr = static_cast<const FSoftObjectPtr*>(valuePtr))
		{
			FSoftObjectPath path = softPtr->ToSoftObjectPath();
			if (path.IsValid() && !path.IsNull())
			{
				FName packageName = path.GetLongPackageFName();
				if (!packageName.IsNone())
				{
					FString packageStr = packageName.ToString();
					if (!packageStr.StartsWith(TEXT("/Script/")))
					{
						OutPackageNames.Add(packageName);
					}
				}
			}
		}
		return;
	}

	if (const FSoftClassProperty* softClassProp = CastField<FSoftClassProperty>(Property))
	{
		const void* valuePtr = softClassProp->ContainerPtrToValuePtr<void>(ContainerPtr);
		if (const FSoftObjectPtr* softPtr = static_cast<const FSoftObjectPtr*>(valuePtr))
		{
			FSoftObjectPath path = softPtr->ToSoftObjectPath();
			if (path.IsValid() && !path.IsNull())
			{
				FName packageName = path.GetLongPackageFName();
				if (!packageName.IsNone())
				{
					FString packageStr = packageName.ToString();
					if (!packageStr.StartsWith(TEXT("/Script/")))
					{
						OutPackageNames.Add(packageName);
					}
				}
			}
		}
		return;
	}

	if (const FStructProperty* structProp = CastField<FStructProperty>(Property))
	{
		const void* structPtr = structProp->ContainerPtrToValuePtr<void>(ContainerPtr);
		for (TFieldIterator<FProperty> innerIt(structProp->Struct); innerIt; ++innerIt)
		{
			GatherSoftReferencesFromProperty(*innerIt, structPtr, OutPackageNames);
		}
		return;
	}

	if (const FArrayProperty* arrayProp = CastField<FArrayProperty>(Property))
	{
		const void* arrayPtr = arrayProp->ContainerPtrToValuePtr<void>(ContainerPtr);
		FScriptArrayHelper arrayHelper(arrayProp, arrayPtr);

		for (int32 index = 0; index < arrayHelper.Num(); ++index)
		{
			GatherSoftReferencesFromProperty(arrayProp->Inner, arrayHelper.GetRawPtr(index), OutPackageNames);
		}
		return;
	}

	if (const FMapProperty* mapProp = CastField<FMapProperty>(Property))
	{
		const void* mapPtr = mapProp->ContainerPtrToValuePtr<void>(ContainerPtr);
		FScriptMapHelper mapHelper(mapProp, mapPtr);

		for (FScriptMapHelper::FIterator itr = mapHelper.CreateIterator(); itr; ++itr)
		{
			// Pass the pair pointer, not GetKeyPtr/GetValuePtr. The key/value properties
			// have internal offsets within the pair layout, so ContainerPtrToValuePtr
			// applies that offset once. Using GetKeyPtr/GetValuePtr would double-offset.
			const uint8* pairPtr = mapHelper.GetPairPtr(itr.GetInternalIndex());
			GatherSoftReferencesFromProperty(mapProp->KeyProp, pairPtr, OutPackageNames);
			GatherSoftReferencesFromProperty(mapProp->ValueProp, pairPtr, OutPackageNames);
		}
		return;
	}

	if (const FSetProperty* setProp = CastField<FSetProperty>(Property))
	{
		const void* setPtr = setProp->ContainerPtrToValuePtr<void>(ContainerPtr);
		FScriptSetHelper setHelper(setProp, setPtr);

		for (FScriptSetHelper::FIterator itr = setHelper.CreateIterator(); itr; ++itr)
		{
			GatherSoftReferencesFromProperty(setProp->ElementProp, setHelper.GetElementPtr(itr.GetInternalIndex()), OutPackageNames);
		}
	}
}

int32 FSGDynamicTextAssetCookUtils::GatherSoftReferencesBySGDTBundle(TMap<FName, TArray<FName>>& OutBundlePackages)
{
	OutBundlePackages.Reset();

	TArray<FString> allFiles;
	FSGDynamicTextAssetFileManager::FindAllDynamicTextAssetFiles(allFiles);

	if (allFiles.IsEmpty())
	{
		return 0;
	}

	// Track unique packages per bundle to avoid duplicates
	TMap<FName, TSet<FName>> bundlePackageSets;
	TSet<FName> allUniquePackages;
	int32 filesProcessed = 0;

	for (const FString& filePath : allFiles)
	{
		FSGDynamicTextAssetFileInfo fileInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(filePath);
		if (!fileInfo.bIsValid || fileInfo.ClassName.IsEmpty())
		{
			continue;
		}

		UClass* resolvedClass = FindFirstObject<UClass>(*fileInfo.ClassName, EFindFirstObjectOptions::EnsureIfAmbiguous);
		if (!resolvedClass)
		{
			continue;
		}

		UObject* tempObject = NewObject<UObject>(GetTransientPackage(), resolvedClass);
		if (!tempObject)
		{
			continue;
		}

		TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForFile(filePath);
		if (!serializer.IsValid())
		{
			continue;
		}

		FString fileContents;
		if (!FSGDynamicTextAssetFileManager::ReadRawFileContents(filePath, fileContents))
		{
			continue;
		}

		TScriptInterface<ISGDynamicTextAssetProvider> provider(tempObject);
		if (!provider.GetInterface())
		{
			continue;
		}

		bool bMigrated = false;
		if (!serializer->DeserializeProvider(fileContents, provider.GetInterface(), bMigrated))
		{
			continue;
		}

		// Extract bundle data from the deserialized object
		FSGDynamicTextAssetBundleData bundleData;
		bundleData.ExtractFromObject(tempObject);

		// Collect bundled soft references by bundle name
		TSet<FName> bundledPackages;
		for (const FSGDynamicTextAssetBundle& bundle : bundleData.Bundles)
		{
			TSet<FName>& packageSet = bundlePackageSets.FindOrAdd(bundle.BundleName);
			for (const FSGDynamicTextAssetBundleEntry& entry : bundle.Entries)
			{
				if (entry.AssetPath.IsValid() && !entry.AssetPath.IsNull())
				{
					FName packageName = entry.AssetPath.GetLongPackageFName();
					if (!packageName.IsNone())
					{
						FString packageStr = packageName.ToString();
						if (!packageStr.StartsWith(TEXT("/Script/")))
						{
							packageSet.Add(packageName);
							bundledPackages.Add(packageName);
							allUniquePackages.Add(packageName);
						}
					}
				}
			}
		}

		// Gather all soft references and put unbundled ones under NAME_None
		TSet<FName> allFilePackages;
		for (TFieldIterator<FProperty> propertyIt(resolvedClass); propertyIt; ++propertyIt)
		{
			GatherSoftReferencesFromProperty(*propertyIt, tempObject, allFilePackages);
		}

		TSet<FName>& unbundledSet = bundlePackageSets.FindOrAdd(NAME_None);
		for (const FName& packageName : allFilePackages)
		{
			if (!bundledPackages.Contains(packageName))
			{
				unbundledSet.Add(packageName);
				allUniquePackages.Add(packageName);
			}
		}

		filesProcessed++;
	}

	// Convert sets to output arrays
	for (const TPair<FName, TSet<FName>>& pair : bundlePackageSets)
	{
		if (!pair.Value.IsEmpty())
		{
			OutBundlePackages.Add(pair.Key, pair.Value.Array());
		}
	}

	UE_LOG(LogSGDynamicTextAssetsEditor, Log,
		TEXT("FSGDynamicTextAssetCookUtils: Gathered %d unique soft reference(s) across %d bundle(s) from %d/%d DTA file(s)"),
		allUniquePackages.Num(), OutBundlePackages.Num(), filesProcessed, allFiles.Num());

	return allUniquePackages.Num();
}

int32 FSGDynamicTextAssetCookUtils::GatherSoftReferencesFromAllFiles(TArray<FName>& OutPackageNames)
{
	OutPackageNames.Reset();

	TArray<FString> allFiles;
	FSGDynamicTextAssetFileManager::FindAllDynamicTextAssetFiles(allFiles);

	if (allFiles.IsEmpty())
	{
		return 0;
	}

	TSet<FName> uniquePackages;
	int32 filesProcessed = 0;

	for (const FString& filePath : allFiles)
	{
		// Extract file info to get class name
		FSGDynamicTextAssetFileInfo fileInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(filePath);
		if (!fileInfo.bIsValid || fileInfo.ClassName.IsEmpty())
		{
			continue;
		}

		// Resolve class
		UClass* resolvedClass = FindFirstObject<UClass>(*fileInfo.ClassName, EFindFirstObjectOptions::EnsureIfAmbiguous);
		if (!resolvedClass)
		{
			continue;
		}

		// Create transient instance
		UObject* tempObject = NewObject<UObject>(GetTransientPackage(), resolvedClass);
		if (!tempObject)
		{
			continue;
		}

		// Find serializer and deserialize
		TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForFile(filePath);
		if (!serializer.IsValid())
		{
			continue;
		}

		FString fileContents;
		if (!FSGDynamicTextAssetFileManager::ReadRawFileContents(filePath, fileContents))
		{
			continue;
		}

		TScriptInterface<ISGDynamicTextAssetProvider> provider(tempObject);
		if (!provider.GetInterface())
		{
			continue;
		}

		bool bMigrated = false;
		if (!serializer->DeserializeProvider(fileContents, provider.GetInterface(), bMigrated))
		{
			continue;
		}

		// Walk all properties to gather soft references
		for (TFieldIterator<FProperty> propertyIt(resolvedClass); propertyIt; ++propertyIt)
		{
			GatherSoftReferencesFromProperty(*propertyIt, tempObject, uniquePackages);
		}

		filesProcessed++;
	}

	// Convert set to output array
	OutPackageNames = uniquePackages.Array();

	UE_LOG(LogSGDynamicTextAssetsEditor, Log,
		TEXT("FSGDynamicTextAssetCookUtils: Gathered %d unique soft reference(s) from %d/%d DTA file(s)"),
		uniquePackages.Num(), filesProcessed, allFiles.Num());

	return uniquePackages.Num();
}
