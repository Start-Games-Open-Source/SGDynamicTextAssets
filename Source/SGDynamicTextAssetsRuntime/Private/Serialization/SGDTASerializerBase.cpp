// Copyright Start Games, Inc. All Rights Reserved.

#include "Serialization/SGDTASerializerBase.h"

#include "Core/ISGDynamicTextAssetProvider.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Serialization/AssetBundleExtenders/SGDTAAssetBundleExtender.h"
#include "Settings/SGDTASettings.h"
#include "SGDynamicTextAssetLogs.h"
#include "Statics/SGDynamicTextAssetStatics.h"
#include "Core/SGDynamicTextAsset.h"
#include "Dom/JsonObject.h"
#include "JsonObjectConverter.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/UnrealType.h"

const FString FSGDynamicTextAssetSerializerBase::INSTANCED_OBJECT_CLASS_KEY = TEXT("SG_INST_OBJ_CLASS");
const FString FSGDynamicTextAssetSerializerBase::LEGACY_INSTANCED_OBJECT_CLASS_KEY = TEXT("_ClassName");
const FString FSGDynamicTextAssetSerializerBase::STRUCT_TYPE_KEY = TEXT("SG_STRUCT_TYPE");
const FString FSGDynamicTextAssetSerializerBase::INSTANCED_STRUCT_TYPE_KEY = TEXT("SG_INST_STRUCT_TYPE");

bool FSGDynamicTextAssetSerializerBase::IsInstancedObjectProperty(const FProperty* InProperty)
{
    return InProperty && InProperty->HasAnyPropertyFlags(CPF_InstancedReference);
}

