// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Core/SGDynamicTextAsset.h"
#include "Core/SGDynamicTextAssetTypeId.h"
#include "Management/SGDTAFileManager.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Management/SGDTATypeManifest.h"

namespace SGTypeRegistryTestUtils
{
	/**
	 * Finds a registered (non-hidden, non-abstract) child class of USGDynamicTextAsset
	 * that has a valid TypeId in the registry. Returns nullptr if none is found.
	 * Test classes with Hidden/Deprecated flags are skipped by SyncManifests,
	 * so this function discovers a class that actually has a TypeId assigned.
	 */
	UClass* FindRegisteredChildClass(USGDynamicTextAssetRegistry* Registry)
	{
		if (!Registry)
		{
			return nullptr;
		}

		TArray<UClass*> allClasses;
		Registry->GetAllRegisteredClasses(allClasses);

		for (UClass* cls : allClasses)
		{
			if (cls == USGDynamicTextAsset::StaticClass())
			{
				continue;
			}

			// Must be a child of the base class with a valid TypeId
			if (cls->IsChildOf(USGDynamicTextAsset::StaticClass()))
			{
				FSGDynamicTextAssetTypeId typeId = Registry->GetTypeIdForClass(cls);
				if (typeId.IsValid())
				{
					return cls;
				}
			}
		}

		return nullptr;
	}
}

// ---------------------------------------------------------------------------
// 1. SyncManifests  - Base Class Has TypeId
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRegistry_SyncManifests_BaseClassHasTypeId,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.Registry.TypeId.SyncManifests.BaseClassHasTypeId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRegistry_SyncManifests_BaseClassHasTypeId::RunTest(const FString& Parameters)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	TestNotNull(TEXT("Registry singleton should exist"), registry);
	if (!registry)
	{
		return false;
	}

	FSGDynamicTextAssetTypeId typeId = registry->GetTypeIdForClass(USGDynamicTextAsset::StaticClass());
	TestTrue(TEXT("Base USGDynamicTextAsset class should have a valid TypeId"), typeId.IsValid());

	return true;
}

// ---------------------------------------------------------------------------
// 2. SyncManifests  - Child Class Has TypeId
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRegistry_SyncManifests_ChildClassHasTypeId,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.Registry.TypeId.SyncManifests.ChildClassHasTypeId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRegistry_SyncManifests_ChildClassHasTypeId::RunTest(const FString& Parameters)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	TestNotNull(TEXT("Registry singleton should exist"), registry);
	if (!registry)
	{
		return false;
	}

	UClass* childClass = SGTypeRegistryTestUtils::FindRegisteredChildClass(registry);
	TestNotNull(TEXT("Should find at least one registered child class"), childClass);
	if (!childClass)
	{
		return false;
	}

	FSGDynamicTextAssetTypeId baseTypeId = registry->GetTypeIdForClass(USGDynamicTextAsset::StaticClass());
	FSGDynamicTextAssetTypeId childTypeId = registry->GetTypeIdForClass(childClass);

	TestTrue(TEXT("Child class should have a valid TypeId"), childTypeId.IsValid());
	TestTrue(TEXT("Child TypeId should differ from base TypeId"), childTypeId != baseTypeId);

	return true;
}

// ---------------------------------------------------------------------------
// 3. SyncManifests  - Manifest Exists For Root
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRegistry_SyncManifests_ManifestExistsForRoot,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.Registry.TypeId.SyncManifests.ManifestExistsForRoot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRegistry_SyncManifests_ManifestExistsForRoot::RunTest(const FString& Parameters)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	TestNotNull(TEXT("Registry singleton should exist"), registry);
	if (!registry)
	{
		return false;
	}

	const FSGDynamicTextAssetTypeManifest* manifest =
		registry->GetManifestForRootClass(USGDynamicTextAsset::StaticClass());

	TestNotNull(TEXT("Manifest should exist for the root base class"), manifest);

	return true;
}

// ---------------------------------------------------------------------------
// 4. SyncManifests  - Manifest Contains Child Class
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRegistry_SyncManifests_ManifestContainsChildClass,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.Registry.TypeId.SyncManifests.ManifestContainsChildClass",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRegistry_SyncManifests_ManifestContainsChildClass::RunTest(const FString& Parameters)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	TestNotNull(TEXT("Registry singleton should exist"), registry);
	if (!registry)
	{
		return false;
	}

	UClass* childClass = SGTypeRegistryTestUtils::FindRegisteredChildClass(registry);
	TestNotNull(TEXT("Should find at least one registered child class"), childClass);
	if (!childClass)
	{
		return false;
	}

	const FSGDynamicTextAssetTypeManifest* manifest =
		registry->GetManifestForRootClass(USGDynamicTextAsset::StaticClass());
	TestNotNull(TEXT("Manifest should exist"), manifest);
	if (!manifest)
	{
		return false;
	}

	// ClassName in manifest is the UClass name (without U prefix in the reflection system)
	FString className = childClass->GetName();
	const FSGDynamicTextAssetTypeManifestEntry* entry = manifest->FindByClassName(className);
	TestNotNull(TEXT("Manifest should contain the child class"), entry);

	if (entry)
	{
		// Verify the TypeId matches what the registry reports for this class
		FSGDynamicTextAssetTypeId expectedTypeId = registry->GetTypeIdForClass(childClass);
		TestTrue(TEXT("Manifest entry TypeId should match registry TypeId"),
			entry->TypeId == expectedTypeId);
	}

	return true;
}

