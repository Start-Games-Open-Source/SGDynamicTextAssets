// Copyright Start Games, Inc. All Rights Reserved.

#include "Management/SGDTAProjectManifest.h"

#include "SGDTAEditorLogs.h"
#include "Management/SGDTAFileManager.h"
#include "Management/SGDTAManifestSavePolicy.h"
#include "Serialization/SGDTASerializer.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"

static const FString MANIFEST_SCHEMA_ID = TEXT("dta_project_manifest");

bool FSGDTAProjectManifest::SaveToFile(const FString& FilePath) const
{
	if (IsUnusable())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Verbose,
			TEXT("FSGDTAProjectManifest::SaveToFile: Not saved to %s, because the last load found the unusable file %s"),
			*FilePath, *UnusableFilePath);
		return false;
	}
	if (!FSGDTAManifestSavePolicy::CanSaveManifests())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Verbose,
			TEXT("FSGDTAProjectManifest::SaveToFile: Not saved to %s, because only an editor session saves manifests"), *FilePath);
		return false;
	}

	TSharedRef<FJsonObject> rootObject = MakeShared<FJsonObject>();
	rootObject->SetStringField(TEXT("schema"), MANIFEST_SCHEMA_ID);
	rootObject->SetNumberField(TEXT("organizationVersion"), OrganizationVersion);

	// Type manifests array
	TArray<TSharedPtr<FJsonValue>> typeManifestValues;
	for (const FString& path : TypeManifestRelativePaths)
	{
		typeManifestValues.Add(MakeShared<FJsonValueString>(path));
	}
	rootObject->SetArrayField(TEXT("typeManifests"), typeManifestValues);

	// Extender manifests array
	TArray<TSharedPtr<FJsonValue>> extenderManifestValues;
	for (const FString& path : ExtenderManifestRelativePaths)
	{
		extenderManifestValues.Add(MakeShared<FJsonValueString>(path));
	}
	rootObject->SetArrayField(TEXT("extenderManifests"), extenderManifestValues);

	// Format versions
	TSharedRef<FJsonObject> formatVersionsObject = MakeShared<FJsonObject>();
	for (const TPair<FSGDTASerializerFormat, FSGDTASerializerFormatVersionInfo>& pair : FormatVersionsBySerializerId)
	{
		const FSGDTASerializerFormatVersionInfo& info = pair.Value;
		TSharedRef<FJsonObject> serializerObject = MakeShared<FJsonObject>();

		serializerObject->SetStringField(TEXT("serializerName"), info.SerializerName);
		serializerObject->SetStringField(TEXT("fileExtension"), info.FileExtension);
		serializerObject->SetStringField(TEXT("currentSerializerVersion"), info.CurrentSerializerVersion.ToString());
		serializerObject->SetStringField(TEXT("highestFound"), info.HighestFound.ToString());
		serializerObject->SetStringField(TEXT("lowestFound"), info.LowestFound.ToString());
		serializerObject->SetNumberField(TEXT("totalFileCount"), info.TotalFileCount);

		TSharedRef<FJsonObject> countByVersionObject = MakeShared<FJsonObject>();
		for (const TPair<FString, int32>& versionPair : info.CountByVersion)
		{
			countByVersionObject->SetNumberField(versionPair.Key, versionPair.Value);
		}
		serializerObject->SetObjectField(TEXT("countByVersion"), countByVersionObject);

		formatVersionsObject->SetObjectField(pair.Key.ToString(), serializerObject);
	}
	rootObject->SetObjectField(TEXT("formatVersions"), formatVersionsObject);

	FString outputString;
	TSharedRef<TJsonWriter<>> writer = TJsonWriterFactory<>::Create(&outputString);
	if (!FJsonSerializer::Serialize(rootObject, writer))
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error,
			TEXT("FSGDTAProjectManifest::SaveToFile: Failed to serialize JSON"));
		return false;
	}

	// Ensure directory exists
	const FString directory = FPaths::GetPath(FilePath);
	IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
	if (!platformFile.DirectoryExists(*directory))
	{
		platformFile.CreateDirectoryTree(*directory);
	}

	if (!FFileHelper::SaveStringToFile(outputString, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Error,
			TEXT("FSGDTAProjectManifest::SaveToFile: Failed to write file: %s"), *FilePath);
		return false;
	}

	UE_LOG(LogSGDynamicTextAssetsEditor, Log,
		TEXT("FSGDTAProjectManifest: Saved to %s (orgVersion=%d, %d type manifests, %d extender manifests, %d serializers tracked)"),
		*FilePath, OrganizationVersion, TypeManifestRelativePaths.Num(),
		ExtenderManifestRelativePaths.Num(), FormatVersionsBySerializerId.Num());
	return true;
}

