// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Core/SGDTAClassId.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/BitWriter.h"
#include "Serialization/BitReader.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDTAClassId_Construction_PreservesGuidValidity,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.DTAClassId.Construction.PreservesGuidValidity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDTAClassId_Construction_PreservesGuidValidity::RunTest(const FString& Parameters)
{
	FSGDTAClassId defaultId;
	TestFalse(TEXT("Default-constructed ClassId should be invalid"), defaultId.IsValid());
	TestFalse(TEXT("Default-constructed underlying GUID should be invalid"), defaultId.GetGuid().IsValid());
	TestFalse(TEXT("INVALID_CLASS_ID should be invalid"), FSGDTAClassId::INVALID_CLASS_ID.IsValid());

	const FGuid validGuid(0x550E8400, 0xE29B41D4, 0xA7164466, 0x55440000);
	const FSGDTAClassId id = FSGDTAClassId::FromGuid(validGuid);
	TestTrue(TEXT("FromGuid with valid GUID should produce valid ClassId"), id.IsValid());
	TestEqual(TEXT("FromGuid should preserve the original GUID"), id.GetGuid(), validGuid);

	const FSGDTAClassId invalidId = FSGDTAClassId::FromGuid(FGuid());
	TestFalse(TEXT("FromGuid with invalid GUID should produce invalid ClassId"), invalidId.IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDTAClassId_GeneratedId_Lifecycle,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.DTAClassId.GeneratedId.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDTAClassId_GeneratedId_Lifecycle::RunTest(const FString& Parameters)
{
	FSGDTAClassId firstId = FSGDTAClassId::NewGeneratedId();
	FSGDTAClassId secondId = FSGDTAClassId::NewGeneratedId();
	TestTrue(TEXT("First generated ClassId should be valid before regeneration"), firstId.IsValid());
	TestTrue(TEXT("Second generated ClassId should be valid before invalidation"), secondId.IsValid());
	TestFalse(TEXT("Two generated ClassIds should not compare equal"), firstId == secondId);
	TestTrue(TEXT("Two generated ClassIds should be different"), firstId != secondId);

	const FGuid originalGuid = firstId.GetGuid();
	firstId.GenerateNewId();
	TestTrue(TEXT("Regenerated ClassId should be valid"), firstId.IsValid());
	TestNotEqual(TEXT("Regeneration should replace the underlying GUID"), firstId.GetGuid(), originalGuid);

	secondId.Invalidate();
	TestFalse(TEXT("Invalidated ClassId should be invalid"), secondId.IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDTAClassId_StringConversion_ParseAndRoundtrip,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.DTAClassId.StringConversion.ParseAndRoundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDTAClassId_StringConversion_ParseAndRoundtrip::RunTest(const FString& Parameters)
{
	const FSGDTAClassId fixedId = FSGDTAClassId::FromString(TEXT("550E8400-E29B-41D4-A716-446655440000"));
	TestTrue(TEXT("FromString with valid GUID string should produce valid ClassId"), fixedId.IsValid());

	const FSGDTAClassId emptyId = FSGDTAClassId::FromString(TEXT(""));
	TestFalse(TEXT("FromString with empty string should produce invalid ClassId"), emptyId.IsValid());

	const FSGDTAClassId garbageId = FSGDTAClassId::FromString(TEXT("not-a-valid-guid"));
	TestFalse(TEXT("FromString with garbage string should produce invalid ClassId"), garbageId.IsValid());

	const FSGDTAClassId original = FSGDTAClassId::NewGeneratedId();
	const FString str = original.ToString();
	if (TestFalse(TEXT("ToString of generated ClassId should return non-empty string"), str.IsEmpty()))
	{
		TestTrue(TEXT("Generated ClassId string should roundtrip"), FSGDTAClassId::FromString(str) == original);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDTAClassId_ParseString_ValidAndInvalid,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.DTAClassId.ParseString.ValidAndInvalid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDTAClassId_ParseString_ValidAndInvalid::RunTest(const FString& Parameters)
{
	// Valid parse
	FSGDTAClassId id;
	bool bResult = id.ParseString(TEXT("550E8400-E29B-41D4-A716-446655440000"));
	TestTrue(TEXT("ParseString with valid GUID should return true"), bResult);
	TestTrue(TEXT("ClassId should be valid after successful ParseString"), id.IsValid());

	// Invalid parse
	FSGDTAClassId id2;
	bool bResult2 = id2.ParseString(TEXT("not-a-guid"));
	TestFalse(TEXT("ParseString with invalid string should return false"), bResult2);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDTAClassId_Equality_ByGuid,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.DTAClassId.Equality.ByGuid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDTAClassId_Equality_ByGuid::RunTest(const FString& Parameters)
{
	const FGuid guid(1, 2, 3, 4);
	const FGuid otherGuid(1, 2, 3, 5);
	const FSGDTAClassId classId = FSGDTAClassId::FromGuid(guid);
	const FSGDTAClassId sameId = FSGDTAClassId::FromGuid(guid);
	const FSGDTAClassId otherId = FSGDTAClassId::FromGuid(otherGuid);
	TestTrue(TEXT("Same GUID: ClassIds compare equal"), classId == sameId);
	TestFalse(TEXT("Same GUID: ClassIds do not compare unequal"), classId != sameId);
	TestFalse(TEXT("Different GUIDs: ClassIds do not compare equal"), classId == otherId);
	TestTrue(TEXT("Different GUIDs: ClassIds compare unequal"), classId != otherId);
	FSGDTAClassId firstInvalid;
	FSGDTAClassId secondInvalid;
	TestTrue(TEXT("Two default-constructed ClassIds compare equal"), firstInvalid == secondInvalid);

	TestTrue(TEXT("ClassId should equal the FGuid it was constructed from"), classId == guid);
	TestFalse(TEXT("ClassId should not be unequal to the FGuid it was constructed from"), classId != guid);
	TestFalse(TEXT("ClassId should not equal a different FGuid"), classId == otherGuid);
	TestTrue(TEXT("ClassId should be unequal to a different FGuid"), classId != otherGuid);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDTAClassId_GetTypeHash_SameAndDifferentIds,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.DTAClassId.GetTypeHash.SameAndDifferentIds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDTAClassId_GetTypeHash_SameAndDifferentIds::RunTest(const FString& Parameters)
{
	const FGuid guid(1, 2, 3, 4);
	const FSGDTAClassId firstId = FSGDTAClassId::FromGuid(guid);
	const FSGDTAClassId sameId = FSGDTAClassId::FromGuid(guid);
	TestEqual(TEXT("ClassIds from the same GUID should hash equally"), GetTypeHash(firstId), GetTypeHash(sameId));

	// Generate several pairs to reduce false-positive probability
	int32 differentCount = 0;
	constexpr int32 NUM_TRIALS = 10;

	for (int32 i = 0; i < NUM_TRIALS; ++i)
	{
		FSGDTAClassId id1 = FSGDTAClassId::NewGeneratedId();
		FSGDTAClassId id2 = FSGDTAClassId::NewGeneratedId();

		if (GetTypeHash(id1) != GetTypeHash(id2))
		{
			++differentCount;
		}
	}

	// With 32-bit hashes, collision probability per pair is ~1/2^32.
	// Expect all or nearly all to differ.
	TestTrue(FString::Printf(TEXT("Generated ClassId hashes: %d of %d pairs differ (at most one collision)"),
		differentCount, NUM_TRIALS), differentCount >= NUM_TRIALS - 1);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDTAClassId_Serialize_BinaryRoundtrip,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.DTAClassId.Serialize.BinaryRoundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDTAClassId_Serialize_BinaryRoundtrip::RunTest(const FString& Parameters)
{
	FSGDTAClassId original = FSGDTAClassId::NewGeneratedId();

	// Write
	TArray<uint8> buffer;
	FMemoryWriter writer(buffer);
	original.Serialize(writer);

	TestTrue(TEXT("Serialized buffer should not be empty"), buffer.Num() > 0);

	// Read
	FSGDTAClassId deserialized;
	FMemoryReader reader(buffer);
	deserialized.Serialize(reader);

	TestTrue(TEXT("Deserialized ClassId should match original"), deserialized == original);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDTAClassId_NetSerialize_Roundtrip,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.DTAClassId.NetSerialize.Roundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDTAClassId_NetSerialize_Roundtrip::RunTest(const FString& Parameters)
{
	FSGDTAClassId original = FSGDTAClassId::NewGeneratedId();

	// Write - FGuid is 16 bytes = 128 bits, allocate enough
	TArray<uint8> buffer;
	buffer.SetNumZeroed(256);
	FBitWriter writer(256 * 8);

	bool bWriteSuccess = false;
	original.NetSerialize(writer, nullptr, bWriteSuccess);
	TestTrue(TEXT("NetSerialize write should succeed"), bWriteSuccess);

	// Read
	FBitReader reader(writer.GetData(), writer.GetNumBits());
	FSGDTAClassId deserialized;
	bool bReadSuccess = false;
	deserialized.NetSerialize(reader, nullptr, bReadSuccess);
	TestTrue(TEXT("NetSerialize read should succeed"), bReadSuccess);

	TestTrue(TEXT("Net-deserialized ClassId should match original"), deserialized == original);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDTAClassId_ExportImportTextItem_Roundtrip,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.DTAClassId.ExportImportTextItem.Roundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDTAClassId_ExportImportTextItem_Roundtrip::RunTest(const FString& Parameters)
{
	FSGDTAClassId original = FSGDTAClassId::NewGeneratedId();

	// Export
	FString exported;
	FSGDTAClassId defaultValue;
	bool bExported = original.ExportTextItem(exported, defaultValue, nullptr, 0, nullptr);

	TestTrue(TEXT("ExportTextItem should succeed"), bExported);
	TestFalse(TEXT("Exported string should not be empty"), exported.IsEmpty());

	// Import
	FSGDTAClassId imported;
	const TCHAR* importBuffer = *exported;
	bool bImported = imported.ImportTextItem(importBuffer, 0, nullptr, nullptr);

	TestTrue(TEXT("ImportTextItem should succeed"), bImported);
	TestTrue(TEXT("Imported ClassId should match original"), imported == original);

	return true;
}