// ---------------------------------------------------------------------------
// 5. SyncManifests  - Repeated Call Is Stable
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRegistry_SyncManifests_RepeatedCallIsStable,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.Registry.TypeId.SyncManifests.RepeatedCallIsStable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRegistry_SyncManifests_RepeatedCallIsStable::RunTest(const FString& Parameters)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	TestNotNull(TEXT("Registry singleton should exist"), registry);
	if (!registry)
	{
		return false;
	}

	TArray<UClass*> registeredBaseClasses;
	registry->GetAllRegisteredBaseClasses(registeredBaseClasses);
	TestEqual(TEXT("Only the base dynamic text asset class should be registered before syncing"),
		registeredBaseClasses.Num(), 1);
	if (registeredBaseClasses.Num() != 1)
	{
		return false;
	}

	TestTrue(TEXT("The base dynamic text asset class should be the only registered root"),
		registeredBaseClasses[0] == USGDynamicTextAsset::StaticClass());
	if (registeredBaseClasses[0] != USGDynamicTextAsset::StaticClass())
	{
		return false;
	}

	UClass* childClass = SGTypeRegistryTestUtils::FindRegisteredChildClass(registry);
	TestNotNull(TEXT("Should find at least one registered child class"), childClass);
	if (!childClass)
	{
		return false;
	}

	const FSGDynamicTextAssetTypeManifest* manifest =
		registry->GetManifestForRootClass(USGDynamicTextAsset::StaticClass());
	TestNotNull(TEXT("Manifest should exist for the root base class"), manifest);
	if (!manifest)
	{
		return false;
	}

	const FSGDynamicTextAssetTypeId baseTypeIdBefore =
		registry->GetTypeIdForClass(USGDynamicTextAsset::StaticClass());
	const FSGDynamicTextAssetTypeId childTypeIdBefore =
		registry->GetTypeIdForClass(childClass);
	const FSGDynamicTextAssetTypeId rootTypeIdBefore = manifest->GetRootTypeId();

	TestTrue(TEXT("Base class TypeId should be valid"), baseTypeIdBefore.IsValid());
	TestTrue(TEXT("Registered child TypeId should be valid"), childTypeIdBefore.IsValid());
	TestTrue(TEXT("Root manifest RootTypeId should be valid"), rootTypeIdBefore.IsValid());

	registry->SyncManifests();

	TestTrue(TEXT("Base class TypeId should remain stable"),
		registry->GetTypeIdForClass(USGDynamicTextAsset::StaticClass()) == baseTypeIdBefore);
	TestTrue(TEXT("Registered child TypeId should remain stable"),
		registry->GetTypeIdForClass(childClass) == childTypeIdBefore);
	TestTrue(TEXT("Root manifest RootTypeId should remain stable"),
		manifest->GetRootTypeId() == rootTypeIdBefore);
	TestFalse(TEXT("Manifest should not be dirty after a repeated sync"), manifest->IsDirty());

	return true;
}

// ---------------------------------------------------------------------------
// 6. ResolveClass  - Valid TypeId
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRegistry_ResolveClass_ValidTypeId,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.Registry.TypeId.ResolveClass.ValidTypeId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRegistry_ResolveClass_ValidTypeId::RunTest(const FString& Parameters)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	TestNotNull(TEXT("Registry singleton should exist"), registry);
	if (!registry)
	{
		return false;
	}

	UClass* childClass = SGTypeRegistryTestUtils::FindRegisteredChildClass(registry);
	TestNotNull(TEXT("Should find at least one registered child class"), childClass);
	if (!childClass)
	{
		return false;
	}

	FSGDynamicTextAssetTypeId typeId = registry->GetTypeIdForClass(childClass);
	TestTrue(TEXT("TypeId should be valid"), typeId.IsValid());

	UClass* resolvedClass = registry->ResolveClassForTypeId(typeId);
	TestNotNull(TEXT("ResolveClassForTypeId should return a valid class"), resolvedClass);
	TestEqual(TEXT("Resolved class should match the original class"),
		resolvedClass, childClass);

	return true;
}

