// Copyright Start Games, Inc. All Rights Reserved.

#include "Validators/SGDynamicTextAssetChangelistValidator.h"

#include "DataValidationChangelist.h"
#include "Management/SGDTAFileManager.h"
#include "Misc/Paths.h"
#include "Utilities/SGDTACookUtils.h"

bool USGDynamicTextAssetChangelistValidator::CanValidateAsset_Implementation(
	const FAssetData&,
	UObject* InObject,
	FDataValidationContext& InContext) const
{
	if (InContext.GetValidationUsecase() != EDataValidationUsecase::PreSubmit)
	{
		return false;
	}

	if (InObject == nullptr)
	{
		return false;
	}

	if (InObject->GetClass() != UDataValidationChangelist::StaticClass())
	{
		return false;
	}

	const UDataValidationChangelist* changelist = static_cast<const UDataValidationChangelist*>(InObject);
	for (const FString& filePath : changelist->ModifiedFiles)
	{
		if (ShouldValidateFile(filePath))
		{
			return true;
		}
	}

	return false;
}

EDataValidationResult USGDynamicTextAssetChangelistValidator::ValidateLoadedAsset_Implementation(
	const FAssetData&,
	UObject* InAsset,
	FDataValidationContext&)
{
	const UDataValidationChangelist* changelist = CastChecked<UDataValidationChangelist>(InAsset);

	// Each file's validation re-enters this validator through ValidateLoadedAsset, which resets its reported state.
	// Report only after the loop; do not report from inside it.
	TArray<FText> failureMessages;

	// ProjectDir can be relative to the engine's base directory, so resolve it once to an absolute path.
	const FString projectDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());

	for (const FString& filePath : changelist->ModifiedFiles)
	{
		if (!ShouldValidateFile(filePath))
		{
			continue;
		}

		const FString absolutePath = FPaths::ConvertRelativePathToFull(projectDir, filePath);
		TArray<FString> errors;
		if (!FSGDynamicTextAssetCookUtils::ValidateDynamicTextAssetFile(
			absolutePath,
			errors,
			EDataValidationUsecase::PreSubmit))
		{
			FString projectRelativePath = absolutePath;
			FPaths::MakePathRelativeTo(projectRelativePath, *projectDir);

			failureMessages.Add(FText::Format(
				INVTEXT("{0}: {1}"),
				FText::FromString(projectRelativePath),
				FText::FromString(FString::Join(errors, TEXT("\n")))));
		}
	}

	for (const FText& failureMessage : failureMessages)
	{
		AssetFails(InAsset, failureMessage);
	}

	if (failureMessages.IsEmpty())
	{
		AssetPasses(InAsset);
	}

	return GetValidationResult();
}

bool USGDynamicTextAssetChangelistValidator::ShouldValidateFile(const FString& FilePath)
{
	if (FSGDynamicTextAssetFileManager::GetSupportedExtensionForFile(FilePath).IsEmpty())
	{
		return false;
	}

	// Changelist paths can be relative to the project directory, so resolve them before comparing folders.
	const FString projectDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	const FString absolutePath = FPaths::ConvertRelativePathToFull(projectDir, FilePath);

	// The plugin's own files can have a DTA extension without being DTAs, for example the extender manifests.
	return !FPaths::IsUnderDirectory(absolutePath, FSGDynamicTextAssetFileManager::GetInternalFilesRootPath());
}
