// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"

#include "SGDTACookCommandlet.generated.h"

/**
 * Commandlet for validating and cooking dynamic text asset files.
 *
 * NOTE: For editor packaging (File > Package Project), the cook delegate
 * automatically invokes cooking - you typically do not need to run this
 * commandlet manually. It remains available for CI/CD pipelines and
 * custom workflows.
 *
 * This commandlet:
 * - Scans all source DTA files in Content/SGDynamicTextAssets/
 * - Validates every file first (cook mode always validates; -validate stops after validation)
 * - Cleans the output directory only after validation passes (a -class cook never cleans it as a whole), then converts
 *   the files to compressed binary .dta.bin format
 * - Outputs flat ID-named files + _Generated/dta_manifest.bin
 * Cook and -validate modes wait for the Asset Registry search before validating, because validation checks soft references against it.
 *
 * Default output: Content/_SGDynamicTextAssetsCooked/
 * The -output flag overrides this for custom workflows.
 *
 * Command Line Usage:
 *   UnrealEditor-Cmd.exe <ProjectPath> -run=SGDynamicTextAssetCook [options]
 *
 * Options:
 *   -validate    Run validation only, do not cook (with -class, only the files readable as that class)
 *   -clean       Clean only: delete the cooked files (.dta.bin files and _Generated/) in the output directory
 *                (the default or -output) without cooking. Refuses protected locations such as the DTA source root.
 *   -noclean     Skip pre-cook directory cleaning (for build machine iterative builds)
 *   -output=Path Output directory for cooked files (relative to project root)
 *                Overrides default Content/_SGDynamicTextAssetsCooked/
 *   -class=Name  Incremental re-cook of one class (e.g., UWeaponData; subclasses are not included). Only that
 *                class's .dta.bin files and manifest entries are replaced, and every other class's output stays.
 *                Stale files of that class are deleted unless the pre-clean is off or -noclean is set. The existing
 *                manifest must be readable, and when the class has files, a source whose class or Id cannot be read
 *                fails the cook, as in a full cook. With no manifest yet (a fresh workspace, or after -clean or the
 *                post-package cleanup) it succeeds with a Warning and lists only that class, so run a full cook
 *                first. A class that matches no files cooks and deletes nothing. With
 *                -validate, only the files readable as that class are validated and nothing is cooked or deleted;
 *                unlike the cook it skips sources whose class or Id cannot be read, so run -validate without -class
 *                to catch everything a -class cook can fail on.
 *
 * Examples:
 *   // Validate all dynamic text assets without cooking
 *   UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -validate
 *
 *   // Cook all dynamic text assets to default location
 *   UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook
 *
 *   // Cook to custom staging directory
 *   UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -output=Saved/Cooked/DynamicTextAssets
 *
 *   // Re-cook only weapon dynamic text assets, keeping every other class's output
 *   UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -class=UWeaponData
 *
 *   // Clean cooked directory without cooking (CI/CD cleanup step)
 *   UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -clean
 *
 *   // Cook without pre-clean (iterative build machine reuse)
 *   UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook -noclean
 *
 * Integration:
 *   - Cook Delegate: For editor packaging, the editor module automatically
 *     subscribes to UE::Cook::FDelegates::CookStarted and invokes cooking.
 *     Manual invocation is not required.
 *
 *   - CI/CD Pipeline: Chain this commandlet before BuildCookRun:
 *       UnrealEditor-Cmd.exe MyProject.uproject -run=SGDynamicTextAssetCook
 *       RunUAT.bat BuildCookRun -project=MyProject.uproject -platform=Win64 ...
 *
 * Return Codes:
 *   0 - Success (all files validated/cooked, or the clean succeeded)
 *   1 - Failure (validation errors, cook failures, a failed or refused clean)
 *
 * @see FSGDynamicTextAssetCookUtils
 * @see FSGDynamicTextAssetCookManifest
 */
UCLASS(ClassGroup = "Start Games")
class SGDYNAMICTEXTASSETSEDITOR_API USGDynamicTextAssetCookCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:

	USGDynamicTextAssetCookCommandlet();

	// UCommandlet overrides
	virtual int32 Main(const FString& Params) override;
	// ~UCommandlet overrides
};
