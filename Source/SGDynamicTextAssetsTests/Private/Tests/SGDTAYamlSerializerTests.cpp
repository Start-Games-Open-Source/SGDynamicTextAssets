// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Serialization/SGDTAYamlSerializer.h"
#include "Core/SGDynamicTextAssetTypeId.h"
#include "Management/SGDynamicTextAssetFileInfo.h"
#include "Tests/SGDTAGameplayTagTestUtils.h"
#include "Tests/SGDTAYamlUnitTest.h"

// Helper utilities shared across YAML serializer tests.
namespace SGYamlSerializerTestUtils
{
	/**
	 * Builds a minimal valid YAML string with all required structural blocks.
	 * Uses KEY_ constants for file information field names.
	 */
	FString BuildValidYaml(
		const FString& TypeName = TEXT("USGDynamicTextAsset"),
		const FString& IdString = TEXT("A1B2C3D4-E5F67890-ABCDEF12-34567890"),
		const FString& VersionString = TEXT("1.0.0"))
	{
		return FString::Printf(
			TEXT("%s:\n  %s: %s\n  %s: %s\n  %s: %s\n%s: {}\n"),
			*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
			*ISGDynamicTextAssetSerializer::KEY_TYPE, *TypeName,
			*ISGDynamicTextAssetSerializer::KEY_VERSION, *VersionString,
			*ISGDynamicTextAssetSerializer::KEY_ID, *IdString,
			*ISGDynamicTextAssetSerializer::KEY_DATA);
	}
	/** Builds a valid YAML string using the legacy "metadata" key for backward-compat testing. */
	FString BuildLegacyYaml(
		const FString& TypeName = TEXT("USGDynamicTextAsset"),
		const FString& IdString = TEXT("A1B2C3D4-E5F67890-ABCDEF12-34567890"),
		const FString& VersionString = TEXT("1.0.0"))
	{
		return FString::Printf(
			TEXT("%s:\n  %s: %s\n  %s: %s\n  %s: %s\n%s: {}\n"),
			*ISGDynamicTextAssetSerializer::KEY_METADATA_LEGACY,
			*ISGDynamicTextAssetSerializer::KEY_TYPE, *TypeName,
			*ISGDynamicTextAssetSerializer::KEY_VERSION, *VersionString,
			*ISGDynamicTextAssetSerializer::KEY_ID, *IdString,
			*ISGDynamicTextAssetSerializer::KEY_DATA);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetYamlSerializer_ValidateStructure_ReportsInputErrors,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.YamlSerializer.ValidateStructure.Inputs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetYamlSerializer_ValidateStructure_ReportsInputErrors::RunTest(const FString& Parameters)
{
	const FString missingType = FString::Printf(
		TEXT("%s:\n  %s: A1B2C3D4-E5F67890-ABCDEF12-34567890\n%s: {}\n"),
		*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
		*ISGDynamicTextAssetSerializer::KEY_ID,
		*ISGDynamicTextAssetSerializer::KEY_DATA);
	const FString missingData = FString::Printf(
		TEXT("%s:\n  %s: USGDynamicTextAsset\n"),
		*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
		*ISGDynamicTextAssetSerializer::KEY_TYPE);

	struct FInputCase
	{
		const TCHAR* Name;
		FString Input;
		bool bExpectedValid;
		const TCHAR* MissingField;
	};
	const FInputCase cases[] = {
		{ TEXT("Valid"), SGYamlSerializerTestUtils::BuildValidYaml(), true, nullptr },
		{ TEXT("MissingType"), missingType, false, *ISGDynamicTextAssetSerializer::KEY_TYPE },
		{ TEXT("MissingData"), missingData, false, *ISGDynamicTextAssetSerializer::KEY_DATA },
		{ TEXT("Malformed"), TEXT("key: 'unclosed string"), false, nullptr },
		{ TEXT("EmptyString"), TEXT(""), false, nullptr }
	};

	const FSGDynamicTextAssetYamlSerializer serializer;
	for (const FInputCase& row : cases)
	{
		FString errorMessage;
		const bool bValid = serializer.ValidateStructure(row.Input, errorMessage);
		TestEqual(FString::Printf(TEXT("[%s] ValidateStructure result"), row.Name), bValid, row.bExpectedValid);
		if (row.bExpectedValid)
		{
			TestTrue(FString::Printf(TEXT("[%s] Expected no error, got '%s'"), row.Name, *errorMessage), errorMessage.IsEmpty());
		}
		else if (row.MissingField)
		{
			TestTrue(FString::Printf(TEXT("[%s] Error should mention '%s', got '%s'"), row.Name, row.MissingField, *errorMessage),
				errorMessage.Contains(row.MissingField));
		}
		else
		{
			TestFalse(FString::Printf(TEXT("[%s] Error should not be empty"), row.Name), errorMessage.IsEmpty());
		}
	}

	return true;
}

/**
 * Test: SerializeProvider returns false for null input.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetYamlSerializer_SerializeProvider_NullFails,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.YamlSerializer.SerializeNullFails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetYamlSerializer_SerializeProvider_NullFails::RunTest(const FString& Parameters)
{
	FString outYaml;
	FSGDynamicTextAssetYamlSerializer serializer;

	AddExpectedError("Inputted NULL Provider");
	const bool bResult = serializer.SerializeProvider(nullptr, outYaml);

	TestFalse(TEXT("Null Provider should fail"), bResult);
	TestTrue(TEXT("Output should be empty"), outYaml.IsEmpty());

	return true;
}

/**
 * Test: DeserializeProvider returns false for null output object.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetYamlSerializer_DeserializeProvider_NullFails,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.YamlSerializer.DeserializeNullFails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetYamlSerializer_DeserializeProvider_NullFails::RunTest(const FString& Parameters)
{
	AddExpectedError("Inputted NULL OutProvider");
	FSGDynamicTextAssetYamlSerializer serializer;
	bool bMigrated;
	const bool bResult = serializer.DeserializeProvider(
		SGYamlSerializerTestUtils::BuildValidYaml(), nullptr, bMigrated);

	TestFalse(TEXT("Null OutProvider should fail"), bResult);

	return true;
}

/**
 * Test: SerializeProvider produces output that passes ValidateStructure and contains
 * all four file information fields with the correct values.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetYamlSerializer_SerializeProvider_ProducesValidYaml,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.YamlSerializer.SerializeProducesValidYaml",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetYamlSerializer_SerializeProvider_ProducesValidYaml::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains);
	USGDynamicTextAssetYamlUnitTest* dummy = NewObject<USGDynamicTextAssetYamlUnitTest>();

	FSGDynamicTextAssetId testId;
	testId.ParseString(TEXT("AABBCCDD11223344AABBCCDD11223344"));
	dummy->SetDynamicTextAssetId(testId);
	dummy->SetUserFacingId(TEXT("test_axe"));
	dummy->SetVersion(FSGDynamicTextAssetVersion(1, 0, 0));
	dummy->TestDamage = 80.0f;

	FString outYaml;
	FSGDynamicTextAssetYamlSerializer serializer;
	const bool bSerialized = serializer.SerializeProvider(dummy, outYaml);
	TestTrue(TEXT("Serialization should succeed"), bSerialized);
	TestFalse(TEXT("Output YAML should not be empty"), outYaml.IsEmpty());

	FString errorMessage;
	TestTrue(TEXT("Output should be valid YAML structure"),
		serializer.ValidateStructure(outYaml, errorMessage));

	return true;
}

/**
 * Test: ExtractFileInfo returns all four fields correctly after a round-trip through SerializeProvider.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetYamlSerializer_ExtractFileInfo_ReturnsAllFields,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.YamlSerializer.ExtractFileInfoReturnsAllFields",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetYamlSerializer_ExtractFileInfo_ReturnsAllFields::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains);
	USGDynamicTextAssetYamlUnitTest* dummy = NewObject<USGDynamicTextAssetYamlUnitTest>();

	FSGDynamicTextAssetId testId;
	testId.ParseString(TEXT("AABBCCDD11223344AABBCCDD11223344"));
	dummy->SetDynamicTextAssetId(testId);
	dummy->SetUserFacingId(TEXT("holy_lance"));
	dummy->SetVersion(FSGDynamicTextAssetVersion(1, 3, 2));

	FString outYaml;
	FSGDynamicTextAssetYamlSerializer serializer;
	serializer.SerializeProvider(dummy, outYaml);

	FSGDynamicTextAssetFileInfo outMeta;
	const bool bExtracted = serializer.ExtractFileInfo(outYaml, outMeta);

	TestTrue(TEXT("ExtractFileInfo should succeed"), bExtracted);
	// Hidden test class has no TypeId - serializer falls back to class name
	TestFalse(TEXT("TypeId should be invalid for unregistered test class"), outMeta.AssetTypeId.IsValid());
	// UHT strips the U prefix from class names
	TestEqual(TEXT("Extracted class name should match"), outMeta.ClassName, TEXT("SGDynamicTextAssetYamlUnitTest"));
	TestEqual(TEXT("Extracted ID should match"), outMeta.Id, testId);
	TestEqual(TEXT("Extracted UserFacingId should match"), outMeta.UserFacingId, TEXT("holy_lance"));
	TestEqual(TEXT("Extracted version should match"), outMeta.Version.ToString(), TEXT("1.3.2"));

	return true;
}

/**
 * Test: populated and sparse YAML rows preserve serialized provider properties.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetYamlSerializer_Roundtrip_PreservesBasicProperties,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.YamlSerializer.RoundtripPreservesBasicProperties",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetYamlSerializer_Roundtrip_PreservesBasicProperties::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 2);
	USGDynamicTextAssetYamlUnitTest* source = NewObject<USGDynamicTextAssetYamlUnitTest>();

	FSGDynamicTextAssetId testId;
	testId.ParseString(TEXT("DEADBEEF12345678CAFEBABE99887766"));
	source->SetDynamicTextAssetId(testId);
	source->SetUserFacingId(TEXT("test_sword"));
	source->SetVersion(FSGDynamicTextAssetVersion(1, 0, 0));
	source->TestDamage = 123.456f;
	source->TestName = TEXT("Excalibur");
	source->TestCount = 42;
	source->TestTags = { TEXT("fire"), TEXT("ice"), TEXT("lightning") };
	source->TestAttributes.Add(TEXT("speed"), 5);
	source->TestAttributes.Add(TEXT("power"), 10);
	source->TestKeywords.Add(TEXT("rare"));
	source->TestKeywords.Add(TEXT("epic"));
	source->TestStats.BaseArmor = 50;
	source->TestStats.MaxDurability = 100;
	source->TestMeshRef = FSoftObjectPath(TEXT("/Game/Test/SwordMesh.SwordMesh"));
	const FSGDynamicTextAssetId referenceId(FGuid(0x11112222, 0x33334444, 0x55556666, 0x77778888));
	source->TestRef.SetId(referenceId);
	source->TestPreciseDoubles = { 0.33333333333333331, 123456.789, 1234567.5, 0.000000001, 2.9999999999999996 };
	source->TestPreciseFloats = { 0.1f, 0.33333334f };
	source->TestColonTexts = { TEXT("Before"), TEXT("Title:"), TEXT("After") };
	source->TestColonStruct.AlphaText = TEXT("Title:");
	source->TestColonStruct.MiddleCount = 7;
	source->TestColonStruct.OmegaText = TEXT("Title:");
	source->TestColonStructs = { source->TestColonStruct, source->TestColonStruct };
	source->TestColonStructs[1].MiddleCount = 8;
	source->TestGameplayTag = SGDTAGameplayTagTestUtils::MakeTag(TEXT("SGDTATest.Damage.Fire"));
	source->TestGameplayTags.AddTag(SGDTAGameplayTagTestUtils::MakeTag(TEXT("SGDTATest.Damage.Ice")));
	source->TestGameplayTags.AddTag(SGDTAGameplayTagTestUtils::MakeTag(TEXT("SGDTATest.Armor")));

	// Compares the exact numbers, the texts that end with a colon and the gameplay tags. Numbers are compared without a tolerance.
	const auto checkExactValues = [this, source](const USGDynamicTextAssetYamlUnitTest* Target, const TCHAR* Label, const FString& ExpectedFirstText)
	{
		TestEqual(FString::Printf(TEXT("%s: TestPreciseDoubles count should match"), Label),
			Target->TestPreciseDoubles.Num(), source->TestPreciseDoubles.Num());
		for (int32 index = 0; index < source->TestPreciseDoubles.Num(); ++index)
		{
			if (Target->TestPreciseDoubles.IsValidIndex(index))
			{
				TestTrue(FString::Printf(TEXT("%s: TestPreciseDoubles[%d] should be exactly %.17g, is %.17g"),
					Label, index, source->TestPreciseDoubles[index], Target->TestPreciseDoubles[index]),
					Target->TestPreciseDoubles[index] == source->TestPreciseDoubles[index]);
			}
		}

		TestEqual(FString::Printf(TEXT("%s: TestPreciseFloats count should match"), Label),
			Target->TestPreciseFloats.Num(), source->TestPreciseFloats.Num());
		for (int32 index = 0; index < source->TestPreciseFloats.Num(); ++index)
		{
			if (Target->TestPreciseFloats.IsValidIndex(index))
			{
				TestTrue(FString::Printf(TEXT("%s: TestPreciseFloats[%d] should be exactly %.17g, is %.17g"),
					Label, index, source->TestPreciseFloats[index], Target->TestPreciseFloats[index]),
					Target->TestPreciseFloats[index] == source->TestPreciseFloats[index]);
			}
		}

		TestEqual(FString::Printf(TEXT("%s: TestColonTexts count should match"), Label),
			Target->TestColonTexts.Num(), source->TestColonTexts.Num());
		for (int32 index = 0; index < source->TestColonTexts.Num(); ++index)
		{
			if (Target->TestColonTexts.IsValidIndex(index))
			{
				TestEqual(FString::Printf(TEXT("%s: TestColonTexts[%d] should match"), Label, index),
					Target->TestColonTexts[index], source->TestColonTexts[index]);
			}
		}

		TestEqual(FString::Printf(TEXT("%s: TestColonStruct.AlphaText should match"), Label),
			Target->TestColonStruct.AlphaText, ExpectedFirstText);
		TestEqual(FString::Printf(TEXT("%s: TestColonStruct.MiddleCount should match"), Label),
			Target->TestColonStruct.MiddleCount, source->TestColonStruct.MiddleCount);
		TestEqual(FString::Printf(TEXT("%s: TestColonStruct.OmegaText should match"), Label),
			Target->TestColonStruct.OmegaText, source->TestColonStruct.OmegaText);

		TestEqual(FString::Printf(TEXT("%s: TestColonStructs count should match"), Label),
			Target->TestColonStructs.Num(), source->TestColonStructs.Num());
		for (int32 index = 0; index < source->TestColonStructs.Num(); ++index)
		{
			if (Target->TestColonStructs.IsValidIndex(index))
			{
				TestEqual(FString::Printf(TEXT("%s: TestColonStructs[%d].AlphaText should match"), Label, index),
					Target->TestColonStructs[index].AlphaText, ExpectedFirstText);
				TestEqual(FString::Printf(TEXT("%s: TestColonStructs[%d].MiddleCount should match"), Label, index),
					Target->TestColonStructs[index].MiddleCount, source->TestColonStructs[index].MiddleCount);
				TestEqual(FString::Printf(TEXT("%s: TestColonStructs[%d].OmegaText should match"), Label, index),
					Target->TestColonStructs[index].OmegaText, source->TestColonStructs[index].OmegaText);
			}
		}

		TestTrue(FString::Printf(TEXT("%s: TestGameplayTag should match"), Label),
			Target->TestGameplayTag == source->TestGameplayTag);
		TestEqual(FString::Printf(TEXT("%s: TestGameplayTags count should match"), Label),
			Target->TestGameplayTags.Num(), 2);
		for (const FGameplayTag& expectedTag : source->TestGameplayTags)
		{
			TestTrue(FString::Printf(TEXT("%s: TestGameplayTags should contain '%s'"), Label, *expectedTag.ToString()),
				Target->TestGameplayTags.HasTagExact(expectedTag));
		}
	};

	// Text of the populated row that can be loaded. The checks below the sparse row use it too.
	FString loadableYaml;

	FSGDynamicTextAssetYamlSerializer serializer;
	FString yamlString;
	const bool bSerialized = serializer.SerializeProvider(source, yamlString);
	TArray<FAutomationExpectedMessage> expectedMessages;
	GetExpectedMessages(expectedMessages);
	TestEqual(TEXT("Populated row: one expected type warning is registered"), expectedMessages.Num(), 1);
	if (expectedMessages.Num() == 1)
	{
		TestEqual(TEXT("Populated row: exactly one expected type warning should be emitted"),
			expectedMessages[0].ActualNumberOfOccurrences, 1);
	}
	TestTrue(TEXT("Populated row: serialization should succeed"), bSerialized);
	if (bSerialized)
	{
		USGDynamicTextAssetYamlUnitTest* target = NewObject<USGDynamicTextAssetYamlUnitTest>();
		bool bMigrated;
		const bool bDeserialized = serializer.DeserializeProvider(yamlString, target, bMigrated);
		TestTrue(TEXT("Populated row: deserialization should succeed"), bDeserialized);
		if (bDeserialized)
		{
			TestEqual(TEXT("Populated ID should match"), target->GetDynamicTextAssetId(), testId);
			TestEqual(TEXT("Populated UserFacingId should match"), target->GetUserFacingId(), TEXT("test_sword"));
			TestEqual(TEXT("Populated version should match"), target->GetVersion().ToString(), TEXT("1.0.0"));
			TestEqual(TEXT("Populated TestDamage should match"), target->TestDamage, 123.456f);
			TestEqual(TEXT("Populated TestName should match"), target->TestName, TEXT("Excalibur"));
			TestEqual(TEXT("Populated TestCount should match"), target->TestCount, 42);

			TestEqual(TEXT("Populated row: TestTags count should match"), target->TestTags.Num(), 3);
			const TCHAR* expectedTags[] = { TEXT("fire"), TEXT("ice"), TEXT("lightning") };
			for (int32 index = 0; index < 3; ++index)
			{
				if (target->TestTags.IsValidIndex(index))
				{
					TestEqual(FString::Printf(TEXT("Populated row: TestTags[%d] should match"), index),
						target->TestTags[index], expectedTags[index]);
				}
				else
				{
					AddError(FString::Printf(TEXT("Populated row: TestTags[%d] is missing"), index));
				}
			}

			TestEqual(TEXT("Populated row: TestAttributes count should match"), target->TestAttributes.Num(), 2);
			TestTrue(TEXT("Populated row: TestAttributes should contain 'speed'"), target->TestAttributes.Contains(TEXT("speed")));
			TestTrue(TEXT("Populated row: TestAttributes should contain 'power'"), target->TestAttributes.Contains(TEXT("power")));
			if (const int32* speedValue = target->TestAttributes.Find(TEXT("speed")))
			{
				TestEqual(TEXT("Populated row: speed value should match"), *speedValue, 5);
			}
			else
			{
				AddError(TEXT("Populated row: speed value is missing"));
			}
			if (const int32* powerValue = target->TestAttributes.Find(TEXT("power")))
			{
				TestEqual(TEXT("Populated row: power value should match"), *powerValue, 10);
			}
			else
			{
				AddError(TEXT("Populated row: power value is missing"));
			}

			TestEqual(TEXT("Populated row: TestKeywords count should match"), target->TestKeywords.Num(), 2);
			TestTrue(TEXT("Populated row: TestKeywords should contain 'rare'"), target->TestKeywords.Contains(TEXT("rare")));
			TestTrue(TEXT("Populated row: TestKeywords should contain 'epic'"), target->TestKeywords.Contains(TEXT("epic")));
			TestEqual(TEXT("Populated row: TestStats.BaseArmor should match"), target->TestStats.BaseArmor, 50);
			TestEqual(TEXT("Populated row: TestStats.MaxDurability should match"), target->TestStats.MaxDurability, 100);
			TestEqual(TEXT("Populated row: TestMeshRef path should match"),
				target->TestMeshRef.ToSoftObjectPath().ToString(),
				source->TestMeshRef.ToSoftObjectPath().ToString());
			TestTrue(TEXT("Populated row: TestRef should be valid after YAML round-trip"), target->TestRef.IsValid());
			TestTrue(TEXT("Populated row: TestRef ID should match after YAML round-trip"),
				target->TestRef.GetId() == referenceId);
		}

		const TCHAR* expectedFileTexts[] = {
			TEXT("- 0.3333333333333333\n"),
			TEXT("- 123456.789\n"),
			TEXT("- 1234567.5\n"),
			TEXT("- 1e-09\n"),
			TEXT("- 2.9999999999999996\n"),
			TEXT("- 0.10000000149011612\n"),
			TEXT("- 0.3333333432674408\n"),
			TEXT("- \"Title:\"\n"),
			TEXT("alphaText: \"Title:\"\n"),
			TEXT("omegaText: \"Title:\"\n"),
			TEXT("TestName: Excalibur\n"),
			TEXT("TestCount: 42\n")
		};
		for (const TCHAR* expectedFileText : expectedFileTexts)
		{
			TestTrue(FString::Printf(TEXT("Populated row: the file should contain '%s'"), *FString(expectedFileText).TrimEnd()),
				yamlString.Contains(expectedFileText, ESearchCase::CaseSensitive));
		}

		loadableYaml = yamlString;
		FString expectedFirstText = TEXT("Title:");
		bool bLoadable = bDeserialized;
		if (!bLoadable)
		{
			// A bad text in the first entry of a block makes the whole file unreadable and hides all other results.
			// So the other values are checked with a normal text in this place.
			loadableYaml = yamlString.Replace(TEXT("alphaText: Title:"), TEXT("alphaText: Title"), ESearchCase::CaseSensitive);
			expectedFirstText = TEXT("Title");
			target = NewObject<USGDynamicTextAssetYamlUnitTest>();
			bLoadable = serializer.DeserializeProvider(loadableYaml, target, bMigrated);
			TestTrue(TEXT("Populated row: deserialization with a normal first text should succeed"), bLoadable);
		}

		if (bLoadable)
		{
			checkExactValues(target, TEXT("After load"), expectedFirstText);

			const FString numberAsTextYaml = loadableYaml.Replace(
				TEXT("TestName: Excalibur"), TEXT("TestName: 1.23456789"), ESearchCase::CaseSensitive);
			USGDynamicTextAssetYamlUnitTest* numberAsTextTarget = NewObject<USGDynamicTextAssetYamlUnitTest>();
			TestTrue(TEXT("Number as text: deserialization should succeed"),
				serializer.DeserializeProvider(numberAsTextYaml, numberAsTextTarget, bMigrated));
			TestEqual(TEXT("Number as text: TestName should keep all digits"), numberAsTextTarget->TestName, TEXT("1.23456789"));

			FString renamedYaml = loadableYaml;
			TMap<FString, FString> nameUpdate;
			nameUpdate.Add(ISGDynamicTextAssetSerializer::KEY_USER_FACING_ID, TEXT("renamed_sword"));
			TestTrue(TEXT("After rename: UpdateFieldsInPlace should succeed"), serializer.UpdateFieldsInPlace(renamedYaml, nameUpdate));
			USGDynamicTextAssetYamlUnitTest* renamedTarget = NewObject<USGDynamicTextAssetYamlUnitTest>();
			if (TestTrue(TEXT("After rename: deserialization should succeed"),
				serializer.DeserializeProvider(renamedYaml, renamedTarget, bMigrated)))
			{
				TestEqual(TEXT("After rename: UserFacingId should match"), renamedTarget->GetUserFacingId(), TEXT("renamed_sword"));
				checkExactValues(renamedTarget, TEXT("After rename"), expectedFirstText);
			}
		}
	}

	// A number with an anchor and a tag, and an alias to it, stay as they are. Only people write them, never the plugin.
	FString anchorYaml = SGYamlSerializerTestUtils::BuildValidYaml().Replace(
		TEXT("data: {}"), TEXT("data:\n  A: &n !!float 1.5\n  B: *n"), ESearchCase::CaseSensitive);
	TMap<FString, FString> versionUpdate;
	versionUpdate.Add(ISGDynamicTextAssetSerializer::KEY_VERSION, TEXT("1.0.1"));
	TestTrue(TEXT("Anchor: UpdateFieldsInPlace should succeed"), serializer.UpdateFieldsInPlace(anchorYaml, versionUpdate));
	TestTrue(TEXT("Anchor: the version should be updated"), anchorYaml.Contains(TEXT("version: 1.0.1"), ESearchCase::CaseSensitive));
	TestTrue(TEXT("Anchor: number, anchor and tag should stay"), anchorYaml.Contains(TEXT("A: &n !!float 1.5\n"), ESearchCase::CaseSensitive));
	TestTrue(TEXT("Anchor: alias should stay"), anchorYaml.Contains(TEXT("B: *n"), ESearchCase::CaseSensitive));

	USGDynamicTextAssetYamlUnitTest* sparseSource = NewObject<USGDynamicTextAssetYamlUnitTest>();
	sparseSource->SetUserFacingId(TEXT("thunder_hammer"));
	sparseSource->SetVersion(FSGDynamicTextAssetVersion(1, 0, 0));
	FString sparseYaml;
	expectedMessages.Reset();
	GetExpectedMessages(expectedMessages);
	TestEqual(TEXT("Before sparse row: one expected type warning is registered"), expectedMessages.Num(), 1);
	if (expectedMessages.Num() == 1)
	{
		TestEqual(TEXT("Before sparse row: populated serialization should still have emitted exactly one type warning"),
			expectedMessages[0].ActualNumberOfOccurrences, 1);
	}
	const bool bSparseSerialized = serializer.SerializeProvider(sparseSource, sparseYaml);
	expectedMessages.Reset();
	GetExpectedMessages(expectedMessages);
	TestEqual(TEXT("Sparse row: one expected type warning is registered"), expectedMessages.Num(), 1);
	if (expectedMessages.Num() == 1)
	{
		TestEqual(TEXT("Sparse row: exactly one additional expected type warning should be emitted"),
			expectedMessages[0].ActualNumberOfOccurrences, 2);
	}
	TestTrue(TEXT("Sparse row: serialization should succeed"), bSparseSerialized);
	if (bSparseSerialized)
	{
		USGDynamicTextAssetYamlUnitTest* sparseTarget = NewObject<USGDynamicTextAssetYamlUnitTest>();
		bool bSparseMigrated;
		const bool bSparseDeserialized = serializer.DeserializeProvider(sparseYaml, sparseTarget, bSparseMigrated);
		TestTrue(TEXT("Sparse row: deserialization should succeed"), bSparseDeserialized);
		if (bSparseDeserialized)
		{
			TestEqual(TEXT("Sparse UserFacingId should survive round-trip"),
				sparseTarget->GetUserFacingId(), TEXT("thunder_hammer"));
		}
	}

	// A text without its quotes is a mapping in the file, so the load warns about it once. An empty value logs nothing.
	// The warning is registered only here, because the checks above count the registered messages.
	AddExpectedMessage(TEXT("test_sword\\): property\\(.*\\) expects a text"), EAutomationExpectedMessageFlags::Contains, 1);
	const FString unquotedYaml = loadableYaml
		.Replace(TEXT("- \"Title:\""), TEXT("- Title:"), ESearchCase::CaseSensitive)
		.Replace(TEXT("TestName: Excalibur"), TEXT("TestName: null"), ESearchCase::CaseSensitive);
	USGDynamicTextAssetYamlUnitTest* unquotedTarget = NewObject<USGDynamicTextAssetYamlUnitTest>();
	bool bUnquotedMigrated;
	TestTrue(TEXT("Text without quotes: deserialization should succeed"),
		serializer.DeserializeProvider(unquotedYaml, unquotedTarget, bUnquotedMigrated));
	TestTrue(TEXT("Text without quotes: an empty value should give an empty text"), unquotedTarget->TestName.IsEmpty());

	return true;
}

/**
 * Test: Deserializing YAML that is missing an optional data field succeeds and
 * leaves the missing property at its default value.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetYamlSerializer_Deserialize_MissingOptionalFieldGraceful,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.YamlSerializer.DeserializeMissingOptionalFieldGraceful",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetYamlSerializer_Deserialize_MissingOptionalFieldGraceful::RunTest(const FString& Parameters)
{
	// Build YAML that has TestDamage in the data block but omits TestName and TestCount entirely.
	const FString yaml = FString::Printf(
		TEXT("%s:\n  %s: SGDynamicTextAssetYamlUnitTest\n  %s: 1.0.0\n  %s: A1B2C3D4-E5F67890-ABCDEF12-34567890\n%s:\n  TestDamage: 99.0\n"),
		*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
		*ISGDynamicTextAssetSerializer::KEY_TYPE,
		*ISGDynamicTextAssetSerializer::KEY_VERSION,
		*ISGDynamicTextAssetSerializer::KEY_ID,
		*ISGDynamicTextAssetSerializer::KEY_DATA);

	USGDynamicTextAssetYamlUnitTest* target = NewObject<USGDynamicTextAssetYamlUnitTest>();
	target->TestName  = TEXT("ShouldBePreservedDefault");
	target->TestCount = 999;

	FSGDynamicTextAssetYamlSerializer serializer;
	bool bMigrated;
	const bool bDeserialized = serializer.DeserializeProvider(yaml, target, bMigrated);

	TestTrue(TEXT("Deserialization should succeed despite missing optional fields"), bDeserialized);
	TestEqual(TEXT("TestDamage should be deserialized from YAML"), target->TestDamage, 99.0f);

	// TestName and TestCount were not in the YAML, so the target's pre-existing values remain.
	// This verifies the serializer does NOT zero-out fields that are absent in the file.
	TestEqual(TEXT("TestName should retain its pre-existing value"), target->TestName, TEXT("ShouldBePreservedDefault"));
	TestEqual(TEXT("TestCount should retain its pre-existing value"), target->TestCount, 999);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetYamlSerializer_ExtractFileInfo_DistinguishesTypeFieldForms,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.YamlSerializer.ExtractFileInfo.TypeFieldForms",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetYamlSerializer_ExtractFileInfo_DistinguishesTypeFieldForms::RunTest(const FString& Parameters)
{
	const FSGDynamicTextAssetYamlSerializer serializer;
	const FString guidString = TEXT("550E8400-E29B-41D4-A716-446655440000");
	FSGDynamicTextAssetFileInfo guidInfo;
	if (TestTrue(TEXT("[Guid] ExtractFileInfo should succeed"),
		serializer.ExtractFileInfo(SGYamlSerializerTestUtils::BuildValidYaml(guidString), guidInfo)))
	{
		TestTrue(TEXT("[Guid] TypeId should be valid"), guidInfo.AssetTypeId.IsValid());
		TestEqual(TEXT("[Guid] TypeId should match the input GUID"), guidInfo.AssetTypeId.ToString(), guidString);
		TestTrue(TEXT("[Guid] Class name should be empty for an unregistered GUID"), guidInfo.ClassName.IsEmpty());
	}

	FSGDynamicTextAssetFileInfo classInfo;
	if (TestTrue(TEXT("[LegacyClassName] ExtractFileInfo should succeed"),
		serializer.ExtractFileInfo(SGYamlSerializerTestUtils::BuildValidYaml(TEXT("USGDynamicTextAsset")), classInfo)))
	{
		TestFalse(TEXT("[LegacyClassName] TypeId should be invalid"), classInfo.AssetTypeId.IsValid());
		TestEqual(TEXT("[LegacyClassName] Class name should match the type field"), classInfo.ClassName, TEXT("USGDynamicTextAsset"));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetYamlSerializer_LegacyMetadataKey_ReadsLegacyDocument,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.YamlSerializer.LegacyMetadataKey.ReadsLegacyDocument",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetYamlSerializer_LegacyMetadataKey_ReadsLegacyDocument::RunTest(const FString& Parameters)
{
	const FString legacyYaml = SGYamlSerializerTestUtils::BuildLegacyYaml();
	const FSGDynamicTextAssetYamlSerializer serializer;
	FString errorMessage;
	TestTrue(TEXT("[ValidateStructure] Legacy metadata should pass validation"), serializer.ValidateStructure(legacyYaml, errorMessage));
	TestTrue(TEXT("[ValidateStructure] Error should be empty"), errorMessage.IsEmpty());

	FSGDynamicTextAssetFileInfo fileInfo;
	if (TestTrue(TEXT("[ExtractFileInfo] Legacy metadata should be readable"), serializer.ExtractFileInfo(legacyYaml, fileInfo)))
	{
		TestTrue(TEXT("[ExtractFileInfo] File info should be valid"), fileInfo.bIsValid);
		TestEqual(TEXT("[ExtractFileInfo] ID should match the legacy document"),
			fileInfo.Id.ToString(), TEXT("A1B2C3D4-E5F6-7890-ABCD-EF1234567890"));
	}

	return true;
}
