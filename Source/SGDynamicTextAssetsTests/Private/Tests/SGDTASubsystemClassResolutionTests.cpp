// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Core/SGDynamicTextAsset.h"
#include "Core/SGDynamicTextAssetTypeId.h"
#include "Engine/GameInstance.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Management/SGDTAFileManager.h"
#include "Management/SGDynamicTextAssetFileInfo.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Misc/Paths.h"
#include "Subsystem/SGDynamicTextAssetSubsystem.h"
#include "Tests/SGDynamicTextAssetClassResolutionTestAsset.h"
#include "Containers/StringConv.h"
#include "UObject/UObjectHash.h"

namespace SGDTASubsystemClassResolutionTests
{
	TArray<UClass*> BuildCandidateClasses(UClass* RequiredBaseClass)
	{
		TArray<UClass*> candidateClasses;
		if (RequiredBaseClass)
		{
			GetDerivedClasses(RequiredBaseClass, candidateClasses, true);
			candidateClasses.Add(RequiredBaseClass);
		}

		return candidateClasses;
	}

	UClass* FindRegisteredInstantiableChildClass(USGDynamicTextAssetRegistry* Registry)
	{
		if (!Registry)
		{
			return nullptr;
		}

		TArray<UClass*> registeredClasses;
		Registry->GetAllRegisteredClasses(registeredClasses);

		UClass* requiredBaseClass = USGDynamicTextAsset::StaticClass();
		constexpr EClassFlags rejectedClassFlags =
			CLASS_Abstract | CLASS_NewerVersionExists | CLASS_Deprecated;

		for (UClass* candidateClass : registeredClasses)
		{
			if (!candidateClass || candidateClass == requiredBaseClass)
			{
				continue;
			}
			if (!candidateClass->IsChildOf(requiredBaseClass) || candidateClass->HasAnyClassFlags(rejectedClassFlags))
			{
				continue;
			}
			if (!Registry->GetTypeIdForClass(candidateClass).IsValid())
			{
				continue;
			}

			return candidateClass;
		}

		return nullptr;
	}

	FString MakeFileContents(const FString& TypeValue, const FSGDynamicTextAssetId& Id)
	{
		return FString::Printf(
			TEXT("{\"sgFileInformation\":{\"type\":\"%s\",\"version\":\"1.0.0\",\"id\":\"%s\",\"userfacingid\":\"STORY032_Test\",\"fileFormatVersion\":\"2.0.0\"},\"data\":{}}"),
			*TypeValue,
			*Id.ToString());
	}

	struct FScopedTestFiles
	{
		FString RootPath = TEXT("");
		TArray<FString> FilePaths = {};
		bool bRemoveRootPath = false;

		~FScopedTestFiles()
		{
			for (const FString& filePath : FilePaths)
			{
				IFileManager::Get().Delete(*filePath, false, true, true);
			}

			if (bRemoveRootPath)
			{
				IFileManager::Get().DeleteDirectory(*RootPath, false, false);
			}
		}
	};

