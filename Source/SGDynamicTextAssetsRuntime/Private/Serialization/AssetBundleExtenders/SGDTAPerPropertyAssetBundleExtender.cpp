// Copyright Start Games, Inc. All Rights Reserved.

#include "Serialization/AssetBundleExtenders/SGDTAPerPropertyAssetBundleExtender.h"

#include "Dom/JsonObject.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/SGDTASerializer.h"
#include "Serialization/SGDTASerializerBase.h"
#include "Serialization/SGDTAXmlText.h"
#include "Serialization/SGDTAYamlText.h"
#include "SGDynamicTextAssetLogs.h"
#include "Statics/SGDTAConstants.h"
#include "XmlFile.h"

THIRD_PARTY_INCLUDES_START
#include <fkYAML/node.hpp>
THIRD_PARTY_INCLUDES_END

namespace SGDTAPerPropertyExtenderKeys
{
	static const FString KEY_VALUE = TEXT("value");
	static const FString KEY_ASSET_BUNDLES = TEXT("assetBundles");
	static const FString KEY_ITEM = TEXT("Item");
}

namespace SGDTAPerPropertyExtenderInternals
{
	FString XmlIndent(int32 Depth)
	{
		return FString::ChrN(Depth * 4, TEXT(' '));
	}

	FString XmlEscape(const FString& Value)
	{
		return SGDTAXmlText::Escape(Value);
	}

	/** Decodes the text of an XML element. The XML parser of the engine leaves it as it is in the file. */
	FString XmlUnescape(const FString& Value)
	{
		return SGDTAXmlText::Unescape(Value);
	}

	std::string ToStdString(const FString& InString)
	{
		const auto utf8 = StringCast<UTF8CHAR>(*InString);
		return std::string(reinterpret_cast<const char*>(utf8.Get()), utf8.Length());
	}

	FString ToFString(const std::string& InString)
	{
		return FString(UTF8_TO_TCHAR(InString.c_str()));
	}

	/**
	 * Adds every asset path of one wrapped property to every bundle of that property.
	 * Leaves out empty paths and native classes, like the bundle extraction from an object does.
	 * A bundle that gets no path is not created.
	 *
	 * @param AssetPaths The texts of all soft references in the wrapped value
	 * @param BundleNames The bundles of the property
	 * @param PropertyName The name that the new entries get
	 * @param OutBundleData The bundle data to populate
	 */
	void AddPathsToBundles(const TArray<FString>& AssetPaths, const TArray<FName>& BundleNames,
		const FName& PropertyName, FSGDynamicTextAssetBundleData& OutBundleData)
	{
		TArray<FSoftObjectPath> validPaths;
		for (const FString& assetPath : AssetPaths)
		{
			// The path itself knows that "None" is an empty reference
			FSoftObjectPath softPath(assetPath);
			if (!softPath.IsNull() && !softPath.GetLongPackageName().StartsWith(TEXT("/Script/")))
			{
				validPaths.Add(MoveTemp(softPath));
			}
		}

		if (validPaths.IsEmpty())
		{
			return;
		}

		for (const FName& bundleName : BundleNames)
		{
			FSGDynamicTextAssetBundle* targetBundle =
				USGDTAPerPropertyAssetBundleExtender::FindOrCreateBundle(OutBundleData, bundleName);
			for (const FSoftObjectPath& validPath : validPaths)
			{
				targetBundle->Entries.Emplace(validPath, PropertyName);
			}
		}
	}

	/**
	 * Finds the class name of the DTA from the text of "type" in the file information.
	 * The bundle entries of its properties have the same name.
	 *
	 * @param TypeText A TypeId, or a class name when the class had no TypeId during the save
	 * @return The name of the class, or the text itself when no class has this TypeId
	 */
	FString ResolveRootClassName(const FString& TypeText)
	{
		const FSGDynamicTextAssetTypeId typeId = FSGDynamicTextAssetTypeId::FromString(TypeText);
		if (!typeId.IsValid())
		{
			return TypeText;
		}

		const USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();
		const UClass* rootClass = registry ? registry->ResolveClassForTypeId(typeId) : nullptr;
		return rootClass ? rootClass->GetFName().ToString() : TypeText;
	}

	/**
	 * Finds the class whose bundled properties match the most names in the data section.
	 * Only for texts without a type, because a nested struct can have the same property names.
	 */
	FString FindBestMatchingClassName(const TSet<FString>& DataNames,
		const USGDTAPerPropertyAssetBundleExtender::FClassPropertyBundlesMap& ClassPropertyBundles)
	{
		FString bestClassName;
		int32 bestMatchCount = -1;

		for (const TPair<FString, TMap<FString, TArray<FString>>>& classPair : ClassPropertyBundles)
		{
			int32 matchCount = 0;
			for (const TPair<FString, TArray<FString>>& propPair : classPair.Value)
			{
				if (DataNames.Contains(propPair.Key))
				{
					++matchCount;
				}
			}

			if (matchCount > bestMatchCount)
			{
				bestMatchCount = matchCount;
				bestClassName = classPair.Key;
			}
		}

		return bestClassName;
	}

	/** The name of a bundle entry: "Class.Property", or only the property when there is no class name. */
	FString MakeQualifiedName(const FString& ClassName, const FString& PropertyName)
	{
		return ClassName.IsEmpty() ? PropertyName : ClassName + TEXT(".") + PropertyName;
	}

	/** The asset paths that the writer stored in wrapped form, for each qualified property name. */
	using FWrittenPathsMap = TMap<FString, TSet<FSoftObjectPath>>;

	/** Remembers the asset paths of one wrapped property. */
	void AddWrittenPaths(const FString& QualifiedName, const TArray<FString>& AssetPaths, FWrittenPathsMap& OutWrittenPaths)
	{
		TSet<FSoftObjectPath>& pathSet = OutWrittenPaths.FindOrAdd(QualifiedName);
		for (const FString& assetPath : AssetPaths)
		{
			pathSet.Add(FSoftObjectPath(assetPath));
		}
	}

	/**
	 * Logs one Warning with the names of all properties that have a bundle entry whose path was not written.
	 * Compares the paths too, because the same struct can be wrapped in one place and have no place for bundles in another.
	 *
	 * @param BundleData All bundle entries
	 * @param WrittenPaths The asset paths of the properties that were wrapped
	 */
	void WarnAboutMissedEntries(const FSGDynamicTextAssetBundleData& BundleData, const FWrittenPathsMap& WrittenPaths)
	{
		TArray<FString> missedNames;
		for (const FSGDynamicTextAssetBundle& bundle : BundleData.Bundles)
		{
			for (const FSGDynamicTextAssetBundleEntry& entry : bundle.Entries)
			{
				const FString qualifiedName = entry.PropertyName.ToString();
				const TSet<FSoftObjectPath>* pathSet = WrittenPaths.Find(qualifiedName);
				if (pathSet && pathSet->Contains(entry.AssetPath))
				{
					continue;
				}

				// The file has the path after asset redirects, as the engine exports it, so compare that form too
				FSoftObjectPath redirectedPath = entry.AssetPath;
				redirectedPath.PreSavePath();
				if (!pathSet || !pathSet->Contains(redirectedPath))
				{
					missedNames.AddUnique(qualifiedName);
				}
			}
		}

		if (!missedNames.IsEmpty())
		{
			UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
				TEXT("USGDTAPerPropertyAssetBundleExtender::WarnAboutMissedEntries: Asset bundle paths of these properties are not in the file, because the extender cannot store them in their place: %s"),
				*FString::Join(missedNames, TEXT(", ")));
		}
	}
}

