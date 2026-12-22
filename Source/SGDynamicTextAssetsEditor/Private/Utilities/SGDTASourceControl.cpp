// Copyright Start Games, Inc. All Rights Reserved.

#include "Utilities/SGDTASourceControl.h"

#include "ISourceControlModule.h"
#include "ISourceControlProvider.h"
#include "SourceControlOperations.h"
#include "SourceControlHelpers.h"

bool FSGDynamicTextAssetSourceControl::CheckOutFile(const FString& FilePath)
{
	if (!IsSourceControlEnabled())
	{
		return true;
	}

	ISourceControlProvider& SourceControlProvider = ISourceControlModule::Get().GetProvider();
	const FSourceControlStatePtr FileState = SourceControlProvider.GetState(FilePath, EStateCacheUsage::Use);
	
	if (!FileState.IsValid())
	{
		return false;
	}

	// Already checked out by us
	if (FileState->IsCheckedOut())
	{
		return true;
	}

	// Can't check out if someone else has it
	if (FileState->IsCheckedOutOther())
	{
		return false;
	}

	// Not in source control - nothing to check out
	if (!FileState->IsSourceControlled())
	{
		return true;
	}

	TArray<FString> FilesToCheckOut;
	FilesToCheckOut.Add(FilePath);
	
	return SourceControlProvider.Execute(ISourceControlOperation::Create<FCheckOut>(), FilesToCheckOut) == ECommandResult::Succeeded;
}

bool FSGDynamicTextAssetSourceControl::RevertFile(const FString& FilePath)
{
	if (!IsSourceControlEnabled())
	{
		return false;
	}

	ISourceControlProvider& SourceControlProvider = ISourceControlModule::Get().GetProvider();
	
	TArray<FString> FilesToRevert;
	FilesToRevert.Add(FilePath);
	
	return SourceControlProvider.Execute(ISourceControlOperation::Create<FRevert>(), FilesToRevert) == ECommandResult::Succeeded;
}

bool FSGDynamicTextAssetSourceControl::MarkForAdd(const FString& FilePath)
{
	if (!IsSourceControlEnabled())
	{
		return true;
	}

	ISourceControlProvider& SourceControlProvider = ISourceControlModule::Get().GetProvider();
	const FSourceControlStatePtr FileState = SourceControlProvider.GetState(FilePath, EStateCacheUsage::Use);
	
	if (FileState.IsValid() && FileState->IsSourceControlled())
	{
		// Already in source control
		return true;
	}

	TArray<FString> FilesToAdd;
	FilesToAdd.Add(FilePath);
	
	return SourceControlProvider.Execute(ISourceControlOperation::Create<FMarkForAdd>(), FilesToAdd) == ECommandResult::Succeeded;
}

bool FSGDynamicTextAssetSourceControl::MarkForDelete(const FString& FilePath)
{
	if (!IsSourceControlEnabled())
	{
		return true;
	}

	ISourceControlProvider& SourceControlProvider = ISourceControlModule::Get().GetProvider();
	
	TArray<FString> FilesToDelete;
	FilesToDelete.Add(FilePath);
	
	return SourceControlProvider.Execute(ISourceControlOperation::Create<FDelete>(), FilesToDelete) == ECommandResult::Succeeded;
}

