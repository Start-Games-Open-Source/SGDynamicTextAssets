// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "Core/SGDynamicTextAsset.h"
#include "EditorValidatorBase.h"
#include "Misc/DataValidation.h"

#include "SGDTADataValidationTestTypes.generated.h"

/** Configurable transient DTA fixture for validation bridge automation tests. */
UCLASS(NotBlueprintable, NotBlueprintType, Hidden)
class USGDTATestDataValidationAsset : public USGDynamicTextAsset
{
	GENERATED_BODY()

public:
	/** Sets the engine result and optional context issue until the test state is reset. */
	static void ConfigureEngineResponse(
		EDataValidationResult Result,
		bool bAddIssue,
		EMessageSeverity::Type IssueSeverity,
		const FText& IssueMessage);

	/** Enables per-test response and usecase recording. */
	static void BeginTestState();

	/** Restores the inert defaults and clears the recorded usecase. */
	static void ResetTestState();

	// UObject overrides
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
	// ~UObject overrides
};

/** Configurable native validator that declines all assets outside explicit test setup. */
UCLASS(NotBlueprintable, NotBlueprintType)
class USGDTATestDataValidationValidator : public UEditorValidatorBase
{
	GENERATED_BODY()

public:
	/** Controls whether the validator accepts the test DTA and passes or fails it. */
	static void Configure(bool bEnabled, bool bShouldFail);

	/** Restores the validator's inert defaults and clears its call counts. */
	static void ResetTestState();

	/** Returns the number of validation implementation calls observed by this validator. */
	static int32 GetValidationCallCount();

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