USGDTAPerPropertyAssetBundleExtender::FClassPropertyBundlesMap
USGDTAPerPropertyAssetBundleExtender::BuildPropertyToBundlesMap(
	const FSGDynamicTextAssetBundleData& BundleData)
{
	FClassPropertyBundlesMap classPropertyBundles;

	for (const FSGDynamicTextAssetBundle& bundle : BundleData.Bundles)
	{
		for (const FSGDynamicTextAssetBundleEntry& entry : bundle.Entries)
		{
			const FString qualifiedName = entry.PropertyName.ToString();

			FString className;
			FString propertyName;

			int32 dotIndex = INDEX_NONE;
			if (qualifiedName.FindLastChar(TEXT('.'), dotIndex))
			{
				className = qualifiedName.Left(dotIndex);
				propertyName = qualifiedName.Mid(dotIndex + 1);
			}
			else
			{
				propertyName = qualifiedName;
			}

			classPropertyBundles.FindOrAdd(className).FindOrAdd(propertyName).AddUnique(
				bundle.BundleName.ToString());
		}
	}

	return classPropertyBundles;
}

FString USGDTAPerPropertyAssetBundleExtender::ExtractClassNameFromMarker(
	const FString& MarkerValue, bool bIsClassPath)
{
	if (!bIsClassPath)
	{
		return MarkerValue;
	}

	// SG_INST_OBJ_CLASS stores full paths like "/Game/BP_Test.BP_Test_C"
	// Extract the last segment after the final dot
	int32 dotIndex = INDEX_NONE;
	if (MarkerValue.FindLastChar(TEXT('.'), dotIndex))
	{
		return MarkerValue.Mid(dotIndex + 1);
	}
	return MarkerValue;
}

FSGDynamicTextAssetBundle* USGDTAPerPropertyAssetBundleExtender::FindOrCreateBundle(
	FSGDynamicTextAssetBundleData& OutBundleData, FName BundleName)
{
	for (FSGDynamicTextAssetBundle& existing : OutBundleData.Bundles)
	{
		if (existing.BundleName == BundleName)
		{
			return &existing;
		}
	}

	FSGDynamicTextAssetBundle& newBundle = OutBundleData.Bundles.AddDefaulted_GetRef();
	newBundle.BundleName = BundleName;
	return &newBundle;
}

void USGDTAPerPropertyAssetBundleExtender::Native_PostSerialize(
	const FSGDynamicTextAssetBundleData& BundleData,
	FString& InOutContent, const FSGDTASerializerFormat& Format) const
{
	if (!BundleData.HasBundles())
	{
		return;
	}

	switch (Format)
	{
		case SGDynamicTextAssetConstants::JSON_SERIALIZER_TYPE_ID:
		{
			SerializeBundlesJson(BundleData, InOutContent);
			break;
		}
		case SGDynamicTextAssetConstants::XML_SERIALIZER_TYPE_ID:
		{
			SerializeBundlesXml(BundleData, InOutContent);
			break;
		}
		case SGDynamicTextAssetConstants::YAML_SERIALIZER_TYPE_ID:
		{
			SerializeBundlesYaml(BundleData, InOutContent);
			break;
		}
		// Unrecognized format
		default:
		{
			UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
				TEXT("USGDTAPerPropertyAssetBundleExtender::Native_PostSerialize: Unrecognized format TypeId=%u"),
				Format.GetTypeId());
			break;
		}
	}
}

bool USGDTAPerPropertyAssetBundleExtender::Native_PreDeserialize(
	FString& InOutContent,
	FSGDynamicTextAssetBundleData& OutBundleData, const FSGDTASerializerFormat& Format) const
{
	switch (Format)
	{
		case SGDynamicTextAssetConstants::JSON_SERIALIZER_TYPE_ID:
		{
			return DeserializeBundlesJson(InOutContent, OutBundleData);
		}
		case SGDynamicTextAssetConstants::XML_SERIALIZER_TYPE_ID:
		{
			return DeserializeBundlesXml(InOutContent, OutBundleData);
		}
		case SGDynamicTextAssetConstants::YAML_SERIALIZER_TYPE_ID:
		{
			return DeserializeBundlesYaml(InOutContent, OutBundleData);
		}
		// Unrecognized format
		default:
		{
			UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
				TEXT("USGDTAPerPropertyAssetBundleExtender::Native_PreDeserialize: Unrecognized format TypeId=%u"),
				Format.GetTypeId());
			return false;
		}
	}
}

namespace SGDTAPerPropertyExtenderJson
{
	using namespace SGDTAPerPropertyExtenderInternals;

	/** Returns the class name from the type marker of a JSON object, or an empty text when it has none. */
	static FString GetClassNameFromJsonObject(const FJsonObject& JsonObject)
	{
		FString markerValue;
		if (JsonObject.TryGetStringField(FSGDynamicTextAssetSerializerBase::INSTANCED_OBJECT_CLASS_KEY, markerValue))
		{
			return USGDTAPerPropertyAssetBundleExtender::ExtractClassNameFromMarker(markerValue, true);
		}
		if (JsonObject.TryGetStringField(FSGDynamicTextAssetSerializerBase::STRUCT_TYPE_KEY, markerValue))
		{
			return USGDTAPerPropertyAssetBundleExtender::ExtractClassNameFromMarker(markerValue, false);
		}
		if (JsonObject.TryGetStringField(FSGDynamicTextAssetSerializerBase::INSTANCED_STRUCT_TYPE_KEY, markerValue))
		{
			return USGDTAPerPropertyAssetBundleExtender::ExtractClassNameFromMarker(markerValue, false);
		}
		return FString();
	}