ESGDynamicTextAssetSourceControlStatus FSGDynamicTextAssetSourceControl::GetFileStatus(const FString& FilePath)
{
	if (!IsSourceControlEnabled())
	{
		return ESGDynamicTextAssetSourceControlStatus::Unknown;
	}

	ISourceControlProvider& SourceControlProvider = ISourceControlModule::Get().GetProvider();
	FSourceControlStatePtr FileState = SourceControlProvider.GetState(FilePath, EStateCacheUsage::Use);
	
	if (!FileState.IsValid())
	{
		return ESGDynamicTextAssetSourceControlStatus::Unknown;
	}
	if (!FileState->IsSourceControlled())
	{
		return ESGDynamicTextAssetSourceControlStatus::NotInSourceControl;
	}
	if (FileState->IsAdded())
	{
		return ESGDynamicTextAssetSourceControlStatus::Added;
	}
	// Before the checked-out branches: a delete-opened file also reports as opened
	// under some providers, and marked-for-delete is the more specific state.
	if (FileState->IsDeleted())
	{
		return ESGDynamicTextAssetSourceControlStatus::MarkedForDelete;
	}
	if (FileState->IsCheckedOutOther())
	{
		return ESGDynamicTextAssetSourceControlStatus::CheckedOutByOther;
	}
	// Check IsModified() before IsCheckedOut(): the states are mutually exclusive here, so testing
	// modification first lets CheckedOut mean specifically "checked out but unmodified" (a clean
	// checkout) instead of masking a checked-out file that also has local edits. Callers that gate on
	// actual local changes (such as Revert) rely on this distinction.
	if (FileState->IsModified())
	{
		return ESGDynamicTextAssetSourceControlStatus::ModifiedLocally;
	}
	// Gate CheckedOut on the provider's checkout model. Git aliases IsCheckedOut() to
	// IsSourceControlled(), so a clean tracked Git file would otherwise read as CheckedOut.
	// On Git this falls through to NotCheckedOut; Perforce / SVN (checkout providers) are unchanged.
	if (FileState->IsCheckedOut() && ProviderUsesCheckout())
	{
		return ESGDynamicTextAssetSourceControlStatus::CheckedOut;
	}

	return ESGDynamicTextAssetSourceControlStatus::NotCheckedOut;
}

bool FSGDynamicTextAssetSourceControl::IsCheckedOutByOther(const FString& FilePath, FString& OutUsername)
{
	OutUsername.Empty();

	if (!IsSourceControlEnabled())
	{
		return false;
	}

	ISourceControlProvider& sourceControlProvider = ISourceControlModule::Get().GetProvider();
	const FSourceControlStatePtr fileState = sourceControlProvider.GetState(FilePath, EStateCacheUsage::Use);
	if (!fileState.IsValid())
	{
		return false;
	}

	// Some providers fill the owner even when the current user holds the lock.
	FString otherUser;
	if (!fileState->IsCheckedOutOther(&otherUser))
	{
		return false;
	}

	OutUsername = MoveTemp(otherUser);
	return true;
}

bool FSGDynamicTextAssetSourceControl::IsSourceControlEnabled()
{
	ISourceControlModule& SourceControlModule = ISourceControlModule::Get();
	return SourceControlModule.IsEnabled() && SourceControlModule.GetProvider().IsAvailable();
}

bool FSGDynamicTextAssetSourceControl::ProviderUsesCheckout()
{
	if (!IsSourceControlEnabled())
	{
		return false;
	}

	return ISourceControlModule::Get().GetProvider().UsesCheckout();
}

bool FSGDynamicTextAssetSourceControl::CheckOutFiles(const TArray<FString>& FilePaths)
{
	if (!IsSourceControlEnabled() || FilePaths.IsEmpty())
	{
		return true;
	}

	ISourceControlProvider& SourceControlProvider = ISourceControlModule::Get().GetProvider();
	
	TArray<FString> FilesToCheckOut;
	
	for (const FString& FilePath : FilePaths)
	{
		FSourceControlStatePtr FileState = SourceControlProvider.GetState(FilePath, EStateCacheUsage::Use);
		
		if (!FileState.IsValid())
		{
			continue;
		}

		// Skip if already checked out or not in source control
		if (FileState->IsCheckedOut() || !FileState->IsSourceControlled())
		{
			continue;
		}

		// Can't check out if someone else has it
		if (FileState->IsCheckedOutOther())
		{
			return false;
		}

		FilesToCheckOut.Add(FilePath);
	}

	if (FilesToCheckOut.IsEmpty())
	{
		return true;
	}
	
	return SourceControlProvider.Execute(ISourceControlOperation::Create<FCheckOut>(), FilesToCheckOut) == ECommandResult::Succeeded;
}