namespace SGDTASerializerPrivate
{

// Inject SG_STRUCT_TYPE or SG_INST_STRUCT_TYPE into a JSON object based on the struct property type.
static void InjectStructMarkerIntoObject(
    const TSharedPtr<FJsonObject>& JsonObject,
    const FStructProperty* StructProp,
    const void* StructValuePtr)
{
    if (!JsonObject.IsValid() || !StructProp)
    {
        return;
    }

    if (StructProp->Struct == FInstancedStruct::StaticStruct())
    {
        const FInstancedStruct* instStruct = static_cast<const FInstancedStruct*>(StructValuePtr);
        if (instStruct && instStruct->IsValid() && instStruct->GetScriptStruct())
        {
            JsonObject->SetStringField(
                FSGDynamicTextAssetSerializerBase::INSTANCED_STRUCT_TYPE_KEY,
                instStruct->GetScriptStruct()->GetFName().ToString());
        }
    }
    else
    {
        JsonObject->SetStringField(
            FSGDynamicTextAssetSerializerBase::STRUCT_TYPE_KEY,
            StructProp->Struct->GetFName().ToString());
    }
}

// Returns the text of a map key in the same two steps as FJsonObjectConverter, so that the entry of the key is found.
static FString GetMapKeyText(FProperty* KeyProp, const void* KeyPtr)
{
    FString keyText;
    const TSharedPtr<FJsonValue> keyValue = FJsonObjectConverter::UPropertyToJsonValue(KeyProp, KeyPtr, 0, 0);
    if (!keyValue.IsValid() || !keyValue->TryGetString(keyText))
    {
        keyText.Reset();
        KeyProp->ExportTextItem_Direct(keyText, KeyPtr, nullptr, nullptr, PPF_None);
    }
    return keyText;
}

// Post-process a serialized JSON value to inject struct type markers based on the property descriptor.
static void InjectStructTypeMarkers(
    const TSharedPtr<FJsonValue>& JsonValue,
    FProperty* Property,
    const void* ValuePtr)
{
    if (!JsonValue.IsValid() || !Property || !ValuePtr)
    {
        return;
    }

    // Single struct property
    if (const FStructProperty* structProp = CastField<FStructProperty>(Property))
    {
        const TSharedPtr<FJsonObject>* objPtr = nullptr;
        if (JsonValue->TryGetObject(objPtr) && objPtr && objPtr->IsValid())
        {
            InjectStructMarkerIntoObject(*objPtr, structProp, ValuePtr);
        }
        return;
    }

    // TArray with struct inner type
    if (const FArrayProperty* arrayProp = CastField<FArrayProperty>(Property))
    {
        const FStructProperty* innerStructProp = CastField<FStructProperty>(arrayProp->Inner);
        if (!innerStructProp)
        {
            return;
        }

        const TArray<TSharedPtr<FJsonValue>>* jsonArray = nullptr;
        if (!JsonValue->TryGetArray(jsonArray) || !jsonArray)
        {
            return;
        }

        FScriptArrayHelper arrayHelper(arrayProp, ValuePtr);
        const int32 count = FMath::Min(jsonArray->Num(), arrayHelper.Num());
        for (int32 i = 0; i < count; ++i)
        {
            const TSharedPtr<FJsonValue>& elementValue = (*jsonArray)[i];
            const TSharedPtr<FJsonObject>* elemObjPtr = nullptr;
            if (elementValue.IsValid() && elementValue->TryGetObject(elemObjPtr) && elemObjPtr && elemObjPtr->IsValid())
            {
                InjectStructMarkerIntoObject(*elemObjPtr, innerStructProp, arrayHelper.GetRawPtr(i));
            }
        }
        return;
    }

    // TMap with struct value type
    if (const FMapProperty* mapProp = CastField<FMapProperty>(Property))
    {
        const FStructProperty* valueStructProp = CastField<FStructProperty>(mapProp->ValueProp);
        if (!valueStructProp)
        {
            return;
        }

        // FJsonObjectConverter serializes TMap as a JSON object with string keys.
        // Each value may be a struct that needs a type marker.
        const TSharedPtr<FJsonObject>* mapObjPtr = nullptr;
        if (!JsonValue->TryGetObject(mapObjPtr) || !mapObjPtr || !mapObjPtr->IsValid())
        {
            return;
        }

        FScriptMapHelper mapHelper(mapProp, ValuePtr);
        for (FScriptMapHelper::FIterator itr = mapHelper.CreateIterator(); itr; ++itr)
        {
            const FString keyString = GetMapKeyText(mapProp->KeyProp, mapHelper.GetKeyPtr(itr.GetInternalIndex()));

            TSharedPtr<FJsonValue> mapEntryValue = (*mapObjPtr)->TryGetField(keyString);
            const TSharedPtr<FJsonObject>* entryObjPtr = nullptr;
            if (mapEntryValue.IsValid() && mapEntryValue->TryGetObject(entryObjPtr) && entryObjPtr && entryObjPtr->IsValid())
            {
                InjectStructMarkerIntoObject(*entryObjPtr, valueStructProp, mapHelper.GetValuePtr(itr.GetInternalIndex()));
            }
        }
        return;
    }

    // TSet with struct element type
    if (const FSetProperty* setProp = CastField<FSetProperty>(Property))
    {
        const FStructProperty* elemStructProp = CastField<FStructProperty>(setProp->ElementProp);
        if (!elemStructProp)
        {
            return;
        }

        const TArray<TSharedPtr<FJsonValue>>* jsonArray = nullptr;
        if (!JsonValue->TryGetArray(jsonArray) || !jsonArray)
        {
            return;
        }

        FScriptSetHelper setHelper(setProp, ValuePtr);
        int32 jsonIndex = 0;
        for (FScriptSetHelper::FIterator itr = setHelper.CreateIterator(); itr && jsonIndex < jsonArray->Num(); ++itr, ++jsonIndex)
        {
            const TSharedPtr<FJsonValue>& elementValue = (*jsonArray)[jsonIndex];
            const TSharedPtr<FJsonObject>* elemObjPtr = nullptr;
            if (elementValue.IsValid() && elementValue->TryGetObject(elemObjPtr) && elemObjPtr && elemObjPtr->IsValid())
            {
                InjectStructMarkerIntoObject(*elemObjPtr, elemStructProp, setHelper.GetElementPtr(itr.GetInternalIndex()));
            }
        }
    }
}

// Strip SG_STRUCT_TYPE / SG_INST_STRUCT_TYPE from a single JSON object.
// Returns a new cleaned FJsonValueObject if stripping was needed, or the original value if not.
static TSharedPtr<FJsonValue> StripStructMarkerFromObject(const TSharedPtr<FJsonValue>& JsonValue)
{
    const TSharedPtr<FJsonObject>* objPtr = nullptr;
    if (!JsonValue.IsValid() || !JsonValue->TryGetObject(objPtr) || !objPtr || !objPtr->IsValid())
    {
        return JsonValue;
    }

    const TSharedPtr<FJsonObject>& obj = *objPtr;
    if (!obj->HasField(FSGDynamicTextAssetSerializerBase::STRUCT_TYPE_KEY) &&
        !obj->HasField(FSGDynamicTextAssetSerializerBase::INSTANCED_STRUCT_TYPE_KEY))
    {
        return JsonValue;
    }

    TSharedPtr<FJsonObject> cleaned = MakeShared<FJsonObject>();
    for (const auto& pair : obj->Values)
    {
        if (pair.Key != FSGDynamicTextAssetSerializerBase::STRUCT_TYPE_KEY &&
            pair.Key != FSGDynamicTextAssetSerializerBase::INSTANCED_STRUCT_TYPE_KEY)
        {
            cleaned->SetField(pair.Key, pair.Value);
        }
    }
    return MakeShared<FJsonValueObject>(cleaned);
}

// Strip struct type markers from a JSON value before passing to FJsonObjectConverter.
static TSharedPtr<FJsonValue> StripStructTypeMarkers(const TSharedPtr<FJsonValue>& JsonValue, FProperty* Property)
{
    if (!JsonValue.IsValid() || !Property)
    {
        return JsonValue;
    }

    // Single struct property
    if (CastField<FStructProperty>(Property))
    {
        return StripStructMarkerFromObject(JsonValue);
    }

    // TArray with struct inner type
    if (const FArrayProperty* arrayProp = CastField<FArrayProperty>(Property))
    {
        if (!CastField<FStructProperty>(arrayProp->Inner))
        {
            return JsonValue;
        }

        const TArray<TSharedPtr<FJsonValue>>* jsonArray = nullptr;
        if (!JsonValue->TryGetArray(jsonArray) || !jsonArray)
        {
            return JsonValue;
        }

        // Check if any element needs stripping before allocating
        bool bNeedsStripping = false;
        for (const auto& elem : *jsonArray)
        {
            const TSharedPtr<FJsonObject>* elemObjPtr = nullptr;
            if (elem.IsValid() && elem->TryGetObject(elemObjPtr) && elemObjPtr && elemObjPtr->IsValid())
            {
                if ((*elemObjPtr)->HasField(FSGDynamicTextAssetSerializerBase::STRUCT_TYPE_KEY) ||
                    (*elemObjPtr)->HasField(FSGDynamicTextAssetSerializerBase::INSTANCED_STRUCT_TYPE_KEY))
                {
                    bNeedsStripping = true;
                    break;
                }
            }
        }

        if (!bNeedsStripping)
        {
            return JsonValue;
        }

        TArray<TSharedPtr<FJsonValue>> cleanedArray;
        cleanedArray.Reserve(jsonArray->Num());
        for (const auto& elem : *jsonArray)
        {
            cleanedArray.Add(StripStructMarkerFromObject(elem));
        }
        return MakeShared<FJsonValueArray>(cleanedArray);
    }

    // TMap with struct value type
    if (const FMapProperty* mapProp = CastField<FMapProperty>(Property))
    {
        if (!CastField<FStructProperty>(mapProp->ValueProp))
        {
            return JsonValue;
        }

        const TSharedPtr<FJsonObject>* mapObjPtr = nullptr;
        if (!JsonValue->TryGetObject(mapObjPtr) || !mapObjPtr || !mapObjPtr->IsValid())
        {
            return JsonValue;
        }

        bool bNeedsStripping = false;
        for (const auto& pair : (*mapObjPtr)->Values)
        {
            const TSharedPtr<FJsonObject>* entryObjPtr = nullptr;
            if (pair.Value.IsValid() && pair.Value->TryGetObject(entryObjPtr) && entryObjPtr && entryObjPtr->IsValid())
            {
                if ((*entryObjPtr)->HasField(FSGDynamicTextAssetSerializerBase::STRUCT_TYPE_KEY) ||
                    (*entryObjPtr)->HasField(FSGDynamicTextAssetSerializerBase::INSTANCED_STRUCT_TYPE_KEY))
                {
                    bNeedsStripping = true;
                    break;
                }
            }
        }

        if (!bNeedsStripping)
        {
            return JsonValue;
        }

        TSharedPtr<FJsonObject> cleanedMap = MakeShared<FJsonObject>();
        for (const auto& pair : (*mapObjPtr)->Values)
        {
            cleanedMap->SetField(pair.Key, StripStructMarkerFromObject(pair.Value));
        }
        return MakeShared<FJsonValueObject>(cleanedMap);
    }

    // TSet with struct element type
    if (const FSetProperty* setProp = CastField<FSetProperty>(Property))
    {
        if (!CastField<FStructProperty>(setProp->ElementProp))
        {
            return JsonValue;
        }

        const TArray<TSharedPtr<FJsonValue>>* jsonArray = nullptr;
        if (!JsonValue->TryGetArray(jsonArray) || !jsonArray)
        {
            return JsonValue;
        }

        bool bNeedsStripping = false;
        for (const auto& elem : *jsonArray)
        {
            const TSharedPtr<FJsonObject>* elemObjPtr = nullptr;
            if (elem.IsValid() && elem->TryGetObject(elemObjPtr) && elemObjPtr && elemObjPtr->IsValid())
            {
                if ((*elemObjPtr)->HasField(FSGDynamicTextAssetSerializerBase::STRUCT_TYPE_KEY) ||
                    (*elemObjPtr)->HasField(FSGDynamicTextAssetSerializerBase::INSTANCED_STRUCT_TYPE_KEY))
                {
                    bNeedsStripping = true;
                    break;
                }
            }
        }

        if (!bNeedsStripping)
        {
            return JsonValue;
        }

        TArray<TSharedPtr<FJsonValue>> cleanedArray;
        cleanedArray.Reserve(jsonArray->Num());
        for (const auto& elem : *jsonArray)
        {
            cleanedArray.Add(StripStructMarkerFromObject(elem));
        }
        return MakeShared<FJsonValueArray>(cleanedArray);
    }

    return JsonValue;
}

/**
 * Stops the engine from creating an object without an owner, which would crash.
 * Returns true if the value is a JSON object for an object property. The value is then skipped, with an Error in the log.
 */
static bool RejectObjectValue(const TSharedPtr<FJsonValue>& JsonValue, const FProperty* Property)
{
    if (!CastField<FObjectProperty>(Property))
    {
        return false;
    }

    if (!JsonValue.IsValid())
    {
        return false;
    }

    if (JsonValue->Type != EJson::Object)
    {
        return false;
    }

    UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
        TEXT("DeserializeValueToProperty: Property '%s' has a JSON object as its value, so the value is skipped. Instanced objects need DeserializeValueToOwnedProperty."),
        *Property->GetName());
    return true;
}

} // namespace SGDTASerializerPrivate

