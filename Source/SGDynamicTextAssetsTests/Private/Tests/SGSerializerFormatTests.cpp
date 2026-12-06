// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Core/SGDTASerializerFormat.h"
#include "Serialization/SGDTAJsonSerializer.h"
#include "Serialization/SGDTAXmlSerializer.h"
#include "Serialization/SGDTAYamlSerializer.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerFormat_Value_PreservesTypeIdAndValidity,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.SerializerFormat.Value.PreservesTypeIdAndValidity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerFormat_Value_PreservesTypeIdAndValidity::RunTest(const FString& Parameters)
{
	const auto testValue = [this](const TCHAR* CaseLabel, const FSGDTASerializerFormat& Value,
		uint32 ExpectedTypeId, bool bExpectedValid)
	{
		TestEqual(FString::Printf(TEXT("%s: stored TypeId"), CaseLabel), Value.GetTypeId(), ExpectedTypeId);
		TestEqual(FString::Printf(TEXT("%s: validity"), CaseLabel), Value.IsValid(), bExpectedValid);
	};

	FSGDTASerializerFormat defaultFormat;
	testValue(TEXT("Default"), defaultFormat, 0u, false);
	testValue(TEXT("INVALID"), FSGDTASerializerFormat::INVALID, 0u, false);
	testValue(TEXT("FromTypeId(5)"), FSGDTASerializerFormat::FromTypeId(5u), 5u, true);

	const FSGDTASerializerFormat jsonFormat = FSGDynamicTextAssetJsonSerializer::FORMAT;
	const FSGDTASerializerFormat xmlFormat = FSGDynamicTextAssetXmlSerializer::FORMAT;
	const FSGDTASerializerFormat yamlFormat = FSGDynamicTextAssetYamlSerializer::FORMAT;
	testValue(TEXT("JSON"), jsonFormat, FSGDynamicTextAssetJsonSerializer::FORMAT.GetTypeId(), true);
	testValue(TEXT("XML"), xmlFormat, FSGDynamicTextAssetXmlSerializer::FORMAT.GetTypeId(), true);
	testValue(TEXT("YAML"), yamlFormat, FSGDynamicTextAssetYamlSerializer::FORMAT.GetTypeId(), true);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerFormat_EqualityAndHash_ByTypeId,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.SerializerFormat.EqualityAndHash.ByTypeId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerFormat_EqualityAndHash_ByTypeId::RunTest(const FString& Parameters)
{
	const FSGDTASerializerFormat jsonA = FSGDynamicTextAssetJsonSerializer::FORMAT;
	const FSGDTASerializerFormat jsonB = FSGDynamicTextAssetJsonSerializer::FORMAT;
	const FSGDTASerializerFormat xmlFormat = FSGDynamicTextAssetXmlSerializer::FORMAT;

	TestTrue(TEXT("JSON copies should compare equal"), jsonA == jsonB);
	TestFalse(TEXT("JSON should not compare unequal to JSON FORMAT"), jsonA != FSGDynamicTextAssetJsonSerializer::FORMAT);
	TestEqual(TEXT("JSON copies should have equal hashes"), GetTypeHash(jsonA), GetTypeHash(jsonB));
	TestTrue(TEXT("JSON format should equal its raw uint32 TypeId"),
		jsonA == FSGDynamicTextAssetJsonSerializer::FORMAT.GetTypeId());

	TestFalse(TEXT("JSON and XML should not compare equal"), jsonA == xmlFormat);
	TestTrue(TEXT("JSON and XML should compare unequal"), jsonA != xmlFormat);
	TestNotEqual(TEXT("JSON and XML should have different hashes"), GetTypeHash(jsonA), GetTypeHash(xmlFormat));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerFormat_TextExportImport_RoundTrip,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.SerializerFormat.TextExportImport.RoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerFormat_TextExportImport_RoundTrip::RunTest(const FString& Parameters)
{
	FSGDTASerializerFormat original = FSGDynamicTextAssetJsonSerializer::FORMAT;

	// Export
	FString exported;
	FSGDTASerializerFormat defaultValue;
	original.ExportTextItem(exported, defaultValue, nullptr, 0, nullptr);

	TestFalse(TEXT("Exported string should not be empty"), exported.IsEmpty());

	// Import
	FSGDTASerializerFormat imported;
	const TCHAR* buffer = *exported;
	imported.ImportTextItem(buffer, 0, nullptr, nullptr);

	TestTrue(TEXT("Round-tripped format should equal original"), imported == original);
	TestEqual(TEXT("Round-tripped TypeId should match"),
		imported.GetTypeId(), original.GetTypeId());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerFormat_BinarySerialize_RoundTrip,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.SerializerFormat.BinarySerialize.RoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerFormat_BinarySerialize_RoundTrip::RunTest(const FString& Parameters)
{
	FSGDTASerializerFormat original = FSGDynamicTextAssetJsonSerializer::FORMAT;

	// Write
	TArray<uint8> data;
	FMemoryWriter writer(data);
	original.Serialize(writer);

	TestTrue(TEXT("Serialized data should not be empty"), data.Num() > 0);

	// Read
	FSGDTASerializerFormat loaded;
	FMemoryReader reader(data);
	loaded.Serialize(reader);

	TestTrue(TEXT("Deserialized format should equal original"), loaded == original);
	TestEqual(TEXT("Deserialized TypeId should match"),
		loaded.GetTypeId(), original.GetTypeId());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerFormat_FromExtension_ResolvesJson,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.SerializerFormat.FromExtension.ResolvesJson",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerFormat_FromExtension_ResolvesJson::RunTest(const FString& Parameters)
{
	FSGDTASerializerFormat format = FSGDTASerializerFormat::FromExtension(TEXT(".dta.json"));

	TestTrue(TEXT("Format from .dta.json extension should be valid"), format.IsValid());
	TestEqual(TEXT("Format from .dta.json should have JSON TypeId"),
		format.GetTypeId(), FSGDynamicTextAssetJsonSerializer::FORMAT.GetTypeId());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerFormat_GetFormatName_ReturnsCorrectName,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.SerializerFormat.GetFormatName.ReturnsCorrectName",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerFormat_GetFormatName_ReturnsCorrectName::RunTest(const FString& Parameters)
{
	FSGDTASerializerFormat jsonFormat = FSGDynamicTextAssetJsonSerializer::FORMAT;
	FText jsonName = jsonFormat.GetFormatName();

	TestEqual(TEXT("JSON format name should be 'JSON'"), jsonName.ToString(), TEXT("JSON"));

	FSGDTASerializerFormat invalidFormat;
	FText invalidName = invalidFormat.GetFormatName();

	TestEqual(TEXT("Invalid format name should be 'Invalid'"), invalidName.ToString(), TEXT("Invalid"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerFormat_GetSerializer_ValidAndInvalid,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.SerializerFormat.GetSerializer.ValidAndInvalid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerFormat_GetSerializer_ValidAndInvalid::RunTest(const FString& Parameters)
{
	FSGDTASerializerFormat jsonFormat = FSGDynamicTextAssetJsonSerializer::FORMAT;
	TSharedPtr<ISGDynamicTextAssetSerializer> jsonSerializer = jsonFormat.GetSerializer();

	TestTrue(TEXT("JSON format should return a non-null serializer"), jsonSerializer.IsValid());

	FSGDTASerializerFormat invalidFormat;
	TSharedPtr<ISGDynamicTextAssetSerializer> nullSerializer = invalidFormat.GetSerializer();

	TestFalse(TEXT("Invalid format should return a null serializer"), nullSerializer.IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerFormat_ToString_CorrectStringRepresentation,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Core.SerializerFormat.ToString.CorrectStringRepresentation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerFormat_ToString_CorrectStringRepresentation::RunTest(const FString& Parameters)
{
	FSGDTASerializerFormat jsonFormat = FSGDynamicTextAssetJsonSerializer::FORMAT;
	FString jsonString = jsonFormat.ToString();

	TestEqual(TEXT("JSON format ToString should return its TypeId as string"),
		jsonString, FString::FromInt(static_cast<int32>(FSGDynamicTextAssetJsonSerializer::FORMAT.GetTypeId())));

	FSGDTASerializerFormat invalidFormat;
	FString invalidString = invalidFormat.ToString();

	TestEqual(TEXT("Invalid format ToString should return '0'"), invalidString, TEXT("0"));

	return true;
}
