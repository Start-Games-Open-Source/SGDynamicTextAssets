// Copyright Start Games, Inc. All Rights Reserved.

#include "Utilities/SGDTAValidationBridge.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Core/ISGDynamicTextAssetProvider.h"
#include "Core/SGDTAValidationGuard.h"
#include "Editor.h"
#include "EditorValidatorBase.h"
#include "EditorValidatorSubsystem.h"
#include "Misc/DataValidation.h"
#include "SGDTAEditorLogs.h"
#include "UObject/Object.h"
#include "UObject/UObjectGlobals.h"

namespace
{
    bool MapIssues(
        const FDataValidationContext& Context,
        int32 FirstIssueIndex,
        const FString& OriginPropertyPath,
        FSGDynamicTextAssetValidationResult& OutResult)
    {
        bool bHasError = false;
        const TArray<FDataValidationContext::FIssue>& issues = Context.GetIssues();

        for (int32 issueIndex = FirstIssueIndex; issueIndex < issues.Num(); ++issueIndex)
        {
            const FDataValidationContext::FIssue& issue = issues[issueIndex];
            const FText message = issue.TokenizedMessage.IsValid()
                ? issue.TokenizedMessage->ToText()
                : issue.Message;

            switch (issue.Severity)
            {
                case EMessageSeverity::Error:
                    OutResult.AddError(message, OriginPropertyPath);
                    bHasError = true;
                    break;

                case EMessageSeverity::Warning:
                case EMessageSeverity::PerformanceWarning:
                    OutResult.AddWarning(message, OriginPropertyPath);
                    break;

                case EMessageSeverity::Info:
                    OutResult.AddInfo(message, OriginPropertyPath);
                    break;

                default:
                    OutResult.AddError(message, OriginPropertyPath);
                    bHasError = true;
                    break;
            }
        }

        return bHasError;
    }

    void AddInvalidStageError(
        EDataValidationResult StageResult,
        bool bStageAddedError,
        const FText& Message,
        const FString& OriginPropertyPath,
        FSGDynamicTextAssetValidationResult& OutResult)
    {
        if (StageResult != EDataValidationResult::Invalid)
        {
            return;
        }

        if (bStageAddedError)
        {
            return;
        }

        OutResult.AddError(Message, OriginPropertyPath);
    }

    bool CanRunProjectValidators(const TCHAR* ValidatorUnavailableReason)
    {
        if (ValidatorUnavailableReason != nullptr)
        {
            UE_LOG(
                LogSGDynamicTextAssetsEditor,
                Warning,
                TEXT("FSGDTAValidationBridge::CanRunProjectValidators: Skipping project validators because Reason(%s). Direct IsDataValid validation still ran."),
                ValidatorUnavailableReason);
            return false;
        }

        FAssetRegistryModule* registryModule = FModuleManager::GetModulePtr<FAssetRegistryModule>(TEXT("AssetRegistry"));
        if (registryModule == nullptr)
        {
            UE_LOG(
                LogSGDynamicTextAssetsEditor,
                Warning,
                TEXT("FSGDTAValidationBridge::CanRunProjectValidators: Skipping project validators because the Asset Registry module is unavailable. Direct IsDataValid validation still ran."));
            return false;
        }

        IAssetRegistry* assetRegistry = registryModule->TryGet();
        if (assetRegistry == nullptr)
        {
            UE_LOG(
                LogSGDynamicTextAssetsEditor,
                Warning,
                TEXT("FSGDTAValidationBridge::CanRunProjectValidators: Skipping project validators because the Asset Registry is unavailable. Direct IsDataValid validation still ran."));
            return false;
        }

        if (assetRegistry->IsLoadingAssets())
        {
            assetRegistry->WaitForCompletion();
            assetRegistry = registryModule->TryGet();

            if (assetRegistry == nullptr)
            {
                UE_LOG(
                    LogSGDynamicTextAssetsEditor,
                    Warning,
                    TEXT("FSGDTAValidationBridge::CanRunProjectValidators: Skipping project validators because the Asset Registry became unavailable after waiting. Direct IsDataValid validation still ran."));
                return false;
            }

            if (assetRegistry->IsLoadingAssets())
            {
                UE_LOG(
                    LogSGDynamicTextAssetsEditor,
                    Warning,
                    TEXT("FSGDTAValidationBridge::CanRunProjectValidators: Skipping project validators because the Asset Registry is still loading after waiting. Direct IsDataValid validation still ran."));
                return false;
            }
        }

        return true;
    }
}