TSharedPtr<FJsonValue> FSGDynamicTextAssetSerializerBase::SerializePropertyToValue(
    FProperty* Property,
    const void* ValuePtr) const
{
    // The engine writes instanced objects in its own form, or only their path. Write the documented form instead.
    const FJsonObjectConverter::CustomExportCallback exportInstancedObject = FJsonObjectConverter::CustomExportCallback::CreateLambda(
        [this](FProperty* InProperty, const void* InValuePtr) -> TSharedPtr<FJsonValue>
        {
            if (!IsInstancedObjectProperty(InProperty))
            {
                return nullptr;
            }

            const FObjectProperty* objectProp = CastField<FObjectProperty>(InProperty);
            if (!objectProp)
            {
                return nullptr;
            }

            // The engine writes an empty entry as the text None, which keeps its place in the container
            const UObject* subObject = objectProp->GetObjectPropertyValue(InValuePtr);
            if (!subObject)
            {
                return nullptr;
            }

            return SerializeInstancedObjectToValue(objectProp, subObject);
        });

    TSharedPtr<FJsonValue> result = FJsonObjectConverter::UPropertyToJsonValue(Property, ValuePtr, 0, 0, &exportInstancedObject);

    SGDTASerializerPrivate::InjectStructTypeMarkers(result, Property, ValuePtr);

    return result;
}

