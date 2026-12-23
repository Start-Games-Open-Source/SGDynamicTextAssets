// Copyright Start Games, Inc. All Rights Reserved.

#include "Core/SGDTAValidationGuard.h"

#if WITH_EDITOR
namespace
{
    thread_local const FSGDTAValidationGuard* GActiveSGDTAValidationGuard = nullptr;
}

FSGDTAValidationGuard::FSGDTAValidationGuard(const UObject& Object)
    : Previous(GActiveSGDTAValidationGuard)
    , ObjectKey(&Object)
{
    GActiveSGDTAValidationGuard = this;
}

FSGDTAValidationGuard::~FSGDTAValidationGuard()
{
    check(GActiveSGDTAValidationGuard == this);
    GActiveSGDTAValidationGuard = Previous;
}

bool FSGDTAValidationGuard::IsReentrant() const
{
    for (const FSGDTAValidationGuard* itr = Previous; itr; itr = itr->Previous)
    {
        if (itr->ObjectKey == ObjectKey)
        {
            return true;
        }
    }

    return false;
}
#endif
