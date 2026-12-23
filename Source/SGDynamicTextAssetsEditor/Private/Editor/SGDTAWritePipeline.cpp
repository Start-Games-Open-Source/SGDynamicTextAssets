// Copyright Start Games, Inc. All Rights Reserved.

#include "Editor/SGDTAWritePipeline.h"

#include "Core/ISGDynamicTextAssetProvider.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/PlatformFileManager.h"
#include "Management/SGDTAFileManager.h"
#include "Management/SGDynamicTextAssetFileInfo.h"
#include "Serialization/SGDTASerializer.h"
#include "SGDTAEditorLogs.h"
#include "UObject/UObjectBaseUtility.h"
#include "Misc/DataValidation.h"
#include "Utilities/SGDTAValidationBridge.h"
#include "Utilities/SGDTASourceControl.h"

FSGDTABatchWriteDecision FSGDynamicTextAssetWritePipeline::SelectBatchWrites(
    const TArray<FSGDTAPreparedWrite>& Prepared,
    ESGDTABatchValidationAction Action)
{
    FSGDTABatchWriteDecision decision;
    if (Action == ESGDTABatchValidationAction::Cancel)
    {
        decision.bCancelled = true;
        for (int32 index = 0; index < Prepared.Num(); ++index)
        {
            decision.SkippedReasons.Add(index, INVTEXT("The batch save was cancelled."));
        }
        return decision;
    }

    for (int32 index = 0; index < Prepared.Num(); ++index)
    {
        const FSGDTAPreparedWrite& prepared = Prepared[index];
        if (!prepared.IsReady())
        {
            const FText reason = prepared.Reason.IsEmpty()
                ? INVTEXT("The file could not be prepared for saving.")
                : prepared.Reason;
            bool bWasSkipped = prepared.Outcome == ESGDTAPrepareOutcome::SkippedIdentityMismatch;
            if (!bWasSkipped)
            {
                bWasSkipped = prepared.Outcome == ESGDTAPrepareOutcome::SkippedValidationError;
            }
            if (!bWasSkipped)
            {
                bWasSkipped = prepared.Outcome == ESGDTAPrepareOutcome::SkippedBlockedByRoot;
            }
            if (bWasSkipped)
            {
                decision.SkippedReasons.Add(index, reason);
            }
            else
            {
                decision.FailedReasons.Add(index, reason);
            }
            continue;
        }

        if (prepared.Validation.HasErrors())
        {
            decision.SkippedReasons.Add(index, INVTEXT("Validation reported errors."));
            continue;
        }

        if (Action == ESGDTABatchValidationAction::SaveWithoutWarnedFiles
            && prepared.HasWarnings())
        {
            decision.SkippedReasons.Add(index, FText::FromString(prepared.Validation.ToFormattedString().TrimEnd()));
            continue;
        }
        decision.EligibleIndices.Add(index);
    }
    return decision;
}

FSGDTABatchReadOnlyDecision FSGDynamicTextAssetWritePipeline::ResolveReadOnlyBatch(
    const TArray<int32>& CandidateIndices,
    const TSet<int32>& ReadOnlyIndices,
    const TSet<int32>& MakeWritableIndices,
    ESGDTABatchReadOnlyAction Action)
{
    FSGDTABatchReadOnlyDecision decision;
    if (Action == ESGDTABatchReadOnlyAction::Cancel)
    {
        decision.bCancelled = true;
        for (const int32 index : CandidateIndices)
        {
            decision.SkippedReasons.Add(index, INVTEXT("The batch was cancelled at the read-only prompt."));
        }
        return decision;
    }

    for (const int32 index : CandidateIndices)
    {
        if (!ReadOnlyIndices.Contains(index))
        {
            decision.EligibleIndices.Add(index);
            continue;
        }

        if (Action == ESGDTABatchReadOnlyAction::MakeWritable && MakeWritableIndices.Contains(index))
        {
            decision.EligibleIndices.Add(index);
            continue;
        }
        decision.SkippedReasons.Add(index, INVTEXT("The file remains read-only."));
    }
    return decision;
}

FSGDTAPreparedWrite FSGDynamicTextAssetWritePipeline::Prepare(const FString& FilePath, UObject* EditedAsset,
    const FSGDynamicTextAssetVersion& LoadedFileFormatVersion, const FSGDTAWritePolicy& Policy)
{
    FSGDTAWriteTargetState targetState;
    if (!FilePath.IsEmpty() && Cast<ISGDynamicTextAssetProvider>(EditedAsset))
    {
        // Invalid input is rejected without touching the disk
        targetState = GatherWriteTargetState(FilePath);
    }

    return PrepareWithTargetState(FilePath, EditedAsset, LoadedFileFormatVersion, Policy, targetState);
}

