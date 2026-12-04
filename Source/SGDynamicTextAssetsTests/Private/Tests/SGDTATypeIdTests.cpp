// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Core/SGDynamicTextAssetTypeId.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/BitWriter.h"
#include "Serialization/BitReader.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeId_Construction_PreservesGuidValidity,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.TypeId.Construction.PreservesGuidValidity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeId_Construction_PreservesGuidValidity::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetTypeId defaultId;
	TestFalse(TEXT("Default-constructed TypeId should be invalid"), defaultId.IsValid());
	TestFalse(TEXT("Default-constructed underlying GUID should be invalid"), defaultId.GetGuid().IsValid());
	TestFalse(TEXT("INVALID_TYPE_ID should be invalid"), FSGDynamicTextAssetTypeId::INVALID_TYPE_ID.IsValid());

	const FGuid validGuid(0x550E8400, 0xE29B41D4, 0xA7164466, 0x55440000);
	const FSGDynamicTextAssetTypeId id = FSGDynamicTextAssetTypeId::FromGuid(validGuid);
	TestTrue(TEXT("FromGuid with valid GUID should produce valid TypeId"), id.IsValid());
	TestEqual(TEXT("FromGuid should preserve the original GUID"), id.GetGuid(), validGuid);

	const FSGDynamicTextAssetTypeId invalidId = FSGDynamicTextAssetTypeId::FromGuid(FGuid());
	TestFalse(TEXT("FromGuid with invalid GUID should produce invalid TypeId"), invalidId.IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeId_GeneratedId_Lifecycle,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.TypeId.GeneratedId.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeId_GeneratedId_Lifecycle::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetTypeId firstId = FSGDynamicTextAssetTypeId::NewGeneratedId();
	const FSGDynamicTextAssetTypeId secondId = FSGDynamicTextAssetTypeId::NewGeneratedId();
	TestTrue(TEXT("First generated TypeId should be valid before invalidation"), firstId.IsValid());
	TestTrue(TEXT("Second generated TypeId should be valid"), secondId.IsValid());
	TestFalse(TEXT("Two generated TypeIds should not compare equal"), firstId == secondId);
	TestTrue(TEXT("Two generated TypeIds should be different"), firstId != secondId);

	firstId.Invalidate();
	TestFalse(TEXT("Invalidated TypeId should be invalid"), firstId.IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeId_StringConversion_ParseAndRoundtrip,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.TypeId.StringConversion.ParseAndRoundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeId_StringConversion_ParseAndRoundtrip::RunTest(const FString& Parameters)
{
	const FSGDynamicTextAssetTypeId fixedId = FSGDynamicTextAssetTypeId::FromString(TEXT("550E8400-E29B-41D4-A716-446655440000"));
	TestTrue(TEXT("FromString with valid GUID string should produce valid TypeId"), fixedId.IsValid());

	const FSGDynamicTextAssetTypeId emptyId = FSGDynamicTextAssetTypeId::FromString(TEXT(""));
	TestFalse(TEXT("FromString with empty string should produce invalid TypeId"), emptyId.IsValid());

	const FSGDynamicTextAssetTypeId garbageId = FSGDynamicTextAssetTypeId::FromString(TEXT("not-a-valid-guid"));
	TestFalse(TEXT("FromString with garbage string should produce invalid TypeId"), garbageId.IsValid());

	const FSGDynamicTextAssetTypeId original = FSGDynamicTextAssetTypeId::NewGeneratedId();
	const FString str = original.ToString();
	if (TestFalse(TEXT("ToString of generated TypeId should return non-empty string"), str.IsEmpty()))
	{
		TestTrue(TEXT("Generated TypeId string should roundtrip"), FSGDynamicTextAssetTypeId::FromString(str) == original);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeId_Equality_ByGuid,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.TypeId.Equality.ByGuid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeId_Equality_ByGuid::RunTest(const FString& Parameters)
{
	const FGuid guid(1, 2, 3, 4);
	const FGuid otherGuid(1, 2, 3, 5);
	const FSGDynamicTextAssetTypeId typeId = FSGDynamicTextAssetTypeId::FromGuid(guid);
	const FSGDynamicTextAssetTypeId sameId = FSGDynamicTextAssetTypeId::FromGuid(guid);
	const FSGDynamicTextAssetTypeId otherId = FSGDynamicTextAssetTypeId::FromGuid(otherGuid);
	TestTrue(TEXT("Same GUID: TypeIds compare equal"), typeId == sameId);
	TestFalse(TEXT("Same GUID: TypeIds do not compare unequal"), typeId != sameId);
	TestFalse(TEXT("Different GUIDs: TypeIds do not compare equal"), typeId == otherId);
	TestTrue(TEXT("Different GUIDs: TypeIds compare unequal"), typeId != otherId);
	FSGDynamicTextAssetTypeId firstInvalid;
	FSGDynamicTextAssetTypeId secondInvalid;
	TestTrue(TEXT("Two default-constructed TypeIds compare equal"), firstInvalid == secondInvalid);

	TestTrue(TEXT("TypeId should equal the FGuid it was constructed from"), typeId == guid);
	TestFalse(TEXT("TypeId should not be unequal to the FGuid it was constructed from"), typeId != guid);
	TestFalse(TEXT("TypeId should not equal a different FGuid"), typeId == otherGuid);
	TestTrue(TEXT("TypeId should be unequal to a different FGuid"), typeId != otherGuid);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeId_GetTypeHash_SameAndDifferentIds,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.TypeId.GetTypeHash.SameAndDifferentIds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeId_GetTypeHash_SameAndDifferentIds::RunTest(const FString& Parameters)
{
	const FGuid guid(1, 2, 3, 4);
	const FSGDynamicTextAssetTypeId firstId = FSGDynamicTextAssetTypeId::FromGuid(guid);
	const FSGDynamicTextAssetTypeId sameId = FSGDynamicTextAssetTypeId::FromGuid(guid);
	TestEqual(TEXT("TypeIds from the same GUID should hash equally"), GetTypeHash(firstId), GetTypeHash(sameId));

	// Generate several pairs to reduce false-positive probability
	int32 differentCount = 0;
	constexpr int32 NUM_TRIALS = 10;

	for (int32 i = 0; i < NUM_TRIALS; ++i)
	{
		FSGDynamicTextAssetTypeId id1 = FSGDynamicTextAssetTypeId::NewGeneratedId();
		FSGDynamicTextAssetTypeId id2 = FSGDynamicTextAssetTypeId::NewGeneratedId();

		if (GetTypeHash(id1) != GetTypeHash(id2))
		{
			++differentCount;
		}
	}

	// With 32-bit hashes, collision probability per pair is ~1/2^32.
	// Expect all or nearly all to differ.
	TestTrue(FString::Printf(TEXT("Generated TypeId hashes: %d of %d pairs differ (at most one collision)"),
		differentCount, NUM_TRIALS), differentCount >= NUM_TRIALS - 1);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeId_Serialize_BinaryRoundtrip,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.TypeId.Serialize.BinaryRoundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeId_Serialize_BinaryRoundtrip::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetTypeId original = FSGDynamicTextAssetTypeId::NewGeneratedId();

	// Write
	TArray<uint8> buffer;
	FMemoryWriter writer(buffer);
	original.Serialize(writer);

	TestTrue(TEXT("Serialized buffer should not be empty"), buffer.Num() > 0);

	// Read
	FSGDynamicTextAssetTypeId deserialized;
	FMemoryReader reader(buffer);
	deserialized.Serialize(reader);

	TestTrue(TEXT("Deserialized TypeId should match original"), deserialized == original);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeId_NetSerialize_Roundtrip,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.TypeId.NetSerialize.Roundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeId_NetSerialize_Roundtrip::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetTypeId original = FSGDynamicTextAssetTypeId::NewGeneratedId();

	// Write  - FGuid is 16 bytes = 128 bits, allocate enough
	TArray<uint8> buffer;
	buffer.SetNumZeroed(256);
	FBitWriter writer(256 * 8);

	bool bWriteSuccess = false;
	original.NetSerialize(writer, nullptr, bWriteSuccess);
	TestTrue(TEXT("NetSerialize write should succeed"), bWriteSuccess);

	// Read
	FBitReader reader(writer.GetData(), writer.GetNumBits());
	FSGDynamicTextAssetTypeId deserialized;
	bool bReadSuccess = false;
	deserialized.NetSerialize(reader, nullptr, bReadSuccess);
	TestTrue(TEXT("NetSerialize read should succeed"), bReadSuccess);

	TestTrue(TEXT("Net-deserialized TypeId should match original"), deserialized == original);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeId_ExportImportTextItem_Roundtrip,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.TypeId.ExportImportTextItem.Roundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeId_ExportImportTextItem_Roundtrip::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetTypeId original = FSGDynamicTextAssetTypeId::NewGeneratedId();

	// Export
	FString exported;
	FSGDynamicTextAssetTypeId defaultValue;
	bool bExported = original.ExportTextItem(exported, defaultValue, nullptr, 0, nullptr);

	TestTrue(TEXT("ExportTextItem should succeed"), bExported);
	TestFalse(TEXT("Exported string should not be empty"), exported.IsEmpty());

	// Import
	FSGDynamicTextAssetTypeId imported;
	const TCHAR* importBuffer = *exported;
	bool bImported = imported.ImportTextItem(importBuffer, 0, nullptr, nullptr);

	TestTrue(TEXT("ImportTextItem should succeed"), bImported);
	TestTrue(TEXT("Imported TypeId should match original"), imported == original);

	return true;
}
