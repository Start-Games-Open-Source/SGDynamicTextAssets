// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#include "Core/SGDynamicTextAssetId.h"
#include "Statics/SGDTAConstants.h"

#include "Core/SGDTASerializerFormat.h"

class USGDynamicTextAsset;
class FSGDynamicTextAssetCookManifest;
class ISGDynamicTextAssetSerializer;
class ISGDTASourceControlBridge;

struct FSGDynamicTextAssetFileInfo;

DECLARE_DELEGATE_RetVal_FourParams(FString, FSGDataGenerateDefaultContentDelegate, const UClass*,
    const FSGDynamicTextAssetId&, const FString&, TSharedRef<ISGDynamicTextAssetSerializer>);

/**
 * Kind of in-process file mutation reported by FOnDTAFileChanged.
 * Emitted by FSGDynamicTextAssetFileManager from each successful mutation.
 *
 * A single mutation has a single kind, so this is intentionally not a bitflags
 * enum and is a plain enum (not UENUM) because it is only ever a parameter of an
 * in-process, non-dynamic multicast delegate. It is never a UPROPERTY, never a
 * Blueprint type, and never serialized. Any future consumer that switches on this
 * value must include a default case per the project switch convention.
 */
enum class ESGDynamicTextAssetFileChangeKind : uint8
{
    /** A new file was written (write to new path, create, or duplicate). */
    Created,
    /** A file was removed from disk. */
    Deleted,
    /** A file moved to a new path (rename and convert fire once per path). */
    Renamed,
    /** An existing file's contents were overwritten in place. */
    Modified
};

/**
 * Broadcast once per successful in-process file mutation by the file manager.
 * Param 1 = the kind of change (created/deleted/renamed/modified).
 * Param 2 = the absolute file path affected (rename and convert fire once per path).
 * Param 3 = the asset GUID, or an invalid FGuid when the GUID is not available at the mutation site (path is always correct).
 *
 * Runtime delegate: fires in ALL build configs and is NOT gated by WITH_EDITOR,
 * unlike the editor-only SOURCE_CONTROL_BRIDGE. It fires only from in-process file
 * manager mutations, never from external on-disk edits (no file watcher is in scope).
 */
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnDTAFileChanged, ESGDynamicTextAssetFileChangeKind /*Kind*/, const FString& /*FilePath*/, const FGuid& /*Guid*/);

/**
 * Resolves a relative file path to an absolute file path.
 *
 * @param RelativePath The relative path (from Content directory)
 * @return Absolute file path
 */
class SGDYNAMICTEXTASSETSRUNTIME_API FSGDynamicTextAssetFileManager
{
public:

    /**
     * Returns the root directory for all dynamic text assets.
     * @return Absolute path to Content/SGDynamicTextAssets/
     */
    static FString GetDynamicTextAssetsRootPath();

    /**
     * Returns the relative root directory (from Content).
     * @return Relative path "SGDynamicTextAssets/"
     */
    static FString GetDynamicTextAssetsRelativeRootPath();

    /**
     * Returns the folder path for a given dynamic text asset class.
     * Path is based on class name hierarchy from USGDynamicTextAsset.
     * Each folder segment is formatted as {StrippedClassName}_{TypeId} when a valid
     * TypeId is available from the registry. Falls back to class name only when the
     * registry is unavailable or the TypeId has not been assigned yet.
     *
     * @param DynamicTextAssetClass The class to get the folder for
     * @return Absolute path like "Content/SGDynamicTextAssets/WeaponData_{TypeId}/"
     */
    static FString GetFolderPathForClass(const UClass* DynamicTextAssetClass);

    /**
     * Returns the relative folder path for a given dynamic text asset class.
     * Each folder segment is formatted as {StrippedClassName}_{TypeId} when a valid
     * TypeId is available from the registry.
     *
     * @param DynamicTextAssetClass The class to get the folder for
     * @return Relative path like "SGDynamicTextAssets/WeaponData_{TypeId}/"
     */
    static FString GetRelativeFolderPathForClass(const UClass* DynamicTextAssetClass);

