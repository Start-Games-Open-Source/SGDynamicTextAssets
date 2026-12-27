// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Management/SGDTAProjectManifest.h"
#include "Management/SGDTAFileManager.h"
#include "Core/SGDTASerializerFormat.h"
#include "Core/SGDynamicTextAssetVersion.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace SGProjectManifestTestUtils
{
	/** Returns a temp directory for project manifest test I/O. */
	FString GetTestDir(const TCHAR* SubDir)
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SGDynamicTextAssetTests"), SubDir);
	}

	/** Returns a full manifest file path inside the given temp directory. */
	FString GetTestFilePath(const TCHAR* SubDir)
	{
		FString dir = GetTestDir(SubDir);
		IFileManager::Get().MakeDirectory(*dir, true);
		return FPaths::Combine(dir, TEXT("ProjectManifest.json"));
	}

	/** Cleans up the temp directory used by a test. */
	void Cleanup(const TCHAR* SubDir)
	{
		FString dir = GetTestDir(SubDir);
		IFileManager::Get().DeleteDirectory(*dir, false, true);
	}

	/**
	 * Returns a ProjectContentDir-relative path for a DTA file that does not need to exist.
	 * Format version tracking only uses the path as an identity key.
	 */
	FString GetFakeDTAPath(const TCHAR* FileName)
	{
		return FPaths::Combine(FPaths::ProjectContentDir(), TEXT("SGDynamicTextAssets"), TEXT("ProjectManifestTests"),
			FString(FileName) + TEXT(".dta.json"));
	}

	/** Returns the CountByVersion entry for a version, or 0 if the bucket does not exist. */
	int32 GetBucketCount(const FSGDTASerializerFormatVersionInfo& Info, const FSGDynamicTextAssetVersion& Version)
	{
		const int32* count = Info.CountByVersion.Find(Version.ToString());
		return count ? *count : 0;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectManifest_DefaultState_HasVersionZero,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ProjectManifest.DefaultState.HasVersionZero",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectManifest_DefaultState_HasVersionZero::RunTest(const FString& Parameters)
{
	FSGDTAProjectManifest manifest;

	TestEqual(TEXT("Default organizationVersion should be 0"), manifest.GetOrganizationVersion(), 0);
	TestFalse(TEXT("Default manifest should not be loaded"), manifest.IsLoaded());
	TestFalse(TEXT("Default manifest should not be current version"), manifest.IsCurrentVersion());
	TestTrue(TEXT("Default type manifest paths should be empty"), manifest.GetTypeManifestPaths().IsEmpty());
	TestTrue(TEXT("Default extender manifest paths should be empty"), manifest.GetExtenderManifestPaths().IsEmpty());
	TestTrue(TEXT("Default format versions should be empty"), manifest.GetAllFormatVersions().IsEmpty());
	TestTrue(TEXT("Format versions should need scan"), manifest.FormatVersionsNeedScan());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectManifest_SaveLoadRoundTrip_PreservesAllFields,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ProjectManifest.SaveLoadRoundTrip.PreservesAllFields",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectManifest_SaveLoadRoundTrip_PreservesAllFields::RunTest(const FString& Parameters)
{
	const TCHAR* subDir = TEXT("ProjectManifest_RoundTrip");
	FString filePath = SGProjectManifestTestUtils::GetTestFilePath(subDir);

	// Arrange
	FSGDTAProjectManifest source;
	source.SetOrganizationVersion(FSGDTAProjectManifest::CURRENT_ORGANIZATION_VERSION);

	TArray<FString> typePaths = { TEXT("TypeManifests/Foo_TypeManifest.json"), TEXT("TypeManifests/Bar_TypeManifest.json") };
	source.SetTypeManifestPaths(typePaths);

	TArray<FString> extenderPaths = { TEXT("SerializerExtenders/DTA_AssetBundles_extenders.dta.json") };
	source.SetExtenderManifestPaths(extenderPaths);

	FSGDTASerializerFormat testFormat(1);
	FSGDynamicTextAssetVersion testVersion(2, 0, 0);
	source.RecordFileVersion(SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("RoundTrip")), testFormat, testVersion);

	// Act
	bool bSaved = source.SaveToFile(filePath);
	TestTrue(TEXT("SaveToFile should succeed"), bSaved);

	FSGDTAProjectManifest loaded;
	bool bLoaded = loaded.LoadFromFile(filePath);
	TestTrue(TEXT("LoadFromFile should succeed"), bLoaded);

	// Assert
	TestEqual(TEXT("Organization version should match"),
		loaded.GetOrganizationVersion(), FSGDTAProjectManifest::CURRENT_ORGANIZATION_VERSION);
	TestTrue(TEXT("Loaded manifest should report IsLoaded"), loaded.IsLoaded());
	TestTrue(TEXT("Loaded manifest should be current version"), loaded.IsCurrentVersion());

	TestEqual(TEXT("Type manifest paths count should match"),
		loaded.GetTypeManifestPaths().Num(), 2);
	TestEqual(TEXT("Type manifest path 0 should match"),
		loaded.GetTypeManifestPaths()[0], TEXT("TypeManifests/Foo_TypeManifest.json"));
	TestEqual(TEXT("Type manifest path 1 should match"),
		loaded.GetTypeManifestPaths()[1], TEXT("TypeManifests/Bar_TypeManifest.json"));

	TestEqual(TEXT("Extender manifest paths count should match"),
		loaded.GetExtenderManifestPaths().Num(), 1);
	TestEqual(TEXT("Extender manifest path 0 should match"),
		loaded.GetExtenderManifestPaths()[0], TEXT("SerializerExtenders/DTA_AssetBundles_extenders.dta.json"));

	const FSGDTASerializerFormatVersionInfo* info = loaded.GetInfoForSerializer(testFormat);
	TestNotNull(TEXT("Format info should exist for test format"), info);
	if (info)
	{
		TestEqual(TEXT("TotalFileCount should be 1"), info->TotalFileCount, 1);
		TestEqual(TEXT("HighestFound should match"), info->HighestFound, testVersion);
		TestEqual(TEXT("LowestFound should match"), info->LowestFound, testVersion);
	}

	SGProjectManifestTestUtils::Cleanup(subDir);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectManifest_LoadFromFile_MissingFile_ReturnsFalse,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ProjectManifest.LoadFromFile.MissingFile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectManifest_LoadFromFile_MissingFile_ReturnsFalse::RunTest(const FString& Parameters)
{
	FSGDTAProjectManifest manifest;
	bool bResult = manifest.LoadFromFile(TEXT("C:/NonExistent/Path/ProjectManifest.json"));

	TestFalse(TEXT("LoadFromFile should return false for missing file"), bResult);
	TestFalse(TEXT("Manifest should not be loaded"), manifest.IsLoaded());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectManifest_LoadFromFile_InvalidJson_ReturnsFalse,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ProjectManifest.LoadFromFile.InvalidJson",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectManifest_LoadFromFile_InvalidJson_ReturnsFalse::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("Failed to parse JSON"), EAutomationExpectedErrorFlags::Contains, 1);

	const TCHAR* subDir = TEXT("ProjectManifest_InvalidJson");
	FString filePath = SGProjectManifestTestUtils::GetTestFilePath(subDir);

	FFileHelper::SaveStringToFile(TEXT("this is not json {{{"), *filePath);

	FSGDTAProjectManifest manifest;
	bool bResult = manifest.LoadFromFile(filePath);

	TestFalse(TEXT("LoadFromFile should return false for invalid JSON"), bResult);
	TestFalse(TEXT("Manifest should not be loaded"), manifest.IsLoaded());

	SGProjectManifestTestUtils::Cleanup(subDir);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectManifest_LoadFromFile_WrongSchema_ReturnsFalse,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ProjectManifest.LoadFromFile.WrongSchema",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectManifest_LoadFromFile_WrongSchema_ReturnsFalse::RunTest(const FString& Parameters)
{
	AddExpectedError(TEXT("Invalid or missing schema field"), EAutomationExpectedErrorFlags::Contains, 1);

	const TCHAR* subDir = TEXT("ProjectManifest_WrongSchema");
	FString filePath = SGProjectManifestTestUtils::GetTestFilePath(subDir);

	FFileHelper::SaveStringToFile(TEXT("{\"schema\": \"wrong_schema\", \"organizationVersion\": 1}"), *filePath);

	FSGDTAProjectManifest manifest;
	bool bResult = manifest.LoadFromFile(filePath);

	TestFalse(TEXT("LoadFromFile should return false for wrong schema"), bResult);

	SGProjectManifestTestUtils::Cleanup(subDir);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectManifest_VersionDetection_OutdatedNotCurrent,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ProjectManifest.VersionDetection.Outdated",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectManifest_VersionDetection_OutdatedNotCurrent::RunTest(const FString& Parameters)
{
	const TCHAR* subDir = TEXT("ProjectManifest_Outdated");
	FString filePath = SGProjectManifestTestUtils::GetTestFilePath(subDir);

	FSGDTAProjectManifest source;
	source.SetOrganizationVersion(0);
	source.SaveToFile(filePath);

	FSGDTAProjectManifest loaded;
	loaded.LoadFromFile(filePath);

	TestFalse(TEXT("Version 0 should not be current"), loaded.IsCurrentVersion());
	TestEqual(TEXT("Version should be 0"), loaded.GetOrganizationVersion(), 0);

	SGProjectManifestTestUtils::Cleanup(subDir);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectManifest_VersionDetection_CurrentIsCurrent,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ProjectManifest.VersionDetection.Current",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectManifest_VersionDetection_CurrentIsCurrent::RunTest(const FString& Parameters)
{
	const TCHAR* subDir = TEXT("ProjectManifest_Current");
	FString filePath = SGProjectManifestTestUtils::GetTestFilePath(subDir);

	FSGDTAProjectManifest source;
	source.SetOrganizationVersion(FSGDTAProjectManifest::CURRENT_ORGANIZATION_VERSION);
	source.SaveToFile(filePath);

	FSGDTAProjectManifest loaded;
	loaded.LoadFromFile(filePath);

	TestTrue(TEXT("Current version should be current"), loaded.IsCurrentVersion());

	SGProjectManifestTestUtils::Cleanup(subDir);

	// A manifest that a newer version of the plugin wrote is reported once and does not load, and no save may replace it
	const FString newerDir = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("SGDTAProjectManifest_Newer")));
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*newerDir, false, true);
	};

	const FString newerFilePath = FPaths::Combine(newerDir, TEXT("ProjectManifest.json"));
	const FString newerText = FString::Printf(
		TEXT("{\"schema\":\"dta_project_manifest\",\"organizationVersion\":%d,\"addedLater\":\"keep\",\"typeManifests\":[],\"extenderManifests\":[],\"formatVersions\":{}}"),
		FSGDTAProjectManifest::CURRENT_ORGANIZATION_VERSION + 1);
	if (!TestTrue(TEXT("Setup should write the newer manifest"), FFileHelper::SaveStringToFile(newerText, *newerFilePath)))
	{
		return false;
	}

	AddExpectedErrorPlain(newerFilePath, EAutomationExpectedErrorFlags::Contains, 1);

	FSGDTAProjectManifest newer;
	TestFalse(TEXT("A newer manifest should not load"), newer.LoadFromFile(newerFilePath));

	newer.SetOrganizationVersion(FSGDTAProjectManifest::CURRENT_ORGANIZATION_VERSION);
	TestFalse(TEXT("Saving over a newer manifest should be refused"), newer.SaveToFile(newerFilePath));

	FString textAfterSave;
	FFileHelper::LoadFileToString(textAfterSave, *newerFilePath);
	TestEqualSensitive(TEXT("The newer manifest should be unchanged"), textAfterSave, newerText);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectManifest_SaveToFile_CreatesDirectories,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ProjectManifest.SaveToFile.CreatesDirectories",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectManifest_SaveToFile_CreatesDirectories::RunTest(const FString& Parameters)
{
	const TCHAR* subDir = TEXT("ProjectManifest_CreateDirs");
	FString dir = SGProjectManifestTestUtils::GetTestDir(subDir);
	FString filePath = FPaths::Combine(dir, TEXT("nested"), TEXT("deep"), TEXT("ProjectManifest.json"));

	// Ensure the nested directory does not exist yet
	IFileManager::Get().DeleteDirectory(*dir, false, true);

	FSGDTAProjectManifest manifest;
	manifest.SetOrganizationVersion(1);
	bool bSaved = manifest.SaveToFile(filePath);

	TestTrue(TEXT("SaveToFile should succeed"), bSaved);
	TestTrue(TEXT("File should exist after save"), IFileManager::Get().FileExists(*filePath));

	SGProjectManifestTestUtils::Cleanup(subDir);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectManifest_ResolveRelativePath_ProducesAbsolutePath,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ProjectManifest.ResolveRelativePath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectManifest_ResolveRelativePath_ProducesAbsolutePath::RunTest(const FString& Parameters)
{
	FString resolved = FSGDTAProjectManifest::ResolveRelativePath(TEXT("TypeManifests/Foo.json"));
	FString internalRoot = FSGDynamicTextAssetFileManager::GetInternalFilesRootPath();

	TestTrue(TEXT("Resolved path should start with internal files root"),
		resolved.StartsWith(internalRoot));
	TestTrue(TEXT("Resolved path should end with TypeManifests/Foo.json"),
		resolved.EndsWith(TEXT("TypeManifests/Foo.json")));

	return true;
}

static void CheckProjectManifest_RecordFileVersion_TracksData(FAutomationTestBase& Test)
{
	FSGDTAProjectManifest manifest;
	FSGDTASerializerFormat testFormat(1);

	FSGDynamicTextAssetVersion versionLow(1, 0, 0);
	FSGDynamicTextAssetVersion versionHigh(2, 0, 0);

	manifest.RecordFileVersion(SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("TracksDataA")), testFormat, versionLow);
	manifest.RecordFileVersion(SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("TracksDataB")), testFormat, versionHigh);

	const FSGDTASerializerFormatVersionInfo* info = manifest.GetInfoForSerializer(testFormat);
	Test.TestNotNull(TEXT("TracksData: Format info should exist"), info);

	if (info)
	{
		Test.TestEqual(TEXT("TracksData: TotalFileCount should be 2"), info->TotalFileCount, 2);
		Test.TestEqual(TEXT("TracksData: HighestFound should be 2.0.0"), info->HighestFound, versionHigh);
		Test.TestEqual(TEXT("TracksData: LowestFound should be 1.0.0"), info->LowestFound, versionLow);

		const int32* lowCount = info->CountByVersion.Find(versionLow.ToString());
		Test.TestNotNull(TEXT("TracksData: CountByVersion should have 1.0.0 entry"), lowCount);
		if (lowCount)
		{
			Test.TestEqual(TEXT("TracksData: Count for 1.0.0 should be 1"), *lowCount, 1);
		}

		const int32* highCount = info->CountByVersion.Find(versionHigh.ToString());
		Test.TestNotNull(TEXT("TracksData: CountByVersion should have 2.0.0 entry"), highCount);
		if (highCount)
		{
			Test.TestEqual(TEXT("TracksData: Count for 2.0.0 should be 1"), *highCount, 1);
		}
	}

	// Invalid format should be ignored
	FSGDTASerializerFormat invalidFormat;
	manifest.RecordFileVersion(SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("TracksDataInvalid")), invalidFormat, versionLow);
	Test.TestEqual(TEXT("TracksData: Format versions map should still have 1 entry"),
		manifest.GetAllFormatVersions().Num(), 1);
}

