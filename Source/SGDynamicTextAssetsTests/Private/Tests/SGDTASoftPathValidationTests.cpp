// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Core/SGDTAValidationResult.h"
#include "Statics/SGDynamicTextAssetStatics.h"
#include "Tests/SGDTABundleTestTypes.h"
#include "Tests/SGDTAInstancedTestTypes.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UnrealType.h"

namespace SGDTASoftPathValidationTestUtils
{
	/** Engine asset that exists in every project. */
	constexpr const TCHAR* EXISTING_ASSET_PATH = TEXT("/Engine/BasicShapes/Cube.Cube");

	/** Asset path that no project contains. */
	constexpr const TCHAR* MISSING_ASSET_PATH = TEXT("/Game/SGDTASoftPathValidationTest/MissingAsset.MissingAsset");

	/** Returns a soft reference to the path. The asset does not have to exist. */
	TSoftObjectPtr<UObject> MakeSoftRef(const TCHAR* Path)
	{
		return TSoftObjectPtr<UObject>(FSoftObjectPath(Path));
	}

	/** Validates the soft paths in one property of an object, with the property name as the property path. */
	FSGDynamicTextAssetValidationResult ValidateProperty(const UObject& Object, const FName PropertyName)
	{
		FSGDynamicTextAssetValidationResult result;
		if (const FProperty* property = Object.GetClass()->FindPropertyByName(PropertyName))
		{
			USGDynamicTextAssetStatics::ValidateSoftPathsInProperty(property, &Object, property->GetName(), result);
		}
		return result;
	}

	/** Checks that the only reported issue is the error for the missing asset, at the given property path. */
	void CheckOnlyMissingAssetReported(FAutomationTestBase& Test, const FSGDynamicTextAssetValidationResult& Result, const FString& PropertyPath)
	{
		Test.TestEqual(PropertyPath + TEXT(": number of warnings"), Result.Warnings.Num(), 0);

		// Lists the errors, because a wrong path in a message shows what the walker read
		for (const FSGDynamicTextAssetValidationEntry& error : Result.Errors)
		{
			Test.AddInfo(FString::Printf(TEXT("%s reported '%s' at '%s'"), *PropertyPath, *error.Message.ToString(), *error.PropertyPath));
		}

		if (Test.TestEqual(PropertyPath + TEXT(": number of errors"), Result.Errors.Num(), 1))
		{
			const FString expectedMessage = FString::Printf(TEXT("Missing asset for path: %s"), MISSING_ASSET_PATH);
			Test.TestEqual(PropertyPath + TEXT(": message of the error"), Result.Errors[0].Message.ToString(), expectedMessage);
			Test.TestEqual(PropertyPath + TEXT(": property path of the error"), Result.Errors[0].PropertyPath, PropertyPath);
		}
	}
}

/**
 * Test: soft path validation checks the soft references in the values of a map, directly and inside instanced objects.
 * Each map has one existing and one missing asset. Only the missing one is reported, once.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTASoftPathValidation_SoftReferencesInMapValues,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Validation.SoftReferencesInMapValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTASoftPathValidation_SoftReferencesInMapValues::RunTest(const FString& Parameters)
{
	using namespace SGDTASoftPathValidationTestUtils;

	// The asset registry finds a loaded asset even while its scan still runs
	const UObject* existingAsset = FSoftObjectPath(EXISTING_ASSET_PATH).TryLoad();
	if (!TestNotNull(TEXT("Setup: the existing asset should load"), existingAsset))
	{
		return false;
	}

	// Soft references as map values
	{
		USGDTABundleTestDynamicTextAsset* asset = NewObject<USGDTABundleTestDynamicTextAsset>();
		asset->MapRefs.Add(FName(TEXT("Existing")), MakeSoftRef(EXISTING_ASSET_PATH));
		asset->MapRefs.Add(FName(TEXT("Missing")), MakeSoftRef(MISSING_ASSET_PATH));

		const FSGDynamicTextAssetValidationResult result = ValidateProperty(*asset, GET_MEMBER_NAME_CHECKED(USGDTABundleTestDynamicTextAsset, MapRefs));
		CheckOnlyMissingAssetReported(*this, result, TEXT("MapRefs[Value]"));
	}

	// Instanced objects as map values, each with a soft reference
	{
		USGDTATestInstancedOwnerDTA* asset = NewObject<USGDTATestInstancedOwnerDTA>();
		USGDTATestInstancedWithSoftRef* existingObject = NewObject<USGDTATestInstancedWithSoftRef>(asset);
		existingObject->SoftRef = MakeSoftRef(EXISTING_ASSET_PATH);
		USGDTATestInstancedWithSoftRef* missingObject = NewObject<USGDTATestInstancedWithSoftRef>(asset);
		missingObject->SoftRef = MakeSoftRef(MISSING_ASSET_PATH);
		asset->InstancedMap.Add(TEXT("ExistingAssetEntry"), existingObject);
		asset->InstancedMap.Add(TEXT("MissingAssetEntry"), missingObject);

		const FSGDynamicTextAssetValidationResult result = ValidateProperty(*asset, GET_MEMBER_NAME_CHECKED(USGDTATestInstancedOwnerDTA, InstancedMap));
		CheckOnlyMissingAssetReported(*this, result, TEXT("InstancedMap[Value].SoftRef"));
	}

	return true;
}
