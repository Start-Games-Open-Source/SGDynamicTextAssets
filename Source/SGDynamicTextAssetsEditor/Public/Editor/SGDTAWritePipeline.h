// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/SGDTAValidationResult.h"
#include "Core/SGDynamicTextAssetId.h"
#include "Core/SGDynamicTextAssetVersion.h"

class UObject;
enum class EDataValidationUsecase : uint8;

/** What the file system (and, later, the content roots) says about writing one file. */
enum class ESGDTAWritePermission : uint8
{
    /** The file can be written, or does not exist yet. */
    Writable,

    /** The file sits in a read-only content root and must never be saved. */
    BlockedByReadOnlyRoot,

    /** The OS read-only attribute is set on the file. Not an error: callers decide how to resolve it. */
    ReadOnlyOnDisk
};

/** Result of the prepare step for one file. */
enum class ESGDTAPrepareOutcome : uint8
{
    /** Everything passed. The serialized text is ready to commit. */
    Ready,

    /** The inputs were unusable (null object, empty path, object is not a provider, no serializer). */
    FailedInvalidInput,

    /** The file on disk belongs to a different dynamic text asset. */
    SkippedIdentityMismatch,

    /** Validation reported at least one error. */
    SkippedValidationError,

    /** The file sits in a read-only content root. */
    SkippedBlockedByRoot,

    /** The serializer could not produce text for the object. */
    FailedSerialize,

    /** The same-major file format migration failed. */
    FailedMigration
};

/** Result of the commit step for one file. */
enum class ESGDTACommitOutcome : uint8
{
    /** The file was written. */
    Written,

    /** The prepared write was not Ready, so nothing was attempted. */
    FailedNotReady,

    /** Commit repeated the identity guard and the file now belongs to a different asset. */
    SkippedIdentityMismatch,

    /** Source control reports the file checked out by another user. */
    SkippedCheckedOutByOther,

    /** The file write itself failed. */
    FailedWrite
};

/** User choice applied to a prepared batch after its single validation report. */
enum class ESGDTABatchValidationAction : uint8
{
    SaveAll,
    SaveWithoutWarnedFiles,
    SaveRemainingFiles,
    Cancel
};

/** User choice applied after the batch re-queries read-only attributes. */
enum class ESGDTABatchReadOnlyAction : uint8
{
    MakeWritable,
    Skip,
    Cancel
};

/** Pure selection result from a validation decision. Indices refer to the supplied prepared array. */
struct SGDYNAMICTEXTASSETSEDITOR_API FSGDTABatchWriteDecision
{
    /** Prepared-array indices that may continue to source-control preflight. */
    TArray<int32> EligibleIndices = {};

    /** Prepared-array indices excluded with a user-facing reason. */
    TMap<int32, FText> SkippedReasons = {};

    /** Prepared-array indices that failed during preparation. */
    TMap<int32, FText> FailedReasons = {};

    /** True when the user cancelled the validation decision. */
    uint8 bCancelled : 1 = false;
};

/** Pure selection result from a read-only decision. Indices refer to the supplied candidate array. */
struct SGDYNAMICTEXTASSETSEDITOR_API FSGDTABatchReadOnlyDecision
{
    /** Candidate-array indices that may be written after read-only resolution. */
    TArray<int32> EligibleIndices = {};

    /** Candidate-array indices excluded with a user-facing reason. */
    TMap<int32, FText> SkippedReasons = {};

    /** True when the user cancelled the read-only decision. */
    uint8 bCancelled : 1 = false;
};

/** Switches that tell the write pipeline how a caller wants to save. */
struct SGDYNAMICTEXTASSETSEDITOR_API FSGDTAWritePolicy
{
    /** Skips validation entirely (the editor shutdown dialog does this). */
    uint8 bSkipValidation : 1 = 0;

    /** Repeats the identity guard immediately before the write, for callers that show a dialog between prepare and commit. */
    uint8 bRepeatIdentityGuard : 1 = 0;

    /** Runs the "checked out by another user" check before the write. */
    uint8 bRunSourceControlPreflight : 1 = 1;

    /** Lets the file manager check an existing file out as part of the write. A batch that already checked files out turns this off. */
    uint8 bAutoCheckOut : 1 = 1;
};

/** What the disk says about the file an edited object will be written to. Gathered once so the rules can run without disk. */
struct SGDYNAMICTEXTASSETSEDITOR_API FSGDTAWriteTargetState
{
    /** The write-permission seam's answer for the file. */
    ESGDTAWritePermission WritePermission = ESGDTAWritePermission::Writable;
    