static void CheckProjectManifest_RecordFileVersion_SamePathIsIdempotent(FAutomationTestBase& Test)
{
	FSGDTAProjectManifest manifest;
	const FSGDTASerializerFormat testFormat(1);
	const FSGDynamicTextAssetVersion testVersion(2, 0, 0);
	const FString pathA = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("IdempotentA"));

	for (int32 index = 0; index < 3; ++index)
	{
		manifest.RecordFileVersion(pathA, testFormat, testVersion);
	}

	const FSGDTASerializerFormatVersionInfo* info = manifest.GetInfoForSerializer(testFormat);
	Test.TestNotNull(TEXT("SamePathIsIdempotent: Format info should exist"), info);
	if (info)
	{
		Test.TestEqual(TEXT("SamePathIsIdempotent: TotalFileCount should be 1 after recording the same path three times"), info->TotalFileCount, 1);
		Test.TestEqual(TEXT("SamePathIsIdempotent: Count for 2.0.0 should be 1"), SGProjectManifestTestUtils::GetBucketCount(*info, testVersion), 1);
		Test.TestEqual(TEXT("SamePathIsIdempotent: CountByVersion should have exactly 1 bucket"), info->CountByVersion.Num(), 1);
	}
}

static void CheckProjectManifest_RecordFileVersion_VersionChangeMovesBucket(FAutomationTestBase& Test)
{
	FSGDTAProjectManifest manifest;
	const FSGDTASerializerFormat testFormat(1);
	const FSGDynamicTextAssetVersion versionOld(2, 0, 0);
	const FSGDynamicTextAssetVersion versionNew(2, 1, 0);
	const FString pathA = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("MoveBucketA"));
	const FString pathB = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("MoveBucketB"));

	manifest.RecordFileVersion(pathA, testFormat, versionOld);
	manifest.RecordFileVersion(pathB, testFormat, versionOld);
	manifest.RecordFileVersion(pathA, testFormat, versionNew);

	const FSGDTASerializerFormatVersionInfo* info = manifest.GetInfoForSerializer(testFormat);
	Test.TestNotNull(TEXT("VersionChangeMovesBucket: Format info should exist after first upgrade"), info);
	if (info)
	{
		Test.TestEqual(TEXT("VersionChangeMovesBucket: TotalFileCount should stay 2 after moving A"), info->TotalFileCount, 2);
		Test.TestEqual(TEXT("VersionChangeMovesBucket: Count for 2.0.0 should be 1 after moving A"), SGProjectManifestTestUtils::GetBucketCount(*info, versionOld), 1);
		Test.TestEqual(TEXT("VersionChangeMovesBucket: Count for 2.1.0 should be 1 after moving A"), SGProjectManifestTestUtils::GetBucketCount(*info, versionNew), 1);
		Test.TestEqual(TEXT("VersionChangeMovesBucket: LowestFound should be 2.0.0 while B is still at 2.0.0"), info->LowestFound, versionOld);
		Test.TestEqual(TEXT("VersionChangeMovesBucket: HighestFound should be 2.1.0"), info->HighestFound, versionNew);
	}

	manifest.RecordFileVersion(pathB, testFormat, versionNew);

	info = manifest.GetInfoForSerializer(testFormat);
	Test.TestNotNull(TEXT("VersionChangeMovesBucket: Format info should exist after second upgrade"), info);
	if (info)
	{
		Test.TestEqual(TEXT("VersionChangeMovesBucket: TotalFileCount should stay 2 after moving B"), info->TotalFileCount, 2);
		Test.TestFalse(TEXT("VersionChangeMovesBucket: Empty 2.0.0 bucket should be removed"), info->CountByVersion.Contains(versionOld.ToString()));
		Test.TestEqual(TEXT("VersionChangeMovesBucket: Count for 2.1.0 should be 2"), SGProjectManifestTestUtils::GetBucketCount(*info, versionNew), 2);
		Test.TestEqual(TEXT("VersionChangeMovesBucket: LowestFound should be recomputed to 2.1.0"), info->LowestFound, versionNew);
		Test.TestEqual(TEXT("VersionChangeMovesBucket: HighestFound should be 2.1.0"), info->HighestFound, versionNew);
	}

	// Moving a file to another serializer removes the now-empty serializer entry
	const FSGDTASerializerFormat otherFormat(2);
	manifest.RecordFileVersion(pathA, otherFormat, versionNew);
	manifest.RecordFileVersion(pathB, otherFormat, versionNew);

	Test.TestNull(TEXT("VersionChangeMovesBucket: Serializer with no remaining files should be removed"), manifest.GetInfoForSerializer(testFormat));
	const FSGDTASerializerFormatVersionInfo* otherInfo = manifest.GetInfoForSerializer(otherFormat);
	Test.TestNotNull(TEXT("VersionChangeMovesBucket: Other serializer info should exist"), otherInfo);
	if (otherInfo)
	{
		Test.TestEqual(TEXT("VersionChangeMovesBucket: Other serializer TotalFileCount should be 2"), otherInfo->TotalFileCount, 2);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectManifest_RecordFileVersion_Contributions,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ProjectManifest.RecordFileVersion.Contributions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectManifest_RecordFileVersion_Contributions::RunTest(const FString& Parameters)
{
	CheckProjectManifest_RecordFileVersion_TracksData(*this);
	CheckProjectManifest_RecordFileVersion_SamePathIsIdempotent(*this);
	CheckProjectManifest_RecordFileVersion_VersionChangeMovesBucket(*this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectManifest_RecordFileVersionIfChanged_ReportsAggregateChanges,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ProjectManifest.RecordFileVersionIfChanged.ReportsAggregateChanges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectManifest_RecordFileVersionIfChanged_ReportsAggregateChanges::RunTest(const FString& Parameters)
{
	FSGDTAProjectManifest manifest;
	const FSGDTASerializerFormat testFormat(1);
	const FSGDynamicTextAssetVersion firstVersion(1, 0, 0);
	const FSGDynamicTextAssetVersion nextVersion(2, 0, 0);
	const FString trackedPath = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("ChangedContribution"));

	TestTrue(TEXT("Recording a new contribution should report an aggregate change"),
		manifest.RecordFileVersionIfChanged(trackedPath, testFormat, firstVersion));
	TestFalse(TEXT("Recording an identical contribution should report no aggregate change"),
		manifest.RecordFileVersionIfChanged(trackedPath, testFormat, firstVersion));
	TestTrue(TEXT("Changing the version contribution should report an aggregate change"),
		manifest.RecordFileVersionIfChanged(trackedPath, testFormat, nextVersion));

	const FSGDTASerializerFormatVersionInfo* info = manifest.GetInfoForSerializer(testFormat);
	TestNotNull(TEXT("Serializer info should remain after changing the contribution"), info);
	if (info)
	{
		TestEqual(TEXT("Changing one path should preserve TotalFileCount"), info->TotalFileCount, 1);
		TestFalse(TEXT("The old version bucket should be removed"),
			info->CountByVersion.Contains(firstVersion.ToString()));
		TestEqual(TEXT("The new version bucket should have one file"),
			SGProjectManifestTestUtils::GetBucketCount(*info, nextVersion), 1);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectManifest_RecordFileVersion_PathNormalization,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ProjectManifest.RecordFileVersion.PathNormalization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectManifest_RecordFileVersion_PathNormalization::RunTest(const FString& Parameters)
{
	FSGDTAProjectManifest manifest;
	const FSGDTASerializerFormat testFormat(1);
	const FSGDynamicTextAssetVersion testVersion(2, 0, 0);

	const FString relativePath = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("Normalization"));
	const FString fullPath = FPaths::ConvertRelativePathToFull(relativePath);
	const FString backslashPath = fullPath.Replace(TEXT("/"), TEXT("\\"));
	FString repeatedSeparatorPath = fullPath;
	const int32 separatorIndex = repeatedSeparatorPath.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, 1);
	if (separatorIndex != INDEX_NONE)
	{
		repeatedSeparatorPath.InsertAt(separatorIndex, TEXT('/'));
	}
	const FString upperCasePath = fullPath.ToUpper();
	const bool bCaseVariantIsSamePath = FPaths::IsSamePath(fullPath, upperCasePath);
	const FString parentDirPath = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("SGDynamicTextAssets"), TEXT("Unrelated"), TEXT(".."),
		TEXT("ProjectManifestTests"), TEXT("Normalization.dta.json"));

	TestTrue(TEXT("Repeated-separator test path should contain duplicate separators"), repeatedSeparatorPath.Contains(TEXT("//")));
	manifest.RecordFileVersion(relativePath, testFormat, testVersion);
	manifest.RecordFileVersion(fullPath, testFormat, testVersion);
	manifest.RecordFileVersion(backslashPath, testFormat, testVersion);
	manifest.RecordFileVersion(repeatedSeparatorPath, testFormat, testVersion);
	manifest.RecordFileVersion(parentDirPath, testFormat, testVersion);

	const FSGDTASerializerFormatVersionInfo* info = manifest.GetInfoForSerializer(testFormat);
	TestNotNull(TEXT("Format info should exist"), info);
	if (info)
	{
		TestEqual(TEXT("Same-case full, duplicate-separator and parent-directory paths should count once"), info->TotalFileCount, 1);
		TestEqual(TEXT("Count for 2.0.0 should be 1"), SGProjectManifestTestUtils::GetBucketCount(*info, testVersion), 1);
	}

	manifest.RecordFileVersion(upperCasePath, testFormat, testVersion);
	info = manifest.GetInfoForSerializer(testFormat);
	TestNotNull(TEXT("Format info should exist after recording a case variant"), info);
	if (info)
	{
		const int32 expectedFileCount = bCaseVariantIsSamePath ? 1 : 2;
		TestEqual(TEXT("Case-variant tracking should follow FPaths::IsSamePath"), info->TotalFileCount, expectedFileCount);
	}

	if (!bCaseVariantIsSamePath)
	{
		FSGDTAProjectManifest caseRenameManifest;
		caseRenameManifest.RecordFileVersion(fullPath, testFormat, testVersion);
		TestTrue(TEXT("A case-distinct rename should move the tracked path"),
			caseRenameManifest.RenameTrackedFile(fullPath, upperCasePath));
		TestFalse(TEXT("The old case-sensitive path should no longer be tracked"),
			caseRenameManifest.RemoveTrackedFile(fullPath));
		TestTrue(TEXT("The renamed case-sensitive path should remain tracked"),
			caseRenameManifest.RemoveTrackedFile(upperCasePath));

		TestTrue(TEXT("Removing the case variant should remove its own contribution"),
			manifest.RemoveTrackedFile(upperCasePath));
		info = manifest.GetInfoForSerializer(testFormat);
		TestNotNull(TEXT("The original path should remain tracked"), info);
		if (info)
		{
			TestEqual(TEXT("Removing a case-distinct path should preserve the original contribution"),
				info->TotalFileCount, 1);
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectManifest_ResetFormatVersionData_ClearsPathTracking,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ProjectManifest.ResetFormatVersionData.ClearsPathTracking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectManifest_ResetFormatVersionData_ClearsPathTracking::RunTest(const FString& Parameters)
{
	FSGDTAProjectManifest manifest;
	const FSGDTASerializerFormat testFormat(1);
	const FSGDynamicTextAssetVersion versionOld(2, 0, 0);
	const FSGDynamicTextAssetVersion versionNew(2, 1, 0);
	const FString pathA = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("ResetA"));

	manifest.RecordFileVersion(pathA, testFormat, versionOld);
	manifest.ResetFormatVersionData();

	TestTrue(TEXT("Aggregates should be empty after reset"), manifest.GetAllFormatVersions().IsEmpty());

	// If the old contribution survived the reset, this would try to subtract a 2.0.0 file that no longer exists
	manifest.RecordFileVersion(pathA, testFormat, versionNew);

	const FSGDTASerializerFormatVersionInfo* info = manifest.GetInfoForSerializer(testFormat);
	TestNotNull(TEXT("Format info should exist"), info);
	if (info)
	{
		TestEqual(TEXT("TotalFileCount should be 1 after reset and re-record"), info->TotalFileCount, 1);
		TestEqual(TEXT("CountByVersion should have exactly 1 bucket"), info->CountByVersion.Num(), 1);
		TestEqual(TEXT("Count for 2.1.0 should be 1"), SGProjectManifestTestUtils::GetBucketCount(*info, versionNew), 1);
		TestEqual(TEXT("LowestFound should be 2.1.0"), info->LowestFound, versionNew);
	}

	// Recording the same path again after the reset is still idempotent
	manifest.RecordFileVersion(pathA, testFormat, versionNew);
	info = manifest.GetInfoForSerializer(testFormat);
	TestNotNull(TEXT("Format info should still exist after re-recording"), info);
	if (info)
	{
		TestEqual(TEXT("TotalFileCount should stay 1 after re-recording the same path"), info->TotalFileCount, 1);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectManifest_LoadFromFile_ClearsPathTracking,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ProjectManifest.LoadFromFile.ClearsPathTracking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectManifest_LoadFromFile_ClearsPathTracking::RunTest(const FString& Parameters)
{
	const TCHAR* subDir = TEXT("ProjectManifest_LoadClearsPathTracking");
	const FString manifestFilePath = SGProjectManifestTestUtils::GetTestFilePath(subDir);

	FSGDTAProjectManifest manifest;
	manifest.SetOrganizationVersion(FSGDTAProjectManifest::CURRENT_ORGANIZATION_VERSION);
	const FSGDTASerializerFormat testFormat(1);
	const FSGDynamicTextAssetVersion testVersion(2, 0, 0);
	const FString pathA = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("LoadClearsA"));
	const FString pathB = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("LoadClearsB"));

	manifest.RecordFileVersion(pathA, testFormat, testVersion);
	manifest.RecordFileVersion(pathB, testFormat, testVersion);
	TestTrue(TEXT("SaveToFile should succeed"), manifest.SaveToFile(manifestFilePath));
	TestTrue(TEXT("LoadFromFile should succeed"), manifest.LoadFromFile(manifestFilePath));

	// Loaded aggregates carry no per-file identity, so re-recording a file adds to the loaded total.
	// This is the accepted limitation until the next full scan resets and rebuilds the counts.
	manifest.RecordFileVersion(pathA, testFormat, testVersion);

	const FSGDTASerializerFormatVersionInfo* info = manifest.GetInfoForSerializer(testFormat);
	TestNotNull(TEXT("Format info should exist"), info);
	if (info)
	{
		TestEqual(TEXT("TotalFileCount should be the loaded total plus one"), info->TotalFileCount, 3);
		TestEqual(TEXT("Count for 2.0.0 should be the loaded count plus one"), SGProjectManifestTestUtils::GetBucketCount(*info, testVersion), 3);
	}

	// The file is tracked again after the first post-load record, so further saves are idempotent
	manifest.RecordFileVersion(pathA, testFormat, testVersion);
	info = manifest.GetInfoForSerializer(testFormat);
	TestNotNull(TEXT("Format info should still exist after re-recording"), info);
	if (info)
	{
		TestEqual(TEXT("TotalFileCount should stay 3 after re-recording the same path"), info->TotalFileCount, 3);
	}

	SGProjectManifestTestUtils::Cleanup(subDir);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectManifest_RecordFileVersion_RoundTripOmitsPathTracking,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ProjectManifest.RecordFileVersion.RoundTripOmitsPathTracking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectManifest_RecordFileVersion_RoundTripOmitsPathTracking::RunTest(const FString& Parameters)
{
	const TCHAR* subDir = TEXT("ProjectManifest_PathTrackingRoundTrip");
	const FString firstFilePath = SGProjectManifestTestUtils::GetTestFilePath(subDir);
	const FString secondFilePath = FPaths::Combine(SGProjectManifestTestUtils::GetTestDir(subDir), TEXT("ProjectManifest_Second.json"));

	FSGDTAProjectManifest source;
	source.SetOrganizationVersion(FSGDTAProjectManifest::CURRENT_ORGANIZATION_VERSION);
	const FSGDTASerializerFormat testFormat(1);
	const FSGDynamicTextAssetVersion testVersion(2, 0, 0);
	const FString pathA = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("RoundTripTrackedA"));
	const FString pathB = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("RoundTripTrackedB"));

	source.RecordFileVersion(pathA, testFormat, testVersion);
	source.RecordFileVersion(pathB, testFormat, testVersion);
	TestTrue(TEXT("First SaveToFile should succeed"), source.SaveToFile(firstFilePath));

	// Simulates repeated editor saves of an unchanged file
	source.RecordFileVersion(pathA, testFormat, testVersion);
	source.RecordFileVersion(pathA, testFormat, testVersion);
	TestTrue(TEXT("Second SaveToFile should succeed"), source.SaveToFile(secondFilePath));

	FString firstContents;
	FString secondContents;
	TestTrue(TEXT("First manifest should be readable"), FFileHelper::LoadFileToString(firstContents, *firstFilePath));
	TestTrue(TEXT("Second manifest should be readable"), FFileHelper::LoadFileToString(secondContents, *secondFilePath));
	TestEqual(TEXT("Re-recording unchanged files should produce byte-identical manifest content"), secondContents, firstContents);
	TestFalse(TEXT("Manifest JSON should not contain tracked file names"), firstContents.Contains(TEXT("RoundTripTracked")));

	FSGDTAProjectManifest loaded;
	TestTrue(TEXT("LoadFromFile should succeed"), loaded.LoadFromFile(firstFilePath));
	const FSGDTASerializerFormatVersionInfo* info = loaded.GetInfoForSerializer(testFormat);
	TestNotNull(TEXT("Loaded format info should exist"), info);
	if (info)
	{
		TestEqual(TEXT("Loaded TotalFileCount should be 2"), info->TotalFileCount, 2);
		TestEqual(TEXT("Loaded count for 2.0.0 should be 2"), SGProjectManifestTestUtils::GetBucketCount(*info, testVersion), 2);
	}

	SGProjectManifestTestUtils::Cleanup(subDir);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectManifest_RemoveTrackedFile_Contributions,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ProjectManifest.RemoveTrackedFile.Contributions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectManifest_RemoveTrackedFile_Contributions::RunTest(const FString& Parameters)
{
	{
		FSGDTAProjectManifest manifest;
		const FSGDTASerializerFormat testFormat(1);
		const FSGDynamicTextAssetVersion testVersion(2, 0, 0);
		const FString trackedPath = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("RemoveTracked"));
		const FString fullPath = FPaths::ConvertRelativePathToFull(trackedPath);
		const FString backslashPath = fullPath.Replace(TEXT("/"), TEXT("\\"));

		manifest.RecordFileVersion(trackedPath, testFormat, testVersion);
		TestTrue(TEXT("RemovesContribution: Removing a tracked path should report success"),
			manifest.RemoveTrackedFile(backslashPath));
		TestNull(TEXT("RemovesContribution: Removing the only contribution should drop its serializer entry"),
			manifest.GetInfoForSerializer(testFormat));
	}

	{
		FSGDTAProjectManifest manifest;
		const FSGDTASerializerFormat testFormat(1);
		const FSGDynamicTextAssetVersion testVersion(2, 0, 0);
		const FString trackedPath = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("RemoveStillTracked"));
		const FString untrackedPath = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("RemoveUntracked"));

		manifest.RecordFileVersion(trackedPath, testFormat, testVersion);
		TestFalse(TEXT("UntrackedIsIgnored: Removing an untracked path should report false"), manifest.RemoveTrackedFile(untrackedPath));
		TestFalse(TEXT("UntrackedIsIgnored: Removing an empty path should report false"), manifest.RemoveTrackedFile(FString()));

		const FSGDTASerializerFormatVersionInfo* info = manifest.GetInfoForSerializer(testFormat);
		TestNotNull(TEXT("UntrackedIsIgnored: Tracked serializer info should remain"), info);
		if (info)
		{
			TestEqual(TEXT("UntrackedIsIgnored: An untracked removal should preserve TotalFileCount"), info->TotalFileCount, 1);
			TestEqual(TEXT("UntrackedIsIgnored: An untracked removal should preserve the version bucket"),
				SGProjectManifestTestUtils::GetBucketCount(*info, testVersion), 1);
		}
	}

	{
		FSGDTAProjectManifest manifest;
		const FSGDTASerializerFormat testFormat(1);
		const FSGDynamicTextAssetVersion lowVersion(1, 0, 0);
		const FSGDynamicTextAssetVersion middleVersion(2, 0, 0);
		const FSGDynamicTextAssetVersion highVersion(3, 0, 0);
		const FString lowPath = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("RemoveLow"));
		const FString middlePath = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("RemoveMiddle"));
		const FString highPath = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("RemoveHigh"));

		manifest.RecordFileVersion(lowPath, testFormat, lowVersion);
		manifest.RecordFileVersion(middlePath, testFormat, middleVersion);
		manifest.RecordFileVersion(highPath, testFormat, highVersion);

		TestTrue(TEXT("DropsBucketAndRecomputesBounds: Removing the low-version contribution should succeed"), manifest.RemoveTrackedFile(lowPath));
		const FSGDTASerializerFormatVersionInfo* info = manifest.GetInfoForSerializer(testFormat);
		TestNotNull(TEXT("DropsBucketAndRecomputesBounds: Serializer info should remain after removing one contribution"), info);
		if (info)
		{
			TestFalse(TEXT("DropsBucketAndRecomputesBounds: The now-empty low-version bucket should be removed"),
				info->CountByVersion.Contains(lowVersion.ToString()));
			TestEqual(TEXT("DropsBucketAndRecomputesBounds: LowestFound should move to the remaining middle version"), info->LowestFound, middleVersion);
			TestEqual(TEXT("DropsBucketAndRecomputesBounds: HighestFound should remain the high version"), info->HighestFound, highVersion);
		}

		TestTrue(TEXT("DropsBucketAndRecomputesBounds: Removing the high-version contribution should succeed"), manifest.RemoveTrackedFile(highPath));
		info = manifest.GetInfoForSerializer(testFormat);
		TestNotNull(TEXT("DropsBucketAndRecomputesBounds: Serializer info should remain with one contribution"), info);
		if (info)
		{
			TestEqual(TEXT("DropsBucketAndRecomputesBounds: Both bounds should match the remaining version"), info->LowestFound, middleVersion);
			TestEqual(TEXT("DropsBucketAndRecomputesBounds: Both bounds should match the remaining version"), info->HighestFound, middleVersion);
			TestEqual(TEXT("DropsBucketAndRecomputesBounds: Only the middle version bucket should remain"), info->CountByVersion.Num(), 1);
		}

		TestTrue(TEXT("DropsBucketAndRecomputesBounds: Removing the final contribution should succeed"), manifest.RemoveTrackedFile(middlePath));
		TestNull(TEXT("DropsBucketAndRecomputesBounds: Removing the final contribution should drop the serializer entry"),
			manifest.GetInfoForSerializer(testFormat));
	}
	return true;
}

