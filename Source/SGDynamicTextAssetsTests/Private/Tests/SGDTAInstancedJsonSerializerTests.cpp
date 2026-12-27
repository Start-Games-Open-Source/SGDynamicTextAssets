// Copyright Start Games, Inc. All Rights Reserved.

#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#include "Serialization/SGDTAJsonSerializer.h"
#include "Serialization/SGDTASerializerBase.h"
#include "Tests/SGDTAInstancedTestTypes.h"
#include "Tests/SGDTANestedInstancedTestUtils.h"

/**
 * Test: Single non-null instanced object round-trips through JSON serialization.
 * Creates a USGDTATestInstancedOwnerDTA with a populated SingleInstanced sub-object,
 * serializes to JSON, deserializes to a new instance, and verifies properties match.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FInstancedJsonRoundtrip_SingleNonNull,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.Instanced.SingleNonNull",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FInstancedJsonRoundtrip_SingleNonNull::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains);
	// Arrange
	USGDTATestInstancedOwnerDTA* source = NewObject<USGDTATestInstancedOwnerDTA>();
	source->SetVersion(FSGDynamicTextAssetVersion(1, 0, 0));
	source->PlainString = TEXT("hello");

	USGDTATestInstancedBase* subObj = NewObject<USGDTATestInstancedBase>(source);
	subObj->Name = TEXT("Test");
	subObj->Value = 42.0f;
	source->SingleInstanced = subObj;

	// Act
	FSGDynamicTextAssetJsonSerializer serializer;
	FString jsonString;
	bool bSerialized = serializer.SerializeProvider(source, jsonString);
	TestTrue(TEXT("Serialization should succeed"), bSerialized);

	USGDTATestInstancedOwnerDTA* target = NewObject<USGDTATestInstancedOwnerDTA>();
	bool bMigrated = false;
	bool bDeserialized = serializer.DeserializeProvider(jsonString, target, bMigrated);
	TestTrue(TEXT("Deserialization should succeed"), bDeserialized);

	// Assert
	TestNotNull(TEXT("SingleInstanced should not be null after round-trip"), target->SingleInstanced.Get());
	if (target->SingleInstanced)
	{
		TestEqual(TEXT("Name should match"), target->SingleInstanced->Name, TEXT("Test"));
		TestEqual(TEXT("Value should match"), target->SingleInstanced->Value, 42.0f);
	}
	TestEqual(TEXT("PlainString should match"), target->PlainString, TEXT("hello"));

	return true;
}

/**
 * Test: Null instanced object round-trips through JSON serialization.
 * Verifies the serialized JSON contains a null value and deserialization preserves nullptr.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FInstancedJsonRoundtrip_NullPreserved,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.Instanced.NullPreserved",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FInstancedJsonRoundtrip_NullPreserved::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains);
	// Arrange
	USGDTATestInstancedOwnerDTA* source = NewObject<USGDTATestInstancedOwnerDTA>();
	source->SetVersion(FSGDynamicTextAssetVersion(1, 0, 0));
	// SingleInstanced is nullptr by default

	// Act
	FSGDynamicTextAssetJsonSerializer serializer;
	FString jsonString;
	bool bSerialized = serializer.SerializeProvider(source, jsonString);
	TestTrue(TEXT("Serialization should succeed"), bSerialized);

	// Verify JSON contains null for the instanced property
	TestTrue(TEXT("JSON should contain null for SingleInstanced"), jsonString.Contains(TEXT("null")));

	USGDTATestInstancedOwnerDTA* target = NewObject<USGDTATestInstancedOwnerDTA>();
	bool bMigrated = false;
	bool bDeserialized = serializer.DeserializeProvider(jsonString, target, bMigrated);
	TestTrue(TEXT("Deserialization should succeed"), bDeserialized);

	// Assert
	TestNull(TEXT("SingleInstanced should remain null after round-trip"), target->SingleInstanced.Get());

	return true;
}

/**
 * Test: Polymorphic instanced object round-trips through JSON serialization.
 * Sets SingleInstanced to a USGDTATestInstancedDerived and verifies the derived
 * type's ExtraData property survives the round-trip.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FInstancedJsonRoundtrip_Polymorphic,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.Instanced.Polymorphic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FInstancedJsonRoundtrip_Polymorphic::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains);
	// Arrange
	USGDTATestInstancedOwnerDTA* source = NewObject<USGDTATestInstancedOwnerDTA>();
	source->SetVersion(FSGDynamicTextAssetVersion(1, 0, 0));

	USGDTATestInstancedDerived* derived = NewObject<USGDTATestInstancedDerived>(source);
	derived->Name = TEXT("Derived");
	derived->Value = 10.0f;
	derived->ExtraData = 99;
	source->SingleInstanced = derived;

	// Act
	FSGDynamicTextAssetJsonSerializer serializer;
	FString jsonString;
	bool bSerialized = serializer.SerializeProvider(source, jsonString);
	TestTrue(TEXT("Serialization should succeed"), bSerialized);

	// Verify JSON contains the class key with the derived type name
	TestTrue(TEXT("JSON should contain SG_INST_OBJ_CLASS"), jsonString.Contains(FSGDynamicTextAssetSerializerBase::INSTANCED_OBJECT_CLASS_KEY));
	TestTrue(TEXT("JSON should contain SGDTATestInstancedDerived"), jsonString.Contains(TEXT("SGDTATestInstancedDerived")));

	USGDTATestInstancedOwnerDTA* target = NewObject<USGDTATestInstancedOwnerDTA>();
	bool bMigrated = false;
	bool bDeserialized = serializer.DeserializeProvider(jsonString, target, bMigrated);
	TestTrue(TEXT("Deserialization should succeed"), bDeserialized);

	// Assert: verify the deserialized object is the derived type
	TestNotNull(TEXT("SingleInstanced should not be null"), target->SingleInstanced.Get());
	USGDTATestInstancedDerived* targetDerived = Cast<USGDTATestInstancedDerived>(target->SingleInstanced.Get());
	TestNotNull(TEXT("SingleInstanced should be USGDTATestInstancedDerived"), targetDerived);
	if (targetDerived)
	{
		TestEqual(TEXT("Name should match"), targetDerived->Name, TEXT("Derived"));
		TestEqual(TEXT("Value should match"), targetDerived->Value, 10.0f);
		TestEqual(TEXT("ExtraData should match"), targetDerived->ExtraData, 99);
	}

	return true;
}

/**
 * Test: Array of instanced objects with mixed types round-trips through JSON.
 * Populates InstancedArray with base, derived, and null entries, verifies all
 * round-trip correctly with correct types and property values.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FInstancedJsonRoundtrip_ArrayMixedTypes,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.Instanced.ArrayMixedTypes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FInstancedJsonRoundtrip_ArrayMixedTypes::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains);
	// Arrange
	USGDTATestInstancedOwnerDTA* source = NewObject<USGDTATestInstancedOwnerDTA>();
	source->SetVersion(FSGDynamicTextAssetVersion(1, 0, 0));

	// Entry 0: base type
	USGDTATestInstancedBase* baseObj = NewObject<USGDTATestInstancedBase>(source);
	baseObj->Name = TEXT("Base");
	baseObj->Value = 1.0f;

	// Entry 1: derived type
	USGDTATestInstancedDerived* derivedObj = NewObject<USGDTATestInstancedDerived>(source);
	derivedObj->Name = TEXT("Derived");
	derivedObj->Value = 2.0f;
	derivedObj->ExtraData = 77;

	// Entry 2: null
	source->InstancedArray.Add(baseObj);
	source->InstancedArray.Add(derivedObj);
	source->InstancedArray.Add(nullptr);

	// The other places: inside another instanced object, and in a struct
	SGDTANestedInstancedTestUtils::FillNestedPlaces(source);

	// A map with an empty slot, because an entry was deleted
	SGDTANestedInstancedTestUtils::FillMapWithEmptySlot(source);

	// Act
	FSGDynamicTextAssetJsonSerializer serializer;
	FString jsonString;
	bool bSerialized = serializer.SerializeProvider(source, jsonString);
	TestTrue(TEXT("Serialization should succeed"), bSerialized);

	USGDTATestInstancedOwnerDTA* target = NewObject<USGDTATestInstancedOwnerDTA>();
	bool bMigrated = false;
	bool bDeserialized = serializer.DeserializeProvider(jsonString, target, bMigrated);
	TestTrue(TEXT("Deserialization should succeed"), bDeserialized);

	// Assert
	TestEqual(TEXT("Array should have 3 elements"), target->InstancedArray.Num(), 3);
	if (target->InstancedArray.Num() == 3)
	{
		// Element 0: base
		TestNotNull(TEXT("Element 0 should not be null"), target->InstancedArray[0].Get());
		if (target->InstancedArray[0])
		{
			TestEqual(TEXT("Element 0 Name should match"), target->InstancedArray[0]->Name, TEXT("Base"));
			TestEqual(TEXT("Element 0 Value should match"), target->InstancedArray[0]->Value, 1.0f);
		}

		// Element 1: derived
		USGDTATestInstancedDerived* elem1 = Cast<USGDTATestInstancedDerived>(target->InstancedArray[1].Get());
		TestNotNull(TEXT("Element 1 should be USGDTATestInstancedDerived"), elem1);
		if (elem1)
		{
			TestEqual(TEXT("Element 1 Name should match"), elem1->Name, TEXT("Derived"));
			TestEqual(TEXT("Element 1 Value should match"), elem1->Value, 2.0f);
			TestEqual(TEXT("Element 1 ExtraData should match"), elem1->ExtraData, 77);
		}

		// Element 2: null
		TestNull(TEXT("Element 2 should be null"), target->InstancedArray[2].Get());
	}

	SGDTANestedInstancedTestUtils::CheckNestedPlaces(*this, TEXT("Current form"), target);
	SGDTANestedInstancedTestUtils::CheckMapWithEmptySlot(*this, target);

	// The source has objects of 5 classes, one of them only in a struct
	TSet<TObjectPtr<UClass>> classes;
	FSGDynamicTextAssetSerializerBase::CollectInstancedObjectClasses(source, classes);
	TestEqual(TEXT("All 5 classes of instanced objects should be found"), classes.Num(), 5);
	TestTrue(TEXT("The class of the object in a struct should be found"), classes.Contains(USGDTATestInstancedWithSoftRef::StaticClass()));

	// Text from an older version loads too
	const FString oldText = SGDTANestedInstancedTestUtils::ToOldForm(jsonString, { TEXT("\"*\"") });
	USGDTATestInstancedOwnerDTA* oldTarget = NewObject<USGDTATestInstancedOwnerDTA>();
	TestTrue(TEXT("Deserialization of the old form should succeed"), serializer.DeserializeProvider(oldText, oldTarget, bMigrated));
	SGDTANestedInstancedTestUtils::CheckNestedPlaces(*this, TEXT("Old form"), oldTarget);

	return true;
}

/**
 * Test: JSON output format contains the SG_INST_OBJ_CLASS key for instanced objects.
 * Verifies the serialized JSON string has the expected structure.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FInstancedJsonRoundtrip_OutputFormatContainsClassKey,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.JsonSerializer.Instanced.OutputFormatClassKey",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FInstancedJsonRoundtrip_OutputFormatContainsClassKey::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains);
	// Arrange
	USGDTATestInstancedOwnerDTA* source = NewObject<USGDTATestInstancedOwnerDTA>();
	source->SetVersion(FSGDynamicTextAssetVersion(1, 0, 0));

	USGDTATestInstancedBase* subObj = NewObject<USGDTATestInstancedBase>(source);
	subObj->Name = TEXT("FormatTest");
	subObj->Value = 5.0f;
	source->SingleInstanced = subObj;

	USGDTATestInstancedNested* nestedObj = SGDTANestedInstancedTestUtils::MakeNestedObject(source);
	source->InstancedArray.Add(nestedObj);

	// Act
	FSGDynamicTextAssetJsonSerializer serializer;
	FString jsonString;
	bool bSerialized = serializer.SerializeProvider(source, jsonString);
	TestTrue(TEXT("Serialization should succeed"), bSerialized);

	// Assert: verify the class key is present in the raw JSON
	TestTrue(TEXT("JSON should contain SG_INST_OBJ_CLASS key"),
		jsonString.Contains(FSGDynamicTextAssetSerializerBase::INSTANCED_OBJECT_CLASS_KEY));
	TestTrue(TEXT("JSON should contain SGDTATestInstancedBase class name"),
		jsonString.Contains(TEXT("SGDTATestInstancedBase")));

	// Assert: nested objects are in the same form, not in the form of the engine
	const bool bNoEngineKey = TestFalse(TEXT("JSON should not contain the class key of the engine"),
		jsonString.Contains(TEXT("_ClassName"), ESearchCase::CaseSensitive));
	const bool bNoObjectPath = TestFalse(TEXT("JSON should not contain the path of an instanced object"),
		jsonString.Contains(TEXT("/Engine/Transient"), ESearchCase::CaseSensitive));
	if (!bNoEngineKey)
	{
		// Do not load this text. A serializer that writes the engine's form could crash while it reads it.
		return false;
	}
	if (!bNoObjectPath)
	{
		return false;
	}

	// Make two nested objects unreadable: one without its class, and one that is only the path of the original object
	TSharedPtr<FJsonObject> rootObject;
	TSharedRef<TJsonReader<>> reader = TJsonReaderFactory<>::Create(jsonString);
	if (!TestTrue(TEXT("JSON should parse"), FJsonSerializer::Deserialize(reader, rootObject)))
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>> entries =
		rootObject->GetObjectField(ISGDynamicTextAssetSerializer::KEY_DATA)->GetArrayField(TEXT("InstancedArray"));
	if (!TestEqual(TEXT("InstancedArray in the JSON should have 1 entry"), entries.Num(), 1))
	{
		return false;
	}

	const TSharedPtr<FJsonObject> nestedJson = entries[0]->AsObject();
	const TArray<TSharedPtr<FJsonValue>> nestedArrayJson = nestedJson->GetArrayField(TEXT("NestedArray"));
	if (!TestEqual(TEXT("NestedArray in the JSON should have 2 entries"), nestedArrayJson.Num(), 2))
	{
		return false;
	}
	TestEqual(TEXT("An empty entry should be the text None"), nestedArrayJson[1]->AsString(), FString(TEXT("None")));
	nestedArrayJson[0]->AsObject()->RemoveField(FSGDynamicTextAssetSerializerBase::INSTANCED_OBJECT_CLASS_KEY);

	const UObject* originalInMap = nestedObj->NestedMap.FindRef(TEXT("Fire")).Get();
	const FString originalPath = FString::Printf(TEXT("%s'%s'"), *originalInMap->GetClass()->GetPathName(), *originalInMap->GetPathName());
	nestedJson->GetObjectField(TEXT("NestedMap"))->SetStringField(TEXT("Fire"), originalPath);

	FString brokenJsonString;
	TSharedRef<TJsonWriter<>> writer = TJsonWriterFactory<>::Create(&brokenJsonString);
	TestTrue(TEXT("Changed JSON should be written"), FJsonSerializer::Serialize(rootObject.ToSharedRef(), writer));

	// Each unreadable object leaves an empty entry and a message
	AddExpectedMessagePlain(TEXT("Missing 'SG_INST_OBJ_CLASS' field in instanced object JSON for property 'NestedArray"),
		EAutomationExpectedMessageFlags::Contains);
	AddExpectedMessagePlain(TEXT("has only the path"), EAutomationExpectedMessageFlags::Contains);

	USGDTATestInstancedOwnerDTA* target = NewObject<USGDTATestInstancedOwnerDTA>();
	bool bMigrated = false;
	TestTrue(TEXT("Deserialization should succeed"), serializer.DeserializeProvider(brokenJsonString, target, bMigrated));
	if (!TestEqual(TEXT("InstancedArray should have 1 element"), target->InstancedArray.Num(), 1))
	{
		return false;
	}

	const USGDTATestInstancedNested* loadedNested = SGDTANestedInstancedTestUtils::CheckObject<USGDTATestInstancedNested>(*this,
		TEXT("Nested object"), target->InstancedArray[0].Get(), target, TEXT("Holder"), 10.0f);
	if (!loadedNested)
	{
		return false;
	}

	if (TestEqual(TEXT("NestedArray should still have 2 elements"), loadedNested->NestedArray.Num(), 2))
	{
		TestNull(TEXT("Object without a class should be an empty entry"), loadedNested->NestedArray[0].Get());
		TestNull(TEXT("Empty entry should stay empty"), loadedNested->NestedArray[1].Get());
	}

	const TObjectPtr<USGDTATestInstancedBase>* loadedInMap = loadedNested->NestedMap.Find(TEXT("Fire"));
	if (TestNotNull(TEXT("NestedMap should still have the key Fire"), loadedInMap))
	{
		TestNull(TEXT("Object that is only a path should be an empty entry"), loadedInMap->Get());
	}

	// All other values are there
	SGDTANestedInstancedTestUtils::CheckSetStructAndDefaultInstanced(*this, TEXT("Unreadable objects"), loadedNested);

	return true;
}
