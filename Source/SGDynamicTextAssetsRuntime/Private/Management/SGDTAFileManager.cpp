// Copyright Start Games, Inc. All Rights Reserved.

#include "Management/SGDTAFileManager.h"

#include "Statics/SGDTAConstants.h"
#include "SGDynamicTextAssetLogs.h"
#include "Core/SGDynamicTextAsset.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "UObject/UObjectIterator.h"
#include "UObject/Package.h"
#include "Management/SGDTACookManifest.h"
#include "Management/SGDTASCCBridge.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "Management/SGDynamicTextAssetFileInfo.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"

// Direct JSON includes are intentional for ExtractFileInfoFromFile fallback paths only.
// These are last-resort parsers for files whose registered serializer is no longer available.
// All other JSON operations are routed through ISGDynamicTextAssetSerializer::UpdateFieldsInPlace
// or ISGDynamicTextAssetSerializer::ExtractFileInfo on the registered serializer instance.
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/SGDTABinarySerializer.h"
#include "Serialization/SGDTAJsonSerializer.h"
#include "Serialization/SGDTASerializer.h"

const FString FSGDynamicTextAssetFileManager::DEFAULT_RELATIVE_ROOT_PATH = TEXT("SGDynamicTextAssets");

FSGDataGenerateDefaultContentDelegate FSGDynamicTextAssetFileManager::ON_GENERATE_DEFAULT_CONTENT;

ISGDTASourceControlBridge* FSGDynamicTextAssetFileManager::SOURCE_CONTROL_BRIDGE = nullptr;

FOnDTAFileChanged FSGDynamicTextAssetFileManager::ON_FILE_CHANGED;

TMap<FString, TSharedRef<ISGDynamicTextAssetSerializer>> FSGDynamicTextAssetFileManager::REGISTERED_SERIALIZERS;
TMap<FSGDTASerializerFormat, TSharedRef<ISGDynamicTextAssetSerializer>> FSGDynamicTextAssetFileManager::REGISTERED_SERIALIZERS_BY_FORMAT;

FString FSGDynamicTextAssetFileManager::GetDynamicTextAssetsRootPath()
{
    return FPaths::Combine(FPaths::ProjectContentDir(), GetDynamicTextAssetsRelativeRootPath());
}

FString FSGDynamicTextAssetFileManager::GetDynamicTextAssetsRelativeRootPath()
{
    return DEFAULT_RELATIVE_ROOT_PATH;
}

FString FSGDynamicTextAssetFileManager::GetFolderPathForClass(const UClass* DynamicTextAssetClass)
{
    if (!DynamicTextAssetClass)
    {
        return GetDynamicTextAssetsRootPath();
    }

    return FPaths::Combine(GetDynamicTextAssetsRootPath(), BuildClassHierarchyPath(DynamicTextAssetClass));
}

FString FSGDynamicTextAssetFileManager::GetRelativeFolderPathForClass(const UClass* DynamicTextAssetClass)
{
    if (!DynamicTextAssetClass)
    {
        return GetDynamicTextAssetsRelativeRootPath();
    }

    return FPaths::Combine(GetDynamicTextAssetsRelativeRootPath(), BuildClassHierarchyPath(DynamicTextAssetClass));
}

FString FSGDynamicTextAssetFileManager::BuildFilePath(const UClass* DynamicTextAssetClass, const FString& UserFacingId, const FString& Extension)
{
    const FString sanitizedId = SanitizeUserFacingId(UserFacingId);
    const FString folderPath = GetFolderPathForClass(DynamicTextAssetClass);

    return FPaths::Combine(folderPath, sanitizedId + Extension);
}

FString FSGDynamicTextAssetFileManager::BuildRelativeFilePath(const UClass* DynamicTextAssetClass, const FString& UserFacingId, const FString& Extension)
{
    const FString sanitizedId = SanitizeUserFacingId(UserFacingId);
    const FString folderPath = GetRelativeFolderPathForClass(DynamicTextAssetClass);

    return FPaths::Combine(folderPath, sanitizedId + Extension);
}

void FSGDynamicTextAssetFileManager::FindAllFilesForClass(const UClass* DynamicTextAssetClass, TArray<FString>& OutFilePaths, bool bIncludeSubclasses)
{
    OutFilePaths.Reset();

    if (!DynamicTextAssetClass)
    {
        return;
    }

    // Cooked builds: query manifest for matching class names
    if (ShouldUseCookedDirectory())
    {
        FindCookedFilesForClass(DynamicTextAssetClass, GetCookManifest(),
            GetCookedDynamicTextAssetsRootPath(), OutFilePaths, bIncludeSubclasses);
        return;
    }

    // Editor: folder scan (recursive includes subclass folders, non-recursive excludes them)
    const FString folderPath = GetFolderPathForClass(DynamicTextAssetClass);

    IFileManager& fileManager = IFileManager::Get();

    // Find registered extension files
    TArray<FString> extensions;
    GetAllRegisteredExtensions(extensions);
    for (const FString& ext : extensions)
    {
        TArray<FString> extFiles;
        if (bIncludeSubclasses)
        {
            fileManager.FindFilesRecursive(extFiles, *folderPath, *(TEXT("*") + ext), true, false);
        }
        else
        {
            fileManager.FindFiles(extFiles, *(folderPath / TEXT("*") + ext), true, false);
            // FindFiles returns filenames only, convert to full paths
            for (FString& fileName : extFiles)
            {
                fileName = folderPath / fileName;
            }
        }
        OutFilePaths.Append(extFiles);
    }

    // Find binary files
    TArray<FString> binaryFiles;
    if (bIncludeSubclasses)
    {
        fileManager.FindFilesRecursive(binaryFiles, *folderPath, *(TEXT("*") + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION), true, false);
    }
    else
    {
        fileManager.FindFiles(binaryFiles, *(folderPath / TEXT("*") + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION), true, false);
        // FindFiles returns filenames only, convert to full paths
        for (FString& fileName : binaryFiles)
        {
            fileName = folderPath / fileName;
        }
    }
    OutFilePaths.Append(binaryFiles);
}

void FSGDynamicTextAssetFileManager::FindCookedFilesForClass(const UClass* DynamicTextAssetClass,
    const FSGDynamicTextAssetCookManifest* CookManifest, const FString& CookedRootPath,
    TArray<FString>& OutFilePaths, bool bIncludeSubclasses)
{
    OutFilePaths.Reset();

    if (DynamicTextAssetClass == nullptr)
    {
        return;
    }

    if (CookManifest == nullptr || !CookManifest->IsLoaded())
    {
        TArray<FString> cookedBinaryPaths;
        FindCookedBinaryFilesInDirectory(CookedRootPath, cookedBinaryPaths);
        if (!cookedBinaryPaths.IsEmpty())
        {
            const FString manifestPath = FPaths::Combine(CookedRootPath, TEXT("_Generated"),
                FSGDynamicTextAssetCookManifest::MANIFEST_FILENAME);
            UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
                TEXT("FSGDynamicTextAssetFileManager::FindCookedFilesForClass: CookManifest unavailable for Class(%s); cooked binaries exist and manifest path is '%s'"),
                *GetNameSafe(DynamicTextAssetClass), *manifestPath);
        }
        return;
    }

    TArray<FString> classNames;
    classNames.Add(GetNameSafe(DynamicTextAssetClass));

    if (bIncludeSubclasses)
    {
        for (TObjectIterator<UClass> itr; itr; ++itr)
        {
            if (itr->IsChildOf(DynamicTextAssetClass) && *itr != DynamicTextAssetClass)
            {
                classNames.Add(GetNameSafe(*itr));
            }
        }
    }

    for (const FString& className : classNames)
    {
        TArray<const FSGDynamicTextAssetCookManifestEntry*> entries;
        CookManifest->FindByClassName(className, entries);

        for (const FSGDynamicTextAssetCookManifestEntry* entry : entries)
        {
            const FString binaryPath = FPaths::Combine(CookedRootPath,
                entry->Id.ToString() + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
            if (FileExists(binaryPath))
            {
                OutFilePaths.Add(binaryPath);
            }
        }
    }
}