    /**
     * Builds the full file path for a dynamic text asset.
     * 
     * @param DynamicTextAssetClass The class of the dynamic text asset
     * @param UserFacingId The human-readable ID (becomes filename)
     * @param Extension File extension to use (defaults to JSON)
     * @return Full absolute path with extension
     */
    static FString BuildFilePath(const UClass* DynamicTextAssetClass, const FString& UserFacingId, const FString& Extension = SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);

    /**
     * Builds the relative file path (from Content directory) for a dynamic text asset.
     * 
     * @param DynamicTextAssetClass The class of the dynamic text asset
     * @param UserFacingId The human-readable ID (becomes filename)
     * @param Extension File extension to use (defaults to JSON)
     * @return Relative path with extension
     */
    static FString BuildRelativeFilePath(const UClass* DynamicTextAssetClass, const FString& UserFacingId, const FString& Extension = SGDynamicTextAssetConstants::JSON_FILE_EXTENSION);

    /**
     * Finds all dynamic text asset files of a given class.
     *
     * Packaged builds use the cook manifest and never fall back to scanning the
     * source directory. If the manifest is unavailable while cooked binaries
     * exist, the query returns no paths and logs an Error.
     *
     * @param DynamicTextAssetClass The class to search for (includes subclasses)
     * @param OutFilePaths Array to populate with absolute file paths
     * @param bIncludeSubclasses If true, also searches subclass folders
     */
    static void FindAllFilesForClass(const UClass* DynamicTextAssetClass, TArray<FString>& OutFilePaths, bool bIncludeSubclasses = true);

    /**
     * Finds cooked binary files for a class using a cook manifest.
     *
     * If CookManifest is null or not loaded, the output is empty. An Error is
     * logged only when cooked binaries directly under CookedRootPath exist.
     *
     * @param DynamicTextAssetClass The class to search for
     * @param CookManifest Loaded cook manifest, or nullptr if unavailable
     * @param CookedRootPath Root directory containing flat cooked binary files
     * @param OutFilePaths Array to populate with absolute file paths
     * @param bIncludeSubclasses If true, also searches subclass entries
     */
    static void FindCookedFilesForClass(const UClass* DynamicTextAssetClass,
        const FSGDynamicTextAssetCookManifest* CookManifest, const FString& CookedRootPath,
        TArray<FString>& OutFilePaths, bool bIncludeSubclasses);

    /**
     * Finds all dynamic text asset files in the root directory tree.
     * 
     * @param OutFilePaths Array to populate with absolute file paths
     */
    static void FindAllDynamicTextAssetFiles(TArray<FString>& OutFilePaths);

    /**
     * Finds cooked binary files directly under the specified root directory.
     *
     * @param CookedRootPath Root directory to scan
     * @param OutFilePaths Array to populate with absolute file paths
     */
    static void FindCookedBinaryFilesInDirectory(const FString& CookedRootPath, TArray<FString>& OutFilePaths);

    /**
     * Extracts the UserFacingId from a file path.
     * 
     * @param FilePath The full or relative file path
     * @return The filename without extension (e.g., "excalibur" from "excalibur.dta.json")
     */
    static FString ExtractUserFacingIdFromPath(const FString& FilePath);

    /**
     * Checks if a file path is a valid dynamic text asset file.
     * 
     * @param FilePath The path to check
     * @return True if the path ends with a valid dynamic text asset extension
     */
    static bool IsDynamicTextAssetFile(const FString& FilePath);

    /**
     * Sanitizes a user-facing ID for use as a filename.
     * Removes invalid characters, converts spaces to underscores.
     * 
     * @param UserFacingId The ID to sanitize
     * @return Sanitized string safe for use as filename
     */
    static FString SanitizeUserFacingId(const FString& UserFacingId);

    /**
     * Extracts file information from a dynamic text asset file without fully loading it.
     * Reads only the header/file information section of the file.
     *
     * @param FilePath Absolute path to the file
     * @return File info struct (check bIsValid)
     */
    static FSGDynamicTextAssetFileInfo ExtractFileInfoFromFile(const FString& FilePath);

    /**
     * Best-effort source-file info extraction that suppresses read errors for transiently missing or unreadable
     * files. Cooked binary output is not included in source-format manifest counts.
     */
    static FSGDynamicTextAssetFileInfo TryExtractFileInfoFromFile(const FString& FilePath);

