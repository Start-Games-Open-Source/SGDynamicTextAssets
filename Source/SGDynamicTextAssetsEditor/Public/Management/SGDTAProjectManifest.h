// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#include "Core/SGDynamicTextAssetVersion.h"
#include "Core/SGDTASerializerFormat.h"
#include "Misc/Crc.h"

/**
 * Aggregated format version data for a single serializer type.
 * Tracks the distribution of file format versions across all DTA files
 * that use this serializer.
 */
struct SGDYNAMICTEXTASSETSEDITOR_API FSGDTASerializerFormatVersionInfo
{
	/** The serializer format (e.g., 1 for JSON, 2 for XML, 3 for YAML). */
	FSGDTASerializerFormat SerializerFormat;

	/** Human-readable serializer name (e.g., "JSON"). */
	FString SerializerName;

	/** File extension handled by this serializer (e.g., ".dta.json"). */
	FString FileExtension;

	/** The serializer's current file format version (from GetFileFormatVersion()). */
	FSGDynamicTextAssetVersion CurrentSerializerVersion;

	/** Highest file format version found across all files for this serializer. */
	FSGDynamicTextAssetVersion HighestFound;

	/** Lowest file format version found across all files for this serializer. */
	FSGDynamicTextAssetVersion LowestFound;

	/** Total number of DTA files using this serializer. */
	int32 TotalFileCount = 0;

	/** Count of files at each format version string (e.g., "1.0.0" -> 42). */
	TMap<FString, int32> CountByVersion;
};

/**
 * Project-level coordination manifest for the DTA plugin.
 *
 * Stored at Content/_SGDynamicTextAssets/ProjectManifest.json. Shared via source control.
 * Editor/development-only, NOT cooked or included in packaged builds.
 *
 * Responsibilities:
 * - Tracks the manifest folder organization version (for automated migration).
 * - Lists all type manifest and extender manifest file paths.
 * - Stores per-serializer format version distribution (absorbed from ProjectInfoCache).
 */
class SGDYNAMICTEXTASSETSEDITOR_API FSGDTAProjectManifest
{
public:

	static constexpr int32 CURRENT_ORGANIZATION_VERSION = 1;

	FSGDTAProjectManifest() = default;

	/**
	 * Save the manifest to a JSON file at the given path. Only an editor session saves, and an unusable manifest is never
	 * saved, so its file keeps its content. The result is false in both cases.
	 */
	bool SaveToFile(const FString& FilePath) const;

	/**
	 * Load the manifest from a JSON file at the given path.
	 *
	 * A missing file is normal before the first save. A file that exists but cannot be used makes the manifest unusable,
	 * with one Error that names the file: it cannot be read or parsed, its schema is wrong, it has no version number or no
	 * list of manifests, or a newer version of the plugin wrote it. An older version loads, so that it can be migrated.
	 *
	 * @see IsUnusable
	 */
	bool LoadFromFile(const FString& FilePath);

	/** Returns the default manifest file path under Content/_SGDynamicTextAssets/. */
	static FString GetDefaultManifestPath();

	// Organization version

	/** Returns the organization version from the loaded file (0 if not loaded). */
	int32 GetOrganizationVersion() const;

	/** Set the organization version. */
	void SetOrganizationVersion(int32 InVersion);

	/** Returns true if the loaded organization version matches CURRENT_ORGANIZATION_VERSION. */
	bool IsCurrentVersion() const;

	/** Returns true if the manifest has been loaded from disk. */
	bool IsLoaded() const;

	/** True when the last load found a file that exists but cannot be used. Saving the manifest is then refused. */
	bool IsUnusable() const;

	// Manifest path tracking (relative to GetInternalFilesRootPath)

	/** Get the relative paths to all tracked type manifest files. */
	const TArray<FString>& GetTypeManifestPaths() const;

	/** Set the relative paths to all type manifest files. */
	void SetTypeManifestPaths(const TArray<FString>& InPaths);

	/** Get the relative paths to all tracked extender manifest files. */
	const TArray<FString>& GetExtenderManifestPaths() const;

	/** Set the relative paths to all extender manifest files. */
	void SetExtenderManifestPaths(const TArray<FString>& InPaths);

	// Path resolution utilities

	/**
	 * Resolve a relative path against the internal files root.
	 * @param RelativePath Path relative to Content/_SGDynamicTextAssets/
	 * @return Absolute filesystem path
	 */
	static FString ResolveRelativePath(const FString& RelativePath);

	/**
	 * Convert an absolute path to a relative path from the internal files root.
	 * @param AbsolutePath Absolute filesystem path
	 * @return Path relative to Content/_SGDynamicTextAssets/
	 */
	static FString MakeRelativePath(const FString& AbsolutePath);

	// Format version tracking (absorbed from FSGDynamicTextAssetProjectInfoCache)

	/**
	 * Record a file's format version contribution, keyed by the file's normalized full path.
	 * Called during the scan phase for each DTA file, and incrementally on file save.
	 *
	 * Recording a path that is already tracked replaces its earlier contribution instead of adding to it.
	 * An identical contribution is a no-op, so repeated saves leave the aggregates unchanged.
	 * A changed contribution moves the file between CountByVersion buckets, removes empty buckets,
	 * and recomputes HighestFound and LowestFound from the remaining buckets.
	 * Relative and absolute paths to the same file are treated as one file.
	 * The per-path tracking is in-memory only and is not written to the manifest file.
	 *
	 * @param FilePath Path to the DTA file (relative to the process base directory, or absolute)
	 * @param SerializerFormat The serializer format that handles this file
	 * @param FileFormatVersion The format version found in the file
	 */
	void RecordFileVersion(const FString& FilePath, const FSGDTASerializerFormat& SerializerFormat, const FSGDynamicTextAssetVersion& FileFormatVersion);

