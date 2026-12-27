// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#include "Settings/SGDTASettings.h"
#include "UObject/CookEnums.h"

class FSGDynamicTextAssetCookManifest;
enum class EDataValidationUsecase : uint8;

/**
 * Static utility class for cooking dynamic text asset files.
 *
 * Provides shared cook logic used by both the cook commandlet (CI/CD)
 * and the cook delegate (editor packaging). Produces flat ID-named
 * binary files and a cook manifest in the output directory.
 *
 * Output format:
 *   {OutputDirectory}/
 *   ├── {Id1}.dta.bin
 *   ├── {Id2}.dta.bin
 *   ├── ...
 *   └── _Generated/
 *       ├── dta_manifest.bin
 *       ├── DTA_{FrameworkKey}_Extenders.dta.bin
 *       └── _TypeManifests/
 *           ├── {RootTypeId1}.json
 *           └── {RootTypeId2}.json
 *
 * The default cooked root is Content/_SGDynamicTextAssetsCooked. The _Generated/
 * directory is its only subdirectory.
 *
 * @see USGDynamicTextAssetCookCommandlet
 * @see FSGDynamicTextAssetCookManifest
 */
class SGDYNAMICTEXTASSETSEDITOR_API FSGDynamicTextAssetCookUtils
{
public:

	/**
	 * Deletes the cooked output in OutputDirectory: every .dta.bin file at its top level and the
	 * _Generated/ subdirectory (manifest, extenders, type manifests). Safe to call when the directory
	 * does not exist.
	 *
	 * Refuses, logging an Error and deleting nothing, when OutputDirectory equals, contains or is inside
	 * the DTA source root or the internal files root, or equals ProjectContentDir or ProjectDir.
	 * The source root can hold .dta.bin source files, so cleaning it would delete source data.
	 *
	 * @param OutputDirectory Absolute path to the cooked output directory to clean
	 * @return True if the directory is clean after the operation (or did not exist), false if the target
	 *         was refused or any delete failed
	 */
	static bool CleanCookedDirectory(const FString& OutputDirectory);

	/** Cleans the default cooked output directory. Forwards GetCookedOutputRootPath() to CleanCookedDirectory(OutputDirectory). */
	static bool CleanCookedDirectory();

	/**
	 * Validates a single .dta.json file's structure and content.
	 * Checks JSON structure, ID, class name, and version fields.
	 *
	 * @param FilePath Absolute path to the .dta.json file
	 * @param OutErrors Output array of error messages (empty if valid)
	 * @return True if validation passed (no errors)
	 */
	static bool ValidateDynamicTextAssetFile(const FString& FilePath, TArray<FString>& OutErrors);

	/**
	 * Validates a single .dta.json file and its transient object using the specified engine validation usecase.
	 *
	 * @param FilePath Absolute path to the .dta.json file
	 * @param OutErrors Output array of error messages (empty if valid)
	 * @param Usecase Engine validation usecase for the authoring trigger
	 * @return True if validation passed (no errors)
	 */
	static bool ValidateDynamicTextAssetFile(
		const FString& FilePath,
		TArray<FString>& OutErrors,
		EDataValidationUsecase Usecase);

	/**
	 * Cooks a single .dta.json file to flat ID-named binary format.
	 * Extracts file information (ID, ClassName, UserFacingId) from the JSON,
	 * converts to compressed binary, writes {Id}.dta.bin to OutputDirectory,
	 * and adds an entry to the manifest.
	 *
	 * @param JsonFilePath Absolute path to the source .dta.json file
	 * @param OutputDirectory Absolute path to the flat output directory
	 * @param CompressionMethod Compression algorithm to use
	 * @param OutManifest Manifest to add the cooked entry to
	 * @return True if conversion and manifest entry succeeded
	 */
	static bool CookDynamicTextAssetFile(
		const FString& JsonFilePath,
		const FString& OutputDirectory,
		ESGDynamicTextAssetCompressionMethod CompressionMethod,
		FSGDynamicTextAssetCookManifest& OutManifest);