bool FSGDynamicTextAssetSerializerBase::DeserializeValueToProperty(
    const TSharedPtr<FJsonValue>& Value,
    FProperty* Property,
    void* ValuePtr) const
{
    TSharedPtr<FJsonValue> cleanedValue = SGDTASerializerPrivate::StripStructTypeMarkers(Value, Property);
    const FJsonObjectConverter::CustomImportCallback rejectObjectValues = FJsonObjectConverter::CustomImportCallback::CreateLambda(
        [](const TSharedPtr<FJsonValue>& InValue, FProperty* InProperty, void* /*InValuePtr*/) -> bool
        {
            return SGDTASerializerPrivate::RejectObjectValue(InValue, InProperty);
        });
    return FJsonObjectConverter::JsonValueToUProperty(cleanedValue, Property, ValuePtr, 0, 0, false, nullptr, &rejectObjectValues);
}

bool FSGDynamicTextAssetSerializerBase::DeserializeValueToOwnedProperty(
    const TSharedPtr<FJsonValue>& Value,
    FProperty* Property,
    void* ValuePtr,
    UObject* Owner) const
{
    if (!Property->ContainsInstancedObjectProperty())
    {
        return DeserializeValueToProperty(Value, Property, ValuePtr);
    }

    const FJsonObjectConverter::CustomImportCallback importInstancedObject = FJsonObjectConverter::CustomImportCallback::CreateLambda(
        [this, Owner](const TSharedPtr<FJsonValue>& InValue, FProperty* InProperty, void* InValuePtr) -> bool
        {
            if (!IsInstancedObjectProperty(InProperty))
            {
                return SGDTASerializerPrivate::RejectObjectValue(InValue, InProperty);
            }

            // Delegates and interfaces can have the instanced flag too
            const FObjectProperty* objectProp = CastField<FObjectProperty>(InProperty);
            if (!objectProp)
            {
                return false;
            }

            // True also for an unreadable object. With false, the engine would create the object itself and crash.
            if (!DeserializeValueToInstancedObject(InValue, objectProp, InValuePtr, Owner))
            {
                objectProp->SetObjectPropertyValue(InValuePtr, nullptr);
            }
            return true;
        });

    const TSharedPtr<FJsonValue> cleanedValue = SGDTASerializerPrivate::StripStructTypeMarkers(Value, Property);
    return FJsonObjectConverter::JsonValueToUProperty(cleanedValue, Property, ValuePtr, 0, 0, false, nullptr, &importInstancedObject);
}