void FSGDynamicTextAssetFileManager::FindCookedBinaryFilesInDirectory(const FString& CookedRootPath, TArray<FString>& OutFilePaths)
{
    OutFilePaths.Reset();

    if (CookedRootPath.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Warning, TEXT("FSGDynamicTextAssetFileManager::FindCookedBinaryFilesInDirectory: CookedRootPath is empty"));
        return;
    }

    TArray<FString> fileNames;
    IFileManager::Get().FindFiles(fileNames, *(CookedRootPath / TEXT("*") + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION), true, false);

    for (const FString& fileName : fileNames)
    {
        OutFilePaths.Add(FPaths::ConvertRelativePathToFull(FPaths::Combine(CookedRootPath, fileName)));
    }
}

void FSGDynamicTextAssetFileManager::FindAllDynamicTextAssetFiles(TArray<FString>& OutFilePaths)
{
    OutFilePaths.Reset();

    // Cooked builds: flat scan of cooked directory for .dta.bin files
    if (ShouldUseCookedDirectory())
    {
        FindCookedBinaryFilesInDirectory(GetCookedDynamicTextAssetsRootPath(), OutFilePaths);
        return;
    }

    // Editor: recursive scan of source directory for JSON + binary
    const FString rootPath = GetDynamicTextAssetsRootPath();
    IFileManager& fileManager = IFileManager::Get();

    // Find registered extension files
    TArray<FString> extensions;
    GetAllRegisteredExtensions(extensions);

    UE_LOG(LogSGDynamicTextAssetsRuntime, Verbose, TEXT("FSGDynamicTextAssetFileManager::FindAllDynamicTextAssetFiles: Scanning RootPath(%s) with %d registered extension(s)"), *rootPath, extensions.Num());
    for (const FString& ext : extensions)
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Verbose, TEXT("  Registered extension: %s"), *ext);
    }

    for (const FString& ext : extensions)
    {
        TArray<FString> extFiles;
        fileManager.FindFilesRecursive(extFiles, *rootPath, *(TEXT("*") + ext), true, false);
        OutFilePaths.Append(extFiles);
    }

    TArray<FString> binaryFiles;
    fileManager.FindFilesRecursive(binaryFiles, *rootPath, *(TEXT("*") + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION), true, false);
    OutFilePaths.Append(binaryFiles);

    UE_LOG(LogSGDynamicTextAssetsRuntime, Verbose, TEXT("FindAllDynamicTextAssetFiles: Found %d total file(s)"), OutFilePaths.Num());
}

FString FSGDynamicTextAssetFileManager::ExtractUserFacingIdFromPath(const FString& FilePath)
{
    FString filename = FPaths::GetCleanFilename(FilePath);

    // Remove .dta.bin explicitly if it's the cooked format
    if (filename.EndsWith(SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION))
    {
        filename.LeftChopInline(SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION.Len());
        return filename;
    }

    // Remove registered extensions
    FString extension = GetSupportedExtensionForFile(FilePath);
    if (!extension.IsEmpty() && filename.EndsWith(extension))
    {
        filename.LeftChopInline(extension.Len());
    }

    return filename;
}

bool FSGDynamicTextAssetFileManager::IsDynamicTextAssetFile(const FString& FilePath)
{
    if (FilePath.EndsWith(SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION))
    {
        return true;
    }
    
    return !GetSupportedExtensionForFile(FilePath).IsEmpty();
}

FString FSGDynamicTextAssetFileManager::SanitizeUserFacingId(const FString& UserFacingId)
{
    FString result = UserFacingId;

    // Replace spaces with underscores
    result.ReplaceInline(TEXT(" "), TEXT("_"));

    // Remove invalid filename characters
    result.ReplaceInline(TEXT("/"), TEXT("_"));
    result.ReplaceInline(TEXT("\\"), TEXT("_"));
    result.ReplaceInline(TEXT(":"), TEXT("_"));
    result.ReplaceInline(TEXT("*"), TEXT("_"));
    result.ReplaceInline(TEXT("?"), TEXT("_"));
    result.ReplaceInline(TEXT("\""), TEXT("_"));
    result.ReplaceInline(TEXT("<"), TEXT("_"));
    result.ReplaceInline(TEXT(">"), TEXT("_"));
    result.ReplaceInline(TEXT("|"), TEXT("_"));

    return result;
}

FSGDynamicTextAssetFileInfo FSGDynamicTextAssetFileManager::ExtractFileInfoFromFile(const FString& FilePath)
{
    return ExtractFileInfoFromFileInternal(FilePath, true);
}

FSGDynamicTextAssetFileInfo FSGDynamicTextAssetFileManager::TryExtractFileInfoFromFile(const FString& FilePath)
{
    return ExtractFileInfoFromFileInternal(FilePath, false);
}

