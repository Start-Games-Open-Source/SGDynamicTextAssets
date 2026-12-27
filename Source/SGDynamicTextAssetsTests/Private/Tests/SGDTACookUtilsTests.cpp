// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Core/SGDynamicTextAsset.h"
#include "Core/SGDynamicTextAssetId.h"
#include "Core/SGDynamicTextAssetTypeId.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Management/SGDTACookManifest.h"
#include "Management/SGDTACookManifestBinaryHeader.h"
#include "Management/SGDTATypeManifest.h"
#include "Management/SGDTAFileManager.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/SGDTASerializer.h"
#include "Settings/ProjectPackagingSettings.h"
#include "Settings/SGDTASettings.h"
#include "Statics/SGDTAConstants.h"
#include "Tests/SGDTABundleTestTypes.h"
#include "Tests/SGDTAInstancedTestTypes.h"
#include "Tests/SGDTAManifestTestScope.h"
#include "Tests/SGDynamicTextAssetUnitTest.h"
#include "UObject/UnrealType.h"
#include "Utilities/SGDTACookUtils.h"

namespace SGDTACookUtilsTestUtils
{
	/** Well-formed TypeId that no type manifest contains. */
	constexpr const TCHAR* UNRESOLVED_TYPE_ID = TEXT("0BADC0DE-5EED-4A11-8C0F-FEEDFACE0031");

	/** Id used for the generated source files. */
	constexpr const TCHAR* SOURCE_ID = TEXT("5A7E0031111142228333444455556666");