bool FSGDynamicTextAssetSerializerBase::ShouldSerializeProperty(const FProperty* Property) const
{
    // Exclude base metadata fields handled separately as wrapper level fields, not in data block.
    // USGDynamicTextAsset::GetFileInformationPropertyNames() uses GET_MEMBER_NAME_CHECKED internally so renaming
    // those properties becomes a compile error rather than a silent runtime mismatch.
    static const TSet<FName> metadataPropertyNames = USGDynamicTextAsset::GetFileInformationPropertyNames();

    if (metadataPropertyNames.Contains(Property->GetFName()))
    {
        return false;
    }

    // Exclude deprecated and transient properties from both serialization and deserialization.
    // If an existing file contains a value for a deprecated property, it is silently ignored.
    // Transient will be cleared because thats intentional so we dont need to serialize it out
    if (Property->HasAnyPropertyFlags(CPF_Deprecated|CPF_Transient))
    {
        return false;
    }

    return true;
}

TSharedPtr<FJsonValue> FSGDynamicTextAssetSerializerBase::SerializeInstancedObjectToValue(
    const FObjectProperty* Property,
    const UObject* SubObject) const
{
    if (!SubObject)
    {
        return MakeShared<FJsonValueNull>();
    }

    TSharedRef<FJsonObject> jsonObject = MakeShared<FJsonObject>();

    // Store the full class path so deserialization can reconstruct the correct type.
    // GetPathName returns "/Script/Module.ClassName" for C++ classes and
    // "/Game/Path/BP_Name.BP_Name_C" for Blueprint classes.
    jsonObject->SetStringField(INSTANCED_OBJECT_CLASS_KEY, SubObject->GetClass()->GetPathName());

    // Serialize each UPROPERTY on the sub-object
    for (TFieldIterator<FProperty> propIt(SubObject->GetClass()); propIt; ++propIt)
    {
        FProperty* subProperty = *propIt;

        if (!ShouldSerializeProperty(subProperty))
        {
            continue;
        }

        const void* valuePtr = subProperty->ContainerPtrToValuePtr<void>(SubObject);

        // Recurse for nested instanced objects
        if (IsInstancedObjectProperty(subProperty))
        {
            if (const FObjectProperty* nestedObjProp = CastField<FObjectProperty>(subProperty))
            {
                const UObject* nestedObject = nestedObjProp->GetObjectPropertyValue(valuePtr);
                TSharedPtr<FJsonValue> nestedValue = SerializeInstancedObjectToValue(nestedObjProp, nestedObject);
                if (nestedValue.IsValid())
                {
                    jsonObject->SetField(subProperty->GetName(), nestedValue);
                }
                continue;
            }
        }

        TSharedPtr<FJsonValue> jsonValue = SerializePropertyToValue(subProperty, valuePtr);
        if (jsonValue.IsValid())
        {
            jsonObject->SetField(subProperty->GetName(), jsonValue);
        }
    }

    return MakeShared<FJsonValueObject>(jsonObject);
}

