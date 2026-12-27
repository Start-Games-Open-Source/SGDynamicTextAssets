// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Core/ISGDynamicTextAssetProvider.h"
#include "Core/SGDTASerializerFormat.h"
#include "Core/SGDynamicTextAsset.h"
#include "Core/SGDynamicTextAssetBundleData.h"
#include "Dom/JsonObject.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Serialization/AssetBundleExtenders/SGDTADefaultAssetBundleExtender.h"
#include "Serialization/AssetBundleExtenders/SGDTAPerPropertyAssetBundleExtender.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/SGDTAJsonSerializer.h"
#include "Serialization/SGDTASerializer.h"
#include "Serialization/SGDTASerializerBase.h"
#include "Statics/SGDTAConstants.h"
#include "Tests/SGDTABundleTestTypes.h"

namespace SGDTAPerPropertyExtenderTestHelpers
{
	USGDTAPerPropertyAssetBundleExtender* CreateExtender()
	{
		return NewObject<USGDTAPerPropertyAssetBundleExtender>();
	}

	USGDTADefaultAssetBundleExtender* CreateDefaultExtender()
	{
		return NewObject<USGDTADefaultAssetBundleExtender>();
	}

	FSGDTASerializerFormat JsonFormat()
	{
		return FSGDTASerializerFormat::FromTypeId(SGDynamicTextAssetConstants::JSON_SERIALIZER_TYPE_ID);
	}

	FSGDTASerializerFormat XmlFormat()
	{
		return FSGDTASerializerFormat::FromTypeId(SGDynamicTextAssetConstants::XML_SERIALIZER_TYPE_ID);
	}

	FSGDTASerializerFormat YamlFormat()
	{
		return FSGDTASerializerFormat::FromTypeId(SGDynamicTextAssetConstants::YAML_SERIALIZER_TYPE_ID);
	}

	FSGDynamicTextAssetBundleData MakeFlatBundleData()
	{
		FSGDynamicTextAssetBundleData data;

		FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
		bundle.BundleName = FName(TEXT("Visual"));
		bundle.Entries.Emplace(
			FSoftObjectPath(TEXT("/Game/Textures/T_Icon.T_Icon")),
			FName(TEXT("VisualRef")));

		return data;
	}

	FSGDynamicTextAssetBundleData MakeNestedBundleData()
	{
		FSGDynamicTextAssetBundleData data;

		// Root-level property (unqualified)
		{
			FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
			bundle.BundleName = FName(TEXT("Visual"));
			bundle.Entries.Emplace(
				FSoftObjectPath(TEXT("/Game/Textures/T_Icon.T_Icon")),
				FName(TEXT("VisualRef")));
		}

		// Instanced object property (class-qualified, UClass FName omits the U prefix)
		{
			FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
			bundle.BundleName = FName(TEXT("InstancedBundle"));
			bundle.Entries.Emplace(
				FSoftObjectPath(TEXT("/Game/Meshes/SM_Test.SM_Test")),
				FName(TEXT("SGDTABundleTestInstancedObject.InstancedSoftRef")));
		}

		// Struct property (class-qualified)
		{
			FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
			bundle.BundleName = FName(TEXT("StructBundle"));
			bundle.Entries.Emplace(
				FSoftObjectPath(TEXT("/Game/Materials/M_Test.M_Test")),
				FName(TEXT("SGDTABundleTestStruct.StructSoftRef")));
		}

		return data;
	}

	FSGDynamicTextAssetBundleData MakeMultiEntryBundleData()
	{
		FSGDynamicTextAssetBundleData data;

		// Visual bundle with 3 entries
		{
			FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
			bundle.BundleName = FName(TEXT("Visual"));
			bundle.Entries.Emplace(
				FSoftObjectPath(TEXT("/Game/Textures/T_Icon.T_Icon")),
				FName(TEXT("IconTexture")));
			bundle.Entries.Emplace(
				FSoftObjectPath(TEXT("/Game/Materials/M_Default.M_Default")),
				FName(TEXT("DefaultMaterial")));
			bundle.Entries.Emplace(
				FSoftObjectPath(TEXT("/Game/Meshes/SM_Sword.SM_Sword")),
				FName(TEXT("MeshRef")));
		}

		// Audio bundle with 3 entries
		{
			FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
			bundle.BundleName = FName(TEXT("Audio"));
			bundle.Entries.Emplace(
				FSoftObjectPath(TEXT("/Game/Sounds/S_Hit.S_Hit")),
				FName(TEXT("HitSound")));
			bundle.Entries.Emplace(
				FSoftObjectPath(TEXT("/Game/Sounds/S_Ambient.S_Ambient")),
				FName(TEXT("AmbientSound")));
			bundle.Entries.Emplace(
				FSoftObjectPath(TEXT("/Game/Sounds/S_Pickup.S_Pickup")),
				FName(TEXT("PickupSound")));
		}

		return data;
	}

	FString GetJsonContentWithData()
	{
		return TEXT(
			"{\n"
			"  \"sgdtFormatVersion\": \"2.0.0\",\n"
			"  \"data\": {\n"
			"    \"VisualRef\": \"/Game/Textures/T_Icon.T_Icon\",\n"
			"    \"Damage\": 50\n"
			"  }\n"
			"}"
		);
	}

	FString GetJsonContentWithNestedData()
	{
		return TEXT(
			"{\n"
			"  \"sgdtFormatVersion\": \"2.0.0\",\n"
			"  \"data\": {\n"
			"    \"VisualRef\": \"/Game/Textures/T_Icon.T_Icon\",\n"
			"    \"InstancedObj\": {\n"
			"      \"SG_INST_OBJ_CLASS\": \"/Script/SGDynamicTextAssetsTests.SGDTABundleTestInstancedObject\",\n"
			"      \"InstancedSoftRef\": \"/Game/Meshes/SM_Test.SM_Test\"\n"
			"    },\n"
			"    \"StructWithBundle\": {\n"
			"      \"SG_STRUCT_TYPE\": \"SGDTABundleTestStruct\",\n"
			"      \"StructSoftRef\": \"/Game/Materials/M_Test.M_Test\",\n"
			"      \"PlainInt\": 42\n"
			"    }\n"
			"  }\n"
			"}"
		);
	}

	FString GetJsonContentWithMultiEntryData()
	{
		return TEXT(
			"{\n"
			"  \"sgdtFormatVersion\": \"2.0.0\",\n"
			"  \"data\": {\n"
			"    \"IconTexture\": \"/Game/Textures/T_Icon.T_Icon\",\n"
			"    \"DefaultMaterial\": \"/Game/Materials/M_Default.M_Default\",\n"
			"    \"MeshRef\": \"/Game/Meshes/SM_Sword.SM_Sword\",\n"
			"    \"HitSound\": \"/Game/Sounds/S_Hit.S_Hit\",\n"
			"    \"AmbientSound\": \"/Game/Sounds/S_Ambient.S_Ambient\",\n"
			"    \"PickupSound\": \"/Game/Sounds/S_Pickup.S_Pickup\",\n"
			"    \"PlainFloat\": 1.0\n"
			"  }\n"
			"}"
		);
	}

	FString GetXmlContentWithData()
	{
		return TEXT(
			"<sgDynamicTextAsset>\n"
			"    <sgdtFormatVersion>2.0.0</sgdtFormatVersion>\n"
			"    <data>\n"
			"        <VisualRef>/Game/Textures/T_Icon.T_Icon</VisualRef>\n"
			"        <Damage>50</Damage>\n"
			"    </data>\n"
			"</sgDynamicTextAsset>"
		);
	}

	FString GetXmlContentWithNestedData()
	{
		return TEXT(
			"<sgDynamicTextAsset>\n"
			"    <sgdtFormatVersion>2.0.0</sgdtFormatVersion>\n"
			"    <data>\n"
			"        <VisualRef>/Game/Textures/T_Icon.T_Icon</VisualRef>\n"
			"        <InstancedObj>\n"
			"            <SG_INST_OBJ_CLASS>/Script/SGDynamicTextAssetsTests.SGDTABundleTestInstancedObject</SG_INST_OBJ_CLASS>\n"
			"            <InstancedSoftRef>/Game/Meshes/SM_Test.SM_Test</InstancedSoftRef>\n"
			"        </InstancedObj>\n"
			"        <StructWithBundle>\n"
			"            <SG_STRUCT_TYPE>SGDTABundleTestStruct</SG_STRUCT_TYPE>\n"
			"            <StructSoftRef>/Game/Materials/M_Test.M_Test</StructSoftRef>\n"
			"            <PlainInt>42</PlainInt>\n"
			"        </StructWithBundle>\n"
			"    </data>\n"
			"</sgDynamicTextAsset>"
		);
	}

