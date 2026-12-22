// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** The user's choice after reviewing a batch validation report. */
enum class ESGDTABatchValidationChoice : uint8
{
    SaveAll,
    SaveWithoutWarnedFiles,
    SaveRemainingFiles,
    Cancel
};

/** The user's choice for files that remain read-only after source control checkout. */
enum class ESGDTAReadOnlyChoice : uint8
{
    MakeWritable,
    Skip,
    Cancel
};

/** The user's choice when closing a property matrix with unsaved edits. */
enum class ESGDTAMatrixCloseChoice : uint8
{
    SaveAll,
    Revert,
    Cancel
};

/** UI-only dialogs for matrix save and close decisions. The batch rules themselves remain outside Slate. */
class SGDYNAMICTEXTASSETSEDITOR_API FSGDTABatchDialog
{
public:
    /** Shows grouped errors and warnings and returns the selected save policy. */
    static ESGDTABatchValidationChoice ShowValidationReport(const FText& Report, bool bHasWarnings);

    /** Shows the remaining read-only files and returns selected paths for Make Writable. */
    static ESGDTAReadOnlyChoice ShowReadOnlyFiles(
        const TArray<FString>& FilePaths,
        TArray<FString>& OutMakeWritablePaths);

    /** Lists one user-facing ID per unsaved asset. Dismissing the prompt cancels the close. */
    static ESGDTAMatrixCloseChoice ShowMatrixClosePrompt(const TArray<FString>& UserFacingIds);
};
