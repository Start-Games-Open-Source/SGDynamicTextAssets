// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Management/SGDTAFileManager.h"
#include "Management/SGDTACookManifest.h"
#include "Statics/SGDTAConstants.h"
#include "Serialization/SGDTABinarySerializer.h"
#include "Core/SGDynamicTextAsset.h"
#include "Tests/SGDynamicTextAssetUnitTest.h"
#include "Serialization/SGDTABinaryEncodeParams.h"
#include "Serialization/SGDTAJsonSerializer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_SanitizeUserFacingId_FilenameCharacters,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.SanitizeUserFacingId.FilenameCharacters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_SanitizeUserFacingId_FilenameCharacters::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Spaces become underscores"),
		FSGDynamicTextAssetFileManager::SanitizeUserFacingId(TEXT("My Sword Item")), TEXT("My_Sword_Item"));
	TestEqual(TEXT("Each invalid filename character becomes one underscore"),
		FSGDynamicTextAssetFileManager::SanitizeUserFacingId(TEXT("Test/:*?\"<>|\\End")), TEXT("Test_________End"));
	TestEqual(TEXT("A clean identifier is unchanged"),
		FSGDynamicTextAssetFileManager::SanitizeUserFacingId(TEXT("ValidIdentifier_123")), TEXT("ValidIdentifier_123"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_ExtractUserFacingIdFromPath_FilenamesAndDirectories,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.ExtractUserFacingIdFromPath.FilenamesAndDirectories",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_ExtractUserFacingIdFromPath_FilenamesAndDirectories::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("JSON filename"), FSGDynamicTextAssetFileManager::ExtractUserFacingIdFromPath(TEXT("excalibur.dta.json")), TEXT("excalibur"));
	TestEqual(TEXT("Binary filename"), FSGDynamicTextAssetFileManager::ExtractUserFacingIdFromPath(TEXT("longbow.dta.bin")), TEXT("longbow"));
	TestEqual(TEXT("Filename inside a directory"), FSGDynamicTextAssetFileManager::ExtractUserFacingIdFromPath(
		TEXT("C:/Project/Content/SGDynamicTextAssets/WeaponData/sword_of_power.dta.json")), TEXT("sword_of_power"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_IsDynamicTextAssetFile_RecognizesExtensions,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.IsDynamicTextAssetFile.RecognizesExtensions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_IsDynamicTextAssetFile_RecognizesExtensions::RunTest(const FString& Parameters)
{
	TestTrue(TEXT(".dta.json should be valid"), FSGDynamicTextAssetFileManager::IsDynamicTextAssetFile(TEXT("test.dta.json")));
	TestTrue(TEXT(".dta.bin should be valid"), FSGDynamicTextAssetFileManager::IsDynamicTextAssetFile(TEXT("test.dta.bin")));
	TestTrue(TEXT("Full path with .dta.json should be valid"), FSGDynamicTextAssetFileManager::IsDynamicTextAssetFile(TEXT("C:/Content/test.dta.json")));
	TestTrue(TEXT("Full path with .dta.bin should be valid"), FSGDynamicTextAssetFileManager::IsDynamicTextAssetFile(TEXT("C:/Content/test.dta.bin")));

	TestFalse(TEXT(".json should be invalid (not .dta.json)"), FSGDynamicTextAssetFileManager::IsDynamicTextAssetFile(TEXT("test.json")));
	TestFalse(TEXT(".bin should be invalid (not .dta.bin)"), FSGDynamicTextAssetFileManager::IsDynamicTextAssetFile(TEXT("test.bin")));
	TestFalse(TEXT(".txt should be invalid"), FSGDynamicTextAssetFileManager::IsDynamicTextAssetFile(TEXT("test.txt")));
	TestFalse(TEXT("Empty string should be invalid"), FSGDynamicTextAssetFileManager::IsDynamicTextAssetFile(TEXT("")));
	TestFalse(TEXT(".dta alone should be invalid"), FSGDynamicTextAssetFileManager::IsDynamicTextAssetFile(TEXT("test.dta")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_GetDynamicTextAssetsRootPath_ContainsExpectedDir,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.GetDynamicTextAssetsRootPath.ContainsExpectedDir",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_GetDynamicTextAssetsRootPath_ContainsExpectedDir::RunTest(const FString& Parameters)
{
	FString rootPath = FSGDynamicTextAssetFileManager::GetDynamicTextAssetsRootPath();

	TestTrue(TEXT("Root path should contain SGDynamicTextAssets"), rootPath.Contains(TEXT("SGDynamicTextAssets")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_BuildFilePath_UsesIdAndExtension,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.BuildFilePath.UsesIdAndExtension",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_BuildFilePath_UsesIdAndExtension::RunTest(const FString& Parameters)
{
	const FString jsonPath = FSGDynamicTextAssetFileManager::BuildFilePath(nullptr, TEXT("test_item"), SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
	const FString binaryPath = FSGDynamicTextAssetFileManager::BuildFilePath(nullptr, TEXT("test_item"), SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
	const FString classPath = FSGDynamicTextAssetFileManager::BuildFilePath(USGDynamicTextAsset::StaticClass(), TEXT("my_data_object"), SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);
	TestEqual(TEXT("JSON filename without a class"), FPaths::GetCleanFilename(jsonPath), TEXT("test_item.dta.json"));
	TestEqual(TEXT("Binary filename without a class"), FPaths::GetCleanFilename(binaryPath), TEXT("test_item.dta.bin"));
	TestEqual(TEXT("JSON filename with the base class"), FPaths::GetCleanFilename(classPath), TEXT("my_data_object.dta.json"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_ReadRawFileContents_EmptyPath,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.ReadRawFileContents.EmptyPath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_ReadRawFileContents_EmptyPath::RunTest(const FString& Parameters)
{
	FString outContents;

	AddExpectedError("Inputted EMPTY FilePath");
	bool result = FSGDynamicTextAssetFileManager::ReadRawFileContents(TEXT(""), outContents);

	TestFalse(TEXT("Empty file path should return false"), result);
	TestTrue(TEXT("Output should be empty"), outContents.IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_ReadRawFileContents_NonExistentFile,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.ReadRawFileContents.NonExistentFile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_ReadRawFileContents_NonExistentFile::RunTest(const FString& Parameters)
{
	FString outContents;
	FString nonExistentPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Tests"), TEXT("does_not_exist_12345.dta.json"));

	AddExpectedError("Failed to read file at FilePath");
	bool result = FSGDynamicTextAssetFileManager::ReadRawFileContents(nonExistentPath, outContents);

	TestFalse(TEXT("Non-existent file should return false"), result);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_ReadRawFileContents_JsonFile,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.ReadRawFileContents.JsonFile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_ReadRawFileContents_JsonFile::RunTest(const FString& Parameters)
{
	// Create a temp JSON file
	FString testDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Tests"));
	FString testFilePath = FPaths::Combine(testDir, TEXT("test_read_json.dta.json"));
	FString expectedContents = FString::Printf(TEXT("{\"%s\":{\"%s\":\"TestClass\",\"%s\":\"00000000-0000-0000-0000-000000000001\",\"%s\":\"1.0.0\"},\"%s\":{}}"),
		*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
		*ISGDynamicTextAssetSerializer::KEY_TYPE,
		*ISGDynamicTextAssetSerializer::KEY_ID,
		*ISGDynamicTextAssetSerializer::KEY_VERSION,
		*ISGDynamicTextAssetSerializer::KEY_DATA);

	// Ensure directory exists
	IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
	platformFile.CreateDirectoryTree(*testDir);

	// Write the test file
	bool writeSuccess = FFileHelper::SaveStringToFile(expectedContents, *testFilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	TestTrue(TEXT("Should be able to write temp JSON file"), writeSuccess);

	if (writeSuccess)
	{
		// Read it back via ReadRawFileContents
		FString outContents;
		bool readSuccess = FSGDynamicTextAssetFileManager::ReadRawFileContents(testFilePath, outContents);

		TestTrue(TEXT("ReadRawFileContents should succeed for JSON file"), readSuccess);
		TestEqual(TEXT("Contents should match what was written"), outContents, expectedContents);

		// Clean up
		platformFile.DeleteFile(*testFilePath);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_ReadRawFileContents_BinaryRoundtrip,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.ReadRawFileContents.BinaryRoundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_ReadRawFileContents_BinaryRoundtrip::RunTest(const FString& Parameters)
{
	// This test validates binary-aware reading:
	// 1. Create a known JSON string
	// 2. Use FSGDynamicTextAssetBinarySerializer::StringToBinary() to convert to binary
	// 3. Use FSGDynamicTextAssetBinarySerializer::WriteBinaryFile() to write to temp file
	// 4. Call ReadRawFileContents() on that temp file
	// 5. Verify the output JSON matches the original

	FString testDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Tests"));
	FString testFilePath = FPaths::Combine(testDir, TEXT("test_binary_roundtrip.dta.bin"));
	FSGDynamicTextAssetId testId = FSGDynamicTextAssetId::NewGeneratedId();
	FString originalJson = FString::Printf(
		TEXT("{\"%s\":{\"%s\":\"TestBinaryClass\",\"%s\":\"%s\",\"%s\":\"1.0.0\"},\"%s\":{\"value\":42}}"),
		*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
		*ISGDynamicTextAssetSerializer::KEY_TYPE,
		*ISGDynamicTextAssetSerializer::KEY_ID,
		*testId.ToString(),
		*ISGDynamicTextAssetSerializer::KEY_VERSION,
		*ISGDynamicTextAssetSerializer::KEY_DATA
	);

	// Ensure directory exists
	IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
	platformFile.CreateDirectoryTree(*testDir);

	// Step 1: Convert JSON to binary
	FSGDTABinaryEncodeParams encodeParams;
	encodeParams.Id = testId;
	encodeParams.SerializerFormat = FSGDynamicTextAssetJsonSerializer::FORMAT;

	TArray<uint8> binaryData;
	bool convertSuccess = FSGDynamicTextAssetBinarySerializer::StringToBinary(originalJson, encodeParams, binaryData);
	TestTrue(TEXT("StringToBinary should succeed"), convertSuccess);

	if (convertSuccess)
	{
		// Step 2: Write binary to temp file
		bool writeSuccess = FSGDynamicTextAssetBinarySerializer::WriteBinaryFile(testFilePath, binaryData);
		TestTrue(TEXT("WriteBinaryFile should succeed"), writeSuccess);

		if (writeSuccess)
		{
			// Step 3: Read it back via ReadRawFileContents (which should detect .dta.bin and decompress)
			FString outContents;
			bool readSuccess = FSGDynamicTextAssetFileManager::ReadRawFileContents(testFilePath, outContents);

			TestTrue(TEXT("ReadRawFileContents should succeed for binary file"), readSuccess);
			TestEqual(TEXT("Decompressed JSON should match original"), outContents, originalJson);

			// Clean up
			platformFile.DeleteFile(*testFilePath);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_GetCookedDynamicTextAssetsRootPath_ExactFolderName,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.GetCookedDynamicTextAssetsRootPath.ExactFolderName",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_GetCookedDynamicTextAssetsRootPath_ExactFolderName::RunTest(const FString& Parameters)
{
	FString cookedPath = FSGDynamicTextAssetFileManager::GetCookedDynamicTextAssetsRootPath();

	TestFalse(TEXT("Cooked root path should not be empty"), cookedPath.IsEmpty());
	TestTrue(TEXT("Cooked root path should end with the exact cooked folder name"),
		cookedPath.EndsWith(TEXT("_SGDynamicTextAssetsCooked")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_GetCookedGeneratedPath_UnderCookedRoot,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.GetCookedGeneratedPath.UnderCookedRoot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_GetCookedGeneratedPath_UnderCookedRoot::RunTest(const FString& Parameters)
{
	const FString generatedPath = FSGDynamicTextAssetFileManager::GetCookedGeneratedPath();

	TestTrue(TEXT("Generated path should be under the cooked root"),
		generatedPath.EndsWith(TEXT("_SGDynamicTextAssetsCooked/_Generated")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_GetCookedTypeManifestsPath_UnderGenerated,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.GetCookedTypeManifestsPath.UnderGenerated",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_GetCookedTypeManifestsPath_UnderGenerated::RunTest(const FString& Parameters)
{
	const FString typeManifestsPath = FSGDynamicTextAssetFileManager::GetCookedTypeManifestsPath();

	TestTrue(TEXT("Cooked type manifests should be under the generated directory"),
		typeManifestsPath.EndsWith(TEXT("_Generated/_TypeManifests")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_BuildBinaryFilePath_ValidFormat,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.BuildBinaryFilePath.ValidFormat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_BuildBinaryFilePath_ValidFormat::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetId testId = FSGDynamicTextAssetId::FromGuid(FGuid(0x12345678, 0x9ABCDEF0, 0x12345678, 0x9ABCDEF0));
	FString binaryPath = FSGDynamicTextAssetFileManager::BuildBinaryFilePath(testId);

	TestTrue(TEXT("Binary path should end with .dta.bin"), binaryPath.EndsWith(TEXT(".dta.bin")));
	TestTrue(TEXT("Binary path should contain the ID"), binaryPath.Contains(testId.ToString()));
	TestTrue(TEXT("Binary path should be in cooked directory"), binaryPath.Contains(TEXT("Cooked")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_ShouldUseCookedDirectory_EditorReturnsFalse,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.ShouldUseCookedDirectory.EditorReturnsFalse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_ShouldUseCookedDirectory_EditorReturnsFalse::RunTest(const FString& Parameters)
{
	// In editor context, should always return false
	bool result = FSGDynamicTextAssetFileManager::ShouldUseCookedDirectory();

	TestFalse(TEXT("ShouldUseCookedDirectory should return false in editor"), result);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_FindCookedBinaryFiles_ExcludesGeneratedDirectory,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.FindCookedBinaryFiles.ExcludesGeneratedDirectory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_FindCookedBinaryFiles_ExcludesGeneratedDirectory::RunTest(const FString& Parameters)
{
	const FString testDir = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::AutomationTransientDir(), FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	const FString generatedDir = FPaths::Combine(testDir, TEXT("_Generated"));
	const FString typeManifestsDir = FPaths::Combine(generatedDir, TEXT("_TypeManifests"));
	const FString rootBinaryPath = FPaths::Combine(
		testDir,
		FGuid::NewGuid().ToString(EGuidFormats::Digits) + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
	const FString extenderManifestPath = FPaths::Combine(
		generatedDir,
		TEXT("DTA_AssetBundles_Extenders") + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
	const FString cookManifestPath = FPaths::Combine(generatedDir, TEXT("dta_manifest.bin"));
	const FString typeManifestPath = FPaths::Combine(typeManifestsDir, TEXT("x.json"));

	TestTrue(TEXT("The generated directory should be created"), IFileManager::Get().MakeDirectory(*generatedDir, true));
	TestTrue(TEXT("The type manifests directory should be created"), IFileManager::Get().MakeDirectory(*typeManifestsDir, true));
	TestTrue(TEXT("The root binary should be written"), FFileHelper::SaveStringToFile(TEXT("root"), *rootBinaryPath));
	TestTrue(TEXT("The extender manifest should be written"), FFileHelper::SaveStringToFile(TEXT("extender"), *extenderManifestPath));
	TestTrue(TEXT("The cook manifest should be written"), FFileHelper::SaveStringToFile(TEXT("manifest"), *cookManifestPath));
	TestTrue(TEXT("The type manifest should be written"), FFileHelper::SaveStringToFile(TEXT("type"), *typeManifestPath));

	TArray<FString> filePaths;
	FSGDynamicTextAssetFileManager::FindCookedBinaryFilesInDirectory(testDir, filePaths);

	TestEqual(TEXT("Only the top-level cooked binary should be returned"), filePaths.Num(), 1);
	if (filePaths.Num() == 1)
	{
		TestEqual(TEXT("The returned path should be the absolute root binary path"), filePaths[0], rootBinaryPath);
	}

	TestTrue(TEXT("The temporary directory should be deleted"), IFileManager::Get().DeleteDirectory(*testDir, false, true));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_FindCookedBinaryFiles_EmptyRoot_ReturnsNoFiles,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.FindCookedBinaryFiles.EmptyRootReturnsNoFiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_FindCookedBinaryFiles_EmptyRoot_ReturnsNoFiles::RunTest(const FString& Parameters)
{
	TArray<FString> filePaths;
	filePaths.Add(TEXT("ExistingPath.dta.bin"));

	AddExpectedError("CookedRootPath is empty");
	FSGDynamicTextAssetFileManager::FindCookedBinaryFilesInDirectory(TEXT(""), filePaths);

	TestTrue(TEXT("An empty root should clear the output and return no files"), filePaths.IsEmpty());

	return true;
}

namespace
{
	void ExpectMissingCookManifestError(FAutomationTestBase& Test, const UClass* QueriedClass, const FString& CookedRootPath)
	{
		const FString manifestPath = FPaths::Combine(
			CookedRootPath, TEXT("_Generated"), FSGDynamicTextAssetCookManifest::MANIFEST_FILENAME);
		// Count the category-prefixed automation event, not the raw feedback copy of the same log.
		const FString expectedEvent = FString::Printf(
			TEXT("LogSGDynamicTextAssetsRuntime: FSGDynamicTextAssetFileManager::FindCookedFilesForClass: ")
			TEXT("CookManifest unavailable for Class(%s); cooked binaries exist and manifest path is '%s'"),
			*GetNameSafe(QueriedClass), *manifestPath);
		Test.AddExpectedErrorPlain(expectedEvent, EAutomationExpectedErrorFlags::Exact, 1);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_FindCookedFilesForClass_NullManifestDoesNotScanSource,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.FindCookedFilesForClass.NullManifestDoesNotScanSource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_FindCookedFilesForClass_NullManifestDoesNotScanSource::RunTest(const FString& Parameters)
{
	const FString cookedRootPath = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::AutomationTransientDir(), FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	const FString binaryPath = FPaths::Combine(cookedRootPath,
		FGuid::NewGuid().ToString(EGuidFormats::Digits) + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
	TestTrue(TEXT("The transient cooked root should be created"), IFileManager::Get().MakeDirectory(*cookedRootPath, true));
	TestTrue(TEXT("The placeholder cooked binary should be written"),
		FFileHelper::SaveStringToFile(TEXT("placeholder"), *binaryPath));

	const UClass* queriedClass = USGDynamicTextAsset::StaticClass();
	ExpectMissingCookManifestError(*this, queriedClass, cookedRootPath);

	TArray<FString> filePaths = {binaryPath};
	FSGDynamicTextAssetFileManager::FindCookedFilesForClass(
		queriedClass, nullptr, cookedRootPath, filePaths, true);

	const FString sourceRootPath = FSGDynamicTextAssetFileManager::GetDynamicTextAssetsRootPath();
	bool bContainsSourcePath = false;
	for (const FString& filePath : filePaths)
	{
		if (filePath.StartsWith(sourceRootPath))
		{
			bContainsSourcePath = true;
			break;
		}
	}

	TestTrue(TEXT("A missing manifest with cooked binaries should return no files"), filePaths.IsEmpty());
	TestFalse(TEXT("The result should not contain source-folder paths"), bContainsSourcePath);
	TestTrue(TEXT("The transient cooked root should be deleted"),
		IFileManager::Get().DeleteDirectory(*cookedRootPath, false, true));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_FindCookedFilesForClass_UnloadedManifestDoesNotScanSource,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.FindCookedFilesForClass.UnloadedManifestDoesNotScanSource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_FindCookedFilesForClass_UnloadedManifestDoesNotScanSource::RunTest(const FString& Parameters)
{
	const FString cookedRootPath = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::AutomationTransientDir(), FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	const FString binaryPath = FPaths::Combine(cookedRootPath,
		FGuid::NewGuid().ToString(EGuidFormats::Digits) + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
	TestTrue(TEXT("The transient cooked root should be created"), IFileManager::Get().MakeDirectory(*cookedRootPath, true));
	TestTrue(TEXT("The placeholder cooked binary should be written"),
		FFileHelper::SaveStringToFile(TEXT("placeholder"), *binaryPath));

	FSGDynamicTextAssetCookManifest unloadedManifest;
	TestFalse(TEXT("A default-constructed manifest should not be loaded"), unloadedManifest.IsLoaded());

	const UClass* queriedClass = USGDynamicTextAssetUnitTest::StaticClass();
	ExpectMissingCookManifestError(*this, queriedClass, cookedRootPath);

	TArray<FString> filePaths = {binaryPath};
	FSGDynamicTextAssetFileManager::FindCookedFilesForClass(
		queriedClass, &unloadedManifest, cookedRootPath, filePaths, true);

	TestTrue(TEXT("An unloaded manifest with cooked binaries should return no files"), filePaths.IsEmpty());
	TestTrue(TEXT("The transient cooked root should be deleted"),
		IFileManager::Get().DeleteDirectory(*cookedRootPath, false, true));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_FindCookedFilesForClass_NullManifestEmptyRootNoError,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.FindCookedFilesForClass.NullManifestEmptyRootNoError",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_FindCookedFilesForClass_NullManifestEmptyRootNoError::RunTest(const FString& Parameters)
{
	const FString cookedRootPath = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::AutomationTransientDir(), FGuid::NewGuid().ToString(EGuidFormats::Digits)));

	TArray<FString> filePaths;
	FSGDynamicTextAssetFileManager::FindCookedFilesForClass(
		USGDynamicTextAsset::StaticClass(), nullptr, cookedRootPath, filePaths, true);

	TestTrue(TEXT("A missing cooked root should return no files"), filePaths.IsEmpty());
	TestFalse(TEXT("A missing cooked root should not be created by the query"),
		IFileManager::Get().DirectoryExists(*cookedRootPath));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDynamicTextAssetFileManager_FindCookedFilesForClass_LoadedManifestReturnsCookedPaths,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.FindCookedFilesForClass.LoadedManifestReturnsCookedPaths",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDynamicTextAssetFileManager_FindCookedFilesForClass_LoadedManifestReturnsCookedPaths::RunTest(const FString& Parameters)
{
	const FString cookedRootPath = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::AutomationTransientDir(), FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	const FString generatedRootPath = FPaths::Combine(cookedRootPath, TEXT("_Generated"));
	const FSGDynamicTextAssetId matchingId = FSGDynamicTextAssetId::FromGuid(FGuid::NewGuid());
	const FSGDynamicTextAssetId missingId = FSGDynamicTextAssetId::FromGuid(FGuid::NewGuid());
	const FSGDynamicTextAssetId otherId = FSGDynamicTextAssetId::FromGuid(FGuid::NewGuid());
	const FSGDynamicTextAssetTypeId assetTypeId = FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid());
	const FString matchingClassName = GetNameSafe(USGDynamicTextAssetUnitTest::StaticClass());

	FSGDynamicTextAssetCookManifest saveManifest;
	saveManifest.AddEntry(matchingId, matchingClassName, TEXT("matching_asset"), assetTypeId);
	saveManifest.AddEntry(missingId, matchingClassName, TEXT("missing_asset"), assetTypeId);
	saveManifest.AddEntry(otherId, TEXT("UOtherDynamicTextAsset"), TEXT("other_asset"), assetTypeId);

	TestTrue(TEXT("The transient generated directory should be created"),
		IFileManager::Get().MakeDirectory(*generatedRootPath, true));
	TestTrue(TEXT("The manifest should be saved"),
		saveManifest.SaveToFileBinary(generatedRootPath));

	FSGDynamicTextAssetCookManifest loadedManifest;
	TestTrue(TEXT("The saved manifest should reload successfully"),
		loadedManifest.LoadFromFileBinary(generatedRootPath));
	TestTrue(TEXT("The reloaded manifest should be marked loaded"), loadedManifest.IsLoaded());

	const FString expectedBinaryPath = FPaths::Combine(cookedRootPath,
		matchingId.ToString() + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
	const FString otherBinaryPath = FPaths::Combine(cookedRootPath,
		otherId.ToString() + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
	TestTrue(TEXT("The matching placeholder cooked binary should be written"),
		FFileHelper::SaveStringToFile(TEXT("placeholder"), *expectedBinaryPath));
	TestTrue(TEXT("The other-class placeholder cooked binary should be written"),
		FFileHelper::SaveStringToFile(TEXT("placeholder"), *otherBinaryPath));

	TArray<FString> filePaths;
	FSGDynamicTextAssetFileManager::FindCookedFilesForClass(
		USGDynamicTextAssetUnitTest::StaticClass(), &loadedManifest, cookedRootPath, filePaths, false);

	TestEqual(TEXT("Only the existing matching class binary should be returned"), filePaths.Num(), 1);
	if (filePaths.Num() == 1)
	{
		TestEqual(TEXT("The returned path should be the matching cooked binary"), filePaths[0], expectedBinaryPath);
	}

	TestTrue(TEXT("The transient cooked root should be deleted"),
		IFileManager::Get().DeleteDirectory(*cookedRootPath, false, true));

	return true;
}