	/**
	 * Cooks all .dta.json files to flat ID-named binary format with manifest.
	 * Collects the source files (applying ClassFilter), then hands them to CookDynamicTextAssetFiles,
	 * which validates, cleans and cooks.
	 *
	 * The pre-cook clean of OutputDirectory runs only after every file passes validation, and only when
	 * bSkipPreClean is false and the bCleanCookedDirectoryBeforeCook setting is enabled.
	 *
	 * A non-empty ClassFilter makes the cook an incremental re-cook of that one class: it never cleans the whole
	 * directory, it replaces only that class's binaries and manifest entries, and it keeps every other class's
	 * output (see CookDynamicTextAssetFiles). A ClassFilter that matches no files cooks and deletes nothing.
	 * The files are chosen by SelectSourceFilesForCook, so when the class has files, a source whose class or Id
	 * cannot be read fails validation instead of being skipped. A failed type-manifest copy (see
	 * CopyTypeManifestsToCookedOutput) is reported in OutErrors and makes the cook return false.
	 *
	 * @param OutputDirectory Absolute path to the output directory
	 * @param ClassFilter If non-empty, only re-cook the files of this exact class (matched by DoesClassNameMatchFilter)
	 * @param OutErrors Output array of error messages from validation and cook failures
	 * @param bSkipPreClean If true, skips pre-cook directory cleaning regardless of settings (for commandlet -noclean override)
	 * @return True if the cook finished with no errors; false whenever OutErrors is non-empty
	 */
	static bool CookAllDynamicTextAssets(
		const FString& OutputDirectory,
		const FString& ClassFilter,
		TArray<FString>& OutErrors,
		bool bSkipPreClean = false);

	/**
	 * Cooks all selected files after validating each with the specified engine usecase.
	 *
	 * @param OutputDirectory Absolute path to the output directory
	 * @param ClassFilter If non-empty, only re-cook this exact class
	 * @param OutErrors Output array of error messages from validation and cook failures
	 * @param Usecase Engine validation usecase for the authoring trigger
	 * @param bSkipPreClean If true, skips pre-cook directory cleaning regardless of settings
	 * @return True if the cook finished with no errors; false whenever OutErrors is non-empty
	 */
	static bool CookAllDynamicTextAssets(
		const FString& OutputDirectory,
		const FString& ClassFilter,
		TArray<FString>& OutErrors,
		EDataValidationUsecase Usecase,
		bool bSkipPreClean = false);

	/**
	 * Validates, cleans and cooks an explicit list of source files into OutputDirectory.
	 *
	 * Order: validate every file first; on any validation failure, log an Error and return false
	 * without touching OutputDirectory. Only then, if bCleanBeforeCook is true, clean OutputDirectory
	 * (a failed clean aborts the cook). Then write {Id}.dta.bin files, the cook manifest, the baked
	 * extender manifests and the type manifests (CopyTypeManifestsToCookedOutput, whose failures are errors).
	 *
	 * With a non-empty ClassFilter the cook is an incremental re-cook of that class, and SourceFiles must be
	 * exactly that class's source files:
	 * - OutputDirectory is never cleaned as a whole. If bCleanBeforeCook is true and OutputDirectory is a
	 *   protected location (see CleanCookedDirectory), the cook aborts before writing anything.
	 * - The existing _Generated/dta_manifest.bin is loaded before anything is written. If it exists but cannot be
	 *   loaded, the cook fails and writes nothing. If it does not exist, the new manifest lists only this class.
	 * - After the cook pass, MergeExistingManifestForClassFilter carries over the other classes' entries and drops
	 *   this class's stale ones, deleting their binaries when bCleanBeforeCook is true.
	 *
	 * @param SourceFiles Absolute paths of the source DTA files to cook
	 * @param OutputDirectory Absolute path to the output directory
	 * @param OutErrors Output array of error messages; each validation error is prefixed with the file path
	 * @param bCleanBeforeCook If true, cleans OutputDirectory after validation passes and before writing; with a
	 *        ClassFilter, deletes only the stale binaries of that class instead
	 * @param ClassFilter If non-empty, the class SourceFiles were collected for, which makes the cook incremental
	 * @return True if the cook finished with no errors; false whenever OutErrors is non-empty
	 */
	static bool CookDynamicTextAssetFiles(
		const TArray<FString>& SourceFiles,
		const FString& OutputDirectory,
		TArray<FString>& OutErrors,
		bool bCleanBeforeCook,
		const FString& ClassFilter = FString());