FSGDynamicTextAssetFileInfo FSGDynamicTextAssetFileManager::ExtractFileInfoFromFileInternal(const FString& FilePath, bool bLogReadErrors)
{
    FSGDynamicTextAssetFileInfo fileInfo;

    if (FilePath.IsEmpty() || !IsDynamicTextAssetFile(FilePath))
    {
        return fileInfo;
    }

    // The project manifest tracks source serializer formats, not cooked binary output.
    // The binary parser logs Error for malformed headers, so leave those files untracked here.
    if (!bLogReadErrors && FilePath.EndsWith(SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION))
    {
        return fileInfo;
    }

    // Binary files: extract ID from header without decompression
    if (FilePath.EndsWith(SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION))
    {
        TArray<uint8> binaryData;
        if (!FSGDynamicTextAssetBinarySerializer::ReadBinaryFile(FilePath, binaryData))
        {
            UE_LOG(LogSGDynamicTextAssetsRuntime, Warning, TEXT("Failed to read binary file at FilePath(%s)"), *FilePath);
            return fileInfo;
        }

        // Read header (80 bytes, no decompression)
        FSGDTABinaryHeader header;
        if (!FSGDynamicTextAssetBinarySerializer::ReadHeader(binaryData, header))
        {
            UE_LOG(LogSGDynamicTextAssetsRuntime, Warning, TEXT("Failed to read header from binary file at FilePath(%s)"), *FilePath);
            return fileInfo;
        }

        fileInfo.Id = header.Guid;

        // Extract AssetTypeId directly from header (no decompression needed)
        if (header.HasAssetTypeGuid())
        {
            fileInfo.AssetTypeId = FSGDynamicTextAssetTypeId::FromGuid(header.AssetTypeGuid);
        }

        // In cooked builds, look up ClassName + UserFacingId from manifest (no decompression)
        if (ShouldUseCookedDirectory())
        {
            const FSGDynamicTextAssetCookManifest* manifest = GetCookManifest();
            if (manifest != nullptr)
            {
                const FSGDynamicTextAssetCookManifestEntry* entry = manifest->FindById(fileInfo.Id);
                if (entry != nullptr)
                {
                    fileInfo.ClassName = entry->ClassName;
                    fileInfo.UserFacingId = entry->UserFacingId;

                    // If AssetTypeId not available from header, derive from ClassName via registry
                    if (!fileInfo.AssetTypeId.IsValid())
                    {
                        if (const USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
                        {
                            if (const UClass* resolvedClass = FindFirstObject<UClass>(*entry->ClassName, EFindFirstObjectOptions::EnsureIfAmbiguous))
                            {
                                fileInfo.AssetTypeId = registry->GetTypeIdForClass(resolvedClass);
                            }
                        }
                    }

                    fileInfo.bIsValid = fileInfo.Id.IsValid();
                    return fileInfo;
                }
            }
        }

        // Fallback: decompress payload and route to the registered serializer via format
        FString payloadString;
        FSGDTASerializerFormat payloadFormat;
        if (FSGDynamicTextAssetBinarySerializer::BinaryToString(binaryData, payloadString, payloadFormat))
        {
            TSharedPtr<ISGDynamicTextAssetSerializer> payloadSerializer;
            if (payloadFormat.IsValid())
            {
                payloadSerializer = FindSerializerForFormat(payloadFormat);
            }

            if (payloadSerializer.IsValid())
            {
                FSGDynamicTextAssetFileInfo extractedFileInfo;
                if (payloadSerializer->ExtractFileInfo(payloadString, extractedFileInfo))
                {
                    fileInfo.Id = extractedFileInfo.Id;
                    fileInfo.ClassName = extractedFileInfo.ClassName;
                    fileInfo.UserFacingId = extractedFileInfo.UserFacingId;
                    fileInfo.AssetTypeId = extractedFileInfo.AssetTypeId;
                    fileInfo.Version = extractedFileInfo.Version;
                    fileInfo.FileFormatVersion = extractedFileInfo.FileFormatVersion;
                }
            }
            else
            {
                // This is an intentional fallback, the binary file's SerializerTypeId does not match any
                // currently registered serializer (Ex: the serializer plugin was unloaded or removed).
                // No ISGDynamicTextAssetSerializer instance exists to delegate to, so we
                // attempt a raw JSON parse as a last resort for metadata recovery.
                TSharedPtr<FJsonObject> jsonObject;
                TSharedRef<TJsonReader<>> reader = TJsonReaderFactory<>::Create(payloadString);
                if (FJsonSerializer::Deserialize(reader, jsonObject) && jsonObject.IsValid())
                {
                    jsonObject->TryGetStringField(TEXT("$type"), fileInfo.ClassName);
                    jsonObject->TryGetStringField(ISGDynamicTextAssetSerializer::KEY_USER_FACING_ID, fileInfo.UserFacingId);
                }
            }
        }

        if (fileInfo.UserFacingId.IsEmpty())
        {
            fileInfo.UserFacingId = ExtractUserFacingIdFromPath(FilePath);
        }

        fileInfo.bIsValid = fileInfo.Id.IsValid();
        return fileInfo;
    }

    // Non-binary files: dispatch through serializer registry
    FString fileContents;
    if (bLogReadErrors)
    {
        if (!ReadRawFileContents(FilePath, fileContents))
        {
            return fileInfo;
        }
    }
    else if (!FFileHelper::LoadFileToString(fileContents, *FilePath))
    {
        return fileInfo;
    }

    // Try registry dispatch first
    TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FindSerializerForFile(FilePath);
    if (serializer.IsValid())
    {
        FSGDynamicTextAssetFileInfo extractedFileInfo;
        if (serializer->ExtractFileInfo(fileContents, extractedFileInfo))
        {
            fileInfo = extractedFileInfo;

            if (fileInfo.UserFacingId.IsEmpty())
            {
                fileInfo.UserFacingId = ExtractUserFacingIdFromPath(FilePath);
            }

            fileInfo.SerializerFormat = serializer->GetSerializerFormat();
            fileInfo.bIsValid = fileInfo.Id.IsValid();
            return fileInfo;
        }
    }

    // Another intentional fallback, the file's extension does not match any registered serializer
    // (Ex: a serializer plugin was unloaded, or the file uses an unrecognized format).
    // No ISGDynamicTextAssetSerializer instance exists to delegate to, so we attempt a raw JSON
    // parse as a last resort for metadata recovery.
    // This path is never taken for correctly configured projects where all serializers are registered at startup.
    TSharedPtr<FJsonObject> jsonObject;
    TSharedRef<TJsonReader<>> reader = TJsonReaderFactory<>::Create(fileContents);
    if (!FJsonSerializer::Deserialize(reader, jsonObject) || !jsonObject.IsValid())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Warning, TEXT("Failed to parse JSON from FilePath(%s)"), *FilePath);
        return fileInfo;
    }

    fileInfo.SerializerFormat = FSGDynamicTextAssetJsonSerializer::FORMAT;

    // Extract ID (serializer writes "$id")
    FString idString;
    if (jsonObject->TryGetStringField(ISGDynamicTextAssetSerializer::KEY_ID, idString))
    {
        fileInfo.Id.ParseString(idString);
    }

    // Extract UserFacingId from JSON, fall back to filename
    jsonObject->TryGetStringField(ISGDynamicTextAssetSerializer::KEY_USER_FACING_ID, fileInfo.UserFacingId);

    if (fileInfo.UserFacingId.IsEmpty())
    {
        fileInfo.UserFacingId = ExtractUserFacingIdFromPath(FilePath);
    }

    // Extract ClassName (serializer writes "$type")
    jsonObject->TryGetStringField(TEXT("$type"), fileInfo.ClassName);

    fileInfo.bIsValid = fileInfo.Id.IsValid();
    return fileInfo;
}

bool FSGDynamicTextAssetFileManager::EnsureFolderExistsForClass(const UClass* DynamicTextAssetClass)
{
    const FString folderPath = GetFolderPathForClass(DynamicTextAssetClass);

    IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();

    if (platformFile.DirectoryExists(*folderPath))
    {
        return true;
    }

    return platformFile.CreateDirectoryTree(*folderPath);
}

FString FSGDynamicTextAssetFileManager::BuildClassHierarchyPath(const UClass* DynamicTextAssetClass)
{
    if (!DynamicTextAssetClass)
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("Inputted NULL DynamicTextAssetClass"));
        return FString();
    }
    if (!DynamicTextAssetClass->ImplementsInterface(USGDynamicTextAssetProvider::StaticClass()))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("DynamicTextAssetClass(%s) does not implement ISGDynamicTextAssetProvider interface"), *GetNameSafe(DynamicTextAssetClass));
        return FString();
    }

    // Registry may be nullptr during early startup or shutdown
    const USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get();

    // Build path from class hierarchy, excluding USGDynamicTextAsset itself
    // Each segment is formatted as {StrippedClassName}_{TypeId} when a valid TypeId is available
    TArray<FString> pathParts;
    const UClass* currentClass = DynamicTextAssetClass;

    while (currentClass && currentClass != USGDynamicTextAsset::StaticClass())
    {
        FString folderName = StripClassPrefix(GetNameSafe(currentClass));

        // Append TypeId suffix when registry is available and the class has a valid TypeId
        if (registry)
        {
            const FSGDynamicTextAssetTypeId typeId = registry->GetTypeIdForClass(currentClass);
            if (typeId.IsValid())
            {
                folderName += TEXT("_") + typeId.ToString();
            }
        }

        pathParts.Insert(folderName, 0);
        currentClass = currentClass->GetSuperClass();
    }

    return FString::Join(pathParts, TEXT("/"));
}

FString FSGDynamicTextAssetFileManager::StripClassPrefix(const FString& ClassName)
{
    // Standard Unreal Engine type prefixes to strip
    // U = UObject, A = Actor, F = Struct (shouldn't appear but handle it)
    if (ClassName.Len() > 1)
    {
        const TCHAR firstChar = ClassName[0];
        const TCHAR secondChar = ClassName[1];

        // Check if first char is a prefix and second char is uppercase (indicating it's a prefix, not part of name)
        if ((firstChar == TEXT('U') || firstChar == TEXT('A') || firstChar == TEXT('F')) && FChar::IsUpper(secondChar))
        {
            return ClassName.RightChop(1);
        }
    }

    return ClassName;
}

bool FSGDynamicTextAssetFileManager::ReadRawFileContents(const FString& FilePath, FString& OutContents,
    FSGDTASerializerFormat* OutSerializerFormat /*= nullptr*/)
{
    OutContents.Empty();
    if (OutSerializerFormat)
    {
        *OutSerializerFormat = FSGDTASerializerFormat();
    }

    if (FilePath.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::ReadRawFileContents: Inputted EMPTY FilePath"));
        return false;
    }

    // Binary files require decompression before returning the payload string.
    // The format stored in the binary header identifies which deserializer
    // to use. Pass it to FindSerializerForFormat() after this call returns.
    if (FilePath.EndsWith(SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION))
    {
        TArray<uint8> binaryData;
        if (!FSGDynamicTextAssetBinarySerializer::ReadBinaryFile(FilePath, binaryData))
        {
            UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::ReadRawFileContents: Failed to read binary file at FilePath(%s)"), *FilePath);
            return false;
        }

        FSGDTASerializerFormat serializerFormat;
        if (!FSGDynamicTextAssetBinarySerializer::BinaryToString(binaryData, OutContents, serializerFormat))
        {
            UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::ReadRawFileContents: Failed to decompress binary file at FilePath(%s)"), *FilePath);
            return false;
        }

        // Forward the format to the caller so they can route to the correct deserializer
        if (OutSerializerFormat)
        {
            *OutSerializerFormat = serializerFormat;
        }

        return true;
    }

    // Text files are read directly - format stays invalid (non-binary)
    if (!FFileHelper::LoadFileToString(OutContents, *FilePath))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::ReadRawFileContents: Failed to read file at FilePath(%s)"), *FilePath);
        return false;
    }

    return true;
}