	/** Checks if a value has the form that the writer gives to a bundled property. */
	static bool IsWrappedProperty(const TSharedPtr<FJsonValue>& JsonValue)
	{
		if (!JsonValue.IsValid())
		{
			return false;
		}
		if (JsonValue->Type != EJson::Object)
		{
			return false;
		}

		const TSharedPtr<FJsonObject> jsonObject = JsonValue->AsObject();
		if (!jsonObject.IsValid())
		{
			return false;
		}
		if (jsonObject->Values.Num() != 2)
		{
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>* bundleArray = nullptr;
		return jsonObject->HasField(SGDTAPerPropertyExtenderKeys::KEY_VALUE)
			&& jsonObject->TryGetArrayField(SGDTAPerPropertyExtenderKeys::KEY_ASSET_BUNDLES, bundleArray);
	}

	/** Collects the texts of all soft references in the plain value of a bundled property. */
	static void CollectAssetPaths(const TSharedPtr<FJsonValue>& PlainValue, TArray<FString>& OutAssetPaths)
	{
		if (!PlainValue.IsValid())
		{
			return;
		}

		// The value is one path, or a whole array, set or map of paths
		switch (PlainValue->Type)
		{
		case EJson::String:
			{
				OutAssetPaths.Add(PlainValue->AsString());
				break;
			}
		case EJson::Array:
			{
				for (const TSharedPtr<FJsonValue>& element : PlainValue->AsArray())
				{
					if (element.IsValid() && element->Type == EJson::String)
					{
						OutAssetPaths.Add(element->AsString());
					}
				}
				break;
			}
		case EJson::Object:
			{
				// Only the values of a map are in the bundle, not its keys
				const TSharedPtr<FJsonObject> mapObject = PlainValue->AsObject();
				for (const TPair<FString, TSharedPtr<FJsonValue>>& mapPair : mapObject->Values)
				{
					if (mapPair.Value.IsValid() && mapPair.Value->Type == EJson::String)
					{
						OutAssetPaths.Add(mapPair.Value->AsString());
					}
				}
				break;
			}
		default:
			break;
		}
	}

	static void WrapJsonObject(FJsonObject& JsonObject, const FString* ClassName,
		const USGDTAPerPropertyAssetBundleExtender::FClassPropertyBundlesMap& ClassPropertyBundles,
		FWrittenPathsMap& OutWrittenPaths);

	/** Goes through a value that is not a bundled property, to find structs and objects in it. */
	static void WrapJsonValue(const TSharedPtr<FJsonValue>& JsonValue,
		const USGDTAPerPropertyAssetBundleExtender::FClassPropertyBundlesMap& ClassPropertyBundles,
		FWrittenPathsMap& OutWrittenPaths)
	{
		if (!JsonValue.IsValid())
		{
			return;
		}

		if (JsonValue->Type == EJson::Object)
		{
			const TSharedPtr<FJsonObject> jsonObject = JsonValue->AsObject();
			if (jsonObject.IsValid())
			{
				// An object without a marker is a map. It has no class, but its values can have one.
				const FString className = GetClassNameFromJsonObject(*jsonObject);
				WrapJsonObject(*jsonObject, className.IsEmpty() ? nullptr : &className,
					ClassPropertyBundles, OutWrittenPaths);
			}
		}
		else if (JsonValue->Type == EJson::Array)
		{
			for (const TSharedPtr<FJsonValue>& element : JsonValue->AsArray())
			{
				WrapJsonValue(element, ClassPropertyBundles, OutWrittenPaths);
			}
		}
	}

	/**
	 * Wraps the bundled properties of a JSON object and of everything in it.
	 *
	 * @param JsonObject The JSON object to change
	 * @param ClassName The class of the object, or null when it has none (a map). An empty name is a class too.
	 * @param ClassPropertyBundles The bundles of all properties
	 * @param OutWrittenPaths Gets the asset paths of the wrapped properties
	 */
	static void WrapJsonObject(FJsonObject& JsonObject, const FString* ClassName,
		const USGDTAPerPropertyAssetBundleExtender::FClassPropertyBundlesMap& ClassPropertyBundles,
		FWrittenPathsMap& OutWrittenPaths)
	{
		const TMap<FString, TArray<FString>>* propertyMap = ClassName ? ClassPropertyBundles.Find(*ClassName) : nullptr;

		for (TPair<FString, TSharedPtr<FJsonValue>>& field : JsonObject.Values)
		{
			const TArray<FString>* bundleNames = propertyMap ? propertyMap->Find(field.Key) : nullptr;
			if (!bundleNames)
			{
				WrapJsonValue(field.Value, ClassPropertyBundles, OutWrittenPaths);
				continue;
			}

			TArray<TSharedPtr<FJsonValue>> bundleArray;
			bundleArray.Reserve(bundleNames->Num());
			for (const FString& bundleName : *bundleNames)
			{
				bundleArray.Add(MakeShared<FJsonValueString>(bundleName));
			}

			const TSharedRef<FJsonObject> wrapperObject = MakeShared<FJsonObject>();
			wrapperObject->SetField(SGDTAPerPropertyExtenderKeys::KEY_VALUE, field.Value);
			wrapperObject->SetArrayField(SGDTAPerPropertyExtenderKeys::KEY_ASSET_BUNDLES, bundleArray);

			TArray<FString> assetPaths;
			CollectAssetPaths(field.Value, assetPaths);
			AddWrittenPaths(MakeQualifiedName(*ClassName, field.Key), assetPaths, OutWrittenPaths);

			field.Value = MakeShared<FJsonValueObject>(wrapperObject);
		}
	}

	/** Adds the paths of a wrapped property to its bundles. */
	static void ExtractWrappedProperty(const FJsonObject& WrapperObject, const FString& QualifiedName,
		FSGDynamicTextAssetBundleData& OutBundleData)
	{
		TArray<FString> assetPaths;
		CollectAssetPaths(WrapperObject.TryGetField(SGDTAPerPropertyExtenderKeys::KEY_VALUE), assetPaths);

		TArray<FName> bundleNames;
		const TArray<TSharedPtr<FJsonValue>>* bundleArray = nullptr;
		if (WrapperObject.TryGetArrayField(SGDTAPerPropertyExtenderKeys::KEY_ASSET_BUNDLES, bundleArray))
		{
			for (const TSharedPtr<FJsonValue>& bundleValue : *bundleArray)
			{
				if (bundleValue.IsValid() && bundleValue->Type == EJson::String)
				{
					bundleNames.Add(FName(*bundleValue->AsString()));
				}
			}
		}

		AddPathsToBundles(assetPaths, bundleNames, FName(*QualifiedName), OutBundleData);
	}

	static bool UnwrapJsonObject(FJsonObject& JsonObject, const FString* ClassName,
		FSGDynamicTextAssetBundleData& OutBundleData);

	/** Goes through a value that is not wrapped, to find structs and objects in it. Returns true if it changed. */
	static bool UnwrapJsonValue(const TSharedPtr<FJsonValue>& JsonValue, FSGDynamicTextAssetBundleData& OutBundleData)
	{
		if (!JsonValue.IsValid())
		{
			return false;
		}

		bool bUnwrappedAny = false;
		if (JsonValue->Type == EJson::Object)
		{
			const TSharedPtr<FJsonObject> jsonObject = JsonValue->AsObject();
			if (jsonObject.IsValid())
			{
				const FString className = GetClassNameFromJsonObject(*jsonObject);
				bUnwrappedAny = UnwrapJsonObject(
					*jsonObject, className.IsEmpty() ? nullptr : &className, OutBundleData);
			}
		}
		else if (JsonValue->Type == EJson::Array)
		{
			for (const TSharedPtr<FJsonValue>& element : JsonValue->AsArray())
			{
				bUnwrappedAny |= UnwrapJsonValue(element, OutBundleData);
			}
		}
		return bUnwrappedAny;
	}

	/**
	 * Collects the bundles of a JSON object and of everything in it.
	 * Every wrapped property gets its plain value back, also when it has no valid path.
	 *
	 * @param JsonObject The JSON object to change
	 * @param ClassName The class of the object, or null when it has none (a map). An empty name is a class too.
	 * @param OutBundleData The bundle data to populate
	 * @return True if at least one property was unwrapped
	 */
	static bool UnwrapJsonObject(FJsonObject& JsonObject, const FString* ClassName,
		FSGDynamicTextAssetBundleData& OutBundleData)
	{
		bool bUnwrappedAny = false;
		for (TPair<FString, TSharedPtr<FJsonValue>>& field : JsonObject.Values)
		{
			if (ClassName && IsWrappedProperty(field.Value))
			{
				const TSharedPtr<FJsonObject> wrapperObject = field.Value->AsObject();
				ExtractWrappedProperty(*wrapperObject, MakeQualifiedName(*ClassName, field.Key), OutBundleData);
				field.Value = wrapperObject->TryGetField(SGDTAPerPropertyExtenderKeys::KEY_VALUE);
				bUnwrappedAny = true;
			}
			else
			{
				bUnwrappedAny |= UnwrapJsonValue(field.Value, OutBundleData);
			}
		}
		return bUnwrappedAny;
	}

	/** Returns the class name of the DTA from the file information, or an empty text when it has no type. */
	static FString GetRootClassName(const FJsonObject& RootObject)
	{
		FString typeText;
		const TSharedPtr<FJsonObject>* fileInfoPtr = nullptr;
		if (RootObject.TryGetObjectField(ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION, fileInfoPtr))
		{
			(*fileInfoPtr)->TryGetStringField(ISGDynamicTextAssetSerializer::KEY_TYPE, typeText);
		}
		return ResolveRootClassName(typeText);
	}
}

void USGDTAPerPropertyAssetBundleExtender::SerializeBundlesJson(
	const FSGDynamicTextAssetBundleData& BundleData,
	FString& InOutContent) const
{
	// Parse the existing JSON content
	TSharedRef<TJsonReader<>> reader = TJsonReaderFactory<>::Create(InOutContent);
	TSharedPtr<FJsonObject> rootObject;
	if (!FJsonSerializer::Deserialize(reader, rootObject) || !rootObject.IsValid())
	{
		UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
			TEXT("USGDTAPerPropertyAssetBundleExtender::SerializeBundlesJson: Failed to parse JSON content"));
		return;
	}