	/**
	 * Validates, cleans and cooks an explicit list of source files with an engine validation usecase.
	 *
	 * @param SourceFiles Absolute paths of the source DTA files to cook
	 * @param OutputDirectory Absolute path to the output directory
	 * @param OutErrors Output array of error messages; each validation error is prefixed with the file path
	 * @param bCleanBeforeCook If true, cleans OutputDirectory after validation passes
	 * @param ClassFilter If non-empty, the class SourceFiles were collected for
	 * @param Usecase Engine validation usecase for the authoring trigger
	 * @return True if the cook finished with no errors; false whenever OutErrors is non-empty
	 */
	static bool CookDynamicTextAssetFiles(
		const TArray<FString>& SourceFiles,
		const FString& OutputDirectory,
		TArray<FString>& OutErrors,
		bool bCleanBeforeCook,
		const FString& ClassFilter,
		EDataValidationUsecase Usecase);

	/**
	 * Copies the type manifest of every registered root class to GeneratedDirectory/_TypeManifests/{RootTypeId}.json,
	 * which is where cooked builds load the TypeId to class mappings from. The copy is written from the manifest in memory,
	 * so it has the TypeIds that this cook used, and a missing source file is no error. One Warning lists the classes
	 * whose TypeId is not saved in a source manifest, because every cook gives them a new one.
	 *
	 * Each of these is an error, logged with the paths involved (and the root class for the per-root failures) and added
	 * to OutErrors as one entry: the registry is unavailable, the _TypeManifests directory cannot be created, a root's
	 * source manifest file cannot be used, a root's TypeId is invalid, or a copy fails. A failed copy also attempts to delete
	 * any partial destination file, and logs a Warning if that delete fails. A registered root with no type manifest in
	 * memory does not fail the copy: it is logged at Log level when a root it derives from has a manifest that covers it,
	 * and with a Warning otherwise.
	 *
	 * @param GeneratedDirectory Absolute path to the cooked output's _Generated directory
	 * @param OutErrors Receives one entry per failure; existing entries are kept
	 * @return True if every root with a type manifest was copied
	 */
	static bool CopyTypeManifestsToCookedOutput(const FString& GeneratedDirectory, TArray<FString>& OutErrors);

	/**
	 * Selects the source files a cook processes from AllFiles, dropping files without a supported extension.
	 * With a non-empty ClassFilter it keeps the files of that class (see DoesClassNameMatchFilter) and, when at least
	 * one file of the class matched, also every file whose class or Id cannot be read: an unparseable file, a type
	 * that resolves to no class (an unknown TypeId, or a type value that is not a GUID and names no loaded DTA class), or a
	 * missing or malformed Id. Validation then rejects those and the cook aborts before
	 * writing anything, as a full cook would. Skipping them instead would make the manifest merge treat their DTAs as
	 * deleted and remove their cooked binaries. When nothing of the class matched, the selection is empty: nothing is
	 * cooked or merged, so those files are not at risk.
	 *
	 * @param AllFiles Absolute paths of the candidate source files, for example from FindAllDynamicTextAssetFiles
	 * @param ClassFilter If non-empty, the class to select
	 * @param OutSourceFiles Receives the selected files, in AllFiles order
	 */
	static void SelectSourceFilesForCook(const TArray<FString>& AllFiles, const FString& ClassFilter, TArray<FString>& OutSourceFiles);

