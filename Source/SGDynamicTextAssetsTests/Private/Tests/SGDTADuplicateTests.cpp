// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_WORKER

#include "Misc/FileHelper.h"
#include "Misc/Guid.h"

#include "Core/SGDynamicTextAssetId.h"
#include "Management/SGDTAFileManager.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Statics/SGDTAConstants.h"

#include "Tests/SGDynamicTextAssetUnitTest.h"

namespace SGDTADuplicateTestUtils
{
	class FTempFixtures
	{
	public:
		FTempFixtures()
		{
			if (USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
			{
				TArray<UClass*> registeredBaseClasses;
				registry->GetAllRegisteredBaseClasses(registeredBaseClasses);
				if (!registeredBaseClasses.Contains(USGDynamicTextAssetUnitTest::StaticClass()))
				{
					bRegisteredUnitTestClass =
						registry->RegisterDynamicTextAssetClass(USGDynamicTextAssetUnitTest::StaticClass());
				}
			}
		}

		~FTempFixtures()
		{
			for (const FString& path : PathsToCleanup)
			{
				FSGDynamicTextAssetFileManager::DeleteDynamicTextAssetFile(path);
			}

			if (bRegisteredUnitTestClass)
			{
				if (USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
				{
					registry->UnregisterDynamicTextAssetClass(USGDynamicTextAssetUnitTest::StaticClass());
				}
			}
		}

		FTempFixtures(const FTempFixtures&) = delete;
		FTempFixtures& operator=(const FTempFixtures&) = delete;

		FString MakeUniqueId(const FString& Suffix) const
		{
			return FString::Printf(TEXT("Duplicate_%s_%s"),
				*Suffix, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		}

		bool CreateFixture(const FString& Extension, const FString& Suffix,
			FSGDynamicTextAssetId& OutId, FString& OutPath)
		{
			const bool bCreated = FSGDynamicTextAssetFileManager::CreateDynamicTextAssetFile(
				USGDynamicTextAssetUnitTest::StaticClass(),
				MakeUniqueId(Suffix),
				Extension,
				OutId,
				OutPath);

			Track(OutPath);
			return bCreated;
		}

		void Track(const FString& Path)
		{
			if (!Path.IsEmpty())
			{
				PathsToCleanup.AddUnique(Path);
			}
		}

	private:
		TArray<FString> PathsToCleanup;
		bool bRegisteredUnitTestClass = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTADuplicate_PreservesSourceExtension,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.Duplicate.PreservesSourceExtension",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTADuplicate_PreservesSourceExtension::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);

	SGDTADuplicateTestUtils::FTempFixtures fixtures;
	const TArray<FString> extensions =
	{
		SGDynamicTextAssetConstants::YAML_FILE_EXTENSION,
		SGDynamicTextAssetConstants::XML_FILE_EXTENSION
	};

	for (const FString& extension : extensions)
	{
		FSGDynamicTextAssetId sourceId;
		FString sourcePath;
		if (!TestTrue(FString::Printf(TEXT("Source fixture creation should succeed for %s"), *extension),
			fixtures.CreateFixture(extension, TEXT("Source"), sourceId, sourcePath)))
		{
			return false;
		}

		const FString sourceExtension = FSGDynamicTextAssetFileManager::GetSupportedExtensionForFile(sourcePath);
		TestEqual(TEXT("Supported extension should match the source fixture format"), sourceExtension, extension);

		const FString newUserFacingId = fixtures.MakeUniqueId(TEXT("Copy"));
		const FString expectedPath = FSGDynamicTextAssetFileManager::BuildFilePath(
			USGDynamicTextAssetUnitTest::StaticClass(), newUserFacingId, sourceExtension);

		FSGDynamicTextAssetId newId;
		FString newFilePath;
		const bool bDuplicated = FSGDynamicTextAssetFileManager::DuplicateDynamicTextAsset(
			sourcePath, newUserFacingId, newId, newFilePath, /*bHandleSourceControl*/ false);
		fixtures.Track(newFilePath);

		if (!TestTrue(FString::Printf(TEXT("Duplicate should succeed for %s"), *extension), bDuplicated))
		{
			return false;
		}

		TestEqual(TEXT("Duplicate path should use the source extension formula"), newFilePath, expectedPath);
		TestTrue(TEXT("Duplicate path should end with the source extension"), newFilePath.EndsWith(sourceExtension));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGDTADuplicate_RejectsExistingTargetOfSameFormat,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.FileManager.Duplicate.RejectsExistingTargetOfSameFormat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSGDTADuplicate_RejectsExistingTargetOfSameFormat::RunTest(const FString& Parameters)
{
	AddExpectedMessage(TEXT("No valid Asset Type ID found for class"), EAutomationExpectedMessageFlags::Contains, 0);
	AddExpectedError(TEXT("File already exists"), EAutomationExpectedErrorFlags::Contains, 1);

	SGDTADuplicateTestUtils::FTempFixtures fixtures;
	FSGDynamicTextAssetId sourceId;
	FString sourcePath;
	if (!TestTrue(TEXT("YAML source fixture creation should succeed"),
		fixtures.CreateFixture(SGDynamicTextAssetConstants::YAML_FILE_EXTENSION, TEXT("Source"), sourceId, sourcePath)))
	{
		return false;
	}

	FSGDynamicTextAssetId targetId;
	FString targetPath;
	if (!TestTrue(TEXT("YAML target fixture creation should succeed"),
		fixtures.CreateFixture(SGDynamicTextAssetConstants::YAML_FILE_EXTENSION, TEXT("Target"), targetId, targetPath)))
	{
		return false;
	}

	TArray<uint8> targetContentsBefore;
	if (!TestTrue(TEXT("Existing target contents should be readable"),
		FFileHelper::LoadFileToArray(targetContentsBefore, *targetPath)))
	{
		return false;
	}

	const FString targetUserFacingId = FSGDynamicTextAssetFileManager::ExtractUserFacingIdFromPath(targetPath);
	FSGDynamicTextAssetId newId;
	FString newFilePath;
	const bool bDuplicated = FSGDynamicTextAssetFileManager::DuplicateDynamicTextAsset(
		sourcePath, targetUserFacingId, newId, newFilePath, /*bHandleSourceControl*/ false);

	TestFalse(TEXT("Duplicate should reject an existing same-format target"), bDuplicated);
	TestTrue(TEXT("Failed duplicate should leave the output path empty"), newFilePath.IsEmpty());

	TArray<uint8> targetContentsAfter;
	if (!TestTrue(TEXT("Existing target contents should remain readable"),
		FFileHelper::LoadFileToArray(targetContentsAfter, *targetPath)))
	{
		return false;
	}

	TestTrue(TEXT("Existing target should remain byte-for-byte unchanged"),
		targetContentsAfter == targetContentsBefore);

	return true;
}

#endif // WITH_AUTOMATION_WORKER
