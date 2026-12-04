// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Server/SGDTAServerNullInterface.h"
#include "Core/SGDynamicTextAssetId.h"
#include "Core/SGDynamicTextAssetVersion.h"

// ============================================================================
// USGDynamicTextAssetServerNullInterface Tests
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FNullInterface_FetchAll_RequestAndDelegateCases,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Server.NullInterface.FetchAllDynamicTextAssets.RequestAndDelegateCases",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNullInterface_FetchAll_RequestAndDelegateCases::RunTest(const FString& Parameters)
{
	{
		USGDynamicTextAssetServerNullInterface* nullInterface = NewObject<USGDynamicTextAssetServerNullInterface>();

		bool bCallbackFired = false;
		bool bCallbackSuccess = false;
		int32 callbackUpdateCount = -1;

		TArray<FSGServerDynamicTextAssetRequest> requests;
		requests.Add(FSGServerDynamicTextAssetRequest(FSGDynamicTextAssetId::NewGeneratedId(), FSGDynamicTextAssetVersion(1, 0, 0)));
		requests.Add(FSGServerDynamicTextAssetRequest(FSGDynamicTextAssetId::NewGeneratedId(), FSGDynamicTextAssetVersion(2, 1, 0)));

		FOnServerFetchComplete onComplete;
		onComplete.BindLambda([&](bool bSuccess, const TArray<FSGServerDynamicTextAssetResponse>& Updates)
		{
			bCallbackFired = true;
			bCallbackSuccess = bSuccess;
			callbackUpdateCount = Updates.Num();
		});

		nullInterface->FetchAllDynamicTextAssets(requests, onComplete);

		TestTrue(TEXT("SucceedsWithEmptyUpdates: Callback should have fired immediately"), bCallbackFired);
		TestTrue(TEXT("SucceedsWithEmptyUpdates: Callback should report success"), bCallbackSuccess);
		TestEqual(TEXT("SucceedsWithEmptyUpdates: Updates array should be empty"), callbackUpdateCount, 0);
	}

	{
		USGDynamicTextAssetServerNullInterface* nullInterface = NewObject<USGDynamicTextAssetServerNullInterface>();

		bool bCallbackFired = false;
		bool bCallbackSuccess = false;

		TArray<FSGServerDynamicTextAssetRequest> emptyRequests;

		FOnServerFetchComplete onComplete;
		onComplete.BindLambda([&](bool bSuccess, const TArray<FSGServerDynamicTextAssetResponse>& Updates)
		{
			bCallbackFired = true;
			bCallbackSuccess = bSuccess;
		});

		nullInterface->FetchAllDynamicTextAssets(emptyRequests, onComplete);

		TestTrue(TEXT("EmptyRequestSucceeds: Callback should fire even with empty requests"), bCallbackFired);
		TestTrue(TEXT("EmptyRequestSucceeds: Callback should report success"), bCallbackSuccess);
	}

	{
		USGDynamicTextAssetServerNullInterface* nullInterface = NewObject<USGDynamicTextAssetServerNullInterface>();

		TArray<FSGServerDynamicTextAssetRequest> requests;
		FOnServerFetchComplete unboundDelegate;

		// Should not crash when delegate is unbound (ExecuteIfBound handles this)
		nullInterface->FetchAllDynamicTextAssets(requests, unboundDelegate);

		TestTrue(TEXT("UnboundDelegateNoOp: No crash with unbound delegate"), true);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FNullInterface_Exists_DelegateCases,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Server.NullInterface.CheckDynamicTextAssetExists.DelegateCases",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNullInterface_Exists_DelegateCases::RunTest(const FString& Parameters)
{
	{
		USGDynamicTextAssetServerNullInterface* nullInterface = NewObject<USGDynamicTextAssetServerNullInterface>();

		bool bCallbackFired = false;
		bool bCallbackSuccess = false;
		bool bCallbackExists = true;
		FString callbackJson;

		const FSGDynamicTextAssetId testId = FSGDynamicTextAssetId::NewGeneratedId();

		FOnServerExistsComplete onComplete;
		onComplete.BindLambda([&](bool bSuccess, bool bExists, const FString& UpdatedJson)
		{
			bCallbackFired = true;
			bCallbackSuccess = bSuccess;
			bCallbackExists = bExists;
			callbackJson = UpdatedJson;
		});

		nullInterface->CheckDynamicTextAssetExists(testId, onComplete);

		TestTrue(TEXT("ReturnsFalse: Callback should have fired immediately"), bCallbackFired);
		TestTrue(TEXT("ReturnsFalse: Callback should report success"), bCallbackSuccess);
		TestFalse(TEXT("ReturnsFalse: Null interface should report object does not exist"), bCallbackExists);
		TestTrue(TEXT("ReturnsFalse: Updated JSON should be empty"), callbackJson.IsEmpty());
	}

	{
		USGDynamicTextAssetServerNullInterface* nullInterface = NewObject<USGDynamicTextAssetServerNullInterface>();

		const FSGDynamicTextAssetId testId = FSGDynamicTextAssetId::NewGeneratedId();
		FOnServerExistsComplete unboundDelegate;

		// Should not crash when delegate is unbound (ExecuteIfBound handles this)
		nullInterface->CheckDynamicTextAssetExists(testId, unboundDelegate);

		TestTrue(TEXT("UnboundDelegateNoOp: No crash with unbound delegate"), true);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FNullInterface_Overrides_DelegateCases,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Server.NullInterface.FetchTypeManifestOverrides.DelegateCases",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FNullInterface_Overrides_DelegateCases::RunTest(const FString& Parameters)
{
	{
		USGDynamicTextAssetServerNullInterface* nullInterface = NewObject<USGDynamicTextAssetServerNullInterface>();

		bool bCallbackFired = false;
		bool bCallbackSuccess = false;
		TSharedPtr<FJsonObject> callbackData;

		FOnServerTypeOverridesComplete onComplete;
		onComplete.BindLambda([&](bool bSuccess, TSharedPtr<FJsonObject> OverrideData)
		{
			bCallbackFired = true;
			bCallbackSuccess = bSuccess;
			callbackData = OverrideData;
		});

		nullInterface->FetchTypeManifestOverrides(onComplete);

		TestTrue(TEXT("SucceedsWithNullData: Callback should have fired immediately"), bCallbackFired);
		TestTrue(TEXT("SucceedsWithNullData: Callback should report success"), bCallbackSuccess);
		TestFalse(TEXT("SucceedsWithNullData: Override data should be null (no overrides)"), callbackData.IsValid());
	}

	{
		USGDynamicTextAssetServerNullInterface* nullInterface = NewObject<USGDynamicTextAssetServerNullInterface>();

		FOnServerTypeOverridesComplete unboundDelegate;

		// Should not crash when delegate is unbound (ExecuteIfBound handles this)
		nullInterface->FetchTypeManifestOverrides(unboundDelegate);

		TestTrue(TEXT("UnboundDelegateNoOp: No crash with unbound delegate"), true);
	}
	return true;
}