	/**
	 * Returns true if ClassName matches the class filter ClassFilter. A leading 'U' followed by an uppercase
	 * letter is ignored on both names and the comparison is case-insensitive, so "UWeaponData" and "WeaponData"
	 * match each other. Subclasses do not match.
	 *
	 * @param ClassName The class name from a DTA file or a cook manifest entry
	 * @param ClassFilter The class filter, for example the cook commandlet's -class value
	 * @return True if the names match
	 */
	static bool DoesClassNameMatchFilter(const FString& ClassName, const FString& ClassFilter);

	/**
	 * Completes the manifest of a class-filtered cook from the manifest that was in OutputDirectory before it.
	 * InOutManifest holds the entries cooked in this run. Each entry of ExistingManifest whose Id is not in
	 * InOutManifest is handled as follows:
	 * - Another class, with its {Id}.dta.bin present in OutputDirectory: added to InOutManifest unchanged.
	 * - Another class, with its binary missing: dropped.
	 * - The filtered class: dropped, because its source was deleted, moved or changed class, or it failed to cook in
	 *   this run. Its binary is deleted when bDeleteStaleFilteredBinaries is true, OutputDirectory passes the
	 *   protected-location check that CleanCookedDirectory uses, and no carried-over entry of another class has the
	 *   same Id. Stale entries are handled after every carry-over, so the result never depends on entry order.
	 *
	 * @param ExistingManifest The manifest loaded from OutputDirectory before the cook wrote anything
	 * @param OutputDirectory Absolute path to the cooked output directory
	 * @param ClassFilter The class filter of the cook
	 * @param bDeleteStaleFilteredBinaries If true, deletes the binaries of the dropped filtered-class entries
	 * @param InOutManifest The manifest of this cook; receives the carried-over entries
	 * @return False if OutputDirectory is protected while deletion was requested, or a stale binary could not be
	 *         deleted. The entries are merged either way.
	 */
	static bool MergeExistingManifestForClassFilter(
		const FSGDynamicTextAssetCookManifest& ExistingManifest,
		const FString& OutputDirectory,
		const FString& ClassFilter,
		bool bDeleteStaleFilteredBinaries,
		FSGDynamicTextAssetCookManifest& InOutManifest);

	/**
	 * Returns the root directory for cooked dynamic text assets.
	 * Delegates to FSGDynamicTextAssetFileManager::GetCookedDynamicTextAssetsRootPath().
	 *
	 * @return Absolute path to Content/_SGDynamicTextAssetsCooked/
	 */
	static FString GetCookedOutputRootPath();

	/**
	 * Decides whether the automatic cook started by UE::Cook::FDelegates::CookStarted
	 * should clean and write the cooked output in the current process.
	 *
	 * Every cook process broadcasts CookStarted, including each multi-process cook (MPCook) worker, but they all
	 * share one output directory, so only one process per cook session may write it:
	 * - MPCook worker: skipped, the MPCook director writes the output.
	 * - DLC cook: skipped, DLC staging does not stage the project-level cooked directory.
	 * - By-the-book cook or cook-on-the-fly session in a single process or the MPCook director: runs.
	 *
	 * Values that ICookInfo never reports (EProcessType::AllMPCook, ECookType::Unknown,
	 * ECookingDLC::Unknown) keep the previous behavior and run, so an engine change cannot
	 * silently drop dynamic text asset data from a build.
	 *
	 * Pure function of its inputs, so it can be tested without an ICookInfo.
	 *
	 * @param ProcessType The role of this process in the cook session (ICookInfo::GetProcessType)
	 * @param CookType The type of the running cook (ICookInfo::GetCookType)
	 * @param CookingDLC Whether DLC is being cooked (ICookInfo::GetCookingDLC)
	 * @param OutReason Explains the decision: why the cook is skipped, or the cook type and process type it runs for
	 * @return True if this process should run the automatic cook
	 */
	static bool ShouldRunAutomaticCook(
		UE::Cook::EProcessType ProcessType,
		UE::Cook::ECookType CookType,
		UE::Cook::ECookingDLC CookingDLC,
		FString& OutReason);

