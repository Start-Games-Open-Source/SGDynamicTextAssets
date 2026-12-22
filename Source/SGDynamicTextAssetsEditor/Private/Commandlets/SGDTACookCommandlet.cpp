// Copyright Start Games, Inc. All Rights Reserved.

#include "Commandlets/SGDTACookCommandlet.h"

#include "SGDTAEditorLogs.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Management/SGDTAFileManager.h"
#include "Management/SGDynamicTextAssetFileInfo.h"
#include "Utilities/SGDTACookUtils.h"
#include "Misc/Paths.h"
#include "Misc/DataValidation.h"

USGDynamicTextAssetCookCommandlet::USGDynamicTextAssetCookCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 USGDynamicTextAssetCookCommandlet::Main(const FString& Params)
{
	UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("=== SGDynamicTextAssetCook Commandlet Started ==="));

	// Parse command line parameters
	TArray<FString> tokens;
	TArray<FString> switches;
	TMap<FString, FString> paramMap;
	ParseCommandLine(*Params, tokens, switches, paramMap);

	bool bValidateOnly = switches.Contains(TEXT("validate"));
	bool bCleanOnly = switches.Contains(TEXT("clean"));
	bool bNoClean = switches.Contains(TEXT("noclean"));
	FString outputPath = paramMap.FindRef(TEXT("output"));
	FString classFilter = paramMap.FindRef(TEXT("class"));

	// Mutual exclusion: -clean and -validate cannot be combined
	if (bCleanOnly && bValidateOnly)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("-clean and -validate are mutually exclusive"));
		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("=== SGDynamicTextAssetCook Commandlet Finished (error) ==="));
		return 1;
	}

	// Determine output directory (before -clean, so -clean -output=X cleans X)
	FString outputDirectory;
	if (outputPath.IsEmpty())
	{
		// Default: flat cooked directory (ID-named files + manifest)
		outputDirectory = FSGDynamicTextAssetCookUtils::GetCookedOutputRootPath();
	}
	else
	{
		// Resolve relative to project root
		outputDirectory = FPaths::Combine(FPaths::ProjectDir(), outputPath);
		FPaths::NormalizeDirectoryName(outputDirectory);
	}

	UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("USGDynamicTextAssetCookCommandlet::Main: OutputDirectory(%s)"), *outputDirectory);

	// Standalone clean mode: delete the cooked files in the output directory and exit
	if (bCleanOnly)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Mode: Clean only (delete cooked files)"));
		bool bCleanSuccess = FSGDynamicTextAssetCookUtils::CleanCookedDirectory(outputDirectory);
		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("=== SGDynamicTextAssetCook Commandlet Finished (clean) ==="));
		return bCleanSuccess ? 0 : 1;
	}

	// Validation checks soft references against the Asset Registry, which a commandlet only has for the paths some
	// code has scanned until the full search completes. The plugin's Config/Engine.ini adds this commandlet to
	// [AssetRegistry] CommandletsUsingAR, so the engine starts that search at launch, as it does for the UE cook,
	// and this waits for it.
	UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("USGDynamicTextAssetCookCommandlet::Main: Waiting for the Asset Registry search before validation..."));
	IAssetRegistry& assetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	if (assetRegistry.IsSearchAsync() && assetRegistry.IsSearchAllAssets())
	{
		assetRegistry.WaitForCompletion();
	}
	else
	{
		// Validation still needs the full registry, but a search started this late can save a pruned gather cache
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("USGDynamicTextAssetCookCommandlet::Main: The Asset Registry search did not start at launch, so a synchronous search runs now. "
				"This can shrink the project's Asset Registry cache (Intermediate/CachedAssetRegistry_*.bin). "
				"Either the '+CommandletsUsingAR=SGDynamicTextAssetCook' entry under [AssetRegistry] from the plugin's Config/Engine.ini "
				"is missing, the search at launch was turned off (-AssetGatherAll=false), or the Asset Registry gatherer runs synchronously (-AssetGatherSync=true)."));
		assetRegistry.SearchAllAssets(true);
	}

	if (bValidateOnly)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Mode: Validation only"));
	}
	else
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Mode: Cook (validate + convert to binary)"));
		if (bNoClean)
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Pre-cook cleaning disabled (-noclean)"));
		}
	}

	if (!classFilter.IsEmpty())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Class filter: %s"), *classFilter);
	}

	// Validate-only mode: just validate files
	if (bValidateOnly)
	{
		// Collect JSON files with optional class filter
		TArray<FString> allFiles;
		FSGDynamicTextAssetFileManager::FindAllDynamicTextAssetFiles(allFiles);

		TArray<FString> jsonFilePaths;
		for (const FString& filePath : allFiles)
		{
			if (FSGDynamicTextAssetFileManager::GetSupportedExtensionForFile(filePath).IsEmpty())
			{
				continue;
			}

			// Apply class filter if specified
			if (!classFilter.IsEmpty())
			{
				FSGDynamicTextAssetFileInfo fileInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(filePath);
				if (!fileInfo.bIsValid)
				{
					continue;
				}

				// Normalize: strip leading 'U' for comparison if present
				FString filterName = classFilter;
				FString className = fileInfo.ClassName;

				if (filterName.Len() > 1 && filterName[0] == TEXT('U') && FChar::IsUpper(filterName[1]))
				{
					filterName = filterName.RightChop(1);
				}
				if (className.Len() > 1 && className[0] == TEXT('U') && FChar::IsUpper(className[1]))
				{
					className = className.RightChop(1);
				}

				if (!className.Equals(filterName, ESearchCase::IgnoreCase))
				{
					continue;
				}
			}

			jsonFilePaths.Add(filePath);
		}

		if (jsonFilePaths.IsEmpty())
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Warning, TEXT("No .dta.json files found to validate"));
			UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("=== SGDynamicTextAssetCook Commandlet Finished (0 files) ==="));
			return 0;
		}

		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Found %d .dta.json file(s) to validate"), jsonFilePaths.Num());

		int32 totalErrors = 0;
		int32 filesWithErrors = 0;

		for (const FString& filePath : jsonFilePaths)
		{
			TArray<FString> errors;
			bool bValid = FSGDynamicTextAssetCookUtils::ValidateDynamicTextAssetFile(
				filePath, errors, EDataValidationUsecase::Commandlet);

			if (!bValid)
			{
				filesWithErrors++;
				totalErrors += errors.Num();

				FString relativePath = filePath;
				FPaths::MakePathRelativeTo(relativePath, *FPaths::ProjectDir());

				UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("Validation FAILED for: %s"), *relativePath);
				for (const FString& error : errors)
				{
					UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("  - %s"), *error);
				}
			}
		}

		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("Validation complete: %d/%d files passed, %d error(s)"),
			jsonFilePaths.Num() - filesWithErrors, jsonFilePaths.Num(), totalErrors);
		UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("=== SGDynamicTextAssetCook Commandlet Finished (validate only) ==="));

		return filesWithErrors > 0 ? 1 : 0;
	}

	// Cook mode: use shared utility to cook all dynamic text assets
	TArray<FString> errors;
	bool bSuccess = FSGDynamicTextAssetCookUtils::CookAllDynamicTextAssets(
		outputDirectory, classFilter, errors, EDataValidationUsecase::Commandlet, bNoClean);

	if (!bSuccess)
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("Cook completed with errors:"));
		for (const FString& error : errors)
		{
			UE_LOG(LogSGDynamicTextAssetsEditor, Error, TEXT("  - %s"), *error);
		}
	}

	UE_LOG(LogSGDynamicTextAssetsEditor, Log, TEXT("=== SGDynamicTextAssetCook Commandlet Finished ==="));

	return bSuccess ? 0 : 1;
}