static void CheckProjectManifest_RenameTrackedFile_MovesContribution(FAutomationTestBase& Test)
{
	FSGDTAProjectManifest manifest;
	const FSGDTASerializerFormat testFormat(1);
	const FSGDynamicTextAssetVersion testVersion(2, 0, 0);
	const FString oldPath = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("RenameOld"));
	const FString newPath = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("RenameNew"));

	manifest.RecordFileVersion(oldPath, testFormat, testVersion);
	Test.TestTrue(TEXT("MovesContribution: Renaming a tracked path should report it was tracked"), manifest.RenameTrackedFile(oldPath, newPath));

	const FSGDTASerializerFormatVersionInfo* info = manifest.GetInfoForSerializer(testFormat);
	Test.TestNotNull(TEXT("MovesContribution: Format info should exist after the rename"), info);
	if (info)
	{
		Test.TestEqual(TEXT("MovesContribution: TotalFileCount should stay 1 after the rename"), info->TotalFileCount, 1);
	}

	// Saving under the new path replaces the moved contribution instead of adding a second one
	manifest.RecordFileVersion(newPath, testFormat, testVersion);

	info = manifest.GetInfoForSerializer(testFormat);
	Test.TestNotNull(TEXT("MovesContribution: Format info should exist after saving under the new path"), info);
	if (info)
	{
		Test.TestEqual(TEXT("MovesContribution: TotalFileCount should stay 1 after saving under the new path"), info->TotalFileCount, 1);
		Test.TestEqual(TEXT("MovesContribution: Count for 2.0.0 should be 1"), SGProjectManifestTestUtils::GetBucketCount(*info, testVersion), 1);
	}

	// The old path is no longer tracked, so a new file created there counts separately
	manifest.RecordFileVersion(oldPath, testFormat, testVersion);

	info = manifest.GetInfoForSerializer(testFormat);
	Test.TestNotNull(TEXT("MovesContribution: Format info should exist after reusing the old path"), info);
	if (info)
	{
		Test.TestEqual(TEXT("MovesContribution: TotalFileCount should be 2 once a new file uses the old path"), info->TotalFileCount, 2);
	}
}