bool FSGDynamicTextAssetSourceControl::CheckOutFiles(
	const TArray<FString>& FilePaths,
	TArray<FSGDTASourceControlFileFailure>& OutFailures)
{
	OutFailures.Reset();
	if (!IsSourceControlEnabled())
	{
		return true;
	}

	if (FilePaths.IsEmpty())
	{
		return true;
	}

	const auto recordCheckoutConflict = [&OutFailures](const FString& FilePath, const FSourceControlStatePtr& State)
	{
		FString otherUser;
		if (!State->IsCheckedOutOther(&otherUser))
		{
			return false;
		}

		FSGDTASourceControlFileFailure& failure = OutFailures.AddDefaulted_GetRef();
		failure.FilePath = FilePath;
		failure.bCheckedOutByOther = true;
		failure.Reason = otherUser.IsEmpty()
			? INVTEXT("The file is checked out by another user.")
			: FText::Format(INVTEXT("The file is checked out by {0}."), FText::FromString(otherUser));
		return true;
	};

	ISourceControlProvider& sourceControlProvider = ISourceControlModule::Get().GetProvider();
	TArray<FString> filesToCheckOut;
	for (const FString& filePath : FilePaths)
	{
		const FSourceControlStatePtr fileState = sourceControlProvider.GetState(filePath, EStateCacheUsage::Use);
		if (!fileState.IsValid())
		{
			FSGDTASourceControlFileFailure failure;
			failure.FilePath = filePath;
			failure.Reason = INVTEXT("Source control status is unavailable.");
			OutFailures.Add(MoveTemp(failure));
			continue;
		}

		if (fileState->IsCheckedOut())
		{
			continue;
		}

		if (!fileState->IsSourceControlled())
		{
			continue;
		}

		if (recordCheckoutConflict(filePath, fileState))
		{
			continue;
		}

		filesToCheckOut.Add(filePath);
	}

	if (filesToCheckOut.IsEmpty())
	{
		return OutFailures.IsEmpty();
	}

	const ECommandResult::Type checkoutResult =
		sourceControlProvider.Execute(ISourceControlOperation::Create<FCheckOut>(), filesToCheckOut);
	if (checkoutResult == ECommandResult::Succeeded)
	{
		return OutFailures.IsEmpty();
	}

	for (const FString& filePath : filesToCheckOut)
	{
		const FSourceControlStatePtr refreshedState = sourceControlProvider.GetState(filePath, EStateCacheUsage::ForceUpdate);
		if (refreshedState.IsValid())
		{
			if (recordCheckoutConflict(filePath, refreshedState))
			{
				continue;
			}

			if (refreshedState->IsCheckedOut())
			{
				continue;
			}

			if (!refreshedState->IsSourceControlled())
			{
				continue;
			}
		}

		FSGDTASourceControlFileFailure failure;
		failure.FilePath = filePath;
		failure.Reason = INVTEXT("Source control could not check out this file.");
		OutFailures.Add(MoveTemp(failure));
	}

	return OutFailures.IsEmpty();
}

bool FSGDynamicTextAssetSourceControl::MarkFilesForAdd(const TArray<FString>& FilePaths)
{
	if (!IsSourceControlEnabled() || FilePaths.IsEmpty())
	{
		return true;
	}

	ISourceControlProvider& SourceControlProvider = ISourceControlModule::Get().GetProvider();
	
	TArray<FString> FilesToAdd;
	
	for (const FString& FilePath : FilePaths)
	{
		FSourceControlStatePtr FileState = SourceControlProvider.GetState(FilePath, EStateCacheUsage::Use);
		
		// Skip if already in source control
		if (FileState.IsValid() && FileState->IsSourceControlled())
		{
			continue;
		}

		FilesToAdd.Add(FilePath);
	}

	if (FilesToAdd.IsEmpty())
	{
		return true;
	}
	
	return SourceControlProvider.Execute(ISourceControlOperation::Create<FMarkForAdd>(), FilesToAdd) == ECommandResult::Succeeded;
}