	// Get the data section
	const TSharedPtr<FJsonObject>* dataObjectPtr = nullptr;
	if (!rootObject->TryGetObjectField(ISGDynamicTextAssetSerializer::KEY_DATA, dataObjectPtr)
		|| !dataObjectPtr || !dataObjectPtr->IsValid())
	{
		UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
			TEXT("USGDTAPerPropertyAssetBundleExtender::SerializeBundlesJson: No data section found"));
		return;
	}

	TSharedPtr<FJsonObject> dataObject = *dataObjectPtr;

	// Build two-level lookup: ClassName -> PropertyName -> BundleNames
	FClassPropertyBundlesMap classPropertyBundles = BuildPropertyToBundlesMap(BundleData);

	// Without a type in the file information, the names of the properties are the only hint
	FString rootClassName = SGDTAPerPropertyExtenderJson::GetRootClassName(*rootObject);
	if (rootClassName.IsEmpty())
	{
		TSet<FString> dataNames;
		for (const TPair<FString, TSharedPtr<FJsonValue>>& field : dataObject->Values)
		{
			dataNames.Add(field.Key);
		}
		rootClassName = SGDTAPerPropertyExtenderInternals::FindBestMatchingClassName(dataNames, classPropertyBundles);
	}

	// Wrap the bundled properties at all nesting levels
	SGDTAPerPropertyExtenderInternals::FWrittenPathsMap writtenPaths;
	SGDTAPerPropertyExtenderJson::WrapJsonObject(*dataObject, &rootClassName, classPropertyBundles, writtenPaths);
	SGDTAPerPropertyExtenderInternals::WarnAboutMissedEntries(BundleData, writtenPaths);

	// Remove any existing root-level bundles block
	rootObject->RemoveField(ISGDynamicTextAssetSerializer::KEY_SGDT_ASSET_BUNDLES);

	// Re-serialize back to string with pretty print
	FString outputString;
	TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> writer =
		TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&outputString);

	if (FJsonSerializer::Serialize(rootObject.ToSharedRef(), writer))
	{
		InOutContent = MoveTemp(outputString);
	}
	else
	{
		UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
			TEXT("USGDTAPerPropertyAssetBundleExtender::SerializeBundlesJson: Failed to re-serialize JSON content"));
	}
}

bool USGDTAPerPropertyAssetBundleExtender::DeserializeBundlesJson(
	FString& InOutContent,
	FSGDynamicTextAssetBundleData& OutBundleData) const
{
	// Parse the JSON content
	TSharedRef<TJsonReader<>> reader = TJsonReaderFactory<>::Create(InOutContent);
	TSharedPtr<FJsonObject> rootObject;
	if (!FJsonSerializer::Deserialize(reader, rootObject) || !rootObject.IsValid())
	{
		UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
			TEXT("USGDTAPerPropertyAssetBundleExtender::DeserializeBundlesJson: Failed to parse JSON content"));
		return false;
	}

	// Get the data section
	const TSharedPtr<FJsonObject>* dataObjectPtr = nullptr;
	if (!rootObject->TryGetObjectField(ISGDynamicTextAssetSerializer::KEY_DATA, dataObjectPtr)
		|| !dataObjectPtr || !dataObjectPtr->IsValid())
	{
		return false;
	}

	const TSharedPtr<FJsonObject>& dataObject = *dataObjectPtr;

	// Extract the bundle data and unwrap the properties in a single pass
	const FString rootClassName = SGDTAPerPropertyExtenderJson::GetRootClassName(*rootObject);
	const bool bUnwrappedAny = SGDTAPerPropertyExtenderJson::UnwrapJsonObject(*dataObject, &rootClassName, OutBundleData);

	// Re-serialize the modified JSON (with unwrapped properties) back into the content string.
	// This does not depend on the bundles, because wrapped values can all be empty references.
	if (bUnwrappedAny)
	{
		FString outputString;
		TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> writer =
			TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&outputString);

		if (FJsonSerializer::Serialize(rootObject.ToSharedRef(), writer))
		{
			InOutContent = MoveTemp(outputString);
		}
	}

	return OutBundleData.HasBundles();
}

namespace SGDTAPerPropertyExtenderXml
{
	using namespace SGDTAPerPropertyExtenderInternals;

	/** Checks if an XML node has a type marker child element and returns the class name. */
	static FString GetClassNameFromXmlNode(const FXmlNode* Node)
	{
		if (!Node)
		{
			return FString();
		}

		// Check SG_INST_OBJ_CLASS
		const FXmlNode* instClassNode = Node->FindChildNode(
			FSGDynamicTextAssetSerializerBase::INSTANCED_OBJECT_CLASS_KEY);
		if (instClassNode && !instClassNode->GetContent().IsEmpty())
		{
			return USGDTAPerPropertyAssetBundleExtender::ExtractClassNameFromMarker(
				XmlUnescape(instClassNode->GetContent()), true);
		}

		// Check SG_STRUCT_TYPE
		const FXmlNode* structTypeNode = Node->FindChildNode(
			FSGDynamicTextAssetSerializerBase::STRUCT_TYPE_KEY);
		if (structTypeNode && !structTypeNode->GetContent().IsEmpty())
		{
			return USGDTAPerPropertyAssetBundleExtender::ExtractClassNameFromMarker(
				XmlUnescape(structTypeNode->GetContent()), false);
		}

		// Check SG_INST_STRUCT_TYPE
		const FXmlNode* instStructNode = Node->FindChildNode(
			FSGDynamicTextAssetSerializerBase::INSTANCED_STRUCT_TYPE_KEY);
		if (instStructNode && !instStructNode->GetContent().IsEmpty())
		{
			return USGDTAPerPropertyAssetBundleExtender::ExtractClassNameFromMarker(
				XmlUnescape(instStructNode->GetContent()), false);
		}

		return FString();
	}

	/**
	 * Writes the start tag of a node with its attributes, but without the closing bracket.
	 * The parser decodes only a part of an attribute, so the value is decoded and escaped again.
	 */
	static void WriteXmlStartTag(const FXmlNode* Node, FString& OutXml, int32 Depth)
	{
		OutXml += FString::Printf(TEXT("%s<%s"), *XmlIndent(Depth), *Node->GetTag());
		for (const FXmlAttribute& attr : Node->GetAttributes())
		{
			OutXml += FString::Printf(TEXT(" %s=\"%s\""), *attr.GetTag(),
				*SGDTAXmlText::EscapeAttribute(SGDTAXmlText::Unescape(attr.GetValue())));
		}
	}

	static void WriteXmlElement(const FXmlNode* Node, const FXmlNode* ContentNode, FString& OutXml, int32 Depth);

	/**
	 * Writes the rest of an element after its start tag: the content or the children of a node, and the end tag.
	 * The parser does not decode the content, so it is written without a change.
	 */
	static void WriteXmlContent(const FXmlNode* ContentNode, const FString& Tag, FString& OutXml, int32 Depth)
	{
		const TArray<FXmlNode*>& children = ContentNode->GetChildrenNodes();
		if (children.Num() > 0)
		{
			OutXml += TEXT(">\n");
			for (const FXmlNode* child : children)
			{
				WriteXmlElement(child, child, OutXml, Depth + 1);
			}
			OutXml += FString::Printf(TEXT("%s</%s>\n"), *XmlIndent(Depth), *Tag);
		}
		else if (!ContentNode->GetContent().IsEmpty())
		{
			OutXml += TEXT(">") + ContentNode->GetContent() + TEXT("</") + Tag + TEXT(">\n");
		}
		else
		{
			OutXml += TEXT("/>\n");
		}
	}

