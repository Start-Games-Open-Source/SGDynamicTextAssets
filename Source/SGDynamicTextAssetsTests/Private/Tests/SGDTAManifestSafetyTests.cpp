// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Core/SGDTAClassId.h"
#include "Core/SGDynamicTextAsset.h"
#include "Core/SGDynamicTextAssetTypeId.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Management/SGDTAExtenderManifest.h"
#include "Management/SGDTASerializerExtenderRegistry.h"
#include "Management/SGDTATypeManifest.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/AssetBundleExtenders/SGDTADefaultAssetBundleExtender.h"
#include "Statics/SGDTAConstants.h"
#include "Tests/SGDTAManifestTestScope.h"

namespace SGDTAManifestSafetyTestUtils
{
	/** Name of a class that does not exist. */
	constexpr const TCHAR* MISSING_CLASS_NAME = TEXT("SGDTAMissingTestClass");

	/** One way in which a manifest file exists but cannot be used. */
	struct FUnusableCase
	{
		const TCHAR* Name = nullptr;
		const TCHAR* TextBeforeJson = nullptr;
		bool bHasWrongSchema = false;
		int32 VersionOffset = 0;
	};

	/** Returns the text of an extender manifest with one entry for the default bundle extender and one field that the plugin does not know. */
	FString MakeExtenderManifestText(const FString& Schema, int32 Version)
	{
		return FString::Printf(
			TEXT("{ \"schema\": \"%s\", \"version\": %d, \"addedLater\": \"keep\", \"framework\": \"%s\", \"extenders\": [ { \"extenderId\": \"%s\", \"className\": \"%s\", \"classPath\": \"%s\" } ] }"),
			*Schema, Version, *SGDynamicTextAssetConstants::ASSET_BUNDLE_EXTENDER_FRAMEWORK_KEY.ToString(),
			*FSGDTAClassId::NewGeneratedId().ToString(), *USGDTADefaultAssetBundleExtender::StaticClass()->GetName(),
			*USGDTADefaultAssetBundleExtender::StaticClass()->GetPathName());
	}

