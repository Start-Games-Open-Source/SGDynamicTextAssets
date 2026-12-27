// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Serialization/SGDTAJsonSerializer.h"
#include "Core/SGDynamicTextAssetTypeId.h"
#include "Management/SGDynamicTextAssetFileInfo.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Tests/SGDTAGameplayTagTestUtils.h"
#include "Tests/SGDynamicTextAssetUnitTest.h"

// Helper: Builds a valid JSON string with all required file information fields.
namespace SGJsonSerializerTestUtils
{
	FString BuildValidJson(
		const FString& TypeName = TEXT("USGDynamicTextAsset"),
		const FString& IdString = TEXT("A1B2C3D4-E5F67890-ABCDEF12-34567890"),
		const FString& VersionString = TEXT("1.0.0"))
	{
		return FString::Printf(
			TEXT("{ \"%s\": { \"%s\": \"%s\", \"%s\": \"%s\", \"%s\": \"%s\" }, \"%s\": { \"Damage\": 50 } }"),
			*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
			*ISGDynamicTextAssetSerializer::KEY_TYPE, *TypeName,
			*ISGDynamicTextAssetSerializer::KEY_ID, *IdString,
			*ISGDynamicTextAssetSerializer::KEY_VERSION, *VersionString,
			*ISGDynamicTextAssetSerializer::KEY_DATA);
	}

	/** Builds a valid JSON string using the legacy "metadata" key for backward-compat testing. */
	FString BuildLegacyJson(
		const FString& TypeName = TEXT("USGDynamicTextAsset"),
		const FString& IdString = TEXT("A1B2C3D4-E5F67890-ABCDEF12-34567890"),
		const FString& VersionString = TEXT("1.0.0"))
	{
		return FString::Printf(
			TEXT("{ \"%s\": { \"%s\": \"%s\", \"%s\": \"%s\", \"%s\": \"%s\" }, \"%s\": { \"Damage\": 50 } }"),
			*ISGDynamicTextAssetSerializer::KEY_METADATA_LEGACY,
			*ISGDynamicTextAssetSerializer::KEY_TYPE, *TypeName,
			*ISGDynamicTextAssetSerializer::KEY_ID, *IdString,
			*ISGDynamicTextAssetSerializer::KEY_VERSION, *VersionString,
			*ISGDynamicTextAssetSerializer::KEY_DATA);
	}

