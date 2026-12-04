// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Commandlets/SGDTAFormatVersionCommandlet.h"
#include "Core/SGDynamicTextAssetVersion.h"
#include "Management/SGDTAFileManager.h"
#include "Management/SGDynamicTextAssetFileInfo.h"
#include "Serialization/SGDTAJsonSerializer.h"
#include "Serialization/SGDTAXmlSerializer.h"
#include "Serialization/SGDTAYamlSerializer.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

// Helper utilities for building format-version test content.
namespace SGFormatVersionTestUtils
{
	/** Builds valid JSON with a specific fileFormatVersion. */
	FString BuildJsonWithVersion(const FString& Version)
	{
		return FString::Printf(
			TEXT("{ \"%s\": { \"%s\": \"USGDynamicTextAsset\", \"%s\": \"A1B2C3D4-E5F67890-ABCDEF12-34567890\", \"%s\": \"1.0.0\", \"%s\": \"%s\" }, \"%s\": {} }"),
			*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
			*ISGDynamicTextAssetSerializer::KEY_TYPE,
			*ISGDynamicTextAssetSerializer::KEY_ID,
			*ISGDynamicTextAssetSerializer::KEY_VERSION,
			*ISGDynamicTextAssetSerializer::KEY_FILE_FORMAT_VERSION, *Version,
			*ISGDynamicTextAssetSerializer::KEY_DATA);
	}

	/** Builds valid JSON without a fileFormatVersion field. */
	FString BuildJsonWithoutVersion()
	{
		return FString::Printf(
			TEXT("{ \"%s\": { \"%s\": \"USGDynamicTextAsset\", \"%s\": \"A1B2C3D4-E5F67890-ABCDEF12-34567890\", \"%s\": \"1.0.0\" }, \"%s\": {} }"),
			*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
			*ISGDynamicTextAssetSerializer::KEY_TYPE,
			*ISGDynamicTextAssetSerializer::KEY_ID,
			*ISGDynamicTextAssetSerializer::KEY_VERSION,
			*ISGDynamicTextAssetSerializer::KEY_DATA);
	}

	/** Builds valid XML with a specific fileFormatVersion. */
	FString BuildXmlWithVersion(const FString& Version)
	{
		return FString::Printf(
			TEXT("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<DynamicTextAsset>\n    <%s>\n        <%s>USGDynamicTextAsset</%s>\n        <%s>1.0.0</%s>\n        <%s>A1B2C3D4-E5F67890-ABCDEF12-34567890</%s>\n        <%s>%s</%s>\n    </%s>\n    <data/>\n</DynamicTextAsset>"),
			*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
			*ISGDynamicTextAssetSerializer::KEY_TYPE, *ISGDynamicTextAssetSerializer::KEY_TYPE,
			*ISGDynamicTextAssetSerializer::KEY_VERSION, *ISGDynamicTextAssetSerializer::KEY_VERSION,
			*ISGDynamicTextAssetSerializer::KEY_ID, *ISGDynamicTextAssetSerializer::KEY_ID,
			*ISGDynamicTextAssetSerializer::KEY_FILE_FORMAT_VERSION, *Version, *ISGDynamicTextAssetSerializer::KEY_FILE_FORMAT_VERSION,
			*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION);
	}

	/** Builds valid XML without a fileFormatVersion element. */
	FString BuildXmlWithoutVersion()
	{
		return FString::Printf(
			TEXT("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<DynamicTextAsset>\n    <%s>\n        <%s>USGDynamicTextAsset</%s>\n        <%s>1.0.0</%s>\n        <%s>A1B2C3D4-E5F67890-ABCDEF12-34567890</%s>\n    </%s>\n    <data/>\n</DynamicTextAsset>"),
			*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
			*ISGDynamicTextAssetSerializer::KEY_TYPE, *ISGDynamicTextAssetSerializer::KEY_TYPE,
			*ISGDynamicTextAssetSerializer::KEY_VERSION, *ISGDynamicTextAssetSerializer::KEY_VERSION,
			*ISGDynamicTextAssetSerializer::KEY_ID, *ISGDynamicTextAssetSerializer::KEY_ID,
			*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION);
	}

