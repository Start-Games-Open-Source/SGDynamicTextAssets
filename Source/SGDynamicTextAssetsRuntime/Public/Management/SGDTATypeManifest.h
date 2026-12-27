// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/SGDynamicTextAssetTypeId.h"
#include "UObject/SoftObjectPtr.h"

class FJsonObject;

/**
 * Single entry in a type manifest.
 * Maps a type ID to a class and its parent type in the hierarchy.
 */
struct SGDYNAMICTEXTASSETSRUNTIME_API FSGDynamicTextAssetTypeManifestEntry
{
public:

	FSGDynamicTextAssetTypeManifestEntry() = default;

	FSGDynamicTextAssetTypeManifestEntry(const FSGDynamicTextAssetTypeId& InTypeId,
		const TSoftClassPtr<UObject>& InClass, const FSGDynamicTextAssetTypeId& InParentTypeId);

	/** Unique type identifier for this class. */
	FSGDynamicTextAssetTypeId TypeId;

	/** Soft reference to the UClass  - avoids hard load dependencies. */
	TSoftClassPtr<UObject> Class;

	/**
	 * Cached class name extracted from the soft class path.
	 * Populated during AddType() and LoadFromFile() for fast lookup without resolving the soft pointer.
	 */
	FString ClassName;

	/** Parent type ID. Invalid (zero) GUID indicates a root type. */
	FSGDynamicTextAssetTypeId ParentTypeId;
};

/**
 * Per-root-type manifest that maps type IDs to UClass soft references.
 *
 * Each root class registered via RegisterDynamicTextAssetClass() gets its own
 * manifest, stored at Content/_SGDynamicTextAssets/TypeManifests/
 * {RootClassName}_TypeManifest.json. Each entry maps a GUID to a class in that hierarchy.
 * Sync matches entries by class name; it does not migrate a renamed class or its source folder.
 *
 * Manifest JSON format:
 * {
 *   "$schema": "dta_type_manifest",
 *   "$version": 1,
 *   "rootTypeId": "A1B2C3D4-...",
 *   "types": [
 *     {
 *       "typeId": "A1B2C3D4-...",
 *       "className": "UWeaponData",
 *       "parentTypeId": "00000000-0000-0000-0000-000000000000"
 *     }
 *   ]
 * }
 *
 * Server overlay support: server-provided type data can override or extend
 * the local manifest without modifying the on-disk file. Overlay entries
 * take precedence over local entries when resolving via GetEffectiveEntry().
 */
class SGDYNAMICTEXTASSETSRUNTIME_API FSGDynamicTextAssetTypeManifest
{
public:

	FSGDynamicTextAssetTypeManifest() = default;

	/**
	 * Loads the manifest from a JSON file, replacing all local entries.
	 *
	 * A missing file gives an empty manifest that can be saved. A file that exists but cannot be used makes the manifest
	 * unusable, with one Error that names the file: it cannot be read or parsed, its schema is wrong, it has no version
	 * number or no list of types, or a newer version of the plugin wrote it.
	 *
	 * @param FilePath Absolute path to the manifest JSON file
	 * @return True if file was loaded and parsed successfully
	 * @see IsUnusable
	 */
	bool LoadFromFile(const FString& FilePath);

	/**
	 * Saves the manifest to a JSON file. An unusable manifest is never saved, so the file keeps its content.
	 * A failed write logs one Error that names the file and the classes whose TypeIds are not saved yet.
	 *
	 * @param FilePath Absolute path to write the manifest JSON file
	 * @return True if file was written successfully
	 * @see MarkSaved
	 */
	bool SaveToFile(const FString& FilePath) const;

	/**
	 * Writes the local entries as the JSON text of a manifest file. This is how a cook gets the manifest without its source file.
	 *
	 * @param OutJsonString Receives the text, replacing its content
	 * @return True if the text is complete
	 */
	bool ToJsonString(FString& OutJsonString) const;

	/**
	 * True when the last load found a file that exists but cannot be used. The manifest is then empty, and saving it is refused.
	 * It stays so until a later load succeeds or finds no file.
	 */
	bool IsUnusable() const;