	/**
	 * Record a path contribution and report whether the serialized aggregates changed.
	 * An identical contribution returns false.
	 */
	bool RecordFileVersionIfChanged(const FString& FilePath, const FSGDTASerializerFormat& SerializerFormat, const FSGDynamicTextAssetVersion& FileFormatVersion);

	/**
	 * Record an untracked format version contribution. Always adds to the aggregates,
	 * so recording the same file twice counts it twice.
	 *
	 * @deprecated Use the RecordFileVersion overload that takes a file path instead. Will be removed in UE 5.7.
	 */
	UE_DEPRECATED(5.6, "Use RecordFileVersion(const FString& FilePath, ...) overload instead. Will be removed in UE 5.7.")
	void RecordFileVersion(const FSGDTASerializerFormat& SerializerFormat, const FSGDynamicTextAssetVersion& FileFormatVersion);

	/**
	 * Move a tracked file's contribution from its old path to its new path after a rename or format conversion.
	 * The aggregates are unchanged, so a later RecordFileVersion for the new path replaces the moved contribution
	 * instead of adding a second one. Untracked old paths are ignored.
	 * If the new path is already tracked, the old path's contribution is a duplicate of the same file and is removed.
	 *
	 * @param OldFilePath Path the file had before the rename (relative to the process base directory, or absolute)
	 * @param NewFilePath Path the file has after the rename (relative to the process base directory, or absolute)
	 * @return True if the old path was tracked, meaning the new path is now tracked and the manifest may need saving
	 */
	bool RenameTrackedFile(const FString& OldFilePath, const FString& NewFilePath);

	/** Remove a tracked file contribution by normalized path. Returns false when the path is untracked. */
	bool RemoveTrackedFile(const FString& FilePath);

	/**
	 * Populate the CurrentSerializerVersion field for all tracked serializers
	 * by querying the registered serializer instances.
	 * Call after scan phase completes.
	 */
	void PopulateCurrentSerializerVersions();

	/** Get format info for a specific serializer format. Returns nullptr if not tracked. */
	const FSGDTASerializerFormatVersionInfo* GetInfoForSerializer(const FSGDTASerializerFormat& SerializerFormat) const;

	/** Get all serializer format version infos. */
	const TMap<FSGDTASerializerFormat, FSGDTASerializerFormatVersionInfo>& GetAllFormatVersions() const;

	/** Reset all format version data, including per-file path tracking. Call before a full rescan. */
	void ResetFormatVersionData();

	/** Mark the format version data as needing a rescan (e.g., after a file delete). */
	void MarkFormatVersionsDirty();

	/** Returns true if a full format version scan is needed (dirty or not loaded). */
	bool FormatVersionsNeedScan() const;

private:

	/** A single file's contribution to the format version aggregates. */
	struct FSGDTAFileVersionContribution
	{
		/** The serializer format that handles the file. */
		FSGDTASerializerFormat SerializerFormat;

		/** The format version recorded for the file. */
		FSGDynamicTextAssetVersion FileFormatVersion;
	};

	struct FTrackedFilePathKey
	{
		explicit FTrackedFilePathKey(FString InValue)
			: Value(MoveTemp(InValue))
		{
		}

		bool operator==(const FTrackedFilePathKey& Other) const
		{
			return Value.Equals(Other.Value, ESearchCase::CaseSensitive);
		}

		friend uint32 GetTypeHash(const FTrackedFilePathKey& Key)
		{
			return FCrc::StrCrc32(*Key.Value);
		}

		FString Value;
	};

	/** Convert a file path to a canonical tracking key using FPaths::IsSamePath case semantics. */
	static FString NormalizeTrackedFilePath(const FString& FilePath);

	/** Add one file's contribution to the aggregates for its serializer. */
	void Internal_AddContribution(const FSGDTASerializerFormat& SerializerFormat, const FSGDynamicTextAssetVersion& FileFormatVersion);

	/** Remove one file's contribution from the aggregates, dropping empty buckets and empty serializer entries. */
	void Internal_RemoveContribution(const FSGDTAFileVersionContribution& Contribution);

	/** Recompute HighestFound and LowestFound from the remaining CountByVersion keys. */
	static void Internal_RecomputeVersionBounds(FSGDTASerializerFormatVersionInfo& Info);

	/**
	 * Blocks saving the manifest and logs the one Error for the file.
	 *
	 * @param FilePath Full path of the file that cannot be used
	 * @param Reason Start of the Error, without a period at the end. Names the file.
	 */
	void Internal_MarkUnusable(const FString& FilePath, const FString& Reason);

	/** Organization version from the file. 0 means pre-v1 or not loaded. */
	int32 OrganizationVersion = 0;

	/** Relative paths to type manifest files within Content/_SGDynamicTextAssets/. */
	TArray<FString> TypeManifestRelativePaths;

	/** Relative paths to extender manifest files within Content/_SGDynamicTextAssets/. */
	TArray<FString> ExtenderManifestRelativePaths;

	/** Per-serializer format version tracking. Key = SerializerFormat. */
	TMap<FSGDTASerializerFormat, FSGDTASerializerFormatVersionInfo> FormatVersionsBySerializerId;

	/**
	 * Per-file contributions recorded since the last reset. Key = normalized full file path.
	 * In-memory only; never serialized to the manifest file.
	 */
	TMap<FTrackedFilePathKey, FSGDTAFileVersionContribution> ContributionsByFilePath;

	/** Full path of the file that the last load could not use. Empty when the manifest may be saved. */
	FString UnusableFilePath;

	/** True if the manifest has been loaded from disk. */
	uint8 bIsLoaded : 1 = false;

	/** True if the format version data is stale and needs a rescan. */
	uint8 bFormatVersionsDirty : 1 = true;
};