bool FSGDynamicTextAssetSerializerBase::DeserializeValueToInstancedObject(
    const TSharedPtr<FJsonValue>& Value,
    const FObjectProperty* Property,
    void* PropertyValuePtr,
    UObject* Outer) const
{
    if (!Property || !PropertyValuePtr || !Outer)
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
            TEXT("DeserializeValueToInstancedObject: Invalid parameters"));
        return false;
    }

    // Null JSON value means nullptr sub-object
    if (!Value.IsValid() || Value->IsNull())
    {
        Property->SetObjectPropertyValue(PropertyValuePtr, nullptr);
        return true;
    }

    // Text is None for an empty entry, or the path of an object that an older version did not save
    if (Value->Type == EJson::String)
    {
        Property->SetObjectPropertyValue(PropertyValuePtr, nullptr);

        const FString textValue = Value->AsString();
        if (textValue.IsEmpty())
        {
            return true;
        }
        if (textValue.Equals(TEXT("None"), ESearchCase::IgnoreCase))
        {
            return true;
        }

        UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
            TEXT("DeserializeValueToInstancedObject: Property '%s' has only the path '%s' of an instanced object, not its values. The object cannot be loaded."),
            *Property->GetName(), *textValue);
        return false;
    }

    // Must be a JSON object
    const TSharedPtr<FJsonObject>* jsonObjectPtr = nullptr;
    if (!Value->TryGetObject(jsonObjectPtr) || !jsonObjectPtr || !jsonObjectPtr->IsValid())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
            TEXT("DeserializeValueToInstancedObject: Expected JSON object for instanced property '%s'"),
            *Property->GetName());
        return false;
    }

    const TSharedPtr<FJsonObject>& jsonObject = *jsonObjectPtr;

    // Read the class name from the reserved key. Older versions wrote another key.
    FString className;
    if (!jsonObject->TryGetStringField(INSTANCED_OBJECT_CLASS_KEY, className))
    {
        jsonObject->TryGetStringField(LEGACY_INSTANCED_OBJECT_CLASS_KEY, className);
    }

    if (className.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
            TEXT("DeserializeValueToInstancedObject: Missing '%s' field in instanced object JSON for property '%s'"),
            *INSTANCED_OBJECT_CLASS_KEY, *Property->GetName());
        return false;
    }

    // Resolve class from stored path
    UClass* resolvedClass = ResolveInstancedObjectClass(className);
    if (!resolvedClass)
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
            TEXT("DeserializeValueToInstancedObject: Could not find class '%s' for instanced property '%s'"),
            *className, *Property->GetName());
        return false;
    }

    // Verify it is a subclass of the property's expected type
    if (!resolvedClass->IsChildOf(Property->PropertyClass))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
            TEXT("DeserializeValueToInstancedObject: Class '%s' is not a subclass of '%s' for instanced property '%s'"),
            *className, *Property->PropertyClass->GetName(), *Property->GetName());
        return false;
    }

    // Create the sub-object
    UObject* newSubObject = NewObject<UObject>(Outer, resolvedClass);
    if (!newSubObject)
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
            TEXT("DeserializeValueToInstancedObject: Failed to create sub-object of class '%s' for property '%s'"),
            *className, *Property->GetName());
        return false;
    }

    // Deserialize each property on the sub-object
    for (TFieldIterator<FProperty> propIt(resolvedClass); propIt; ++propIt)
    {
        FProperty* subProperty = *propIt;

        if (!ShouldSerializeProperty(subProperty))
        {
            continue;
        }

        if (!jsonObject->HasField(subProperty->GetName()))
        {
            continue;
        }

        void* valuePtr = subProperty->ContainerPtrToValuePtr<void>(newSubObject);
        TSharedPtr<FJsonValue> fieldValue = jsonObject->TryGetField(subProperty->GetName());

        if (!fieldValue.IsValid())
        {
            continue;
        }

        // Recurse for nested instanced objects
        if (IsInstancedObjectProperty(subProperty))
        {
            const FObjectProperty* nestedObjProp = CastField<FObjectProperty>(subProperty);
            if (nestedObjProp)
            {
                if (!DeserializeValueToInstancedObject(fieldValue, nestedObjProp, valuePtr, newSubObject))
                {
                    UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
                        TEXT("DeserializeValueToInstancedObject: Failed to deserialize nested instanced property '%s' on class '%s'"),
                        *subProperty->GetName(), *className);
                }
                continue;
            }
        }

        if (!DeserializeValueToOwnedProperty(fieldValue, subProperty, valuePtr, newSubObject))
        {
            UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
                TEXT("DeserializeValueToInstancedObject: Failed to deserialize property '%s' on instanced class '%s'"),
                *subProperty->GetName(), *className);
        }
    }

    // Set the property to point to the new sub-object
    Property->SetObjectPropertyValue(PropertyValuePtr, newSubObject);

    return true;
}