    /** The id stored in the file on disk. Invalid when the file does not exist or carries no id. */
    FSGDynamicTextAssetId DiskId;
};

/** Everything prepare learned about one file. Holds no disk state, so a caller can inspect it freely. */
struct SGDYNAMICTEXTASSETSEDITOR_API FSGDTAPreparedWrite
{
    /** @return True when the text is ready to commit. */
    bool IsReady() const { return Outcome == ESGDTAPrepareOutcome::Ready; }

    /** @return True when validation produced warnings the caller may want to confirm. */
    bool HasWarnings() const { return Validation.HasWarnings(); }
    
        /** Why the file is or is not ready. A default constructed result is not ready. */
    ESGDTAPrepareOutcome Outcome = ESGDTAPrepareOutcome::FailedInvalidInput;

    /** The write-permission seam's answer. Only meaningful once validation and the identity guard passed. */
    ESGDTAWritePermission WritePermission = ESGDTAWritePermission::Writable;
    
    /** The revision of the edited object that the text was serialized from. Filled in by callers that track one. */
    uint32 PreparedRevision = 0;
    
    /** The file format version the file will have after a successful write. */
    FSGDynamicTextAssetVersion FormatVersionAfterWrite;
    
    /** Absolute path the text will be written to. */
    FString FilePath;

    /** The user facing id of the object, for reports. */
    FString UserFacingId;
    
    /** Short reason for a non-Ready outcome. Empty when Ready. */
    FText Reason;
    
    /** The serialized file contents, migrated to the current file format when needed. */
    FString SerializedText;

    /** Validation errors and warnings. Empty when validation was skipped. */
    FSGDynamicTextAssetValidationResult Validation;

    /** The id of the object that produced the text, used to repeat the identity guard and for the change broadcast. */
    FSGDynamicTextAssetId AssetId;
};

/** Everything commit learned about one file. */
struct SGDYNAMICTEXTASSETSEDITOR_API FSGDTACommitResult
{
    /** @return True when the file was written. */
    bool WasWritten() const { return Outcome == ESGDTACommitOutcome::Written; }
    
    /** Why the file was or was not written. */
    ESGDTACommitOutcome Outcome = ESGDTACommitOutcome::FailedWrite;

    /** The file format version the file now has. Only valid when Outcome is Written. */
    FSGDynamicTextAssetVersion FormatVersionAfterWrite;
    
    /** Short reason for a non-Written outcome. Empty when Written. */
    FText Reason;

    /** The user who has the file checked out, when Outcome is SkippedCheckedOutByOther. */
    FString CheckedOutByUser;
};

/**
 * The write path for editing a dynamic text asset file, split in two steps and free of UI.
 * Callers own every dialog: they read the results and decide what to show.
 * Game thread only, because the source control calls are.
 */
class SGDYNAMICTEXTASSETSEDITOR_API FSGDynamicTextAssetWritePipeline
{
public:
    /**
     * Applies warning and error outcomes without UI or disk access.
     *
     * @param Prepared Prepared writes in caller order
     * @param Action User choice from the validation report
     * @return Eligible writes and per-index skip reasons
     */
    static FSGDTABatchWriteDecision SelectBatchWrites(
        const TArray<FSGDTAPreparedWrite>& Prepared,
        ESGDTABatchValidationAction Action);

    /**
     * Applies a read-only decision without UI or disk access.
     *
     * @param CandidateIndices Files remaining after source-control preflight and checkout
     * @param ReadOnlyIndices Subset still read-only after checkout
     * @param MakeWritableIndices Read-only subset checked by the user
     * @param Action User choice from the read-only dialog
     * @return Eligible writes and per-index skip reasons
     */
    static FSGDTABatchReadOnlyDecision ResolveReadOnlyBatch(
        const TArray<int32>& CandidateIndices,
        const TSet<int32>& ReadOnlyIndices,
        const TSet<int32>& MakeWritableIndices,
        ESGDTABatchReadOnlyAction Action);
    
    /**
     * Runs every rule that decides whether an edited object can be saved, in a fixed order:
     * input checks, identity guard, validation, write permission, serialization and format migration.
     * Writes nothing, never calls source control and never shows a dialog. It reads only the target file's
     * id and read-only attribute (through GatherWriteTargetState); callers that must stay off disk use
     * PrepareWithTargetState instead.
     *
     * @param FilePath Absolute path the object will be written to
     * @param EditedAsset The object to save (must implement ISGDynamicTextAssetProvider)
     * @param LoadedFileFormatVersion The file format version the file had when it was loaded
     * @param Policy Switches for this save
     * @return The outcome plus the serialized text and validation result
     */
    static FSGDTAPreparedWrite Prepare(const FString& FilePath, UObject* EditedAsset,
        const FSGDynamicTextAssetVersion& LoadedFileFormatVersion, const FSGDTAWritePolicy& Policy);