	FString BuildDummyJson(
		const FString& IdString = TEXT("A1B2C3D4-E5F67890-ABCDEF12-34567890"),
		const FString& VersionString = TEXT("1.0.0"),
		float Damage = 75.0f,
		const FString& Name = TEXT("TestSword"),
		int32 Count = 42)
	{
		return FString::Printf(
			TEXT("{ \"%s\": { \"%s\": \"SGDynamicTextAssetTestDummy\", \"%s\": \"%s\", \"%s\": \"%s\" }, \"%s\": { \"TestDamage\": %f, \"TestName\": \"%s\", \"TestCount\": %d } }"),
			*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
			*ISGDynamicTextAssetSerializer::KEY_TYPE,
			*ISGDynamicTextAssetSerializer::KEY_ID, *IdString,
			*ISGDynamicTextAssetSerializer::KEY_VERSION, *VersionString,
			*ISGDynamicTextAssetSerializer::KEY_DATA, Damage, *Name, Count);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetJsonSerializer_ValidateStructure_ReportsInputErrors,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.ValidateStructure.Inputs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetJsonSerializer_ValidateStructure_ReportsInputErrors::RunTest(const FString& Parameters)
{
	const FString missingType = FString::Printf(TEXT("{ \"%s\": { \"%s\": \"A1B2C3D4-E5F67890-ABCDEF12-34567890\" }, \"%s\": {} }"),
		*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
		*ISGDynamicTextAssetSerializer::KEY_ID,
		*ISGDynamicTextAssetSerializer::KEY_DATA);
	const FString missingData = FString::Printf(TEXT("{ \"%s\": { \"%s\": \"USGDynamicTextAsset\", \"%s\": \"A1B2C3D4-E5F67890-ABCDEF12-34567890\" } }"),
		*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
		*ISGDynamicTextAssetSerializer::KEY_TYPE,
		*ISGDynamicTextAssetSerializer::KEY_ID);

	struct FInputCase
	{
		const TCHAR* Name;
		FString Input;
		bool bExpectedValid;
		const TCHAR* MissingField;
	};
	const FInputCase cases[] = {
		{ TEXT("Valid"), SGJsonSerializerTestUtils::BuildValidJson(), true, nullptr },
		{ TEXT("GuidTypeField"), SGJsonSerializerTestUtils::BuildValidJson(TEXT("550E8400-E29B-41D4-A716-446655440000")), true, nullptr },
		{ TEXT("MissingType"), missingType, false, *ISGDynamicTextAssetSerializer::KEY_TYPE },
		{ TEXT("MissingData"), missingData, false, *ISGDynamicTextAssetSerializer::KEY_DATA },
		{ TEXT("Unparseable"), TEXT("this is not json at all {{{"), false, nullptr },
		{ TEXT("EmptyString"), TEXT(""), false, nullptr }
	};

	const FSGDynamicTextAssetJsonSerializer serializer;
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
 * Test: SerializeProvider returns false for null input
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetJsonSerializer_SerializeProvider_NullFails,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.SerializeNullFails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetJsonSerializer_SerializeProvider_NullFails::RunTest(const FString& Parameters)
{
	FString outJson;
	FSGDynamicTextAssetJsonSerializer serializer;

	AddExpectedError("Inputted NULL Provider");
	bool bResult = serializer.SerializeProvider(nullptr, outJson);

	TestFalse(TEXT("Null Provider should fail"), bResult);
	TestTrue(TEXT("Output should be empty"), outJson.IsEmpty());

	return true;
}

/**
 * Test: DeserializeProvider returns false for null output object
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetJsonSerializer_DeserializeProvider_NullFails,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.DeserializeNullFails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetJsonSerializer_DeserializeProvider_NullFails::RunTest(const FString& Parameters)
{
	AddExpectedError("Inputted NULL OutProvider");
	FSGDynamicTextAssetJsonSerializer serializer;
	bool bMigrated;
	bool bResult = serializer.DeserializeProvider(
		SGJsonSerializerTestUtils::BuildValidJson(), nullptr, bMigrated);

	TestFalse(TEXT("Null OutProvider should fail"), bResult);

	return true;
}

/**
 * Test: DeserializeProvider returns false for empty string
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetJsonSerializer_DeserializeProvider_EmptyStringFails,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.DeserializeEmptyStringFails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetJsonSerializer_DeserializeProvider_EmptyStringFails::RunTest(const FString& Parameters)
{
	AddExpectedError("Inputted NULL OutProvider"); // Expect to hit this because we pass nullptr
	FSGDynamicTextAssetJsonSerializer serializer;
	bool bMigrated;
	bool bResult = serializer.DeserializeProvider(TEXT(""), nullptr, bMigrated);

	TestFalse(TEXT("Empty string should fail"), bResult);

	return true;
}

/**
 * Test: SerializeProvider produces valid JSON with correct file information for a concrete subclass
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetJsonSerializer_SerializeProvider_ProducesValidJson,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.SerializeProducesValidJson",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetJsonSerializer_SerializeProvider_ProducesValidJson::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains);
	USGDynamicTextAssetUnitTest* dummy = NewObject<USGDynamicTextAssetUnitTest>();

	FSGDynamicTextAssetId testId;
	testId.ParseString(TEXT("AABBCCDD11223344AABBCCDD11223344"));
	dummy->SetDynamicTextAssetId(testId);
	dummy->SetUserFacingId(TEXT("flame_sword"));
	dummy->SetVersion(FSGDynamicTextAssetVersion(1, 2, 3));
	dummy->TestDamage = 75.0f;
	dummy->TestName = TEXT("Excalibur");
	dummy->TestCount = 42;

	FString outJson;
	FSGDynamicTextAssetJsonSerializer serializer;
	if (!TestTrue(TEXT("Serialization should succeed"), serializer.SerializeProvider(dummy, outJson)))
	{
		return false;
	}
	TestFalse(TEXT("Output JSON should not be empty"), outJson.IsEmpty());
	TestTrue(TEXT("[UserFacingId] Serialized JSON should contain userfacingid key"),
		outJson.Contains(ISGDynamicTextAssetSerializer::KEY_USER_FACING_ID));
	TestTrue(TEXT("[UserFacingId] Serialized JSON should contain the UserFacingId value"),
		outJson.Contains(TEXT("flame_sword")));

	// Validate the output is parseable JSON
	FString errorMessage;
	TestTrue(TEXT("Output should be valid JSON structure"),
		serializer.ValidateStructure(outJson, errorMessage));

	// Verify file info extraction from serialized output
	FSGDynamicTextAssetFileInfo extractedMeta;
	if (!TestTrue(TEXT("Serialized file information should be readable"), serializer.ExtractFileInfo(outJson, extractedMeta)))
	{
		return false;
	}

	// Hidden test class has no TypeId - serializer falls back to class name
	TestFalse(TEXT("TypeId should be invalid for unregistered test class"), extractedMeta.AssetTypeId.IsValid());
	TestEqual(TEXT("Extracted class name should match"), extractedMeta.ClassName, TEXT("SGDynamicTextAssetUnitTest"));
	TestEqual(TEXT("Extracted ID should match"), extractedMeta.Id, testId);
	TestEqual(TEXT("Extracted version should match"), extractedMeta.Version.ToString(), TEXT("1.2.3"));
	TestEqual(TEXT("[UserFacingId] File information should contain the serialized ID"),
		extractedMeta.UserFacingId, TEXT("flame_sword"));

	return true;
}

/**
 * Test: Serialize then Deserialize roundtrip preserves all properties
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetJsonSerializer_Roundtrip_PreservesProperties,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.RoundtripPreservesProperties",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetJsonSerializer_Roundtrip_PreservesProperties::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains);
	AddExpectedMessage(TEXT("Loading with best-effort"), EAutomationExpectedMessageFlags::Contains);
	// Arrange: create and populate source object
	USGDynamicTextAssetUnitTest* source = NewObject<USGDynamicTextAssetUnitTest>();

	FSGDynamicTextAssetId testId;
	testId.ParseString(TEXT("DEADBEEF12345678CAFEBABE99887766"));
	source->SetDynamicTextAssetId(testId);
	source->SetUserFacingId(TEXT("test_bow"));
	source->SetVersion(FSGDynamicTextAssetVersion(2, 1, 0));
	source->TestDamage = 123.456f;
	source->TestName = TEXT("Longbow");
	source->TestCount = 99;
	source->TestGameplayTag = SGDTAGameplayTagTestUtils::MakeTag(TEXT("SGDTATest.Damage.Fire"));
	source->TestGameplayTags.AddTag(SGDTAGameplayTagTestUtils::MakeTag(TEXT("SGDTATest.Damage.Ice")));
	source->TestGameplayTags.AddTag(SGDTAGameplayTagTestUtils::MakeTag(TEXT("SGDTATest.Armor")));

	FSGDynamicTextAssetJsonSerializer serializer;

	// Act: serialize then deserialize into a new instance
	FString jsonString;
	bool bSerialized = serializer.SerializeProvider(source, jsonString);
	TestTrue(TEXT("Serialization should succeed"), bSerialized);

	USGDynamicTextAssetUnitTest* target = NewObject<USGDynamicTextAssetUnitTest>();
	bool bMigrated;
	bool bDeserialized = serializer.DeserializeProvider(jsonString, target, bMigrated);
	TestTrue(TEXT("Deserialization should succeed"), bDeserialized);

	// Assert: verify all fields match
	TestEqual(TEXT("ID should match"), target->GetDynamicTextAssetId(), testId);
	TestEqual(TEXT("UserFacingId should match"), target->GetUserFacingId(), TEXT("test_bow"));
	TestEqual(TEXT("Version should match"), target->GetVersion().ToString(), TEXT("2.1.0"));
	TestEqual(TEXT("TestDamage should match"), target->TestDamage, 123.456f);
	TestEqual(TEXT("TestName should match"), target->TestName, TEXT("Longbow"));
	TestEqual(TEXT("TestCount should match"), target->TestCount, 99);
	TestTrue(TEXT("TestGameplayTag should match"), target->TestGameplayTag == source->TestGameplayTag);
	TestEqual(TEXT("TestGameplayTags count should match"), target->TestGameplayTags.Num(), 2);
	for (const FGameplayTag& expectedTag : source->TestGameplayTags)
	{
		TestTrue(FString::Printf(TEXT("TestGameplayTags should contain '%s'"), *expectedTag.ToString()),
			target->TestGameplayTags.HasTagExact(expectedTag));
	}

	return true;
}

/**
 * Test: DeserializeProvider correctly populates ID and version from JSON file information
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetJsonSerializer_DeserializeProvider_PopulatesFileInfo,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.DeserializePopulatesFileInfo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetJsonSerializer_DeserializeProvider_PopulatesFileInfo::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("does not match OutProvider"), EAutomationExpectedMessageFlags::Contains);
	AddExpectedMessage(TEXT("Loading with best-effort."), EAutomationExpectedMessageFlags::Contains);

	const FString json = SGJsonSerializerTestUtils::BuildDummyJson(
		TEXT("AABBCCDD-11223344-AABBCCDD-11223344"), TEXT("3.7.1"), 50.0f, TEXT("Dagger"), 10);

	USGDynamicTextAssetUnitTest* target = NewObject<USGDynamicTextAssetUnitTest>();
	FSGDynamicTextAssetJsonSerializer serializer;
	bool bMigrated;
	bool bDeserialized = serializer.DeserializeProvider(json, target, bMigrated);
	TestTrue(TEXT("Deserialization should succeed"), bDeserialized);

	FSGDynamicTextAssetId expectedId;
	expectedId.ParseString(TEXT("AABBCCDD11223344AABBCCDD11223344"));
	TestEqual(TEXT("ID should be set from JSON"), target->GetDynamicTextAssetId(), expectedId);
	TestEqual(TEXT("Version should be set from JSON"), target->GetVersion().ToString(), TEXT("3.7.1"));
	TestEqual(TEXT("TestDamage should be set from JSON"), target->TestDamage, 50.0f);
	TestEqual(TEXT("TestName should be set from JSON"), target->TestName, TEXT("Dagger"));
	TestEqual(TEXT("TestCount should be set from JSON"), target->TestCount, 10);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetJsonSerializer_DeserializeProvider_ReadsOptionalUserFacingId,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.UserFacingId.DeserializePresentAndMissing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetJsonSerializer_DeserializeProvider_ReadsOptionalUserFacingId::RunTest(const FString& Parameters)
{
	const FString present = FString::Printf(
		TEXT("{ \"%s\": { \"%s\": \"SGDynamicTextAssetUnitTest\", \"%s\": \"AABBCCDD-11223344-AABBCCDD-11223344\", \"%s\": \"1.0.0\", \"%s\": \"ice_staff\" }, \"%s\": { \"TestDamage\": 30.0 } }"),
		*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
		*ISGDynamicTextAssetSerializer::KEY_TYPE,
		*ISGDynamicTextAssetSerializer::KEY_ID,
		*ISGDynamicTextAssetSerializer::KEY_VERSION,
		*ISGDynamicTextAssetSerializer::KEY_USER_FACING_ID,
		*ISGDynamicTextAssetSerializer::KEY_DATA);
	const FString missing = FString::Printf(
		TEXT("{ \"%s\": { \"%s\": \"SGDynamicTextAssetUnitTest\", \"%s\": \"AABBCCDD-11223344-AABBCCDD-11223344\", \"%s\": \"1.0.0\" }, \"%s\": { \"TestDamage\": 10.0 } }"),
		*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
		*ISGDynamicTextAssetSerializer::KEY_TYPE,
		*ISGDynamicTextAssetSerializer::KEY_ID,
		*ISGDynamicTextAssetSerializer::KEY_VERSION,
		*ISGDynamicTextAssetSerializer::KEY_DATA);

	const FSGDynamicTextAssetJsonSerializer serializer;
	USGDynamicTextAssetUnitTest* presentTarget = NewObject<USGDynamicTextAssetUnitTest>();
	bool bPresentMigrated = false;
	if (TestTrue(TEXT("[Present] Deserialization should succeed"), serializer.DeserializeProvider(present, presentTarget, bPresentMigrated)))
	{
		TestEqual(TEXT("[Present] UserFacingId should be restored"), presentTarget->GetUserFacingId(), TEXT("ice_staff"));
	}

	USGDynamicTextAssetUnitTest* missingTarget = NewObject<USGDynamicTextAssetUnitTest>();
	bool bMissingMigrated = false;
	if (TestTrue(TEXT("[Missing] Deserialization should succeed"), serializer.DeserializeProvider(missing, missingTarget, bMissingMigrated)))
	{
		TestTrue(TEXT("[Missing] UserFacingId should be empty"), missingTarget->GetUserFacingId().IsEmpty());
	}

	return true;
}

/**
 * Test: Serialize then Deserialize roundtrip preserves UserFacingId
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetJsonSerializer_Roundtrip_PreservesUserFacingId,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.UserFacingId.RoundtripPreserves",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetJsonSerializer_Roundtrip_PreservesUserFacingId::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains);
	USGDynamicTextAssetUnitTest* source = NewObject<USGDynamicTextAssetUnitTest>();

	FSGDynamicTextAssetId testId;
	testId.ParseString(TEXT("DEADBEEF12345678CAFEBABE99887766"));
	source->SetDynamicTextAssetId(testId);
	source->SetUserFacingId(TEXT("thunder_hammer"));
	source->SetVersion(FSGDynamicTextAssetVersion(1, 0, 0));
	source->TestDamage = 200.0f;

	FString jsonString;
	FSGDynamicTextAssetJsonSerializer serializer;
	bool bSerialized = serializer.SerializeProvider(source, jsonString);
	TestTrue(TEXT("Serialization should succeed"), bSerialized);

	USGDynamicTextAssetUnitTest* target = NewObject<USGDynamicTextAssetUnitTest>();
	bool bMigrated;
	bool bDeserialized = serializer.DeserializeProvider(jsonString, target, bMigrated);
	TestTrue(TEXT("Deserialization should succeed"), bDeserialized);
	TestEqual(TEXT("UserFacingId should survive roundtrip"), target->GetUserFacingId(), TEXT("thunder_hammer"));

	return true;
}

/**
 * Test: ExtractFileInfo reads userfacingid from file information block
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetJsonSerializer_ExtractFileInfo_ReadsUserFacingId,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.UserFacingId.ExtractFileInfo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetJsonSerializer_ExtractFileInfo_ReadsUserFacingId::RunTest(const FString& Parameters)
{
	const FString json = FString::Printf(
		TEXT("{ \"%s\": { \"%s\": \"SGDynamicTextAssetUnitTest\", \"%s\": \"AABBCCDD-11223344-AABBCCDD-11223344\", \"%s\": \"1.0.0\", \"%s\": \"holy_shield\" }, \"%s\": {} }"),
		*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
		*ISGDynamicTextAssetSerializer::KEY_TYPE,
		*ISGDynamicTextAssetSerializer::KEY_ID,
		*ISGDynamicTextAssetSerializer::KEY_VERSION,
		*ISGDynamicTextAssetSerializer::KEY_USER_FACING_ID,
		*ISGDynamicTextAssetSerializer::KEY_DATA);

	FSGDynamicTextAssetJsonSerializer serializer;
	FSGDynamicTextAssetFileInfo outMeta;
	bool bExtracted = serializer.ExtractFileInfo(json, outMeta);
	TestTrue(TEXT("ExtractFileInfo should succeed"), bExtracted);
	TestEqual(TEXT("UserFacingId should be extracted"), outMeta.UserFacingId, TEXT("holy_shield"));
	TestFalse(TEXT("TypeId should be invalid for legacy class name format"), outMeta.AssetTypeId.IsValid());

	return true;
}

/**
 * Test: FSGDynamicTextAssetRef round-trip preserves the ID (resolved on demand, not stored).
 *
 * Confirms the JSON serializer path correctly calls ImportTextItem() via
 * FJsonObjectConverter when it encounters a string-valued JSON property for
 * a struct that has HasImportTextItem() (i.e. FSGDynamicTextAssetRef).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetJsonSerializer_Roundtrip_PreservesFSGDynamicTextAssetRef,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.RoundtripPreservesFSGDynamicTextAssetRef",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetJsonSerializer_Roundtrip_PreservesFSGDynamicTextAssetRef::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains);
	// Arrange: create a source object with a known FSGDynamicTextAssetRef ID.
	USGDynamicTextAssetUnitTest* source = NewObject<USGDynamicTextAssetUnitTest>();
	source->SetVersion(FSGDynamicTextAssetVersion(1, 0, 0));

	const FSGDynamicTextAssetId testId(FGuid(0xDEADBEEF, 0x12345678, 0xCAFEBABE, 0x99887766));
	source->TestRef.SetId(testId);

	// Act: serialize then deserialize into a fresh instance.
	FSGDynamicTextAssetJsonSerializer serializer;
	FString jsonString;
	const bool bSerialized = serializer.SerializeProvider(source, jsonString);
	TestTrue(TEXT("Serialization should succeed"), bSerialized);

	USGDynamicTextAssetUnitTest* target = NewObject<USGDynamicTextAssetUnitTest>();
	bool bMigrated;
	const bool bDeserialized = serializer.DeserializeProvider(jsonString, target, bMigrated);

	// Assert: ID must survive the round-trip intact.
	TestTrue(TEXT("Deserialization should succeed"), bDeserialized);
	TestTrue(TEXT("TestRef should be valid after JSON round-trip"), target->TestRef.IsValid());
	TestTrue(TEXT("TestRef ID should match after JSON round-trip"), target->TestRef.GetId() == testId);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetJsonSerializer_ExtractFileInfo_DistinguishesTypeFieldForms,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.ExtractFileInfo.TypeFieldForms",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetJsonSerializer_ExtractFileInfo_DistinguishesTypeFieldForms::RunTest(const FString& Parameters)
{
	const FSGDynamicTextAssetJsonSerializer serializer;
	const FString guidString = TEXT("550E8400-E29B-41D4-A716-446655440000");
	FSGDynamicTextAssetFileInfo guidInfo;
	if (TestTrue(TEXT("[Guid] ExtractFileInfo should succeed"),
		serializer.ExtractFileInfo(SGJsonSerializerTestUtils::BuildValidJson(guidString), guidInfo)))
	{
		TestTrue(TEXT("[Guid] TypeId should be valid"), guidInfo.AssetTypeId.IsValid());
		TestEqual(TEXT("[Guid] TypeId should match the input GUID"), guidInfo.AssetTypeId.ToString(), guidString);
		TestTrue(TEXT("[Guid] Class name should be empty for an unregistered GUID"), guidInfo.ClassName.IsEmpty());
	}

	FSGDynamicTextAssetFileInfo classInfo;
	if (TestTrue(TEXT("[LegacyClassName] ExtractFileInfo should succeed"),
		serializer.ExtractFileInfo(SGJsonSerializerTestUtils::BuildValidJson(TEXT("USGDynamicTextAsset")), classInfo)))
	{
		TestFalse(TEXT("[LegacyClassName] TypeId should be invalid"), classInfo.AssetTypeId.IsValid());
		TestEqual(TEXT("[LegacyClassName] Class name should match the type field"), classInfo.ClassName, TEXT("USGDynamicTextAsset"));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetJsonSerializer_ExtractFileInfo_MissingMetadataBlock,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.ExtractFileInfo.MissingMetadataBlock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetJsonSerializer_ExtractFileInfo_MissingMetadataBlock::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetJsonSerializer serializer;
	FSGDynamicTextAssetFileInfo fileInfo;
	TestFalse(TEXT("A JSON object without DTA metadata has no file info"),
		serializer.ExtractFileInfo(TEXT("{\"changed\":true}"), fileInfo));
	TestFalse(TEXT("The missing metadata leaves the output invalid"), fileInfo.bIsValid);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetJsonSerializer_LegacyMetadataKey_ReadsLegacyDocument,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.LegacyMetadataKey.ReadsLegacyDocument",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetJsonSerializer_LegacyMetadataKey_ReadsLegacyDocument::RunTest(const FString& Parameters)
{
	const FString legacyJson = SGJsonSerializerTestUtils::BuildLegacyJson();
	const FSGDynamicTextAssetJsonSerializer serializer;
	FString errorMessage;
	TestTrue(TEXT("[ValidateStructure] Legacy metadata should pass validation"), serializer.ValidateStructure(legacyJson, errorMessage));
	TestTrue(TEXT("[ValidateStructure] Error should be empty"), errorMessage.IsEmpty());

	FSGDynamicTextAssetFileInfo fileInfo;
	if (TestTrue(TEXT("[ExtractFileInfo] Legacy metadata should be readable"), serializer.ExtractFileInfo(legacyJson, fileInfo)))
	{
		TestTrue(TEXT("[ExtractFileInfo] File info should be valid"), fileInfo.bIsValid);
		TestEqual(TEXT("[ExtractFileInfo] ID should match the legacy document"),
			fileInfo.Id.ToString(), TEXT("A1B2C3D4-E5F6-7890-ABCD-EF1234567890"));
	}

	return true;
}