FSGDTAPreparedWrite FSGDynamicTextAssetWritePipeline::Prepare(const FString& FilePath, UObject* EditedAsset,
    const FSGDynamicTextAssetVersion& LoadedFileFormatVersion, const FSGDTAWritePolicy& Policy,
    EDataValidationUsecase Usecase)
{
    FSGDTAWriteTargetState targetState;
    if (!FilePath.IsEmpty() && Cast<ISGDynamicTextAssetProvider>(EditedAsset))
    {
        targetState = GatherWriteTargetState(FilePath);
    }

    return PrepareWithTargetState(FilePath, EditedAsset, LoadedFileFormatVersion, Policy, targetState, Usecase);
}

namespace
{
FSGDTAPreparedWrite Internal_PrepareWithTargetState(const FString& FilePath, UObject* EditedAsset,
    const FSGDynamicTextAssetVersion& LoadedFileFormatVersion, const FSGDTAWritePolicy& Policy,
    const FSGDTAWriteTargetState& TargetState, const EDataValidationUsecase* Usecase)
{
    FSGDTAPreparedWrite prepared;
    prepared.FilePath = FilePath;

    if (!EditedAsset)
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Error,
            TEXT("FSGDynamicTextAssetWritePipeline::PrepareWithTargetState: Cannot save FilePath(%s), called with null EditedDynamicTextAsset"),
            *FilePath);
        prepared.Outcome = ESGDTAPrepareOutcome::FailedInvalidInput;
        prepared.Reason = INVTEXT("There is no object to save.");
        return prepared;
    }

    if (FilePath.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Error,
            TEXT("FSGDynamicTextAssetWritePipeline::PrepareWithTargetState: Cannot save, called with empty FilePath"));
        prepared.Outcome = ESGDTAPrepareOutcome::FailedInvalidInput;
        prepared.Reason = INVTEXT("There is no file path to save to.");
        return prepared;
    }

    ISGDynamicTextAssetProvider* provider = Cast<ISGDynamicTextAssetProvider>(EditedAsset);
    if (!provider)
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Error,
            TEXT("FSGDynamicTextAssetWritePipeline::PrepareWithTargetState: Cannot save FilePath(%s), EditedDynamicTextAsset(%s) does not implement ISGDynamicTextAssetProvider"),
            *FilePath, *GetNameSafe(EditedAsset));
        prepared.Outcome = ESGDTAPrepareOutcome::FailedInvalidInput;
        prepared.Reason = INVTEXT("The object is not a dynamic text asset.");
        return prepared;
    }

    prepared.AssetId = provider->GetDynamicTextAssetId();
    prepared.UserFacingId = provider->GetUserFacingId();

    if (TargetState.DiskId.IsValid() && TargetState.DiskId != prepared.AssetId)
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Error,
            TEXT("FSGDynamicTextAssetWritePipeline::PrepareWithTargetState: Refusing to overwrite a different asset FilePath(%s) DiskId(%s) EditedId(%s)"),
            *FilePath, *TargetState.DiskId.ToString(), *prepared.AssetId.ToString());
        prepared.Outcome = ESGDTAPrepareOutcome::SkippedIdentityMismatch;
        prepared.Reason = INVTEXT("The file on disk belongs to a different dynamic text asset.");
        return prepared;
    }

    if (!Policy.bSkipValidation)
    {
        const bool bValidationPassed = Usecase == nullptr
            ? provider->Native_ValidateDynamicTextAsset(prepared.Validation)
            : FSGDTAValidationBridge::Validate(EditedAsset, *Usecase, prepared.Validation);
        if (!bValidationPassed)
        {
            for (const FSGDynamicTextAssetValidationEntry& error : prepared.Validation.Errors)
            {
                UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
                    TEXT("FSGDynamicTextAssetWritePipeline::PrepareWithTargetState: Validation error FilePath(%s) UserFacingId(%s) PropertyPath(%s) Message(%s)"),
                    *FilePath,
                    *provider->GetUserFacingId(),
                    *error.PropertyPath,
                    *error.Message.ToString());
            }

            UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
                TEXT("FSGDynamicTextAssetWritePipeline::PrepareWithTargetState: Cannot save FilePath(%s) UserFacingId(%s) Id(%s), validation failed with IssueCount(%d)"),
                *FilePath,
                *provider->GetUserFacingId(),
                *prepared.AssetId.ToString(),
                prepared.Validation.GetTotalCount());

            prepared.Outcome = ESGDTAPrepareOutcome::SkippedValidationError;
            prepared.Reason = INVTEXT("Validation reported errors.");
            return prepared;
        }

        for (const FSGDynamicTextAssetValidationEntry& warning : prepared.Validation.Warnings)
        {
            UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
                TEXT("FSGDynamicTextAssetWritePipeline::PrepareWithTargetState: Validation warning FilePath(%s) UserFacingId(%s) PropertyPath(%s) Message(%s)"),
                *FilePath,
                *provider->GetUserFacingId(),
                *warning.PropertyPath,
                *warning.Message.ToString());
        }
    }

    prepared.WritePermission = TargetState.WritePermission;
    if (prepared.WritePermission == ESGDTAWritePermission::BlockedByReadOnlyRoot)
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
            TEXT("FSGDynamicTextAssetWritePipeline::PrepareWithTargetState: Cannot save FilePath(%s), it sits in a read-only content root"),
            *FilePath);
        prepared.Outcome = ESGDTAPrepareOutcome::SkippedBlockedByRoot;
        prepared.Reason = INVTEXT("The file is in a read-only content root.");
        return prepared;
    }

    const TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForFile(FilePath);
    if (!serializer.IsValid())
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Error,
            TEXT("FSGDynamicTextAssetWritePipeline::PrepareWithTargetState: No serializer found for FilePath(%s)"), *FilePath);
        prepared.Outcome = ESGDTAPrepareOutcome::FailedInvalidInput;
        prepared.Reason = INVTEXT("No serializer handles this file extension.");
        return prepared;
    }

    if (!serializer->SerializeProvider(provider, prepared.SerializedText))
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Error,
            TEXT("FSGDynamicTextAssetWritePipeline::PrepareWithTargetState: Failed to serialize FilePath(%s)"), *FilePath);
        prepared.Outcome = ESGDTAPrepareOutcome::FailedSerialize;
        prepared.Reason = INVTEXT("The object could not be serialized.");
        return prepared;
    }

    const FSGDynamicTextAssetVersion currentFormatVersion = serializer->GetFileFormatVersion();
    const bool bSameMajor = LoadedFileFormatVersion.IsValid() && LoadedFileFormatVersion.Major == currentFormatVersion.Major;
    if (bSameMajor && LoadedFileFormatVersion != currentFormatVersion)
    {
        if (!serializer->MigrateFileFormat(prepared.SerializedText, LoadedFileFormatVersion, currentFormatVersion))
        {
            UE_LOG(LogSGDynamicTextAssetsEditor, Error,
                TEXT("FSGDynamicTextAssetWritePipeline::PrepareWithTargetState: Format migration failed for FilePath(%s)"), *FilePath);
            prepared.Outcome = ESGDTAPrepareOutcome::FailedMigration;
            prepared.Reason = INVTEXT("The file format migration failed.");
            return prepared;
        }
        UE_LOG(LogSGDynamicTextAssetsEditor, Log,
            TEXT("FSGDynamicTextAssetWritePipeline::PrepareWithTargetState: Auto-upgraded file format OldVersion(%s) NewVersion(%s) for FilePath(%s)"),
            *LoadedFileFormatVersion.ToString(), *currentFormatVersion.ToString(), *FilePath);
    }

    prepared.FormatVersionAfterWrite = currentFormatVersion;
    prepared.Outcome = ESGDTAPrepareOutcome::Ready;
    return prepared;
}
}

