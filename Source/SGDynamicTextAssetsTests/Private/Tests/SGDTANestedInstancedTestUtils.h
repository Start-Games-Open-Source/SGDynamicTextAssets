// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#include "Misc/AutomationTest.h"
#include "Serialization/SGDTASerializerBase.h"
#include "Tests/SGDTAInstancedTestTypes.h"

/**
 * Data and checks that the JSON, XML and YAML tests share for instanced objects in nested places:
 * in an array, a set or a map inside another instanced object, and in a struct.
 * Also for a map directly on the DTA that has an empty slot, because someone deleted an entry.
 */
namespace SGDTANestedInstancedTestUtils
{
	/** Creates one instanced object that belongs to Owner. */
	template <typename ObjectType>
	ObjectType* MakeObject(UObject* Owner, const FString& Name, float Value)
	{
		ObjectType* object = NewObject<ObjectType>(Owner);
		object->Name = Name;
		object->Value = Value;
		return object;
	}

	/** Creates an object with an instanced object in each of its nested places. The object in the map has one more in its own array. */
	inline USGDTATestInstancedNested* MakeNestedObject(UObject* Owner)
	{
		USGDTATestInstancedNested* nested = MakeObject<USGDTATestInstancedNested>(Owner, TEXT("Holder"), 10.0f);

		USGDTATestInstancedDerived* inArray = MakeObject<USGDTATestInstancedDerived>(nested, TEXT("InArray"), 11.0f);
		inArray->ExtraData = 111;
		nested->NestedArray.Add(inArray);
		nested->NestedArray.Add(nullptr);

		nested->NestedSet.Add(MakeObject<USGDTATestInstancedBase>(nested, TEXT("InSet"), 12.0f));

		USGDTATestInstancedNested* inMap = MakeObject<USGDTATestInstancedNested>(nested, TEXT("InMap"), 13.0f);
		inMap->NestedArray.Add(MakeObject<USGDTATestInstancedBase>(inMap, TEXT("Deep"), 14.0f));
		nested->NestedMap.Add(TEXT("Fire"), inMap);

		nested->NestedStruct.StructInstanced = MakeObject<USGDTATestInstancedBase>(nested, TEXT("InStruct"), 15.0f);
		nested->DefaultInstancedArray.Add(MakeObject<USGDTATestInstancedByDefault>(nested, TEXT("ByDefault"), 16.0f));
		return nested;
	}

	/**
	 * Fills the single object of the DTA with a nested object, and its array of structs with one struct.
	 * The class of the object in this struct is used nowhere else, so a search that skips structs does not find it.
	 */
	inline void FillNestedPlaces(USGDTATestInstancedOwnerDTA* Dta)
	{
		Dta->SingleInstanced = MakeNestedObject(Dta);

		FTestInstancedObjectHolder& holder = Dta->HolderArray.AddDefaulted_GetRef();
		holder.StructInstanced = MakeObject<USGDTATestInstancedWithSoftRef>(Dta, TEXT("InHolder"), 17.0f);
	}

	/**
	 * Checks that an object is there, has exactly this class and these values, and belongs to Owner.
	 * Returns null if the object is missing or has another class. Its values must not be read then.
	 */
	template <typename ObjectType>
	const ObjectType* CheckObject(FAutomationTestBase& Test, const FString& What, const UObject* Object,
		const UObject* Owner, const FString& Name, float Value)
	{
		if (!Test.TestNotNull(*(What + TEXT(" should not be null")), Object))
		{
			return nullptr;
		}

		if (!Test.TestEqual(*(What + TEXT(" class should match")), Object->GetClass()->GetPathName(), ObjectType::StaticClass()->GetPathName()))
		{
			return nullptr;
		}

		const ObjectType* typedObject = Cast<ObjectType>(Object);
		Test.TestTrue(*(What + TEXT(" should belong to the loaded object that holds it")), Object->GetOuter() == Owner);
		Test.TestEqual(*(What + TEXT(" Name should match")), typedObject->Name, Name);
		Test.TestEqual(*(What + TEXT(" Value should match")), typedObject->Value, Value);
		return typedObject;
	}

