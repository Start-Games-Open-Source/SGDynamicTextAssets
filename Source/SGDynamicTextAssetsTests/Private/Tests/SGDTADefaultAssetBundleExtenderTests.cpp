// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Core/SGDTASerializerFormat.h"
#include "Core/SGDynamicTextAssetBundleData.h"
#include "Serialization/AssetBundleExtenders/SGDTADefaultAssetBundleExtender.h"
#include "Serialization/SGDTASerializer.h"
#include "Statics/SGDTAConstants.h"

namespace SGDTADefaultExtenderTestHelpers
{
	USGDTADefaultAssetBundleExtender* CreateExtender()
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

	FSGDynamicTextAssetBundleData MakeSingleBundleData()
	{
		FSGDynamicTextAssetBundleData data;

		FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
		bundle.BundleName = FName(TEXT("Visual"));
		bundle.Entries.Emplace(
			FSoftObjectPath(TEXT("/Game/Textures/T_Icon.T_Icon")),
			FName(TEXT("UMyAsset.IconTexture")));

		return data;
	}

	FSGDynamicTextAssetBundleData MakeTestBundleData()
	{
		FSGDynamicTextAssetBundleData data;

		// Visual bundle with 2 entries
		{
			FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
			bundle.BundleName = FName(TEXT("Visual"));
			bundle.Entries.Emplace(
				FSoftObjectPath(TEXT("/Game/Textures/T_Icon.T_Icon")),
				FName(TEXT("UMyAsset.IconTexture")));
			bundle.Entries.Emplace(
				FSoftObjectPath(TEXT("/Game/Materials/M_Default.M_Default")),
				FName(TEXT("UMyAsset.DefaultMaterial")));
		}

		// Audio bundle with 2 entries
		{
			FSGDynamicTextAssetBundle& bundle = data.Bundles.AddDefaulted_GetRef();
			bundle.BundleName = FName(TEXT("Audio"));
			bundle.Entries.Emplace(
				FSoftObjectPath(TEXT("/Game/Sounds/S_Hit.S_Hit")),
				FName(TEXT("UMyAsset.HitSound")));
			bundle.Entries.Emplace(
				FSoftObjectPath(TEXT("/Game/Sounds/S_Ambient.S_Ambient")),
				FName(TEXT("UMyAsset.AmbientSound")));
		}

		return data;
	}

	FString GetMinimalJsonContent()
	{
		return TEXT("{\n  \"sgdtFormatVersion\": \"1.0.0\"\n}");
	}

	FString GetMinimalXmlContent()
	{
		return TEXT("<DynamicTextAsset>\n    <sgdtFormatVersion>1.0.0</sgdtFormatVersion>\n</DynamicTextAsset>");
	}