    /**
     * Ensures the folder structure exists for a given class.
     * Creates directories if they don't exist.
     * 
     * @param DynamicTextAssetClass The class to create folders for
     * @return True if directory exists or was created successfully
     */
    static bool EnsureFolderExistsForClass(const UClass* DynamicTextAssetClass);

    /**
     * Reads raw file contents from a dynamic text asset file.
     * For binary (.dta.bin) files the payload is decompressed before returning, and
     * the serializer format embedded in the binary header is written to OutSerializerFormat.
     * For plain text files (e.g. .dta.json) OutSerializerFormat is set to invalid.
     * Pass the format to FindSerializerForFormat() to obtain the correct deserializer.
     *
     * @param FilePath             Absolute path to the file
     * @param OutContents          Output string - always a text payload after return
     * @param OutSerializerFormat  For binary files: format from the binary header.
     *                             For text files: invalid. Pass nullptr to ignore.
     * @return True if file was read successfully
     */
    static bool ReadRawFileContents(const FString& FilePath, FString& OutContents,
        FSGDTASerializerFormat* OutSerializerFormat = nullptr);

    UE_DEPRECATED(5.6, "Use ReadRawFileContents with FSGDTASerializerFormat* instead. Will be removed in UE 5.7")
    static bool ReadRawFileContents(const FString& FilePath, FString& OutContents,
        uint32* OutSerializerTypeId);

    /**
     * Writes raw file contents to a dynamic text asset file.
     * Creates parent directories if needed.
     *
     * @param FilePath Absolute path to the file
     * @param Contents The contents to write
     * @param bAutoCheckOut Default = true. When true and source control is enabled and the target file
     * already exists on disk, the file is checked out (via the registered SourceControlBridge)
     * before the write. Checkout is game thread only,
     * non-game thread callers MUST pass false (an off-thread checkout is a hard error).
     * A brand-new file is not checked out (that is a mark for add concern).
     * A checkout failure prints a warning and exits.
     * @param bBroadcastChange Default = true. When true and the write succeeds, ON_FILE_CHANGED is
     * broadcast with Modified if the file existed before the write, else Created. High-level
     * mutations that route through this method (create/duplicate/rename/convert) pass false and
     * emit their own correct-kind broadcast, so each user-level mutation fires exactly once.
     * @param ChangedGuid Default = invalid. The asset GUID carried on the broadcast. Direct raw
     * writes that do not know the GUID leave this invalid, the path is always correct. Callers
     * with the GUID in hand (e.g. the editor toolkit save path) should pass it.
     * @return True if file was written successfully
     */
    static bool WriteRawFileContents(const FString& FilePath, const FString& Contents, bool bAutoCheckOut = true,
        bool bBroadcastChange = true, const FGuid& ChangedGuid = FGuid());

    /**
     * Creates a new dynamic text asset file with a generated ID.
     * 
     * @param DynamicTextAssetClass The class of the dynamic text asset
     * @param UserFacingId The human-readable ID for the file
     * @param Extension File extension to use (defaults to JSON)
     * @param OutId Output for the generated ID
     * @param OutFilePath Output for the created file path
     * @return True if file was created successfully
     */
    static bool CreateDynamicTextAssetFile(const UClass* DynamicTextAssetClass, const FString& UserFacingId,
        const FString& Extension, FSGDynamicTextAssetId& OutId, FString& OutFilePath);

    /**
     * Deletes a dynamic text asset file.
     *
     * @param FilePath Absolute path to the file to delete
     * @param bBroadcastChange Default = true. When true and a file was actually deleted,
     * ON_FILE_CHANGED broadcasts Deleted (GUID recovered best-effort before the delete).
     * The rename and convert paths delete the old file as part of a move and pass false so
     * they can emit Renamed instead, keeping a single high-level mutation to one event kind.
     * A delete (file did not exist) never broadcasts.
     * @return True if file was deleted or didn't exist
     */
    static bool DeleteDynamicTextAssetFile(const FString& FilePath, bool bBroadcastChange = true);