	/** Full path of the file that made this manifest unusable. Empty for a usable manifest. */
	const FString& GetUnusableFilePath() const;

	/** Entries whose TypeId was added after the last load or save, so another process would give these classes other TypeIds. */
	TArray<FSGDynamicTextAssetTypeManifestEntry> GetUnsavedTypes() const;

	/** Call after a successful SaveToFile to the manifest's own file. Clears the dirty flag and the list of unsaved types. */
	void MarkSaved();

	/**
	 * Finds a local manifest entry by type ID. O(1) lookup.
	 * Does not consider server overlays  - use GetEffectiveEntry() for that.
	 *
	 * @param TypeId The type ID to search for
	 * @return Pointer to the entry if found, nullptr otherwise
	 */
	const FSGDynamicTextAssetTypeManifestEntry* FindByTypeId(const FSGDynamicTextAssetTypeId& TypeId) const;

	/**
	 * Finds a local manifest entry by class name. O(1) lookup.
	 * Does not consider server overlays.
	 *
	 * @param ClassName Class name to search for (e.g., "UWeaponData")
	 * @return Pointer to the entry if found, nullptr otherwise
	 */
	const FSGDynamicTextAssetTypeManifestEntry* FindByClassName(const FString& ClassName) const;

	/**
	 * Adds a type entry to the manifest.
	 * If a type with the same TypeId already exists, it is replaced.
	 *
	 * @param TypeId Unique type identifier
	 * @param InClass Soft class reference
	 * @param ParentTypeId Parent type ID (invalid = root)
	 */
	void AddType(const FSGDynamicTextAssetTypeId& TypeId, const TSoftClassPtr<UObject>& InClass,
		const FSGDynamicTextAssetTypeId& ParentTypeId);

	/**
	 * Removes a type entry from the manifest.
	 *
	 * @param TypeId The type ID to remove
	 * @return True if the entry was found and removed
	 */
	bool RemoveType(const FSGDynamicTextAssetTypeId& TypeId);

	/** Returns all local type entries. Does not include server overlay entries. */
	const TArray<FSGDynamicTextAssetTypeManifestEntry>& GetAllTypes() const;

	/**
	 * Returns all effective type entries, combining local entries with server overlay.
	 * Local entries overridden by server are replaced, server-disabled entries are excluded,
	 * and server-added entries (not present locally) are appended.
	 *
	 * @param OutEntries Array to populate with all effective type entries
	 */
	void GetAllEffectiveTypes(TArray<FSGDynamicTextAssetTypeManifestEntry>& OutEntries) const;

	/**
	 * Returns the soft class pointer for a given type ID.
	 * Checks the server overlay first, then local entries.
	 *
	 * @param TypeId The type ID to look up
	 * @return The soft class pointer, or a null TSoftClassPtr if not found
	 */
	TSoftClassPtr<UObject> GetSoftClassPtr(const FSGDynamicTextAssetTypeId& TypeId) const;

	/**
	 * Returns the soft class pointer for a given class name.
	 * Only checks local entries (not server overlay).
	 *
	 * @param ClassName Class name to look up (e.g., "UWeaponData")
	 * @return The soft class pointer, or a null TSoftClassPtr if not found
	 */
	TSoftClassPtr<UObject> GetSoftClassPtrByClassName(const FString& ClassName) const;

	/** Returns the root type ID for this manifest. */
	const FSGDynamicTextAssetTypeId& GetRootTypeId() const;

	/** Sets the root type ID for this manifest. */
	void SetRootTypeId(const FSGDynamicTextAssetTypeId& InRootTypeId);

	/** Returns the number of local type entries. */
	int32 Num() const;

	/** Returns true if the manifest has been modified since last save/load. */
	bool IsDirty() const;

	/** Clears all local entries and indices. Does not affect server overlay, and an unusable manifest stays unusable. */
	void Clear();