	/** Writes the tag and the attributes of one node with the content or the children of another, or of the same one. */
	static void WriteXmlElement(const FXmlNode* Node, const FXmlNode* ContentNode, FString& OutXml, int32 Depth)
	{
		WriteXmlStartTag(Node, OutXml, Depth);
		WriteXmlContent(ContentNode, Node->GetTag(), OutXml, Depth);
	}

	/** Writes a bundled property in wrapped form. */
	static void WriteWrappedProperty(const FXmlNode* Node, const TArray<FString>& BundleNames,
		FString& OutXml, int32 Depth)
	{
		WriteXmlStartTag(Node, OutXml, Depth);
		OutXml += TEXT(">\n");

		OutXml += FString::Printf(TEXT("%s<%s"), *XmlIndent(Depth + 1), *SGDTAPerPropertyExtenderKeys::KEY_VALUE);
		WriteXmlContent(Node, SGDTAPerPropertyExtenderKeys::KEY_VALUE, OutXml, Depth + 1);

		OutXml += FString::Printf(TEXT("%s<%s>\n"),
			*XmlIndent(Depth + 1), *SGDTAPerPropertyExtenderKeys::KEY_ASSET_BUNDLES);
		for (const FString& bundleName : BundleNames)
		{
			OutXml += FString::Printf(TEXT("%s<%s>%s</%s>\n"),
				*XmlIndent(Depth + 2), *SGDTAPerPropertyExtenderKeys::KEY_ITEM,
				*XmlEscape(bundleName), *SGDTAPerPropertyExtenderKeys::KEY_ITEM);
		}
		OutXml += FString::Printf(TEXT("%s</%s>\n"),
			*XmlIndent(Depth + 1), *SGDTAPerPropertyExtenderKeys::KEY_ASSET_BUNDLES);

		OutXml += FString::Printf(TEXT("%s</%s>\n"), *XmlIndent(Depth), *Node->GetTag());
	}

	/** Collects the texts of all soft references in a node with the plain value of a bundled property. */
	static void CollectAssetPaths(const FXmlNode* ValueNode, TArray<FString>& OutAssetPaths)
	{
		// The value is one path, or a whole array, set or map of paths.
		// The child of a map has the key as its name, so the name does not matter.
		const TArray<FXmlNode*>& elementNodes = ValueNode->GetChildrenNodes();
		for (const FXmlNode* elementNode : elementNodes)
		{
			OutAssetPaths.Add(XmlUnescape(elementNode->GetContent()));
		}
		if (elementNodes.IsEmpty())
		{
			OutAssetPaths.Add(XmlUnescape(ValueNode->GetContent()));
		}
	}

	/**
	 * Writes the children of a node, with the bundled properties at all levels in wrapped form.
	 *
	 * @param Node The parent of the nodes to write
	 * @param ClassName The class of the parent, or null when it has none (an array, a set or a map).
	 *                  An empty name is a class too.
	 * @param ClassPropertyBundles The bundles of all properties
	 * @param OutWrittenPaths Gets the asset paths of the wrapped properties
	 * @param OutXml The text to add to
	 * @param Depth The indentation of the children
	 */
	static void WriteWrappedChildren(const FXmlNode* Node, const FString* ClassName,
		const USGDTAPerPropertyAssetBundleExtender::FClassPropertyBundlesMap& ClassPropertyBundles,
		FWrittenPathsMap& OutWrittenPaths, FString& OutXml, int32 Depth)
	{
		const TMap<FString, TArray<FString>>* propertyMap = ClassName ? ClassPropertyBundles.Find(*ClassName) : nullptr;

		for (const FXmlNode* childNode : Node->GetChildrenNodes())
		{
			const FString& tag = childNode->GetTag();
			const FString elementName = SGDTAXmlText::GetElementName(*childNode);
			const TArray<FString>* bundleNames = propertyMap ? propertyMap->Find(elementName) : nullptr;

			if (bundleNames)
			{
				WriteWrappedProperty(childNode, *bundleNames, OutXml, Depth);

				TArray<FString> assetPaths;
				CollectAssetPaths(childNode, assetPaths);
				AddWrittenPaths(MakeQualifiedName(*ClassName, elementName), assetPaths, OutWrittenPaths);
			}
			else if (childNode->GetChildrenNodes().Num() > 0)
			{
				const FString childClassName = GetClassNameFromXmlNode(childNode);
				WriteXmlStartTag(childNode, OutXml, Depth);
				OutXml += TEXT(">\n");
				WriteWrappedChildren(childNode, childClassName.IsEmpty() ? nullptr : &childClassName,
					ClassPropertyBundles, OutWrittenPaths, OutXml, Depth + 1);
				OutXml += FString::Printf(TEXT("%s</%s>\n"), *XmlIndent(Depth), *tag);
			}
			else
			{
				WriteXmlElement(childNode, childNode, OutXml, Depth);
			}
		}
	}

	/** Adds the paths of a wrapped property to its bundles. */
	static void ExtractWrappedProperty(const FXmlNode* ValueNode, const FXmlNode* BundlesNode,
		const FString& QualifiedName, FSGDynamicTextAssetBundleData& OutBundleData)
	{
		TArray<FString> assetPaths;
		CollectAssetPaths(ValueNode, assetPaths);

		TArray<FName> bundleNames;
		for (const FXmlNode* itemNode : BundlesNode->GetChildrenNodes())
		{
			if (itemNode->GetTag() == SGDTAPerPropertyExtenderKeys::KEY_ITEM && !itemNode->GetContent().IsEmpty())
			{
				bundleNames.Add(FName(*XmlUnescape(itemNode->GetContent())));
			}
		}

		AddPathsToBundles(assetPaths, bundleNames, FName(*QualifiedName), OutBundleData);
	}

	/**
	 * Returns true if the node is a list of bundle names as the writer creates it: at least one child,
	 * all with the item tag and without attributes. An item with an attribute is an entry of a map.
	 * This keeps a map with the keys of a wrapped value from being read as one.
	 */
	static bool IsBundleList(const FXmlNode* BundlesNode)
	{
		const TArray<FXmlNode*>& itemNodes = BundlesNode->GetChildrenNodes();
		if (itemNodes.IsEmpty())
		{
			return false;
		}
		for (const FXmlNode* itemNode : itemNodes)
		{
			if (itemNode->GetTag() != SGDTAPerPropertyExtenderKeys::KEY_ITEM || !itemNode->GetAttributes().IsEmpty())
			{
				return false;
			}
		}
		return true;
	}

	/**
	 * Collects the bundles of the children of a node at all levels, and writes the children with plain values.
	 *
	 * @param Node The parent of the nodes to read
	 * @param ClassName The class of the parent, or null when it has none (an array, a set or a map).
	 *                  An empty name is a class too.
	 * @param OutBundleData The bundle data to populate
	 * @param OutXml The text to add to
	 * @param Depth The indentation of the children
	 * @return True if at least one property was unwrapped
	 */
	static bool WriteUnwrappedChildren(const FXmlNode* Node, const FString* ClassName,
		FSGDynamicTextAssetBundleData& OutBundleData, FString& OutXml, int32 Depth)
	{
		bool bUnwrappedAny = false;
		for (const FXmlNode* childNode : Node->GetChildrenNodes())
		{
			const FString& tag = childNode->GetTag();
			const int32 childCount = childNode->GetChildrenNodes().Num();

			const FXmlNode* valueNode = nullptr;
			const FXmlNode* bundlesNode = nullptr;
			if (ClassName && childCount == 2)
			{
				valueNode = childNode->FindChildNode(SGDTAPerPropertyExtenderKeys::KEY_VALUE);
				bundlesNode = childNode->FindChildNode(SGDTAPerPropertyExtenderKeys::KEY_ASSET_BUNDLES);
				if (bundlesNode && !IsBundleList(bundlesNode))
				{
					bundlesNode = nullptr;
				}
			}

			if (valueNode && bundlesNode)
			{
				ExtractWrappedProperty(valueNode, bundlesNode,
					MakeQualifiedName(*ClassName, SGDTAXmlText::GetElementName(*childNode)), OutBundleData);
				WriteXmlElement(childNode, valueNode, OutXml, Depth);
				bUnwrappedAny = true;
			}
			else if (childCount > 0)
			{
				const FString childClassName = GetClassNameFromXmlNode(childNode);
				WriteXmlStartTag(childNode, OutXml, Depth);
				OutXml += TEXT(">\n");
				bUnwrappedAny |= WriteUnwrappedChildren(childNode,
					childClassName.IsEmpty() ? nullptr : &childClassName, OutBundleData, OutXml, Depth + 1);
				OutXml += FString::Printf(TEXT("%s</%s>\n"), *XmlIndent(Depth), *tag);
			}
			else
			{
				WriteXmlElement(childNode, childNode, OutXml, Depth);
			}
		}
		return bUnwrappedAny;
	}

