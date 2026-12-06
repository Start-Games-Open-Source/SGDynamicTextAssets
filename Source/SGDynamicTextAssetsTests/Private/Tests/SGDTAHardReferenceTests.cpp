// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Core/SGDTAValidationUtils.h"
#include "Core/SGDynamicTextAsset.h"
#include "Tests/SGDynamicTextAssetUnitTest.h"
#include "Tests/SGDTAHardReferenceTestTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHardRef_DetectsViolationsByPropertyAndProvider,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Validation.HardReference.PropertyAndProviderCases",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FHardRef_DetectsViolationsByPropertyAndProvider::RunTest(const FString& Parameters)
{
	struct FCase
	{
		const TCHAR* Label;
		UClass* Class;
		bool bExpectViolations;
		const TCHAR* ExpectedDetail;
		const TCHAR* ExpectedFix;
	};
	const FCase cases[] = {
		{TEXT("Primitives"), USGDynamicTextAssetUnitTest::StaticClass(), false, nullptr, nullptr},
		{TEXT("TObjectPtr"), USGTestDirtyDynamicTextAsset::StaticClass(), true, TEXT("HardObjectRef"), TEXT("Use TSoftObjectPtr<>")},
		{TEXT("TSubclassOf"), USGTestSubclassOfDynamicTextAsset::StaticClass(), true, TEXT("TSubclassOf"), nullptr},
		{TEXT("Array of hard references"), USGTestContainerDynamicTextAsset::StaticClass(), true, TEXT("TArray"), nullptr},
		{TEXT("Soft references"), USGTestSoftRefDynamicTextAsset::StaticClass(), false, nullptr, nullptr},
		{TEXT("Provider boundary"), USGDynamicTextAsset::StaticClass(), false, nullptr, nullptr},
		{TEXT("Direct provider with skipped property"), USGDTATestCustomProvider::StaticClass(), false, nullptr, nullptr},
		{TEXT("Inherited provider"), USGDTATestCustomProviderChild::StaticClass(), true, nullptr, nullptr},
	};

	for (const FCase& testCase : cases)
	{
		PushContext(testCase.Label);
		TArray<FString> violations;
		const bool bFound = FSGDynamicTextAssetValidationUtils::DetectHardReferenceProperties(testCase.Class, violations);
		TestEqual(TEXT("Detection result"), bFound, testCase.bExpectViolations);
		TestEqual(TEXT("Reported violations"), !violations.IsEmpty(), testCase.bExpectViolations);
		auto checkDetail = [this, &violations](const TCHAR* Detail)
		{
			if (Detail)
			{
				TestTrue(FString::Printf(TEXT("Violation mentions '%s'"), Detail),
					violations.ContainsByPredicate([Detail](const FString& Violation) { return Violation.Contains(Detail); }));
			}
		};
		checkDetail(testCase.ExpectedDetail);
		checkDetail(testCase.ExpectedFix);
		PopContext();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHardRef_NullClass_ReturnsFalse,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Validation.HardReference.NullClass.ReturnsFalse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FHardRef_NullClass_ReturnsFalse::RunTest(const FString& Parameters)
{
	TArray<FString> violations;

	AddExpectedError(TEXT("Inputted NULL InClass"), EAutomationExpectedErrorFlags::Contains, 1);
	bool bHasViolations = FSGDynamicTextAssetValidationUtils::DetectHardReferenceProperties(nullptr, violations);

	TestFalse(TEXT("Null class should return false"), bHasViolations);
	TestEqual(TEXT("Violations array should be empty"), violations.Num(), 0);

	return true;
}