// ---------------------------------------------------------------------------
// 7. ResolveClass  - Invalid TypeId
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRegistry_ResolveClass_InvalidTypeId,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.Registry.TypeId.ResolveClass.InvalidTypeId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRegistry_ResolveClass_InvalidTypeId::RunTest(const FString& Parameters)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	TestNotNull(TEXT("Registry singleton should exist"), registry);
	if (!registry)
	{
		return false;
	}

	UClass* resolvedClass = registry->ResolveClassForTypeId(FSGDynamicTextAssetTypeId::INVALID_TYPE_ID);
	TestNull(TEXT("ResolveClassForTypeId with INVALID_TYPE_ID should return nullptr"), resolvedClass);

	return true;
}

// ---------------------------------------------------------------------------
// 8. GetSoftClass  - Valid TypeId
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRegistry_GetSoftClass_ValidTypeId,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.Registry.TypeId.GetSoftClass.ValidTypeId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRegistry_GetSoftClass_ValidTypeId::RunTest(const FString& Parameters)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	TestNotNull(TEXT("Registry singleton should exist"), registry);
	if (!registry)
	{
		return false;
	}

	UClass* childClass = SGTypeRegistryTestUtils::FindRegisteredChildClass(registry);
	TestNotNull(TEXT("Should find at least one registered child class"), childClass);
	if (!childClass)
	{
		return false;
	}

	FSGDynamicTextAssetTypeId typeId = registry->GetTypeIdForClass(childClass);

	TSoftClassPtr<UObject> softClass = registry->GetSoftClassForTypeId(typeId);
	TestFalse(TEXT("GetSoftClassForTypeId should return a non-null soft class ptr"),
		softClass.IsNull());

	return true;
}

// ---------------------------------------------------------------------------
// 9. FolderPath  - Contains TypeId
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRegistry_FolderPath_ContainsTypeId,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.Registry.TypeId.FolderPath.ContainsTypeId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRegistry_FolderPath_ContainsTypeId::RunTest(const FString& Parameters)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	TestNotNull(TEXT("Registry singleton should exist"), registry);
	if (!registry)
	{
		return false;
	}

	UClass* childClass = SGTypeRegistryTestUtils::FindRegisteredChildClass(registry);
	TestNotNull(TEXT("Should find at least one registered child class"), childClass);
	if (!childClass)
	{
		return false;
	}

	FSGDynamicTextAssetTypeId childTypeId = registry->GetTypeIdForClass(childClass);
	TestTrue(TEXT("Child TypeId should be valid"), childTypeId.IsValid());

	FString folderPath = FSGDynamicTextAssetFileManager::GetRelativeFolderPathForClass(childClass);

	TestTrue(TEXT("Folder path should contain the child class TypeId string"),
		folderPath.Contains(childTypeId.ToString()));

	return true;
}

// ---------------------------------------------------------------------------
// 10. FolderPath  - Hierarchy Segments
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRegistry_FolderPath_HierarchySegments,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.Registry.TypeId.FolderPath.HierarchySegments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRegistry_FolderPath_HierarchySegments::RunTest(const FString& Parameters)
{
	USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
	TestNotNull(TEXT("Registry singleton should exist"), registry);
	if (!registry)
	{
		return false;
	}

	UClass* childClass = SGTypeRegistryTestUtils::FindRegisteredChildClass(registry);
	TestNotNull(TEXT("Should find at least one registered child class"), childClass);
	if (!childClass)
	{
		return false;
	}

	// Base class folder path  - the root class itself is the boundary
	FString baseFolderPath = FSGDynamicTextAssetFileManager::GetRelativeFolderPathForClass(
		USGDynamicTextAsset::StaticClass());

	// Child class folder path  - should have at least one segment beyond the root
	FString childFolderPath = FSGDynamicTextAssetFileManager::GetRelativeFolderPathForClass(childClass);

	TestFalse(TEXT("Base folder path should not be empty"), baseFolderPath.IsEmpty());
	TestFalse(TEXT("Child folder path should not be empty"), childFolderPath.IsEmpty());

	// Child path should be longer than (or at minimum different from) base path
	// because it has an additional hierarchy segment
	TestTrue(TEXT("Child folder path should be longer than base folder path"),
		childFolderPath.Len() > baseFolderPath.Len());

	// Child path should start with the same root directory as the base path
	TestTrue(TEXT("Child folder path should start with the DTA root directory"),
		childFolderPath.Contains(TEXT("SGDynamicTextAssets")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRegistry_GetRootClassManifestFilePath_InternalTypeManifestsFolder,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.Registry.GetRootClassManifestFilePath.InternalTypeManifestsFolder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FRegistry_GetRootClassManifestFilePath_InternalTypeManifestsFolder::RunTest(const FString& Parameters)
{
	const FString manifestPath =
		USGDynamicTextAssetRegistry::GetRootClassManifestFilePath(USGDynamicTextAsset::StaticClass());

	TestTrue(TEXT("Root class type manifest should use the internal TypeManifests location"),
		manifestPath.EndsWith(TEXT("_SGDynamicTextAssets/TypeManifests/SGDynamicTextAsset_TypeManifest.json")));

	return true;
}