	/**
	 * Applies server-provided type overrides.
	 * Server overlay is stored separately  - the local manifest file is never modified.
	 *
	 * Expected JSON format (same "types" array as the manifest):
	 * {
	 *   "types": [
	 *     { "typeId": "...", "className": "...", "parentTypeId": "..." }
	 *   ]
	 * }
	 *
	 * Server can: add new type entries, override existing entries (remap type ID
	 * to different class), or remove entries by providing an entry with an empty className.
	 * Invalid server entries (bad GUIDs, missing class paths) are rejected with warnings.
	 *
	 * @param ServerData JSON object containing server type overrides
	 */
	void ApplyServerOverrides(const TSharedPtr<FJsonObject>& ServerData);

	/**
	 * Returns the effective entry for a type ID, considering server overlay.
	 * Server overlay entries take precedence over local entries.
	 * An overlay entry with empty ClassName means the type is disabled.
	 *
	 * @param TypeId The type ID to look up
	 * @return Pointer to the effective entry, or nullptr if not found or disabled
	 */
	const FSGDynamicTextAssetTypeManifestEntry* GetEffectiveEntry(const FSGDynamicTextAssetTypeId& TypeId) const;

	/** Clears all server overlay entries, reverting to local-only state. */
	void ClearServerOverrides();

	/** Returns true if there are any active server overlay entries. */
	bool HasServerOverrides() const;

	/** Current type manifest format version. */
	static constexpr int32 MANIFEST_VERSION = 1;

	/** Key for schema type. */
	static const FString KEY_SCHEMA;

	/** Value for schema type. */
	static const FString VALUE_SCHEMA;

	/** Key for manifest version. */
	static const FString KEY_VERSION;

	/** Key for root type ID. */
	static const FString KEY_ROOT_TYPE_ID;

	/** Key for types array. */
	static const FString KEY_TYPES;

	/** Key for a type entry's type ID. */
	static const FString KEY_TYPE_ID;

	/** Key for a type entry's class name. */
	static const FString KEY_CLASS_NAME;

	/** Key for a type entry's full soft class path (e.g., "/Script/ModuleName.ClassName"). */
	static const FString KEY_CLASS_PATH;

	/** Key for a type entry's parent type ID. */
	static const FString KEY_PARENT_TYPE_ID;

private:

	/**
	 * Empties the manifest, blocks saving it, and logs the one Error for the file.
	 *
	 * @param FilePath Full path of the file that cannot be used
	 * @param Reason Start of the Error, without a period at the end. Names the file.
	 */
	void MarkUnusable(const FString& FilePath, const FString& Reason);

	/** Rebuilds the TypeId and ClassName lookup indices from the entries array. */
	void RebuildIndices();

	/**
	 * Parses a single type entry from a JSON object.
	 *
	 * @param EntryObject JSON object to parse
	 * @param OutEntry Populated on success
	 * @return True if the entry was valid and parsed successfully
	 */
	static bool ParseTypeEntry(const TSharedPtr<FJsonObject>& EntryObject, FSGDynamicTextAssetTypeManifestEntry& OutEntry);

	/** Root type ID for this manifest. */
	FSGDynamicTextAssetTypeId RootTypeId;

	/** All local manifest entries. */
	TArray<FSGDynamicTextAssetTypeManifestEntry> Types;

	/** TypeId -> index into Types array for O(1) lookup. */
	TMap<FSGDynamicTextAssetTypeId, int32> TypeIdIndex;

	/** ClassName -> index into Types array for O(1) lookup. */
	TMap<FString, int32> ClassNameIndex;

	/** Server overlay entries. Stored separately from local entries. */
	TMap<FSGDynamicTextAssetTypeId, FSGDynamicTextAssetTypeManifestEntry> ServerOverlayEntries;

	/** TypeIds that were added after the last load or save. */
	TSet<FSGDynamicTextAssetTypeId> UnsavedTypeIds;

	/** Full path of the file that the last load could not use. Empty when the manifest may be saved. */
	FString UnusableFilePath;

	/** Whether the manifest has been modified since last save/load. */
	uint8 bIsDirty : 1 = 0;
};
