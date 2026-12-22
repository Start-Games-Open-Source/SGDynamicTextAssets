// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/SGDynamicTextAssetVersion.h"
#include "UObject/StrongObjectPtr.h"

class UObject;

/** Why loading a dynamic text asset file did not produce a usable object. */
enum class ESGDTAInstanceLoadFailure : uint8
{
    /** The load succeeded. */
    None,

    /** No file path was given. */
    EmptyPath,

    /** The file could not be read. */
    UnreadableFile,

    /** The file has no readable file information block. */
    InvalidFileInfo,

    /** The class named by the file cannot be found, or does not implement the provider interface. */
    UnresolvedClass,

    /** The class named by the file is abstract and cannot be instantiated. */
    AbstractClass,

    /** No serializer handles the file's extension. */
    NoSerializer,

    /** The created object cannot be reached through the native provider interface. */
    NotAProvider,

    /** The serializer rejected the file contents. */
    DeserializeFailed
};

/** Everything a load learned about one file. */
struct SGDYNAMICTEXTASSETSEDITOR_API FSGDTAInstanceLoadResult
{
    /** @return True when the file was loaded into Object. */
    bool Succeeded() const { return Failure == ESGDTAInstanceLoadFailure::None; }

    /**
     * The successfully loaded object, or the reusable object when its class matched. Null on failure;
     * a partially deserialized scratch object must never replace a caller's live object.
     */
    TStrongObjectPtr<UObject> Object = nullptr;

    /** Why the load failed, in words a user can read. Empty on success. */
    FText Reason;

    /** The class name the file asked for. Set once the file information was read. */
    FString ClassName;

    /** The file format version of the file. Only meaningful when bReadFileInfo is set. */
    FSGDynamicTextAssetVersion FileFormatVersion;

    /** None on success. */
    ESGDTAInstanceLoadFailure Failure = ESGDTAInstanceLoadFailure::None;

    /** True once the file information was read, even when a later step failed. */
    uint8 bReadFileInfo : 1 = false;
};

/**
 * The one place that turns a dynamic text asset file into an in-memory object, for every editor window
 * that edits a file. Free of UI: failures come back as data and the caller decides what to show.
 * Game thread only.
 */
class SGDYNAMICTEXTASSETSEDITOR_API FSGDTAInstanceLoader
{
public:
    /**
     * Reads a file and deserializes it into a transient, transactional object. Resolves the class from the
     * file's class name, refuses abstract classes, picks the serializer from the file extension (so JSON,
     * XML and YAML all work) and fills the user facing id from the file when the object has none.
     *
     * Same-class reloads start from a private copy, so fields missing from the file keep their current
     * values. Only a successful deserialize is copied back, including owned instanced objects. Failure
     * leaves the live object's properties and identity untouched; no second deserialize is used.
     *
     * Limits of a same-class reload into ReusableObject:
     * - Reflection copying keeps only reflected properties. Non-reflected members and caches built after
     *   load are not carried over.
     * - A reference to an owned subobject that is not marked Instanced is nulled.
     * - Instanced children get new identities on every reload. Only the root pointer is stable.
     * - No undo transaction is recorded.
     * Callers that show the object must refresh their details views afterward.
     *
     * @param FilePath Absolute path of the file to load
     * @param ReusableObject Keeps its pointer on same-class success and is untouched on failure.
     *                       A different class, or null, returns a new object only on success.
     * @return The object, the file's format version and, on failure, the reason
     */
    static FSGDTAInstanceLoadResult Load(const FString& FilePath, UObject* ReusableObject);

    /**
     * Checks that an in-memory object is still the asset the file at a path holds. Guards against serving
     * or saving an object for a path where the file was deleted and recreated as a different asset.
     *
     * @param FilePath Absolute path of the file
     * @param Asset The in-memory object to compare
     * @return True when the file does not exist, carries no valid id, or carries the object's id
     */
    static bool DoesObjectMatchDiskIdentity(const FString& FilePath, UObject* Asset);
};