	/**
	 * Scans all DTA files and groups soft reference package names by their AssetBundles
	 * metadata tag value. Deserializes each DTA into a transient UObject and uses
	 * FSGDynamicTextAssetBundleData::ExtractFromObject() to collect bundle entries.
	 * Soft references without AssetBundles metadata are grouped under NAME_None.
	 *
	 * @param OutBundlePackages Map of bundle name to array of package names
	 * @return Total number of unique packages found across all bundles
	 */
	static int32 GatherSoftReferencesBySGDTBundle(TMap<FName, TArray<FName>>& OutBundlePackages);

	/**
	 * Scans all DTA files and gathers soft object/class references from their properties.
	 * Used during cook to ensure referenced assets are included in packaged builds.
	 *
	 * Deserializes each DTA into a transient UObject and recursively walks all UProperties
	 * to find FSoftObjectPath and FSoftClassPath values. Skips empty paths and /Script/ paths
	 * (native classes are always available).
	 *
	 * @param OutPackageNames Deduplicated package names (e.g., "/Game/Weapons/Sword")
	 * @return Number of unique packages found
	 */
	static int32 GatherSoftReferencesFromAllFiles(TArray<FName>& OutPackageNames);

private:

#if WITH_DEV_AUTOMATION_TESTS
	/** Tests walk one object in memory. The public functions read every DTA of the project. */
	friend class FSGDTACookUtilsTestAccess;
#endif

	/**
	 * Recursively walks a property and collects soft object/class reference package names.
	 * Handles FSoftObjectProperty, FSoftClassProperty, FStructProperty, FArrayProperty, FMapProperty, FSetProperty.
	 *
	 * @param Property The property to inspect
	 * @param ContainerPtr Pointer to the struct/object containing this property
	 * @param OutPackageNames Set to collect unique package names into
	 */
	static void GatherSoftReferencesFromProperty(const FProperty* Property, const void* ContainerPtr, TSet<FName>& OutPackageNames);

	static bool Internal_CookAllDynamicTextAssets(
		const FString& OutputDirectory,
		const FString& ClassFilter,
		TArray<FString>& OutErrors,
		bool bSkipPreClean,
		const EDataValidationUsecase* Usecase);

	static bool Internal_CookDynamicTextAssetFiles(
		const TArray<FString>& SourceFiles,
		const FString& OutputDirectory,
		TArray<FString>& OutErrors,
		bool bCleanBeforeCook,
		const FString& ClassFilter,
		const EDataValidationUsecase* Usecase);

	/**
	 * Returns true if no cooked files may be deleted from Directory: it equals, contains or is inside the DTA source root
	 * or the internal files root, or it equals ProjectContentDir or ProjectDir. Paths are compared in absolute
	 * form with duplicate slashes, trailing '/.' segments and the trailing dots and spaces of every segment
	 * removed (stricter than Windows, which ignores them). A path that still contains a '..' segment the engine
	 * could not collapse is refused too, because it cannot be compared reliably.
	 * Every path that deletes cooked files runs this check before deleting anything: CleanCookedDirectory (the whole
	 * pre-clean), CookDynamicTextAssetFiles for a class-filtered cook with the pre-clean enabled (it aborts before
	 * writing), and MergeExistingManifestForClassFilter before it deletes stale binaries. Relaxing the rule relaxes
	 * all three. The post-package cleanup handler (SGDynamicTextAssetsPostPackageCleanup.cs) deletes only the fixed
	 * default cooked directory and does not use it.
	 *
	 * @param Directory The output directory that cooked files are about to be deleted from
	 * @param OutReason Set to a description of the protected location when the result is true
	 * @return True if Directory is protected and no cooked files may be deleted from it
	 */
	static bool IsProtectedCleanTarget(const FString& Directory, FString& OutReason);
};
