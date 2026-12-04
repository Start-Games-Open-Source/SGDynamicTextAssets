// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Tests/SGDTAHardReferenceTestTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRegistry_AvailableAfterEngineInit,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.Registry.AvailableAfterEngineInit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRegistry_AvailableAfterEngineInit::RunTest(const FString& Parameters)
{
	TestNotNull(TEXT("GEngine should exist after engine init"), GEngine);
	TestNotNull(TEXT("Registry should exist after engine init"), USGDynamicTextAssetRegistry::Get());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRegistry_DocumentedRegistration_IndependentRoot,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.Registry.DocumentedRegistration.IndependentRoot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRegistry_DocumentedRegistration_IndependentRoot::RunTest(const FString& Parameters)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	if (!TestNotNull(TEXT("Registry should exist"), registry))
	{
		return false;
	}

	// Implements ISGDynamicTextAssetProvider directly, not through USGDynamicTextAsset
	UClass* rootClass = USGDTATestCustomProvider::StaticClass();

	auto isRegisteredBase = [registry, rootClass]()
	{
		TArray<UClass*> baseClasses;
		registry->GetAllRegisteredBaseClasses(baseClasses);
		return baseClasses.Contains(rootClass);
	};

	if (!TestFalse(TEXT("Independent root should not be registered before the test"), isRegisteredBase()))
	{
		return false;
	}

	// Same call the documented UEngineSubsystem::Initialize makes.
	// SyncManifests is deliberately skipped because it writes manifest files to disk.
	const bool bRegistered = registry->RegisterDynamicTextAssetClass(rootClass);

	TestTrue(TEXT("RegisterDynamicTextAssetClass should succeed for an independent root"), bRegistered);
	TestTrue(TEXT("Independent root should be a valid dynamic text asset class"), registry->IsValidDynamicTextAssetClass(rootClass));
	TestTrue(TEXT("Independent root should be in GetAllRegisteredBaseClasses"), isRegisteredBase());

	// Same call the documented UEngineSubsystem::Deinitialize makes. No early return above, so this always runs.
	registry->UnregisterDynamicTextAssetClass(rootClass);

	TestFalse(TEXT("Independent root should be removed from GetAllRegisteredBaseClasses after unregister"), isRegisteredBase());

	return true;
}