	bool SaveTestFile(const FString& Contents, const FString& FilePath, FScopedTestFiles& ScopedFiles)
	{
		TUniquePtr<FArchive> fileWriter(
			IFileManager::Get().CreateFileWriter(*FilePath, FILEWRITE_NoReplaceExisting));
		if (!fileWriter.IsValid())
		{
			return false;
		}

		ScopedFiles.FilePaths.Add(FilePath);

		FTCHARToUTF8 utf8Contents(*Contents);
		TArray<uint8> fileBytes;
		fileBytes.Append(
			reinterpret_cast<const uint8*>(utf8Contents.Get()),
			utf8Contents.Length());
		fileWriter->Serialize(fileBytes.GetData(), fileBytes.Num());
		fileWriter->Close();
		return !fileWriter->IsError();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSubsystemClassResolution_CrossModuleSubclass_ResolvesExactClass,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Subsystem.ClassResolution.CrossModuleSubclass",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSubsystemClassResolution_CrossModuleSubclass_ResolvesExactClass::RunTest(const FString& Parameters)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	TestNotNull(TEXT("Registry singleton should exist"), registry);
	if (!registry)
	{
		return false;
	}

	FSGDynamicTextAssetFileInfo fileInfo;
	fileInfo.ClassName = USGDynamicTextAssetClassResolutionTestAsset::StaticClass()->GetName();

	UClass* requiredBaseClass = USGDynamicTextAsset::StaticClass();
	const TArray<UClass*> candidateClasses =
		SGDTASubsystemClassResolutionTests::BuildCandidateClasses(requiredBaseClass);
	UClass* resolvedClass = registry->ResolveClassForFileInfo(
		fileInfo,
		requiredBaseClass,
		candidateClasses);

	TestEqual(
		TEXT("Legacy class name should resolve to the tests-module subclass"),
		resolvedClass,
		USGDynamicTextAssetClassResolutionTestAsset::StaticClass());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSubsystemClassResolution_OutsideHierarchy_ReturnsNull,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Subsystem.ClassResolution.OutsideHierarchyRejected",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSubsystemClassResolution_OutsideHierarchy_ReturnsNull::RunTest(const FString& Parameters)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	TestNotNull(TEXT("Registry singleton should exist"), registry);
	if (!registry)
	{
		return false;
	}

	FSGDynamicTextAssetFileInfo fileInfo;
	fileInfo.ClassName = AActor::StaticClass()->GetName();

	UClass* requiredBaseClass = USGDynamicTextAsset::StaticClass();
	const TArray<UClass*> candidateClasses =
		SGDTASubsystemClassResolutionTests::BuildCandidateClasses(requiredBaseClass);

	TestNull(
		TEXT("A class outside the requested hierarchy should not resolve"),
		registry->ResolveClassForFileInfo(fileInfo, requiredBaseClass, candidateClasses));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSubsystemClassResolution_EmptyNameAndUnknownTypeId_ReturnsNull,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Subsystem.ClassResolution.EmptyNameUnresolvedTypeId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSubsystemClassResolution_EmptyNameAndUnknownTypeId_ReturnsNull::RunTest(const FString& Parameters)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	TestNotNull(TEXT("Registry singleton should exist"), registry);
	if (!registry)
	{
		return false;
	}

	FSGDynamicTextAssetFileInfo fileInfo;
	fileInfo.AssetTypeId = FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid());

	UClass* requiredBaseClass = USGDynamicTextAsset::StaticClass();
	const TArray<UClass*> candidateClasses =
		SGDTASubsystemClassResolutionTests::BuildCandidateClasses(requiredBaseClass);

	TestNull(
		TEXT("An unresolved TypeId with no legacy name should not resolve"),
		registry->ResolveClassForFileInfo(fileInfo, requiredBaseClass, candidateClasses));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSubsystemClassResolution_TypeIdPreferred_ResolvesTypeIdClass,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Subsystem.ClassResolution.TypeIdPreferred",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSubsystemClassResolution_TypeIdPreferred_ResolvesTypeIdClass::RunTest(const FString& Parameters)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	TestNotNull(TEXT("Registry singleton should exist"), registry);
	if (!registry)
	{
		return false;
	}

	UClass* expectedClass =
		SGDTASubsystemClassResolutionTests::FindRegisteredInstantiableChildClass(registry);
	TestNotNull(TEXT("A registered instantiable child class should be available"), expectedClass);
	if (!expectedClass)
	{
		return false;
	}

	FSGDynamicTextAssetFileInfo fileInfo;
	fileInfo.AssetTypeId = registry->GetTypeIdForClass(expectedClass);
	fileInfo.ClassName = USGDynamicTextAssetClassResolutionTestAsset::StaticClass()->GetName();

	UClass* requiredBaseClass = USGDynamicTextAsset::StaticClass();
	const TArray<UClass*> candidateClasses =
		SGDTASubsystemClassResolutionTests::BuildCandidateClasses(requiredBaseClass);