bool FSGDTAValidationBridge::Validate(
    UObject* Object,
    EDataValidationUsecase Usecase,
    FSGDynamicTextAssetValidationResult& OutResult)
{
    UEditorValidatorSubsystem* validatorSubsystem = nullptr;
    const TCHAR* validatorUnavailableReason = nullptr;

    if (GEditor == nullptr)
    {
        validatorUnavailableReason = TEXT("GEditor is unavailable");
    }
    else
    {
        validatorSubsystem = GEditor->GetEditorSubsystem<UEditorValidatorSubsystem>();
        if (validatorSubsystem == nullptr)
        {
            validatorUnavailableReason = TEXT("UEditorValidatorSubsystem is unavailable");
        }
    }

    return ValidateInternal(Object, Usecase, OutResult, validatorSubsystem, validatorUnavailableReason);
}

#if WITH_DEV_AUTOMATION_TESTS
bool FSGDTAValidationBridge::ValidateWithSubsystemForTesting(
    UObject* Object,
    EDataValidationUsecase Usecase,
    FSGDynamicTextAssetValidationResult& OutResult,
    UEditorValidatorSubsystem* ValidatorSubsystem)
{
    const TCHAR* validatorUnavailableReason = nullptr;
    if (ValidatorSubsystem == nullptr)
    {
        validatorUnavailableReason = TEXT("the test seam supplied no editor validator subsystem");
    }

    return ValidateInternal(Object, Usecase, OutResult, ValidatorSubsystem, validatorUnavailableReason);
}
#endif

bool FSGDTAValidationBridge::ValidateInternal(
    UObject* Object,
    EDataValidationUsecase Usecase,
    FSGDynamicTextAssetValidationResult& OutResult,
    UEditorValidatorSubsystem* ValidatorSubsystem,
    const TCHAR* ValidatorUnavailableReason)
{
    OutResult.Reset();

    if (Object == nullptr)
    {
        UE_LOG(
            LogSGDynamicTextAssetsEditor,
            Error,
            TEXT("FSGDTAValidationBridge::ValidateInternal: called with null Object"));
        OutResult.AddError(
            INVTEXT("Cannot validate a null dynamic text asset."),
            TEXT("PluginValidation/Provider"));
        return false;
    }

    const ISGDynamicTextAssetProvider* provider = Cast<ISGDynamicTextAssetProvider>(Object);
    if (provider == nullptr)
    {
        UE_LOG(
            LogSGDynamicTextAssetsEditor,
            Error,
            TEXT("FSGDTAValidationBridge::ValidateInternal: Object(%s) does not implement ISGDynamicTextAssetProvider"),
            *Object->GetPathName());
        OutResult.AddError(
            INVTEXT("The object does not implement ISGDynamicTextAssetProvider."),
            TEXT("PluginValidation/Provider"));
        return false;
    }

    const bool bPluginValidationPassed = provider->Native_ValidateDynamicTextAsset(OutResult);
    if (!bPluginValidationPassed && !OutResult.HasErrors())
    {
        OutResult.AddError(
            INVTEXT("Plugin validation returned failure without an error issue."),
            TEXT("PluginValidation/Provider"));
    }

    const FSGDTAValidationGuard validationGuard(*Object);
    TArray<FAssetData> associatedObjects;
    FDataValidationContext context(false, Usecase, associatedObjects);

    int32 firstIssueIndex = context.GetIssues().Num();
    const UObject* constObject = Object;
    const EDataValidationResult objectResult = constObject->IsDataValid(context);
    const FString objectOrigin(TEXT("EngineValidation/IsDataValid"));
    const bool bObjectAddedError = MapIssues(context, firstIssueIndex, objectOrigin, OutResult);
    AddInvalidStageError(
        objectResult,
        bObjectAddedError,
        INVTEXT("IsDataValid returned Invalid without adding an error issue."),
        objectOrigin,
        OutResult);

    if (ValidatorSubsystem == nullptr)
    {
        const TCHAR* unavailableReason = ValidatorUnavailableReason;
        if (unavailableReason == nullptr)
        {
            unavailableReason = TEXT("UEditorValidatorSubsystem is unavailable");
        }

        CanRunProjectValidators(unavailableReason);
        return OutResult.IsValid();
    }

    if (!CanRunProjectValidators(nullptr))
    {
        return OutResult.IsValid();
    }

    const FAssetData assetData(Object);
    ValidatorSubsystem->ForEachEnabledValidator(
        [Object, &assetData, &context, &OutResult](UEditorValidatorBase* Validator)
        {
            const int32 validatorFirstIssueIndex = context.GetIssues().Num();
            const EDataValidationResult validatorResult = Validator->ValidateLoadedAsset(assetData, Object, context);
            const FString validatorOrigin = FString::Printf(
                TEXT("EngineValidation/%s"),
                *Validator->GetClass()->GetName());
            const bool bValidatorAddedError = MapIssues(
                context,
                validatorFirstIssueIndex,
                validatorOrigin,
                OutResult);
            AddInvalidStageError(
                validatorResult,
                bValidatorAddedError,
                INVTEXT("The project validator returned Invalid without adding an error issue."),
                validatorOrigin,
                OutResult);
            return true;
        });

    return OutResult.IsValid();
}