bool FSGDTAProjectManifest::LoadFromFile(const FString& FilePath)
{
	UnusableFilePath.Empty();

	if (!IFileManager::Get().FileExists(*FilePath))
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Verbose,
			TEXT("FSGDTAProjectManifest::LoadFromFile: File not found: %s"), *FilePath);
		return false;
	}

	// From here on the file exists, so a failure makes it unusable: a save would replace content that was not read
	const FString fullPath = FPaths::ConvertRelativePathToFull(FilePath);

	FString fileContents;
	if (!FFileHelper::LoadFileToString(fileContents, *FilePath))
	{
		Internal_MarkUnusable(fullPath, FString::Printf(TEXT("Failed to read %s"), *fullPath));
		return false;
	}

	TSharedPtr<FJsonObject> rootObject;
	TSharedRef<TJsonReader<>> reader = TJsonReaderFactory<>::Create(fileContents);
	if (!FJsonSerializer::Deserialize(reader, rootObject) || !rootObject.IsValid())
	{
		Internal_MarkUnusable(fullPath, FString::Printf(TEXT("Failed to parse JSON: %s"), *fullPath));
		return false;
	}

	// Validate schema
	FString schema;
	if (!rootObject->TryGetStringField(TEXT("schema"), schema) || schema != MANIFEST_SCHEMA_ID)
	{
		Internal_MarkUnusable(fullPath, FString::Printf(
			TEXT("Invalid or missing schema field in %s (got '%s')"), *fullPath, *schema));
		return false;
	}

	// Validate version. An older one loads, so that the caller can migrate it.
	int32 organizationVersion = 0;
	if (!rootObject->TryGetNumberField(TEXT("organizationVersion"), organizationVersion))
	{
		Internal_MarkUnusable(fullPath, FString::Printf(TEXT("No organizationVersion number in %s"), *fullPath));
		return false;
	}
	if (organizationVersion > CURRENT_ORGANIZATION_VERSION)
	{
		Internal_MarkUnusable(fullPath, FString::Printf(
			TEXT("Unsupported organizationVersion %d (max supported: %d) in %s, which a newer version of the plugin wrote"),
			organizationVersion, CURRENT_ORGANIZATION_VERSION, *fullPath));
		return false;
	}

	// Every version of the manifest has both lists, even when they are empty
	const TArray<TSharedPtr<FJsonValue>>* typeManifestsArray = nullptr;
	if (!rootObject->TryGetArrayField(TEXT("typeManifests"), typeManifestsArray))
	{
		Internal_MarkUnusable(fullPath, FString::Printf(TEXT("No typeManifests list in %s"), *fullPath));
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* extenderManifestsArray = nullptr;
	if (!rootObject->TryGetArrayField(TEXT("extenderManifests"), extenderManifestsArray))
	{
		Internal_MarkUnusable(fullPath, FString::Printf(TEXT("No extenderManifests list in %s"), *fullPath));
		return false;
	}

	OrganizationVersion = organizationVersion;

	// Type manifests
	TypeManifestRelativePaths.Empty();
	for (const TSharedPtr<FJsonValue>& value : *typeManifestsArray)
	{
		FString path;
		if (value->TryGetString(path))
		{
			TypeManifestRelativePaths.Add(MoveTemp(path));
		}
	}

	// Extender manifests
	ExtenderManifestRelativePaths.Empty();
	for (const TSharedPtr<FJsonValue>& value : *extenderManifestsArray)
	{
		FString path;
		if (value->TryGetString(path))
		{
			ExtenderManifestRelativePaths.Add(MoveTemp(path));
		}
	}

	// Format versions. Loaded aggregates carry no per-file identity, so any tracked contributions are dropped with them.
	FormatVersionsBySerializerId.Empty();
	ContributionsByFilePath.Empty();
	const TSharedPtr<FJsonObject>* formatVersionsPtr;
	if (rootObject->TryGetObjectField(TEXT("formatVersions"), formatVersionsPtr) && formatVersionsPtr->IsValid())
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& pair : (*formatVersionsPtr)->Values)
		{
			FSGDTASerializerFormat serializerFormat(static_cast<uint32>(FCString::Atoi(*pair.Key)));
			const TSharedPtr<FJsonObject>& serializerObject = pair.Value->AsObject();
			if (!serializerObject.IsValid())
			{
				continue;
			}

			FSGDTASerializerFormatVersionInfo info;
			info.SerializerFormat = serializerFormat;
			serializerObject->TryGetStringField(TEXT("serializerName"), info.SerializerName);
			serializerObject->TryGetStringField(TEXT("fileExtension"), info.FileExtension);

			FString versionStr;
			if (serializerObject->TryGetStringField(TEXT("currentSerializerVersion"), versionStr))
			{
				info.CurrentSerializerVersion = FSGDynamicTextAssetVersion::ParseFromString(versionStr);
			}
			if (serializerObject->TryGetStringField(TEXT("highestFound"), versionStr))
			{
				info.HighestFound = FSGDynamicTextAssetVersion::ParseFromString(versionStr);
			}
			if (serializerObject->TryGetStringField(TEXT("lowestFound"), versionStr))
			{
				info.LowestFound = FSGDynamicTextAssetVersion::ParseFromString(versionStr);
			}

			info.TotalFileCount = static_cast<int32>(serializerObject->GetNumberField(TEXT("totalFileCount")));

			const TSharedPtr<FJsonObject>* countByVersionPtr;
			if (serializerObject->TryGetObjectField(TEXT("countByVersion"), countByVersionPtr) && countByVersionPtr->IsValid())
			{
				for (const TPair<FString, TSharedPtr<FJsonValue>>& countPair : (*countByVersionPtr)->Values)
				{
					info.CountByVersion.Add(countPair.Key, static_cast<int32>(countPair.Value->AsNumber()));
				}
			}

			FormatVersionsBySerializerId.Add(serializerFormat, MoveTemp(info));
		}
	}

	bIsLoaded = true;
	bFormatVersionsDirty = false;

	UE_LOG(LogSGDynamicTextAssetsEditor, Log,
		TEXT("FSGDTAProjectManifest: Loaded from %s (orgVersion=%d, %d type manifests, %d extender manifests, %d serializers tracked)"),
		*FilePath, OrganizationVersion, TypeManifestRelativePaths.Num(),
		ExtenderManifestRelativePaths.Num(), FormatVersionsBySerializerId.Num());
	return true;
}