static void CheckProjectManifest_RenameTrackedFile_UntrackedIsIgnored(FAutomationTestBase& Test)
{
	FSGDTAProjectManifest manifest;
	const FSGDTASerializerFormat testFormat(1);
	const FSGDynamicTextAssetVersion testVersion(2, 0, 0);
	const FString trackedPath = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("UntrackedTracked"));
	const FString untrackedOldPath = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("UntrackedOld"));
	const FString untrackedNewPath = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("UntrackedNew"));

	Test.TestFalse(TEXT("UntrackedIsIgnored: Renaming in an empty manifest should report untracked"), manifest.RenameTrackedFile(untrackedOldPath, untrackedNewPath));
	Test.TestFalse(TEXT("UntrackedIsIgnored: Empty paths should report untracked"), manifest.RenameTrackedFile(FString(), untrackedNewPath));
	Test.TestNull(TEXT("UntrackedIsIgnored: No format info should be created by an untracked rename"), manifest.GetInfoForSerializer(testFormat));

	manifest.RecordFileVersion(trackedPath, testFormat, testVersion);
	Test.TestFalse(TEXT("UntrackedIsIgnored: Renaming an untracked path should report untracked"), manifest.RenameTrackedFile(untrackedOldPath, untrackedNewPath));

	const FSGDTASerializerFormatVersionInfo* info = manifest.GetInfoForSerializer(testFormat);
	Test.TestNotNull(TEXT("UntrackedIsIgnored: Format info should exist"), info);
	if (info)
	{
		Test.TestEqual(TEXT("UntrackedIsIgnored: TotalFileCount should stay 1"), info->TotalFileCount, 1);
	}
}