bool FSGDynamicTextAssetFileManager::ReadRawFileContents(const FString& FilePath, FString& OutContents,
    uint32* OutSerializerTypeId)
{
    FSGDTASerializerFormat format;
    const bool bSuccess = ReadRawFileContents(FilePath, OutContents, &format);
    if (OutSerializerTypeId)
    {
        *OutSerializerTypeId = format.GetTypeId();
    }
    return bSuccess;
}

bool FSGDynamicTextAssetFileManager::WriteRawFileContents(const FString& FilePath, const FString& Contents, bool bAutoCheckOut,
    bool bBroadcastChange, const FGuid& ChangedGuid)
{
    if (FilePath.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::WriteRawFileContents: Inputted EMPTY FilePath"));
        return false;
    }

    // Capture existence BEFORE the write decides the broadcast kind. The write itself
    // creates the file, so a post-write existence check would always report true.
    const bool bExistedBeforeWrite = FileExists(FilePath);

    // Ensure parent directory exists
    const FString directory = FPaths::GetPath(FilePath);
    IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();

    if (!platformFile.DirectoryExists(*directory))
    {
        if (!platformFile.CreateDirectoryTree(*directory))
        {
            UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::WriteRawFileContents: Failed to create directory(%s)"), *directory);
            return false;
        }
    }

#if WITH_EDITOR
    // Auto-checkout existing files before overwriting. The bridge is bound by the
    // editor module in SGDTAEditorModule.cpp (StartupModule); it is null in cooked
    // builds and when the editor module is not loaded, in which case checkout is a
    // graceful no-op.
    if (bAutoCheckOut && SOURCE_CONTROL_BRIDGE && FileExists(FilePath))
    {
        // ISourceControlModule is on the game thread. 
        // Off thread writers must pass bAutoCheckOut=false if they want a non-game thread write
        check(IsInGameThread());

        if (!SOURCE_CONTROL_BRIDGE->CheckOutFile(FilePath))
        {
            UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
                TEXT("FSGDynamicTextAssetFileManager::WriteRawFileContents: Checkout failed for FilePath(%s); proceeding to write"), *FilePath);
            // A read-only file surfaces the existing OS-level write error below.
        }
    }
#endif // WITH_EDITOR

    if (!FFileHelper::SaveStringToFile(Contents, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::WriteRawFileContents: Failed to write file at FilePath(%s)"), *FilePath);
        return false;
    }

    UE_LOG(LogSGDynamicTextAssetsRuntime, Log, TEXT("Wrote file at FilePath(%s)"), *FilePath);

    // Broadcast the change for direct writes. High-level mutations pass bBroadcastChange=false
    // and emit their own correct-kind broadcast so a single mutation fires exactly once.
    // This is intentionally outside any WITH_EDITOR / source-control guard: 
    // the delegate is a runtime signal independent of source-control state.
    if (bBroadcastChange)
    {
        const ESGDynamicTextAssetFileChangeKind changeKind = bExistedBeforeWrite
            ? ESGDynamicTextAssetFileChangeKind::Modified
            : ESGDynamicTextAssetFileChangeKind::Created;
        ON_FILE_CHANGED.Broadcast(changeKind, FilePath, ChangedGuid);
    }

    return true;
}

bool FSGDynamicTextAssetFileManager::CreateDynamicTextAssetFile(const UClass* DynamicTextAssetClass, const FString& UserFacingId, const FString& Extension, FSGDynamicTextAssetId& OutId, FString& OutFilePath)
{
    OutId.Invalidate();
    OutFilePath.Empty();

    if (!DynamicTextAssetClass)
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::CreateDynamicTextAssetFile: Inputted NULL DynamicTextAssetClass"));
        return false;
    }

    if (UserFacingId.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::CreateDynamicTextAssetFile: Inputted EMPTY UserFacingId"));
        return false;
    }

    // Look up the registered serializer for this extension  - fail early if none registered
    TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FindSerializerForExtension(Extension);
    if (!serializer.IsValid())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::CreateDynamicTextAssetFile: No serializer registered for extension(%s)"), *Extension);
        return false;
    }

    // Build file path
    OutFilePath = BuildFilePath(DynamicTextAssetClass, UserFacingId, Extension);

    // Check if file already exists
    if (FileExists(OutFilePath))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::CreateDynamicTextAssetFile: File already exists at FilePath(%s)"), *OutFilePath);
        OutFilePath.Empty();
        return false;
    }

    // Ensure folder exists
    if (!EnsureFolderExistsForClass(DynamicTextAssetClass))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::CreateDynamicTextAssetFile: Failed to create folder for DynamicTextAssetClass(%s)"), *GetNameSafe(DynamicTextAssetClass));
        OutFilePath.Empty();
        return false;
    }
    OutId.GenerateNewId();

    // Use delegate to generate default content (delegate may customize output for editor UX)
    FString fileContent = TEXT("");
    if (ON_GENERATE_DEFAULT_CONTENT.IsBound())
    {
        fileContent = ON_GENERATE_DEFAULT_CONTENT.Execute(DynamicTextAssetClass, OutId, UserFacingId, serializer.ToSharedRef());
    }
    else
    {
        // Delegate not bound (module shutting down?) fall back to serializer directly
        UE_LOG(LogSGDynamicTextAssetsRuntime, Warning, TEXT("FSGDynamicTextAssetFileManager::CreateDynamicTextAssetFile: ON_GENERATE_DEFAULT_CONTENT is not bound, falling back to serializer default content for Extension(%s)"), *Extension);
        fileContent = serializer->GetDefaultFileContent(DynamicTextAssetClass, OutId, UserFacingId);
    }

    // Suppress the inner write's broadcast, this method emits the single Created event below.
    if (!WriteRawFileContents(OutFilePath, fileContent, true, false))
    {
        OutId.Invalidate();
        OutFilePath.Empty();
        return false;
    }

    UE_LOG(LogSGDynamicTextAssetsRuntime, Log, TEXT("FSGDynamicTextAssetFileManager::CreateDynamicTextAssetFile: Created dynamic text asset file: UserFacingId(%s) ID(%s) FilePath(%s)"),
        *UserFacingId, *OutId.ToString(), *OutFilePath);

    ON_FILE_CHANGED.Broadcast(ESGDynamicTextAssetFileChangeKind::Created, OutFilePath, OutId.GetGuid());

    return true;
}

bool FSGDynamicTextAssetFileManager::DeleteDynamicTextAssetFile(const FString& FilePath, bool bBroadcastChange)
{
    if (FilePath.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::DeleteDynamicTextAssetFile: Inputted EMPTY FilePath"));
        return false;
    }

    IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();

    if (!platformFile.FileExists(*FilePath))
    {
        // File doesn't exist, consider this success. No mutation occurred, so do not broadcast.
        return true;
    }

    // Best-effort GUID recovery BEFORE the delete; after deletion the GUID is unrecoverable.
    // A failed extraction falls back to an invalid FGuid and never fails the delete; the path
    // on the broadcast is always correct regardless. Only paid when this method broadcasts
    // (rename/convert suppress the broadcast and recover the GUID their own way).
    FGuid deletedGuid;
    if (bBroadcastChange)
    {
        const FSGDynamicTextAssetFileInfo deletedFileInfo = ExtractFileInfoFromFile(FilePath);
        if (deletedFileInfo.bIsValid)
        {
            deletedGuid = deletedFileInfo.Id.GetGuid();
        }
    }

    if (!platformFile.DeleteFile(*FilePath))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::DeleteDynamicTextAssetFile: Failed to delete file at FilePath(%s)"), *FilePath);
        return false;
    }

    UE_LOG(LogSGDynamicTextAssetsRuntime, Log, TEXT("FSGDynamicTextAssetFileManager::DeleteDynamicTextAssetFile: Deleted file at FilePath(%s)"), *FilePath);

    // High-level moves (rename/convert) pass bBroadcastChange=false and emit Renamed themselves.
    if (bBroadcastChange)
    {
        ON_FILE_CHANGED.Broadcast(ESGDynamicTextAssetFileChangeKind::Deleted, FilePath, deletedGuid);
    }

    return true;
}