	FString GetMinimalYamlContent()
	{
		return TEXT("sgdtFormatVersion: \"1.0.0\"\n");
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

	void VerifyBundleRoundTrip(FAutomationTestBase* Test,
		USGDTADefaultAssetBundleExtender* Extender,
		const FSGDTASerializerFormat& Format,
		const FSGDynamicTextAssetBundleData& Expected,
		FString Content,
		const TCHAR* Context)
	{
		Extender->NotifyPostSerialize(Expected, Content, Format);
		if (Format.GetTypeId() == SGDynamicTextAssetConstants::JSON_SERIALIZER_TYPE_ID)
		{
			Test->TestTrue(FString::Printf(TEXT("[%s] Serialized JSON should contain the bundle key"), Context),
				Content.Contains(ISGDynamicTextAssetSerializer::KEY_SGDT_ASSET_BUNDLES));
		}

		FSGDynamicTextAssetBundleData deserialized;
		if (Test->TestTrue(FString::Printf(TEXT("[%s] Deserialization should succeed"), Context),
			Extender->NotifyPreDeserialize(Content, deserialized, Format)))
		{
			VerifyBundleDataMatches(Test, Expected, deserialized, Context);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDefaultAssetBundleExtender_JsonRoundTrip_SingleAndMultipleBundlesSucceed,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.DefaultAssetBundleExtender.JsonRoundTrip.SingleAndMultipleBundlesSucceed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDefaultAssetBundleExtender_JsonRoundTrip_SingleAndMultipleBundlesSucceed::RunTest(const FString& Parameters)
{
	using namespace SGDTADefaultExtenderTestHelpers;

	USGDTADefaultAssetBundleExtender* extender = CreateExtender();
	const FSGDTASerializerFormat format = JsonFormat();
	VerifyBundleRoundTrip(
		this, extender, format, MakeSingleBundleData(), GetMinimalJsonContent(), TEXT("JSON SingleBundle"));
	VerifyBundleRoundTrip(
		this, extender, format, MakeTestBundleData(), GetMinimalJsonContent(), TEXT("JSON MultipleBundles"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDefaultAssetBundleExtender_JsonRoundTrip_PreservesExistingData,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.DefaultAssetBundleExtender.JsonRoundTrip.PreservesExistingData",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDefaultAssetBundleExtender_JsonRoundTrip_PreservesExistingData::RunTest(const FString& Parameters)
{
	using namespace SGDTADefaultExtenderTestHelpers;

	USGDTADefaultAssetBundleExtender* extender = CreateExtender();
	const FSGDTASerializerFormat format = JsonFormat();
	const FSGDynamicTextAssetBundleData bundleData = MakeSingleBundleData();

	// JSON with extra fields that must survive round-trip
	FString content = TEXT("{\n  \"sgdtFormatVersion\": \"1.0.0\",\n  \"customField\": \"customValue\"\n}");
	extender->NotifyPostSerialize(bundleData, content, format);

	TestTrue(TEXT("Existing field should be preserved"),
		content.Contains(TEXT("customField")));
	TestTrue(TEXT("Existing value should be preserved"),
		content.Contains(TEXT("customValue")));
	TestTrue(TEXT("Bundle block should be added"),
		content.Contains(ISGDynamicTextAssetSerializer::KEY_SGDT_ASSET_BUNDLES));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDefaultAssetBundleExtender_XmlRoundTrip_SingleAndMultipleBundlesSucceed,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.DefaultAssetBundleExtender.XmlRoundTrip.SingleAndMultipleBundlesSucceed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDefaultAssetBundleExtender_XmlRoundTrip_SingleAndMultipleBundlesSucceed::RunTest(const FString& Parameters)
{
	using namespace SGDTADefaultExtenderTestHelpers;

	USGDTADefaultAssetBundleExtender* extender = CreateExtender();
	const FSGDTASerializerFormat format = XmlFormat();
	VerifyBundleRoundTrip(
		this, extender, format, MakeSingleBundleData(), GetMinimalXmlContent(), TEXT("XML SingleBundle"));
	VerifyBundleRoundTrip(
		this, extender, format, MakeTestBundleData(), GetMinimalXmlContent(), TEXT("XML MultipleBundles"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDefaultAssetBundleExtender_XmlRoundTrip_SpecialCharacterEscaping,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.DefaultAssetBundleExtender.XmlRoundTrip.SpecialCharacterEscaping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDefaultAssetBundleExtender_XmlRoundTrip_SpecialCharacterEscaping::RunTest(const FString& Parameters)
{
	using namespace SGDTADefaultExtenderTestHelpers;

	USGDTADefaultAssetBundleExtender* extender = CreateExtender();
	const FSGDTASerializerFormat format = XmlFormat();

	// Bundle data with XML-special characters in asset path
	FSGDynamicTextAssetBundleData original;
	FSGDynamicTextAssetBundle& bundle = original.Bundles.AddDefaulted_GetRef();
	bundle.BundleName = FName(TEXT("Visual"));
	bundle.Entries.Emplace(
		FSoftObjectPath(TEXT("/Game/Assets/T_Icon&Special.T_Icon&Special")),
		FName(TEXT("UMyAsset.SpecialTexture")));

	FString content = GetMinimalXmlContent();
	extender->NotifyPostSerialize(original, content, format);

	// Verify escaped characters are in the XML
	TestTrue(TEXT("Should contain escaped ampersand"), content.Contains(TEXT("&amp;")));

	FSGDynamicTextAssetBundleData deserialized;
	const bool result = extender->NotifyPreDeserialize(content, deserialized, format);
	TestTrue(TEXT("Deserialization should succeed"), result);

	if (!TestTrue(TEXT("Should have at least one bundle"), deserialized.Bundles.Num() > 0))
	{
		return false;
	}

	TestEqual(TEXT("Entry count should match"), deserialized.Bundles[0].Entries.Num(), 1);
	TestEqual(TEXT("Asset path should be unescaped on round-trip"),
		deserialized.Bundles[0].Entries[0].AssetPath.ToString(),
		original.Bundles[0].Entries[0].AssetPath.ToString());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDefaultAssetBundleExtender_YamlRoundTrip_SingleAndMultipleBundlesSucceed,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.DefaultAssetBundleExtender.YamlRoundTrip.SingleAndMultipleBundlesSucceed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDefaultAssetBundleExtender_YamlRoundTrip_SingleAndMultipleBundlesSucceed::RunTest(const FString& Parameters)
{
	using namespace SGDTADefaultExtenderTestHelpers;

	USGDTADefaultAssetBundleExtender* extender = CreateExtender();
	const FSGDTASerializerFormat format = YamlFormat();
	VerifyBundleRoundTrip(
		this, extender, format, MakeSingleBundleData(), GetMinimalYamlContent(), TEXT("YAML SingleBundle"));
	VerifyBundleRoundTrip(
		this, extender, format, MakeTestBundleData(), GetMinimalYamlContent(), TEXT("YAML MultipleBundles"));

	// The extender reads and writes the whole text, so it must keep all digits and the quotes
	FString exactContent = TEXT("data:\n  Number: 2.9999999999999996\n  Title: \"Title:\"\n");
	extender->NotifyPostSerialize(MakeSingleBundleData(), exactContent, format);
	TestTrue(TEXT("[YAML ExactValues] Bundles should be written"),
		exactContent.Contains(ISGDynamicTextAssetSerializer::KEY_SGDT_ASSET_BUNDLES));
	TestTrue(TEXT("[YAML ExactValues] Number should keep all digits"),
		exactContent.Contains(TEXT("Number: 2.9999999999999996\n"), ESearchCase::CaseSensitive));
	TestTrue(TEXT("[YAML ExactValues] Text that ends with a colon should keep its quotes"),
		exactContent.Contains(TEXT("Title: \"Title:\"\n"), ESearchCase::CaseSensitive));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDefaultAssetBundleExtender_Deserialize_NoBundleBlocksAcrossFormatsReturnsFalse,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.DefaultAssetBundleExtender.Deserialize.NoBundleBlocksAcrossFormatsReturnsFalse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDefaultAssetBundleExtender_Deserialize_NoBundleBlocksAcrossFormatsReturnsFalse::RunTest(const FString& Parameters)
{
	using namespace SGDTADefaultExtenderTestHelpers;

	USGDTADefaultAssetBundleExtender* extender = CreateExtender();
	const auto verifyNoBundles = [this, extender](
		const TCHAR* Context,
		FString Content,
		const FSGDTASerializerFormat& Format)
	{
		FSGDynamicTextAssetBundleData outData;
		const bool result = extender->NotifyPreDeserialize(Content, outData, Format);
		TestFalse(
			FString::Printf(TEXT("[%s] Deserialize should return false when no bundles block exists"), Context),
			result);
		TestFalse(
			FString::Printf(TEXT("[%s] Output should not contain bundles"), Context),
			outData.HasBundles());
	};

	verifyNoBundles(TEXT("JSON"), GetMinimalJsonContent(), JsonFormat());
	verifyNoBundles(TEXT("XML"), GetMinimalXmlContent(), XmlFormat());
	verifyNoBundles(TEXT("YAML"), GetMinimalYamlContent(), YamlFormat());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDefaultAssetBundleExtender_Deserialize_InvalidJsonReturnsFalse,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.DefaultAssetBundleExtender.Deserialize.InvalidJsonReturnsFalse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDefaultAssetBundleExtender_Deserialize_InvalidJsonReturnsFalse::RunTest(const FString& Parameters)
{
	using namespace SGDTADefaultExtenderTestHelpers;

	USGDTADefaultAssetBundleExtender* extender = CreateExtender();
	FSGDynamicTextAssetBundleData outData;

	AddExpectedError(TEXT("Failed to parse JSON content"), EAutomationExpectedErrorFlags::Contains, 1);

	FString malformedJson = TEXT("{this is not valid json!!!");
	const bool result = extender->NotifyPreDeserialize(malformedJson, outData, JsonFormat());
	TestFalse(TEXT("Should return false for invalid JSON"), result);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDefaultAssetBundleExtender_Serialize_EmptyBundlesNoOp,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.DefaultAssetBundleExtender.Serialize.EmptyBundlesNoOp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDefaultAssetBundleExtender_Serialize_EmptyBundlesNoOp::RunTest(const FString& Parameters)
{
	using namespace SGDTADefaultExtenderTestHelpers;

	USGDTADefaultAssetBundleExtender* extender = CreateExtender();
	const FSGDynamicTextAssetBundleData emptyData;

	const FString originalContent = GetMinimalJsonContent();
	FString content = originalContent;
	extender->NotifyPostSerialize(emptyData, content, JsonFormat());

	TestEqual(TEXT("Content should be unchanged when no bundles exist"),
		content, originalContent);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDefaultAssetBundleExtender_Serialize_UnrecognizedFormatLogsWarning,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.DefaultAssetBundleExtender.Serialize.UnrecognizedFormatLogsWarning",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDefaultAssetBundleExtender_Serialize_UnrecognizedFormatLogsWarning::RunTest(const FString& Parameters)
{
	using namespace SGDTADefaultExtenderTestHelpers;

	USGDTADefaultAssetBundleExtender* extender = CreateExtender();
	const FSGDynamicTextAssetBundleData bundleData = MakeSingleBundleData();
	const FSGDTASerializerFormat unknownFormat = FSGDTASerializerFormat::FromTypeId(99);

	AddExpectedError(TEXT("Unrecognized format"), EAutomationExpectedErrorFlags::Contains, 1);

	const FString originalContent = GetMinimalJsonContent();
	FString content = originalContent;
	extender->NotifyPostSerialize(bundleData, content, unknownFormat);

	TestEqual(TEXT("Content should be unchanged for unrecognized format"),
		content, originalContent);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FDefaultAssetBundleExtender_Dispatch_UnrecognizedFormatDeserializeReturnsFalse,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Serialization.DefaultAssetBundleExtender.Dispatch.UnrecognizedFormatDeserializeReturnsFalse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FDefaultAssetBundleExtender_Dispatch_UnrecognizedFormatDeserializeReturnsFalse::RunTest(const FString& Parameters)
{
	using namespace SGDTADefaultExtenderTestHelpers;

	USGDTADefaultAssetBundleExtender* extender = CreateExtender();
	FSGDynamicTextAssetBundleData outData;
	const FSGDTASerializerFormat unknownFormat = FSGDTASerializerFormat::FromTypeId(99);

	AddExpectedError(TEXT("Unrecognized format"), EAutomationExpectedErrorFlags::Contains, 1);

	FString unknownContent = GetMinimalJsonContent();
	const bool result = extender->NotifyPreDeserialize(
		unknownContent, outData, unknownFormat);
	TestFalse(TEXT("Should return false for unrecognized format"), result);

	return true;
}