UClass* FSGDynamicTextAssetSerializerBase::ResolveInstancedObjectClass(const FString& ClassIdentifier)
{
    if (ClassIdentifier.IsEmpty())
    {
        return nullptr;
    }

    if (UClass* resolvedClass = LoadObject<UClass>(nullptr, *ClassIdentifier))
    {
        return resolvedClass;
    }

    UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
        TEXT("ResolveInstancedObjectClass: LoadObject failed for '%s'"),
        *ClassIdentifier);
    return nullptr;
}

namespace SGDynamicTextAssetSerializerBasePrivate
{

static void CollectFromValue(const FProperty* Property, const void* ValuePtr, TSet<TObjectPtr<UClass>>& OutClasses);

/** Collects the classes of the instanced objects in all properties of an object or a struct. */
static void CollectFromStruct(const UStruct* Struct, const void* ContainerPtr, TSet<TObjectPtr<UClass>>& OutClasses)
{
    for (TFieldIterator<FProperty> itr(Struct); itr; ++itr)
    {
        CollectFromValue(*itr, itr->ContainerPtrToValuePtr<void>(ContainerPtr), OutClasses);
    }
}

/** Collects the classes of the instanced objects in one value: an object, a container or a struct. Map keys are ignored. */
static void CollectFromValue(const FProperty* Property, const void* ValuePtr, TSet<TObjectPtr<UClass>>& OutClasses)
{
    if (!Property->ContainsInstancedObjectProperty())
    {
        return;
    }

    if (const FObjectProperty* objectProp = CastField<FObjectProperty>(Property))
    {
        if (const UObject* subObject = objectProp->GetObjectPropertyValue(ValuePtr))
        {
            OutClasses.Add(subObject->GetClass());
            CollectFromStruct(subObject->GetClass(), subObject, OutClasses);
        }
        return;
    }

    if (const FArrayProperty* arrayProp = CastField<FArrayProperty>(Property))
    {
        FScriptArrayHelper arrayHelper(arrayProp, ValuePtr);
        for (int32 index = 0; index < arrayHelper.Num(); ++index)
        {
            CollectFromValue(arrayProp->Inner, arrayHelper.GetRawPtr(index), OutClasses);
        }
        return;
    }

    if (const FSetProperty* setProp = CastField<FSetProperty>(Property))
    {
        FScriptSetHelper setHelper(setProp, ValuePtr);
        for (FScriptSetHelper::FIterator itr = setHelper.CreateIterator(); itr; ++itr)
        {
            CollectFromValue(setProp->ElementProp, setHelper.GetElementPtr(itr.GetInternalIndex()), OutClasses);
        }
        return;
    }

    if (const FMapProperty* mapProp = CastField<FMapProperty>(Property))
    {
        FScriptMapHelper mapHelper(mapProp, ValuePtr);
        for (FScriptMapHelper::FIterator itr = mapHelper.CreateIterator(); itr; ++itr)
        {
            CollectFromValue(mapProp->ValueProp, mapHelper.GetValuePtr(itr.GetInternalIndex()), OutClasses);
        }
        return;
    }

    if (const FStructProperty* structProp = CastField<FStructProperty>(Property))
    {
        CollectFromStruct(structProp->Struct, ValuePtr, OutClasses);
    }
}

} // namespace SGDynamicTextAssetSerializerBasePrivate

void FSGDynamicTextAssetSerializerBase::CollectInstancedObjectClasses(
    const UObject* Object,
    TSet<TObjectPtr<UClass>>& OutClasses)
{
    if (!Object)
    {
        return;
    }

    SGDynamicTextAssetSerializerBasePrivate::CollectFromStruct(Object->GetClass(), Object, OutClasses);
}