namespace
{
    /**
     * Pre-check for a move (rename/convert): refuses a read-only source before anything is written.
     * No automatic checkout is attempted and the read-only flag is never cleared.
     */
    bool IsMoveSourceWritable(const FString& SourceFilePath, const TCHAR* CallerName)
    {
        if (FPlatformFileManager::Get().GetPlatformFile().IsReadOnly(*SourceFilePath))
        {
            UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
                TEXT("FSGDynamicTextAssetFileManager::%s: Source file is read-only, check it out or make it writable first. SourceFilePath(%s)"),
                CallerName, *SourceFilePath);
            return false;
        }
        return true;
    }

    /**
     * Second half of a move: deletes the source on disk, or removes the already written new file
     * so the move leaves no duplicate behind. Must run before any source-control mark or broadcast,
     * because the bridge cannot revert a mark.
     * @return True only when the source was deleted
     */
    bool DeleteMoveSourceOrRollBack(const FString& SourceFilePath, const FString& NewFilePath, const TCHAR* CallerName)
    {
        // Suppress the inner Deleted broadcast, the caller reports the move as Renamed.
        if (FSGDynamicTextAssetFileManager::DeleteDynamicTextAssetFile(SourceFilePath, false))
        {
            return true;
        }

        // DeleteDynamicTextAssetFile has already logged its own Error for each failed delete, so the
        // summary below follows one (rollback succeeded) or two (rollback failed) lower-level Errors.
        if (FSGDynamicTextAssetFileManager::DeleteDynamicTextAssetFile(NewFilePath, false))
        {
            UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
                TEXT("FSGDynamicTextAssetFileManager::%s: Failed to delete source file, removed the new file and left the source unchanged. SourceFilePath(%s) NewFilePath(%s)"),
                CallerName, *SourceFilePath, *NewFilePath);
        }
        else
        {
            UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
                TEXT("FSGDynamicTextAssetFileManager::%s: Failed to delete source file and failed to remove the new file, both copies exist and must be cleaned up by hand. SourceFilePath(%s) NewFilePath(%s)"),
                CallerName, *SourceFilePath, *NewFilePath);
        }
        return false;
    }
}

bool FSGDynamicTextAssetFileManager::RenameDynamicTextAsset(const FString& SourceFilePath, const FString& NewUserFacingId, FString& OutNewFilePath, bool bHandleSourceControl)
{
    OutNewFilePath.Empty();

    if (SourceFilePath.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::RenameDynamicTextAsset: Inputted EMPTY SourceFilePath"));
        return false;
    }
    if (NewUserFacingId.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::RenameDynamicTextAsset: Inputted EMPTY NewUserFacingId"));
        return false;
    }

    // Read the source file
    FString sourceContents;
    if (!ReadRawFileContents(SourceFilePath, sourceContents))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::RenameDynamicTextAsset: Failed to read source file at FilePath(%s)"), *SourceFilePath);
        return false;
    }

    // Extract file information to get class info
    FSGDynamicTextAssetFileInfo fileInfo = ExtractFileInfoFromFile(SourceFilePath);
    if (!fileInfo.bIsValid)
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::RenameDynamicTextAsset: Failed to extract file info from source file"));
        return false;
    }

    // Find the class from file info
    UClass* dataObjectClass = FindFirstObject<UClass>(*fileInfo.ClassName, EFindFirstObjectOptions::EnsureIfAmbiguous);
    if (!dataObjectClass)
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::RenameDynamicTextAsset: Could not find ClassName(%s)"), *fileInfo.ClassName);
        return false;
    }

    // Validate resolved class is a USGDynamicTextAssetProvider subclass to prevent class confusion
    if (!dataObjectClass->ImplementsInterface(USGDynamicTextAssetProvider::StaticClass()))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::RenameDynamicTextAsset: Resolved ClassName(%s) does not implement ISGDynamicTextAssetProvider interface"), *fileInfo.ClassName);
        return false;
    }

    // Resolve the serializer for this file that was used for both field update and path building
    TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FindSerializerForFile(SourceFilePath);
    if (!serializer.IsValid())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::RenameDynamicTextAsset: No registered serializer found for SourceFilePath(%s)"), *SourceFilePath);
        return false;
    }

    // Build the new file path using the same extension as the source file
    OutNewFilePath = BuildFilePath(dataObjectClass, NewUserFacingId, serializer->GetFileExtension());

    // Check if already the same path (no-op rename)
    if (FPaths::IsSamePath(SourceFilePath, OutNewFilePath))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Log, TEXT("FSGDynamicTextAssetFileManager::RenameDynamicTextAsset: Source and destination are the same, nothing to do"));
        return true;
    }

    // Check if a file already exists at the destination
    if (FileExists(OutNewFilePath))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::RenameDynamicTextAsset: File already exists at FilePath(%s)"), *OutNewFilePath);
        OutNewFilePath.Empty();
        return false;
    }

    // Update UserFacingId in the serialized content via the registered serializer
    FString updatedContents = sourceContents;
    {
        TMap<FString, FString> fieldUpdates;
        fieldUpdates.Add(ISGDynamicTextAssetSerializer::KEY_USER_FACING_ID, SanitizeUserFacingId(NewUserFacingId));
        serializer->UpdateFieldsInPlace(updatedContents, fieldUpdates);
    }

    // Refuse a read-only source before writing, otherwise the source delete below would fail
    // and leave the asset on disk twice.
    if (!IsMoveSourceWritable(SourceFilePath, TEXT("RenameDynamicTextAsset")))
    {
        OutNewFilePath.Empty();
        return false;
    }

    // Write to the new file path. Suppress the inner broadcast,
    // this method emits its own Renamed events (one per path) after the move completes.
    if (!WriteRawFileContents(OutNewFilePath, updatedContents, true, false))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::RenameDynamicTextAsset: Failed to write new file at FilePath(%s)"), *OutNewFilePath);
        OutNewFilePath.Empty();
        return false;
    }

    // Delete the old file, or roll back the new one. Runs before any source-control mark or broadcast.
    if (!DeleteMoveSourceOrRollBack(SourceFilePath, OutNewFilePath, TEXT("RenameDynamicTextAsset")))
    {
        OutNewFilePath.Empty();
        return false;
    }

#if WITH_EDITOR
    // Mark the old path for delete and the new path for add in source control.
    // The bridge is bound by the editor module in SGDTAEditorModule.cpp (StartupModule)
    // and it is null in cooked builds and when the editor module is not loaded, otherwise run normally.
    if (bHandleSourceControl && SOURCE_CONTROL_BRIDGE)
    {
        // ISourceControlModule is on the game thread.
        // Off thread writers must pass bHandleSourceControl=false if they want a non-game thread write
        check(IsInGameThread());

        if (!SOURCE_CONTROL_BRIDGE->MarkForDelete(SourceFilePath))
        {
            UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
                TEXT("FSGDynamicTextAssetFileManager::RenameDynamicTextAsset: Mark for delete failed for SourceFilePath(%s); continuing"), *SourceFilePath);
        }
        if (!SOURCE_CONTROL_BRIDGE->MarkForAdd(OutNewFilePath))
        {
            UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
                TEXT("FSGDynamicTextAssetFileManager::RenameDynamicTextAsset: Mark for add failed for OutNewFilePath(%s); continuing"), *OutNewFilePath);
        }
    }
#endif // WITH_EDITOR

    // A rename is a move: report it as Renamed once for the old path and once for the new path,
    // carrying the preserved asset GUID. Outside the WITH_EDITOR/SCC guard so it fires in all
    // build configs independent of source-control state.
    const FGuid renamedGuid = fileInfo.Id.GetGuid();
    ON_FILE_CHANGED.Broadcast(ESGDynamicTextAssetFileChangeKind::Renamed, SourceFilePath, renamedGuid);
    ON_FILE_CHANGED.Broadcast(ESGDynamicTextAssetFileChangeKind::Renamed, OutNewFilePath, renamedGuid);

    UE_LOG(LogSGDynamicTextAssetsRuntime, Log, TEXT("FSGDynamicTextAssetFileManager::Renamed dynamic text asset: UserFacingId(%s) -> NewUserFacingId(%s)|(FilePath(%s)"),
        *fileInfo.UserFacingId, *NewUserFacingId, *OutNewFilePath);

    return true;
}