	/** Returns the class name of the DTA from the file information, or an empty text when it has no type. */
	static FString GetRootClassName(const FXmlNode* RootNode)
	{
		const FXmlNode* fileInfoNode = RootNode->FindChildNode(ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION);
		const FXmlNode* typeNode = fileInfoNode
			? fileInfoNode->FindChildNode(ISGDynamicTextAssetSerializer::KEY_TYPE) : nullptr;
		return typeNode ? ResolveRootClassName(XmlUnescape(typeNode->GetContent())) : FString();
	}

	/**
	 * Replaces the children of the data section in the text of a file.
	 *
	 * @param DataChildrenXml The new children, with a line break at the end
	 * @param bRemoveBundlesBlock True to also remove the root-level bundles block after the data section
	 * @param InOutContent The text of the file
	 * @return False if the text has no data section to replace
	 */
	static bool ReplaceDataSection(const FString& DataChildrenXml, bool bRemoveBundlesBlock, FString& InOutContent)
	{
		const FString dataOpenTag = FString::Printf(TEXT("<%s>"), *ISGDynamicTextAssetSerializer::KEY_DATA);
		const FString dataCloseTag = FString::Printf(TEXT("</%s>"), *ISGDynamicTextAssetSerializer::KEY_DATA);

		// A struct member or a map key can have the same tag, so the section ends at the last end tag
		const int32 dataStart = InOutContent.Find(dataOpenTag, ESearchCase::CaseSensitive);
		const int32 dataEnd = InOutContent.Find(dataCloseTag, ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		if (dataStart == INDEX_NONE || dataEnd == INDEX_NONE)
		{
			return false;
		}

		const FString before = InOutContent.Left(dataStart);
		FString after = InOutContent.Mid(dataEnd + dataCloseTag.Len());

		if (bRemoveBundlesBlock)
		{
			const FString bundlesOpenTag = FString::Printf(TEXT("<%s>"),
				*ISGDynamicTextAssetSerializer::KEY_SGDT_ASSET_BUNDLES);
			const FString bundlesCloseTag = FString::Printf(TEXT("</%s>"),
				*ISGDynamicTextAssetSerializer::KEY_SGDT_ASSET_BUNDLES);

			const int32 bundlesStart = after.Find(bundlesOpenTag, ESearchCase::CaseSensitive);
			const int32 bundlesEnd = after.Find(bundlesCloseTag, ESearchCase::CaseSensitive);
			if (bundlesStart != INDEX_NONE && bundlesEnd != INDEX_NONE)
			{
				int32 afterBundles = bundlesEnd + bundlesCloseTag.Len();
				if (afterBundles < after.Len() && after[afterBundles] == TEXT('\n'))
				{
					++afterBundles;
				}
				after = after.Left(bundlesStart) + after.Mid(afterBundles);
			}
		}

		InOutContent = before + dataOpenTag + TEXT("\n") + DataChildrenXml + XmlIndent(1) + dataCloseTag + after;
		return true;
	}
}

void USGDTAPerPropertyAssetBundleExtender::SerializeBundlesXml(
	const FSGDynamicTextAssetBundleData& BundleData,
	FString& InOutContent) const
{
	using namespace SGDTAPerPropertyExtenderInternals;

	// Parse the XML to find the data section
	FXmlFile xmlFile(InOutContent, EConstructMethod::ConstructFromBuffer);
	if (!xmlFile.IsValid())
	{
		UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
			TEXT("USGDTAPerPropertyAssetBundleExtender::SerializeBundlesXml: Failed to parse XML content"));
		return;
	}

	const FXmlNode* rootNode = xmlFile.GetRootNode();
	if (!rootNode)
	{
		return;
	}

	const FXmlNode* dataNode = rootNode->FindChildNode(ISGDynamicTextAssetSerializer::KEY_DATA);
	if (!dataNode)
	{
		UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
			TEXT("USGDTAPerPropertyAssetBundleExtender::SerializeBundlesXml: No data section found"));
		return;
	}

	// Build two-level lookup: ClassName -> PropertyName -> BundleNames
	const FClassPropertyBundlesMap classPropertyBundles = BuildPropertyToBundlesMap(BundleData);

	// Without a type in the file information, the names of the properties are the only hint
	FString rootClassName = SGDTAPerPropertyExtenderXml::GetRootClassName(rootNode);
	if (rootClassName.IsEmpty())
	{
		TSet<FString> dataNames;
		for (const FXmlNode* childNode : dataNode->GetChildrenNodes())
		{
			dataNames.Add(SGDTAXmlText::GetElementName(*childNode));
		}
		rootClassName = FindBestMatchingClassName(dataNames, classPropertyBundles);
	}

	// Write the data section again, with the bundled properties at all nesting levels in wrapped form
	FString dataChildrenXml;
	FWrittenPathsMap writtenPaths;
	SGDTAPerPropertyExtenderXml::WriteWrappedChildren(
		dataNode, &rootClassName, classPropertyBundles, writtenPaths, dataChildrenXml, 2);
	WarnAboutMissedEntries(BundleData, writtenPaths);

	if (!SGDTAPerPropertyExtenderXml::ReplaceDataSection(dataChildrenXml, true, InOutContent))
	{
		UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
			TEXT("USGDTAPerPropertyAssetBundleExtender::SerializeBundlesXml: Could not find the data section in the text, so no bundles were written"));
	}
}

bool USGDTAPerPropertyAssetBundleExtender::DeserializeBundlesXml(
	FString& InOutContent,
	FSGDynamicTextAssetBundleData& OutBundleData) const
{
	if (InOutContent.IsEmpty())
	{
		return false;
	}

	FXmlFile xmlFile(InOutContent, EConstructMethod::ConstructFromBuffer);
	if (!xmlFile.IsValid())
	{
		return false;
	}

	const FXmlNode* rootNode = xmlFile.GetRootNode();
	if (!rootNode)
	{
		return false;
	}

	const FXmlNode* dataNode = rootNode->FindChildNode(ISGDynamicTextAssetSerializer::KEY_DATA);
	if (!dataNode)
	{
		return false;
	}

	// Extract the bundle data, and write the data section again with plain values
	const FString rootClassName = SGDTAPerPropertyExtenderXml::GetRootClassName(rootNode);
	FString dataChildrenXml;
	const bool bUnwrappedAny = SGDTAPerPropertyExtenderXml::WriteUnwrappedChildren(
		dataNode, &rootClassName, OutBundleData, dataChildrenXml, 2);

	// This does not depend on the bundles, because wrapped values can all be empty references
	if (bUnwrappedAny)
	{
		if (!SGDTAPerPropertyExtenderXml::ReplaceDataSection(dataChildrenXml, false, InOutContent))
		{
			UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
				TEXT("USGDTAPerPropertyAssetBundleExtender::DeserializeBundlesXml: Could not find the data section in the text, so the wrapped values stay wrapped"));
		}
	}

	return OutBundleData.HasBundles();
}