namespace SGDTASerializerBasePrivate
{

/** Resolves the asset bundle extender for a provider. Returns nullptr if not available. */
static USGDTAAssetBundleExtender* ResolveExtender(
    const TScriptInterface<ISGDynamicTextAssetProvider>& Provider,
    const FSGDTASerializerFormat& Format)
{
    const FSGDTAClassId extenderClassId =
        USGDynamicTextAssetStatics::ResolveAssetBundleExtender(Provider, Format);
    if (!extenderClassId.IsValid())
    {
        return nullptr;
    }

    USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
    if (!registry)
    {
        return nullptr;
    }

    return registry->GetOrCreateAssetBundleExtender(extenderClassId);
}

/** Builds a TScriptInterface from a raw ISGDynamicTextAssetProvider pointer. */
static TScriptInterface<ISGDynamicTextAssetProvider> MakeProviderInterface(
    const ISGDynamicTextAssetProvider* Provider)
{
    const UObject* providerObject = Cast<UObject>(const_cast<ISGDynamicTextAssetProvider*>(Provider));
    TScriptInterface<ISGDynamicTextAssetProvider> providerInterface;
    if (providerObject)
    {
        providerInterface.SetObject(const_cast<UObject*>(providerObject));
        providerInterface.SetInterface(const_cast<ISGDynamicTextAssetProvider*>(Provider));
    }
    return providerInterface;
}

} // namespace SGDTASerializerBasePrivate

void FSGDynamicTextAssetSerializerBase::PreSerializeAssetBundles(
    const ISGDynamicTextAssetProvider* Provider,
    FString& InOutContent) const
{
    if (!Provider)
    {
        return;
    }

    TScriptInterface<ISGDynamicTextAssetProvider> providerInterface =
        SGDTASerializerBasePrivate::MakeProviderInterface(Provider);

    USGDTAAssetBundleExtender* extender =
        SGDTASerializerBasePrivate::ResolveExtender(providerInterface, GetSerializerFormat());
    if (!extender)
    {
        return;
    }

    extender->NotifyPreSerialize(InOutContent, GetSerializerFormat());
}

void FSGDynamicTextAssetSerializerBase::PostSerializeAssetBundles(
    const ISGDynamicTextAssetProvider* Provider,
    FString& InOutContent) const
{
    if (!Provider)
    {
        return;
    }

    const UObject* providerObject = Cast<UObject>(const_cast<ISGDynamicTextAssetProvider*>(Provider));
    if (!providerObject)
    {
        return;
    }

    TScriptInterface<ISGDynamicTextAssetProvider> providerInterface =
        SGDTASerializerBasePrivate::MakeProviderInterface(Provider);

    USGDTAAssetBundleExtender* extender =
        SGDTASerializerBasePrivate::ResolveExtender(providerInterface, GetSerializerFormat());
    if (!extender)
    {
        return;
    }

    FSGDynamicTextAssetBundleData bundleData;
    extender->NotifyExtractBundles(providerObject, bundleData);
    extender->NotifyPostSerialize(bundleData, InOutContent, GetSerializerFormat());
}

bool FSGDynamicTextAssetSerializerBase::PreDeserializeAssetBundles(
    FString& InOutContent,
    FSGDynamicTextAssetBundleData& OutBundleData,
    const TScriptInterface<ISGDynamicTextAssetProvider>& Provider) const
{
    USGDTAAssetBundleExtender* extender =
        SGDTASerializerBasePrivate::ResolveExtender(Provider, GetSerializerFormat());
    if (!extender)
    {
        // No extender resolved is not a fatal error (file may have no bundles configured)
        return true;
    }

    extender->NotifyPreDeserialize(InOutContent, OutBundleData, GetSerializerFormat());
    return true;
}

bool FSGDynamicTextAssetSerializerBase::PostDeserializeAssetBundles(
    const FString& Content,
    FSGDynamicTextAssetBundleData& InOutBundleData,
    const TScriptInterface<ISGDynamicTextAssetProvider>& Provider) const
{
    USGDTAAssetBundleExtender* extender =
        SGDTASerializerBasePrivate::ResolveExtender(Provider, GetSerializerFormat());
    if (!extender)
    {
        return true;
    }

    extender->NotifyPostDeserialize(Content, InOutBundleData, GetSerializerFormat());
    return true;
}