bool FSGDynamicTextAssetFileManager::DuplicateDynamicTextAsset(const FString& SourceFilePath, const FString& NewUserFacingId, FSGDynamicTextAssetId& OutNewId, FString& OutNewFilePath, bool bHandleSourceControl)
{
    OutNewId.Invalidate();
    OutNewFilePath.Empty();

    if (SourceFilePath.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::DuplicateDynamicTextAsset: Inputted EMPTY SourceFilePath"));
        return false;
    }

    if (NewUserFacingId.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::DuplicateDynamicTextAsset: Inputted EMPTY NewUserFacingId"));
        return false;
    }

    // Read the source file
    FString sourceContents;
    if (!ReadRawFileContents(SourceFilePath, sourceContents))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::DuplicateDynamicTextAsset: Failed to read source file at FilePath(%s)"), *SourceFilePath);
        return false;
    }

    // Extract file information to get class info
    FSGDynamicTextAssetFileInfo fileInfo = ExtractFileInfoFromFile(SourceFilePath);
    if (!fileInfo.bIsValid)
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::DuplicateDynamicTextAsset: Failed to extract file info from source file"));
        return false;
    }

    // Resolve class via Asset Type ID, with fallback to class name for legacy files
    UClass* dataObjectClass = nullptr;
    if (const USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
    {
        if (fileInfo.AssetTypeId.IsValid())
        {
            dataObjectClass = registry->ResolveClassForTypeId(fileInfo.AssetTypeId);
        }

        // Fallback: resolve by class name for legacy files without a valid Asset Type ID
        if (!dataObjectClass && !fileInfo.ClassName.IsEmpty())
        {
            TArray<UClass*> allClasses;
            registry->GetAllInstantiableClasses(allClasses);
            for (UClass* registeredClass : allClasses)
            {
                if (registeredClass && registeredClass->GetName() == fileInfo.ClassName)
                {
                    dataObjectClass = registeredClass;
                    break;
                }
            }
        }
    }

    if (!dataObjectClass)
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
            TEXT("FSGDynamicTextAssetFileManager::DuplicateDynamicTextAsset: Failed to resolve class for AssetTypeId '%s' (ClassName '%s')"),
            *fileInfo.AssetTypeId.ToString(), *fileInfo.ClassName);
        return false;
    }

    // Resolve the serializer for this file that was used for both field update and path building
    TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FindSerializerForFile(SourceFilePath);
    if (!serializer.IsValid())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::DuplicateDynamicTextAsset: No registered serializer found for SourceFilePath(%s)"), *SourceFilePath);
        return false;
    }

    // Build the new file path using the same extension as the source file
    OutNewFilePath = BuildFilePath(dataObjectClass, NewUserFacingId, serializer->GetFileExtension());

    // Check if file already exists
    if (FileExists(OutNewFilePath))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::DuplicateDynamicTextAsset: File already exists at FilePath(%s)"), *OutNewFilePath);
        OutNewFilePath.Empty();
        return false;
    }

    OutNewId.GenerateNewId();

    // Update Id and UserFacingId in the duplicated content via the registered serializer.
    // Both fields are patched in a single pass to avoid a double parse/re-serialize.
    FString newContents = sourceContents;
    {
        TMap<FString, FString> fieldUpdates;
        fieldUpdates.Add(ISGDynamicTextAssetSerializer::KEY_ID, OutNewId.ToString());
        fieldUpdates.Add(ISGDynamicTextAssetSerializer::KEY_USER_FACING_ID, SanitizeUserFacingId(NewUserFacingId));
        serializer->UpdateFieldsInPlace(newContents, fieldUpdates);
    }

    // Write the new file. Suppress the inner broadcast, 
    // this method emits a single Created event below carrying the duplicate's freshly generated GUID.
    if (!WriteRawFileContents(OutNewFilePath, newContents, true, false))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::DuplicateDynamicTextAsset: Failed to write new file at FilePath(%s)"), *OutNewFilePath);
        OutNewId.Invalidate();
        OutNewFilePath.Empty();
        return false;
    }

#if WITH_EDITOR
    // Mark the new path for add in source control. 
    // The bridge is bound by the editor module in SGDTAEditorModule.cpp (StartupModule) 
    // and it is null in cooked builds and when the editor module is not loaded, otherwise exit.
    if (bHandleSourceControl && SOURCE_CONTROL_BRIDGE)
    {
        // ISourceControlModule is on the game thread.
        // Off thread writers must pass bHandleSourceControl=false if they want a non-game thread write
        check(IsInGameThread());

        if (!SOURCE_CONTROL_BRIDGE->MarkForAdd(OutNewFilePath))
        {
            UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
                TEXT("FSGDynamicTextAssetFileManager::DuplicateDynamicTextAsset: Mark for add failed for OutNewFilePath(%s); continuing"), *OutNewFilePath);
        }
    }
#endif // WITH_EDITOR

    // A duplicate produces a brand-new file with a new GUID: report it as Created. Outside the
    // WITH_EDITOR/SCC guard so it fires in all build configs independent of source-control state.
    ON_FILE_CHANGED.Broadcast(ESGDynamicTextAssetFileChangeKind::Created, OutNewFilePath, OutNewId.GetGuid());

    UE_LOG(LogSGDynamicTextAssetsRuntime, Log, TEXT("FSGDynamicTextAssetFileManager::Duplicated dynamic text asset: UserFacingId(%s) -> NewUserFacingId(%s) | (NewID(%s))"),
        *fileInfo.UserFacingId, *NewUserFacingId, *OutNewId.ToString());

    return true;
}