FString FSGDTAProjectManifest::GetDefaultManifestPath()
{
	return FPaths::Combine(FSGDynamicTextAssetFileManager::GetInternalFilesRootPath(), TEXT("ProjectManifest.json"));
}

int32 FSGDTAProjectManifest::GetOrganizationVersion() const
{
	return OrganizationVersion;
}

void FSGDTAProjectManifest::SetOrganizationVersion(int32 InVersion)
{
	OrganizationVersion = InVersion;
}

bool FSGDTAProjectManifest::IsCurrentVersion() const
{
	return OrganizationVersion == CURRENT_ORGANIZATION_VERSION;
}

bool FSGDTAProjectManifest::IsLoaded() const
{
	return bIsLoaded;
}

bool FSGDTAProjectManifest::IsUnusable() const
{
	return !UnusableFilePath.IsEmpty();
}

void FSGDTAProjectManifest::Internal_MarkUnusable(const FString& FilePath, const FString& Reason)
{
	UnusableFilePath = FilePath;

	UE_LOG(LogSGDynamicTextAssetsEditor, Error,
		TEXT("FSGDTAProjectManifest::LoadFromFile: %s. The plugin does not write to this file until it is repaired. Repair the file or restore it from source control, then restart the editor."),
		*Reason);
}

const TArray<FString>& FSGDTAProjectManifest::GetTypeManifestPaths() const
{
	return TypeManifestRelativePaths;
}

void FSGDTAProjectManifest::SetTypeManifestPaths(const TArray<FString>& InPaths)
{
	TypeManifestRelativePaths = InPaths;
}

const TArray<FString>& FSGDTAProjectManifest::GetExtenderManifestPaths() const
{
	return ExtenderManifestRelativePaths;
}

void FSGDTAProjectManifest::SetExtenderManifestPaths(const TArray<FString>& InPaths)
{
	ExtenderManifestRelativePaths = InPaths;
}

FString FSGDTAProjectManifest::ResolveRelativePath(const FString& RelativePath)
{
	return FPaths::Combine(FSGDynamicTextAssetFileManager::GetInternalFilesRootPath(), RelativePath);
}

FString FSGDTAProjectManifest::MakeRelativePath(const FString& AbsolutePath)
{
	FString relativePath = AbsolutePath;
	FString basePath = FSGDynamicTextAssetFileManager::GetInternalFilesRootPath() / TEXT("");
	FPaths::MakePathRelativeTo(relativePath, *basePath);
	return relativePath;
}

