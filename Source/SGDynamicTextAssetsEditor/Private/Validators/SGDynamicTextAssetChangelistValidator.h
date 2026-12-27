// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EditorValidatorBase.h"
#include "Misc/DataValidation.h"

#include "SGDynamicTextAssetChangelistValidator.generated.h"

/**
 * Validates modified DTA files in a PreSubmit source control changelist.
 * Skips the plugin's internal files folder, whose files are not DTAs.
 */
UCLASS()
class USGDynamicTextAssetChangelistValidator : public UEditorValidatorBase
{
	GENERATED_BODY()

public:
	// UEditorValidatorBase overrides
	virtual bool CanValidateAsset_Implementation(
		const FAssetData& InAssetData,
		UObject* InObject,
		FDataValidationContext& InContext) const override;
	virtual EDataValidationResult ValidateLoadedAsset_Implementation(
		const FAssetData& InAssetData,
		UObject* InAsset,
		FDataValidationContext& InContext) override;
	// ~UEditorValidatorBase overrides

private:
	/**
	 * Returns whether the changelist check covers a modified file.
	 *
	 * @param FilePath Path of the modified file, absolute or relative to the project directory
	 * @return True if the file has a supported DTA extension and is not under the plugin's internal files folder
	 */
	static bool ShouldValidateFile(const FString& FilePath);
};