	/** Builds valid YAML with a specific fileFormatVersion. */
	FString BuildYamlWithVersion(const FString& Version)
	{
		return FString::Printf(
			TEXT("%s:\n  %s: USGDynamicTextAsset\n  %s: 1.0.0\n  %s: A1B2C3D4-E5F67890-ABCDEF12-34567890\n  %s: %s\n%s: {}\n"),
			*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
			*ISGDynamicTextAssetSerializer::KEY_TYPE,
			*ISGDynamicTextAssetSerializer::KEY_VERSION,
			*ISGDynamicTextAssetSerializer::KEY_ID,
			*ISGDynamicTextAssetSerializer::KEY_FILE_FORMAT_VERSION, *Version,
			*ISGDynamicTextAssetSerializer::KEY_DATA);
	}

	/** Builds valid YAML without a fileFormatVersion field. */
	FString BuildYamlWithoutVersion()
	{
		return FString::Printf(
			TEXT("%s:\n  %s: USGDynamicTextAsset\n  %s: 1.0.0\n  %s: A1B2C3D4-E5F67890-ABCDEF12-34567890\n%s: {}\n"),
			*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION,
			*ISGDynamicTextAssetSerializer::KEY_TYPE,
			*ISGDynamicTextAssetSerializer::KEY_VERSION,
			*ISGDynamicTextAssetSerializer::KEY_ID,
			*ISGDynamicTextAssetSerializer::KEY_DATA);
	}

	/** Returns the temp directory used for test files, creating it if needed. */
	FString GetTestTempDir()
	{
		const FString tempDir = FPaths::ProjectSavedDir() / TEXT("SGDynamicTextAssets") / TEXT("TestTemp");
		IFileManager::Get().MakeDirectory(*tempDir, true);
		return tempDir;
	}