namespace SGDTAPerPropertyExtenderYaml
{
	using namespace SGDTAPerPropertyExtenderInternals;

	/** Gets class name from a YAML mapping node's type marker keys. */
	static FString GetClassNameFromYamlNode(const fkyaml::node& Node)
	{
		if (!Node.is_mapping())
		{
			return FString();
		}

		const std::string instClassKey = ToStdString(FSGDynamicTextAssetSerializerBase::INSTANCED_OBJECT_CLASS_KEY);
		if (Node.contains(instClassKey) && Node[instClassKey].is_string())
		{
			return USGDTAPerPropertyAssetBundleExtender::ExtractClassNameFromMarker(
				ToFString(Node[instClassKey].get_value<std::string>()), true);
		}

		const std::string structTypeKey = ToStdString(FSGDynamicTextAssetSerializerBase::STRUCT_TYPE_KEY);
		if (Node.contains(structTypeKey) && Node[structTypeKey].is_string())
		{
			return USGDTAPerPropertyAssetBundleExtender::ExtractClassNameFromMarker(
				ToFString(Node[structTypeKey].get_value<std::string>()), false);
		}

		const std::string instStructKey = ToStdString(FSGDynamicTextAssetSerializerBase::INSTANCED_STRUCT_TYPE_KEY);
		if (Node.contains(instStructKey) && Node[instStructKey].is_string())
		{
			return USGDTAPerPropertyAssetBundleExtender::ExtractClassNameFromMarker(
				ToFString(Node[instStructKey].get_value<std::string>()), false);
		}

		return FString();
	}

	/** Checks if a node has the form that the writer gives to a bundled property. */
	static bool IsWrappedProperty(const fkyaml::node& Node)
	{
		if (!Node.is_mapping() || Node.size() != 2)
		{
			return false;
		}

		const std::string bundlesKey = ToStdString(SGDTAPerPropertyExtenderKeys::KEY_ASSET_BUNDLES);
		if (!Node.contains(ToStdString(SGDTAPerPropertyExtenderKeys::KEY_VALUE)) || !Node.contains(bundlesKey))
		{
			return false;
		}
		return Node[bundlesKey].is_sequence();
	}

	/** Collects the texts of all soft references in the plain value of a bundled property. */
	static void CollectAssetPaths(const fkyaml::node& ValueNode, TArray<FString>& OutAssetPaths)
	{
		// The value is one path, or a whole array, set or map of paths
		if (ValueNode.is_string())
		{
			OutAssetPaths.Add(ToFString(ValueNode.get_value<std::string>()));
		}
		else if (ValueNode.is_sequence() || ValueNode.is_mapping())
		{
			// For a map, the iterator gives the values. Its keys are not in the bundle.
			for (auto itr = ValueNode.begin(); itr != ValueNode.end(); ++itr)
			{
				if (itr->is_string())
				{
					OutAssetPaths.Add(ToFString(itr->get_value<std::string>()));
				}
			}
		}
	}

	static void WrapYamlMapping(fkyaml::node& MappingNode, const FString* ClassName,
		const USGDTAPerPropertyAssetBundleExtender::FClassPropertyBundlesMap& ClassPropertyBundles,
		FWrittenPathsMap& OutWrittenPaths);

	/** Goes through a node that is not a bundled property, to find structs and objects in it. */
	static void WrapYamlNode(fkyaml::node& Node,
		const USGDTAPerPropertyAssetBundleExtender::FClassPropertyBundlesMap& ClassPropertyBundles,
		FWrittenPathsMap& OutWrittenPaths)
	{
		if (Node.is_mapping())
		{
			// A mapping without a marker is a map. It has no class, but its values can have one.
			const FString className = GetClassNameFromYamlNode(Node);
			WrapYamlMapping(Node, className.IsEmpty() ? nullptr : &className, ClassPropertyBundles, OutWrittenPaths);
		}
		else if (Node.is_sequence())
		{
			for (auto itr = Node.begin(); itr != Node.end(); ++itr)
			{
				WrapYamlNode(*itr, ClassPropertyBundles, OutWrittenPaths);
			}
		}
	}

	/**
	 * Wraps the bundled properties of a mapping and of everything in it.
	 *
	 * @param MappingNode The mapping to change
	 * @param ClassName The class of the mapping, or null when it has none (a map). An empty name is a class too.
	 * @param ClassPropertyBundles The bundles of all properties
	 * @param OutWrittenPaths Gets the asset paths of the wrapped properties
	 */
	static void WrapYamlMapping(fkyaml::node& MappingNode, const FString* ClassName,
		const USGDTAPerPropertyAssetBundleExtender::FClassPropertyBundlesMap& ClassPropertyBundles,
		FWrittenPathsMap& OutWrittenPaths)
	{
		const TMap<FString, TArray<FString>>* propertyMap = ClassName ? ClassPropertyBundles.Find(*ClassName) : nullptr;

		for (auto itr = MappingNode.begin(); itr != MappingNode.end(); ++itr)
		{
			// The key of a map can be a number, but the name of a property is always a text
			FString propertyName;
			const TArray<FString>* bundleNames = nullptr;
			if (propertyMap && itr.key().is_string())
			{
				propertyName = ToFString(itr.key().get_value<std::string>());
				bundleNames = propertyMap->Find(propertyName);
			}

			if (!bundleNames)
			{
				WrapYamlNode(*itr, ClassPropertyBundles, OutWrittenPaths);
				continue;
			}

			fkyaml::node bundleArray = fkyaml::node::sequence();
			for (const FString& bundleName : *bundleNames)
			{
				bundleArray.as_seq().emplace_back(fkyaml::node(ToStdString(bundleName)));
			}

			fkyaml::node wrapperNode = fkyaml::node::mapping();
			wrapperNode[ToStdString(SGDTAPerPropertyExtenderKeys::KEY_VALUE)] = *itr;
			wrapperNode[ToStdString(SGDTAPerPropertyExtenderKeys::KEY_ASSET_BUNDLES)] = bundleArray;

			TArray<FString> assetPaths;
			CollectAssetPaths(*itr, assetPaths);
			AddWrittenPaths(MakeQualifiedName(*ClassName, propertyName), assetPaths, OutWrittenPaths);

			*itr = wrapperNode;
		}
	}

	/** Adds the paths of a wrapped property to its bundles. */
	static void ExtractWrappedProperty(const fkyaml::node& WrapperNode, const FString& QualifiedName,
		FSGDynamicTextAssetBundleData& OutBundleData)
	{
		TArray<FString> assetPaths;
		CollectAssetPaths(WrapperNode[ToStdString(SGDTAPerPropertyExtenderKeys::KEY_VALUE)], assetPaths);

		TArray<FName> bundleNames;
		const fkyaml::node& bundlesNode = WrapperNode[ToStdString(SGDTAPerPropertyExtenderKeys::KEY_ASSET_BUNDLES)];
		for (auto itr = bundlesNode.begin(); itr != bundlesNode.end(); ++itr)
		{
			if (itr->is_string())
			{
				bundleNames.Add(FName(*ToFString(itr->get_value<std::string>())));
			}
		}

		AddPathsToBundles(assetPaths, bundleNames, FName(*QualifiedName), OutBundleData);
	}

	static bool UnwrapYamlMapping(fkyaml::node& MappingNode, const FString* ClassName,
		FSGDynamicTextAssetBundleData& OutBundleData);