    /**
     * Renames a dynamic text asset by moving the file to a new path based on NewUserFacingId.
     * Updates the UserFacingId field in the JSON if present.
     * The ID remains unchanged.
     *
     * Handles source control automatically; pass bHandleSourceControl=false to opt out.
     * When enabled it marks the old path for delete and the new path for add. Source
     * control is game thread only, non-game thread callers MUST pass false.
     *
     * @param SourceFilePath Absolute path to the source file
     * @param NewUserFacingId The new human-readable ID for the dynamic text asset
     * @param OutNewFilePath Output for the new file path after rename
     * @param bHandleSourceControl Default = true. When true and the editor source-control
     * bridge is registered, the old path is marked for delete and the new path for add.
     * @return True if the rename succeeded. False if it failed, including when the source is read-only
     * (refused before writing) or cannot be deleted (the new file is removed again where possible). On failure the
     * source is unchanged, OutNewFilePath is empty, and no source-control mark or broadcast is made.
     */
    static bool RenameDynamicTextAsset(const FString& SourceFilePath, const FString& NewUserFacingId, FString& OutNewFilePath, bool bHandleSourceControl = true);

    /**
     * Duplicates an existing dynamic text asset file with a new name and ID.
     *
     * Handles source control automatically; pass bHandleSourceControl=false to opt out.
     * When enabled it marks the new path for add. Source control is game thread only,
     * non-game thread callers MUST pass false.
     *
     * @param SourceFilePath Absolute path to the source file
     * @param NewUserFacingId The human-readable ID for the duplicate
     * @param OutNewId Output for the generated ID of the duplicate
     * @param OutNewFilePath Output for the created file path
     * @param bHandleSourceControl Default = true. When true and the editor source-control
     * bridge is registered, the new path is marked for add.
     * @return True if file was duplicated successfully
     */
    static bool DuplicateDynamicTextAsset(const FString& SourceFilePath, const FString& NewUserFacingId,
        FSGDynamicTextAssetId& OutNewId, FString& OutNewFilePath, bool bHandleSourceControl = true);

#if WITH_EDITOR
    /**
     * Converts a dynamic text asset file from one format to another.
     * Reads the source file, deserializes into an in-memory provider instance,
     * re-serializes using the target format's serializer, writes the new file,
     * and deletes the old file. All file information (GUID, UserFacingId, Version,
     * AssetTypeId) is preserved through the round-trip.
     *
     * Handles source control automatically; pass bHandleSourceControl=false to opt out.
     * When enabled it marks the old path for delete and the new path for add. Source
     * control is game thread only, non-game thread callers MUST pass false.
     *
     * @param SourceFilePath   Absolute path to the source file
     * @param TargetExtension  Target format extension (e.g., ".dta.xml", ".dta.yaml")
     * @param OutNewFilePath   Output for the new file's absolute path
     * @param bHandleSourceControl Default = true. When true and the editor source-control
     * bridge is registered, the old path is marked for delete and the new path for add.
     * @return True if the conversion succeeded. False if it failed, including when the source is read-only
     * (refused before writing) or cannot be deleted (the new file is removed again where possible). On failure the
     * source is unchanged, OutNewFilePath is empty, and no source-control mark or broadcast is made.
     */
    static bool ConvertFileFormat(const FString& SourceFilePath, const FString& TargetExtension, FString& OutNewFilePath, bool bHandleSourceControl = true);
#endif

    /**
     * Checks if a dynamic text asset file exists.
     * 
     * @param FilePath Absolute path to check
     * @return True if file exists
     */
    static bool FileExists(const FString& FilePath);

    /**
     * Finds the file path for a given Dynamic Text Asset Id by scanning files.
     *
     * @param Id The Id to search for
     * @param OutFilePath Output for the found file path
     * @param SearchClass Optional class to scope the search (faster)
     * @return True if found
     */
    static bool FindFileForId(const FSGDynamicTextAssetId& Id, FString& OutFilePath, const UClass* SearchClass = nullptr);

    /**
     * Returns the root directory for internal plugin files (manifests, extender configs, etc.).
     * Separate from the asset data directory to avoid scanner interference.
     * @return Absolute path to Content/_SGDynamicTextAssets/
     */
    static FString GetInternalFilesRootPath();

    /**
     * Returns the root directory for cooked dynamic text assets.
     * @return Absolute path to Content/_SGDynamicTextAssetsCooked/
     */
    static FString GetCookedDynamicTextAssetsRootPath();