	FString GetYamlContentWithData()
	{
		return TEXT(
			"sgdtFormatVersion: \"2.0.0\"\n"
			"data:\n"
			"  VisualRef: \"/Game/Textures/T_Icon.T_Icon\"\n"
			"  Damage: 50\n"
		);
	}

	FString GetYamlContentWithNestedData()
	{
		return TEXT(
			"sgdtFormatVersion: \"2.0.0\"\n"
			"data:\n"
			"  VisualRef: \"/Game/Textures/T_Icon.T_Icon\"\n"
			"  InstancedObj:\n"
			"    SG_INST_OBJ_CLASS: \"/Script/SGDynamicTextAssetsTests.SGDTABundleTestInstancedObject\"\n"
			"    InstancedSoftRef: \"/Game/Meshes/SM_Test.SM_Test\"\n"
			"  StructWithBundle:\n"
			"    SG_STRUCT_TYPE: \"SGDTABundleTestStruct\"\n"
			"    StructSoftRef: \"/Game/Materials/M_Test.M_Test\"\n"
			"    PlainInt: 42\n"
		);
	}

	/** Bundles of the container texts below: an array in two bundles, and a map and a set in one of them. */
	FSGDynamicTextAssetBundleData MakeContainerBundleData()
	{
		FSGDynamicTextAssetBundleData data;

		{
			FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
			bundle.BundleName = FName(TEXT("Audio"));
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Meshes/SM_Sword.SM_Sword")), FName(TEXT("ArrayRefs")));
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Meshes/SM_Axe.SM_Axe")), FName(TEXT("ArrayRefs")));
		}

		{
			FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
			bundle.BundleName = FName(TEXT("Visual"));
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Meshes/SM_Sword.SM_Sword")), FName(TEXT("ArrayRefs")));
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Meshes/SM_Axe.SM_Axe")), FName(TEXT("ArrayRefs")));
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Effects/FX_Fire.FX_Fire")), FName(TEXT("MapRefs")));
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Effects/FX_Ice.FX_Ice")), FName(TEXT("MapRefs")));
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Textures/T_Bow.T_Bow")), FName(TEXT("SetRefs")));
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Textures/T_Shield.T_Shield")), FName(TEXT("SetRefs")));
		}

		return data;
	}

	/** Bundles that the stored texts below must give. The Audio bundle has only an empty reference, so it is not here. */
	FSGDynamicTextAssetBundleData MakeStoredContainerBundleData()
	{
		FSGDynamicTextAssetBundleData data;

		FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
		bundle.BundleName = FName(TEXT("Visual"));
		bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Meshes/SM_Sword.SM_Sword")), FName(TEXT("ArrayRefs")));
		bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Meshes/SM_Axe.SM_Axe")), FName(TEXT("ArrayRefs")));
		bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Effects/FX_Fire.FX_Fire")), FName(TEXT("MapRefs")));
		bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Effects/FX_Ice.FX_Ice")), FName(TEXT("MapRefs")));

		return data;
	}

	FString GetJsonContentWithContainers()
	{
		return TEXT(
			"{\n"
			"  \"data\": {\n"
			"    \"ArrayRefs\": [ \"/Game/Meshes/SM_Sword.SM_Sword\", \"/Game/Meshes/SM_Axe.SM_Axe\" ],\n"
			"    \"MapRefs\": {\n"
			"      \"Fire\": \"/Game/Effects/FX_Fire.FX_Fire\",\n"
			"      \"Ice\": \"/Game/Effects/FX_Ice.FX_Ice\"\n"
			"    },\n"
			"    \"SetRefs\": [ \"/Game/Textures/T_Bow.T_Bow\", \"/Game/Textures/T_Shield.T_Shield\" ]\n"
			"  }\n"
			"}"
		);
	}

	/** The map keys are paths too, because the reader must take only the values. */
	FString GetStoredJsonContentWithContainers()
	{
		return TEXT(
			"{\n"
			"  \"data\": {\n"
			"    \"ArrayRefs\": {\n"
			"      \"value\": [\n"
			"        \"/Game/Meshes/SM_Sword.SM_Sword\",\n"
			"        \"None\",\n"
			"        \"/Script/Engine.Actor\",\n"
			"        \"/Game/Meshes/SM_Axe.SM_Axe\"\n"
			"      ],\n"
			"      \"assetBundles\": [ \"Visual\" ]\n"
			"    },\n"
			"    \"MapRefs\": {\n"
			"      \"value\": {\n"
			"        \"/Game/Keys/K_Fire.K_Fire\": \"/Game/Effects/FX_Fire.FX_Fire\",\n"
			"        \"/Game/Keys/K_Ice.K_Ice\": \"/Game/Effects/FX_Ice.FX_Ice\"\n"
			"      },\n"
			"      \"assetBundles\": [ \"Visual\" ]\n"
			"    },\n"
			"    \"SingleRef\": {\n"
			"      \"value\": \"None\",\n"
			"      \"assetBundles\": [ \"Audio\" ]\n"
			"    }\n"
			"  }\n"
			"}"
		);
	}

	FString GetStoredJsonContentWithEmptyRefs()
	{
		return TEXT(
			"{\n"
			"  \"data\": {\n"
			"    \"ArrayRefs\": {\n"
			"      \"value\": [ \"None\", \"\" ],\n"
			"      \"assetBundles\": [ \"Visual\" ]\n"
			"    },\n"
			"    \"SingleRef\": {\n"
			"      \"value\": \"None\",\n"
			"      \"assetBundles\": [ \"Audio\" ]\n"
			"    }\n"
			"  }\n"
			"}"
		);
	}

	FString GetXmlContentWithContainers()
	{
		return TEXT(
			"<sgDynamicTextAsset>\n"
			"    <data>\n"
			"        <ArrayRefs>\n"
			"            <Item>/Game/Meshes/SM_Sword.SM_Sword</Item>\n"
			"            <Item>/Game/Meshes/SM_Axe.SM_Axe</Item>\n"
			"        </ArrayRefs>\n"
			"        <MapRefs>\n"
			"            <Fire>/Game/Effects/FX_Fire.FX_Fire</Fire>\n"
			"            <Ice>/Game/Effects/FX_Ice.FX_Ice</Ice>\n"
			"        </MapRefs>\n"
			"        <SetRefs>\n"
			"            <Item>/Game/Textures/T_Bow.T_Bow</Item>\n"
			"            <Item>/Game/Textures/T_Shield.T_Shield</Item>\n"
			"        </SetRefs>\n"
			"    </data>\n"
			"</sgDynamicTextAsset>"
		);
	}

	/** The map keys are plain names, because a path is not a valid XML tag. */
	FString GetStoredXmlContentWithContainers()
	{
		return TEXT(
			"<sgDynamicTextAsset>\n"
			"    <data>\n"
			"        <ArrayRefs>\n"
			"            <value>\n"
			"                <Item>/Game/Meshes/SM_Sword.SM_Sword</Item>\n"
			"                <Item>None</Item>\n"
			"                <Item>/Script/Engine.Actor</Item>\n"
			"                <Item>/Game/Meshes/SM_Axe.SM_Axe</Item>\n"
			"            </value>\n"
			"            <assetBundles>\n"
			"                <Item>Visual</Item>\n"
			"            </assetBundles>\n"
			"        </ArrayRefs>\n"
			"        <MapRefs>\n"
			"            <value>\n"
			"                <Fire>/Game/Effects/FX_Fire.FX_Fire</Fire>\n"
			"                <Ice>/Game/Effects/FX_Ice.FX_Ice</Ice>\n"
			"            </value>\n"
			"            <assetBundles>\n"
			"                <Item>Visual</Item>\n"
			"            </assetBundles>\n"
			"        </MapRefs>\n"
			"        <SingleRef>\n"
			"            <value>None</value>\n"
			"            <assetBundles>\n"
			"                <Item>Audio</Item>\n"
			"            </assetBundles>\n"
			"        </SingleRef>\n"
			"    </data>\n"
			"</sgDynamicTextAsset>"
		);
	}

	/** The YAML library sorts the keys of a mapping, so all keys are in alphabetical order. */
	FString GetYamlContentWithContainers()
	{
		return TEXT(
			"data:\n"
			"  ArrayRefs:\n"
			"    - \"/Game/Meshes/SM_Sword.SM_Sword\"\n"
			"    - \"/Game/Meshes/SM_Axe.SM_Axe\"\n"
			"  MapRefs:\n"
			"    Fire: \"/Game/Effects/FX_Fire.FX_Fire\"\n"
			"    Ice: \"/Game/Effects/FX_Ice.FX_Ice\"\n"
			"  SetRefs:\n"
			"    - \"/Game/Textures/T_Bow.T_Bow\"\n"
			"    - \"/Game/Textures/T_Shield.T_Shield\"\n"
		);
	}