static void CheckProjectManifest_RenameTrackedFile_TrackedDestinationRemovesDuplicate(FAutomationTestBase& Test)
{
	FSGDTAProjectManifest manifest;
	const FSGDTASerializerFormat testFormat(1);
	const FSGDynamicTextAssetVersion testVersion(2, 0, 0);
	const FString oldPath = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("DuplicateOld"));
	const FString newPath = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("DuplicateNew"));

	manifest.RecordFileVersion(oldPath, testFormat, testVersion);
	manifest.RecordFileVersion(newPath, testFormat, testVersion);
	Test.TestTrue(TEXT("TrackedDestinationRemovesDuplicate: Renaming a tracked path should report it was tracked"), manifest.RenameTrackedFile(oldPath, newPath));

	const FSGDTASerializerFormatVersionInfo* info = manifest.GetInfoForSerializer(testFormat);
	Test.TestNotNull(TEXT("TrackedDestinationRemovesDuplicate: Format info should exist"), info);
	if (info)
	{
		Test.TestEqual(TEXT("TrackedDestinationRemovesDuplicate: TotalFileCount should drop to 1 when the destination was already tracked"), info->TotalFileCount, 1);
		Test.TestEqual(TEXT("TrackedDestinationRemovesDuplicate: Count for 2.0.0 should be 1"), SGProjectManifestTestUtils::GetBucketCount(*info, testVersion), 1);
	}
}

