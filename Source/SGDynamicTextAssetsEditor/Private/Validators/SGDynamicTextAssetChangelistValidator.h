// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EditorValidatorBase.h"
#include "Misc/DataValidation.h"

#include "SGDynamicTextAssetChangelistValidator.generated.h"

/**
 * Validates modified DTA files in a PreSubmit source control changelist.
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
};