	/** The map keys are paths too, because the reader must take only the values. */
	FString GetStoredYamlContentWithContainers()
	{
		return TEXT(
			"data:\n"
			"  ArrayRefs:\n"
			"    assetBundles:\n"
			"      - Visual\n"
			"    value:\n"
			"      - \"/Game/Meshes/SM_Sword.SM_Sword\"\n"
			"      - None\n"
			"      - \"/Script/Engine.Actor\"\n"
			"      - \"/Game/Meshes/SM_Axe.SM_Axe\"\n"
			"  MapRefs:\n"
			"    assetBundles:\n"
			"      - Visual\n"
			"    value:\n"
			"      \"/Game/Keys/K_Fire.K_Fire\": \"/Game/Effects/FX_Fire.FX_Fire\"\n"
			"      \"/Game/Keys/K_Ice.K_Ice\": \"/Game/Effects/FX_Ice.FX_Ice\"\n"
			"  SingleRef:\n"
			"    assetBundles:\n"
			"      - Audio\n"
			"    value: None\n"
		);
	}

	void VerifyBundleDataMatches(FAutomationTestBase* Test,
		const FSGDynamicTextAssetBundleData& Expected,
		const FSGDynamicTextAssetBundleData& Actual,
		const TCHAR* Context)
	{
		Test->TestEqual(
			FString::Printf(TEXT("[%s] Bundle count should match"), Context),
			Actual.Bundles.Num(), Expected.Bundles.Num());

		for (const FSGDynamicTextAssetBundle& expectedBundle : Expected.Bundles)
		{
			const FSGDynamicTextAssetBundle* actualBundle = Actual.FindBundle(expectedBundle.BundleName);
			Test->TestNotNull(
				FString::Printf(TEXT("[%s] Bundle '%s' should exist"),
					Context, *expectedBundle.BundleName.ToString()),
				actualBundle);

			if (!actualBundle)
			{
				continue;
			}

			Test->TestEqual(
				FString::Printf(TEXT("[%s] Bundle '%s' entry count should match"),
					Context, *expectedBundle.BundleName.ToString()),
				actualBundle->Entries.Num(), expectedBundle.Entries.Num());

			for (int32 i = 0; i < expectedBundle.Entries.Num() && i < actualBundle->Entries.Num(); ++i)
			{
				Test->TestEqual(
					FString::Printf(TEXT("[%s] Bundle '%s' entry %d path"),
						Context, *expectedBundle.BundleName.ToString(), i),
					actualBundle->Entries[i].AssetPath.ToString(),
					expectedBundle.Entries[i].AssetPath.ToString());

				Test->TestEqual(
					FString::Printf(TEXT("[%s] Bundle '%s' entry %d property"),
						Context, *expectedBundle.BundleName.ToString(), i),
					actualBundle->Entries[i].PropertyName,
					expectedBundle.Entries[i].PropertyName);
			}
		}
	}

	/**
	 * Checks the paths of arrays, sets and maps in one format.
	 *
	 * @param Test The running test
	 * @param Extender The extender to check
	 * @param Format The format of both texts
	 * @param PlainContent Text without bundles, which goes through the writer and the reader
	 * @param StoredContent Text that already has wrapped containers, which goes only through the reader
	 * @param FormatName Name of the format for the messages
	 */
	void CheckContainerBundles(FAutomationTestBase* Test,
		const USGDTAPerPropertyAssetBundleExtender* Extender,
		const FSGDTASerializerFormat& Format,
		const FString& PlainContent,
		const FString& StoredContent,
		const TCHAR* FormatName)
	{
		const FSGDynamicTextAssetBundleData original = MakeContainerBundleData();
		FString content = PlainContent;
		Extender->NotifyPostSerialize(original, content, Format);

		FSGDynamicTextAssetBundleData roundTripped;
		Extender->NotifyPreDeserialize(content, roundTripped, Format);
		VerifyBundleDataMatches(Test, original, roundTripped,
			*FString::Printf(TEXT("%s Container RoundTrip"), FormatName));

		content = StoredContent;
		FSGDynamicTextAssetBundleData stored;
		Extender->NotifyPreDeserialize(content, stored, Format);
		VerifyBundleDataMatches(Test, MakeStoredContainerBundleData(), stored,
			*FString::Printf(TEXT("%s Stored Containers"), FormatName));
	}

	/** The TypeId of USGDynamicTextAsset as text. It is empty when the registry does not know the class. */
	FString GetTypeIdText()
	{
		const USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
		if (!registry)
		{
			return FString();
		}

		const FSGDynamicTextAssetTypeId typeId = registry->GetTypeIdForClass(USGDynamicTextAsset::StaticClass());
		return typeId.IsValid() ? typeId.ToString() : FString();
	}

	/** Puts a TypeId or a class name into a text that has {Type} in its place. */
	FString WithType(const TCHAR* Text, const FString& TypeText)
	{
		return FString(Text).Replace(TEXT("{Type}"), *TypeText);
	}

	/** Bundles of the typed flat texts below: an array in two bundles, a map and a single reference. */
	FSGDynamicTextAssetBundleData MakeTypedFlatBundleData(const FString& ClassName)
	{
		const FName arrayName(*(ClassName + TEXT(".ArrayRefs")));
		const FName mapName(*(ClassName + TEXT(".MapRefs")));
		const FName singleName(*(ClassName + TEXT(".VisualRef")));

		FSGDynamicTextAssetBundleData data;
		{
			FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
			bundle.BundleName = FName(TEXT("Audio"));
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Meshes/SM_Sword.SM_Sword")), arrayName);
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Meshes/SM_Axe.SM_Axe")), arrayName);
		}
		{
			FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
			bundle.BundleName = FName(TEXT("Visual"));
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Meshes/SM_Sword.SM_Sword")), arrayName);
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Meshes/SM_Axe.SM_Axe")), arrayName);
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Effects/FX_Fire.FX_Fire")), mapName);
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Textures/T_Icon.T_Icon")), singleName);
		}
		return data;
	}

	/**
	 * Bundles of the typed nested texts below. The entries of the struct come first, and the DTA has only one entry.
	 * So a guess by the names of the properties would take the struct for the class of the DTA.
	 */
	FSGDynamicTextAssetBundleData MakeTypedNestedBundleData()
	{
		FSGDynamicTextAssetBundleData data;
		{
			const FName structName(TEXT("SGDTABundleTestStruct.StructSoftRef"));
			FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
			bundle.BundleName = FName(TEXT("StructBundle"));
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Materials/M_InMap.M_InMap")), structName);
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Materials/M_Single.M_Single")), structName);
		}
		{
			const FName objectName(TEXT("SGDTABundleTestInstancedObject.InstancedSoftRef"));
			FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
			bundle.BundleName = FName(TEXT("InstancedBundle"));
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Meshes/SM_InArray.SM_InArray")), objectName);
			bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Meshes/SM_InStruct.SM_InStruct")), objectName);
		}
		{
			FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
			bundle.BundleName = FName(TEXT("Visual"));
			bundle.Entries.Emplace(
				FSoftObjectPath(TEXT("/Game/Textures/T_Icon.T_Icon")), FName(TEXT("SGDynamicTextAsset.VisualRef")));
		}
		return data;
	}

	/** The number of properties that the typed texts must have in wrapped form after the writer. */
	static constexpr int32 TYPED_FLAT_WRAP_COUNT = 3;
	static constexpr int32 TYPED_NESTED_WRAP_COUNT = 5;

	/** StructSoftRef at the top level has no bundle, but the same name as the tagged property of the struct. */
	static const TCHAR* TYPED_NESTED_JSON = TEXT(
		"{\n"
		"  \"sgFileInformation\": { \"type\": \"{Type}\" },\n"
		"  \"data\": {\n"
		"    \"ObjectArray\": [\n"
		"      {\n"
		"        \"SG_INST_OBJ_CLASS\": \"/Script/SGDynamicTextAssetsTests.SGDTABundleTestInstancedObject\",\n"
		"        \"InstancedSoftRef\": \"/Game/Meshes/SM_InArray.SM_InArray\"\n"
		"      }\n"
		"    ],\n"
		"    \"StructMap\": {\n"
		"      \"First\": {\n"
		"        \"InnerObject\": {\n"
		"          \"SG_INST_OBJ_CLASS\": \"/Script/SGDynamicTextAssetsTests.SGDTABundleTestInstancedObject\",\n"
		"          \"InstancedSoftRef\": \"/Game/Meshes/SM_InStruct.SM_InStruct\"\n"
		"        },\n"
		"        \"SG_STRUCT_TYPE\": \"SGDTABundleTestStruct\",\n"
		"        \"StructSoftRef\": \"/Game/Materials/M_InMap.M_InMap\"\n"
		"      }\n"
		"    },\n"
		"    \"StructSoftRef\": \"/Game/Materials/M_Untagged.M_Untagged\",\n"
		"    \"StructWithBundle\": {\n"
		"      \"SG_STRUCT_TYPE\": \"SGDTABundleTestStruct\",\n"
		"      \"StructInt\": 42,\n"
		"      \"StructSoftRef\": \"/Game/Materials/M_Single.M_Single\"\n"
		"    },\n"
		"    \"VisualRef\": \"/Game/Textures/T_Icon.T_Icon\"\n"
		"  }\n"
		"}");