	TestEqual(
		TEXT("A resolvable TypeId should take precedence over a mismatched class name"),
		registry->ResolveClassForFileInfo(fileInfo, requiredBaseClass, candidateClasses),
		expectedClass);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSubsystemClassResolution_AbstractClass_ReturnsNull,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Subsystem.ClassResolution.AbstractNeverReturned",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSubsystemClassResolution_AbstractClass_ReturnsNull::RunTest(const FString& Parameters)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	TestNotNull(TEXT("Registry singleton should exist"), registry);
	if (!registry)
	{
		return false;
	}

	FSGDynamicTextAssetFileInfo fileInfo;
	fileInfo.ClassName = USGDynamicTextAsset::StaticClass()->GetName();

	UClass* requiredBaseClass = USGDynamicTextAsset::StaticClass();
	const TArray<UClass*> candidateClasses =
		SGDTASubsystemClassResolutionTests::BuildCandidateClasses(requiredBaseClass);

	TestNull(
		TEXT("The abstract requested base class should never be returned"),
		registry->ResolveClassForFileInfo(fileInfo, requiredBaseClass, candidateClasses));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSubsystemClassResolution_BatchLoad_SkipsUnresolvedClasses,
	"Plugins.StartGames.SGDynamicTextAssets.Editor.Subsystem.ClassResolution.BatchLoadSkipsUnresolvedClasses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FSubsystemClassResolution_BatchLoad_SkipsUnresolvedClasses::RunTest(const FString& Parameters)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	TestNotNull(TEXT("Registry singleton should exist"), registry);
	if (!registry)
	{
		return false;
	}

	UClass* expectedClass = USGDynamicTextAssetClassResolutionTestAsset::StaticClass();

	SGDTASubsystemClassResolutionTests::FScopedTestFiles scopedFiles;
	scopedFiles.RootPath = FSGDynamicTextAssetFileManager::GetFolderPathForClass(expectedClass);
	scopedFiles.bRemoveRootPath = !IFileManager::Get().DirectoryExists(*scopedFiles.RootPath);
	if (!IFileManager::Get().DirectoryExists(*scopedFiles.RootPath)
		&& !IFileManager::Get().MakeDirectory(*scopedFiles.RootPath, true))
	{
		AddError(TEXT("Could not create the temporary DTA test directory"));
		return false;
	}

	const FSGDynamicTextAssetId validId = FSGDynamicTextAssetId::NewGeneratedId();
	const FSGDynamicTextAssetId outsideHierarchyId = FSGDynamicTextAssetId::NewGeneratedId();
	const FSGDynamicTextAssetId unresolvedTypeIdAssetId = FSGDynamicTextAssetId::NewGeneratedId();
	const FSGDynamicTextAssetTypeId unresolvedTypeId =
		FSGDynamicTextAssetTypeId::FromGuid(FGuid::NewGuid());
	const FString testRunId = FGuid::NewGuid().ToString(EGuidFormats::Digits);

	const FString validFilePath = FPaths::Combine(
		scopedFiles.RootPath,
		TEXT("STORY032_ClassResolution_") + testRunId + TEXT("_Valid.dta.json"));
	const FString outsideHierarchyFilePath = FPaths::Combine(
		scopedFiles.RootPath,
		TEXT("STORY032_ClassResolution_") + testRunId + TEXT("_OutsideHierarchy.dta.json"));
	const FString unresolvedTypeIdFilePath = FPaths::Combine(
		scopedFiles.RootPath,
		TEXT("STORY032_ClassResolution_") + testRunId + TEXT("_UnresolvedTypeId.dta.json"));

	TArray<FString> existingFilePaths;
	FSGDynamicTextAssetFileManager::FindAllFilesForClass(expectedClass, existingFilePaths, false);
	for (const FString& existingFilePath : existingFilePaths)
	{
		AddError(FString::Printf(
			TEXT("Refusing to run because the test-only DTA folder is not empty: %s"),
			*existingFilePath));
	}
	if (!existingFilePaths.IsEmpty())
	{
		return false;
	}

