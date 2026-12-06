// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Core/SGDynamicTextAssetId.h"
#include "Core/SGDynamicTextAssetRef.h"
#include "Core/SGDTAValidationResult.h"
#include "Statics/SGDynamicTextAssetStatics.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTAStatics_Reference_ReadAndClear,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Statics.Reference.ReadAndClear",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAStatics_Reference_ReadAndClear::RunTest(const FString& Parameters)
{
	const FSGDynamicTextAssetRef empty;
	TestFalse(TEXT("Default ref is invalid"), USGDynamicTextAssetStatics::IsValidDynamicTextAssetRef(empty));
	TestTrue(TEXT("Default ref has no cached user-facing ID"), USGDynamicTextAssetStatics::GetDynamicTextAssetRefUserFacingId(empty).IsEmpty());

	FSGDynamicTextAssetRef populated(FSGDynamicTextAssetId::NewGeneratedId());
	TestTrue(TEXT("Populated ref is valid before clear"), USGDynamicTextAssetStatics::IsValidDynamicTextAssetRef(populated));
	USGDynamicTextAssetStatics::ClearDynamicTextAssetRef(populated);
	TestFalse(TEXT("Cleared ref is invalid"), USGDynamicTextAssetStatics::IsValidDynamicTextAssetRef(populated));
	TestFalse(TEXT("Cleared ref has no valid ID"), USGDynamicTextAssetStatics::GetDynamicTextAssetRefId(populated).IsValid());
	TestTrue(TEXT("Cleared ref has no cached user-facing ID"), USGDynamicTextAssetStatics::GetDynamicTextAssetRefUserFacingId(populated).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTAStatics_Reference_MakeAndAssign,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Statics.Reference.MakeAndAssign",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAStatics_Reference_MakeAndAssign::RunTest(const FString& Parameters)
{
	const FSGDynamicTextAssetId id = FSGDynamicTextAssetId::NewGeneratedId();
	FSGDynamicTextAssetRef assigned;
	USGDynamicTextAssetStatics::SetDynamicTextAssetRefById(assigned, id);
	TestEqual(TEXT("Assigned ID is retrievable"), USGDynamicTextAssetStatics::GetDynamicTextAssetRefId(assigned), id);
	TestTrue(TEXT("Assigned ref is valid"), USGDynamicTextAssetStatics::IsValidDynamicTextAssetRef(assigned));

	FSGDynamicTextAssetRef replaced(id);
	TestEqual(TEXT("Original ID before replacement"), replaced.GetId(), id);
	const FSGDynamicTextAssetId replacement = FSGDynamicTextAssetId::NewGeneratedId();
	replaced.SetId(replacement);
	TestFalse(TEXT("Replaced ref no longer equals original ID"), replaced == id);
	TestEqual(TEXT("Replaced ref has the new ID"), replaced.GetId(), replacement);

	const FSGDynamicTextAssetRef made = USGDynamicTextAssetStatics::MakeDynamicTextAssetRef(id);
	TestTrue(TEXT("Making a ref with a valid ID succeeds"), USGDynamicTextAssetStatics::IsValidDynamicTextAssetRef(made));
	TestEqual(TEXT("Made ref has the supplied ID"), USGDynamicTextAssetStatics::GetDynamicTextAssetRefId(made), id);
	const FSGDynamicTextAssetRef invalid = USGDynamicTextAssetStatics::MakeDynamicTextAssetRef(FSGDynamicTextAssetId());
	TestFalse(TEXT("Making a ref with an invalid ID leaves it invalid"), USGDynamicTextAssetStatics::IsValidDynamicTextAssetRef(invalid));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTAStatics_IdString_ParseAndRoundtrip,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Statics.IdString.ParseAndRoundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAStatics_IdString_ParseAndRoundtrip::RunTest(const FString& Parameters)
{
	const FSGDynamicTextAssetId original = FSGDynamicTextAssetId::NewGeneratedId();
	const FString encoded = USGDynamicTextAssetStatics::IdToString(original);
	TestFalse(TEXT("Encoding a generated ID produces nonempty text"), encoded.IsEmpty());
	FSGDynamicTextAssetId decoded = FSGDynamicTextAssetId::NewGeneratedId();
	TestTrue(TEXT("Roundtrip parses"), USGDynamicTextAssetStatics::StringToId(encoded, decoded));
	TestEqual(TEXT("Roundtrip preserves the ID"), decoded, original);

	FSGDynamicTextAssetId fromLiteral;
	TestTrue(TEXT("Valid GUID literal parses"), USGDynamicTextAssetStatics::StringToId(TEXT("A1B2C3D4-E5F67890-ABCDEF12-34567890"), fromLiteral));
	TestTrue(TEXT("Parsed literal yields a valid ID"), fromLiteral.IsValid());
	FSGDynamicTextAssetId invalid;
	TestFalse(TEXT("Empty text fails"), USGDynamicTextAssetStatics::StringToId(TEXT(""), invalid));
	TestFalse(TEXT("Malformed text fails"), USGDynamicTextAssetStatics::StringToId(TEXT("not-a-valid-id"), invalid));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTAStatics_ValidationWrappers_SeverityCases,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Statics.ValidationWrappers.SeverityCases",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAStatics_ValidationWrappers_SeverityCases::RunTest(const FString& Parameters)
{
	auto checkResult = [this](const TCHAR* Label, const FSGDynamicTextAssetValidationResult& Result,
		bool bErrors, bool bWarnings, bool bInfos, int32 Count)
	{
		PushContext(Label);
		TestEqual(TEXT("Has errors"), USGDynamicTextAssetStatics::ValidationResultHasErrors(Result), bErrors);
		TestEqual(TEXT("Has warnings"), USGDynamicTextAssetStatics::ValidationResultHasWarnings(Result), bWarnings);
		TestEqual(TEXT("Has infos"), USGDynamicTextAssetStatics::ValidationResultHasInfos(Result), bInfos);
		TestEqual(TEXT("Is empty"), USGDynamicTextAssetStatics::IsValidationResultEmpty(Result), Count == 0);
		TestEqual(TEXT("Is valid"), USGDynamicTextAssetStatics::IsValidationResultValid(Result), !bErrors);
		TestEqual(TEXT("Total count"), USGDynamicTextAssetStatics::GetValidationResultTotalCount(Result), Count);
		PopContext();
	};
	checkResult(TEXT("Empty"), FSGDynamicTextAssetValidationResult(), false, false, false, 0);
	FSGDynamicTextAssetValidationResult errors;
	errors.AddError(FText::FromString(TEXT("Test error")), TEXT("TestProperty"));
	checkResult(TEXT("One error"), errors, true, false, false, 1);
	FSGDynamicTextAssetValidationResult warnings;
	warnings.AddWarning(FText::FromString(TEXT("Test warning")));
	checkResult(TEXT("Warnings only"), warnings, false, true, false, 1);
	FSGDynamicTextAssetValidationResult mixed;
	mixed.AddError(FText::FromString(TEXT("Error 1")), TEXT("PropA"));
	mixed.AddError(FText::FromString(TEXT("Error 2")), TEXT("PropB"));
	mixed.AddWarning(FText::FromString(TEXT("Warning 1")));
	mixed.AddInfo(FText::FromString(TEXT("Info 1")));
	checkResult(TEXT("Mixed severities"), mixed, true, true, true, 4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTAStatics_ValidationEntries_BySeverity,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Statics.ValidationEntries.BySeverity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAStatics_ValidationEntries_BySeverity::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetValidationResult errorInput;
	errorInput.AddError(FText::FromString(TEXT("Error A")), TEXT("Health"));
	errorInput.AddError(FText::FromString(TEXT("Error B")), TEXT("Damage"));
	errorInput.AddWarning(FText::FromString(TEXT("Warning")));
	TArray<FSGDynamicTextAssetValidationEntry> errors;
	USGDynamicTextAssetStatics::GetValidationResultErrors(errorInput, errors);
	if (TestEqual(TEXT("Two errors returned"), errors.Num(), 2))
	{
		TestEqual(TEXT("First error path"), errors[0].PropertyPath, TEXT("Health"));
		TestEqual(TEXT("Second error path"), errors[1].PropertyPath, TEXT("Damage"));
	}

	FSGDynamicTextAssetValidationResult warningInput;
	warningInput.AddWarning(FText::FromString(TEXT("Warning 1")), TEXT("Range"));
	warningInput.AddError(FText::FromString(TEXT("Error")));
	TArray<FSGDynamicTextAssetValidationEntry> warnings;
	USGDynamicTextAssetStatics::GetValidationResultWarnings(warningInput, warnings);
	if (TestEqual(TEXT("One warning returned"), warnings.Num(), 1))
	{
		TestEqual(TEXT("Warning path"), warnings[0].PropertyPath, TEXT("Range"));
	}

	FSGDynamicTextAssetValidationResult infoInput;
	infoInput.AddInfo(FText::FromString(TEXT("Info note")), TEXT("Description"));
	infoInput.AddInfo(FText::FromString(TEXT("Another note")));
	TArray<FSGDynamicTextAssetValidationEntry> infos;
	USGDynamicTextAssetStatics::GetValidationResultInfos(infoInput, infos);
	TestEqual(TEXT("Two infos returned"), infos.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTAStatics_ValidationResultToString_EmptyAndPopulated,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Statics.ValidationResultToString.EmptyAndPopulated",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAStatics_ValidationResultToString_EmptyAndPopulated::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetValidationResult result;
	TestTrue(TEXT("Formatting the empty result yields no text"), USGDynamicTextAssetStatics::ValidationResultToString(result).IsEmpty());
	result.AddError(FText::FromString(TEXT("Test error message")), TEXT("TestProp"));
	result.AddWarning(FText::FromString(TEXT("Test warning")));
	const FString formatted = USGDynamicTextAssetStatics::ValidationResultToString(result);
	TestFalse(TEXT("Formatting the populated result yields text"), formatted.IsEmpty());
	TestTrue(TEXT("Formatted error text"), formatted.Contains(TEXT("Test error message")));
	TestTrue(TEXT("Formatted warning text"), formatted.Contains(TEXT("Test warning")));
	return true;
}