	/** The same content as the JSON text. {Extra} is a place for one more member of the struct. */
	static const TCHAR* TYPED_NESTED_XML = TEXT(
		"<sgDynamicTextAsset>\n"
		"    <sgFileInformation>\n"
		"        <type>{Type}</type>\n"
		"    </sgFileInformation>\n"
		"    <data>\n"
		"        <ObjectArray>\n"
		"            <Item>\n"
		"                <SG_INST_OBJ_CLASS>/Script/SGDynamicTextAssetsTests.SGDTABundleTestInstancedObject</SG_INST_OBJ_CLASS>\n"
		"                <InstancedSoftRef>/Game/Meshes/SM_InArray.SM_InArray</InstancedSoftRef>\n"
		"            </Item>\n"
		"        </ObjectArray>\n"
		"        <StructMap>\n"
		"            <First>\n"
		"                <InnerObject>\n"
		"                    <SG_INST_OBJ_CLASS>/Script/SGDynamicTextAssetsTests.SGDTABundleTestInstancedObject</SG_INST_OBJ_CLASS>\n"
		"                    <InstancedSoftRef>/Game/Meshes/SM_InStruct.SM_InStruct</InstancedSoftRef>\n"
		"                </InnerObject>\n"
		"                <SG_STRUCT_TYPE>SGDTABundleTestStruct</SG_STRUCT_TYPE>\n"
		"                <StructSoftRef>/Game/Materials/M_InMap.M_InMap</StructSoftRef>\n"
		"            </First>\n"
		"        </StructMap>\n"
		"        <StructSoftRef>/Game/Materials/M_Untagged.M_Untagged</StructSoftRef>\n"
		"        <StructWithBundle>\n"
		"            <SG_STRUCT_TYPE>SGDTABundleTestStruct</SG_STRUCT_TYPE>\n"
		"{Extra}"
		"            <StructInt>42</StructInt>\n"
		"            <StructSoftRef>/Game/Materials/M_Single.M_Single</StructSoftRef>\n"
		"        </StructWithBundle>\n"
		"        <VisualRef>/Game/Textures/T_Icon.T_Icon</VisualRef>\n"
		"    </data>\n"
		"</sgDynamicTextAsset>");

	/** The same content as the JSON text. The library sorts the keys, so all keys are in alphabetical order. */
	static const TCHAR* TYPED_NESTED_YAML = TEXT(
		"data:\n"
		"  ObjectArray:\n"
		"    -\n"
		"      InstancedSoftRef: /Game/Meshes/SM_InArray.SM_InArray\n"
		"      SG_INST_OBJ_CLASS: /Script/SGDynamicTextAssetsTests.SGDTABundleTestInstancedObject\n"
		"  StructMap:\n"
		"    First:\n"
		"      InnerObject:\n"
		"        InstancedSoftRef: /Game/Meshes/SM_InStruct.SM_InStruct\n"
		"        SG_INST_OBJ_CLASS: /Script/SGDynamicTextAssetsTests.SGDTABundleTestInstancedObject\n"
		"      SG_STRUCT_TYPE: SGDTABundleTestStruct\n"
		"      StructSoftRef: /Game/Materials/M_InMap.M_InMap\n"
		"  StructSoftRef: /Game/Materials/M_Untagged.M_Untagged\n"
		"  StructWithBundle:\n"
		"    SG_STRUCT_TYPE: SGDTABundleTestStruct\n"
		"    StructInt: 42\n"
		"    StructSoftRef: /Game/Materials/M_Single.M_Single\n"
		"  VisualRef: /Game/Textures/T_Icon.T_Icon\n"
		"sgFileInformation:\n"
		"  type: \"{Type}\"\n");

	/** The title has the five special characters of XML, in the form in which the serializer writes them. */
	static const TCHAR* TYPED_FLAT_XML = TEXT(
		"<sgDynamicTextAsset>\n"
		"    <sgFileInformation>\n"
		"        <type>{Type}</type>\n"
		"    </sgFileInformation>\n"
		"    <data>\n"
		"        <ArrayRefs>\n"
		"            <Item>/Game/Meshes/SM_Sword.SM_Sword</Item>\n"
		"            <Item>/Game/Meshes/SM_Axe.SM_Axe</Item>\n"
		"        </ArrayRefs>\n"
		"        <Damage>50</Damage>\n"
		"        <MapRefs>\n"
		"            <Fire>/Game/Effects/FX_Fire.FX_Fire</Fire>\n"
		"        </MapRefs>\n"
		"        <Title>Don&apos;t &amp; &lt;b&gt; &quot;x&quot;</Title>\n"
		"        <VisualRef>/Game/Textures/T_Icon.T_Icon</VisualRef>\n"
		"    </data>\n"
		"</sgDynamicTextAsset>");

	/** The same properties as a file of version 1.4.0 has them, for a class without a TypeId. */
	static const TCHAR* STORED_FLAT_XML = TEXT(
		"<sgDynamicTextAsset>\n"
		"    <sgFileInformation>\n"
		"        <type>{Type}</type>\n"
		"    </sgFileInformation>\n"
		"        <data>\n"
		"        <ArrayRefs>\n"
		"            <value>\n"
		"                <Item>/Game/Meshes/SM_Sword.SM_Sword</Item>\n"
		"                <Item>/Game/Meshes/SM_Axe.SM_Axe</Item>\n"
		"            </value>\n"
		"            <assetBundles>\n"
		"                <Item>Audio</Item>\n"
		"                <Item>Visual</Item>\n"
		"            </assetBundles>\n"
		"        </ArrayRefs>\n"
		"        <Damage>50</Damage>\n"
		"        <MapRefs>\n"
		"            <value>\n"
		"                <Fire>/Game/Effects/FX_Fire.FX_Fire</Fire>\n"
		"            </value>\n"
		"            <assetBundles>\n"
		"                <Item>Visual</Item>\n"
		"            </assetBundles>\n"
		"        </MapRefs>\n"
		"        <Title>Don&apos;t &amp; &lt;b&gt; &quot;x&quot;</Title>\n"
		"        <VisualRef>\n"
		"            <value>/Game/Textures/T_Icon.T_Icon</value>\n"
		"            <assetBundles>\n"
		"                <Item>Visual</Item>\n"
		"            </assetBundles>\n"
		"        </VisualRef>\n"
		"    </data>\n"
		"</sgDynamicTextAsset>");

	/** NumberText is a text that looks like a number. All keys are in alphabetical order. */
	static const TCHAR* TYPED_FLAT_YAML = TEXT(
		"data:\n"
		"  ArrayRefs:\n"
		"    - /Game/Meshes/SM_Sword.SM_Sword\n"
		"    - /Game/Meshes/SM_Axe.SM_Axe\n"
		"  Damage: 50\n"
		"  MapRefs:\n"
		"    Fire: /Game/Effects/FX_Fire.FX_Fire\n"
		"  NumberText: \"1.5\"\n"
		"  VisualRef: /Game/Textures/T_Icon.T_Icon\n"
		"sgFileInformation:\n"
		"  type: \"{Type}\"\n");

	/** The same properties as a file of version 1.4.0 has them, for a class without a TypeId. */
	static const TCHAR* STORED_FLAT_YAML = TEXT(
		"data:\n"
		"  ArrayRefs:\n"
		"    assetBundles:\n"
		"      - Audio\n"
		"      - Visual\n"
		"    value:\n"
		"      - /Game/Meshes/SM_Sword.SM_Sword\n"
		"      - /Game/Meshes/SM_Axe.SM_Axe\n"
		"  Damage: 50\n"
		"  MapRefs:\n"
		"    assetBundles:\n"
		"      - Visual\n"
		"    value:\n"
		"      Fire: /Game/Effects/FX_Fire.FX_Fire\n"
		"  NumberText: \"1.5\"\n"
		"  VisualRef:\n"
		"    assetBundles:\n"
		"      - Visual\n"
		"    value: /Game/Textures/T_Icon.T_Icon\n"
		"sgFileInformation:\n"
		"  type: \"{Type}\"\n");