	/** Checks the objects of MakeNestedObject that are in the set, in the struct and in the array without the keyword Instanced. */
	inline void CheckSetStructAndDefaultInstanced(FAutomationTestBase& Test, const FString& CaseName, const USGDTATestInstancedNested* Nested)
	{
		if (Test.TestEqual(*(CaseName + TEXT(": NestedSet should have 1 element")), Nested->NestedSet.Num(), 1))
		{
			CheckObject<USGDTATestInstancedBase>(Test, CaseName + TEXT(": Object in NestedSet"),
				Nested->NestedSet.Array()[0].Get(), Nested, TEXT("InSet"), 12.0f);
		}

		CheckObject<USGDTATestInstancedBase>(Test, CaseName + TEXT(": Object in NestedStruct"),
			Nested->NestedStruct.StructInstanced.Get(), Nested, TEXT("InStruct"), 15.0f);

		if (Test.TestEqual(*(CaseName + TEXT(": DefaultInstancedArray should have 1 element")), Nested->DefaultInstancedArray.Num(), 1))
		{
			CheckObject<USGDTATestInstancedByDefault>(Test, CaseName + TEXT(": Object in DefaultInstancedArray"),
				Nested->DefaultInstancedArray[0].Get(), Nested, TEXT("ByDefault"), 16.0f);
		}
	}

	/** Checks the array and the map of MakeNestedObject, and the array inside the object in the map. */
	inline void CheckArrayAndMap(FAutomationTestBase& Test, const FString& CaseName, const USGDTATestInstancedNested* Nested)
	{
		if (Test.TestEqual(*(CaseName + TEXT(": NestedArray should have 2 elements")), Nested->NestedArray.Num(), 2))
		{
			const USGDTATestInstancedDerived* inArray = CheckObject<USGDTATestInstancedDerived>(Test,
				CaseName + TEXT(": Object in NestedArray"), Nested->NestedArray[0].Get(), Nested, TEXT("InArray"), 11.0f);
			if (inArray)
			{
				Test.TestEqual(*(CaseName + TEXT(": Object in NestedArray ExtraData should match")), inArray->ExtraData, 111);
			}
			Test.TestNull(*(CaseName + TEXT(": Empty entry of NestedArray should be null")), Nested->NestedArray[1].Get());
		}

		const TObjectPtr<USGDTATestInstancedBase>* fire = Nested->NestedMap.Find(TEXT("Fire"));
		if (!Test.TestNotNull(*(CaseName + TEXT(": NestedMap should have the key Fire")), fire))
		{
			return;
		}

		const USGDTATestInstancedNested* inMap = CheckObject<USGDTATestInstancedNested>(Test,
			CaseName + TEXT(": Object in NestedMap"), fire->Get(), Nested, TEXT("InMap"), 13.0f);
		if (!inMap)
		{
			return;
		}

		if (Test.TestEqual(*(CaseName + TEXT(": Array of the object in NestedMap should have 1 element")), inMap->NestedArray.Num(), 1))
		{
			CheckObject<USGDTATestInstancedBase>(Test, CaseName + TEXT(": Object in the array of the object in NestedMap"),
				inMap->NestedArray[0].Get(), inMap, TEXT("Deep"), 14.0f);
		}
	}

	/** Checks that a loaded DTA has everything that FillNestedPlaces put into the saved DTA. */
	inline void CheckNestedPlaces(FAutomationTestBase& Test, const FString& CaseName, const USGDTATestInstancedOwnerDTA* Loaded)
	{
		const USGDTATestInstancedNested* nested = CheckObject<USGDTATestInstancedNested>(Test,
			CaseName + TEXT(": SingleInstanced"), Loaded->SingleInstanced.Get(), Loaded, TEXT("Holder"), 10.0f);
		if (nested)
		{
			CheckArrayAndMap(Test, CaseName, nested);
			CheckSetStructAndDefaultInstanced(Test, CaseName, nested);
		}

		if (Test.TestEqual(*(CaseName + TEXT(": HolderArray should have 1 element")), Loaded->HolderArray.Num(), 1))
		{
			CheckObject<USGDTATestInstancedWithSoftRef>(Test, CaseName + TEXT(": Object in the struct of HolderArray"),
				Loaded->HolderArray[0].StructInstanced.Get(), Loaded, TEXT("InHolder"), 17.0f);
		}
	}

