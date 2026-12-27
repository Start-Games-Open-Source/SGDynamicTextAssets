// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Serialization/SGDTAXmlSerializer.h"
#include "Core/SGDynamicTextAssetTypeId.h"
#include "Management/SGDynamicTextAssetFileInfo.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Tests/SGDTAGameplayTagTestUtils.h"
#include "Tests/SGDTAXmlUnitTest.h"

// Helper utilities shared across XML serializer tests.
namespace SGXmlSerializerTestUtils
{
	/**
	 * Builds a minimal valid XML string with all required structural blocks.
	 * Uses KEY_ constants for file information field names and hardcodes the XML structural
	 * tags (DynamicTextAsset, sgFileInformation, data) which are stable XML format constants.
	 */
	FString BuildValidXml(
		const FString& TypeName = TEXT("USGDynamicTextAsset"),
		const FString& IdString = TEXT("A1B2C3D4-E5F67890-ABCDEF12-34567890"),
		const FString& VersionString = TEXT("1.0.0"))
	{
		return FString::Printf(
			TEXT("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<DynamicTextAsset>\n    <%s>\n        <%s>%s</%s>\n        <%s>%s</%s>\n        <%s>%s</%s>\n    </%s>\n    <data/>\n</DynamicTextAsset>"),
			*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
			*ISGDynamicTextAssetSerializer::KEY_TYPE, *TypeName, *ISGDynamicTextAssetSerializer::KEY_TYPE,
			*ISGDynamicTextAssetSerializer::KEY_VERSION, *VersionString, *ISGDynamicTextAssetSerializer::KEY_VERSION,
			*ISGDynamicTextAssetSerializer::KEY_ID, *IdString, *ISGDynamicTextAssetSerializer::KEY_ID,
			*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION);
	}
	/** Builds a valid XML string using the legacy "metadata" tag for backward-compat testing. */
	FString BuildLegacyXml(
		const FString& TypeName = TEXT("USGDynamicTextAsset"),
		const FString& IdString = TEXT("A1B2C3D4-E5F67890-ABCDEF12-34567890"),
		const FString& VersionString = TEXT("1.0.0"))
	{
		return FString::Printf(
			TEXT("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<DynamicTextAsset>\n    <%s>\n        <%s>%s</%s>\n        <%s>%s</%s>\n        <%s>%s</%s>\n    </%s>\n    <data/>\n</DynamicTextAsset>"),
			*ISGDynamicTextAssetSerializer::KEY_METADATA_LEGACY,
			*ISGDynamicTextAssetSerializer::KEY_TYPE, *TypeName, *ISGDynamicTextAssetSerializer::KEY_TYPE,
			*ISGDynamicTextAssetSerializer::KEY_VERSION, *VersionString, *ISGDynamicTextAssetSerializer::KEY_VERSION,
			*ISGDynamicTextAssetSerializer::KEY_ID, *IdString, *ISGDynamicTextAssetSerializer::KEY_ID,
			*ISGDynamicTextAssetSerializer::KEY_METADATA_LEGACY);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetXmlSerializer_ValidateStructure_ReportsInputErrors,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.XmlSerializer.ValidateStructure.Inputs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetXmlSerializer_ValidateStructure_ReportsInputErrors::RunTest(const FString& Parameters)
{
	const FString missingType = FString::Printf(
		TEXT("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<DynamicTextAsset>\n    <%s>\n        <%s>A1B2C3D4-E5F67890-ABCDEF12-34567890</%s>\n    </%s>\n    <data/>\n</DynamicTextAsset>"),
		*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
		*ISGDynamicTextAssetSerializer::KEY_ID, *ISGDynamicTextAssetSerializer::KEY_ID,
		*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION);
	const FString missingData = FString::Printf(
		TEXT("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<DynamicTextAsset>\n    <%s>\n        <%s>USGDynamicTextAsset</%s>\n    </%s>\n</DynamicTextAsset>"),
		*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
		*ISGDynamicTextAssetSerializer::KEY_TYPE, *ISGDynamicTextAssetSerializer::KEY_TYPE,
		*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION);

	struct FInputCase
	{
		const TCHAR* Name;
		FString Input;
		bool bExpectedValid;
		const TCHAR* MissingField;
	};
	const FInputCase cases[] = {
		{ TEXT("Valid"), SGXmlSerializerTestUtils::BuildValidXml(), true, nullptr },
		{ TEXT("MissingType"), missingType, false, *ISGDynamicTextAssetSerializer::KEY_TYPE },
		{ TEXT("MissingData"), missingData, false, *ISGDynamicTextAssetSerializer::KEY_DATA },
		{ TEXT("Malformed"), TEXT("this is not xml at all <<<"), false, nullptr },
		{ TEXT("EmptyString"), TEXT(""), false, nullptr }
	};

	const FSGDynamicTextAssetXmlSerializer serializer;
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
	FSGDynamicTextAssetXmlSerializer_SerializeProvider_NullFails,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.XmlSerializer.SerializeNullFails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetXmlSerializer_SerializeProvider_NullFails::RunTest(const FString& Parameters)
{
	FString outXml;
	FSGDynamicTextAssetXmlSerializer serializer;

	AddExpectedError("Inputted NULL Provider");
	const bool bResult = serializer.SerializeProvider(nullptr, outXml);

	TestFalse(TEXT("Null Provider should fail"), bResult);
	TestTrue(TEXT("Output should be empty"), outXml.IsEmpty());

	return true;
}

/**
 * Test: DeserializeProvider returns false for null output object.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetXmlSerializer_DeserializeProvider_NullFails,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.XmlSerializer.DeserializeNullFails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetXmlSerializer_DeserializeProvider_NullFails::RunTest(const FString& Parameters)
{
	AddExpectedError("Inputted NULL OutProvider");
	FSGDynamicTextAssetXmlSerializer serializer;
	bool bMigrated;
	const bool bResult = serializer.DeserializeProvider(
		SGXmlSerializerTestUtils::BuildValidXml(), nullptr, bMigrated);

	TestFalse(TEXT("Null OutProvider should fail"), bResult);

	return true;
}

/**
 * Test: SerializeProvider produces output that passes ValidateStructure and contains
 * all four file information fields with the correct values.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetXmlSerializer_SerializeProvider_ProducesValidXml,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.XmlSerializer.SerializeProducesValidXml",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetXmlSerializer_SerializeProvider_ProducesValidXml::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains);
	USGDynamicTextAssetXmlUnitTest* dummy = NewObject<USGDynamicTextAssetXmlUnitTest>();

	FSGDynamicTextAssetId testId;
	testId.ParseString(TEXT("AABBCCDD11223344AABBCCDD11223344"));
	dummy->SetDynamicTextAssetId(testId);
	dummy->SetUserFacingId(TEXT("test_axe"));
	dummy->SetVersion(FSGDynamicTextAssetVersion(1, 0, 0));
	dummy->TestDamage = 80.0f;

	FString outXml;
	FSGDynamicTextAssetXmlSerializer serializer;
	const bool bSerialized = serializer.SerializeProvider(dummy, outXml);
	TestTrue(TEXT("Serialization should succeed"), bSerialized);
	TestFalse(TEXT("Output XML should not be empty"), outXml.IsEmpty());

	FString errorMessage;
	TestTrue(TEXT("Output should be valid XML structure"),
		serializer.ValidateStructure(outXml, errorMessage));

	return true;
}

/**
 * Test: ExtractFileInfo returns all four fields correctly after a round-trip through SerializeProvider.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetXmlSerializer_ExtractFileInfo_ReturnsAllFields,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.XmlSerializer.ExtractFileInfoReturnsAllFields",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetXmlSerializer_ExtractFileInfo_ReturnsAllFields::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains);
	USGDynamicTextAssetXmlUnitTest* dummy = NewObject<USGDynamicTextAssetXmlUnitTest>();

	FSGDynamicTextAssetId testId;
	testId.ParseString(TEXT("AABBCCDD11223344AABBCCDD11223344"));
	dummy->SetDynamicTextAssetId(testId);
	dummy->SetUserFacingId(TEXT("holy_lance"));
	dummy->SetVersion(FSGDynamicTextAssetVersion(1, 3, 2));

	FString outXml;
	FSGDynamicTextAssetXmlSerializer serializer;
	serializer.SerializeProvider(dummy, outXml);

	FSGDynamicTextAssetFileInfo outMeta;
	const bool bExtracted = serializer.ExtractFileInfo(outXml, outMeta);

	TestTrue(TEXT("ExtractFileInfo should succeed"), bExtracted);
	// Hidden test class has no TypeId - serializer falls back to class name
	TestFalse(TEXT("TypeId should be invalid for unregistered test class"), outMeta.AssetTypeId.IsValid());
	TestEqual(TEXT("Extracted class name should match"), outMeta.ClassName, TEXT("SGDynamicTextAssetXmlUnitTest"));
	TestEqual(TEXT("Extracted ID should match"), outMeta.Id, testId);
	TestEqual(TEXT("Extracted UserFacingId should match"), outMeta.UserFacingId, TEXT("holy_lance"));
	TestEqual(TEXT("Extracted version should match"), outMeta.Version.ToString(), TEXT("1.3.2"));

	return true;
}

/**
 * Test: populated and sparse XML rows preserve serialized provider properties.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetXmlSerializer_Roundtrip_PreservesBasicProperties,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.XmlSerializer.RoundtripPreservesBasicProperties",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetXmlSerializer_Roundtrip_PreservesBasicProperties::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 2);
	USGDynamicTextAssetXmlUnitTest* source = NewObject<USGDynamicTextAssetXmlUnitTest>();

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
	source->TestPreciseDoubles = { 0.33333333333333331, 123456.789, 1234567.5, 0.000000001, 2.9999999999999996, 1.5, 1e20 };
	source->TestPreciseFloats = { 0.1f, 0.33333334f };
	source->TestDescription = TEXT("Line one\nLine two");
	source->TestStats.Note = TEXT("One  two");
	source->TestTexts = {
		TEXT("Line one\nLine two"),
		TEXT("Line one\r\nLine two"),
		TEXT("One\ttwo"),
		TEXT("One  two"),
		TEXT(" Leading"),
		TEXT("Trailing "),
		TEXT("   "),
		TEXT("One&#10;two"),
		TEXT("One two")
	};
	source->TestTextMap.Add(TEXT("Note"), TEXT("Line one\nLine two"));

	// The value of each key is its place in the list, starting at 1
	const TArray<FString> specialKeys = {
		TEXT("Fire Sword"),
		TEXT("Fire Axe"),
		TEXT("Line\nBreak"),
		TEXT(" Padded "),
		TEXT(""),
		TEXT("/Game/Test/Sword.Sword"),
		TEXT("a<b"),
		TEXT("a\"b"),
		TEXT("A &lt; B"),
		TEXT("R&D"),
		TEXT("1"),
		TEXT("Item")
	};
	for (int32 index = 0; index < specialKeys.Num(); ++index)
	{
		source->TestSpecialKeys.Add(specialKeys[index], index + 1);
	}
	source->TestGameplayTag = SGDTAGameplayTagTestUtils::MakeTag(TEXT("SGDTATest.Damage.Fire"));
	source->TestGameplayTags.AddTag(SGDTAGameplayTagTestUtils::MakeTag(TEXT("SGDTATest.Damage.Ice")));
	source->TestGameplayTags.AddTag(SGDTAGameplayTagTestUtils::MakeTag(TEXT("SGDTATest.Armor")));

	FSGDynamicTextAssetXmlSerializer serializer;
	FString xmlString;
	const bool bSerialized = serializer.SerializeProvider(source, xmlString);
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
		USGDynamicTextAssetXmlUnitTest* target = NewObject<USGDynamicTextAssetXmlUnitTest>();
		bool bMigrated;
		bool bDeserialized = serializer.DeserializeProvider(xmlString, target, bMigrated);
		TestTrue(TEXT("Populated row: deserialization should succeed"), bDeserialized);
		if (!bDeserialized)
		{
			// One key that breaks the file must not hide the result of all other values
			const TCHAR* breakingNames[] = { TEXT("<>"), TEXT("/Game/Test/Sword.Sword>"), TEXT("<a<b>"), TEXT("<a\"b>") };
			TArray<FString> fileLines;
			xmlString.ParseIntoArray(fileLines, TEXT("\n"), false);
			fileLines.RemoveAll([&breakingNames](const FString& Line)
			{
				for (const TCHAR* breakingName : breakingNames)
				{
					if (Line.Contains(breakingName, ESearchCase::CaseSensitive))
					{
						return true;
					}
				}
				return false;
			});
			target = NewObject<USGDynamicTextAssetXmlUnitTest>();
			bDeserialized = serializer.DeserializeProvider(FString::Join(fileLines, TEXT("\n")), target, bMigrated);
			TestTrue(TEXT("Populated row: deserialization without the keys that break the file should succeed"), bDeserialized);
		}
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
			TestTrue(TEXT("Populated row: TestRef should be valid after XML round-trip"), target->TestRef.IsValid());
			TestTrue(TEXT("Populated row: TestRef ID should match after XML round-trip"),
				target->TestRef.GetId() == referenceId);

			// Numbers are compared without a tolerance
			TestEqual(TEXT("Populated row: TestPreciseDoubles count should match"),
				target->TestPreciseDoubles.Num(), source->TestPreciseDoubles.Num());
			for (int32 index = 0; index < source->TestPreciseDoubles.Num(); ++index)
			{
				if (target->TestPreciseDoubles.IsValidIndex(index))
				{
					TestTrue(FString::Printf(TEXT("Populated row: TestPreciseDoubles[%d] should be exactly %.17g, is %.17g"),
						index, source->TestPreciseDoubles[index], target->TestPreciseDoubles[index]),
						target->TestPreciseDoubles[index] == source->TestPreciseDoubles[index]);
				}
			}
			TestEqual(TEXT("Populated row: TestPreciseFloats count should match"),
				target->TestPreciseFloats.Num(), source->TestPreciseFloats.Num());
			for (int32 index = 0; index < source->TestPreciseFloats.Num(); ++index)
			{
				if (target->TestPreciseFloats.IsValidIndex(index))
				{
					TestTrue(FString::Printf(TEXT("Populated row: TestPreciseFloats[%d] should be exactly %.17g, is %.17g"),
						index, source->TestPreciseFloats[index], target->TestPreciseFloats[index]),
						target->TestPreciseFloats[index] == source->TestPreciseFloats[index]);
				}
			}

			// Texts are compared with upper and lower case and with all white space
			const auto checkText = [this](const FString& What, const FString& Actual, const FString& Expected)
			{
				TestTrue(FString::Printf(TEXT("Populated row: %s should be '%s', is '%s'"), *What,
					*Expected.ReplaceCharWithEscapedChar(), *Actual.ReplaceCharWithEscapedChar()),
					Actual.Equals(Expected, ESearchCase::CaseSensitive));
			};
			checkText(TEXT("TestDescription"), target->TestDescription, source->TestDescription);
			checkText(TEXT("TestStats.Note"), target->TestStats.Note, source->TestStats.Note);
			checkText(TEXT("TestTextMap['Note']"), target->TestTextMap.FindRef(TEXT("Note")), source->TestTextMap.FindRef(TEXT("Note")));
			TestEqual(TEXT("Populated row: TestTexts count should match"), target->TestTexts.Num(), source->TestTexts.Num());
			for (int32 index = 0; index < source->TestTexts.Num(); ++index)
			{
				if (target->TestTexts.IsValidIndex(index))
				{
					checkText(FString::Printf(TEXT("TestTexts[%d]"), index), target->TestTexts[index], source->TestTexts[index]);
				}
			}

			TestEqual(TEXT("Populated row: TestSpecialKeys count should match"),
				target->TestSpecialKeys.Num(), source->TestSpecialKeys.Num());
			for (int32 index = 0; index < specialKeys.Num(); ++index)
			{
				TestEqual(FString::Printf(TEXT("Populated row: the value of the key '%s' should match"),
					*specialKeys[index].ReplaceCharWithEscapedChar()),
					target->TestSpecialKeys.FindRef(specialKeys[index]), index + 1);
			}

			TestTrue(TEXT("Populated row: TestGameplayTag should match"), target->TestGameplayTag == source->TestGameplayTag);
			TestEqual(TEXT("Populated row: TestGameplayTags count should match"), target->TestGameplayTags.Num(), 2);
			for (const FGameplayTag& expectedTag : source->TestGameplayTags)
			{
				TestTrue(FString::Printf(TEXT("Populated row: TestGameplayTags should contain '%s'"), *expectedTag.ToString()),
					target->TestGameplayTags.HasTagExact(expectedTag));
			}
		}

		// Numbers whose text is already exact keep it, also without an exponent
		const TCHAR* expectedFileTexts[] = {
			TEXT("<TestCount>42.0</TestCount>"),
			TEXT("<Item>1.5</Item>"),
			TEXT("<Item>100000000000000000000.0</Item>"),

			// Safe keys and texts look as before, and the others have their own form
			TEXT("<speed>5.0</speed>"),
			TEXT("<R&D>10.0</R&D>"),
			TEXT("<1>11.0</1>"),
			TEXT("<Item>12.0</Item>"),
			TEXT("<Item>One two</Item>"),
			TEXT("<Item key=\"Fire Sword\">1.0</Item>"),
			TEXT("<Item>One &#32;two</Item>")
		};
		for (const TCHAR* expectedFileText : expectedFileTexts)
		{
			TestTrue(FString::Printf(TEXT("Populated row: the file should contain '%s'"), expectedFileText),
				xmlString.Contains(expectedFileText, ESearchCase::CaseSensitive));
		}
	}

	USGDynamicTextAssetXmlUnitTest* sparseSource = NewObject<USGDynamicTextAssetXmlUnitTest>();
	sparseSource->SetUserFacingId(TEXT("thunder_hammer"));
	sparseSource->SetVersion(FSGDynamicTextAssetVersion(1, 0, 0));
	FString sparseXml;
	expectedMessages.Reset();
	GetExpectedMessages(expectedMessages);
	TestEqual(TEXT("Before sparse row: one expected type warning is registered"), expectedMessages.Num(), 1);
	if (expectedMessages.Num() == 1)
	{
		TestEqual(TEXT("Before sparse row: populated serialization should still have emitted exactly one type warning"),
			expectedMessages[0].ActualNumberOfOccurrences, 1);
	}
	const bool bSparseSerialized = serializer.SerializeProvider(sparseSource, sparseXml);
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
		USGDynamicTextAssetXmlUnitTest* sparseTarget = NewObject<USGDynamicTextAssetXmlUnitTest>();
		bool bSparseMigrated;
		const bool bSparseDeserialized = serializer.DeserializeProvider(sparseXml, sparseTarget, bSparseMigrated);
		TestTrue(TEXT("Sparse row: deserialization should succeed"), bSparseDeserialized);
		if (bSparseDeserialized)
		{
			TestEqual(TEXT("Sparse UserFacingId should survive round-trip"),
				sparseTarget->GetUserFacingId(), TEXT("thunder_hammer"));
		}
	}

	// Last, because the checks above count the expected messages: a file of an older version with a key and a text
	// that the load cuts gives one Warning, and none after someone repaired the file by hand
	AddExpectedMessage(TEXT("old_sword.*2 keys, names or texts that the load cuts.*Fire Sword.*TestName"),
		EAutomationExpectedMessageFlags::Contains, 1);
	const FString oldXml = TEXT(
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<DynamicTextAsset>\n"
		"    <sgFileInformation>\n"
		"        <type>SGDynamicTextAssetXmlUnitTest</type>\n"
		"        <version>1.0.0</version>\n"
		"        <id>A1B2C3D4-E5F67890-ABCDEF12-34567890</id>\n"
		"        <userfacingid>old_sword</userfacingid>\n"
		"    </sgFileInformation>\n"
		"    <data>\n"
		"        <!-- <Not An Element>  </Not An Element> -->\n"
		"        <TestAttributes>\n"
		"            <Fire Sword>5.0</Fire Sword>\n"
		"        </TestAttributes>\n"
		"        <TestName>Line one\nLine two</TestName>\n"
		"        <TestTags>\n"
		"        </TestTags>\n"
		"    </data>\n"
		"</DynamicTextAsset>\n");
	USGDynamicTextAssetXmlUnitTest* oldTarget = NewObject<USGDynamicTextAssetXmlUnitTest>();
	bool bOldMigrated = false;
	TestTrue(TEXT("Old file: deserialization should succeed"),
		serializer.DeserializeProvider(oldXml, oldTarget, bOldMigrated));

	const FString repairedXml = oldXml
		.Replace(TEXT("<Fire Sword>5.0</Fire Sword>"), TEXT("<Item key=\"Fire Sword\">5.0</Item>"), ESearchCase::CaseSensitive)
		.Replace(TEXT("Line one\nLine two"), TEXT("Line one&#10;Line two"), ESearchCase::CaseSensitive);
	USGDynamicTextAssetXmlUnitTest* repairedTarget = NewObject<USGDynamicTextAssetXmlUnitTest>();
	TestTrue(TEXT("Repaired file: deserialization should succeed"),
		serializer.DeserializeProvider(repairedXml, repairedTarget, bOldMigrated));
	TestEqual(TEXT("Repaired file: TestAttributes count should match"), repairedTarget->TestAttributes.Num(), 1);
	TestEqual(TEXT("Repaired file: the value of the key 'Fire Sword' should match"),
		repairedTarget->TestAttributes.FindRef(TEXT("Fire Sword")), 5);
	TestTrue(FString::Printf(TEXT("Repaired file: TestName should have two lines, is '%s'"),
		*repairedTarget->TestName.ReplaceCharWithEscapedChar()),
		repairedTarget->TestName.Equals(TEXT("Line one\nLine two"), ESearchCase::CaseSensitive));

	return true;
}

/**
 * Test: Deserializing XML that is missing an optional data field succeeds and
 * leaves the missing property at its default value.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetXmlSerializer_Deserialize_MissingOptionalFieldGraceful,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.XmlSerializer.DeserializeMissingOptionalFieldGraceful",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetXmlSerializer_Deserialize_MissingOptionalFieldGraceful::RunTest(const FString& Parameters)
{
	// Build XML that has TestDamage in the data block but omits TestName and TestCount entirely.
	const FString xml = FString::Printf(
		TEXT("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<DynamicTextAsset>\n    <%s>\n        <%s>SGDynamicTextAssetXmlUnitTest</%s>\n        <%s>1.0.0</%s>\n        <%s>A1B2C3D4-E5F67890-ABCDEF12-34567890</%s>\n    </%s>\n    <%s>\n        <TestDamage>99.0</TestDamage>\n    </%s>\n</DynamicTextAsset>"),
		*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
		*ISGDynamicTextAssetSerializer::KEY_TYPE,    *ISGDynamicTextAssetSerializer::KEY_TYPE,
		*ISGDynamicTextAssetSerializer::KEY_VERSION, *ISGDynamicTextAssetSerializer::KEY_VERSION,
		*ISGDynamicTextAssetSerializer::KEY_ID,      *ISGDynamicTextAssetSerializer::KEY_ID,
		*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
		*ISGDynamicTextAssetSerializer::KEY_DATA,    *ISGDynamicTextAssetSerializer::KEY_DATA);

	USGDynamicTextAssetXmlUnitTest* target = NewObject<USGDynamicTextAssetXmlUnitTest>();
	target->TestName  = TEXT("ShouldBePreservedDefault");
	target->TestCount = 999;

	FSGDynamicTextAssetXmlSerializer serializer;
	bool bMigrated;
	const bool bDeserialized = serializer.DeserializeProvider(xml, target, bMigrated);

	TestTrue(TEXT("Deserialization should succeed despite missing optional fields"), bDeserialized);
	TestEqual(TEXT("TestDamage should be deserialized from XML"), target->TestDamage, 99.0f);

	// TestName and TestCount were not in the XML, so the target's pre-existing values remain.
	// This verifies the serializer does NOT zero-out fields that are absent in the file.
	TestEqual(TEXT("TestName should retain its pre-existing value"), target->TestName, TEXT("ShouldBePreservedDefault"));
	TestEqual(TEXT("TestCount should retain its pre-existing value"), target->TestCount, 999);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetXmlSerializer_ExtractFileInfo_DistinguishesTypeFieldForms,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.XmlSerializer.ExtractFileInfo.TypeFieldForms",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetXmlSerializer_ExtractFileInfo_DistinguishesTypeFieldForms::RunTest(const FString& Parameters)
{
	const FSGDynamicTextAssetXmlSerializer serializer;
	const FString guidString = TEXT("550E8400-E29B-41D4-A716-446655440000");
	FSGDynamicTextAssetFileInfo guidInfo;
	if (TestTrue(TEXT("[Guid] ExtractFileInfo should succeed"),
		serializer.ExtractFileInfo(SGXmlSerializerTestUtils::BuildValidXml(guidString), guidInfo)))
	{
		TestTrue(TEXT("[Guid] TypeId should be valid"), guidInfo.AssetTypeId.IsValid());
		TestEqual(TEXT("[Guid] TypeId should match the input GUID"), guidInfo.AssetTypeId.ToString(), guidString);
		TestTrue(TEXT("[Guid] Class name should be empty for an unregistered GUID"), guidInfo.ClassName.IsEmpty());
	}

	FSGDynamicTextAssetFileInfo classInfo;
	if (TestTrue(TEXT("[LegacyClassName] ExtractFileInfo should succeed"),
		serializer.ExtractFileInfo(SGXmlSerializerTestUtils::BuildValidXml(TEXT("USGDynamicTextAsset")), classInfo)))
	{
		TestFalse(TEXT("[LegacyClassName] TypeId should be invalid"), classInfo.AssetTypeId.IsValid());
		TestEqual(TEXT("[LegacyClassName] Class name should match the type field"), classInfo.ClassName, TEXT("USGDynamicTextAsset"));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetXmlSerializer_LegacyMetadataKey_ReadsLegacyDocument,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.XmlSerializer.LegacyMetadataKey.ReadsLegacyDocument",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetXmlSerializer_LegacyMetadataKey_ReadsLegacyDocument::RunTest(const FString& Parameters)
{
	const FString legacyXml = SGXmlSerializerTestUtils::BuildLegacyXml();
	const FSGDynamicTextAssetXmlSerializer serializer;
	FString errorMessage;
	TestTrue(TEXT("[ValidateStructure] Legacy metadata should pass validation"), serializer.ValidateStructure(legacyXml, errorMessage));
	TestTrue(TEXT("[ValidateStructure] Error should be empty"), errorMessage.IsEmpty());

	FSGDynamicTextAssetFileInfo fileInfo;
	if (TestTrue(TEXT("[ExtractFileInfo] Legacy metadata should be readable"), serializer.ExtractFileInfo(legacyXml, fileInfo)))
	{
		TestTrue(TEXT("[ExtractFileInfo] File info should be valid"), fileInfo.bIsValid);
		TestEqual(TEXT("[ExtractFileInfo] ID should match the legacy document"),
			fileInfo.Id.ToString(), TEXT("A1B2C3D4-E5F6-7890-ABCD-EF1234567890"));
	}

	return true;
}
