// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Core/SGDTASerializerFormat.h"
#include "Management/SGDTAFileManager.h"
#include "Serialization/SGDTASerializer.h"
#include "Serialization/SGDTAJsonSerializer.h"

/**
 * Minimal test serializer for testing the registry.
 * Implements ISGDynamicTextAssetSerializer with no-op methods.
 */
class FSGDTATestSerializer : public ISGDynamicTextAssetSerializer
{
public:

	FSGDTATestSerializer() = default;

	// ISGDynamicTextAssetSerializer overrides
	virtual FString GetFileExtension() const override { return TEXT(".dta.test"); }
	virtual FText GetFormatName() const override { return INVTEXT("Test"); }
#if !UE_BUILD_SHIPPING
	virtual FText GetFormatDescription() const override { return FText::GetEmpty(); }
#endif
	virtual FSGDTASerializerFormat GetSerializerFormat() const override { return FSGDTASerializerFormat(99); }
	virtual FSGDynamicTextAssetVersion GetFileFormatVersion() const override { return FSGDynamicTextAssetVersion(1, 0, 0); }

	virtual bool SerializeProvider(const ISGDynamicTextAssetProvider* Provider,
		FString& OutString) const override
	{
		OutString = TEXT("test_serialized");
		return true;
	}

	virtual bool DeserializeProvider(const FString& InString,
		ISGDynamicTextAssetProvider* OutProvider,
		bool& bOutMigrated) const override
	{
		bOutMigrated = false;
		return true;
	}

	virtual bool ValidateStructure(const FString& InString, FString& OutErrorMessage) const override
	{
		return true;
	}

	virtual bool ExtractFileInfo(const FString& InString, FSGDynamicTextAssetFileInfo& OutFileInfo) const override
	{
		OutFileInfo.AssetTypeId.Invalidate();
		OutFileInfo.bIsValid = false;
		return false;
	}
	virtual bool UpdateFieldsInPlace(FString& InOutContents,
		const TMap<FString, FString>& FieldUpdates) const override
	{
		return true;
	}
	virtual FString GetDefaultFileContent(const UClass* DynamicTextAssetClass, const FSGDynamicTextAssetId& Id, const FString& UserFacingId) const override
	{
		return FString();
	}
	// ~ISGDynamicTextAssetSerializer overrides
};

/**
 * Second test serializer with a different extension for multi-registration tests.
 */
class FSGDTATestAltSerializer : public ISGDynamicTextAssetSerializer
{
public:

	FSGDTATestAltSerializer() = default;

	// ISGDynamicTextAssetSerializer overrides
	virtual FString GetFileExtension() const override { return TEXT(".dta.test.alt"); }
	virtual FText GetFormatName() const override { return INVTEXT("Test Alt"); }
#if !UE_BUILD_SHIPPING
	virtual FText GetFormatDescription() const override { return FText::GetEmpty(); }
#endif
	virtual FSGDTASerializerFormat GetSerializerFormat() const override { return FSGDTASerializerFormat(98); }
	virtual FSGDynamicTextAssetVersion GetFileFormatVersion() const override { return FSGDynamicTextAssetVersion(1, 0, 0); }

	virtual bool SerializeProvider(const ISGDynamicTextAssetProvider* Provider,
		FString& OutString) const override
	{
		OutString = TEXT("test_alt_serialized");
		return true;
	}

	virtual bool DeserializeProvider(const FString& InString,
		ISGDynamicTextAssetProvider* OutProvider,
		bool& bOutMigrated) const override
	{
		bOutMigrated = false;
		return true;
	}

	virtual bool ValidateStructure(const FString& InString,
		FString& OutErrorMessage) const override
	{
		return true;
	}

	virtual bool ExtractFileInfo(const FString& InString, FSGDynamicTextAssetFileInfo& OutFileInfo) const override
	{
		OutFileInfo.AssetTypeId.Invalidate();
		OutFileInfo.bIsValid = false;
		return false;
	}
	virtual bool UpdateFieldsInPlace(FString& InOutContents,
		const TMap<FString, FString>& FieldUpdates) const override
	{
		return true;
	}
	virtual FString GetDefaultFileContent(const UClass* DynamicTextAssetClass, const FSGDynamicTextAssetId& Id, const FString& UserFacingId) const override
	{
		return FString();
	}
	// ~ISGDynamicTextAssetSerializer overrides
};