#if WITH_EDITOR
bool FSGDynamicTextAssetFileManager::ConvertFileFormat(const FString& SourceFilePath, const FString& TargetExtension, FString& OutNewFilePath, bool bHandleSourceControl)
{
    OutNewFilePath.Empty();

    if (SourceFilePath.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: Inputted EMPTY SourceFilePath"));
        return false;
    }

    if (TargetExtension.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: Inputted EMPTY TargetExtension"));
        return false;
    }

    // 1. Find source serializer
    TSharedPtr<ISGDynamicTextAssetSerializer> sourceSerializer = FindSerializerForFile(SourceFilePath);
    if (!sourceSerializer.IsValid())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: No registered serializer found for SourceFilePath(%s)"), *SourceFilePath);
        return false;
    }

    // 3. Find target serializer
    TSharedPtr<ISGDynamicTextAssetSerializer> targetSerializer = FindSerializerForExtension(TargetExtension);
    if (!targetSerializer.IsValid())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: No registered serializer found for TargetExtension(%s)"), *TargetExtension);
        return false;
    }

    // Guard against no-op conversion (same format)
    if (sourceSerializer->GetFileExtension().Equals(targetSerializer->GetFileExtension(), ESearchCase::IgnoreCase))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Log, TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: Source and target formats are the same, nothing to do"));
        OutNewFilePath = SourceFilePath;
        return true;
    }

    // 2. Read the source file
    FString sourceContents;
    if (!ReadRawFileContents(SourceFilePath, sourceContents))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: Failed to read source file at SourceFilePath(%s)"), *SourceFilePath);
        return false;
    }

    // Extract file information to resolve the class
    FSGDynamicTextAssetFileInfo fileInfo = ExtractFileInfoFromFile(SourceFilePath);
    if (!fileInfo.bIsValid)
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: Failed to extract file info from SourceFilePath(%s)"), *SourceFilePath);
        return false;
    }

    // Resolve class via Asset Type ID, with fallback to class name for legacy files
    UClass* dataObjectClass = nullptr;
    if (const USGDynamicTextAssetRegistry* registry = USGDynamicTextAssetRegistry::Get())
    {
        if (fileInfo.AssetTypeId.IsValid())
        {
            dataObjectClass = registry->ResolveClassForTypeId(fileInfo.AssetTypeId);
        }

        // Fallback: resolve by class name for legacy files without a valid Asset Type ID
        if (!dataObjectClass && !fileInfo.ClassName.IsEmpty())
        {
            TArray<UClass*> allClasses;
            registry->GetAllInstantiableClasses(allClasses);
            for (UClass* registeredClass : allClasses)
            {
                if (registeredClass && registeredClass->GetName() == fileInfo.ClassName)
                {
                    dataObjectClass = registeredClass;
                    break;
                }
            }
        }
    }

    if (!dataObjectClass)
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
            TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: Failed to resolve class for AssetTypeId '%s' (ClassName '%s')"),
            *fileInfo.AssetTypeId.ToString(), *fileInfo.ClassName);
        return false;
    }

    // Guard against abstract classes that cannot be instantiated
    if (dataObjectClass->HasAnyClassFlags(CLASS_Abstract))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error,
            TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: Class '%s' is abstract and cannot be instantiated"),
            *dataObjectClass->GetName());
        return false;
    }

    // Create a temporary UObject to round-trip the data through
    UObject* tempObject = NewObject<UObject>(GetTransientPackage(), dataObjectClass);
    if (!tempObject)
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: Failed to create temp object of class '%s'"), *dataObjectClass->GetName());
        return false;
    }

    ISGDynamicTextAssetProvider* provider = Cast<ISGDynamicTextAssetProvider>(tempObject);
    if (!provider)
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: Temp object does not implement ISGDynamicTextAssetProvider"));
        return false;
    }

    // Deserialize using the source serializer
    bool bMigrated = false;
    if (!sourceSerializer->DeserializeProvider(sourceContents, provider, bMigrated))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: Failed to deserialize from source format '%s'"), *sourceSerializer->GetFormatName_String());
        return false;
    }

    // 4. Re-serialize using the target serializer
    FString targetContents;
    if (!targetSerializer->SerializeProvider(provider, targetContents))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: Failed to serialize to target format '%s'"), *targetSerializer->GetFormatName_String());
        return false;
    }

    // 5. Build the new file path: same folder and UserFacingId, new extension
    OutNewFilePath = BuildFilePath(dataObjectClass, fileInfo.UserFacingId, TargetExtension);

    // Check if the target file already exists
    if (FileExists(OutNewFilePath))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: Target file already exists at FilePath(%s)"), *OutNewFilePath);
        OutNewFilePath.Empty();
        return false;
    }

    // Refuse a read-only source before writing, otherwise the source delete below would fail
    // and leave the asset on disk twice.
    if (!IsMoveSourceWritable(SourceFilePath, TEXT("ConvertFileFormat")))
    {
        OutNewFilePath.Empty();
        return false;
    }

    // Write the new file. Suppress the inner broadcast; convert is a move and reports its own
    // Renamed events (one per path) after the conversion completes.
    if (!WriteRawFileContents(OutNewFilePath, targetContents, /*bAutoCheckOut*/ true, /*bBroadcastChange*/ false))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: Failed to write target file at FilePath(%s)"), *OutNewFilePath);
        OutNewFilePath.Empty();
        return false;
    }

    // 6. Delete the old file, or roll back the new one. Runs before any source-control mark or broadcast.
    if (!DeleteMoveSourceOrRollBack(SourceFilePath, OutNewFilePath, TEXT("ConvertFileFormat")))
    {
        OutNewFilePath.Empty();
        return false;
    }

    // Mark the new path for delete and for the new path add, in source control. 
    // The bridge is bound by the editor module in SGDTAEditorModule.cpp (StartupModule) 
    // and it is null in cooked builds and when the editor module is not loaded, otherwise exit.
    if (bHandleSourceControl && SOURCE_CONTROL_BRIDGE)
    {
        // ISourceControlModule is on the game thread.
        // Off thread writers must pass bHandleSourceControl=false if they want a non-game thread write
        check(IsInGameThread());

        if (!SOURCE_CONTROL_BRIDGE->MarkForDelete(SourceFilePath))
        {
            UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
                TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: Mark for delete failed for SourceFilePath(%s); continuing"), *SourceFilePath);
        }
        if (!SOURCE_CONTROL_BRIDGE->MarkForAdd(OutNewFilePath))
        {
            UE_LOG(LogSGDynamicTextAssetsRuntime, Warning,
                TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: Mark for add failed for OutNewFilePath(%s); continuing"), *OutNewFilePath);
        }
    }

    // A format conversion is a move (old extension -> new extension): report it as Renamed once
    // for the old path and once for the new path, carrying the GUID preserved through the
    // round-trip. The broadcast itself is not source-control gated.
    const FGuid convertedGuid = fileInfo.Id.GetGuid();
    ON_FILE_CHANGED.Broadcast(ESGDynamicTextAssetFileChangeKind::Renamed, SourceFilePath, convertedGuid);
    ON_FILE_CHANGED.Broadcast(ESGDynamicTextAssetFileChangeKind::Renamed, OutNewFilePath, convertedGuid);

    UE_LOG(LogSGDynamicTextAssetsRuntime, Log,
        TEXT("FSGDynamicTextAssetFileManager::ConvertFileFormat: Converted '%s' from %s to %s -> FilePath(%s)"),
        *fileInfo.UserFacingId, *sourceSerializer->GetFormatName_String(), *targetSerializer->GetFormatName_String(), *OutNewFilePath);

    return true;
}
#endif

bool FSGDynamicTextAssetFileManager::FileExists(const FString& FilePath)
{
    if (FilePath.IsEmpty())
    {
        return false;
    }

    return FPlatformFileManager::Get().GetPlatformFile().FileExists(*FilePath);
}

bool FSGDynamicTextAssetFileManager::FindFileForId(const FSGDynamicTextAssetId& Id, FString& OutFilePath, const UClass* SearchClass)
{
    OutFilePath.Empty();

    if (!Id.IsValid())
    {
        return false;
    }

    // Cooked builds: O(1) lookup via ID-named file
    if (ShouldUseCookedDirectory())
    {
        FString binaryPath = BuildBinaryFilePath(Id);
        if (FileExists(binaryPath))
        {
            OutFilePath = binaryPath;
            return true;
        }

        return false;
    }

    // Editor: O(N) scan through JSON source files
    TArray<FString> filePaths;
    if (SearchClass)
    {
        FindAllFilesForClass(SearchClass, filePaths, true);
    }
    else
    {
        FindAllDynamicTextAssetFiles(filePaths);
    }

    for (const FString& filePath : filePaths)
    {
        FSGDynamicTextAssetFileInfo fileInfo = ExtractFileInfoFromFile(filePath);
        if (fileInfo.bIsValid && fileInfo.Id == Id)
        {
            OutFilePath = filePath;
            return true;
        }
    }

    return false;
}

FString FSGDynamicTextAssetFileManager::GetInternalFilesRootPath()
{
    return FPaths::Combine(FPaths::ProjectContentDir(), TEXT("_SGDynamicTextAssets"));
}

FString FSGDynamicTextAssetFileManager::GetCookedDynamicTextAssetsRootPath()
{
    return FPaths::Combine(FPaths::ProjectContentDir(), TEXT("_SGDynamicTextAssetsCooked"));
}

FString FSGDynamicTextAssetFileManager::GetCookedGeneratedPath()
{
    return FPaths::Combine(GetCookedDynamicTextAssetsRootPath(), TEXT("_Generated"));
}

FString FSGDynamicTextAssetFileManager::GetCookedTypeManifestsPath()
{
    return FPaths::Combine(GetCookedGeneratedPath(), TEXT("_TypeManifests"));
}

FString FSGDynamicTextAssetFileManager::GetSerializerExtendersPath()
{
    return FPaths::Combine(GetInternalFilesRootPath(), TEXT("SerializerExtenders"));
}

FString FSGDynamicTextAssetFileManager::BuildBinaryFilePath(const FSGDynamicTextAssetId& Id)
{
    return FPaths::Combine(GetCookedDynamicTextAssetsRootPath(), Id.ToString() + SGDynamicTextAssetConstants::BINARY_FILE_EXTENSION);
}

bool FSGDynamicTextAssetFileManager::ShouldUseCookedDirectory()
{
#if WITH_EDITOR
    return false;
#else
    return true;
#endif
}

const FSGDynamicTextAssetCookManifest* FSGDynamicTextAssetFileManager::GetCookManifest()
{
#if WITH_EDITOR
    return nullptr;
#else
    static TOptional<FSGDynamicTextAssetCookManifest> cachedManifest;

    if (!cachedManifest.IsSet())
    {
        cachedManifest.Emplace();

        FString generatedDir = GetCookedGeneratedPath();
        if (!cachedManifest->LoadFromFileBinary(generatedDir))
        {
            UE_LOG(LogSGDynamicTextAssetsRuntime, Warning, TEXT("GetCookManifest: Failed to load cook manifest from '%s'"), *generatedDir);
        }
    }

    if (cachedManifest.IsSet() && cachedManifest->IsLoaded())
    {
        return &cachedManifest.GetValue();
    }

    return nullptr;
#endif
}

