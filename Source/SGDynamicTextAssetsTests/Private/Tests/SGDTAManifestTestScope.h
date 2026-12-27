// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#include "Core/SGDynamicTextAsset.h"
#include "Core/SGDynamicTextAssetTypeId.h"
#include "HAL/FileManager.h"
#include "Management/SGDTAManifestSavePolicy.h"
#include "Management/SGDTASerializerExtenderRegistry.h"
#include "Management/SGDTATypeManifest.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Misc/Paths.h"

/**
 * Lets a test run the registry's load and save steps on manifests in a folder of its own, under FPaths::AutomationTransientDir().
 *
 * While it exists, the live registry has none of the project's manifests, and saving is allowed until the test calls
 * SetCanSaveManifests(false). When it goes out of scope it deletes its folder, puts the project's manifests back and syncs
 * them with saving switched off. That sync only reads, and gives later tests the project's own TypeIds again.
 */
class FSGDTAManifestTestScope
{
public:

	UE_NONCOPYABLE(FSGDTAManifestTestScope)

	/** @param Name Name of the test folder. Two scopes that exist at the same time need different names. */
	explicit FSGDTAManifestTestScope(const TCHAR* Name)
		: RootDirectory(FPaths::ConvertRelativePathToFull(
			FPaths::Combine(FPaths::AutomationTransientDir(), FString(TEXT("SGDTAManifests_")) + Name)))
		, Registry(USGDynamicTextAssetRegistry::Get())
	{
		DeleteFiles();
		SetCanSaveManifests(true);

		if (Registry)
		{
			SavedTypeManifests = MoveTemp(Registry->RootClassManifests);
			SavedExtenderRegistry = MoveTemp(Registry->ExtenderRegistry);
			ForgetManifests();
		}
	}

	~FSGDTAManifestTestScope()
	{
		DeleteFiles();
		SetCanSaveManifests(false);

		if (Registry)
		{
			Registry->RootClassManifests = MoveTemp(SavedTypeManifests);
			Registry->ExtenderRegistry = MoveTemp(SavedExtenderRegistry);
			Registry->SyncManifests();
		}

		FSGDTAManifestSavePolicy::SetCanSaveManifestsOverride(TOptional<bool>());
	}

	/** Returns the live registry, or null if there is none. The other functions need a registry. */
	USGDynamicTextAssetRegistry* GetRegistry() const
	{
		return Registry;
	}

	/** Returns the full path of a file or folder inside the test folder. Creates nothing. */
	FString MakePath(const FString& RelativePath) const
	{
		return FPaths::Combine(RootDirectory, RelativePath);
	}

	/** Returns the full path of the base root's type manifest inside a folder of the test folder. */
	FString MakeTypeManifestPath(const FString& RelativeDirectory) const
	{
		return FPaths::Combine(RootDirectory, RelativeDirectory,
			FPaths::GetCleanFilename(USGDynamicTextAssetRegistry::GetRootClassManifestFilePath(USGDynamicTextAsset::StaticClass())));
	}

	/** Sets whether this process may save manifests. */
	void SetCanSaveManifests(bool bCanSave)
	{
		FSGDTAManifestSavePolicy::SetCanSaveManifestsOverride(TOptional<bool>(bCanSave));
	}

	/** Runs the type manifest sync on one folder. */
	void SyncTypeManifests(const FString& Directory)
	{
		Registry->SyncManifestsInDirectory(Directory);
	}

	/** Runs the step that loads extender manifests, gives new extender classes a ClassId and saves, on one folder. */
	void LoadExtenderManifests(const FString& Directory)
	{
		Registry->LoadAndPersistExtenderManifests(Directory);
	}

	/** Drops every manifest from memory, like an editor restart. */
	void ForgetManifests()
	{
		Registry->RootClassManifests.Empty();
		Registry->ExtenderRegistry = FSGDTASerializerExtenderRegistry();
	}

	/** Returns a copy of the TypeId that every class has right now. */
	TMap<TWeakObjectPtr<const UClass>, FSGDynamicTextAssetTypeId> CopyClassTypeIds() const
	{
		return Registry->ClassToTypeIdMap;
	}

	/**
	 * Returns the text of a type manifest with one entry and one field that the plugin does not know.
	 * The sync reads TypeIds out of the project's folder names only for a manifest without entries, so an entry for a class
	 * that does not exist keeps a test independent of the project's content.
	 */
	static FString MakeTypeManifestText(const FString& ClassName,
		const FString& Schema = FSGDynamicTextAssetTypeManifest::VALUE_SCHEMA,
		int32 Version = FSGDynamicTextAssetTypeManifest::MANIFEST_VERSION)
	{
		return FString::Printf(
			TEXT("{ \"schema\": \"%s\", \"version\": %d, \"addedLater\": \"keep\", \"types\": [ { \"typeId\": \"%s\", \"className\": \"%s\", \"classPath\": \"/Script/SGDynamicTextAssetsRuntime.%s\" } ] }"),
			*Schema, Version, *FSGDynamicTextAssetTypeId::NewGeneratedId().ToString(), *ClassName, *ClassName);
	}

private:

	/** Deletes the test folder, including read-only files. */
	void DeleteFiles() const
	{
		IFileManager& fileManager = IFileManager::Get();

		TArray<FString> files;
		fileManager.FindFilesRecursive(files, *RootDirectory, TEXT("*"), true, false);
		for (const FString& file : files)
		{
			fileManager.Delete(*file, false, true, true);
		}
		fileManager.DeleteDirectory(*RootDirectory, false, true);
	}

	/** Full path of the test folder. */
	FString RootDirectory;

	/** The live registry. */
	USGDynamicTextAssetRegistry* Registry = nullptr;

	/** The project's type manifests, kept until the scope ends. */
	TMap<TWeakObjectPtr<UClass>, TSharedPtr<FSGDynamicTextAssetTypeManifest>> SavedTypeManifests;

	/** The project's extender manifests, kept until the scope ends. */
	FSGDTASerializerExtenderRegistry SavedExtenderRegistry;
};