    /**
     * Returns the path to the generated metadata subdirectory within the cooked output.
     * Contains the cook manifest, extender manifests, and type manifests.
     * @return Absolute path to Content/_SGDynamicTextAssetsCooked/_Generated/
     */
    static FString GetCookedGeneratedPath();

    /**
     * Returns the path to the cooked type manifests subdirectory.
     * @return Absolute path to Content/_SGDynamicTextAssetsCooked/_Generated/_TypeManifests/
     */
    static FString GetCookedTypeManifestsPath();

    /**
     * Returns the absolute path to the serializer extender manifests directory.
     * @return Absolute path to Content/_SGDynamicTextAssets/SerializerExtenders/
     */
    static FString GetSerializerExtendersPath();

    /**
     * Builds the full file path for a cooked binary file using its Id.
     *
     * @param Id The Id of the dynamic text asset
     * @return Absolute path: {CookedRoot}/{Id}.dta.bin
     */
    static FString BuildBinaryFilePath(const FSGDynamicTextAssetId& Id);

    /**
     * Returns whether the cooked directory should be used for file lookups.
     * True in packaged builds, false in editor.
     */
    static bool ShouldUseCookedDirectory();

    /**
     * Lazily loads and returns the cook manifest.
     * Returns nullptr in editor builds or if the manifest file is not found.
     */
    static const FSGDynamicTextAssetCookManifest* GetCookManifest();

    // Serializer Registry

    /**
     * Registers a serializer by type and returns whether registration succeeded.
     * Creates a TSharedRef<T> internally and registers by its file extension.
     *
     * @tparam T The serializer class to register
     */
    template<typename T>
    static bool RegisterSerializer()
    {
        static_assert(std::is_base_of_v<ISGDynamicTextAssetSerializer, T>, "T must derive from ISGDynamicTextAssetSerializer");
        return RegisterSerializerInstance(MakeShared<T>());
    }

    /**
     * Unregisters a serializer by type.
     * Instantiates a temporary T to retrieve the file extension.
     *
     * @tparam T The serializer class to unregister
     */
    template<typename T>
    static void UnregisterSerializer()
    {
        static_assert(std::is_base_of_v<ISGDynamicTextAssetSerializer, T>, "T must derive from ISGDynamicTextAssetSerializer");
        const T temp;
        UnregisterSerializerByExtension(temp.GetFileExtension());
    }

    /**
     * Finds a registered serializer by file extension.
     *
     * @param Extension The file extension to look up (case-insensitive)
     * @return The serializer, or nullptr if not found
     */
    static TSharedPtr<ISGDynamicTextAssetSerializer> FindSerializerForExtension(FStringView Extension);

    /**
     * Finds a registered serializer by its format identifier.
     * Used when loading binary (.dta.bin) files to route the payload to the correct deserializer.
     *
     * @param Format The serializer format to look up
     * @return The serializer, or nullptr if not found
     */
    static TSharedPtr<ISGDynamicTextAssetSerializer> FindSerializerForFormat(FSGDTASerializerFormat Format);

    UE_DEPRECATED(5.6, "Use FindSerializerForFormat instead. Will be removed in UE 5.7")
    static TSharedPtr<ISGDynamicTextAssetSerializer> FindSerializerForTypeId(uint32 TypeId);

    /**
     * Returns the serializer format for the serializer registered under the given file extension.
     * Returns an invalid format if no serializer is registered for that extension.
     *
     * @param Extension File extension (e.g., ".dta.json")
     * @return The serializer format, or invalid if not found
     */
    static FSGDTASerializerFormat GetFormatForExtension(const FString& Extension);

    UE_DEPRECATED(5.6, "Use GetFormatForExtension instead. Will be removed in UE 5.7")
    static uint32 GetTypeIdForExtension(const FString& Extension);

    /**
     * Finds a registered serializer for a given file path.
     * Extracts the double extension (e.g., "dta.json" from "file.dta.json").
     *
     * @param FilePath The file path to extract the extension from
     * @return The serializer, or nullptr if no match
     */
    static TSharedPtr<ISGDynamicTextAssetSerializer> FindSerializerForFile(const FString& FilePath);