	/** Goes through a node that is not wrapped, to find structs and objects in it. Returns true if it changed. */
	static bool UnwrapYamlNode(fkyaml::node& Node, FSGDynamicTextAssetBundleData& OutBundleData)
	{
		bool bUnwrappedAny = false;
		if (Node.is_mapping())
		{
			const FString className = GetClassNameFromYamlNode(Node);
			bUnwrappedAny = UnwrapYamlMapping(Node, className.IsEmpty() ? nullptr : &className, OutBundleData);
		}
		else if (Node.is_sequence())
		{
			for (auto itr = Node.begin(); itr != Node.end(); ++itr)
			{
				bUnwrappedAny |= UnwrapYamlNode(*itr, OutBundleData);
			}
		}
		return bUnwrappedAny;
	}

	/**
	 * Collects the bundles of a mapping and of everything in it.
	 * Every wrapped property gets its plain value back, also when it has no valid path.
	 *
	 * @param MappingNode The mapping to change
	 * @param ClassName The class of the mapping, or null when it has none (a map). An empty name is a class too.
	 * @param OutBundleData The bundle data to populate
	 * @return True if at least one property was unwrapped
	 */
	static bool UnwrapYamlMapping(fkyaml::node& MappingNode, const FString* ClassName,
		FSGDynamicTextAssetBundleData& OutBundleData)
	{
		bool bUnwrappedAny = false;
		for (auto itr = MappingNode.begin(); itr != MappingNode.end(); ++itr)
		{
			const bool bIsProperty = ClassName && itr.key().is_string();
			if (bIsProperty && IsWrappedProperty(*itr))
			{
				const FString propertyName = ToFString(itr.key().get_value<std::string>());
				ExtractWrappedProperty(*itr, MakeQualifiedName(*ClassName, propertyName), OutBundleData);

				// The value is a part of the node that it replaces, so it needs its own copy first
				fkyaml::node plainValue = (*itr)[ToStdString(SGDTAPerPropertyExtenderKeys::KEY_VALUE)];
				*itr = plainValue;
				bUnwrappedAny = true;
			}
			else
			{
				bUnwrappedAny |= UnwrapYamlNode(*itr, OutBundleData);
			}
		}
		return bUnwrappedAny;
	}

	/** Returns the class name of the DTA from the file information, or an empty text when it has no type. */
	static FString GetRootClassName(const fkyaml::node& RootNode)
	{
		const std::string fileInfoKey = ToStdString(ISGDynamicTextAssetSerializer::KEY_FILE_INFORMATION);
		if (!RootNode.contains(fileInfoKey))
		{
			return FString();
		}

		const fkyaml::node& fileInfoNode = RootNode[fileInfoKey];
		const std::string typeKey = ToStdString(ISGDynamicTextAssetSerializer::KEY_TYPE);
		if (!fileInfoNode.is_mapping() || !fileInfoNode.contains(typeKey))
		{
			return FString();
		}

		const fkyaml::node& typeNode = fileInfoNode[typeKey];
		return typeNode.is_string() ? ResolveRootClassName(ToFString(typeNode.get_value<std::string>())) : FString();
	}
}

void USGDTAPerPropertyAssetBundleExtender::SerializeBundlesYaml(
	const FSGDynamicTextAssetBundleData& BundleData,
	FString& InOutContent) const
{
	using namespace SGDTAPerPropertyExtenderInternals;

	try
	{
		const std::string yamlStr = ToStdString(InOutContent);
		fkyaml::node rootNode = fkyaml::node::deserialize(yamlStr);

		if (!rootNode.is_mapping())
		{
			UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
				TEXT("USGDTAPerPropertyAssetBundleExtender::SerializeBundlesYaml: Root node is not a mapping"));
			return;
		}

		const std::string dataKey = ToStdString(ISGDynamicTextAssetSerializer::KEY_DATA);
		if (!rootNode.contains(dataKey))
		{
			UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
				TEXT("USGDTAPerPropertyAssetBundleExtender::SerializeBundlesYaml: No data section found"));
			return;
		}

		fkyaml::node& dataNode = rootNode[dataKey];
		if (!dataNode.is_mapping())
		{
			return;
		}

		// Build two-level lookup
		FClassPropertyBundlesMap classPropertyBundles = BuildPropertyToBundlesMap(BundleData);

		// Without a type in the file information, the names of the properties are the only hint
		FString rootClassName = SGDTAPerPropertyExtenderYaml::GetRootClassName(rootNode);
		if (rootClassName.IsEmpty())
		{
			TSet<FString> dataNames;
			for (auto itr = dataNode.begin(); itr != dataNode.end(); ++itr)
			{
				if (itr.key().is_string())
				{
					dataNames.Add(ToFString(itr.key().get_value<std::string>()));
				}
			}
			rootClassName = FindBestMatchingClassName(dataNames, classPropertyBundles);
		}

		// Wrap the bundled properties at all nesting levels
		FWrittenPathsMap writtenPaths;
		SGDTAPerPropertyExtenderYaml::WrapYamlMapping(dataNode, &rootClassName, classPropertyBundles, writtenPaths);
		WarnAboutMissedEntries(BundleData, writtenPaths);

		// Remove any existing root-level bundles key
		const std::string bundlesKey = ToStdString(ISGDynamicTextAssetSerializer::KEY_SGDT_ASSET_BUNDLES);
		if (rootNode.contains(bundlesKey))
		{
			rootNode.as_map().erase(bundlesKey);
		}

		const std::string outputStr = SGDTAYamlText::Write(MoveTemp(rootNode));
		InOutContent = ToFString(outputStr);
	}
	catch (const fkyaml::exception& e)
	{
		UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
			TEXT("USGDTAPerPropertyAssetBundleExtender::SerializeBundlesYaml: YAML error: %s"),
			*SGDTAPerPropertyExtenderInternals::ToFString(e.what()));
	}
	catch (const std::exception& e)
	{
		UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
			TEXT("USGDTAPerPropertyAssetBundleExtender::SerializeBundlesYaml: Error: %s"),
			*SGDTAPerPropertyExtenderInternals::ToFString(e.what()));
	}
}

bool USGDTAPerPropertyAssetBundleExtender::DeserializeBundlesYaml(
	FString& InOutContent,
	FSGDynamicTextAssetBundleData& OutBundleData) const
{
	using namespace SGDTAPerPropertyExtenderInternals;

	if (InOutContent.IsEmpty())
	{
		return false;
	}

	try
	{
		const std::string yamlStr = ToStdString(InOutContent);
		fkyaml::node rootNode = fkyaml::node::deserialize(yamlStr);

		if (!rootNode.is_mapping())
		{
			return false;
		}

		const std::string dataKey = ToStdString(ISGDynamicTextAssetSerializer::KEY_DATA);
		if (!rootNode.contains(dataKey))
		{
			return false;
		}

		fkyaml::node& dataNode = rootNode[dataKey];
		if (!dataNode.is_mapping())
		{
			return false;
		}

		// Extract the bundle data and unwrap the properties in a single pass
		const FString rootClassName = SGDTAPerPropertyExtenderYaml::GetRootClassName(rootNode);
		const bool bUnwrappedAny = SGDTAPerPropertyExtenderYaml::UnwrapYamlMapping(
			dataNode, &rootClassName, OutBundleData);

		// This does not depend on the bundles, because wrapped values can all be empty references
		if (bUnwrappedAny)
		{
			InOutContent = ToFString(SGDTAYamlText::Write(MoveTemp(rootNode)));
		}

		return OutBundleData.HasBundles();
	}
	catch (const fkyaml::exception& e)
	{
		UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
			TEXT("USGDTAPerPropertyAssetBundleExtender::DeserializeBundlesYaml: YAML error: %s"),
			*SGDTAPerPropertyExtenderInternals::ToFString(e.what()));
		return false;
	}
	catch (const std::exception& e)
	{
		UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
			TEXT("USGDTAPerPropertyAssetBundleExtender::DeserializeBundlesYaml: Error: %s"),
			*SGDTAPerPropertyExtenderInternals::ToFString(e.what()));
		return false;
	}
}