	const bool bValidFileWritten = SGDTASubsystemClassResolutionTests::SaveTestFile(
		SGDTASubsystemClassResolutionTests::MakeFileContents(expectedClass->GetName(), validId),
		validFilePath,
		scopedFiles);
	const bool bOutsideHierarchyFileWritten = SGDTASubsystemClassResolutionTests::SaveTestFile(
		SGDTASubsystemClassResolutionTests::MakeFileContents(TEXT("Actor"), outsideHierarchyId),
		outsideHierarchyFilePath,
		scopedFiles);
	const bool bUnresolvedTypeIdFileWritten = SGDTASubsystemClassResolutionTests::SaveTestFile(
		SGDTASubsystemClassResolutionTests::MakeFileContents(
			unresolvedTypeId.ToString(),
			unresolvedTypeIdAssetId),
		unresolvedTypeIdFilePath,
		scopedFiles);

	TestTrue(TEXT("The valid legacy class-name test file should be written"), bValidFileWritten);
	TestTrue(TEXT("The outside-hierarchy test file should be written"), bOutsideHierarchyFileWritten);
	TestTrue(TEXT("The unresolved TypeId test file should be written"), bUnresolvedTypeIdFileWritten);
	if (!bValidFileWritten || !bOutsideHierarchyFileWritten)
	{
		return false;
	}
	if (!bUnresolvedTypeIdFileWritten)
	{
		return false;
	}

	UGameInstance* gameInstance = NewObject<UGameInstance>();
	TestNotNull(TEXT("Transient game instance should be created"), gameInstance);
	if (!gameInstance)
	{
		return false;
	}

	USGDynamicTextAssetSubsystem* subsystem = NewObject<USGDynamicTextAssetSubsystem>(gameInstance);
	TestNotNull(TEXT("Subsystem should be created with the transient game instance as its outer"), subsystem);
	if (!subsystem)
	{
		return false;
	}

	AddExpectedError(
		FString::Printf(
			TEXT("USGDynamicTextAssetSubsystem::LoadAllDynamicTextAssetsOfClass: Skipping file with unresolved or invalid class FilePath(%s) TypeId(%s) ClassName(Actor)"),
			*outsideHierarchyFilePath,
			*FSGDynamicTextAssetTypeId::INVALID_TYPE_ID.ToString()),
		EAutomationExpectedErrorFlags::Contains,
		1,
		false);
	AddExpectedError(
		FString::Printf(
			TEXT("USGDynamicTextAssetSubsystem::LoadAllDynamicTextAssetsOfClass: Skipping file with unresolved or invalid class FilePath(%s) TypeId(%s) ClassName()"),
			*unresolvedTypeIdFilePath,
			*unresolvedTypeId.ToString()),
		EAutomationExpectedErrorFlags::Contains,
		1,
		false);
	const int32 loadedCount = subsystem->LoadAllDynamicTextAssetsOfClass(
		expectedClass,
		false);

	TestEqual(TEXT("Only the resolvable file should contribute to the returned count"), loadedCount, 1);
	TestEqual(TEXT("Only the resolvable file should be cached"), subsystem->GetCachedObjectCount(), 1);

	UObject* loadedObject = subsystem->GetDynamicTextAsset(validId).GetObject();
	TestNotNull(TEXT("The resolvable class-name file should be cached"), loadedObject);
	if (loadedObject)
	{
		TestEqual(TEXT("The legacy class-name file should load as its exact class"), loadedObject->GetClass(), expectedClass);
	}

	TestNull(
		TEXT("The outside-hierarchy file should not be cached under its Id"),
		subsystem->GetDynamicTextAsset(outsideHierarchyId).GetObject());
	TestNull(
		TEXT("The unresolved TypeId file should not be cached under its Id"),
		subsystem->GetDynamicTextAsset(unresolvedTypeIdAssetId).GetObject());

	subsystem->ClearCache();
	return true;
}
