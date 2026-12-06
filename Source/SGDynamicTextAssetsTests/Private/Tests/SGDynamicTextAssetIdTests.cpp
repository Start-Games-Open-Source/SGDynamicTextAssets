// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Core/SGDynamicTextAssetId.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/BitWriter.h"
#include "Serialization/BitReader.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetId_Construction_PreservesGuidValidity,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.DynamicTextAssetId.Construction.PreservesGuidValidity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetId_Construction_PreservesGuidValidity::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetId defaultId;
	TestFalse(TEXT("Default-constructed ID should be invalid"), defaultId.IsValid());
	TestFalse(TEXT("Default-constructed underlying GUID should be invalid"), defaultId.GetGuid().IsValid());

	const FGuid validGuid(0xA1B2C3D4, 0xE5F67890, 0xABCDEF12, 0x34567890);
	const FSGDynamicTextAssetId id = FSGDynamicTextAssetId::FromGuid(validGuid);
	TestTrue(TEXT("FromGuid with valid GUID should produce valid ID"), id.IsValid());
	TestEqual(TEXT("FromGuid should preserve the original GUID"), id.GetGuid(), validGuid);

	const FSGDynamicTextAssetId invalidId = FSGDynamicTextAssetId::FromGuid(FGuid());
	TestFalse(TEXT("FromGuid with invalid GUID should produce invalid ID"), invalidId.IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetId_GeneratedId_Lifecycle,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.DynamicTextAssetId.GeneratedId.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetId_GeneratedId_Lifecycle::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetId firstId = FSGDynamicTextAssetId::NewGeneratedId();
	const FSGDynamicTextAssetId secondId = FSGDynamicTextAssetId::NewGeneratedId();
	TestTrue(TEXT("First generated ID should be valid before invalidation"), firstId.IsValid());
	TestTrue(TEXT("Second generated ID should be valid"), secondId.IsValid());
	TestFalse(TEXT("Two generated IDs should not compare equal"), firstId == secondId);
	TestNotEqual(TEXT("Two generated IDs should be different"), firstId, secondId);

	firstId.Invalidate();
	TestFalse(TEXT("Invalidated ID should be invalid"), firstId.IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetId_StringConversion_ParseAndRoundtrip,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.DynamicTextAssetId.StringConversion.ParseAndRoundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetId_StringConversion_ParseAndRoundtrip::RunTest(const FString& Parameters)
{
	const FSGDynamicTextAssetId fixedId = FSGDynamicTextAssetId::FromString(TEXT("A1B2C3D4-E5F67890-ABCDEF12-34567890"));
	TestTrue(TEXT("FromString with valid string should produce valid ID"), fixedId.IsValid());

	const FSGDynamicTextAssetId emptyId = FSGDynamicTextAssetId::FromString(TEXT(""));
	TestFalse(TEXT("FromString with empty string should produce invalid ID"), emptyId.IsValid());

	const FSGDynamicTextAssetId garbageId = FSGDynamicTextAssetId::FromString(TEXT("not-a-valid-id"));
	TestFalse(TEXT("FromString with garbage string should produce invalid ID"), garbageId.IsValid());

	const FSGDynamicTextAssetId original = FSGDynamicTextAssetId::NewGeneratedId();
	const FString str = original.ToString();
	if (TestFalse(TEXT("ToString of generated ID should return non-empty string"), str.IsEmpty()))
	{
		TestEqual(TEXT("Generated ID string should roundtrip"), FSGDynamicTextAssetId::FromString(str), original);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetId_Equality_ByGuid,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.DynamicTextAssetId.Equality.ByGuid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetId_Equality_ByGuid::RunTest(const FString& Parameters)
{
	const FGuid guid(1, 2, 3, 4);
	const FSGDynamicTextAssetId id = FSGDynamicTextAssetId::FromGuid(guid);
	const FSGDynamicTextAssetId sameId = FSGDynamicTextAssetId::FromGuid(guid);
	const FSGDynamicTextAssetId otherId = FSGDynamicTextAssetId::FromGuid(FGuid(1, 2, 3, 5));
	TestTrue(TEXT("Same GUID: IDs compare equal"), id == sameId);
	TestFalse(TEXT("Same GUID: IDs do not compare unequal"), id != sameId);
	TestFalse(TEXT("Different GUIDs: IDs do not compare equal"), id == otherId);
	TestTrue(TEXT("Different GUIDs: IDs compare unequal"), id != otherId);
	FSGDynamicTextAssetId firstInvalid;
	FSGDynamicTextAssetId secondInvalid;
	TestTrue(TEXT("Two default-constructed IDs compare equal"), firstInvalid == secondInvalid);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetId_GetTypeHash_SameAndDifferentIds,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.DynamicTextAssetId.GetTypeHash.SameAndDifferentIds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetId_GetTypeHash_SameAndDifferentIds::RunTest(const FString& Parameters)
{
	const FGuid guid(1, 2, 3, 4);
	const FSGDynamicTextAssetId firstId = FSGDynamicTextAssetId::FromGuid(guid);
	const FSGDynamicTextAssetId sameId = FSGDynamicTextAssetId::FromGuid(guid);
	TestEqual(TEXT("IDs from the same GUID should hash equally"), GetTypeHash(firstId), GetTypeHash(sameId));

	// Generate several pairs to reduce false-positive probability
	int32 differentCount = 0;
	constexpr int32 NUM_TRIALS = 10;

	for (int32 i = 0; i < NUM_TRIALS; ++i)
	{
		FSGDynamicTextAssetId id1 = FSGDynamicTextAssetId::NewGeneratedId();
		FSGDynamicTextAssetId id2 = FSGDynamicTextAssetId::NewGeneratedId();

		if (GetTypeHash(id1) != GetTypeHash(id2))
		{
			++differentCount;
		}
	}

	// With 32-bit hashes, collision probability per pair is ~1/2^32.
	// Expect all or nearly all to differ.
	TestTrue(FString::Printf(TEXT("Generated ID hashes: %d of %d pairs differ (at most one collision)"),
		differentCount, NUM_TRIALS), differentCount >= NUM_TRIALS - 1);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetId_Serialize_Roundtrip,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.DynamicTextAssetId.Serialize.Roundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetId_Serialize_Roundtrip::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetId original = FSGDynamicTextAssetId::NewGeneratedId();

	// Write
	TArray<uint8> buffer;
	FMemoryWriter writer(buffer);
	original.Serialize(writer);

	TestTrue(TEXT("Serialized buffer should not be empty"), buffer.Num() > 0);

	// Read
	FSGDynamicTextAssetId deserialized;
	FMemoryReader reader(buffer);
	deserialized.Serialize(reader);

	TestEqual(TEXT("Deserialized ID should match original"), deserialized, original);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetId_NetSerialize_Roundtrip,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.DynamicTextAssetId.NetSerialize.Roundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetId_NetSerialize_Roundtrip::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetId original = FSGDynamicTextAssetId::NewGeneratedId();

	// Write
	// FGuid is 16 bytes = 128 bits, allocate enough
	TArray<uint8> buffer;
	buffer.SetNumZeroed(256);
	FBitWriter writer(256 * 8);

	bool bWriteSuccess = false;
	original.NetSerialize(writer, nullptr, bWriteSuccess);
	TestTrue(TEXT("NetSerialize write should succeed"), bWriteSuccess);

	// Read
	FBitReader reader(writer.GetData(), writer.GetNumBits());
	FSGDynamicTextAssetId deserialized;
	bool bReadSuccess = false;
	deserialized.NetSerialize(reader, nullptr, bReadSuccess);
	TestTrue(TEXT("NetSerialize read should succeed"), bReadSuccess);

	TestEqual(TEXT("Net-deserialized ID should match original"), deserialized, original);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetId_ExportImportTextItem_Roundtrip,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.DynamicTextAssetId.ExportImportTextItem.Roundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetId_ExportImportTextItem_Roundtrip::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetId original = FSGDynamicTextAssetId::NewGeneratedId();

	// Export
	FString exported;
	FSGDynamicTextAssetId defaultValue;
	bool bExported = original.ExportTextItem(exported, defaultValue, nullptr, 0, nullptr);

	TestTrue(TEXT("ExportTextItem should succeed"), bExported);
	TestFalse(TEXT("Exported string should not be empty"), exported.IsEmpty());

	// Import
	FSGDynamicTextAssetId imported;
	const TCHAR* buffer = *exported;
	bool bImported = imported.ImportTextItem(buffer, 0, nullptr, nullptr);

	TestTrue(TEXT("ImportTextItem should succeed"), bImported);
	TestEqual(TEXT("Imported ID should match original"), imported, original);

	return true;
}