	/** Returns the data section of a text in a form that can be compared. It is empty when the text is broken. */
	FString GetDataText(const FString& Content, const FSGDTASerializerFormat& Format)
	{
		if (Format == JsonFormat())
		{
			TSharedPtr<FJsonObject> rootObject;
			const TSharedRef<TJsonReader<>> reader = TJsonReaderFactory<>::Create(Content);
			const TSharedPtr<FJsonObject>* dataObject = nullptr;
			if (!FJsonSerializer::Deserialize(reader, rootObject) || !rootObject.IsValid()
				|| !rootObject->TryGetObjectField(ISGDynamicTextAssetSerializer::KEY_DATA, dataObject))
			{
				return FString();
			}

			FString dataText;
			const TSharedRef<TJsonWriter<>> writer = TJsonWriterFactory<>::Create(&dataText);
			FJsonSerializer::Serialize(dataObject->ToSharedRef(), writer);
			return dataText;
		}

		const bool bIsXml = Format == XmlFormat();
		const int32 start = Content.Find(bIsXml ? TEXT("<data>") : TEXT("data:\n"), ESearchCase::CaseSensitive);
		const int32 end = Content.Find(bIsXml ? TEXT("</data>") : TEXT("sgFileInformation:"),
			ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		if (start == INDEX_NONE || end <= start)
		{
			return FString();
		}
		return Content.Mid(start, end - start);
	}

	/** Compares the data sections of two texts, with upper and lower case. */
	void CheckDataTextMatches(FAutomationTestBase* Test, const FString& Expected, const FString& Actual,
		const FSGDTASerializerFormat& Format, const FString& Context, const TCHAR* What)
	{
		const FString expectedText = GetDataText(Expected, Format);
		const FString actualText = GetDataText(Actual, Format);
		Test->TestFalse(FString::Printf(TEXT("[%s] %s: the text should have a data section"), *Context, What),
			actualText.IsEmpty());
		if (!actualText.Equals(expectedText, ESearchCase::CaseSensitive))
		{
			Test->AddError(FString::Printf(TEXT("[%s] %s: the data section is wrong.\nExpected:\n%s\nActual:\n%s"),
				*Context, What, *expectedText, *actualText));
		}
	}

	/** Counts the bundle lists of wrapped properties in a text. */
	int32 CountWrappedProperties(const FString& Content, const FSGDTASerializerFormat& Format)
	{
		FString searchText = TEXT("assetBundles:");
		if (Format == JsonFormat())
		{
			searchText = TEXT("\"assetBundles\"");
		}
		else if (Format == XmlFormat())
		{
			searchText = TEXT("<assetBundles>");
		}

		int32 count = 0;
		int32 position = Content.Find(searchText, ESearchCase::CaseSensitive);
		while (position != INDEX_NONE)
		{
			++count;
			position = Content.Find(searchText, ESearchCase::CaseSensitive, ESearchDir::FromStart,
				position + searchText.Len());
		}
		return count;
	}

	/** Sends a text two times through the writer and the reader. After each reader, the data must be as before. */
	void CheckTypedRoundTrip(FAutomationTestBase* Test,
		const USGDTAPerPropertyAssetBundleExtender* Extender,
		const FSGDTASerializerFormat& Format,
		const FString& PlainContent,
		const FSGDynamicTextAssetBundleData& BundleData,
		int32 WrapCount,
		const TCHAR* Context)
	{
		FString content = PlainContent;
		FString firstWrittenContent;
		FSGDynamicTextAssetBundleData currentBundles = BundleData;

		for (int32 round = 1; round <= 2; ++round)
		{
			const FString roundContext = FString::Printf(TEXT("%s Round %d"), Context, round);

			Extender->NotifyPostSerialize(currentBundles, content, Format);
			Test->TestEqual(FString::Printf(TEXT("[%s] Number of wrapped properties"), *roundContext),
				CountWrappedProperties(content, Format), WrapCount);
			if (round == 1)
			{
				firstWrittenContent = content;
			}
			else
			{
				CheckDataTextMatches(Test, firstWrittenContent, content, Format, roundContext, TEXT("After the writer"));
			}

			FSGDynamicTextAssetBundleData readBundles;
			const bool bHasBundles = Extender->NotifyPreDeserialize(content, readBundles, Format);
			Test->TestTrue(FString::Printf(TEXT("[%s] The reader should find bundles"), *roundContext), bHasBundles);
			VerifyBundleDataMatches(Test, BundleData, readBundles, *roundContext);
			CheckDataTextMatches(Test, PlainContent, content, Format, roundContext, TEXT("After the reader"));
			if (!bHasBundles)
			{
				return;
			}
			currentBundles = readBundles;
		}
	}

	/** Sends a text with wrapped properties only through the reader. */
	void CheckStoredText(FAutomationTestBase* Test,
		const USGDTAPerPropertyAssetBundleExtender* Extender,
		const FSGDTASerializerFormat& Format,
		const FString& StoredContent,
		const FString& PlainContent,
		const FSGDynamicTextAssetBundleData& BundleData,
		const TCHAR* Context)
	{
		FString content = StoredContent;
		FSGDynamicTextAssetBundleData readBundles;
		const bool bHasBundles = Extender->NotifyPreDeserialize(content, readBundles, Format);
		Test->TestTrue(FString::Printf(TEXT("[%s] The reader should return if there are bundles"), Context),
			bHasBundles == BundleData.HasBundles());
		VerifyBundleDataMatches(Test, BundleData, readBundles, Context);
		CheckDataTextMatches(Test, PlainContent, content, Format, Context, TEXT("After the reader"));
	}

	/** Entries without a place in the text must give one Warning that names all of them. */
	void CheckMissedEntriesWarning(FAutomationTestBase* Test,
		const USGDTAPerPropertyAssetBundleExtender* Extender,
		const FSGDTASerializerFormat& Format,
		const FString& PlainContent)
	{
		Test->AddExpectedError(TEXT("SGDTAMissedStruct.FirstRef, SGDTAMissedStruct.SecondRef"),
			EAutomationExpectedErrorFlags::Contains, 1);

		FSGDynamicTextAssetBundleData data = MakeTypedNestedBundleData();
		FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
		bundle.BundleName = FName(TEXT("Missed"));
		bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Meshes/SM_Axe.SM_Axe")), FName(TEXT("SGDTAMissedStruct.FirstRef")));
		bundle.Entries.Emplace(FSoftObjectPath(TEXT("/Game/Meshes/SM_Axe.SM_Axe")), FName(TEXT("SGDTAMissedStruct.SecondRef")));

		FString content = PlainContent;
		Extender->NotifyPostSerialize(data, content, Format);
	}

	/**
	 * A struct inside another struct has no marker, so its bundles have no place in the text.
	 * It must give a Warning also when other structs of the same type are wrapped.
	 *
	 * @param PlainContent A typed nested text
	 * @param MemberText The text of the member before which the inner struct is added
	 * @param InnerStructText The inner struct, with the path M_Lost in its tagged property
	 */
	void CheckMissedPathWarning(FAutomationTestBase* Test,
		const USGDTAPerPropertyAssetBundleExtender* Extender,
		const FSGDTASerializerFormat& Format,
		const FString& PlainContent,
		const TCHAR* MemberText,
		const TCHAR* InnerStructText)
	{
		// The end of the pattern makes sure that the name is there only once, although two bundles have the path
		Test->AddExpectedError(TEXT("in their place: SGDTABundleTestStruct\\.StructSoftRef$"),
			EAutomationExpectedErrorFlags::Contains, 1);

		const FSoftObjectPath lostPath(TEXT("/Game/Materials/M_Lost.M_Lost"));
		const FName structName(TEXT("SGDTABundleTestStruct.StructSoftRef"));
		FSGDynamicTextAssetBundleData data = MakeTypedNestedBundleData();
		data.Bundles[0].Entries.Emplace(lostPath, structName);
		FSGDynamicTextAssetBundle& secondBundle = data.Bundles.AddDefaulted_GetRef();
		secondBundle.BundleName = FName(TEXT("SecondStructBundle"));
		secondBundle.Entries.Emplace(lostPath, structName);

		FString content = PlainContent.Replace(MemberText, *(FString(InnerStructText) + MemberText));
		Test->TestTrue(TEXT("[Missed Path] The text should have the inner struct"), content.Contains(TEXT("M_Lost")));

		Extender->NotifyPostSerialize(data, content, Format);
		Test->TestEqual(TEXT("[Missed Path] Number of wrapped properties"),
			CountWrappedProperties(content, Format), TYPED_NESTED_WRAP_COUNT);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPerPropertyExtender_Serialize_WritesInlineAssetBundles,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.PerPropertyAssetBundleExtender.Serialize.WritesInlineAssetBundles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPerPropertyExtender_Serialize_WritesInlineAssetBundles::RunTest(const FString& Parameters)
{
	using namespace SGDTAPerPropertyExtenderTestHelpers;

	USGDTAPerPropertyAssetBundleExtender* extender = CreateExtender();
	const FSGDTASerializerFormat format = JsonFormat();
	const FSGDynamicTextAssetBundleData bundleData = MakeFlatBundleData();

	FString content = GetJsonContentWithData();
	extender->NotifyPostSerialize(bundleData, content, format);

	// The wrapped property should contain "value" and "assetBundles" keys
	TestTrue(TEXT("Content should contain 'value' key for wrapped property"),
		content.Contains(TEXT("\"value\"")));
	TestTrue(TEXT("Content should contain 'assetBundles' key for wrapped property"),
		content.Contains(TEXT("\"assetBundles\"")));
	TestTrue(TEXT("Content should contain 'Visual' bundle name"),
		content.Contains(TEXT("\"Visual\"")));

	// The original asset path should still be present (inside the "value" field)
	TestTrue(TEXT("Original asset path should be preserved"),
		content.Contains(TEXT("/Game/Textures/T_Icon.T_Icon")));

	// Non-bundled property should remain unwrapped
	TestTrue(TEXT("Non-bundled property should remain in content"),
		content.Contains(TEXT("\"Damage\"")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPerPropertyExtender_Serialize_NoRootLevelBundleBlock,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.PerPropertyAssetBundleExtender.Serialize.NoRootLevelBundleBlock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPerPropertyExtender_Serialize_NoRootLevelBundleBlock::RunTest(const FString& Parameters)
{
	using namespace SGDTAPerPropertyExtenderTestHelpers;

	USGDTAPerPropertyAssetBundleExtender* extender = CreateExtender();
	const FSGDTASerializerFormat format = JsonFormat();
	const FSGDynamicTextAssetBundleData bundleData = MakeFlatBundleData();

	FString content = GetJsonContentWithData();
	extender->NotifyPostSerialize(bundleData, content, format);

	// Per-property extender should NOT write the root-level bundle block
	TestFalse(TEXT("Should NOT contain root-level sgdtAssetBundles key"),
		content.Contains(ISGDynamicTextAssetSerializer::KEY_SGDT_ASSET_BUNDLES));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPerPropertyExtender_Deserialize_ReadsInlineFormat,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.PerPropertyAssetBundleExtender.Deserialize.ReadsInlineFormat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPerPropertyExtender_Deserialize_ReadsInlineFormat::RunTest(const FString& Parameters)
{
	using namespace SGDTAPerPropertyExtenderTestHelpers;

	USGDTAPerPropertyAssetBundleExtender* extender = CreateExtender();
	const FSGDTASerializerFormat format = JsonFormat();
	const FSGDynamicTextAssetBundleData original = MakeFlatBundleData();

	// First serialize to produce inline-wrapped content
	FString content = GetJsonContentWithData();
	extender->NotifyPostSerialize(original, content, format);

	// Then deserialize from the inline-wrapped content
	FSGDynamicTextAssetBundleData deserialized;
	const bool result = extender->NotifyPreDeserialize(content, deserialized, format);
	TestTrue(TEXT("Deserialization should succeed"), result);
	TestTrue(TEXT("Should have bundles"), deserialized.HasBundles());

	const FSGDynamicTextAssetBundle* visualBundle = deserialized.FindBundle(FName(TEXT("Visual")));
	TestNotNull(TEXT("Visual bundle should exist"), visualBundle);
	if (visualBundle)
	{
		TestEqual(TEXT("Visual bundle should have 1 entry"), visualBundle->Entries.Num(), 1);
		TestEqual(TEXT("Entry asset path should match"),
			visualBundle->Entries[0].AssetPath.ToString(),
			TEXT("/Game/Textures/T_Icon.T_Icon"));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPerPropertyExtender_JsonRoundTrip_FlatBundles,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.PerPropertyAssetBundleExtender.JsonRoundTrip.FlatBundles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPerPropertyExtender_JsonRoundTrip_FlatBundles::RunTest(const FString& Parameters)
{
	using namespace SGDTAPerPropertyExtenderTestHelpers;

	USGDTAPerPropertyAssetBundleExtender* extender = CreateExtender();
	const FSGDTASerializerFormat format = JsonFormat();
	const FSGDynamicTextAssetBundleData original = MakeFlatBundleData();

	FString content = GetJsonContentWithData();
	extender->NotifyPostSerialize(original, content, format);

	FSGDynamicTextAssetBundleData deserialized;
	const bool result = extender->NotifyPreDeserialize(content, deserialized, format);
	TestTrue(TEXT("Deserialization should succeed"), result);

	VerifyBundleDataMatches(this, original, deserialized, TEXT("JSON Flat RoundTrip"));

	CheckContainerBundles(this, extender, format,
		GetJsonContentWithContainers(), GetStoredJsonContentWithContainers(), TEXT("JSON"));

	// All wrapped references are empty: there is no bundle, but the values are put back in their place
	FString emptyContent = GetStoredJsonContentWithEmptyRefs();
	FSGDynamicTextAssetBundleData emptyBundles;
	TestFalse(TEXT("[JSON Empty Refs] The reader should report no bundles"),
		extender->NotifyPreDeserialize(emptyContent, emptyBundles, format));
	TestEqual(TEXT("[JSON Empty Refs] Bundle count"), emptyBundles.Bundles.Num(), 0);

	TSharedPtr<FJsonObject> rootObject;
	const TSharedRef<TJsonReader<>> reader = TJsonReaderFactory<>::Create(emptyContent);
	const TSharedPtr<FJsonObject>* dataObject = nullptr;
	const bool bHasData = FJsonSerializer::Deserialize(reader, rootObject) && rootObject.IsValid()
		&& rootObject->TryGetObjectField(ISGDynamicTextAssetSerializer::KEY_DATA, dataObject);
	if (TestTrue(TEXT("[JSON Empty Refs] The text should still have a data section"), bHasData))
	{
		const TArray<TSharedPtr<FJsonValue>>* arrayValue = nullptr;
		if (TestTrue(TEXT("[JSON Empty Refs] ArrayRefs should be an array again"),
			(*dataObject)->TryGetArrayField(TEXT("ArrayRefs"), arrayValue)))
		{
			TestEqual(TEXT("[JSON Empty Refs] ArrayRefs element count"), arrayValue->Num(), 2);
		}

		FString singleValue;
		TestTrue(TEXT("[JSON Empty Refs] SingleRef should be a text again"),
			(*dataObject)->TryGetStringField(TEXT("SingleRef"), singleValue));
		TestEqual(TEXT("[JSON Empty Refs] SingleRef value"), singleValue, FString(TEXT("None")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPerPropertyExtender_XmlRoundTrip_FlatBundles,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.PerPropertyAssetBundleExtender.XmlRoundTrip.FlatBundles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPerPropertyExtender_XmlRoundTrip_FlatBundles::RunTest(const FString& Parameters)
{
	using namespace SGDTAPerPropertyExtenderTestHelpers;

	USGDTAPerPropertyAssetBundleExtender* extender = CreateExtender();
	const FSGDTASerializerFormat format = XmlFormat();
	const FSGDynamicTextAssetBundleData original = MakeFlatBundleData();

	FString content = GetXmlContentWithData();
	extender->NotifyPostSerialize(original, content, format);

	FSGDynamicTextAssetBundleData deserialized;
	const bool result = extender->NotifyPreDeserialize(content, deserialized, format);
	TestTrue(TEXT("Deserialization should succeed"), result);

	VerifyBundleDataMatches(this, original, deserialized, TEXT("XML Flat RoundTrip"));

	CheckContainerBundles(this, extender, format,
		GetXmlContentWithContainers(), GetStoredXmlContentWithContainers(), TEXT("XML"));

	const FString typeIdText = GetTypeIdText();
	if (!TestFalse(TEXT("USGDynamicTextAsset should have a TypeId"), typeIdText.IsEmpty()))
	{
		return false;
	}

	const FString className = USGDynamicTextAsset::StaticClass()->GetFName().ToString();
	CheckTypedRoundTrip(this, extender, format, WithType(TYPED_FLAT_XML, typeIdText),
		MakeTypedFlatBundleData(className), TYPED_FLAT_WRAP_COUNT, TEXT("XML Typed Flat"));

	// Map entries whose key is an attribute, and a text with character references
	const FString keyedContent = WithType(TYPED_FLAT_XML, typeIdText).Replace(
		TEXT("        <MapRefs>\n"),
		TEXT("        <KeyedObjects>\n"
			"            <Item key=\"A &#38;lt; B\">\n"
			"                <BaseArmor>50.0</BaseArmor>\n"
			"            </Item>\n"
			"        </KeyedObjects>\n"
			"        <KeyedNumbers>\n"
			"            <Item key=\"Fire Sword\">5.0</Item>\n"
			"            <Item key=\"Fire Axe\">7.0</Item>\n"
			"        </KeyedNumbers>\n"
			"        <LongText>One&#10;two &#32;three</LongText>\n"
			"        <MapRefs>\n"), ESearchCase::CaseSensitive);
	CheckTypedRoundTrip(this, extender, format, keyedContent,
		MakeTypedFlatBundleData(className), TYPED_FLAT_WRAP_COUNT, TEXT("XML Typed Keys"));

	// A class without a TypeId has its name in the file
	const FString storedClassName = TEXT("SGDTAClassWithoutTypeId");
	CheckStoredText(this, extender, format, WithType(STORED_FLAT_XML, storedClassName),
		WithType(TYPED_FLAT_XML, storedClassName), MakeTypedFlatBundleData(storedClassName), TEXT("XML Stored Flat"));

	// All wrapped references are empty: there is no bundle, but the values are put back in their place
	CheckStoredText(this, extender, format,
		TEXT("<sgDynamicTextAsset>\n"
			"    <data>\n"
			"        <SingleRef>\n"
			"            <value>None</value>\n"
			"            <assetBundles>\n"
			"                <Item>Audio</Item>\n"
			"            </assetBundles>\n"
			"        </SingleRef>\n"
			"    </data>\n"
			"</sgDynamicTextAsset>\n"),
		TEXT("<sgDynamicTextAsset>\n"
			"    <data>\n"
			"        <SingleRef>None</SingleRef>\n"
			"    </data>\n"
			"</sgDynamicTextAsset>\n"),
		FSGDynamicTextAssetBundleData(), TEXT("XML Empty Refs"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPerPropertyExtender_YamlRoundTrip_FlatBundles,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.PerPropertyAssetBundleExtender.YamlRoundTrip.FlatBundles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPerPropertyExtender_YamlRoundTrip_FlatBundles::RunTest(const FString& Parameters)
{
	using namespace SGDTAPerPropertyExtenderTestHelpers;

	USGDTAPerPropertyAssetBundleExtender* extender = CreateExtender();
	const FSGDTASerializerFormat format = YamlFormat();
	const FSGDynamicTextAssetBundleData original = MakeFlatBundleData();

	FString content = GetYamlContentWithData();
	extender->NotifyPostSerialize(original, content, format);

	FSGDynamicTextAssetBundleData deserialized;
	const bool result = extender->NotifyPreDeserialize(content, deserialized, format);
	TestTrue(TEXT("Deserialization should succeed"), result);

	VerifyBundleDataMatches(this, original, deserialized, TEXT("YAML Flat RoundTrip"));

	CheckContainerBundles(this, extender, format,
		GetYamlContentWithContainers(), GetStoredYamlContentWithContainers(), TEXT("YAML"));

	// The extender reads and writes the whole text, so it must keep all digits and the quotes
	FString exactContent = TEXT("data:\n  VisualRef: \"/Game/Textures/T_Icon.T_Icon\"\n  Number: 2.9999999999999996\n  Title: \"Title:\"\n");
	extender->NotifyPostSerialize(original, exactContent, format);
	TestTrue(TEXT("[YAML ExactValues] Bundles should be written"),
		exactContent.Contains(TEXT("assetBundles"), ESearchCase::CaseSensitive));
	TestTrue(TEXT("[YAML ExactValues] Number should keep all digits"),
		exactContent.Contains(TEXT("Number: 2.9999999999999996\n"), ESearchCase::CaseSensitive));
	TestTrue(TEXT("[YAML ExactValues] Text that ends with a colon should keep its quotes"),
		exactContent.Contains(TEXT("Title: \"Title:\"\n"), ESearchCase::CaseSensitive));

	const FString typeIdText = GetTypeIdText();
	if (!TestFalse(TEXT("USGDynamicTextAsset should have a TypeId"), typeIdText.IsEmpty()))
	{
		return false;
	}

	const FString className = USGDynamicTextAsset::StaticClass()->GetFName().ToString();
	CheckTypedRoundTrip(this, extender, format, WithType(TYPED_FLAT_YAML, typeIdText),
		MakeTypedFlatBundleData(className), TYPED_FLAT_WRAP_COUNT, TEXT("YAML Typed Flat"));

	// A class without a TypeId has its name in the file
	const FString storedClassName = TEXT("SGDTAClassWithoutTypeId");
	CheckStoredText(this, extender, format, WithType(STORED_FLAT_YAML, storedClassName),
		WithType(TYPED_FLAT_YAML, storedClassName), MakeTypedFlatBundleData(storedClassName), TEXT("YAML Stored Flat"));

	// All wrapped references are empty: there is no bundle, but the values are put back in their place
	CheckStoredText(this, extender, format,
		TEXT("data:\n"
			"  SingleRef:\n"
			"    assetBundles:\n"
			"      - Audio\n"
			"    value: None\n"
			"sgFileInformation:\n"
			"  title: Test\n"),
		TEXT("data:\n"
			"  SingleRef: None\n"
			"sgFileInformation:\n"
			"  title: Test\n"),
		FSGDynamicTextAssetBundleData(), TEXT("YAML Empty Refs"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPerPropertyExtender_JsonRoundTrip_NestedBundles,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.PerPropertyAssetBundleExtender.JsonRoundTrip.NestedBundles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPerPropertyExtender_JsonRoundTrip_NestedBundles::RunTest(const FString& Parameters)
{
	using namespace SGDTAPerPropertyExtenderTestHelpers;

	USGDTAPerPropertyAssetBundleExtender* extender = CreateExtender();
	const FSGDTASerializerFormat format = JsonFormat();
	const FSGDynamicTextAssetBundleData original = MakeNestedBundleData();

	FString content = GetJsonContentWithNestedData();
	extender->NotifyPostSerialize(original, content, format);

	// Verify inline wrapping occurred inside nested objects
	TestTrue(TEXT("Content should contain assetBundles inside nested data"),
		content.Contains(TEXT("\"assetBundles\"")));

	FSGDynamicTextAssetBundleData deserialized;
	const bool result = extender->NotifyPreDeserialize(content, deserialized, format);
	TestTrue(TEXT("Deserialization should succeed"), result);

	VerifyBundleDataMatches(this, original, deserialized, TEXT("JSON Nested RoundTrip"));

	const FString typeIdText = GetTypeIdText();
	if (!TestFalse(TEXT("USGDynamicTextAsset should have a TypeId"), typeIdText.IsEmpty()))
	{
		return false;
	}

	const FString plainContent = WithType(TYPED_NESTED_JSON, typeIdText);
	CheckTypedRoundTrip(this, extender, format, plainContent,
		MakeTypedNestedBundleData(), TYPED_NESTED_WRAP_COUNT, TEXT("JSON Typed Nested"));

	CheckMissedEntriesWarning(this, extender, format, plainContent);
	CheckMissedPathWarning(this, extender, format, plainContent,
		TEXT("      \"StructInt\": 42,\n"),
		TEXT("      \"InnerStruct\": { \"StructSoftRef\": \"/Game/Materials/M_Lost.M_Lost\" },\n"));

	// The serializer must write the marker of a struct in a map also when the keys are decimal numbers
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains);
	USGDTABundleTestDynamicTextAsset* asset = NewObject<USGDTABundleTestDynamicTextAsset>();
	asset->SetDynamicTextAssetId(FSGDynamicTextAssetId(FGuid::NewGuid()));
	asset->SetUserFacingId(TEXT("FloatKeyStructs"));
	asset->SetVersion(FSGDynamicTextAssetVersion(1, 0, 0));
	asset->FloatKeyStructs.Add(1.5f).StructInt = 3;

	FString assetContent;
	FSGDynamicTextAssetJsonSerializer serializer;
	TestTrue(TEXT("[JSON Float Keys] The asset should be written"),
		serializer.SerializeProvider(Cast<ISGDynamicTextAssetProvider>(asset), assetContent));

	TSharedPtr<FJsonObject> rootObject;
	const TSharedRef<TJsonReader<>> reader = TJsonReaderFactory<>::Create(assetContent);
	const TSharedPtr<FJsonObject>* dataObject = nullptr;
	const TSharedPtr<FJsonObject>* mapObject = nullptr;
	const TSharedPtr<FJsonObject>* entryObject = nullptr;
	const bool bHasEntry = FJsonSerializer::Deserialize(reader, rootObject) && rootObject.IsValid()
		&& rootObject->TryGetObjectField(ISGDynamicTextAssetSerializer::KEY_DATA, dataObject)
		&& (*dataObject)->TryGetObjectField(TEXT("FloatKeyStructs"), mapObject)
		&& (*mapObject)->TryGetObjectField(TEXT("1.5"), entryObject);
	if (TestTrue(TEXT("[JSON Float Keys] The map should have the entry 1.5"), bHasEntry))
	{
		FString structType;
		TestTrue(TEXT("[JSON Float Keys] The struct should have its marker"),
			(*entryObject)->TryGetStringField(FSGDynamicTextAssetSerializerBase::STRUCT_TYPE_KEY, structType));
		TestEqual(TEXT("[JSON Float Keys] Marker of the struct"), structType, FString(TEXT("SGDTABundleTestStruct")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPerPropertyExtender_XmlRoundTrip_NestedBundles,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.PerPropertyAssetBundleExtender.XmlRoundTrip.NestedBundles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPerPropertyExtender_XmlRoundTrip_NestedBundles::RunTest(const FString& Parameters)
{
	using namespace SGDTAPerPropertyExtenderTestHelpers;

	USGDTAPerPropertyAssetBundleExtender* extender = CreateExtender();
	const FSGDTASerializerFormat format = XmlFormat();
	const FSGDynamicTextAssetBundleData original = MakeNestedBundleData();

	FString content = GetXmlContentWithNestedData();
	extender->NotifyPostSerialize(original, content, format);

	FSGDynamicTextAssetBundleData deserialized;
	const bool result = extender->NotifyPreDeserialize(content, deserialized, format);
	TestTrue(TEXT("Deserialization should succeed"), result);

	VerifyBundleDataMatches(this, original, deserialized, TEXT("XML Nested RoundTrip"));

	const FString typeIdText = GetTypeIdText();
	if (!TestFalse(TEXT("USGDynamicTextAsset should have a TypeId"), typeIdText.IsEmpty()))
	{
		return false;
	}

	const FString plainContent = WithType(TYPED_NESTED_XML, typeIdText).Replace(TEXT("{Extra}"), TEXT(""));
	CheckTypedRoundTrip(this, extender, format, plainContent,
		MakeTypedNestedBundleData(), TYPED_NESTED_WRAP_COUNT, TEXT("XML Typed Nested"));

	// A struct member with the same tag as the data section. It has its own case, because it can hide the other results.
	const FString dataMemberContent = WithType(TYPED_NESTED_XML, typeIdText).Replace(
		TEXT("{Extra}"), TEXT("            <data>7</data>\n"));
	CheckTypedRoundTrip(this, extender, format, dataMemberContent,
		MakeTypedNestedBundleData(), TYPED_NESTED_WRAP_COUNT, TEXT("XML Data Member"));

	CheckMissedEntriesWarning(this, extender, format, plainContent);
	CheckMissedPathWarning(this, extender, format, plainContent,
		TEXT("            <StructInt>42</StructInt>\n"),
		TEXT("            <InnerStruct>\n                <StructSoftRef>/Game/Materials/M_Lost.M_Lost</StructSoftRef>\n            </InnerStruct>\n"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPerPropertyExtender_YamlRoundTrip_NestedBundles,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.PerPropertyAssetBundleExtender.YamlRoundTrip.NestedBundles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPerPropertyExtender_YamlRoundTrip_NestedBundles::RunTest(const FString& Parameters)
{
	using namespace SGDTAPerPropertyExtenderTestHelpers;

	USGDTAPerPropertyAssetBundleExtender* extender = CreateExtender();
	const FSGDTASerializerFormat format = YamlFormat();
	const FSGDynamicTextAssetBundleData original = MakeNestedBundleData();

	FString content = GetYamlContentWithNestedData();
	extender->NotifyPostSerialize(original, content, format);

	FSGDynamicTextAssetBundleData deserialized;
	const bool result = extender->NotifyPreDeserialize(content, deserialized, format);
	TestTrue(TEXT("Deserialization should succeed"), result);

	VerifyBundleDataMatches(this, original, deserialized, TEXT("YAML Nested RoundTrip"));

	const FString typeIdText = GetTypeIdText();
	if (!TestFalse(TEXT("USGDynamicTextAsset should have a TypeId"), typeIdText.IsEmpty()))
	{
		return false;
	}

	const FString plainContent = WithType(TYPED_NESTED_YAML, typeIdText);
	CheckTypedRoundTrip(this, extender, format, plainContent,
		MakeTypedNestedBundleData(), TYPED_NESTED_WRAP_COUNT, TEXT("YAML Typed Nested"));

	CheckMissedEntriesWarning(this, extender, format, plainContent);
	CheckMissedPathWarning(this, extender, format, plainContent,
		TEXT("    StructInt: 42\n"),
		TEXT("    InnerStruct:\n      StructSoftRef: /Game/Materials/M_Lost.M_Lost\n"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPerPropertyExtender_FileSize_SmallerThanDefault,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.PerPropertyAssetBundleExtender.FileSize.SmallerThanDefault",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPerPropertyExtender_FileSize_SmallerThanDefault::RunTest(const FString& Parameters)
{
	using namespace SGDTAPerPropertyExtenderTestHelpers;

	USGDTAPerPropertyAssetBundleExtender* perPropertyExtender = CreateExtender();
	USGDTADefaultAssetBundleExtender* defaultExtender = CreateDefaultExtender();
	const FSGDTASerializerFormat format = JsonFormat();
	const FSGDynamicTextAssetBundleData bundleData = MakeMultiEntryBundleData();

	// Serialize with per-property extender
	FString perPropertyContent = GetJsonContentWithMultiEntryData();
	perPropertyExtender->NotifyPostSerialize(bundleData, perPropertyContent, format);

	// Serialize with default extender (uses root-level block)
	FString defaultContent = GetJsonContentWithMultiEntryData();
	defaultExtender->NotifyPostSerialize(bundleData, defaultContent, format);

	// Per-property should produce smaller output because it avoids duplicating
	// property names and asset paths in a separate block
	TestTrue(
		FString::Printf(TEXT("Per-property output (%d chars) should be smaller than default (%d chars)"),
			perPropertyContent.Len(), defaultContent.Len()),
		perPropertyContent.Len() < defaultContent.Len());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPerPropertyExtender_CrossExtender_DefaultCannotReadInline,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.PerPropertyAssetBundleExtender.CrossExtender.DefaultCannotReadInline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPerPropertyExtender_CrossExtender_DefaultCannotReadInline::RunTest(const FString& Parameters)
{
	using namespace SGDTAPerPropertyExtenderTestHelpers;

	USGDTAPerPropertyAssetBundleExtender* perPropertyExtender = CreateExtender();
	USGDTADefaultAssetBundleExtender* defaultExtender = CreateDefaultExtender();
	const FSGDTASerializerFormat format = JsonFormat();
	const FSGDynamicTextAssetBundleData bundleData = MakeFlatBundleData();

	// Serialize with per-property extender (inline format, no root block)
	FString content = GetJsonContentWithData();
	perPropertyExtender->NotifyPostSerialize(bundleData, content, format);

	// Attempt to deserialize with default extender
	// The default extender looks for a root-level sgdtAssetBundles block
	// which does not exist in per-property format
	FSGDynamicTextAssetBundleData deserialized;
	const bool result = defaultExtender->NotifyPreDeserialize(content, deserialized, format);

	// Default extender should fail to find bundles (no root-level block)
	TestFalse(TEXT("Default extender should return false for per-property content"), result);
	TestFalse(TEXT("Deserialized data should have no bundles"), deserialized.HasBundles());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPerPropertyExtender_Serialize_EmptyBundlesNoOp,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.PerPropertyAssetBundleExtender.Serialize.EmptyBundlesNoOp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPerPropertyExtender_Serialize_EmptyBundlesNoOp::RunTest(const FString& Parameters)
{
	using namespace SGDTAPerPropertyExtenderTestHelpers;

	USGDTAPerPropertyAssetBundleExtender* extender = CreateExtender();
	const FSGDynamicTextAssetBundleData emptyData;

	const FString originalContent = GetJsonContentWithData();
	FString content = originalContent;
	extender->NotifyPostSerialize(emptyData, content, JsonFormat());

	TestEqual(TEXT("Content should be unchanged when no bundles exist"),
		content, originalContent);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPerPropertyExtender_Serialize_UnrecognizedFormatLogsWarning,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.PerPropertyAssetBundleExtender.Serialize.UnrecognizedFormatLogsWarning",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPerPropertyExtender_Serialize_UnrecognizedFormatLogsWarning::RunTest(const FString& Parameters)
{
	using namespace SGDTAPerPropertyExtenderTestHelpers;

	USGDTAPerPropertyAssetBundleExtender* extender = CreateExtender();
	const FSGDynamicTextAssetBundleData bundleData = MakeFlatBundleData();
	const FSGDTASerializerFormat unknownFormat = FSGDTASerializerFormat::FromTypeId(99);

	AddExpectedError(TEXT("Unrecognized format"), EAutomationExpectedErrorFlags::Contains, 1);

	const FString originalContent = GetJsonContentWithData();
	FString content = originalContent;
	extender->NotifyPostSerialize(bundleData, content, unknownFormat);

	TestEqual(TEXT("Content should be unchanged for unrecognized format"),
		content, originalContent);

	return true;
}