bool FSGDynamicTextAssetFileManager::RegisterSerializerInstance(TSharedRef<ISGDynamicTextAssetSerializer> Serializer)
{
    const FString extension = Serializer->GetFileExtension().ToLower();
    if (extension.IsEmpty())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::RegisterSerializerInstance: Serializer(%s) returned empty file extension"),
            *Serializer->GetFormatName_String());
        return false;
    }

    // Validate the format identifier - invalid (zero) is reserved
    const FSGDTASerializerFormat format = Serializer->GetSerializerFormat();
    if (!format.IsValid())
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::RegisterSerializerInstance: Serializer(%s) returned invalid format Format(%u). IDs must be non-zero. Built-in range is 1-99, third-party must use >= 100."),
            *Serializer->GetFormatName_String(), format.GetTypeId());
        return false;
    }
    if (TSharedRef<ISGDynamicTextAssetSerializer>* existingFormatSerializer = REGISTERED_SERIALIZERS_BY_FORMAT.Find(format))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Error, TEXT("FSGDynamicTextAssetFileManager::RegisterSerializerInstance: Format(%u) is already registered by serializer(%s); rejecting serializer(%s). Each serializer must have a unique format."),
            format.GetTypeId(),
            *(*existingFormatSerializer)->GetFormatName_String(),
            *Serializer->GetFormatName_String());
        return false;
    }

    if (TSharedRef<ISGDynamicTextAssetSerializer>* displacedSerializer = REGISTERED_SERIALIZERS.Find(extension))
    {
        UE_LOG(LogSGDynamicTextAssetsRuntime, Warning, TEXT("FSGDynamicTextAssetFileManager::RegisterSerializerInstance: Overwriting existing serializer for extension '%s'"), *extension);

        const FSGDTASerializerFormat displacedFormat = (*displacedSerializer)->GetSerializerFormat();
        if (displacedFormat != format)
        {
            if (TSharedRef<ISGDynamicTextAssetSerializer>* formatSerializer = REGISTERED_SERIALIZERS_BY_FORMAT.Find(displacedFormat))
            {
                if (&formatSerializer->Get() == &displacedSerializer->Get())
                {
                    REGISTERED_SERIALIZERS_BY_FORMAT.Remove(displacedFormat);
                }
            }
        }
    }

    REGISTERED_SERIALIZERS.Add(extension, Serializer);
    REGISTERED_SERIALIZERS_BY_FORMAT.Add(format, Serializer);
    UE_LOG(LogSGDynamicTextAssetsRuntime, Log, TEXT("Registered serializer(%s) | TypeId(%u) | Extension=(%s)"),
        *Serializer->GetFormatName_String(), format.GetTypeId(), *extension);
    return true;
}

void FSGDynamicTextAssetFileManager::UnregisterSerializerByExtension(const FString& Extension)
{
    const FString lowerExtension = Extension.ToLower();
    if (TSharedRef<ISGDynamicTextAssetSerializer>* serializer = REGISTERED_SERIALIZERS.Find(lowerExtension))
    {
        // Also remove from the format map before removing from the extension map
        REGISTERED_SERIALIZERS_BY_FORMAT.Remove((*serializer)->GetSerializerFormat());
        REGISTERED_SERIALIZERS.Remove(lowerExtension);
        UE_LOG(LogSGDynamicTextAssetsRuntime, Log, TEXT("Unregistered serializer for extension '%s'"), *lowerExtension);
    }
}

TSharedPtr<ISGDynamicTextAssetSerializer> FSGDynamicTextAssetFileManager::FindSerializerForExtension(FStringView Extension)
{
    const FString lowerExtension = FString(Extension).ToLower();
    if (TSharedRef<ISGDynamicTextAssetSerializer>* serializer = REGISTERED_SERIALIZERS.Find(lowerExtension))
    {
        return *serializer;
    }

    return nullptr;
}

TSharedPtr<ISGDynamicTextAssetSerializer> FSGDynamicTextAssetFileManager::FindSerializerForFile(const FString& FilePath)
{
    // Extract double extension (e.g., ".dta.json" from "excalibur.dta.json")
    const FString filename = FPaths::GetCleanFilename(FilePath);

    // Find second-to-last dot for double extension
    int32 lastDotIndex = INDEX_NONE;
    if (filename.FindLastChar(TEXT('.'), lastDotIndex) && lastDotIndex > 0)
    {
        int32 prevDotIndex = INDEX_NONE;
        FString beforeLastDot = filename.Left(lastDotIndex);
        if (beforeLastDot.FindLastChar(TEXT('.'), prevDotIndex))
        {
            // Double extension found (e.g., ".dta.json")
            FString doubleExt = filename.Mid(prevDotIndex);
            TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FindSerializerForExtension(doubleExt);
            if (serializer.IsValid())
            {
                return serializer;
            }
        }

        // Fall back to single extension
        FString singleExt = filename.Mid(lastDotIndex + 1);
        return FindSerializerForExtension(singleExt);
    }

    return nullptr;
}

FString FSGDynamicTextAssetFileManager::GetSupportedExtensionForFile(const FString& FilePath)
{
    TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FindSerializerForFile(FilePath);
    if (serializer.IsValid())
    {
        return serializer->GetFileExtension();
    }
    return FString();
}

void FSGDynamicTextAssetFileManager::GetAllRegisteredExtensions(TArray<FString>& OutExtensions)
{
    REGISTERED_SERIALIZERS.GetKeys(OutExtensions);
}

TSharedPtr<ISGDynamicTextAssetSerializer> FSGDynamicTextAssetFileManager::FindSerializerForFormat(FSGDTASerializerFormat Format)
{
    if (TSharedRef<ISGDynamicTextAssetSerializer>* serializer = REGISTERED_SERIALIZERS_BY_FORMAT.Find(Format))
    {
        return *serializer;
    }
    return nullptr;
}

TSharedPtr<ISGDynamicTextAssetSerializer> FSGDynamicTextAssetFileManager::FindSerializerForTypeId(uint32 TypeId)
{
    return FindSerializerForFormat(FSGDTASerializerFormat(TypeId));
}

FSGDTASerializerFormat FSGDynamicTextAssetFileManager::GetFormatForExtension(const FString& Extension)
{
    TSharedPtr<ISGDynamicTextAssetSerializer> serializer = FindSerializerForExtension(Extension);
    if (!serializer.IsValid())
    {
        return FSGDTASerializerFormat::INVALID;
    }
    return serializer->GetSerializerFormat();
}

uint32 FSGDynamicTextAssetFileManager::GetTypeIdForExtension(const FString& Extension)
{
    return GetFormatForExtension(Extension).GetTypeId();
}

void FSGDynamicTextAssetFileManager::GetAllRegisteredSerializerDescriptions(TArray<FString>& OutDescriptions)
{
    OutDescriptions.Empty();
    OutDescriptions.Reserve(REGISTERED_SERIALIZERS_BY_FORMAT.Num());
    for (const TPair<FSGDTASerializerFormat, TSharedRef<ISGDynamicTextAssetSerializer>>& pair : REGISTERED_SERIALIZERS_BY_FORMAT)
    {
        OutDescriptions.Add(FString::Printf(TEXT("TypeId(%u) | Extension(%s)| Format(%s)"),
            pair.Key.GetTypeId(), *pair.Value->GetFileExtension(), *pair.Value->GetFormatName_String()));
    }
}

TArray<TSharedPtr<ISGDynamicTextAssetSerializer>> FSGDynamicTextAssetFileManager::GetAllRegisteredSerializers()
{
    TArray<TSharedPtr<ISGDynamicTextAssetSerializer>> result;
    for (const TPair<FSGDTASerializerFormat, TSharedRef<ISGDynamicTextAssetSerializer>>& pair : REGISTERED_SERIALIZERS_BY_FORMAT)
    {
        result.Add(pair.Value.ToSharedPtr());
    }
    return result;
}