	/** Returns a fresh, empty directory under ProjectSavedDir()/SGDynamicTextAssetTests/CookUtils/. */
	FString MakeTempDir(const TCHAR* Name)
	{
		const FString directory = FPaths::ConvertRelativePathToFull(
			FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SGDynamicTextAssetTests/CookUtils"), Name));
		IFileManager::Get().DeleteDirectory(*directory, false, true);
		IFileManager::Get().MakeDirectory(*directory, true);
		return directory;
	}

	/**
	 * Writes a source DTA file whose type field holds TypeFieldValue instead of the base class's TypeId.
	 * The content comes from the format's own serializer, so the file structure is valid for that format.
	 */
	bool WriteTypeFieldFile(FAutomationTestBase& Test, const FString& FilePath, const TCHAR* Extension, const FSGDynamicTextAssetId& Id, const FString& TypeFieldValue)
	{
		TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForExtension(Extension);
		USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
		if (!Test.TestTrue(FString::Printf(TEXT("A serializer should be registered for %s"), Extension), serializer.IsValid())
			|| !Test.TestNotNull(TEXT("Registry should exist"), registry))
		{
			return false;
		}

		const FSGDynamicTextAssetTypeId baseTypeId = registry->GetTypeIdForClass(USGDynamicTextAsset::StaticClass());
		if (!Test.TestTrue(TEXT("USGDynamicTextAsset should have a TypeId to replace"), baseTypeId.IsValid()))
		{
			return false;
		}

		FString content = serializer->GetDefaultFileContent(USGDynamicTextAsset::StaticClass(), Id, TEXT("type_field_test"));
		const int32 replacedCount = content.ReplaceInline(*baseTypeId.ToString(), *TypeFieldValue);
		if (!Test.TestEqual(FString::Printf(TEXT("Exactly one type field should be replaced in the %s file"), Extension), replacedCount, 1))
		{
			return false;
		}

		return Test.TestTrue(FString::Printf(TEXT("The %s source file should be written"), Extension), FFileHelper::SaveStringToFile(content, *FilePath));
	}

	/** Writes a source DTA file whose type field holds UNRESOLVED_TYPE_ID, a well-formed TypeId that no type manifest contains. */
	bool WriteUnresolvedTypeFile(FAutomationTestBase& Test, const FString& FilePath, const TCHAR* Extension, const FSGDynamicTextAssetId& Id)
	{
		return WriteTypeFieldFile(Test, FilePath, Extension, Id, FSGDynamicTextAssetTypeId::FromString(UNRESOLVED_TYPE_ID).ToString());
	}

	/**
	 * Writes the default .dta.json of the first registered DTA class whose default file passes validation to FilePath.
	 * The plugin's own test classes are hidden and get no TypeId, so this uses a class the project registers.
	 *
	 * @return False when no registered class qualifies
	 */
	bool WriteCookableSource(const FString& FilePath)
	{
		USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
		TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForExtension(TEXT(".dta.json"));
		if (!registry || !serializer.IsValid())
		{
			return false;
		}

		TArray<UClass*> candidates;
		registry->GetAllInstantiableClasses(candidates);
		for (UClass* candidate : candidates)
		{
			if (!registry->GetTypeIdForClass(candidate).IsValid())
			{
				continue;
			}

			TArray<FString> validationErrors;
			const FString content = serializer->GetDefaultFileContent(candidate, FSGDynamicTextAssetId::NewGeneratedId(), TEXT("cook_source"));
			if (FFileHelper::SaveStringToFile(content, *FilePath) && FSGDynamicTextAssetCookUtils::ValidateDynamicTextAssetFile(FilePath, validationErrors))
			{
				return true;
			}
		}

		return false;
	}

	/** Writes a placeholder cooked binary {Id}.dta.bin with the given content into Directory and returns its path. */
	FString WriteCookedBinary(FAutomationTestBase& Test, const FString& Directory, const FSGDynamicTextAssetId& Id, const FString& Content)
	{
		const FString path = FPaths::Combine(Directory, Id.ToString() + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
		Test.TestTrue(FString::Printf(TEXT("Setup: the binary %s should be written"), *Id.ToString()), FFileHelper::SaveStringToFile(Content, *path));
		return path;
	}

	/** Returns a soft reference to the path. The asset does not have to exist. */
	TSoftObjectPtr<UObject> MakeSoftRef(const TCHAR* Path)
	{
		return TSoftObjectPtr<UObject>(FSoftObjectPath(Path));
	}

	/** Checks that a property walk found the expected packages and no other. */
	void CheckPackageNames(FAutomationTestBase& Test, const TCHAR* CaseName, const TSet<FName>& PackageNames, const TArray<FName>& ExpectedNames)
	{
		const FString foundNames = FString::JoinBy(PackageNames, TEXT(", "), [](const FName& Name) { return Name.ToString(); });
		Test.TestEqual(FString::Printf(TEXT("%s: number of packages (found: %s)"), CaseName, *foundNames), PackageNames.Num(), ExpectedNames.Num());
		for (const FName& expectedName : ExpectedNames)
		{
			Test.TestTrue(FString::Printf(TEXT("%s: %s should be found"), CaseName, *expectedName.ToString()), PackageNames.Contains(expectedName));
		}
	}
}

/**
 * Test: CleanCookedDirectory deletes the cooked files of the given directory only
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_CleanTargetsGivenDirectory,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.CleanTargetsGivenDirectory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_CleanTargetsGivenDirectory::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	const FString dirA = MakeTempDir(TEXT("CleanTargetA"));
	const FString dirB = MakeTempDir(TEXT("CleanTargetB"));

	const FString binA = FPaths::Combine(dirA, TEXT("Cooked") + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
	const FString generatedDirA = FPaths::Combine(dirA, TEXT("_Generated"));
	const FString sentinelB = FPaths::Combine(dirB, TEXT("Sentinel") + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
	// The clean is not recursive: unrelated files and nested .dta.bin files in the target must survive
	const FString keepA = FPaths::Combine(dirA, TEXT("Keep.txt"));
	const FString nestedBinA = FPaths::Combine(dirA, TEXT("Sub"), TEXT("Nested") + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);

	TestTrue(TEXT("Setup: the .dta.bin in directory A should be written"), FFileHelper::SaveStringToFile(TEXT("A"), *binA));
	TestTrue(TEXT("Setup: the _Generated manifest in directory A should be written"), FFileHelper::SaveStringToFile(TEXT("A"), *FPaths::Combine(generatedDirA, TEXT("dta_manifest.bin"))));
	TestTrue(TEXT("Setup: Keep.txt in directory A should be written"), FFileHelper::SaveStringToFile(TEXT("A"), *keepA));
	TestTrue(TEXT("Setup: the nested .dta.bin in directory A should be written"), FFileHelper::SaveStringToFile(TEXT("A"), *nestedBinA));
	TestTrue(TEXT("Setup: the sentinel in directory B should be written"), FFileHelper::SaveStringToFile(TEXT("B"), *sentinelB));

	TestTrue(TEXT("Cleaning directory A should succeed"), FSGDynamicTextAssetCookUtils::CleanCookedDirectory(dirA));
	TestFalse(TEXT("The .dta.bin in directory A should be deleted"), IFileManager::Get().FileExists(*binA));
	TestFalse(TEXT("_Generated in directory A should be deleted"), IFileManager::Get().DirectoryExists(*generatedDirA));
	TestTrue(TEXT("An unrelated file in directory A should survive"), IFileManager::Get().FileExists(*keepA));
	TestTrue(TEXT("A nested .dta.bin in directory A should survive"), IFileManager::Get().FileExists(*nestedBinA));
	TestTrue(TEXT("Directory A should still exist while it holds other files"), IFileManager::Get().DirectoryExists(*dirA));
	TestTrue(TEXT("The sentinel .dta.bin in directory B should survive"), IFileManager::Get().FileExists(*sentinelB));

	IFileManager::Get().DeleteDirectory(*dirA, false, true);
	IFileManager::Get().DeleteDirectory(*dirB, false, true);

	return true;
}

/**
 * Test: CleanCookedDirectory refuses the DTA source root and the other protected locations, deleting nothing
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_CleanRefusesSourceRoot,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.CleanRefusesSourceRoot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_CleanRefusesSourceRoot::RunTest(const FString& Parameters)
{
	const FString sourceRoot = FSGDynamicTextAssetFileManager::GetDynamicTextAssetsRootPath();
	const FString fullSourceRoot = FPaths::ConvertRelativePathToFull(sourceRoot);

	// None of these targets can delete anything even if the refusal regressed: the missing folders do not
	// exist, and the real directories have no top-level .dta.bin files or _Generated folder
	TArray<FString> protectedTargets =
	{
		sourceRoot,
		// A directory inside the source root (it does not need to exist: the refusal comes first)
		FPaths::Combine(sourceRoot, TEXT("SGDTACookUtilsTests_NotARealFolder")),
		// A parent of the project contains the source root
		FPaths::Combine(FPaths::ProjectDir(), TEXT("..")),
		FSGDynamicTextAssetFileManager::GetInternalFilesRootPath(),
		FPaths::ProjectContentDir(),
		FPaths::ProjectDir(),
		// A trailing '/.' is the same directory
		FPaths::Combine(FPaths::ProjectContentDir(), TEXT(".")),
		FPaths::Combine(FPaths::ProjectDir(), TEXT("."))
	};

	// The source root spelled with a duplicate slash before its root segments, the way -output=/Content/... builds it
	FString fullProjectDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	if (!fullProjectDir.EndsWith(TEXT("/")))
	{
		fullProjectDir += TEXT("/");
	}
	if (TestTrue(TEXT("The source root should be inside the project directory"), fullSourceRoot.StartsWith(fullProjectDir)))
	{
		protectedTargets.Add(fullProjectDir + TEXT("/") + fullSourceRoot.RightChop(fullProjectDir.Len()));
	}

	// Windows drops trailing dots and spaces from the last segment, so both of these open the source root itself
	protectedTargets.Add(fullSourceRoot + TEXT("."));
	protectedTargets.Add(fullSourceRoot + TEXT(" "));

	// A '..' above the drive root cannot be collapsed, so the path is refused rather than compared
	if (fullSourceRoot.Len() > 3 && fullSourceRoot[1] == TEXT(':'))
	{
		protectedTargets.Add(fullSourceRoot.Left(3) + TEXT("../") + fullSourceRoot.RightChop(3) + TEXT("/SGDTACookUtilsTests_NotARealFolder"));
	}

	AddExpectedError(TEXT("Refusing to clean OutputDirectory"), EAutomationExpectedErrorFlags::Contains, protectedTargets.Num());

	TArray<FString> filesBefore;
	IFileManager::Get().FindFilesRecursive(filesBefore, *sourceRoot, TEXT("*"), true, true);

	for (const FString& target : protectedTargets)
	{
		TestFalse(FString::Printf(TEXT("Cleaning a protected target should be refused: %s"), *target),
			FSGDynamicTextAssetCookUtils::CleanCookedDirectory(target));
	}

	TArray<FString> filesAfter;
	IFileManager::Get().FindFilesRecursive(filesAfter, *sourceRoot, TEXT("*"), true, true);
	TestEqual(TEXT("Nothing under the source root should be deleted"), filesAfter.Num(), filesBefore.Num());

	return true;
}

/**
 * Test: a validation failure fails the cook and leaves the previous output untouched, even with the pre-clean enabled
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_ValidationFailureDoesNotClean,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.ValidationFailureDoesNotClean",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_ValidationFailureDoesNotClean::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	const FString sourceDir = MakeTempDir(TEXT("ValidationFailureSource"));
	const FString outputDir = MakeTempDir(TEXT("ValidationFailureOutput"));

	FSGDynamicTextAssetId sourceId;
	sourceId.ParseString(SOURCE_ID);

	const FString sourceFile = FPaths::Combine(sourceDir, TEXT("unresolved_type.dta.json"));
	if (WriteUnresolvedTypeFile(*this, sourceFile, TEXT(".dta.json"), sourceId))
	{
		// Output left by a previous good cook
		const FString previousOutput = TEXT("previous good output");
		const FString sentinelBin = FPaths::Combine(outputDir, sourceId.ToString() + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
		const FString sentinelManifest = FPaths::Combine(outputDir, TEXT("_Generated"), TEXT("dta_manifest.bin"));
		TestTrue(TEXT("Setup: the previous {Id}.dta.bin should be written"), FFileHelper::SaveStringToFile(previousOutput, *sentinelBin));
		TestTrue(TEXT("Setup: the previous dta_manifest.bin should be written"), FFileHelper::SaveStringToFile(previousOutput, *sentinelManifest));

		AddExpectedError(TEXT("failed validation, cook aborted"), EAutomationExpectedErrorFlags::Contains, 1);

		const TArray<FString> sourceFiles = { sourceFile };
		TArray<FString> errors;
		const bool bCooked = FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles(sourceFiles, outputDir, errors, true);

		TestFalse(TEXT("A validation failure should fail the cook"), bCooked);

		FString sentinelBinContent;
		TestTrue(TEXT("The previous {Id}.dta.bin should survive unchanged"),
			FFileHelper::LoadFileToString(sentinelBinContent, *sentinelBin) && sentinelBinContent == previousOutput);

		FString sentinelManifestContent;
		TestTrue(TEXT("The previous _Generated/dta_manifest.bin should survive unchanged"),
			FFileHelper::LoadFileToString(sentinelManifestContent, *sentinelManifest) && sentinelManifestContent == previousOutput);

		const FString typeIdString = FSGDynamicTextAssetTypeId::FromString(UNRESOLVED_TYPE_ID).ToString();
		TestTrue(TEXT("The errors should name the unresolved TypeId"),
			errors.ContainsByPredicate([&typeIdString](const FString& Error) { return Error.Contains(typeIdString); }));
	}

	IFileManager::Get().DeleteDirectory(*sourceDir, false, true);
	IFileManager::Get().DeleteDirectory(*outputDir, false, true);

	return true;
}

/**
 * Test: the cook path's pre-clean empties the output directory it cooks into (an empty source list passes validation)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_CookPathCleansOutputDirectory,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.CookPathCleansOutputDirectory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_CookPathCleansOutputDirectory::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	const FString outputDir = MakeTempDir(TEXT("CookPathClean"));
	const FString staleBin = FPaths::Combine(outputDir, TEXT("Stale") + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
	TestTrue(TEXT("Setup: the stale .dta.bin should be written"), FFileHelper::SaveStringToFile(TEXT("stale"), *staleBin));

	AddExpectedMessage(TEXT("No files found to cook"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	TArray<FString> errors;
	const bool bCooked = FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles(TArray<FString>(), outputDir, errors, true);

	TestTrue(TEXT("Cooking an empty source list should succeed"), bCooked);
	TestTrue(TEXT("Cooking an empty source list should report no errors"), errors.IsEmpty());
	TestFalse(TEXT("The pre-clean should delete the stale .dta.bin in the output directory"), IFileManager::Get().FileExists(*staleBin));

	IFileManager::Get().DeleteDirectory(*outputDir, false, true);

	return true;
}

/**
 * Test: a refused pre-clean aborts the cook with an error instead of cooking into the protected directory
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_CookPathAbortsOnRefusedClean,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.CookPathAbortsOnRefusedClean",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_CookPathAbortsOnRefusedClean::RunTest(const FString& Parameters)
{
	// Inside the source root, so the clean refuses it. It does not exist, so nothing could be deleted even if the refusal regressed.
	const FString protectedOutput = FPaths::Combine(FSGDynamicTextAssetFileManager::GetDynamicTextAssetsRootPath(), TEXT("SGDTACookUtilsTests_NotARealFolder"));

	AddExpectedError(TEXT("Refusing to clean OutputDirectory"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedError(TEXT("Failed to clean OutputDirectory"), EAutomationExpectedErrorFlags::Contains, 1);

	// An empty source list passes validation, so the clean is the only thing that can fail
	TArray<FString> errors;
	const bool bCooked = FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles(TArray<FString>(), protectedOutput, errors, true);

	TestFalse(TEXT("A refused pre-clean should fail the cook"), bCooked);
	TestFalse(TEXT("A refused pre-clean should be reported in the errors"), errors.IsEmpty());

	return true;
}

/**
 * Test: a class filter that matches no files cooks nothing and deletes nothing in the output directory
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_ClassFilterWithNoMatchDeletesNothing,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.ClassFilterWithNoMatchDeletesNothing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_ClassFilterWithNoMatchDeletesNothing::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	const FString outputDir = MakeTempDir(TEXT("ClassFilterNoMatch"));
	const FString previousBin = FPaths::Combine(outputDir, TEXT("Previous") + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
	TestTrue(TEXT("Setup: the previous .dta.bin should be written"), FFileHelper::SaveStringToFile(TEXT("previous good output"), *previousBin));

	AddExpectedMessage(TEXT("No files match ClassFilter"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	// Force the pre-clean on so that a clean moved before collection would delete the output and fail this test
	USGDynamicTextAssetSettings* settings = USGDynamicTextAssetSettings::Get();
	const bool bPreviousCleanSetting = settings->ShouldCleanCookedDirectoryBeforeCook();
	settings->bCleanCookedDirectoryBeforeCook = true;

	// Scans the project's real DTA sources read-only; no class has this name
	TArray<FString> errors;
	const bool bCooked = FSGDynamicTextAssetCookUtils::CookAllDynamicTextAssets(outputDir, TEXT("SGDTACookUtilsTestsNoSuchClass"), errors, false);

	settings->bCleanCookedDirectoryBeforeCook = bPreviousCleanSetting;

	TestTrue(TEXT("A class filter with no matches should succeed"), bCooked);
	TestTrue(TEXT("A class filter with no matches should report no errors"), errors.IsEmpty());
	TestTrue(TEXT("The existing output should be left in place"), IFileManager::Get().FileExists(*previousBin));

	IFileManager::Get().DeleteDirectory(*outputDir, false, true);

	return true;
}

#if PLATFORM_WINDOWS
/**
 * Test: CleanCookedDirectory returns false when a .dta.bin cannot be deleted (a read-only file on Windows)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_CleanReportsFailedDelete,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.CleanReportsFailedDelete",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_CleanReportsFailedDelete::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	const FString outputDir = MakeTempDir(TEXT("CleanFailedDelete"));
	const FString lockedBin = FPaths::Combine(outputDir, TEXT("Locked") + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
	IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();

	if (TestTrue(TEXT("Setup: the locked .dta.bin should be written"), FFileHelper::SaveStringToFile(TEXT("locked"), *lockedBin))
		&& TestTrue(TEXT("Setup: the .dta.bin should be made read-only"), platformFile.SetReadOnly(*lockedBin, true)))
	{
		AddExpectedError(TEXT("Failed to delete File"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedMessage(TEXT("Error deleting file"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		AddExpectedMessage(TEXT("is incomplete"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

		TestFalse(TEXT("A failed delete should make the clean return false"), FSGDynamicTextAssetCookUtils::CleanCookedDirectory(outputDir));
		TestTrue(TEXT("The read-only .dta.bin should still exist"), platformFile.FileExists(*lockedBin));
	}

	platformFile.SetReadOnly(*lockedBin, false);
	IFileManager::Get().DeleteDirectory(*outputDir, false, true);

	return true;
}
#endif

/**
 * Test: the cooked directory is staged as UFS from config alone (the plugin's Config/Game.ini), with no code writing it
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_CookedDirectoryStagedAsUFS,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.CookedDirectoryStagedAsUFS",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_CookedDirectoryStagedAsUFS::RunTest(const FString& Parameters)
{
	const UProjectPackagingSettings* packagingSettings = GetDefault<UProjectPackagingSettings>();
	if (!TestNotNull(TEXT("Project packaging settings should exist"), packagingSettings))
	{
		return false;
	}

	const bool bStaged = packagingSettings->DirectoriesToAlwaysStageAsUFS.ContainsByPredicate([](const FDirectoryPath& Directory)
	{
		return Directory.Path.Equals(TEXT("_SGDynamicTextAssetsCooked"), ESearchCase::IgnoreCase);
	});
	TestTrue(TEXT("DirectoriesToAlwaysStageAsUFS should contain _SGDynamicTextAssetsCooked"), bStaged);

	return true;
}

/**
 * Test: a well-formed but unresolved TypeId is reported as such, not as an empty type field, in every text format
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_UnresolvedTypeIdMessage,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.UnresolvedTypeIdMessage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_UnresolvedTypeIdMessage::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	const FString sourceDir = MakeTempDir(TEXT("UnresolvedTypeId"));

	FSGDynamicTextAssetId sourceId;
	sourceId.ParseString(SOURCE_ID);

	const FString typeIdString = FSGDynamicTextAssetTypeId::FromString(UNRESOLVED_TYPE_ID).ToString();
	const FString emptyTypeMessage = FString::Printf(TEXT("Empty %s field"), *ISGDynamicTextAssetSerializer::KEY_TYPE);
	const TCHAR* extensions[] = { TEXT(".dta.json"), TEXT(".dta.xml"), TEXT(".dta.yaml") };

	for (const TCHAR* extension : extensions)
	{
		const FString sourceFile = FPaths::Combine(sourceDir, FString(TEXT("unresolved_type")) + extension);
		if (!WriteUnresolvedTypeFile(*this, sourceFile, extension, sourceId))
		{
			continue;
		}

		TArray<FString> errors;
		TestFalse(FString::Printf(TEXT("Validation should fail for the %s file"), extension),
			FSGDynamicTextAssetCookUtils::ValidateDynamicTextAssetFile(sourceFile, errors));

		const bool bReportsUnresolvedTypeId = errors.ContainsByPredicate([&typeIdString](const FString& Error)
		{
			return Error.Contains(typeIdString) && Error.Contains(TEXT("does not resolve to a registered DTA class"));
		});
		TestTrue(FString::Printf(TEXT("The %s error should name the TypeId and say it does not resolve"), extension), bReportsUnresolvedTypeId);

		const bool bReportsEmptyType = errors.ContainsByPredicate([&emptyTypeMessage](const FString& Error)
		{
			return Error.Contains(emptyTypeMessage);
		});
		TestFalse(FString::Printf(TEXT("The %s error should not say the type field is empty"), extension), bReportsEmptyType);
	}

	IFileManager::Get().DeleteDirectory(*sourceDir, false, true);

	return true;
}

/**
 * Test: a class-filtered merge carries over the other classes' entries unchanged and leaves their binaries alone
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_ClassFilter_CarriesOverOtherClasses,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.ClassFilter.CarriesOverOtherClasses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_ClassFilter_CarriesOverOtherClasses::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	const FString outputDir = MakeTempDir(TEXT("ClassFilterCarriesOver"));
	const FSGDynamicTextAssetId idA1 = FSGDynamicTextAssetId::NewGeneratedId();
	const FSGDynamicTextAssetId idB1 = FSGDynamicTextAssetId::NewGeneratedId();
	const FSGDynamicTextAssetTypeId typeA = FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid());
	const FSGDynamicTextAssetTypeId typeB = FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid());

	const FString binaryA1 = WriteCookedBinary(*this, outputDir, idA1, TEXT("A1 re-cooked"));
	const FString binaryB1 = WriteCookedBinary(*this, outputDir, idB1, TEXT("B1 previous"));

	FSGDynamicTextAssetCookManifest existingManifest;
	existingManifest.AddEntry(idA1, TEXT("UClassA"), TEXT("a_one_old"), typeA);
	existingManifest.AddEntry(idB1, TEXT("UClassB"), TEXT("b_one"), typeB);

	FSGDynamicTextAssetCookManifest manifest;
	manifest.AddEntry(idA1, TEXT("UClassA"), TEXT("a_one"), typeA);

	TestTrue(TEXT("The merge should succeed"),
		FSGDynamicTextAssetCookUtils::MergeExistingManifestForClassFilter(existingManifest, outputDir, TEXT("UClassA"), true, manifest));
	TestEqual(TEXT("The merged manifest should hold the re-cooked and the carried-over entry"), manifest.Num(), 2);

	const FSGDynamicTextAssetCookManifestEntry* entryB1 = manifest.FindById(idB1);
	if (TestNotNull(TEXT("B1 should be carried over"), entryB1))
	{
		TestEqual(TEXT("B1's ClassName should be unchanged"), entryB1->ClassName, FString(TEXT("UClassB")));
		TestEqual(TEXT("B1's UserFacingId should be unchanged"), entryB1->UserFacingId, FString(TEXT("b_one")));
		TestTrue(TEXT("B1's AssetTypeId should be unchanged"), entryB1->AssetTypeId == typeB);
	}

	const FSGDynamicTextAssetCookManifestEntry* entryA1 = manifest.FindById(idA1);
	TestTrue(TEXT("A1 should keep the re-cooked values"), entryA1 != nullptr && entryA1->UserFacingId == TEXT("a_one"));

	FString contentB1;
	TestTrue(TEXT("B1's binary should be unchanged"), FFileHelper::LoadFileToString(contentB1, *binaryB1) && contentB1 == TEXT("B1 previous"));

	FString contentA1;
	TestTrue(TEXT("A1's re-cooked binary should survive the merge"), FFileHelper::LoadFileToString(contentA1, *binaryA1) && contentA1 == TEXT("A1 re-cooked"));

	IFileManager::Get().DeleteDirectory(*outputDir, false, true);

	return true;
}

/**
 * Test: a class-filtered merge does not carry over another class's entry whose binary is missing
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_ClassFilter_DropsEntriesWithMissingBinaries,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.ClassFilter.DropsEntriesWithMissingBinaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_ClassFilter_DropsEntriesWithMissingBinaries::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	const FString outputDir = MakeTempDir(TEXT("ClassFilterMissingBinaries"));
	const FSGDynamicTextAssetId idA1 = FSGDynamicTextAssetId::NewGeneratedId();
	const FSGDynamicTextAssetId idB1 = FSGDynamicTextAssetId::NewGeneratedId();
	const FSGDynamicTextAssetId idB2 = FSGDynamicTextAssetId::NewGeneratedId();
	const FSGDynamicTextAssetTypeId typeB = FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid());

	WriteCookedBinary(*this, outputDir, idA1, TEXT("A1 re-cooked"));
	WriteCookedBinary(*this, outputDir, idB1, TEXT("B1 previous"));
	// No binary for B2

	FSGDynamicTextAssetCookManifest existingManifest;
	existingManifest.AddEntry(idB1, TEXT("UClassB"), TEXT("b_one"), typeB);
	existingManifest.AddEntry(idB2, TEXT("UClassB"), TEXT("b_two"), typeB);

	FSGDynamicTextAssetCookManifest manifest;
	manifest.AddEntry(idA1, TEXT("UClassA"), TEXT("a_one"), FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid()));

	TestTrue(TEXT("The merge should succeed"),
		FSGDynamicTextAssetCookUtils::MergeExistingManifestForClassFilter(existingManifest, outputDir, TEXT("UClassA"), true, manifest));
	TestNotNull(TEXT("B1, whose binary exists, should be carried over"), manifest.FindById(idB1));
	TestNull(TEXT("B2, whose binary is missing, should not be carried over"), manifest.FindById(idB2));
	TestEqual(TEXT("The merged manifest should hold A1 and B1 only"), manifest.Num(), 2);

	IFileManager::Get().DeleteDirectory(*outputDir, false, true);

	return true;
}

/**
 * Test: an Id listed under another class and re-cooked as the filtered class appears once, with the new values
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_ClassFilter_NoDuplicateOnRecook,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.ClassFilter.NoDuplicateOnRecook",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_ClassFilter_NoDuplicateOnRecook::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	const FString outputDir = MakeTempDir(TEXT("ClassFilterNoDuplicate"));
	const FSGDynamicTextAssetId movedId = FSGDynamicTextAssetId::NewGeneratedId();

	WriteCookedBinary(*this, outputDir, movedId, TEXT("re-cooked as ClassA"));

	FSGDynamicTextAssetCookManifest existingManifest;
	existingManifest.AddEntry(movedId, TEXT("UClassB"), TEXT("old_name"), FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid()));

	FSGDynamicTextAssetCookManifest manifest;
	manifest.AddEntry(movedId, TEXT("UClassA"), TEXT("new_name"), FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid()));

	TestTrue(TEXT("The merge should succeed"),
		FSGDynamicTextAssetCookUtils::MergeExistingManifestForClassFilter(existingManifest, outputDir, TEXT("UClassA"), true, manifest));
	TestEqual(TEXT("The Id should appear exactly once"), manifest.Num(), 1);

	const FSGDynamicTextAssetCookManifestEntry* entry = manifest.FindById(movedId);
	if (TestNotNull(TEXT("The re-cooked entry should be present"), entry))
	{
		TestEqual(TEXT("The entry should have the new ClassName"), entry->ClassName, FString(TEXT("UClassA")));
		TestEqual(TEXT("The entry should have the new UserFacingId"), entry->UserFacingId, FString(TEXT("new_name")));
	}

	TArray<const FSGDynamicTextAssetCookManifestEntry*> classBEntries;
	manifest.FindByClassName(TEXT("UClassB"), classBEntries);
	TestEqual(TEXT("No entry should be left under the old class"), classBEntries.Num(), 0);

	IFileManager::Get().DeleteDirectory(*outputDir, false, true);

	return true;
}

/**
 * Test: a filtered-class entry that was not re-cooked is dropped, and its binary is deleted only when cleaning is enabled
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_ClassFilter_DeletesStaleFilteredBinariesOnlyWhenCleaning,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.ClassFilter.DeletesStaleFilteredBinariesOnlyWhenCleaning",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_ClassFilter_DeletesStaleFilteredBinariesOnlyWhenCleaning::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	const FString outputDir = MakeTempDir(TEXT("ClassFilterStaleBinaries"));
	const FSGDynamicTextAssetId idA1 = FSGDynamicTextAssetId::NewGeneratedId();
	const FSGDynamicTextAssetId idA2 = FSGDynamicTextAssetId::NewGeneratedId();
	const FSGDynamicTextAssetTypeId typeA = FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid());

	FSGDynamicTextAssetCookManifest existingManifest;
	existingManifest.AddEntry(idA1, TEXT("UClassA"), TEXT("a_one"), typeA);
	existingManifest.AddEntry(idA2, TEXT("UClassA"), TEXT("a_two"), typeA);

	const FString binaryA1 = WriteCookedBinary(*this, outputDir, idA1, TEXT("A1 re-cooked"));

	for (const bool bDeleteStale : { true, false })
	{
		const FString binaryA2 = WriteCookedBinary(*this, outputDir, idA2, TEXT("A2 stale"));

		FSGDynamicTextAssetCookManifest manifest;
		manifest.AddEntry(idA1, TEXT("UClassA"), TEXT("a_one"), typeA);

		TestTrue(FString::Printf(TEXT("The merge should succeed (DeleteStale %d)"), bDeleteStale),
			FSGDynamicTextAssetCookUtils::MergeExistingManifestForClassFilter(existingManifest, outputDir, TEXT("UClassA"), bDeleteStale, manifest));
		TestNull(FString::Printf(TEXT("A2 should be dropped from the manifest (DeleteStale %d)"), bDeleteStale), manifest.FindById(idA2));
		TestTrue(FString::Printf(TEXT("A2's binary should exist only when stale binaries are kept (DeleteStale %d)"), bDeleteStale),
			IFileManager::Get().FileExists(*binaryA2) == !bDeleteStale);

		FString contentA1;
		TestTrue(FString::Printf(TEXT("A1's re-cooked binary should survive the merge (DeleteStale %d)"), bDeleteStale),
			FFileHelper::LoadFileToString(contentA1, *binaryA1) && contentA1 == TEXT("A1 re-cooked"));
		TestNotNull(FString::Printf(TEXT("A1 should stay in the manifest (DeleteStale %d)"), bDeleteStale), manifest.FindById(idA1));
	}

	IFileManager::Get().DeleteDirectory(*outputDir, false, true);

	return true;
}

/**
 * Test: the class match ignores case and a leading U followed by an uppercase letter on either name, and the manifest carry-over uses the same match
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_ClassFilter_ClassNameMatchNormalizesPrefix,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.ClassFilter.ClassNameMatchNormalizesPrefix",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_ClassFilter_ClassNameMatchNormalizesPrefix::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	TestTrue(TEXT("UTestDataAssetA should match the filter TestDataAssetA"), FSGDynamicTextAssetCookUtils::DoesClassNameMatchFilter(TEXT("UTestDataAssetA"), TEXT("TestDataAssetA")));
	TestTrue(TEXT("TestDataAssetA should match the filter UTestDataAssetA"), FSGDynamicTextAssetCookUtils::DoesClassNameMatchFilter(TEXT("TestDataAssetA"), TEXT("UTestDataAssetA")));
	TestTrue(TEXT("The match should ignore case"), FSGDynamicTextAssetCookUtils::DoesClassNameMatchFilter(TEXT("testdataasseta"), TEXT("UTestDataAssetA")));
	TestFalse(TEXT("TestDataAssetAB should not match the filter TestDataAssetA"), FSGDynamicTextAssetCookUtils::DoesClassNameMatchFilter(TEXT("TestDataAssetAB"), TEXT("TestDataAssetA")));
	TestFalse(TEXT("UTestDataAssetB should not match the filter UTestDataAssetA"), FSGDynamicTextAssetCookUtils::DoesClassNameMatchFilter(TEXT("UTestDataAssetB"), TEXT("UTestDataAssetA")));
	TestTrue(TEXT("UnitData should match the filter UUnitData"), FSGDynamicTextAssetCookUtils::DoesClassNameMatchFilter(TEXT("UnitData"), TEXT("UUnitData")));
	TestTrue(TEXT("UnitData should match the filter UnitData (a U followed by a lowercase letter is kept)"), FSGDynamicTextAssetCookUtils::DoesClassNameMatchFilter(TEXT("UnitData"), TEXT("UnitData")));
	TestFalse(TEXT("UnitData should not match the filter nitData"), FSGDynamicTextAssetCookUtils::DoesClassNameMatchFilter(TEXT("UnitData"), TEXT("nitData")));

	// An entry stored without the prefix counts as the filtered class, so it is not carried over
	const FString outputDir = MakeTempDir(TEXT("ClassFilterPrefix"));
	const FSGDynamicTextAssetId staleId = FSGDynamicTextAssetId::NewGeneratedId();
	WriteCookedBinary(*this, outputDir, staleId, TEXT("stale"));

	FSGDynamicTextAssetCookManifest existingManifest;
	existingManifest.AddEntry(staleId, TEXT("TestDataAssetA"), TEXT("stale"), FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid()));

	FSGDynamicTextAssetCookManifest manifest;
	TestTrue(TEXT("The merge should succeed"),
		FSGDynamicTextAssetCookUtils::MergeExistingManifestForClassFilter(existingManifest, outputDir, TEXT("UTestDataAssetA"), false, manifest));
	TestNull(TEXT("An entry of the filtered class written without the U prefix should not be carried over"), manifest.FindById(staleId));

	IFileManager::Get().DeleteDirectory(*outputDir, false, true);

	return true;
}

/**
 * Test: a class-filtered cook fails, writing nothing, when the existing manifest cannot be loaded
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_ClassFilter_UnreadableExistingManifestFails,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.ClassFilter.UnreadableExistingManifestFails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_ClassFilter_UnreadableExistingManifestFails::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	const FString outputDir = MakeTempDir(TEXT("ClassFilterUnreadableManifest"));
	const FString generatedDir = FPaths::Combine(outputDir, TEXT("_Generated"));
	const FString manifestPath = FPaths::Combine(generatedDir, FSGDynamicTextAssetCookManifestBinaryHeader::BINARY_MANIFEST_FILENAME);

	FSGDynamicTextAssetCookManifest savedManifest;
	savedManifest.AddEntry(FSGDynamicTextAssetId::NewGeneratedId(), TEXT("UClassB"), TEXT("b_one"), FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid()));

	TArray<uint8> corruptBytes;
	if (TestTrue(TEXT("Setup: the manifest should be saved"), savedManifest.SaveToFileBinary(generatedDir))
		&& TestTrue(TEXT("Setup: the manifest should be read back"), FFileHelper::LoadFileToArray(corruptBytes, *manifestPath))
		&& TestTrue(TEXT("Setup: the manifest should be longer than its header"), corruptBytes.Num() > static_cast<int32>(FSGDynamicTextAssetCookManifestBinaryHeader::HEADER_SIZE)))
	{
		// One flipped byte in the first entry breaks the content hash
		corruptBytes[static_cast<int32>(FSGDynamicTextAssetCookManifestBinaryHeader::HEADER_SIZE)] ^= 0xFF;
		TestTrue(TEXT("Setup: the corrupted manifest should be written"), FFileHelper::SaveArrayToFile(corruptBytes, *manifestPath));

		AddExpectedError(TEXT("Content hash mismatch"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(TEXT("cannot be loaded"), EAutomationExpectedErrorFlags::Contains, 1);

		// An empty source list reaches the manifest load, which runs before anything is written
		TArray<FString> errors;
		const bool bCooked = FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles(TArray<FString>(), outputDir, errors, true, TEXT("UClassA"));

		TestFalse(TEXT("A filtered cook with an unreadable manifest should fail"), bCooked);
		TestFalse(TEXT("The failure should be reported in the errors"), errors.IsEmpty());

		TArray<uint8> bytesAfter;
		TestTrue(TEXT("The existing manifest file should be left unchanged"),
			FFileHelper::LoadFileToArray(bytesAfter, *manifestPath) && bytesAfter == corruptBytes);
	}

	IFileManager::Get().DeleteDirectory(*outputDir, false, true);

	return true;
}

/**
 * Test: a class-filtered cook with a readable manifest leaves the other classes' output alone, even with the pre-clean on
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_ClassFilter_CookKeepsOtherClassesOutput,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.ClassFilter.CookKeepsOtherClassesOutput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_ClassFilter_CookKeepsOtherClassesOutput::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	const FString outputDir = MakeTempDir(TEXT("ClassFilterCookKeepsOthers"));
	const FString generatedDir = FPaths::Combine(outputDir, TEXT("_Generated"));
	const FString manifestPath = FPaths::Combine(generatedDir, FSGDynamicTextAssetCookManifestBinaryHeader::BINARY_MANIFEST_FILENAME);
	const FSGDynamicTextAssetId idB1 = FSGDynamicTextAssetId::NewGeneratedId();

	const FString binaryB1 = WriteCookedBinary(*this, outputDir, idB1, TEXT("B1 previous"));

	FSGDynamicTextAssetCookManifest savedManifest;
	savedManifest.AddEntry(idB1, TEXT("UClassB"), TEXT("b_one"), FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid()));

	TArray<uint8> manifestBefore;
	if (TestTrue(TEXT("Setup: the manifest should be saved"), savedManifest.SaveToFileBinary(generatedDir))
		&& TestTrue(TEXT("Setup: the manifest should be read back"), FFileHelper::LoadFileToArray(manifestBefore, *manifestPath)))
	{
		AddExpectedMessage(TEXT("No files found to cook"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

		// An empty source list passes validation and the manifest load, then returns before the cook pass
		TArray<FString> errors;
		const bool bCooked = FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles(TArray<FString>(), outputDir, errors, true, TEXT("UClassA"));

		TestTrue(TEXT("The filtered cook should succeed"), bCooked);
		TestTrue(TEXT("The filtered cook should report no errors"), errors.IsEmpty());

		FString contentB1;
		TestTrue(TEXT("The other class's binary should be unchanged (no whole-directory clean)"),
			FFileHelper::LoadFileToString(contentB1, *binaryB1) && contentB1 == TEXT("B1 previous"));

		TArray<uint8> manifestAfter;
		TestTrue(TEXT("The manifest should be unchanged"),
			FFileHelper::LoadFileToArray(manifestAfter, *manifestPath) && manifestAfter == manifestBefore);
	}

	IFileManager::Get().DeleteDirectory(*outputDir, false, true);

	return true;
}

/**
 * Test: with the pre-clean on, a class-filtered cook refuses a protected output directory, and so does stale deletion in the merge
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_ClassFilter_RefusesProtectedOutput,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.ClassFilter.RefusesProtectedOutput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_ClassFilter_RefusesProtectedOutput::RunTest(const FString& Parameters)
{
	// Inside the source root, so it is protected. It does not exist, so nothing could be deleted even if a refusal regressed.
	const FString protectedOutput = FPaths::Combine(FSGDynamicTextAssetFileManager::GetDynamicTextAssetsRootPath(), TEXT("SGDTACookUtilsTests_NotARealFolder"));

	AddExpectedError(TEXT("Refusing to cook ClassFilter"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedError(TEXT("Refusing to delete stale binaries"), EAutomationExpectedErrorFlags::Contains, 1);

	TArray<FString> errors;
	TestFalse(TEXT("A filtered cook into a protected directory should fail when the pre-clean is on"),
		FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles(TArray<FString>(), protectedOutput, errors, true, TEXT("UClassA")));
	TestFalse(TEXT("The refusal should be reported in the errors"), errors.IsEmpty());
	TestFalse(TEXT("Nothing should be written into the protected directory"), IFileManager::Get().DirectoryExists(*protectedOutput));

	const FSGDynamicTextAssetId staleId = FSGDynamicTextAssetId::NewGeneratedId();
	FSGDynamicTextAssetCookManifest existingManifest;
	existingManifest.AddEntry(staleId, TEXT("UClassA"), TEXT("stale"), FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid()));

	FSGDynamicTextAssetCookManifest manifest;
	TestFalse(TEXT("The merge should refuse stale deletion in a protected directory"),
		FSGDynamicTextAssetCookUtils::MergeExistingManifestForClassFilter(existingManifest, protectedOutput, TEXT("UClassA"), true, manifest));
	TestNull(TEXT("The stale entry should still be dropped"), manifest.FindById(staleId));

	FSGDynamicTextAssetCookManifest manifestWithoutDelete;
	TestTrue(TEXT("Without stale deletion a protected directory is not refused"),
		FSGDynamicTextAssetCookUtils::MergeExistingManifestForClassFilter(existingManifest, protectedOutput, TEXT("UClassA"), false, manifestWithoutDelete));

	return true;
}

/**
 * Test: source selection keeps the filtered class plus every file whose class or Id cannot be read (a mistyped type value
 * and a type value naming a class that is not a DTA class included), skips the files of other existing DTA classes, and
 * selects nothing when no file of the class matched
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_ClassFilter_UnclassifiableSourcesAreSelected,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.ClassFilter.UnclassifiableSourcesAreSelected",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_ClassFilter_UnclassifiableSourcesAreSelected::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	const FString sourceDir = MakeTempDir(TEXT("ClassFilterUnclassifiable"));
	const FString baseClassFile = FPaths::Combine(sourceDir, TEXT("base_class.dta.json"));
	const FString otherClassFile = FPaths::Combine(sourceDir, TEXT("other_class.dta.json"));
	const FString unresolvedFile = FPaths::Combine(sourceDir, TEXT("unresolved_type.dta.json"));
	const FString mistypedFile = FPaths::Combine(sourceDir, TEXT("mistyped_type.dta.json"));
	const FString notDtaClassFile = FPaths::Combine(sourceDir, TEXT("not_a_dta_class.dta.json"));
	const FString malformedFile = FPaths::Combine(sourceDir, TEXT("malformed.dta.json"));
	const FString unsupportedFile = FPaths::Combine(sourceDir, TEXT("notes.txt"));

	FSGDynamicTextAssetId unresolvedId;
	unresolvedId.ParseString(SOURCE_ID);

	// A type value that is not a GUID reads as a legacy class name: a DTA class, no class, and a class that is not a DTA class
	const FString otherClassName = USGDynamicTextAssetUnitTest::StaticClass()->GetName();
	const FString mistypedTypeValue = TEXT("SGDTACookUtilsTestsNoSuchClass");
	const FString notDtaClassName = UObject::StaticClass()->GetName();

	TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForExtension(TEXT(".dta.json"));
	if (TestTrue(TEXT("Setup: a .dta.json serializer should be registered"), serializer.IsValid())
		&& TestTrue(TEXT("Setup: the base-class source should be written"), FFileHelper::SaveStringToFile(
			serializer->GetDefaultFileContent(USGDynamicTextAsset::StaticClass(), FSGDynamicTextAssetId::NewGeneratedId(), TEXT("base_class")), *baseClassFile))
		&& TestFalse(TEXT("Setup: the base-class source should resolve to a class"), FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(baseClassFile).ClassName.IsEmpty())
		&& WriteTypeFieldFile(*this, otherClassFile, TEXT(".dta.json"), FSGDynamicTextAssetId::NewGeneratedId(), otherClassName)
		&& TestEqual(TEXT("Setup: the other-class source should read as that class"), FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(otherClassFile).ClassName, otherClassName)
		&& WriteUnresolvedTypeFile(*this, unresolvedFile, TEXT(".dta.json"), unresolvedId)
		&& WriteTypeFieldFile(*this, mistypedFile, TEXT(".dta.json"), FSGDynamicTextAssetId::NewGeneratedId(), mistypedTypeValue)
		&& TestEqual(TEXT("Setup: the mistyped source should read as a class name that does not exist"), FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(mistypedFile).ClassName, mistypedTypeValue)
		&& WriteTypeFieldFile(*this, notDtaClassFile, TEXT(".dta.json"), FSGDynamicTextAssetId::NewGeneratedId(), notDtaClassName)
		&& TestEqual(TEXT("Setup: the source naming a class that is not a DTA class should read as that class name"), FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(notDtaClassFile).ClassName, notDtaClassName)
		&& TestTrue(TEXT("Setup: the malformed source should be written"), FFileHelper::SaveStringToFile(TEXT("{ this is not valid JSON"), *malformedFile))
		&& TestTrue(TEXT("Setup: the unsupported file should be written"), FFileHelper::SaveStringToFile(TEXT("notes"), *unsupportedFile)))
	{
		const TArray<FString> allFiles = { baseClassFile, otherClassFile, unresolvedFile, mistypedFile, notDtaClassFile, malformedFile, unsupportedFile };

		// The malformed file is read once by each filtered selection below
		AddExpectedMessage(TEXT("Failed to parse JSON"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3);

		TArray<FString> selected;
		FSGDynamicTextAssetCookUtils::SelectSourceFilesForCook(allFiles, TEXT("UClassA"), selected);
		TestTrue(TEXT("With no file of the class, nothing should be selected, not even the unreadable files"), selected.IsEmpty());

		FSGDynamicTextAssetCookUtils::SelectSourceFilesForCook(allFiles, TEXT("USGDynamicTextAsset"), selected);
		TestTrue(TEXT("The base class's file and every unreadable file should be kept, and the other class's file skipped"),
			selected == TArray<FString>({ baseClassFile, unresolvedFile, mistypedFile, notDtaClassFile, malformedFile }));

		FSGDynamicTextAssetCookUtils::SelectSourceFilesForCook(allFiles, TEXT("U") + otherClassName, selected);
		TestTrue(TEXT("The other class's file and every unreadable file should be kept, and the base class's file skipped"),
			selected == TArray<FString>({ otherClassFile, unresolvedFile, mistypedFile, notDtaClassFile, malformedFile }));

		FSGDynamicTextAssetCookUtils::SelectSourceFilesForCook(allFiles, FString(), selected);
		TestTrue(TEXT("Without a filter every supported file should be kept"),
			selected == TArray<FString>({ baseClassFile, otherClassFile, unresolvedFile, mistypedFile, notDtaClassFile, malformedFile }));
	}

	IFileManager::Get().DeleteDirectory(*sourceDir, false, true);

	return true;
}

/**
 * Test: when the existing manifest lists one Id under the filtered class and another class, the binary is kept in either entry order
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_ClassFilter_DuplicateIdAcrossClassesKeepsBinary,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.ClassFilter.DuplicateIdAcrossClassesKeepsBinary",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_ClassFilter_DuplicateIdAcrossClassesKeepsBinary::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	const FString outputDir = MakeTempDir(TEXT("ClassFilterDuplicateId"));
	const FSGDynamicTextAssetId sharedId = FSGDynamicTextAssetId::NewGeneratedId();
	const FSGDynamicTextAssetTypeId typeA = FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid());
	const FSGDynamicTextAssetTypeId typeB = FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid());

	for (const bool bFilteredFirst : { true, false })
	{
		const FString binary = WriteCookedBinary(*this, outputDir, sharedId, TEXT("shared"));

		FSGDynamicTextAssetCookManifest existingManifest;
		if (bFilteredFirst)
		{
			existingManifest.AddEntry(sharedId, TEXT("UClassA"), TEXT("a_stale"), typeA);
			existingManifest.AddEntry(sharedId, TEXT("UClassB"), TEXT("b_live"), typeB);
		}
		else
		{
			existingManifest.AddEntry(sharedId, TEXT("UClassB"), TEXT("b_live"), typeB);
			existingManifest.AddEntry(sharedId, TEXT("UClassA"), TEXT("a_stale"), typeA);
		}

		FSGDynamicTextAssetCookManifest manifest;
		TestTrue(FString::Printf(TEXT("The merge should succeed (FilteredFirst %d)"), bFilteredFirst),
			FSGDynamicTextAssetCookUtils::MergeExistingManifestForClassFilter(existingManifest, outputDir, TEXT("UClassA"), true, manifest));
		TestTrue(FString::Printf(TEXT("The shared binary should be kept (FilteredFirst %d)"), bFilteredFirst), IFileManager::Get().FileExists(*binary));
		TestEqual(FString::Printf(TEXT("The Id should appear once (FilteredFirst %d)"), bFilteredFirst), manifest.Num(), 1);

		const FSGDynamicTextAssetCookManifestEntry* entry = manifest.FindById(sharedId);
		TestTrue(FString::Printf(TEXT("The other class's entry should be carried over (FilteredFirst %d)"), bFilteredFirst),
			entry != nullptr && entry->ClassName == TEXT("UClassB"));
	}

	IFileManager::Get().DeleteDirectory(*outputDir, false, true);

	return true;
}

/**
 * Test: a class-filtered cook of a real source merges the previous manifest and saves it, deleting the stale binary only when cleaning.
 * The source uses the first registered DTA class whose default file passes validation; with none, the test logs a skip.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_ClassFilter_CookMergesAndSavesManifest,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.ClassFilter.CookMergesAndSavesManifest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_ClassFilter_CookMergesAndSavesManifest::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForExtension(TEXT(".dta.json"));
	if (!TestNotNull(TEXT("Registry should exist"), registry)
		|| !TestTrue(TEXT("A .dta.json serializer should be registered"), serializer.IsValid()))
	{
		return false;
	}

	const FString sourceDir = MakeTempDir(TEXT("ClassFilterCookMergeSource"));
	const FString sourceFile = FPaths::Combine(sourceDir, TEXT("cook_merge_source.dta.json"));

	if (!WriteCookableSource(sourceFile))
	{
		AddInfo(TEXT("Skipped: no registered DTA class has a default file that passes validation"));
		IFileManager::Get().DeleteDirectory(*sourceDir, false, true);
		return true;
	}

	const FSGDynamicTextAssetFileInfo sourceInfo = FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(sourceFile);
	const TArray<FString> sourceFiles = { sourceFile };

	const FSGDynamicTextAssetTypeManifest* rootManifest = registry->GetManifestForRootClass(USGDynamicTextAsset::StaticClass());
	if (!TestNotNull(TEXT("USGDynamicTextAsset should have a type manifest in memory"), rootManifest))
	{
		IFileManager::Get().DeleteDirectory(*sourceDir, false, true);
		return false;
	}
	const FString copiedManifestName = rootManifest->GetRootTypeId().ToString() + TEXT(".json");

	for (const bool bDeleteStale : { true, false })
	{
		const FString outputDir = MakeTempDir(bDeleteStale ? TEXT("ClassFilterCookMergeClean") : TEXT("ClassFilterCookMergeKeep"));
		const FString generatedDir = FPaths::Combine(outputDir, TEXT("_Generated"));
		const FSGDynamicTextAssetId otherId = FSGDynamicTextAssetId::NewGeneratedId();
		const FSGDynamicTextAssetId staleId = FSGDynamicTextAssetId::NewGeneratedId();

		const FString otherBinary = WriteCookedBinary(*this, outputDir, otherId, TEXT("other class"));
		const FString staleBinary = WriteCookedBinary(*this, outputDir, staleId, TEXT("stale"));

		FSGDynamicTextAssetCookManifest seededManifest;
		seededManifest.AddEntry(otherId, TEXT("UClassB"), TEXT("other"), FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid()));
		seededManifest.AddEntry(staleId, sourceInfo.ClassName, TEXT("stale"), sourceInfo.AssetTypeId);
		TestTrue(TEXT("Setup: the seeded manifest should be saved"), seededManifest.SaveToFileBinary(generatedDir));

		TArray<FString> errors;
		TestTrue(FString::Printf(TEXT("The filtered cook should succeed (DeleteStale %d)"), bDeleteStale),
			FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles(sourceFiles, outputDir, errors, bDeleteStale, sourceInfo.ClassName));
		TestTrue(FString::Printf(TEXT("The filtered cook should report no errors (DeleteStale %d)"), bDeleteStale), errors.IsEmpty());

		const FString cookedBinary = FPaths::Combine(outputDir, sourceInfo.Id.ToString() + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
		TestTrue(FString::Printf(TEXT("The source should be cooked (DeleteStale %d)"), bDeleteStale), IFileManager::Get().FileExists(*cookedBinary));
		TestTrue(FString::Printf(TEXT("The cook should copy the root type manifest to _Generated/_TypeManifests (DeleteStale %d)"), bDeleteStale),
			IFileManager::Get().FileExists(*FPaths::Combine(generatedDir, TEXT("_TypeManifests"), copiedManifestName)));

		FString otherContent;
		TestTrue(FString::Printf(TEXT("The other class's binary should be unchanged (DeleteStale %d)"), bDeleteStale),
			FFileHelper::LoadFileToString(otherContent, *otherBinary) && otherContent == TEXT("other class"));
		TestTrue(FString::Printf(TEXT("The stale binary should exist only when stale binaries are kept (DeleteStale %d)"), bDeleteStale),
			IFileManager::Get().FileExists(*staleBinary) == !bDeleteStale);

		FSGDynamicTextAssetCookManifest savedManifest;
		if (TestTrue(FString::Printf(TEXT("The merged manifest should load (DeleteStale %d)"), bDeleteStale), savedManifest.LoadFromFileBinary(generatedDir)))
		{
			TestEqual(FString::Printf(TEXT("The saved manifest should hold the cooked and the carried-over entry (DeleteStale %d)"), bDeleteStale), savedManifest.Num(), 2);
			TestNotNull(FString::Printf(TEXT("The cooked source should be in the saved manifest (DeleteStale %d)"), bDeleteStale), savedManifest.FindById(sourceInfo.Id));

			const FSGDynamicTextAssetCookManifestEntry* otherEntry = savedManifest.FindById(otherId);
			TestTrue(FString::Printf(TEXT("The other class's entry should be carried over unchanged (DeleteStale %d)"), bDeleteStale),
				otherEntry != nullptr && otherEntry->ClassName == TEXT("UClassB") && otherEntry->UserFacingId == TEXT("other"));
			TestNull(FString::Printf(TEXT("The stale entry should be dropped (DeleteStale %d)"), bDeleteStale), savedManifest.FindById(staleId));
		}

		IFileManager::Get().DeleteDirectory(*outputDir, false, true);
	}

	IFileManager::Get().DeleteDirectory(*sourceDir, false, true);

	return true;
}

/**
 * Test: when the existing manifest lists one Id twice under another class, that Id is carried over once, as its last entry
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_ClassFilter_DuplicateIdSameClassKeepsLast,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.ClassFilter.DuplicateIdSameClassKeepsLast",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_ClassFilter_DuplicateIdSameClassKeepsLast::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	const FString outputDir = MakeTempDir(TEXT("ClassFilterDuplicateIdSameClass"));
	const FSGDynamicTextAssetId sharedId = FSGDynamicTextAssetId::NewGeneratedId();
	const FSGDynamicTextAssetTypeId typeOld = FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid());
	const FSGDynamicTextAssetTypeId typeNew = FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid());

	const FString binary = WriteCookedBinary(*this, outputDir, sharedId, TEXT("written by the last cooked source"));

	// The binary and the loaded manifest's FindById both match the last entry
	FSGDynamicTextAssetCookManifest existingManifest;
	existingManifest.AddEntry(sharedId, TEXT("UClassB"), TEXT("b_old"), typeOld);
	existingManifest.AddEntry(sharedId, TEXT("UClassB"), TEXT("b_new"), typeNew);

	FSGDynamicTextAssetCookManifest manifest;
	TestTrue(TEXT("The merge should succeed"),
		FSGDynamicTextAssetCookUtils::MergeExistingManifestForClassFilter(existingManifest, outputDir, TEXT("UClassA"), true, manifest));
	TestEqual(TEXT("The Id should be carried over exactly once"), manifest.Num(), 1);

	const FSGDynamicTextAssetCookManifestEntry* entry = manifest.FindById(sharedId);
	TestTrue(TEXT("The last entry should be the one carried over"),
		entry != nullptr && entry->UserFacingId == TEXT("b_new") && entry->AssetTypeId == typeNew);
	TestTrue(TEXT("The binary should be kept"), IFileManager::Get().FileExists(*binary));

	IFileManager::Get().DeleteDirectory(*outputDir, false, true);

	return true;
}

/**
 * Test: the type-manifest copy writes the base root's manifest as _TypeManifests/{RootTypeId}.json, loadable with the same root TypeId.
 * It writes the manifest in memory, so a class whose TypeId is not saved keeps the TypeId that the cook used, and is named in one Warning.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_TypeManifestCopy_WritesRootManifest,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.TypeManifestCopy.WritesRootManifest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_TypeManifestCopy_WritesRootManifest::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	const FSGDynamicTextAssetTypeManifest* rootManifest = registry ? registry->GetManifestForRootClass(USGDynamicTextAsset::StaticClass()) : nullptr;
	if (!TestNotNull(TEXT("USGDynamicTextAsset should have a type manifest in memory"), rootManifest))
	{
		return false;
	}

	const FSGDynamicTextAssetTypeId rootTypeId = rootManifest->GetRootTypeId();
	const FString generatedDir = MakeTempDir(TEXT("TypeManifestCopyWrites"));
	const FString copiedManifestPath = FPaths::Combine(generatedDir, TEXT("_TypeManifests"), rootTypeId.ToString() + TEXT(".json"));

	TArray<FString> errors;
	TestTrue(TEXT("The type-manifest copy should succeed"), FSGDynamicTextAssetCookUtils::CopyTypeManifestsToCookedOutput(generatedDir, errors));
	TestTrue(TEXT("The type-manifest copy should report no errors"), errors.IsEmpty());
	TestTrue(TEXT("The base root's manifest should be written as {RootTypeId}.json"), IFileManager::Get().FileExists(*copiedManifestPath));

	FSGDynamicTextAssetTypeManifest copiedManifest;
	TestTrue(TEXT("The copied manifest should load"), copiedManifest.LoadFromFile(copiedManifestPath));
	TestTrue(TEXT("The copied manifest should have the registry's root TypeId"), copiedManifest.GetRootTypeId() == rootTypeId);

	IFileManager::Get().DeleteDirectory(*generatedDir, false, true);

	// Like a cook of a project whose source manifest does not have the root class yet: it gets a TypeId that this process may not save
	FSGDTAManifestTestScope scope(TEXT("CookFromMemory"));
	scope.SetCanSaveManifests(false);

	const FString sourceFilePath = scope.MakeTypeManifestPath(TEXT("Source"));
	if (!TestTrue(TEXT("Setup: the source manifest should be written"),
		FFileHelper::SaveStringToFile(FSGDTAManifestTestScope::MakeTypeManifestText(TEXT("SGDTAMissingTestClass")), *sourceFilePath)))
	{
		return false;
	}
	scope.SyncTypeManifests(FPaths::GetPath(sourceFilePath));

	const FSGDynamicTextAssetTypeManifest* memoryManifest = registry->GetManifestForRootClass(USGDynamicTextAsset::StaticClass());
	if (!TestNotNull(TEXT("The sync should make a type manifest in memory"), memoryManifest))
	{
		return false;
	}

	AddExpectedErrorPlain(TEXT("Open the editor once"), EAutomationExpectedErrorFlags::Contains, 1);

	const FSGDynamicTextAssetTypeId memoryRootTypeId = memoryManifest->GetRootTypeId();
	const FString cookedDir = scope.MakePath(TEXT("Cooked"));
	TArray<FString> memoryErrors;
	TestTrue(TEXT("A TypeId that is not saved should not fail the type-manifest copy"),
		FSGDynamicTextAssetCookUtils::CopyTypeManifestsToCookedOutput(cookedDir, memoryErrors));
	TestTrue(TEXT("A TypeId that is not saved should add no error"), memoryErrors.IsEmpty());

	FSGDynamicTextAssetTypeManifest cookedManifest;
	TestTrue(TEXT("The manifest written from memory should load"),
		cookedManifest.LoadFromFile(FPaths::Combine(cookedDir, TEXT("_TypeManifests"), memoryRootTypeId.ToString() + TEXT(".json"))));
	TestTrue(TEXT("The manifest written from memory should have the root TypeId of this session"), cookedManifest.GetRootTypeId() == memoryRootTypeId);

	return true;
}

/**
 * Test: a directory blocking _TypeManifests/{RootTypeId}.json makes the type-manifest copy fail with one error naming the root class.
 * A type manifest that cannot be used fails it too, with one error naming the file, and writes nothing.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_TypeManifestCopy_BlockedDestinationFails,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.TypeManifestCopy.BlockedDestinationFails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_TypeManifestCopy_BlockedDestinationFails::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	const FSGDynamicTextAssetTypeManifest* rootManifest = registry ? registry->GetManifestForRootClass(USGDynamicTextAsset::StaticClass()) : nullptr;
	if (!TestNotNull(TEXT("USGDynamicTextAsset should have a type manifest in memory"), rootManifest))
	{
		return false;
	}

	const FString generatedDir = MakeTempDir(TEXT("TypeManifestCopyBlocked"));
	const FString blocker = FPaths::Combine(generatedDir, TEXT("_TypeManifests"), rootManifest->GetRootTypeId().ToString() + TEXT(".json"));

	if (TestTrue(TEXT("Setup: the blocking directory should be created"), IFileManager::Get().MakeDirectory(*blocker, true)))
	{
		AddExpectedError(TEXT("Failed to copy the type manifest"), EAutomationExpectedErrorFlags::Contains, 1);

		TArray<FString> errors;
		TestFalse(TEXT("A blocked destination should fail the type-manifest copy"), FSGDynamicTextAssetCookUtils::CopyTypeManifestsToCookedOutput(generatedDir, errors));
		TestEqual(TEXT("The failure should add exactly one error"), errors.Num(), 1);
		TestTrue(TEXT("The error should name the root class"),
			errors.ContainsByPredicate([](const FString& Error) { return Error.Contains(TEXT("of SGDynamicTextAsset to:")); }));
		TestTrue(TEXT("The blocking directory should be left alone"), IFileManager::Get().DirectoryExists(*blocker));
	}

	IFileManager::Get().DeleteDirectory(*generatedDir, false, true);

	// A source manifest with a merge conflict marker
	FSGDTAManifestTestScope scope(TEXT("CookUnusable"));
	const FString sourceFilePath = scope.MakeTypeManifestPath(TEXT("Source"));
	const FString sourceText = TEXT("<<<<<<< HEAD\n") + FSGDTAManifestTestScope::MakeTypeManifestText(USGDynamicTextAsset::StaticClass()->GetName());
	if (!TestTrue(TEXT("Setup: the unusable source manifest should be written"), FFileHelper::SaveStringToFile(sourceText, *sourceFilePath)))
	{
		return false;
	}

	// The load names the file, and the type-manifest copy names it again
	AddExpectedErrorPlain(sourceFilePath, EAutomationExpectedErrorFlags::Contains, 2);
	scope.SyncTypeManifests(FPaths::GetPath(sourceFilePath));

	const FString cookedDir = scope.MakePath(TEXT("Cooked"));
	TArray<FString> unusableErrors;
	TestFalse(TEXT("A type manifest that cannot be used should fail the type-manifest copy"),
		FSGDynamicTextAssetCookUtils::CopyTypeManifestsToCookedOutput(cookedDir, unusableErrors));
	TestEqual(TEXT("A type manifest that cannot be used should add exactly one error"), unusableErrors.Num(), 1);
	TestTrue(TEXT("The error should name the file"),
		unusableErrors.ContainsByPredicate([&sourceFilePath](const FString& Error) { return Error.Contains(sourceFilePath); }));

	TArray<FString> cookedFiles;
	IFileManager::Get().FindFilesRecursive(cookedFiles, *cookedDir, TEXT("*.json"), true, false);
	TestEqual(TEXT("No type manifest should be written for it"), cookedFiles.Num(), 0);

	return true;
}

/**
 * Test: a file in place of the _TypeManifests directory makes the type-manifest copy fail with one error before copying anything
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_TypeManifestCopy_DirectoryNotCreatableFails,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.TypeManifestCopy.DirectoryNotCreatableFails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_TypeManifestCopy_DirectoryNotCreatableFails::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	const FString generatedDir = MakeTempDir(TEXT("TypeManifestCopyNoDirectory"));
	const FString fileInPlaceOfDirectory = FPaths::Combine(generatedDir, TEXT("_TypeManifests"));

	if (TestTrue(TEXT("Setup: a file named _TypeManifests should be written"), FFileHelper::SaveStringToFile(TEXT("not a directory"), *fileInPlaceOfDirectory)))
	{
		AddExpectedError(TEXT("Failed to create Directory"), EAutomationExpectedErrorFlags::Contains, 1);

		TArray<FString> errors;
		TestFalse(TEXT("An uncreatable _TypeManifests directory should fail the type-manifest copy"), FSGDynamicTextAssetCookUtils::CopyTypeManifestsToCookedOutput(generatedDir, errors));
		TestEqual(TEXT("The failure should add exactly one error"), errors.Num(), 1);
	}

	IFileManager::Get().DeleteDirectory(*generatedDir, false, true);

	return true;
}

/**
 * Test: a cook whose type-manifest copy fails returns false with the copy failure as its only error, so the copy is wired into the cook.
 * The source uses the first registered DTA class whose default file passes validation; with none, the test logs a skip.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_TypeManifestCopy_CookFailsWhenCopyFails,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.TypeManifestCopy.CookFailsWhenCopyFails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_TypeManifestCopy_CookFailsWhenCopyFails::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	const FSGDynamicTextAssetTypeManifest* rootManifest = registry ? registry->GetManifestForRootClass(USGDynamicTextAsset::StaticClass()) : nullptr;
	if (!TestNotNull(TEXT("USGDynamicTextAsset should have a type manifest in memory"), rootManifest))
	{
		return false;
	}

	const FString sourceDir = MakeTempDir(TEXT("TypeManifestCopyCookSource"));
	const FString sourceFile = FPaths::Combine(sourceDir, TEXT("cook_source.dta.json"));
	if (!WriteCookableSource(sourceFile))
	{
		AddInfo(TEXT("Skipped: no registered DTA class has a default file that passes validation"));
		IFileManager::Get().DeleteDirectory(*sourceDir, false, true);
		return true;
	}

	const FString outputDir = MakeTempDir(TEXT("TypeManifestCopyCookOutput"));
	const FString blocker = FPaths::Combine(outputDir, TEXT("_Generated"), TEXT("_TypeManifests"), rootManifest->GetRootTypeId().ToString() + TEXT(".json"));

	if (TestTrue(TEXT("Setup: the blocking directory should be created"), IFileManager::Get().MakeDirectory(*blocker, true)))
	{
		AddExpectedError(TEXT("Failed to copy the type manifest"), EAutomationExpectedErrorFlags::Contains, 1);

		// No pre-clean, which would delete _Generated and the blocker with it
		const TArray<FString> sourceFiles = { sourceFile };
		TArray<FString> errors;
		TestFalse(TEXT("A failed type-manifest copy should fail the cook"),
			FSGDynamicTextAssetCookUtils::CookDynamicTextAssetFiles(sourceFiles, outputDir, errors, false));
		TestEqual(TEXT("The copy failure should be the cook's only error"), errors.Num(), 1);
		TestTrue(TEXT("The cook's error should be the copy failure of the root class"),
			errors.ContainsByPredicate([](const FString& Error) { return Error.Contains(TEXT("of SGDynamicTextAsset to:")); }));
	}

	IFileManager::Get().DeleteDirectory(*outputDir, false, true);
	IFileManager::Get().DeleteDirectory(*sourceDir, false, true);

	return true;
}

#if WITH_DEV_AUTOMATION_TESTS

/** Gives a test access to the private property walker of the cook, so it can walk one object in memory. */
class FSGDTACookUtilsTestAccess
{
public:

	/**
	 * Walks every property of an object, as the cook does for each DTA file.
	 *
	 * @param Object The object to walk
	 * @return Package names of the soft references found
	 */
	static TSet<FName> GatherSoftReferences(const UObject& Object)
	{
		TSet<FName> packageNames;
		for (TFieldIterator<FProperty> propertyItr(Object.GetClass()); propertyItr; ++propertyItr)
		{
			FSGDynamicTextAssetCookUtils::GatherSoftReferencesFromProperty(*propertyItr, &Object, packageNames);
		}
		return packageNames;
	}
};

/**
 * Test: the cook's property walk finds the soft references in the values of a map, directly and inside instanced objects, and nothing else.
 * The first case is a control: it has soft references in map keys, arrays, sets and structs, but none in a map value.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTACookUtils_SoftReferencesInMapValues,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Cook.CookUtils.SoftReferencesInMapValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTACookUtils_SoftReferencesInMapValues::RunTest(const FString& Parameters)
{
	using namespace SGDTACookUtilsTestUtils;

	// Map keys, arrays, sets and structs
	{
		USGDTABundleTestMapKeyAsset* asset = NewObject<USGDTABundleTestMapKeyAsset>();
		asset->MapKeyRefs.Add(MakeSoftRef(TEXT("/Game/SoftRefTest/Key0.Key0")), 0);
		asset->MapKeyRefs.Add(MakeSoftRef(TEXT("/Game/SoftRefTest/Key1.Key1")), 1);
		asset->ArrayRefs.Add(MakeSoftRef(TEXT("/Game/SoftRefTest/Array0.Array0")));
		asset->ArrayRefs.Add(MakeSoftRef(TEXT("/Game/SoftRefTest/Array1.Array1")));
		asset->SetRefs.Add(MakeSoftRef(TEXT("/Game/SoftRefTest/Set0.Set0")));
		asset->SetRefs.Add(MakeSoftRef(TEXT("/Game/SoftRefTest/Set1.Set1")));
		asset->StructWithBundle.StructSoftRef = MakeSoftRef(TEXT("/Game/SoftRefTest/Struct.Struct"));

		CheckPackageNames(*this, TEXT("Map keys, arrays, sets and structs"), FSGDTACookUtilsTestAccess::GatherSoftReferences(*asset),
			{
				TEXT("/Game/SoftRefTest/Key0"), TEXT("/Game/SoftRefTest/Key1"),
				TEXT("/Game/SoftRefTest/Array0"), TEXT("/Game/SoftRefTest/Array1"),
				TEXT("/Game/SoftRefTest/Set0"), TEXT("/Game/SoftRefTest/Set1"),
				TEXT("/Game/SoftRefTest/Struct")
			});
	}

	// Soft references as map values. The null entry adds no package.
	{
		USGDTABundleTestDynamicTextAsset* asset = NewObject<USGDTABundleTestDynamicTextAsset>();
		asset->MapRefs.Add(FName(TEXT("Key0")), MakeSoftRef(TEXT("/Game/SoftRefTest/Value0.Value0")));
		asset->MapRefs.Add(FName(TEXT("Key1")), MakeSoftRef(TEXT("/Game/SoftRefTest/Value1.Value1")));
		asset->MapRefs.Add(FName(TEXT("KeyNull")), TSoftObjectPtr<UObject>());

		CheckPackageNames(*this, TEXT("Soft references as map values"), FSGDTACookUtilsTestAccess::GatherSoftReferences(*asset),
			{ TEXT("/Game/SoftRefTest/Value0"), TEXT("/Game/SoftRefTest/Value1") });
	}

	// Instanced objects as map values, each with a soft reference
	{
		USGDTATestInstancedOwnerDTA* asset = NewObject<USGDTATestInstancedOwnerDTA>();
		USGDTATestInstancedWithSoftRef* firstObject = NewObject<USGDTATestInstancedWithSoftRef>(asset);
		firstObject->SoftRef = MakeSoftRef(TEXT("/Game/SoftRefTest/Instanced0.Instanced0"));
		USGDTATestInstancedWithSoftRef* secondObject = NewObject<USGDTATestInstancedWithSoftRef>(asset);
		secondObject->SoftRef = MakeSoftRef(TEXT("/Game/SoftRefTest/Instanced1.Instanced1"));
		asset->InstancedMap.Add(TEXT("FirstInstancedEntry"), firstObject);
		asset->InstancedMap.Add(TEXT("SecondInstancedEntry"), secondObject);

		CheckPackageNames(*this, TEXT("Instanced objects as map values"), FSGDTACookUtilsTestAccess::GatherSoftReferences(*asset),
			{ TEXT("/Game/SoftRefTest/Instanced0"), TEXT("/Game/SoftRefTest/Instanced1") });
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
