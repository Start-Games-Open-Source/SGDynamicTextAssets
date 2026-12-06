// Copyright Start Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Core/SGDynamicTextAssetTypeId.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Management/SGDTATypeManifest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace SGTypeManifestTestUtils
{
	/** Creates a TSoftClassPtr from a class path string. */
	TSoftClassPtr<UObject> MakeSoftClassPtr(const TCHAR* ClassPath)
	{
		return TSoftClassPtr<UObject>(FSoftObjectPath(ClassPath));
	}

	void CheckWireHeader(FAutomationTestBase& Test, const FString& FilePath)
	{
		FString json;
		if (!Test.TestTrue(TEXT("Wire header: saved file is readable"), FFileHelper::LoadFileToString(json, *FilePath)))
		{
			return;
		}

		TSharedPtr<FJsonObject> object;
		const TSharedRef<TJsonReader<>> reader = TJsonReaderFactory<>::Create(json);
		if (!Test.TestTrue(TEXT("Wire header: valid JSON object"), FJsonSerializer::Deserialize(reader, object) && object.IsValid()))
		{
			return;
		}

		// Pin the on-disk contract independently of the manifest reader and writer.
		FString schema;
		if (Test.TestTrue(TEXT("Wire header: schema string exists"), object->TryGetStringField(TEXT("schema"), schema)))
		{
			Test.TestEqual(TEXT("Wire header: schema identifier"), schema, TEXT("dta_type_manifest"));
		}
		if (Test.TestTrue(TEXT("Wire header: version is a JSON number"), object->HasTypedField<EJson::Number>(TEXT("version"))))
		{
			Test.TestEqual(TEXT("Wire header: version"), object->GetNumberField(TEXT("version")), 1.0, 0.0);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeManifest_DefaultState_IsEmpty,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.TypeManifest.DefaultState.IsEmpty",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeManifest_DefaultState_IsEmpty::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetTypeManifest manifest;

	TestEqual(TEXT("Default manifest should have 0 entries"), manifest.Num(), 0);
	TestFalse(TEXT("Default manifest should not be dirty"), manifest.IsDirty());
	TestFalse(TEXT("Default RootTypeId should be invalid"), manifest.GetRootTypeId().IsValid());
	TestTrue(TEXT("GetAllTypes should return empty array"), manifest.GetAllTypes().IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeManifest_AddType_InsertsAndReplaces,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.TypeManifest.AddType.InsertsAndReplaces",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeManifest_AddType_InsertsAndReplaces::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetTypeManifest manifest;

	FSGDynamicTextAssetTypeId typeId = FSGDynamicTextAssetTypeId::NewGeneratedId();
	TSoftClassPtr<UObject> originalClass = SGTypeManifestTestUtils::MakeSoftClassPtr(
		TEXT("/Script/SGDynamicTextAssetsRuntime.SGDynamicTextAsset"));
	TSoftClassPtr<UObject> replacementClass = SGTypeManifestTestUtils::MakeSoftClassPtr(
		TEXT("/Script/SGDynamicTextAssetsRuntime.SGDynamicTextAssetUnitTest"));

	manifest.AddType(typeId, originalClass, FSGDynamicTextAssetTypeId());
	TestEqual(TEXT("First insertion should create one entry"), manifest.Num(), 1);
	TestTrue(TEXT("First insertion should mark the manifest dirty"), manifest.IsDirty());

	manifest.AddType(typeId, replacementClass, FSGDynamicTextAssetTypeId());

	TestEqual(TEXT("Manifest should still have 1 entry after replacing"), manifest.Num(), 1);

	const FSGDynamicTextAssetTypeManifestEntry* entry = manifest.FindByTypeId(typeId);
	TestNotNull(TEXT("Entry should exist"), entry);
	if (entry)
	{
		TestEqual(TEXT("ClassName should be updated to replacement class"),
			entry->ClassName, TEXT("SGDynamicTextAssetUnitTest"));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeManifest_RemoveType_HandlesUnknownAndRegisteredIds,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.TypeManifest.RemoveType.HandlesUnknownAndRegisteredIds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeManifest_RemoveType_HandlesUnknownAndRegisteredIds::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetTypeManifest manifest;

	FSGDynamicTextAssetTypeId typeId1 = FSGDynamicTextAssetTypeId::NewGeneratedId();
	FSGDynamicTextAssetTypeId typeId2 = FSGDynamicTextAssetTypeId::NewGeneratedId();
	TSoftClassPtr<UObject> softClass = SGTypeManifestTestUtils::MakeSoftClassPtr(
		TEXT("/Script/SGDynamicTextAssetsRuntime.SGDynamicTextAsset"));

	TestFalse(TEXT("Removing an unknown ID from an empty manifest should fail"), manifest.RemoveType(typeId1));
	manifest.AddType(typeId1, softClass, FSGDynamicTextAssetTypeId());
	manifest.AddType(typeId2, softClass, FSGDynamicTextAssetTypeId());
	TestEqual(TEXT("Should have 2 entries"), manifest.Num(), 2);

	bool bRemoved = manifest.RemoveType(typeId1);
	TestTrue(TEXT("RemoveType should return true for existing entry"), bRemoved);
	TestEqual(TEXT("Should have 1 entry after removal"), manifest.Num(), 1);
	TestNull(TEXT("Removed ID should no longer resolve"), manifest.FindByTypeId(typeId1));
	TestNotNull(TEXT("The other registered ID should still resolve"), manifest.FindByTypeId(typeId2));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeManifest_Lookup_ByIdAndClassName,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.TypeManifest.Lookup.ByIdAndClassName",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeManifest_Lookup_ByIdAndClassName::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetTypeManifest manifest;

	FSGDynamicTextAssetTypeId typeId = FSGDynamicTextAssetTypeId::NewGeneratedId();
	TSoftClassPtr<UObject> softClass = SGTypeManifestTestUtils::MakeSoftClassPtr(
		TEXT("/Script/SGDynamicTextAssetsRuntime.SGDynamicTextAsset"));

	TestNull(TEXT("Lookup by unknown ID on empty manifest"), manifest.FindByTypeId(typeId));
	TestNull(TEXT("Lookup by unknown class name on empty manifest"), manifest.FindByClassName(TEXT("UNonExistentClass")));
	manifest.AddType(typeId, softClass, FSGDynamicTextAssetTypeId());

	const FSGDynamicTextAssetTypeManifestEntry* entry = manifest.FindByTypeId(typeId);
	TestNotNull(TEXT("FindByTypeId should find the added entry"), entry);
	if (entry)
	{
		TestEqual(TEXT("Entry ClassName should match"), entry->ClassName, TEXT("SGDynamicTextAsset"));
		TestTrue(TEXT("Entry TypeId should match"), entry->TypeId == typeId);
	}

	const FSGDynamicTextAssetTypeManifestEntry* byName = manifest.FindByClassName(TEXT("SGDynamicTextAsset"));
	if (TestNotNull(TEXT("FindByClassName should find the added entry"), byName))
	{
		TestTrue(TEXT("Named entry should have the registered TypeId"), byName->TypeId == typeId);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeManifest_Clear_ResetsState,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.TypeManifest.Clear.ResetsState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeManifest_Clear_ResetsState::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetTypeManifest manifest;

	FSGDynamicTextAssetTypeId rootTypeId = FSGDynamicTextAssetTypeId::NewGeneratedId();
	FSGDynamicTextAssetTypeId typeId = FSGDynamicTextAssetTypeId::NewGeneratedId();
	TSoftClassPtr<UObject> softClass = SGTypeManifestTestUtils::MakeSoftClassPtr(
		TEXT("/Script/SGDynamicTextAssetsRuntime.SGDynamicTextAsset"));

	manifest.SetRootTypeId(rootTypeId);
	manifest.AddType(typeId, softClass, FSGDynamicTextAssetTypeId());
	TestTrue(TEXT("Manifest should have entries before Clear"), manifest.Num() > 0);

	manifest.Clear();

	TestEqual(TEXT("Manifest should have 0 entries after Clear"), manifest.Num(), 0);
	TestFalse(TEXT("RootTypeId should be invalid after Clear"), manifest.GetRootTypeId().IsValid());
	TestFalse(TEXT("Manifest should not be dirty after Clear"), manifest.IsDirty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeManifest_SaveLoadFile_Roundtrip,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.TypeManifest.SaveLoadFile.Roundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeManifest_SaveLoadFile_Roundtrip::RunTest(const FString& Parameters)
{
	const FString dir = FPaths::AutomationTransientDir();
	if (!TestTrue(TEXT("Test directory should be available"), IFileManager::Get().MakeDirectory(*dir, true)))
	{
		return false;
	}
	const FString filePath = FPaths::Combine(dir, FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".json"));
	ON_SCOPE_EXIT
	{
		TestTrue(TEXT("Test manifest file should be removed"), IFileManager::Get().Delete(*filePath));
	};

	// Build manifest with 3 entries
	FSGDynamicTextAssetTypeManifest saveManifest;

	FSGDynamicTextAssetTypeId rootTypeId = FSGDynamicTextAssetTypeId::FromString(TEXT("AAAA1111-BBBB-2222-CCCC-3333DDDD4444"));
	FSGDynamicTextAssetTypeId typeId1 = FSGDynamicTextAssetTypeId::FromString(TEXT("11111111-2222-3333-4444-555566667777"));
	FSGDynamicTextAssetTypeId typeId2 = FSGDynamicTextAssetTypeId::FromString(TEXT("AAAAAAAA-BBBB-CCCC-DDDD-EEEEFFFF0000"));
	FSGDynamicTextAssetTypeId typeId3 = FSGDynamicTextAssetTypeId::FromString(TEXT("12345678-ABCD-EF01-2345-6789ABCDEF01"));

	saveManifest.SetRootTypeId(rootTypeId);
	saveManifest.AddType(typeId1,
		SGTypeManifestTestUtils::MakeSoftClassPtr(TEXT("/Script/SGDynamicTextAssetsRuntime.SGDynamicTextAsset")),
		FSGDynamicTextAssetTypeId());
	saveManifest.AddType(typeId2,
		SGTypeManifestTestUtils::MakeSoftClassPtr(TEXT("/Script/SGDynamicTextAssetsRuntime.SGDynamicTextAssetUnitTest")),
		typeId1);
	saveManifest.AddType(typeId3,
		SGTypeManifestTestUtils::MakeSoftClassPtr(TEXT("/Script/TestModule.TestWeaponData")),
		typeId1);

	if (!TestTrue(TEXT("SaveToFile should succeed"), saveManifest.SaveToFile(filePath)))
	{
		return false;
	}
	SGTypeManifestTestUtils::CheckWireHeader(*this, filePath);

	// Load into a new manifest
	FSGDynamicTextAssetTypeManifest loadManifest;
	if (!TestTrue(TEXT("LoadFromFile should succeed"), loadManifest.LoadFromFile(filePath)))
	{
		return false;
	}
	TestEqual(TEXT("Loaded manifest should have 3 entries"), loadManifest.Num(), 3);
	TestTrue(TEXT("Loaded RootTypeId should match"), loadManifest.GetRootTypeId() == rootTypeId);

	// Verify each entry
	const FSGDynamicTextAssetTypeManifestEntry* entry1 = loadManifest.FindByTypeId(typeId1);
	TestNotNull(TEXT("Entry 1 should exist"), entry1);
	if (entry1)
	{
		TestEqual(TEXT("Entry 1 ClassName"), entry1->ClassName, TEXT("SGDynamicTextAsset"));
	}

	const FSGDynamicTextAssetTypeManifestEntry* entry2 = loadManifest.FindByTypeId(typeId2);
	TestNotNull(TEXT("Entry 2 should exist"), entry2);
	if (entry2)
	{
		TestEqual(TEXT("Entry 2 ClassName"), entry2->ClassName, TEXT("SGDynamicTextAssetUnitTest"));
		TestTrue(TEXT("Entry 2 ParentTypeId should match"), entry2->ParentTypeId == typeId1);
	}

	const FSGDynamicTextAssetTypeManifestEntry* entry3 = loadManifest.FindByTypeId(typeId3);
	TestNotNull(TEXT("Entry 3 should exist"), entry3);
	if (entry3)
	{
		TestEqual(TEXT("Entry 3 ClassName"), entry3->ClassName, TEXT("TestWeaponData"));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeManifest_ServerOverlay_ApplyAndGetEffective,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.TypeManifest.ServerOverlay.ApplyAndGetEffective",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeManifest_ServerOverlay_ApplyAndGetEffective::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetTypeManifest manifest;

	// Add a local entry
	FSGDynamicTextAssetTypeId typeId = FSGDynamicTextAssetTypeId::FromString(TEXT("AAAA1111-BBBB-2222-CCCC-3333DDDD4444"));
	manifest.AddType(typeId,
		SGTypeManifestTestUtils::MakeSoftClassPtr(TEXT("/Script/SGDynamicTextAssetsRuntime.SGDynamicTextAsset")),
		FSGDynamicTextAssetTypeId());

	// Build server overlay JSON that overrides this entry
	TSharedPtr<FJsonObject> serverData = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> typesArray;

	TSharedPtr<FJsonObject> overrideEntry = MakeShared<FJsonObject>();
	overrideEntry->SetStringField(FSGDynamicTextAssetTypeManifest::KEY_TYPE_ID, typeId.ToString());
	overrideEntry->SetStringField(FSGDynamicTextAssetTypeManifest::KEY_CLASS_NAME, TEXT("OverriddenClass"));
	overrideEntry->SetStringField(FSGDynamicTextAssetTypeManifest::KEY_PARENT_TYPE_ID,
		TEXT("00000000-0000-0000-0000-000000000000"));
	typesArray.Add(MakeShared<FJsonValueObject>(overrideEntry));
	serverData->SetArrayField(FSGDynamicTextAssetTypeManifest::KEY_TYPES, typesArray);

	manifest.ApplyServerOverrides(serverData);

	TestTrue(TEXT("Should have server overrides"), manifest.HasServerOverrides());

	// GetEffectiveEntry should return the server version
	const FSGDynamicTextAssetTypeManifestEntry* effective = manifest.GetEffectiveEntry(typeId);
	TestNotNull(TEXT("Effective entry should not be nullptr"), effective);
	if (effective)
	{
		TestEqual(TEXT("Effective ClassName should be the server override"),
			effective->ClassName, TEXT("OverriddenClass"));
	}

	// FindByTypeId should return the LOCAL entry (not server overlay)
	const FSGDynamicTextAssetTypeManifestEntry* localEntry = manifest.FindByTypeId(typeId);
	TestNotNull(TEXT("Local entry should still exist"), localEntry);
	if (localEntry)
	{
		TestEqual(TEXT("Local ClassName should be unchanged"),
			localEntry->ClassName, TEXT("SGDynamicTextAsset"));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeManifest_ServerOverlay_DisableEntry,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.TypeManifest.ServerOverlay.DisableEntry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeManifest_ServerOverlay_DisableEntry::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetTypeManifest manifest;

	FSGDynamicTextAssetTypeId typeId = FSGDynamicTextAssetTypeId::FromString(TEXT("AAAA1111-BBBB-2222-CCCC-3333DDDD4444"));
	manifest.AddType(typeId,
		SGTypeManifestTestUtils::MakeSoftClassPtr(TEXT("/Script/SGDynamicTextAssetsRuntime.SGDynamicTextAsset")),
		FSGDynamicTextAssetTypeId());

	// Server overlay with empty className disables the type
	TSharedPtr<FJsonObject> serverData = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> typesArray;

	TSharedPtr<FJsonObject> disableEntry = MakeShared<FJsonObject>();
	disableEntry->SetStringField(FSGDynamicTextAssetTypeManifest::KEY_TYPE_ID, typeId.ToString());
	disableEntry->SetStringField(FSGDynamicTextAssetTypeManifest::KEY_CLASS_NAME, TEXT(""));
	typesArray.Add(MakeShared<FJsonValueObject>(disableEntry));
	serverData->SetArrayField(FSGDynamicTextAssetTypeManifest::KEY_TYPES, typesArray);

	manifest.ApplyServerOverrides(serverData);

	// GetEffectiveEntry should return nullptr for disabled type
	const FSGDynamicTextAssetTypeManifestEntry* effective = manifest.GetEffectiveEntry(typeId);
	TestNull(TEXT("Effective entry should be nullptr for disabled type"), effective);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeManifest_ServerOverlay_AddNewEntry,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.TypeManifest.ServerOverlay.AddNewEntry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeManifest_ServerOverlay_AddNewEntry::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetTypeManifest manifest;

	// Add one local entry
	FSGDynamicTextAssetTypeId localTypeId = FSGDynamicTextAssetTypeId::FromString(TEXT("AAAA1111-BBBB-2222-CCCC-3333DDDD4444"));
	manifest.AddType(localTypeId,
		SGTypeManifestTestUtils::MakeSoftClassPtr(TEXT("/Script/SGDynamicTextAssetsRuntime.SGDynamicTextAsset")),
		FSGDynamicTextAssetTypeId());

	// Server overlay adds a brand-new entry not in local manifest
	FSGDynamicTextAssetTypeId serverOnlyTypeId = FSGDynamicTextAssetTypeId::FromString(TEXT("FFFF9999-EEEE-8888-DDDD-7777CCCC6666"));

	TSharedPtr<FJsonObject> serverData = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> typesArray;

	TSharedPtr<FJsonObject> newEntry = MakeShared<FJsonObject>();
	newEntry->SetStringField(FSGDynamicTextAssetTypeManifest::KEY_TYPE_ID, serverOnlyTypeId.ToString());
	newEntry->SetStringField(FSGDynamicTextAssetTypeManifest::KEY_CLASS_NAME, TEXT("ServerOnlyClass"));
	newEntry->SetStringField(FSGDynamicTextAssetTypeManifest::KEY_PARENT_TYPE_ID,
		TEXT("00000000-0000-0000-0000-000000000000"));
	typesArray.Add(MakeShared<FJsonValueObject>(newEntry));
	serverData->SetArrayField(FSGDynamicTextAssetTypeManifest::KEY_TYPES, typesArray);

	manifest.ApplyServerOverrides(serverData);

	// GetAllEffectiveTypes should include both local + server entries
	TArray<FSGDynamicTextAssetTypeManifestEntry> effectiveEntries;
	manifest.GetAllEffectiveTypes(effectiveEntries);
	TestEqual(TEXT("Should have 2 effective entries (1 local + 1 server)"), effectiveEntries.Num(), 2);

	// GetEffectiveEntry should find the server-only entry
	const FSGDynamicTextAssetTypeManifestEntry* effective = manifest.GetEffectiveEntry(serverOnlyTypeId);
	TestNotNull(TEXT("Server-only entry should be accessible via GetEffectiveEntry"), effective);
	if (effective)
	{
		TestEqual(TEXT("Server-only entry ClassName should match"), effective->ClassName, TEXT("ServerOnlyClass"));
	}

	// Local Num() should still be 1
	TestEqual(TEXT("Local entry count should not change"), manifest.Num(), 1);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeManifest_ServerOverlay_ClearRestoresLocal,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.TypeManifest.ServerOverlay.ClearRestoresLocal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeManifest_ServerOverlay_ClearRestoresLocal::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetTypeManifest manifest;

	FSGDynamicTextAssetTypeId typeId = FSGDynamicTextAssetTypeId::FromString(TEXT("AAAA1111-BBBB-2222-CCCC-3333DDDD4444"));
	manifest.AddType(typeId,
		SGTypeManifestTestUtils::MakeSoftClassPtr(TEXT("/Script/SGDynamicTextAssetsRuntime.SGDynamicTextAsset")),
		FSGDynamicTextAssetTypeId());

	// Apply server overlay that overrides the entry
	TSharedPtr<FJsonObject> serverData = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> typesArray;

	TSharedPtr<FJsonObject> overrideEntry = MakeShared<FJsonObject>();
	overrideEntry->SetStringField(FSGDynamicTextAssetTypeManifest::KEY_TYPE_ID, typeId.ToString());
	overrideEntry->SetStringField(FSGDynamicTextAssetTypeManifest::KEY_CLASS_NAME, TEXT("OverriddenClass"));
	typesArray.Add(MakeShared<FJsonValueObject>(overrideEntry));
	serverData->SetArrayField(FSGDynamicTextAssetTypeManifest::KEY_TYPES, typesArray);

	manifest.ApplyServerOverrides(serverData);

	// Verify overlay is active
	TestTrue(TEXT("Should have server overrides before clear"), manifest.HasServerOverrides());
	const FSGDynamicTextAssetTypeManifestEntry* overridden = manifest.GetEffectiveEntry(typeId);
	TestNotNull(TEXT("Overridden entry should exist"), overridden);
	if (overridden)
	{
		TestEqual(TEXT("Should see server override"), overridden->ClassName, TEXT("OverriddenClass"));
	}

	// Clear server overrides
	manifest.ClearServerOverrides();

	TestFalse(TEXT("Should not have server overrides after clear"), manifest.HasServerOverrides());

	// GetEffectiveEntry should now return the local entry
	const FSGDynamicTextAssetTypeManifestEntry* restored = manifest.GetEffectiveEntry(typeId);
	TestNotNull(TEXT("Local entry should be restored after clear"), restored);
	if (restored)
	{
		TestEqual(TEXT("Should see local ClassName after clear"),
			restored->ClassName, TEXT("SGDynamicTextAsset"));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FTypeManifest_SetRootTypeId_MarksDirty,
	"Plugins.StartGames.SGDynamicTextAssets.Runtime.Management.TypeManifest.SetRootTypeId.MarksDirty",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FTypeManifest_SetRootTypeId_MarksDirty::RunTest(const FString& Parameters)
{
	FSGDynamicTextAssetTypeManifest manifest;
	TestFalse(TEXT("Manifest should not be dirty initially"), manifest.IsDirty());

	FSGDynamicTextAssetTypeId rootTypeId = FSGDynamicTextAssetTypeId::NewGeneratedId();
	manifest.SetRootTypeId(rootTypeId);

	TestTrue(TEXT("Manifest should be dirty after SetRootTypeId"), manifest.IsDirty());
	TestTrue(TEXT("GetRootTypeId should match the set value"), manifest.GetRootTypeId() == rootTypeId);

	return true;
}