class FSGDTADuplicateFormatTestSerializer : public FSGDTATestSerializer
{
public:

	virtual FString GetFileExtension() const override { return TEXT(".dta.test.dup"); }
	virtual FText GetFormatName() const override { return INVTEXT("Test Duplicate"); }
	virtual FSGDTASerializerFormat GetSerializerFormat() const override { return FSGDTASerializerFormat(99); }
};

class FSGDTAInvalidFormatTestSerializer : public FSGDTATestSerializer
{
public:

	virtual FString GetFileExtension() const override { return TEXT(".dta.test.invalid"); }
	virtual FText GetFormatName() const override { return INVTEXT("Invalid Test"); }
	virtual FSGDTASerializerFormat GetSerializerFormat() const override { return FSGDTASerializerFormat::INVALID; }
};

class FSGDTATestOverwriteSerializer : public FSGDTATestAltSerializer
{
public:

	virtual FString GetFileExtension() const override { return TEXT(".dta.test"); }
	virtual FText GetFormatName() const override { return INVTEXT("Test Overwrite"); }
};

static bool HasSameSerializerRegistryState(
	const TArray<FString>& ExpectedExtensions,
	const TArray<TSharedPtr<ISGDynamicTextAssetSerializer>>& ExpectedSerializers)
{
	TArray<FString> actualExtensions;
	FSGDynamicTextAssetFileManager::GetAllRegisteredExtensions(actualExtensions);
	if (ExpectedExtensions.Num() != actualExtensions.Num())
	{
		return false;
	}

	for (const FString& extension : ExpectedExtensions)
	{
		if (!actualExtensions.Contains(extension))
		{
			return false;
		}
	}

	TArray<TSharedPtr<ISGDynamicTextAssetSerializer>> actualSerializers =
		FSGDynamicTextAssetFileManager::GetAllRegisteredSerializers();
	if (ExpectedSerializers.Num() != actualSerializers.Num())
	{
		return false;
	}

	for (const TSharedPtr<ISGDynamicTextAssetSerializer>& serializer : ExpectedSerializers)
	{
		if (!actualSerializers.Contains(serializer))
		{
			return false;
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerRegistry_JsonRegisteredByDefault,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.SerializerRegistry.JsonRegisteredByDefault",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerRegistry_JsonRegisteredByDefault::RunTest(const FString& Parameters)
{
	TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForExtension(TEXT(".dta.json"));

	TestTrue(TEXT("JSON serializer should be registered by default"), serializer.IsValid());

	if (serializer.IsValid())
	{
		TestEqual(TEXT("JSON serializer format name should be correct"),
			serializer->GetFormatName_String(), FSGDynamicTextAssetJsonSerializer().GetFormatName_String());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerRegistry_RegisterAndFindCustomSerializer,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.SerializerRegistry.RegisterAndFindCustomSerializer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerRegistry_RegisterAndFindCustomSerializer::RunTest(const FString& Parameters)
{
	// Register the test serializer
	FSGDynamicTextAssetFileManager::RegisterSerializer<FSGDTATestSerializer>();

	TSharedPtr<ISGDynamicTextAssetSerializer> found = FSGDynamicTextAssetFileManager::FindSerializerForExtension(TEXT(".dta.test"));
	TestTrue(TEXT("Test serializer should be found after registration"), found.IsValid());

	if (found.IsValid())
	{
		TestEqual(TEXT("Found serializer should have correct format name"),
			found->GetFormatName_String(), FString(TEXT("Test")));
	}

	// Cleanup
	FSGDynamicTextAssetFileManager::UnregisterSerializer<FSGDTATestSerializer>();

	TSharedPtr<ISGDynamicTextAssetSerializer> afterUnregister = FSGDynamicTextAssetFileManager::FindSerializerForExtension(TEXT(".dta.test"));
	TestFalse(TEXT("Test serializer should not be found after unregistration"), afterUnregister.IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerRegistry_FindSerializerForFile_DoubleExtension,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.SerializerRegistry.FindSerializerForFile.DoubleExtension",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerRegistry_FindSerializerForFile_DoubleExtension::RunTest(const FString& Parameters)
{
	TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForFile(
		TEXT("Content/SGDynamicTextAssets/WeaponData/excalibur.dta.json"));

	TestTrue(TEXT("Should find JSON serializer for .dta.json file path"), serializer.IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerRegistry_FindSerializerForExtension_CaseInsensitive,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.SerializerRegistry.FindSerializerForExtension.CaseInsensitive",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerRegistry_FindSerializerForExtension_CaseInsensitive::RunTest(const FString& Parameters)
{
	TSharedPtr<ISGDynamicTextAssetSerializer> lower = FSGDynamicTextAssetFileManager::FindSerializerForExtension(TEXT(".dta.json"));
	TSharedPtr<ISGDynamicTextAssetSerializer> upper = FSGDynamicTextAssetFileManager::FindSerializerForExtension(TEXT(".DTA.JSON"));

	TestTrue(TEXT("Should find serializer with lowercase extension"), lower.IsValid());
	TestTrue(TEXT("Should find serializer with uppercase extension"), upper.IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerRegistry_FindUnknownExtension_ReturnsNull,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.SerializerRegistry.FindUnknownExtension.ReturnsNull",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerRegistry_FindUnknownExtension_ReturnsNull::RunTest(const FString& Parameters)
{
	TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForExtension(TEXT("dta.xml"));

	TestFalse(TEXT("Should not find serializer for unregistered extension"), serializer.IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerRegistry_GetAllRegisteredExtensions,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.SerializerRegistry.GetAllRegisteredExtensions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerRegistry_GetAllRegisteredExtensions::RunTest(const FString& Parameters)
{
	TArray<FString> extensions;
	FSGDynamicTextAssetFileManager::GetAllRegisteredExtensions(extensions);

	TestTrue(TEXT("Should have at least one registered extension"), extensions.Num() >= 1);

	bool bFoundJson = false;
	for (const FString& ext : extensions)
	{
		if (ext.Equals(TEXT(".dta.json"), ESearchCase::IgnoreCase))
		{
			bFoundJson = true;
			break;
		}
	}
	TestTrue(TEXT("ddo.json should be in the registered extensions list"), bFoundJson);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerRegistry_MultipleSerializers_IndependentLookup,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.SerializerRegistry.MultipleSerializers.IndependentLookup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerRegistry_MultipleSerializers_IndependentLookup::RunTest(const FString& Parameters)
{
	// Register two custom test serializers
	FSGDynamicTextAssetFileManager::RegisterSerializer<FSGDTATestSerializer>();
	FSGDynamicTextAssetFileManager::RegisterSerializer<FSGDTATestAltSerializer>();

	TSharedPtr<ISGDynamicTextAssetSerializer> test = FSGDynamicTextAssetFileManager::FindSerializerForExtension(TEXT(".dta.test"));
	TSharedPtr<ISGDynamicTextAssetSerializer> alt = FSGDynamicTextAssetFileManager::FindSerializerForExtension(TEXT(".dta.test.alt"));
	TSharedPtr<ISGDynamicTextAssetSerializer> json = FSGDynamicTextAssetFileManager::FindSerializerForExtension(TEXT(".dta.json"));

	TestTrue(TEXT("Test serializer should be found"), test.IsValid());
	TestTrue(TEXT("Test Alt serializer should be found"), alt.IsValid());
	TestTrue(TEXT("JSON serializer should still be found"), json.IsValid());

	if (test.IsValid() && alt.IsValid())
	{
		TestNotEqual(TEXT("Test and Test Alt should be different serializers"),
			test->GetFormatName_String(), alt->GetFormatName_String());
	}

	// Cleanup
	FSGDynamicTextAssetFileManager::UnregisterSerializer<FSGDTATestSerializer>();
	FSGDynamicTextAssetFileManager::UnregisterSerializer<FSGDTATestAltSerializer>();

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerRegistry_DuplicateFormat_RejectedWithoutCrash,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.SerializerRegistry.DuplicateFormat.RejectedWithoutCrash",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerRegistry_DuplicateFormat_RejectedWithoutCrash::RunTest(const FString& Parameters)
{
	TArray<FString> originalExtensions;
	FSGDynamicTextAssetFileManager::GetAllRegisteredExtensions(originalExtensions);
	TArray<TSharedPtr<ISGDynamicTextAssetSerializer>> originalSerializers =
		FSGDynamicTextAssetFileManager::GetAllRegisteredSerializers();

	const bool bOriginalRegistered = FSGDynamicTextAssetFileManager::RegisterSerializer<FSGDTATestSerializer>();
	TestTrue(TEXT("Original format 99 serializer should register"), bOriginalRegistered);

	TArray<FString> registeredExtensions;
	FSGDynamicTextAssetFileManager::GetAllRegisteredExtensions(registeredExtensions);
	TArray<TSharedPtr<ISGDynamicTextAssetSerializer>> registeredSerializers =
		FSGDynamicTextAssetFileManager::GetAllRegisteredSerializers();
	TSharedPtr<ISGDynamicTextAssetSerializer> originalFormatSerializer =
		FSGDynamicTextAssetFileManager::FindSerializerForFormat(FSGDTASerializerFormat(99));

	AddExpectedError(
		TEXT("Format(99) is already registered by serializer(Test); rejecting serializer(Test Duplicate)"),
		EAutomationExpectedErrorFlags::Contains,
		1,
		false /* IsRegex */);
	const bool bDuplicateRegistered = FSGDynamicTextAssetFileManager::RegisterSerializer<FSGDTADuplicateFormatTestSerializer>();
	TestFalse(TEXT("Duplicate format 99 serializer should be rejected"), bDuplicateRegistered);
	TestFalse(
		TEXT("Rejected duplicate extension should not be registered"),
		FSGDynamicTextAssetFileManager::FindSerializerForExtension(TEXT(".dta.test.dup")).IsValid());
	TestTrue(
		TEXT("Format 99 should still resolve to the original serializer"),
		FSGDynamicTextAssetFileManager::FindSerializerForFormat(FSGDTASerializerFormat(99)) == originalFormatSerializer);
	TestTrue(
		TEXT("Duplicate rejection should leave both registry maps unchanged"),
		HasSameSerializerRegistryState(registeredExtensions, registeredSerializers));

	FSGDynamicTextAssetFileManager::UnregisterSerializer<FSGDTADuplicateFormatTestSerializer>();
	FSGDynamicTextAssetFileManager::UnregisterSerializer<FSGDTATestSerializer>();
	TestTrue(
		TEXT("Duplicate test cleanup should restore the original registry"),
		HasSameSerializerRegistryState(originalExtensions, originalSerializers));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerRegistry_InvalidFormat_Rejected,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.SerializerRegistry.InvalidFormat.Rejected",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerRegistry_InvalidFormat_Rejected::RunTest(const FString& Parameters)
{
	TArray<FString> originalExtensions;
	FSGDynamicTextAssetFileManager::GetAllRegisteredExtensions(originalExtensions);
	TArray<TSharedPtr<ISGDynamicTextAssetSerializer>> originalSerializers =
		FSGDynamicTextAssetFileManager::GetAllRegisteredSerializers();
	TSharedPtr<ISGDynamicTextAssetSerializer> originalInvalidFormatSerializer =
		FSGDynamicTextAssetFileManager::FindSerializerForFormat(FSGDTASerializerFormat::INVALID);

	AddExpectedError(
		TEXT("Serializer(Invalid Test) returned invalid format Format(0)"),
		EAutomationExpectedErrorFlags::Contains,
		1,
		false /* IsRegex */);
	const bool bInvalidRegistered = FSGDynamicTextAssetFileManager::RegisterSerializer<FSGDTAInvalidFormatTestSerializer>();
	TestFalse(TEXT("Invalid format 0 serializer should be rejected"), bInvalidRegistered);
	TestFalse(
		TEXT("Rejected invalid-format extension should not be registered"),
		FSGDynamicTextAssetFileManager::FindSerializerForExtension(TEXT(".dta.test.invalid")).IsValid());
	TestTrue(
		TEXT("Invalid format lookup should be unchanged"),
		FSGDynamicTextAssetFileManager::FindSerializerForFormat(FSGDTASerializerFormat::INVALID) == originalInvalidFormatSerializer);
	TestTrue(
		TEXT("Invalid format rejection should leave both registry maps unchanged"),
		HasSameSerializerRegistryState(originalExtensions, originalSerializers));

	FSGDynamicTextAssetFileManager::UnregisterSerializer<FSGDTAInvalidFormatTestSerializer>();
	TestTrue(
		TEXT("Invalid-format test cleanup should leave the registry unchanged"),
		HasSameSerializerRegistryState(originalExtensions, originalSerializers));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSerializerRegistry_ExtensionOverwrite_RemovesDisplacedFormat,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.SerializerRegistry.ExtensionOverwrite.RemovesDisplacedFormat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSerializerRegistry_ExtensionOverwrite_RemovesDisplacedFormat::RunTest(const FString& Parameters)
{
	TArray<FString> originalExtensions;
	FSGDynamicTextAssetFileManager::GetAllRegisteredExtensions(originalExtensions);
	TArray<TSharedPtr<ISGDynamicTextAssetSerializer>> originalSerializers =
		FSGDynamicTextAssetFileManager::GetAllRegisteredSerializers();

	const bool bOriginalRegistered = FSGDynamicTextAssetFileManager::RegisterSerializer<FSGDTATestSerializer>();
	TestTrue(TEXT("Original format 99 serializer should register"), bOriginalRegistered);
	TSharedPtr<ISGDynamicTextAssetSerializer> displacedSerializer =
		FSGDynamicTextAssetFileManager::FindSerializerForExtension(TEXT(".dta.test"));

	AddExpectedMessage(
		TEXT("Overwriting existing serializer for extension '.dta.test'"),
		ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains,
		1,
		false /* IsRegex */);
	const bool bReplacementRegistered = FSGDynamicTextAssetFileManager::RegisterSerializer<FSGDTATestOverwriteSerializer>();
	TestTrue(TEXT("Format 98 serializer should replace the existing extension"), bReplacementRegistered);

	TSharedPtr<ISGDynamicTextAssetSerializer> replacementSerializer =
		FSGDynamicTextAssetFileManager::FindSerializerForExtension(TEXT(".dta.test"));
	TestFalse(
		TEXT("Displaced format 99 should no longer be registered"),
		FSGDynamicTextAssetFileManager::FindSerializerForFormat(FSGDTASerializerFormat(99)).IsValid());
	TestTrue(
		TEXT("Format 98 should resolve to the replacement serializer"),
		FSGDynamicTextAssetFileManager::FindSerializerForFormat(FSGDTASerializerFormat(98)) == replacementSerializer);
	TArray<TSharedPtr<ISGDynamicTextAssetSerializer>> registeredSerializers =
		FSGDynamicTextAssetFileManager::GetAllRegisteredSerializers();
	TestFalse(
		TEXT("Displaced serializer should no longer appear in the registered serializer list"),
		registeredSerializers.Contains(displacedSerializer));

	FSGDynamicTextAssetFileManager::UnregisterSerializer<FSGDTATestOverwriteSerializer>();
	TestFalse(
		TEXT("Unregistering the replacement should remove format 98"),
		FSGDynamicTextAssetFileManager::FindSerializerForFormat(FSGDTASerializerFormat(98)).IsValid());

	const bool bOriginalReregistered = FSGDynamicTextAssetFileManager::RegisterSerializer<FSGDTATestSerializer>();
	TestTrue(TEXT("Original format 99 serializer should re-register after replacement is unregistered"), bOriginalReregistered);
	TestTrue(
		TEXT("Format 99 should resolve to the re-registered original serializer"),
		FSGDynamicTextAssetFileManager::FindSerializerForFormat(FSGDTASerializerFormat(99)).IsValid());

	FSGDynamicTextAssetFileManager::UnregisterSerializer<FSGDTATestSerializer>();
	TestTrue(
		TEXT("Overwrite test cleanup should restore the original registry"),
		HasSameSerializerRegistryState(originalExtensions, originalSerializers));

	return true;
}