	/** Cleans up the test temp directory. */
	void CleanupTestTempDir()
	{
		const FString tempDir = FPaths::ProjectSavedDir() / TEXT("SGDynamicTextAssets") / TEXT("TestTemp");
		IFileManager::Get().DeleteDirectory(*tempDir, false, true);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFormatVersion_ReadFormatVersion_ExplicitAndMissing,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.FormatVersion.ReadFormatVersion.ExplicitAndMissing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFormatVersion_ReadFormatVersion_ExplicitAndMissing::RunTest(const FString& Parameters)
{
	using namespace SGFormatVersionTestUtils;
	auto checkVersion = [this](const TCHAR* Label, const ISGDynamicTextAssetSerializer& Serializer, const FString& Input,
		const FSGDynamicTextAssetVersion& Expected)
	{
		PushContext(Label);
		FSGDynamicTextAssetFileInfo fileInfo;
		if (TestTrue(TEXT("ExtractFileInfo succeeds"), Serializer.ExtractFileInfo(Input, fileInfo)))
		{
			TestTrue(TEXT("File info is valid"), fileInfo.bIsValid);
			TestEqual(TEXT("Major"), fileInfo.FileFormatVersion.Major, Expected.Major);
			TestEqual(TEXT("Minor"), fileInfo.FileFormatVersion.Minor, Expected.Minor);
			TestEqual(TEXT("Patch"), fileInfo.FileFormatVersion.Patch, Expected.Patch);
		}
		PopContext();
	};
	const FSGDynamicTextAssetVersion missingVersion(1, 0, 0);
	checkVersion(TEXT("JSON explicit"), FSGDynamicTextAssetJsonSerializer(), BuildJsonWithVersion(TEXT("2.3.1")), FSGDynamicTextAssetVersion(2, 3, 1));
	checkVersion(TEXT("JSON missing"), FSGDynamicTextAssetJsonSerializer(), BuildJsonWithoutVersion(), missingVersion);
	checkVersion(TEXT("XML explicit"), FSGDynamicTextAssetXmlSerializer(), BuildXmlWithVersion(TEXT("3.1.0")), FSGDynamicTextAssetVersion(3, 1, 0));
	checkVersion(TEXT("XML missing"), FSGDynamicTextAssetXmlSerializer(), BuildXmlWithoutVersion(), missingVersion);
	checkVersion(TEXT("YAML explicit"), FSGDynamicTextAssetYamlSerializer(), BuildYamlWithVersion(TEXT("1.5.2")), FSGDynamicTextAssetVersion(1, 5, 2));
	checkVersion(TEXT("YAML missing"), FSGDynamicTextAssetYamlSerializer(), BuildYamlWithoutVersion(), missingVersion);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFormatVersion_Json_UpdateFileFormatVersion_UpdatesCorrectly,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.FormatVersion.Json.UpdateFileFormatVersion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFormatVersion_Json_UpdateFileFormatVersion_UpdatesCorrectly::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetJsonSerializer serializer;
	FString content = SGFormatVersionTestUtils::BuildJsonWithVersion(TEXT("1.0.0"));

	const FSGDynamicTextAssetVersion newVersion(2, 0, 0);
	const bool bResult = serializer.UpdateFileFormatVersion(content, newVersion);

	TestTrue(TEXT("UpdateFileFormatVersion should succeed"), bResult);
	TestTrue(TEXT("Content should contain new version"), content.Contains(TEXT("\"fileFormatVersion\": \"2.0.0\"")));
	TestFalse(TEXT("Content should not contain old version in format field"),
		content.Contains(TEXT("\"fileFormatVersion\": \"1.0.0\"")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFormatVersion_Json_UpdateFileFormatVersion_MissingFieldReturnsFalse,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.FormatVersion.Json.UpdateFileFormatVersionMissingField",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFormatVersion_Json_UpdateFileFormatVersion_MissingFieldReturnsFalse::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetJsonSerializer serializer;
	FString content = SGFormatVersionTestUtils::BuildJsonWithoutVersion();

	AddExpectedMessage(TEXT("UpdateFileFormatVersion"), EAutomationExpectedMessageFlags::Contains, 1);

	const FSGDynamicTextAssetVersion newVersion(2, 0, 0);
	const bool bResult = serializer.UpdateFileFormatVersion(content, newVersion);

	TestFalse(TEXT("UpdateFileFormatVersion should fail when field is missing"), bResult);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFormatVersion_Xml_UpdateFileFormatVersion_UpdatesCorrectly,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.FormatVersion.Xml.UpdateFileFormatVersion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFormatVersion_Xml_UpdateFileFormatVersion_UpdatesCorrectly::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetXmlSerializer serializer;
	FString content = SGFormatVersionTestUtils::BuildXmlWithVersion(TEXT("1.0.0"));

	const FSGDynamicTextAssetVersion newVersion(3, 1, 0);
	const bool bResult = serializer.UpdateFileFormatVersion(content, newVersion);

	TestTrue(TEXT("UpdateFileFormatVersion should succeed"), bResult);
	TestTrue(TEXT("Content should contain new version"),
		content.Contains(TEXT("<fileFormatVersion>3.1.0</fileFormatVersion>")));
	TestFalse(TEXT("Content should not contain old version in format element"),
		content.Contains(TEXT("<fileFormatVersion>1.0.0</fileFormatVersion>")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFormatVersion_Xml_UpdateFileFormatVersion_MissingFieldReturnsFalse,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.FormatVersion.Xml.UpdateFileFormatVersionMissingField",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFormatVersion_Xml_UpdateFileFormatVersion_MissingFieldReturnsFalse::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetXmlSerializer serializer;
	FString content = SGFormatVersionTestUtils::BuildXmlWithoutVersion();

	AddExpectedMessage(TEXT("UpdateFileFormatVersion"), EAutomationExpectedMessageFlags::Contains, 1);

	const FSGDynamicTextAssetVersion newVersion(2, 0, 0);
	const bool bResult = serializer.UpdateFileFormatVersion(content, newVersion);

	TestFalse(TEXT("UpdateFileFormatVersion should fail when element is missing"), bResult);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFormatVersion_Yaml_UpdateFileFormatVersion_UpdatesCorrectly,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.FormatVersion.Yaml.UpdateFileFormatVersion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFormatVersion_Yaml_UpdateFileFormatVersion_UpdatesCorrectly::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetYamlSerializer serializer;
	FString content = SGFormatVersionTestUtils::BuildYamlWithVersion(TEXT("1.0.0"));

	const FSGDynamicTextAssetVersion newVersion(2, 5, 0);
	const bool bResult = serializer.UpdateFileFormatVersion(content, newVersion);

	TestTrue(TEXT("UpdateFileFormatVersion should succeed"), bResult);
	TestTrue(TEXT("Content should contain new version"), content.Contains(TEXT("fileFormatVersion: 2.5.0")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFormatVersion_Yaml_UpdateFileFormatVersion_MissingFieldReturnsFalse,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.FormatVersion.Yaml.UpdateFileFormatVersionMissingField",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFormatVersion_Yaml_UpdateFileFormatVersion_MissingFieldReturnsFalse::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetYamlSerializer serializer;
	FString content = SGFormatVersionTestUtils::BuildYamlWithoutVersion();

	AddExpectedMessage(TEXT("UpdateFileFormatVersion"), EAutomationExpectedMessageFlags::Contains, 1);

	const FSGDynamicTextAssetVersion newVersion(2, 0, 0);
	const bool bResult = serializer.UpdateFileFormatVersion(content, newVersion);

	TestFalse(TEXT("UpdateFileFormatVersion should fail when field is missing"), bResult);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFormatVersion_MigrateFileFormat_NoStructuralChange,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.FormatVersion.MigrateFileFormat.NoStructuralChange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFormatVersion_MigrateFileFormat_NoStructuralChange::RunTest(const FString& Parameters)
{
	const FString original = SGFormatVersionTestUtils::BuildJsonWithVersion(TEXT("1.0.0"));
	auto checkMigration = [this, &original](const TCHAR* Label, const FSGDynamicTextAssetVersion& Target)
	{
		PushContext(Label);
		FSGDynamicTextAssetJsonSerializer serializer;
		FString content = original;
		TestTrue(TEXT("Migration succeeds"), serializer.MigrateFileFormat(content, FSGDynamicTextAssetVersion(1, 0, 0), Target));
		TestEqual(TEXT("Content is unchanged"), content, original);
		PopContext();
	};
	checkMigration(TEXT("Same version"), FSGDynamicTextAssetVersion(1, 0, 0));
	checkMigration(TEXT("Different version"), FSGDynamicTextAssetVersion(2, 0, 0));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFormatVersion_Commandlet_MigrateSingleFile_UpdatesVersion,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.FormatVersion.Commandlet.MigrateSingleFileUpdatesVersion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFormatVersion_Commandlet_MigrateSingleFile_UpdatesVersion::RunTest(const FString& Parameters)
{
	// Create a temp JSON file with an old format version
	const FString tempDir = SGFormatVersionTestUtils::GetTestTempDir();
	const FString tempFile = tempDir / TEXT("MigrateTest.dta.json");
	const FString content = SGFormatVersionTestUtils::BuildJsonWithVersion(TEXT("0.5.0"));

	FSGDynamicTextAssetFileManager::WriteRawFileContents(tempFile, content);

	// Run migration
	FString error;
	const bool bResult = USGDynamicTextAssetFormatVersionCommandlet::MigrateSingleFile(tempFile, error);

	TestTrue(TEXT("MigrateSingleFile should succeed"), bResult);
	TestTrue(TEXT("Error should be empty on success"), error.IsEmpty());

	// Read back and verify version was updated
	FString updatedContent;
	FSGDynamicTextAssetFileManager::ReadRawFileContents(tempFile, updatedContent);

	FSGDynamicTextAssetJsonSerializer serializer;
	FSGDynamicTextAssetFileInfo fileInfo;
	serializer.ExtractFileInfo(updatedContent, fileInfo);

	const FSGDynamicTextAssetVersion expectedVersion = serializer.GetFileFormatVersion();
	TestEqual(TEXT("File format version should match serializer's current version"),
		fileInfo.FileFormatVersion.ToString(), expectedVersion.ToString());

	// Cleanup
	SGFormatVersionTestUtils::CleanupTestTempDir();

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFormatVersion_Commandlet_MigrateSingleFile_UpToDateReturnsTrue,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.FormatVersion.Commandlet.MigrateSingleFileUpToDate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFormatVersion_Commandlet_MigrateSingleFile_UpToDateReturnsTrue::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetJsonSerializer serializer;

	// Create a temp JSON file already at the current version
	const FString tempDir = SGFormatVersionTestUtils::GetTestTempDir();
	const FString tempFile = tempDir / TEXT("UpToDateTest.dta.json");
	const FString content = SGFormatVersionTestUtils::BuildJsonWithVersion(serializer.GetFileFormatVersion().ToString());

	FSGDynamicTextAssetFileManager::WriteRawFileContents(tempFile, content);

	FString error;
	const bool bResult = USGDynamicTextAssetFormatVersionCommandlet::MigrateSingleFile(tempFile, error);

	TestTrue(TEXT("MigrateSingleFile should succeed for up-to-date file"), bResult);
	TestTrue(TEXT("Error should be empty"), error.IsEmpty());

	// Cleanup
	SGFormatVersionTestUtils::CleanupTestTempDir();

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFormatVersion_MigrateFileFormat_Json_RenamesMetadataKey,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.FormatVersion.MigrateFileFormat.Json.RenamesMetadataKey",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFormatVersion_MigrateFileFormat_Json_RenamesMetadataKey::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetJsonSerializer serializer;
	FString content = TEXT("{ \"metadata\": { \"type\": \"Test\", \"id\": \"ABC\", \"version\": \"1.0.0\" }, \"data\": {} }");

	const FSGDynamicTextAssetVersion oldVersion(1, 0, 0);
	const FSGDynamicTextAssetVersion newVersion(2, 0, 0);
	const bool bResult = serializer.MigrateFileFormat(content, oldVersion, newVersion);

	TestTrue(TEXT("MigrateFileFormat should succeed"), bResult);
	TestTrue(TEXT("Content should contain new key"), content.Contains(TEXT("\"sgFileInformation\"")));
	TestFalse(TEXT("Content should not contain old key"), content.Contains(TEXT("\"metadata\"")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFormatVersion_MigrateFileFormat_Xml_RenamesMetadataTag,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.FormatVersion.MigrateFileFormat.Xml.RenamesMetadataTag",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFormatVersion_MigrateFileFormat_Xml_RenamesMetadataTag::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetXmlSerializer serializer;
	FString content = TEXT("<?xml version=\"1.0\"?>\n<DynamicTextAsset>\n    <metadata>\n        <type>Test</type>\n    </metadata>\n    <data/>\n</DynamicTextAsset>");

	const FSGDynamicTextAssetVersion oldVersion(1, 0, 0);
	const FSGDynamicTextAssetVersion newVersion(2, 0, 0);
	const bool bResult = serializer.MigrateFileFormat(content, oldVersion, newVersion);

	TestTrue(TEXT("MigrateFileFormat should succeed"), bResult);
	TestTrue(TEXT("Content should contain new opening tag"), content.Contains(TEXT("<sgFileInformation>")));
	TestTrue(TEXT("Content should contain new closing tag"), content.Contains(TEXT("</sgFileInformation>")));
	TestFalse(TEXT("Content should not contain old opening tag"), content.Contains(TEXT("<metadata>")));
	TestFalse(TEXT("Content should not contain old closing tag"), content.Contains(TEXT("</metadata>")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFormatVersion_MigrateFileFormat_Yaml_RenamesMetadataKey,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.FormatVersion.MigrateFileFormat.Yaml.RenamesMetadataKey",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFormatVersion_MigrateFileFormat_Yaml_RenamesMetadataKey::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetYamlSerializer serializer;
	FString content = TEXT("metadata:\n  type: Test\n  version: 1.0.0\n  id: ABC\ndata: {}\n");

	const FSGDynamicTextAssetVersion oldVersion(1, 0, 0);
	const FSGDynamicTextAssetVersion newVersion(2, 0, 0);
	const bool bResult = serializer.MigrateFileFormat(content, oldVersion, newVersion);

	TestTrue(TEXT("MigrateFileFormat should succeed"), bResult);
	TestTrue(TEXT("Content should contain new key"), content.Contains(TEXT("sgFileInformation:")));
	TestFalse(TEXT("Content should not contain old key at root level"), content.StartsWith(TEXT("metadata:")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFormatVersion_UpdateFileFormatVersion_InsertsWhenMissing,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.FormatVersion.UpdateFileFormatVersion.InsertsWhenMissing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFormatVersion_UpdateFileFormatVersion_InsertsWhenMissing::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetJsonSerializer serializer;
	// JSON content without fileFormatVersion field
	FString content = FString::Printf(
		TEXT("{ \"%s\": { \"type\": \"Test\", \"id\": \"ABC\", \"version\": \"1.0.0\" }, \"data\": {} }"),
		*ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION);

	const FSGDynamicTextAssetVersion newVersion(2, 0, 0);
	const bool bResult = serializer.UpdateFileFormatVersion(content, newVersion);

	TestTrue(TEXT("UpdateFileFormatVersion should succeed by inserting"), bResult);
	TestTrue(TEXT("Content should now contain fileFormatVersion"),
		content.Contains(TEXT("\"fileFormatVersion\": \"2.0.0\"")));

	return true;
}