void FSGDTAProjectManifest::RecordFileVersion(const FString& FilePath, const FSGDTASerializerFormat& SerializerFormat, const FSGDynamicTextAssetVersion& FileFormatVersion)
{
	RecordFileVersionIfChanged(FilePath, SerializerFormat, FileFormatVersion);
}

bool FSGDTAProjectManifest::RecordFileVersionIfChanged(const FString& FilePath, const FSGDTASerializerFormat& SerializerFormat, const FSGDynamicTextAssetVersion& FileFormatVersion)
{
	if (!SerializerFormat.IsValid())
	{
		return false;
	}
	if (FilePath.IsEmpty())
	{
		UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
			TEXT("FSGDTAProjectManifest::RecordFileVersion: Empty FilePath for Format(%s) Version(%s); contribution not recorded"),
			*SerializerFormat.ToString(), *FileFormatVersion.ToString());
		return false;
	}

	const FTrackedFilePathKey pathKey(NormalizeTrackedFilePath(FilePath));

	if (FSGDTAFileVersionContribution* existing = ContributionsByFilePath.Find(pathKey))
	{
		// Identical contribution: leave the aggregates (and their map order) untouched so the
		// saved manifest stays byte-identical
		if (existing->SerializerFormat == SerializerFormat 
			&& existing->FileFormatVersion == FileFormatVersion)
		{
			return false;
		}

		Internal_RemoveContribution(*existing);
		existing->SerializerFormat = SerializerFormat;
		existing->FileFormatVersion = FileFormatVersion;
	}
	else
	{
		ContributionsByFilePath.Add(pathKey, { SerializerFormat, FileFormatVersion });
	}

	Internal_AddContribution(SerializerFormat, FileFormatVersion);
	return true;
}

void FSGDTAProjectManifest::RecordFileVersion(const FSGDTASerializerFormat& SerializerFormat, const FSGDynamicTextAssetVersion& FileFormatVersion)
{
	if (!SerializerFormat.IsValid())
	{
		return;
	}

	Internal_AddContribution(SerializerFormat, FileFormatVersion);
}

FString FSGDTAProjectManifest::NormalizeTrackedFilePath(const FString& FilePath)
{
	FString fullPath = FPaths::ConvertRelativePathToFull(FilePath);
	FPaths::NormalizeFilename(fullPath);
	const bool bNetworkPath = fullPath.StartsWith(TEXT("//"));
	FPaths::RemoveDuplicateSlashes(fullPath);
	if (bNetworkPath)
	{
		fullPath.InsertAt(0, TEXT('/'));
	}
#if PLATFORM_WINDOWS
	// Match FPaths::IsSamePath: Windows paths compare without case sensitivity.
	fullPath.ToLowerInline();
#endif
	return fullPath;
}

bool FSGDTAProjectManifest::RenameTrackedFile(const FString& OldFilePath, const FString& NewFilePath)
{
	if (OldFilePath.IsEmpty() || NewFilePath.IsEmpty())
	{
		return false;
	}

	const FTrackedFilePathKey oldKey(NormalizeTrackedFilePath(OldFilePath));
	const FTrackedFilePathKey newKey(NormalizeTrackedFilePath(NewFilePath));

	// Canonical keys follow FPaths::IsSamePath case rules, so an equivalent path maps to the same entry.
	if (oldKey == newKey)
	{
		return ContributionsByFilePath.Contains(oldKey);
	}

	FSGDTAFileVersionContribution contribution;
	if (!ContributionsByFilePath.RemoveAndCopyValue(oldKey, contribution))
	{
		return false;
	}

	if (ContributionsByFilePath.Contains(newKey))
	{
		Internal_RemoveContribution(contribution);
	}
	else
	{
		ContributionsByFilePath.Add(newKey, contribution);
	}

	return true;
}

bool FSGDTAProjectManifest::RemoveTrackedFile(const FString& FilePath)
{
	if (FilePath.IsEmpty())
	{
		return false;
	}

	const FTrackedFilePathKey pathKey(NormalizeTrackedFilePath(FilePath));
	FSGDTAFileVersionContribution contribution;
	if (!ContributionsByFilePath.RemoveAndCopyValue(pathKey, contribution))
	{
		return false;
	}

	Internal_RemoveContribution(contribution);
	return true;
}