    /**
     * Returns the extension for the given file path if it's a registered extension.
     * Returns empty string if not a recognized dynamic text asset file format.
     * 
     * @param FilePath The file path to check
     * @return The canonical extension, e.g. ".dta.json", or empty string
     */
    static FString GetSupportedExtensionForFile(const FString& FilePath);

    /**
     * Returns all registered file extensions.
     *
     * @param OutExtensions Array to populate with extension strings
     */
    static void GetAllRegisteredExtensions(TArray<FString>& OutExtensions);

    /**
     * Builds a diagnostic description string for each registered serializer.
     * Each entry is formatted as: "TypeId=N | Extension='ext' | Format='name'"
     * Used by USGDynamicTextAssetStatics::LogRegisteredSerializers() and GetRegisteredSerializerDescriptions().
     *
     * @param OutDescriptions Array populated with one entry per registered serializer
     */
    static void GetAllRegisteredSerializerDescriptions(TArray<FString>& OutDescriptions);

    /**
     * Returns a list of all currently registered serializer instances.
     *
     * @return Array of shared pointers to registered serializers
     */
    static TArray<TSharedPtr<ISGDynamicTextAssetSerializer>> GetAllRegisteredSerializers();

    /** Strips standard Unreal type prefixes (U, A, F) from class name */
    static FString StripClassPrefix(const FString& ClassName);

    /**
     * Delegate for generating default file contents for a new dynamic text asset.
     * Fired by CreateDynamicTextAssetFile after a new ID is generated.
     *
     * Params: DynamicTextAssetClass, Id, UserFacingId, Serializer
     * The Serializer param is the registered ISGDynamicTextAssetSerializer for the file's
     * extension. Call Serializer->GetDefaultFileContent(DynamicTextAssetClass, Id, UserFacingId)
     * to produce valid default content, or return a custom string for editor UX needs.
     */
    static FSGDataGenerateDefaultContentDelegate ON_GENERATE_DEFAULT_CONTENT;

    /** Relative root directory (from Content). */
    static const FString DEFAULT_RELATIVE_ROOT_PATH;

    /**
     * Non-owning pointer to the single Editor-registered source-control bridge.
     *
     * Null in cooked/runtime builds and until the Editor module's StartupModule
     * registers it (set/cleared in SGDTAEditorModule.cpp). When null, auto-checkout
     * in WriteRawFileContents is a graceful no-op. Public so the Editor module can
     * assign it and so automation can register a fake.
     */
    static ISGDTASourceControlBridge* SOURCE_CONTROL_BRIDGE;

    /**
     * Broadcast once per successful in-process file mutation (create, delete, rename,
     * duplicate, convert, and direct writes through WriteRawFileContents).
     *
     * Runtime delegate: fires in ALL build configs, independent of source-control state
     * (it is never gated by WITH_EDITOR or SOURCE_CONTROL_BRIDGE). Subscribers such as the
     * SCC status cache (owned by a later epic) use it to invalidate path-keyed state. The
     * cache itself is not referenced here; this class only publishes the signal.
     */
    static FOnDTAFileChanged ON_FILE_CHANGED;

private:
    static FSGDynamicTextAssetFileInfo ExtractFileInfoFromFileInternal(const FString& FilePath, bool bLogReadErrors);


    /**
     * Builds a relative path from class hierarchy (excludes USGDynamicTextAsset).
     * Each segment is formatted as {StrippedClassName}_{TypeId} when a valid TypeId
     * is available from the registry. Falls back to class name only during early
     * startup or when the registry has not yet assigned TypeIds.
     */
    static FString BuildClassHierarchyPath(const UClass* DynamicTextAssetClass);

    /** Registers a serializer instance and returns whether registration succeeded. */
    static bool RegisterSerializerInstance(TSharedRef<ISGDynamicTextAssetSerializer> Serializer);

    /** Removes a serializer by extension string. Called by the template overload. */
    static void UnregisterSerializerByExtension(const FString& Extension);

    /** Registered serializers keyed by file extension (case-insensitive) */
    static TMap<FString, TSharedRef<ISGDynamicTextAssetSerializer>> REGISTERED_SERIALIZERS;

    /** Registered serializers keyed by format identifier - used for binary file routing */
    static TMap<FSGDTASerializerFormat, TSharedRef<ISGDynamicTextAssetSerializer>> REGISTERED_SERIALIZERS_BY_FORMAT;
};