    /**
     * Prepares an authoring write using the specified engine validation usecase.
     *
     * @param FilePath Absolute path the object will be written to
     * @param EditedAsset The object to save (must implement ISGDynamicTextAssetProvider)
     * @param LoadedFileFormatVersion The file format version the file had when it was loaded
     * @param Policy Switches for this save
     * @param Usecase Engine validation usecase for the authoring trigger
     * @return The outcome plus the serialized text and validation result
     */
    static FSGDTAPreparedWrite Prepare(const FString& FilePath, UObject* EditedAsset,
        const FSGDynamicTextAssetVersion& LoadedFileFormatVersion, const FSGDTAWritePolicy& Policy,
        EDataValidationUsecase Usecase);

    /**
     * The same rules as Prepare, with the disk state supplied by the caller. Touches no disk at all, so batch
     * rules and tests can run in memory.
     *
     * @param FilePath Absolute path the object will be written to (its extension picks the serializer)
     * @param EditedAsset The object to save (must implement ISGDynamicTextAssetProvider)
     * @param LoadedFileFormatVersion The file format version the file had when it was loaded
     * @param Policy Switches for this save
     * @param TargetState What the disk says about the target file
     * @return The outcome plus the serialized text and validation result
     */
    static FSGDTAPreparedWrite PrepareWithTargetState(const FString& FilePath, UObject* EditedAsset,
        const FSGDynamicTextAssetVersion& LoadedFileFormatVersion, const FSGDTAWritePolicy& Policy,
        const FSGDTAWriteTargetState& TargetState);

    /**
     * Prepares a write with supplied disk state and an explicit engine validation usecase.
     *
     * @param FilePath Absolute path the object will be written to
     * @param EditedAsset The object to save (must implement ISGDynamicTextAssetProvider)
     * @param LoadedFileFormatVersion The file format version the file had when it was loaded
     * @param Policy Switches for this save
     * @param TargetState What the disk says about the target file
     * @param Usecase Engine validation usecase for the authoring trigger
     * @return The outcome plus the serialized text and validation result
     */
    static FSGDTAPreparedWrite PrepareWithTargetState(const FString& FilePath, UObject* EditedAsset,
        const FSGDynamicTextAssetVersion& LoadedFileFormatVersion, const FSGDTAWritePolicy& Policy,
        const FSGDTAWriteTargetState& TargetState, EDataValidationUsecase Usecase);

    /**
     * Reads the file's stored id and asks the write-permission seam about it.
     *
     * @param FilePath Absolute path of the file
     * @return The disk state the prepare rules need
     */
    static FSGDTAWriteTargetState GatherWriteTargetState(const FString& FilePath);

    /**
     * Writes a prepared file: optionally repeats the identity guard, runs the "checked out by another user"
     * check, then writes the text and broadcasts the file change. Source control check-out happens in the
     * write when the policy allows it. When the policy repeats the identity guard, this reads the file's id
     * from disk again.
     *
     * @param Prepared A Ready result from Prepare
     * @param Policy Switches for this save
     * @return The outcome of the write
     */
    static FSGDTACommitResult Commit(const FSGDTAPreparedWrite& Prepared, const FSGDTAWritePolicy& Policy);

    /**
     * The "checked out by another user" check on its own, so a batch can run it once before any write.
     *
     * @param FilePath Absolute path of the file
     * @param OutOtherUser Display name on refusal, or "another user" if the provider withholds the name
     * @return True when the file can be written as far as source control is concerned
     */
    static bool RunSourceControlPreflight(const FString& FilePath, FString& OutOtherUser);

    /**
     * The single write-permission seam. Answers from the file's OS read-only attribute for now.
     *
     * @param FilePath Absolute path of the file
     * @return Whether the file is writable, blocked by a read-only content root or read-only on disk
     */
    static ESGDTAWritePermission QueryWritePermission(const FString& FilePath);

private:
    
    /** @return The id stored in the file, or an invalid id when the file does not exist or carries none. */
    static FSGDynamicTextAssetId Internal_ReadDiskId(const FString& FilePath);
};