FSGDTAPreparedWrite FSGDynamicTextAssetWritePipeline::PrepareWithTargetState(const FString& FilePath, UObject* EditedAsset,
    const FSGDynamicTextAssetVersion& LoadedFileFormatVersion, const FSGDTAWritePolicy& Policy,
    const FSGDTAWriteTargetState& TargetState)
{
    return Internal_PrepareWithTargetState(
        FilePath, EditedAsset, LoadedFileFormatVersion, Policy, TargetState, nullptr);
}

FSGDTAPreparedWrite FSGDynamicTextAssetWritePipeline::PrepareWithTargetState(const FString& FilePath, UObject* EditedAsset,
    const FSGDynamicTextAssetVersion& LoadedFileFormatVersion, const FSGDTAWritePolicy& Policy,
    const FSGDTAWriteTargetState& TargetState, EDataValidationUsecase Usecase)
{
    return Internal_PrepareWithTargetState(
        FilePath, EditedAsset, LoadedFileFormatVersion, Policy, TargetState, &Usecase);
}

FSGDTACommitResult FSGDynamicTextAssetWritePipeline::Commit(const FSGDTAPreparedWrite& Prepared, const FSGDTAWritePolicy& Policy)
{
    FSGDTACommitResult result;

    if (!Prepared.IsReady())
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Error,
            TEXT("FSGDynamicTextAssetWritePipeline::Commit: Cannot write FilePath(%s), the prepared write is not Ready"),
            *Prepared.FilePath);
        result.Outcome = ESGDTACommitOutcome::FailedNotReady;
        result.Reason = INVTEXT("The file was not prepared for writing.");
        return result;
    }

    if (Policy.bRepeatIdentityGuard)
    {
        const FSGDynamicTextAssetId diskId = Internal_ReadDiskId(Prepared.FilePath);
        if (diskId.IsValid() && diskId != Prepared.AssetId)
        {
            UE_LOG(LogSGDynamicTextAssetsEditor, Error,
                TEXT("FSGDynamicTextAssetWritePipeline::Commit: Refusing to overwrite a different asset FilePath(%s) DiskId(%s) EditedId(%s)"),
                *Prepared.FilePath, *diskId.ToString(), *Prepared.AssetId.ToString());
            result.Outcome = ESGDTACommitOutcome::SkippedIdentityMismatch;
            result.Reason = INVTEXT("The file on disk now belongs to a different dynamic text asset.");
            return result;
        }
    }

    if (Policy.bRunSourceControlPreflight)
    {
        FString otherUser;
        if (!RunSourceControlPreflight(Prepared.FilePath, otherUser))
        {
            UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
                TEXT("FSGDynamicTextAssetWritePipeline::Commit: Cannot save FilePath(%s), checked out by OtherUser(%s)"),
                *Prepared.FilePath, *otherUser);
            result.Outcome = ESGDTACommitOutcome::SkippedCheckedOutByOther;
            result.CheckedOutByUser = otherUser;
            result.Reason = FText::Format(INVTEXT("The file is checked out by {0}."), FText::FromString(otherUser));
            return result;
        }
    }

    // The scan subsystem consumes this broadcast as the single manifest update path for toolkit saves
    // and direct writes alike.
    if (!FSGDynamicTextAssetFileManager::WriteRawFileContents(Prepared.FilePath, Prepared.SerializedText, Policy.bAutoCheckOut,
        /*bBroadcastChange*/ true, Prepared.AssetId.GetGuid()))
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Error,
            TEXT("FSGDynamicTextAssetWritePipeline::Commit: Failed to write FilePath(%s)"), *Prepared.FilePath);
        result.Outcome = ESGDTACommitOutcome::FailedWrite;
        result.Reason = INVTEXT("The file could not be written.");
        return result;
    }

    result.Outcome = ESGDTACommitOutcome::Written;
    result.FormatVersionAfterWrite = Prepared.FormatVersionAfterWrite;
    return result;
}

