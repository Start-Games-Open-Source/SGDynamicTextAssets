// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Optional.h"

/**
 * Answers one question for every manifest in a source folder: may this process write it?
 *
 * Only an editor session may. A cook or another commandlet, the editor program started with -game or -server,
 * and a Standalone Game window keep their manifests in memory, so they never change a source folder.
 * Cooked output is not a source folder, so code that writes cooked files does not ask.
 */
class SGDYNAMICTEXTASSETSRUNTIME_API FSGDTAManifestSavePolicy
{
public:

	/** Returns true if this process may write a type, extender or project manifest into a source folder. */
	static bool CanSaveManifests();

#if WITH_DEV_AUTOMATION_TESTS
	/**
	 * Replaces the answer of CanSaveManifests(). For tests only.
	 *
	 * @param InOverride The answer to give. An unset value restores the real answer.
	 */
	static void SetCanSaveManifestsOverride(const TOptional<bool>& InOverride);
#endif
};