void FSGDTAProjectManifest::Internal_AddContribution(const FSGDTASerializerFormat& SerializerFormat, const FSGDynamicTextAssetVersion& FileFormatVersion)
{
	FSGDTASerializerFormatVersionInfo& info = FormatVersionsBySerializerId.FindOrAdd(SerializerFormat);

	// Initialize if new entry
	if (!info.SerializerFormat.IsValid())
	{
		info.SerializerFormat = SerializerFormat;

		// Populate serializer metadata from registered serializer
		TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForFormat(SerializerFormat);
		if (serializer.IsValid())
		{
			info.SerializerName = serializer->GetFormatName_String();
			info.FileExtension = serializer->GetFileExtension();
			info.CurrentSerializerVersion = serializer->GetFileFormatVersion();
		}

		info.HighestFound = FileFormatVersion;
		info.LowestFound = FileFormatVersion;
	}
	else
	{
		// Update highest/lowest
		if (FileFormatVersion > info.HighestFound)
		{
			info.HighestFound = FileFormatVersion;
		}
		if (FileFormatVersion < info.LowestFound)
		{
			info.LowestFound = FileFormatVersion;
		}
	}

	info.TotalFileCount++;

	const FString versionKey = FileFormatVersion.ToString();
	int32& count = info.CountByVersion.FindOrAdd(versionKey);
	count++;
}

void FSGDTAProjectManifest::Internal_RemoveContribution(const FSGDTAFileVersionContribution& Contribution)
{
	FSGDTASerializerFormatVersionInfo* info = FormatVersionsBySerializerId.Find(Contribution.SerializerFormat);
	if (!info)
	{
		return;
	}

	const FString versionKey = Contribution.FileFormatVersion.ToString();
	int32* count = info->CountByVersion.Find(versionKey);
	if (ensureMsgf(count, TEXT("FSGDTAProjectManifest::Internal_RemoveContribution: Missing bucket Version(%s) for a tracked contribution"), *versionKey))
	{
		(*count)--;
		if (*count <= 0)
		{
			info->CountByVersion.Remove(versionKey);
		}
	}

	info->TotalFileCount = FMath::Max(0, info->TotalFileCount - 1);

	if (info->TotalFileCount == 0 || info->CountByVersion.IsEmpty())
	{
		FormatVersionsBySerializerId.Remove(Contribution.SerializerFormat);
		return;
	}

	Internal_RecomputeVersionBounds(*info);
}

void FSGDTAProjectManifest::Internal_RecomputeVersionBounds(FSGDTASerializerFormatVersionInfo& Info)
{
	bool bHasBounds = false;
	for (const TPair<FString, int32>& pair : Info.CountByVersion)
	{
		const FSGDynamicTextAssetVersion version = FSGDynamicTextAssetVersion::ParseFromString(pair.Key);
		if (!bHasBounds)
		{
			Info.HighestFound = version;
			Info.LowestFound = version;
			bHasBounds = true;
			continue;
		}
		if (version > Info.HighestFound)
		{
			Info.HighestFound = version;
		}
		if (version < Info.LowestFound)
		{
			Info.LowestFound = version;
		}
	}
}

void FSGDTAProjectManifest::PopulateCurrentSerializerVersions()
{
	for (TPair<FSGDTASerializerFormat, FSGDTASerializerFormatVersionInfo>& pair : FormatVersionsBySerializerId)
	{
		TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FSGDynamicTextAssetFileManager::FindSerializerForFormat(pair.Key);
		if (serializer.IsValid())
		{
			pair.Value.CurrentSerializerVersion = serializer->GetFileFormatVersion();
			pair.Value.SerializerName = serializer->GetFormatName_String();
			pair.Value.FileExtension = serializer->GetFileExtension();
		}
	}
}

const FSGDTASerializerFormatVersionInfo* FSGDTAProjectManifest::GetInfoForSerializer(const FSGDTASerializerFormat& SerializerFormat) const
{
	return FormatVersionsBySerializerId.Find(SerializerFormat);
}

const TMap<FSGDTASerializerFormat, FSGDTASerializerFormatVersionInfo>& FSGDTAProjectManifest::GetAllFormatVersions() const
{
	return FormatVersionsBySerializerId;
}

void FSGDTAProjectManifest::ResetFormatVersionData()
{
	FormatVersionsBySerializerId.Empty();
	ContributionsByFilePath.Empty();
	bFormatVersionsDirty = true;
}

void FSGDTAProjectManifest::MarkFormatVersionsDirty()
{
	bFormatVersionsDirty = true;
}

bool FSGDTAProjectManifest::FormatVersionsNeedScan() const
{
	return !bIsLoaded || bFormatVersionsDirty;
}