bool FSGDynamicTextAssetWritePipeline::RunSourceControlPreflight(const FString& FilePath, FString& OutOtherUser)
{
    if (!FSGDynamicTextAssetSourceControl::IsCheckedOutByOther(FilePath, OutOtherUser))
    {
        return true;
    }

    if (OutOtherUser.IsEmpty())
    {
        OutOtherUser = TEXT("another user");
    }
    return false;
}

FSGDTAWriteTargetState FSGDynamicTextAssetWritePipeline::GatherWriteTargetState(const FString& FilePath)
{
    FSGDTAWriteTargetState targetState;
    if (FilePath.IsEmpty())
    {
        return targetState;
    }

    targetState.DiskId = Internal_ReadDiskId(FilePath);
    targetState.WritePermission = QueryWritePermission(FilePath);
    return targetState;
}

ESGDTAWritePermission FSGDynamicTextAssetWritePipeline::QueryWritePermission(const FString& FilePath)
{
    // Read-only content roots are not detected yet. When they are, they are answered here before the file attribute.
    IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
    if (platformFile.FileExists(*FilePath) && platformFile.IsReadOnly(*FilePath))
    {
        return ESGDTAWritePermission::ReadOnlyOnDisk;
    }

    return ESGDTAWritePermission::Writable;
}

FSGDynamicTextAssetId FSGDynamicTextAssetWritePipeline::Internal_ReadDiskId(const FString& FilePath)
{
    if (!FSGDynamicTextAssetFileManager::FileExists(FilePath))
    {
        return FSGDynamicTextAssetId();
    }

    return FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(FilePath).Id;
}
