// Copyright Start Games, Inc. All Rights Reserved.

#include "Management/SGDTAManifestSavePolicy.h"

#include "CoreGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace SGDTAManifestSavePolicyInternal
{
	/** The answer a test has set, or unset for the real answer. */
	static TOptional<bool> CanSaveManifestsOverride;
}
#endif

bool FSGDTAManifestSavePolicy::CanSaveManifests()
{
#if WITH_DEV_AUTOMATION_TESTS
	if (SGDTAManifestSavePolicyInternal::CanSaveManifestsOverride.IsSet())
	{
		return SGDTAManifestSavePolicyInternal::CanSaveManifestsOverride.GetValue();
	}
#endif

	return GIsEditor && !IsRunningCommandlet();
}

#if WITH_DEV_AUTOMATION_TESTS
void FSGDTAManifestSavePolicy::SetCanSaveManifestsOverride(const TOptional<bool>& InOverride)
{
	SGDTAManifestSavePolicyInternal::CanSaveManifestsOverride = InOverride;
}
#endif
