// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Core/SGDTAValidationResult.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTAValidationResult_DefaultAndReset,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.ValidationResult.Lifecycle.EmptyAndReset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAValidationResult_DefaultAndReset::RunTest(const FString& Parameters)
{
	{
		FSGDynamicTextAssetValidationResult result;

		TestTrue(TEXT("EmptyState: New result should be empty"), result.IsEmpty());
		TestTrue(TEXT("EmptyState: New result should be valid"), result.IsValid());
		TestFalse(TEXT("EmptyState: New result should not have errors"), result.HasErrors());
		TestFalse(TEXT("EmptyState: New result should not have warnings"), result.HasWarnings());
		TestFalse(TEXT("EmptyState: New result should not have infos"), result.HasInfos());
		TestEqual(TEXT("EmptyState: New result total count should be 0"), result.GetTotalCount(), 0);
	}

	{
		FSGDynamicTextAssetValidationResult result;
		result.AddError(FText::FromString(TEXT("Error")));
		result.AddWarning(FText::FromString(TEXT("Warning")));
		result.AddInfo(FText::FromString(TEXT("Info")));

		// Verify non-empty before reset
		TestEqual(TEXT("Reset: Pre-reset total count"), result.GetTotalCount(), 3);

		result.Reset();

		TestTrue(TEXT("Reset: After reset should be empty"), result.IsEmpty());
		TestTrue(TEXT("Reset: After reset should be valid"), result.IsValid());
		TestFalse(TEXT("Reset: After reset should not have errors"), result.HasErrors());
		TestFalse(TEXT("Reset: After reset should not have warnings"), result.HasWarnings());
		TestFalse(TEXT("Reset: After reset should not have infos"), result.HasInfos());
		TestEqual(TEXT("Reset: After reset total count should be 0"), result.GetTotalCount(), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTAValidationResult_EntriesBySeverity,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.ValidationResult.Entries.BySeverity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAValidationResult_EntriesBySeverity::RunTest(const FString& Parameters)
{
	{
		FSGDynamicTextAssetValidationResult result;
		result.AddError(FText::FromString(TEXT("Test error")));

		TestTrue(TEXT("AddError: Should have errors"), result.HasErrors());
		TestFalse(TEXT("AddError: Should not be valid"), result.IsValid());
		TestFalse(TEXT("AddError: Should not be empty"), result.IsEmpty());
		TestEqual(TEXT("AddError: Total count should be 1"), result.GetTotalCount(), 1);
		if (TestEqual(TEXT("AddError: Errors array should have 1 entry"), result.Errors.Num(), 1))
		{
			TestEqual(TEXT("AddError: Error message should match"), result.Errors[0].Message.ToString(), TEXT("Test error"));
			TestTrue(TEXT("AddError: Entry should report as error"), result.Errors[0].IsError());
		}
	}

	{
		FSGDynamicTextAssetValidationResult result;
		result.AddError(
			FText::FromString(TEXT("Damage is negative")),
			TEXT("Damage"),
			FText::FromString(TEXT("Set Damage to a value >= 0")));

		if (TestEqual(TEXT("AddErrorAllFields: One error was added"), result.Errors.Num(), 1))
		{
			TestEqual(TEXT("AddErrorAllFields: Property path should match"), result.Errors[0].PropertyPath, TEXT("Damage"));
			TestEqual(TEXT("AddErrorAllFields: Suggested fix should match"), result.Errors[0].SuggestedFix.ToString(), TEXT("Set Damage to a value >= 0"));
		}
	}

	{
		FSGDynamicTextAssetValidationResult result;
		result.AddWarning(FText::FromString(TEXT("Test warning")));

		TestTrue(TEXT("AddWarning: Should have warnings"), result.HasWarnings());
		TestTrue(TEXT("AddWarning: Should still be valid (warnings don't invalidate)"), result.IsValid());
		TestFalse(TEXT("AddWarning: Should not be empty"), result.IsEmpty());
		TestFalse(TEXT("AddWarning: Should not have errors"), result.HasErrors());
		TestEqual(TEXT("AddWarning: Total count should be 1"), result.GetTotalCount(), 1);
		if (TestEqual(TEXT("AddWarning: Warnings array should have 1 entry"), result.Warnings.Num(), 1))
		{
			TestTrue(TEXT("AddWarning: Entry should report as warning"), result.Warnings[0].IsWarning());
		}
	}

	{
		FSGDynamicTextAssetValidationResult result;
		result.AddInfo(FText::FromString(TEXT("Test info")));

		TestTrue(TEXT("AddInfo: Should have infos"), result.HasInfos());
		TestTrue(TEXT("AddInfo: Should still be valid"), result.IsValid());
		TestFalse(TEXT("AddInfo: Should not be empty"), result.IsEmpty());
		TestFalse(TEXT("AddInfo: Should not have errors"), result.HasErrors());
		TestFalse(TEXT("AddInfo: Should not have warnings"), result.HasWarnings());
		TestEqual(TEXT("AddInfo: Total count should be 1"), result.GetTotalCount(), 1);
		if (TestEqual(TEXT("AddInfo: Infos array should have 1 entry"), result.Infos.Num(), 1))
		{
			TestTrue(TEXT("AddInfo: Entry should report as info"), result.Infos[0].IsInfo());
		}
	}

	{
		FSGDynamicTextAssetValidationResult result;
		result.AddError(FText::FromString(TEXT("Error message")));
		result.AddWarning(FText::FromString(TEXT("Warning message")));
		result.AddInfo(FText::FromString(TEXT("Info message")));

		TestEqual(TEXT("MixedEntries: Total count should be 3"), result.GetTotalCount(), 3);
		TestTrue(TEXT("MixedEntries: Should have errors"), result.HasErrors());
		TestTrue(TEXT("MixedEntries: Should have warnings"), result.HasWarnings());
		TestTrue(TEXT("MixedEntries: Should have infos"), result.HasInfos());
		TestFalse(TEXT("MixedEntries: Should not be valid (has error)"), result.IsValid());
		TestFalse(TEXT("MixedEntries: Should not be empty"), result.IsEmpty());

		TestEqual(TEXT("MixedEntries: Errors array count"), result.Errors.Num(), 1);
		TestEqual(TEXT("MixedEntries: Warnings array count"), result.Warnings.Num(), 1);
		TestEqual(TEXT("MixedEntries: Infos array count"), result.Infos.Num(), 1);
	}
	return true;
}

/**
 * Test: AddEntry routes by severity
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetValidationResult_AddEntry_RoutesBySeverity,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.ValidationResult.AddEntry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetValidationResult_AddEntry_RoutesBySeverity::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetValidationResult result;

	FSGDynamicTextAssetValidationEntry errorEntry(ESGValidationSeverity::Error, FText::FromString(TEXT("Error via AddEntry")));
	FSGDynamicTextAssetValidationEntry warningEntry(ESGValidationSeverity::Warning, FText::FromString(TEXT("Warning via AddEntry")));
	FSGDynamicTextAssetValidationEntry infoEntry(ESGValidationSeverity::Info, FText::FromString(TEXT("Info via AddEntry")));

	result.AddEntry(errorEntry);
	result.AddEntry(warningEntry);
	result.AddEntry(infoEntry);

	TestEqual(TEXT("Errors array should have 1"), result.Errors.Num(), 1);
	TestEqual(TEXT("Warnings array should have 1"), result.Warnings.Num(), 1);
	TestEqual(TEXT("Infos array should have 1"), result.Infos.Num(), 1);
	TestEqual(TEXT("Total count should be 3"), result.GetTotalCount(), 3);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTAValidationResult_AppendCopyAndMove,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.ValidationResult.Append.CopyAndMove",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAValidationResult_AppendCopyAndMove::RunTest(const FString& Parameters)
{
	{
		FSGDynamicTextAssetValidationResult resultA;
		resultA.AddError(FText::FromString(TEXT("Error A")));
		resultA.AddWarning(FText::FromString(TEXT("Warning A")));

		FSGDynamicTextAssetValidationResult resultB;
		resultB.AddError(FText::FromString(TEXT("Error B")));
		resultB.AddInfo(FText::FromString(TEXT("Info B")));

		resultA.Append(resultB);

		if (TestEqual(TEXT("Append: Combined errors count"), resultA.Errors.Num(), 2))
		{
			TestEqual(TEXT("Append: First error from A"), resultA.Errors[0].Message.ToString(), TEXT("Error A"));
			TestEqual(TEXT("Append: Second error from B"), resultA.Errors[1].Message.ToString(), TEXT("Error B"));
		}
		TestEqual(TEXT("Append: Combined warnings count"), resultA.Warnings.Num(), 1);
		TestEqual(TEXT("Append: Combined infos count"), resultA.Infos.Num(), 1);
		TestEqual(TEXT("Append: Combined total count"), resultA.GetTotalCount(), 4);
	}

	{
		FSGDynamicTextAssetValidationResult resultA;
		resultA.AddWarning(FText::FromString(TEXT("Warning A")));

		FSGDynamicTextAssetValidationResult resultB;
		resultB.AddError(FText::FromString(TEXT("Error B")));
		resultB.AddInfo(FText::FromString(TEXT("Info B")));

		resultA.Append(MoveTemp(resultB));

		TestEqual(TEXT("AppendMove: Target errors count"), resultA.Errors.Num(), 1);
		TestEqual(TEXT("AppendMove: Target warnings count"), resultA.Warnings.Num(), 1);
		TestEqual(TEXT("AppendMove: Target infos count"), resultA.Infos.Num(), 1);
		TestEqual(TEXT("AppendMove: Target total count"), resultA.GetTotalCount(), 3);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTAValidationResult_FormatEntries,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.ValidationResult.Formatting.EntriesAndFix",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAValidationResult_FormatEntries::RunTest(const FString& Parameters)
{
	{
		// Empty result should produce empty string
		FSGDynamicTextAssetValidationResult emptyResult;
		TestTrue(TEXT("ToFormattedString: Empty result formatted string should be empty"), emptyResult.ToFormattedString().IsEmpty());

		// Result with entries should produce non-empty string with severity prefixes
		FSGDynamicTextAssetValidationResult result;
		result.AddError(FText::FromString(TEXT("Something failed")), TEXT("Health"));
		result.AddWarning(FText::FromString(TEXT("Something suspicious")));
		result.AddInfo(FText::FromString(TEXT("FYI")));

		FString formatted = result.ToFormattedString();
		TestFalse(TEXT("ToFormattedString: Formatted string should not be empty"), formatted.IsEmpty());
		TestTrue(TEXT("ToFormattedString: Should contain ERROR prefix"), formatted.Contains(TEXT("[ERROR]")));
		TestTrue(TEXT("ToFormattedString: Should contain WARNING prefix"), formatted.Contains(TEXT("[WARNING]")));
		TestTrue(TEXT("ToFormattedString: Should contain INFO prefix"), formatted.Contains(TEXT("[INFO]")));
		TestTrue(TEXT("ToFormattedString: Should contain error message"), formatted.Contains(TEXT("Something failed")));
		TestTrue(TEXT("ToFormattedString: Should contain property path"), formatted.Contains(TEXT("Health")));
	}

	{
		FSGDynamicTextAssetValidationResult result;
		result.AddError(
			FText::FromString(TEXT("Value out of range")),
			TEXT("Damage"),
			FText::FromString(TEXT("Set value between 0 and 100")));

		FString formatted = result.ToFormattedString();
		TestTrue(TEXT("ToFormattedStringWithFix: Should contain Fix prefix"), formatted.Contains(TEXT("Fix:")));
		TestTrue(TEXT("ToFormattedStringWithFix: Should contain suggested fix text"), formatted.Contains(TEXT("Set value between 0 and 100")));
	}
	return true;
}
