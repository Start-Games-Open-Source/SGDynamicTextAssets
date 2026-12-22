// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR
#include "UObject/ObjectKey.h"

/**
 * Suppresses repeat plugin validation of one object on the current thread.
 * Keep this scope alive across engine validation and validator callbacks when
 * the object's plugin checks have already run. Other objects validate normally.
 */
class SGDYNAMICTEXTASSETSRUNTIME_API FSGDTAValidationGuard final
{
public:
    explicit FSGDTAValidationGuard(const UObject& Object);
    ~FSGDTAValidationGuard();

    FSGDTAValidationGuard(const FSGDTAValidationGuard&) = delete;
    FSGDTAValidationGuard& operator=(const FSGDTAValidationGuard&) = delete;

    /** True if any enclosing scope already guards this object. */
    bool IsReentrant() const;

private:
    const FSGDTAValidationGuard* Previous = nullptr;
    FObjectKey ObjectKey;
};
#endif
