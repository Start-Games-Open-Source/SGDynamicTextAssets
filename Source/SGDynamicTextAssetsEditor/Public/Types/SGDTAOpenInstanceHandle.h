// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class FSGDTAOpenInstance;
class FSGDTAOpenInstanceRegistry;

/**
 * One acquisition of a shared instance. Copy the TSharedPtr to share this acquisition, not to add a
 * holder. Each Acquire or Adopt creates a different handle. Release it explicitly before dropping the
 * last pointer; destroying the pointer alone does not release the holder. Game thread only.
 *
 * Example: two windows acquire independently and share the same edited UObject:
 * auto windowA = registry.Acquire(path, reason);
 * auto windowB = registry.Acquire(path, reason);
 *
 * Example: copies share one release, so a duplicate close callback cannot release windowB:
 * auto closeCallbackCopy = windowA;
 * registry.Release(windowA);
 * registry.Release(closeCallbackCopy); // No effect; windowB still holds the instance.
 *
 * Example: an old close callback cannot release a new entry at the same path:
 * registry.NotifyDeleted(path);
 * auto reopened = registry.Adopt(path, replacementObject, formatVersion);
 * registry.Release(windowB); // No effect on reopened. Reset and shutdown also invalidate old holds.
 *
 * A handle follows its instance through a rename. Passing it to another registry does nothing and
 * does not consume its release in the owning registry.
 */
class SGDYNAMICTEXTASSETSEDITOR_API FSGDTAOpenInstanceHandle
{
public:
    /** Share the TSharedPtr instead of copying the release state into a second handle. */
    FSGDTAOpenInstanceHandle(const FSGDTAOpenInstanceHandle&) = delete;
    FSGDTAOpenInstanceHandle& operator=(const FSGDTAOpenInstanceHandle&) = delete;
    FSGDTAOpenInstanceHandle(FSGDTAOpenInstanceHandle&&) = delete;
    FSGDTAOpenInstanceHandle& operator=(FSGDTAOpenInstanceHandle&&) = delete;

    /**
     * Returns the entry for inspection or dirty marking, without adding another holder.
     * The entry reports no object after deletion or Reset, even if this handle survives.
     * Releasing this handle does not stop the entry from being inspected: GetInstance() keeps
     * returning the entry after Release. A closed window must therefore drop or ignore its handle
     * and never keep marking the entry dirty, because it no longer holds the instance.
     */
    TSharedPtr<FSGDTAOpenInstance> GetInstance() const { return Instance; }

private:
    friend class FSGDTAOpenInstanceRegistry;

    /** Only the registry can create a handle that owns a holder. */
    explicit FSGDTAOpenInstanceHandle(const TSharedRef<FSGDTAOpenInstance>& InInstance)
        : Instance(InInstance)
    {
    }

    /** Entry identity, not just its path, prevents stale releases from reaching a replacement entry. */
    TSharedPtr<FSGDTAOpenInstance> Instance = nullptr;

    /** Shared by every alias of this handle; set before any release callback can run. */
    uint8 bReleased : 1 = false;
};