	/** Writes a text file, and creates its folder if needed. */
	bool WriteText(const FString& FilePath, const FString& Text)
	{
		return FFileHelper::SaveStringToFile(Text, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}

	/** Returns the bytes of a file, or none if it cannot be read. */
	TArray<uint8> ReadBytes(const FString& FilePath)
	{
		TArray<uint8> bytes;
		if (!FFileHelper::LoadFileToArray(bytes, *FilePath))
		{
			bytes.Reset();
		}
		return bytes;
	}
}

/**
 * Test: a type or extender manifest that exists but cannot be used keeps its bytes, gives no new TypeId or ClassId, and is reported once with its path
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTAManifestSafety_UnusableFileIsNeverOverwritten,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.ManifestSafety.UnusableFileIsNeverOverwritten",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAManifestSafety_UnusableFileIsNeverOverwritten::RunTest(const FString& Parameters)
{
	using namespace SGDTAManifestSafetyTestUtils;

	FSGDTAManifestTestScope scope(TEXT("UnusableFile"));
	USGDynamicTextAssetRegistry* registry = scope.GetRegistry();
	if (!TestNotNull(TEXT("Registry should exist"), registry))
	{
		return false;
	}

	const TArray<FUnusableCase> cases =
	{
		{ TEXT("BrokenJson"), TEXT("<<<<<<< HEAD\n"), false, 0 },
		{ TEXT("WrongSchema"), TEXT(""), true, 0 },
		{ TEXT("NewerVersion"), TEXT(""), false, 1 }
	};

	// The extender registry also warns once per file that did not load. That Warning has the path too, so it is declared
	// before the paths: the first declaration that fits takes a message.
	AddExpectedErrorPlain(TEXT("Failed to load manifest from"), EAutomationExpectedErrorFlags::Contains, cases.Num());

	for (const FUnusableCase& testCase : cases)
	{
		scope.ForgetManifests();

		const FString caseName = testCase.Name;
		const FString typeFilePath = scope.MakeTypeManifestPath(caseName / TEXT("TypeManifests"));
		const FString extenderFilePath = scope.MakePath(caseName / TEXT("SerializerExtenders") / TEXT("DTA_")
			+ SGDynamicTextAssetConstants::ASSET_BUNDLE_EXTENDER_FRAMEWORK_KEY.ToString() + TEXT("_Extenders") + SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);

		const FString wrongSchema = TEXT("some_other_schema");
		const FString typeText = testCase.TextBeforeJson + FSGDTAManifestTestScope::MakeTypeManifestText(
			USGDynamicTextAsset::StaticClass()->GetName(),
			testCase.bHasWrongSchema ? wrongSchema : FSGDynamicTextAssetTypeManifest::VALUE_SCHEMA,
			FSGDynamicTextAssetTypeManifest::MANIFEST_VERSION + testCase.VersionOffset);
		const FString extenderText = testCase.TextBeforeJson + MakeExtenderManifestText(
			testCase.bHasWrongSchema ? wrongSchema : FSGDTAExtenderManifest::VALUE_SCHEMA,
			FSGDTAExtenderManifest::MANIFEST_VERSION + testCase.VersionOffset);
		if (!TestTrue(caseName + TEXT(": setup should write the type manifest"), WriteText(typeFilePath, typeText))
			|| !TestTrue(caseName + TEXT(": setup should write the extender manifest"), WriteText(extenderFilePath, extenderText)))
		{
			return false;
		}
		const TArray<uint8> typeBytes = ReadBytes(typeFilePath);
		const TArray<uint8> extenderBytes = ReadBytes(extenderFilePath);

		// One Error per file, also after a second sync
		AddExpectedErrorPlain(typeFilePath, EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedErrorPlain(extenderFilePath, EAutomationExpectedErrorFlags::Contains, 1);

		scope.SyncTypeManifests(FPaths::GetPath(typeFilePath));
		scope.SyncTypeManifests(FPaths::GetPath(typeFilePath));
		scope.LoadExtenderManifests(FPaths::GetPath(extenderFilePath));

		TestTrue(caseName + TEXT(": the type manifest should keep its bytes"), ReadBytes(typeFilePath) == typeBytes);
		TestTrue(caseName + TEXT(": the extender manifest should keep its bytes"), ReadBytes(extenderFilePath) == extenderBytes);
		TestFalse(caseName + TEXT(": the root class should get no TypeId"),
			registry->GetTypeIdForClass(USGDynamicTextAsset::StaticClass()).IsValid());
		TestFalse(caseName + TEXT(": the default bundle extender should get no ClassId"),
			registry->GetExtenderRegistry().FindExtenderIdByClass(USGDTADefaultAssetBundleExtender::StaticClass()).IsValid());

		// Saving the manifests directly must not write either, whoever asks for it
		const FSGDynamicTextAssetTypeManifest* typeManifest = registry->GetManifestForRootClass(USGDynamicTextAsset::StaticClass());
		if (TestNotNull(caseName + TEXT(": the type manifest should exist in memory"), typeManifest))
		{
			TestEqual(caseName + TEXT(": the type manifest should have no entries"), typeManifest->Num(), 0);
			TestFalse(caseName + TEXT(": saving the type manifest should be refused"), typeManifest->SaveToFile(typeFilePath));
			TestTrue(caseName + TEXT(": the refused save should keep the bytes of the type manifest"), ReadBytes(typeFilePath) == typeBytes);
		}

		const TSharedPtr<FSGDTAExtenderManifest> extenderManifest = registry->GetExtenderRegistry().GetManifest(
			SGDynamicTextAssetConstants::ASSET_BUNDLE_EXTENDER_FRAMEWORK_KEY);
		if (TestTrue(caseName + TEXT(": the extender manifest should exist in memory"), extenderManifest.IsValid()))
		{
			TestEqual(caseName + TEXT(": the extender manifest should have no entries"), extenderManifest->Num(), 0);
			TestFalse(caseName + TEXT(": saving the extender manifest should be refused"), extenderManifest->SaveToFile(extenderFilePath));
			TestTrue(caseName + TEXT(": the refused save should keep the bytes of the extender manifest"), ReadBytes(extenderFilePath) == extenderBytes);
		}
	}

	return true;
}

/**
 * Test: TypeIds that could not be saved stay the same in the next sync and are written by the next save that works, and a process that may not save writes nothing
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTAManifestSafety_FailedSaveKeepsTypeIds,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.ManifestSafety.FailedSaveKeepsTypeIds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTAManifestSafety_FailedSaveKeepsTypeIds::RunTest(const FString& Parameters)
{
	using namespace SGDTAManifestSafetyTestUtils;

	FSGDTAManifestTestScope scope(TEXT("FailedSave"));
	USGDynamicTextAssetRegistry* registry = scope.GetRegistry();
	if (!TestNotNull(TEXT("Registry should exist"), registry))
	{
		return false;
	}

	const UClass* rootClass = USGDynamicTextAsset::StaticClass();

	// A read-only manifest that has no entry for any class of the project
	const FString filePath = scope.MakeTypeManifestPath(TEXT("ReadOnly"));
	const FString directory = FPaths::GetPath(filePath);
	IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
	if (!TestTrue(TEXT("Setup should write the manifest"), WriteText(filePath, FSGDTAManifestTestScope::MakeTypeManifestText(MISSING_CLASS_NAME)))
		|| !TestTrue(TEXT("Setup should make the manifest read-only"), platformFile.SetReadOnly(*filePath, true)))
	{
		return false;
	}
	const TArray<uint8> readOnlyBytes = ReadBytes(filePath);

	// One Error per failed save. After the file name it lists the classes, so the root class is named again.
	AddExpectedError(TEXT("Failed to write manifest to '.*_TypeManifest\\.json'.*SGDynamicTextAsset"), EAutomationExpectedErrorFlags::Contains, 2);

	scope.SyncTypeManifests(directory);
	const FSGDynamicTextAssetTypeId rootTypeId = registry->GetTypeIdForClass(rootClass);
	const TMap<TWeakObjectPtr<const UClass>, FSGDynamicTextAssetTypeId> classTypeIds = scope.CopyClassTypeIds();
	TestTrue(TEXT("The root class should get a TypeId although the save failed"), rootTypeId.IsValid());

	scope.SyncTypeManifests(directory);
	TestTrue(TEXT("A second sync should return the same TypeId for the root class"), registry->GetTypeIdForClass(rootClass) == rootTypeId);
	TestTrue(TEXT("A second sync should return the same TypeId for every class"), scope.CopyClassTypeIds().OrderIndependentCompareEqual(classTypeIds));
	TestTrue(TEXT("The read-only manifest should keep its bytes"), ReadBytes(filePath) == readOnlyBytes);

	// The next save that works writes the same TypeIds
	TestTrue(TEXT("The read-only flag should be removed"), platformFile.SetReadOnly(*filePath, false));
	scope.SyncTypeManifests(directory);

	FSGDynamicTextAssetTypeManifest savedManifest;
	if (TestTrue(TEXT("The saved manifest should load"), savedManifest.LoadFromFile(filePath)))
	{
		TestTrue(TEXT("The saved manifest should have the root TypeId of this session"), savedManifest.GetRootTypeId() == rootTypeId);
		TestNotNull(TEXT("The saved manifest should keep the entry that it had"), savedManifest.FindByClassName(MISSING_CLASS_NAME));
		for (const TPair<TWeakObjectPtr<const UClass>, FSGDynamicTextAssetTypeId>& pair : classTypeIds)
		{
			TestNotNull(FString::Printf(TEXT("The saved manifest should have the TypeId of %s"), *GetNameSafe(pair.Key.Get())),
				savedManifest.FindByTypeId(pair.Value));
		}
	}

	// A process that may not save: the classes get TypeIds in memory, and neither a file nor a folder is created
	AddExpectedErrorPlain(TEXT("Manifest not found at"), EAutomationExpectedErrorFlags::Contains, 0);
	scope.ForgetManifests();
	scope.SetCanSaveManifests(false);
	const FString memoryOnlyDirectory = scope.MakePath(TEXT("MemoryOnly"));

	scope.SyncTypeManifests(memoryOnlyDirectory / TEXT("TypeManifests"));
	const FSGDynamicTextAssetTypeId memoryOnlyTypeId = registry->GetTypeIdForClass(rootClass);
	TestTrue(TEXT("The root class should get a TypeId in a process that may not save"), memoryOnlyTypeId.IsValid());

	scope.SyncTypeManifests(memoryOnlyDirectory / TEXT("TypeManifests"));
	TestTrue(TEXT("A second sync should return the same TypeId in a process that may not save"), registry->GetTypeIdForClass(rootClass) == memoryOnlyTypeId);

	scope.LoadExtenderManifests(memoryOnlyDirectory / TEXT("SerializerExtenders"));
	TestFalse(TEXT("A process that may not save should create no manifest and no folder"), IFileManager::Get().DirectoryExists(*memoryOnlyDirectory));

	return true;
}