	/**
	 * Fills the map of the DTA with three objects and removes the first one.
	 * The map keeps an empty slot at its start, so its last entry has an index that is not lower than the number of entries.
	 */
	inline void FillMapWithEmptySlot(USGDTATestInstancedOwnerDTA* Dta)
	{
		Dta->InstancedMap.Add(TEXT("Fire"), MakeObject<USGDTATestInstancedBase>(Dta, TEXT("FireObject"), 20.0f));
		Dta->InstancedMap.Add(TEXT("Ice"), MakeObject<USGDTATestInstancedBase>(Dta, TEXT("IceObject"), 21.0f));

		USGDTATestInstancedDerived* wind = MakeObject<USGDTATestInstancedDerived>(Dta, TEXT("WindObject"), 22.0f);
		wind->ExtraData = 222;
		Dta->InstancedMap.Add(TEXT("Wind"), wind);

		Dta->InstancedMap.Remove(TEXT("Fire"));
	}

	/** Checks that the map of a loaded DTA has exactly the two entries that FillMapWithEmptySlot left in the saved DTA. */
	inline void CheckMapWithEmptySlot(FAutomationTestBase& Test, const USGDTATestInstancedOwnerDTA* Loaded)
	{
		Test.TestEqual(TEXT("InstancedMap should have 2 entries"), Loaded->InstancedMap.Num(), 2);

		const TObjectPtr<USGDTATestInstancedBase>* ice = Loaded->InstancedMap.Find(TEXT("Ice"));
		if (Test.TestNotNull(TEXT("InstancedMap should have the key Ice"), ice))
		{
			CheckObject<USGDTATestInstancedBase>(Test, TEXT("Object Ice in InstancedMap"), ice->Get(), Loaded, TEXT("IceObject"), 21.0f);
		}

		const TObjectPtr<USGDTATestInstancedBase>* wind = Loaded->InstancedMap.Find(TEXT("Wind"));
		if (Test.TestNotNull(TEXT("InstancedMap should have the key Wind"), wind))
		{
			const USGDTATestInstancedDerived* windObject = CheckObject<USGDTATestInstancedDerived>(Test,
				TEXT("Object Wind in InstancedMap"), wind->Get(), Loaded, TEXT("WindObject"), 22.0f);
			if (windObject)
			{
				Test.TestEqual(TEXT("Object Wind in InstancedMap ExtraData should match"), windObject->ExtraData, 222);
			}
		}
	}

	/**
	 * Changes saved text to the form that older versions wrote for nested objects: the class key _ClassName, and property
	 * names with a lower-case first letter.
	 * NamePatterns says where a property name stands in the format, with * for the name. Example for XML: <*> and </*>.
	 */
	inline FString ToOldForm(const FString& Text, const TArray<FString>& NamePatterns)
	{
		const TArray<FString> names = {
			TEXT("Name"), TEXT("Value"), TEXT("ExtraData"), TEXT("SoftRef"),
			TEXT("NestedArray"), TEXT("NestedSet"), TEXT("NestedMap"), TEXT("NestedStruct"), TEXT("DefaultInstancedArray")
		};

		FString oldText = Text;
		for (const FString& name : names)
		{
			const FString oldName = name.Left(1).ToLower() + name.RightChop(1);
			for (const FString& pattern : NamePatterns)
			{
				const FString from = pattern.Replace(TEXT("*"), *name);
				const FString to = pattern.Replace(TEXT("*"), *oldName);
				oldText = oldText.Replace(*from, *to, ESearchCase::CaseSensitive);
			}
		}

		// The class key comes last, because the YAML pattern for Name also matches the end of _ClassName
		return oldText.Replace(*FSGDynamicTextAssetSerializerBase::INSTANCED_OBJECT_CLASS_KEY, TEXT("_ClassName"), ESearchCase::CaseSensitive);
	}
}