static void CheckProjectManifest_RenameTrackedFile_ConversionMovesSerializer(FAutomationTestBase& Test)
{
	FSGDTAProjectManifest manifest;
	const FSGDTASerializerFormat sourceFormat(1);
	const FSGDTASerializerFormat targetFormat(2);
	const FSGDynamicTextAssetVersion sourceVersion(2, 0, 0);
	const FSGDynamicTextAssetVersion targetVersion(1, 0, 0);
	const FString sourcePath = SGProjectManifestTestUtils::GetFakeDTAPath(TEXT("ConvertSource"));
	const FString targetPath = FPaths::ChangeExtension(sourcePath, TEXT(".yaml"));

	// Mirrors the scan subsystem's rename handling: move the contribution, then re-record from the converted file
	manifest.RecordFileVersion(sourcePath, sourceFormat, sourceVersion);
	Test.TestTrue(TEXT("ConversionMovesSerializer: Converting a tracked path should report it was tracked"), manifest.RenameTrackedFile(sourcePath, targetPath));
	manifest.RecordFileVersion(targetPath, targetFormat, targetVersion);

	Test.TestNull(TEXT("ConversionMovesSerializer: Source serializer should have no remaining files"), manifest.GetInfoForSerializer(sourceFormat));
	const FSGDTASerializerFormatVersionInfo* info = manifest.GetInfoForSerializer(targetFormat);
	Test.TestNotNull(TEXT("ConversionMovesSerializer: Target serializer info should exist"), info);
	if (info)
	{
		Test.TestEqual(TEXT("ConversionMovesSerializer: Target TotalFileCount should be 1"), info->TotalFileCount, 1);
		Test.TestEqual(TEXT("ConversionMovesSerializer: Target count for 1.0.0 should be 1"), SGProjectManifestTestUtils::GetBucketCount(*info, targetVersion), 1);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FProjectManifest_RenameTrackedFile_Contributions,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Management.ProjectManifest.RenameTrackedFile.Contributions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FProjectManifest_RenameTrackedFile_Contributions::RunTest(const FString& Parameters)
{
	CheckProjectManifest_RenameTrackedFile_MovesContribution(*this);
	CheckProjectManifest_RenameTrackedFile_UntrackedIsIgnored(*this);
	CheckProjectManifest_RenameTrackedFile_TrackedDestinationRemovesDuplicate(*this);
	CheckProjectManifest_RenameTrackedFile_ConversionMovesSerializer(*this);
	return true;
}
