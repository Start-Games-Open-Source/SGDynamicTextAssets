// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#include "SGDTASourceControl.generated.h"

/** Failure to check out one path during a batch operation. */
struct SGDYNAMICTEXTASSETSEDITOR_API FSGDTASourceControlFileFailure
{
	/** Absolute path that could not be checked out. */
	FString FilePath = FString();

	/** User-facing reason why checkout failed or was refused. */
	FText Reason = FText::GetEmpty();

	/** A lock skips the file rather than counting as a failed write. */
	uint8 bCheckedOutByOther : 1 = false;
};

/**
 * Source control status for dynamic text asset files.
 * Maps to Unreal's internal source control states.
 */
UENUM(BlueprintType)
enum class ESGDynamicTextAssetSourceControlStatus : uint8
{
	/** Status not determined */
	Unknown	UMETA(DisplayName = "Unknown"),

	/** File not tracked by source control */
	NotInSourceControl UMETA(DisplayName = "Not In Source Control"),

	/** File marked for add */
	Added UMETA(DisplayName = "Added"),

	/** File checked out by current user */
	CheckedOut UMETA(DisplayName = "Checked Out"),

	/** File checked out by another user */
	CheckedOutByOther UMETA(DisplayName = "Checked Out By Other"),

	/** File is tracked but not checked out */
	NotCheckedOut UMETA(DisplayName = "Not Checked Out"),

	/** File has local modifications */
	ModifiedLocally UMETA(DisplayName = "Modified Locally"),

	/** File marked for delete */
	MarkedForDelete UMETA(DisplayName = "Marked For Delete")
};

/**
 * Static utility class providing thin wrappers around Unreal's ISourceControlModule.
 * Used for managing source control operations on dynamic text asset files.
 */
class SGDYNAMICTEXTASSETSEDITOR_API FSGDynamicTextAssetSourceControl
{
public:
	/**
	 * Checks out a file from source control.
	 * @param FilePath Full path to the file to check out.
	 * @return True if the checkout was successful or file is already checked out by current user.
	 */
	static bool CheckOutFile(const FString& FilePath);

	/**
	 * Reverts a file in source control, discarding local changes.
	 * @param FilePath Full path to the file to revert.
	 * @return True if the revert was successful.
	 */
	static bool RevertFile(const FString& FilePath);

	/**
	 * Marks a file for add in source control.
	 * @param FilePath Full path to the file to mark for add.
	 * @return True if the file was successfully marked for add.
	 */
	static bool MarkForAdd(const FString& FilePath);

	/**
	 * Marks a file for delete in source control.
	 * @param FilePath Full path to the file to mark for delete.
	 * @return True if the file was successfully marked for delete.
	 */
	static bool MarkForDelete(const FString& FilePath);

	/**
	 * Gets the current source control status of a file.
	 * @param FilePath Full path to the file to check.
	 * @return The source control status of the file.
	 */
	static ESGDynamicTextAssetSourceControlStatus GetFileStatus(const FString& FilePath);

	/**
	 * Checks if a file is checked out by another user.
	 * @param FilePath Full path to the file to check.
	 * @param OutUsername If checked out by another user, contains their username.
	 * @return True if the file is checked out by another user.
	 */
	static bool IsCheckedOutByOther(const FString& FilePath, FString& OutUsername);

	/**
	 * Checks if source control is enabled and available.
	 * @return True if source control is enabled and connected.
	 */
	static bool IsSourceControlEnabled();

	/**
	 * Checks whether the active provider uses a checkout / lock workflow.
	 * Perforce and Subversion return true; Git (modify-in-place) returns false.
	 * Used to gate checkout-specific status and UI so each provider reads correctly.
	 *
	 * @return False when source control is disabled, otherwise the provider's UsesCheckout() value.
	 */
	static bool ProviderUsesCheckout();

	/**
	 * Checks out multiple files from source control.
	 * @param FilePaths Array of full paths to the files to check out.
	 * @return True if all checkouts were successful.
	 */
	static bool CheckOutFiles(const TArray<FString>& FilePaths);

	/**
	 * Checks out eligible files with one provider operation and reports each file that could not be checked out.
	 *
	 * @param FilePaths Paths that passed the caller's source-control preflight
	 * @param OutFailures Per-file failures; cleared before processing
	 * @return True when every path was writable from source control's perspective
	 */
	static bool CheckOutFiles(const TArray<FString>& FilePaths, TArray<FSGDTASourceControlFileFailure>& OutFailures);

	/**
	 * Marks multiple files for add in source control.
	 * @param FilePaths Array of full paths to the files to mark for add.
	 * @return True if all files were successfully marked for add.
	 */
	static bool MarkFilesForAdd(const TArray<FString>& FilePaths);
};
