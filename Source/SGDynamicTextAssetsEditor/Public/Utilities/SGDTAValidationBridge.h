// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#include "Core/SGDTAValidationResult.h"

class UEditorValidatorSubsystem;
class UObject;
enum class EDataValidationUsecase : uint8;

/**
 * Runs plugin and engine validation for one dynamic text asset.
 * The object must implement ISGDynamicTextAssetProvider.
 */
class SGDYNAMICTEXTASSETSEDITOR_API FSGDTAValidationBridge final
{
public:
    /**
     * Validates the provider first, then UObject::IsDataValid and enabled project validators.
     *
     * @param Object The dynamic text asset to validate
     * @param Usecase The engine validation usecase for this run
     * @param OutResult Receives plugin and engine validation issues
     * @return True when the combined result contains no errors
     */
    static bool Validate(UObject* Object, EDataValidationUsecase Usecase, FSGDynamicTextAssetValidationResult& OutResult);

#if WITH_DEV_AUTOMATION_TESTS
    /** Internal test-only entry point for exercising the unavailable-subsystem fallback. */
    static bool ValidateWithSubsystemForTesting(
        UObject* Object,
        EDataValidationUsecase Usecase,
        FSGDynamicTextAssetValidationResult& OutResult,
        UEditorValidatorSubsystem* ValidatorSubsystem);
#endif

private:
    static bool ValidateInternal(
        UObject* Object,
        EDataValidationUsecase Usecase,
        FSGDynamicTextAssetValidationResult& OutResult,
        UEditorValidatorSubsystem* ValidatorSubsystem,
        const TCHAR* ValidatorUnavailableReason);
};
