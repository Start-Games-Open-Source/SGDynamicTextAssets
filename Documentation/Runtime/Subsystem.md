# Subsystem

[Back to Table of Contents](../TableOfContents.md)

## USGDynamicTextAssetSubsystem

The subsystem is a `UGameInstanceSubsystem` that manages the lifecycle of dynamic text assets at runtime. 
It provides synchronous and asynchronous loading from files, `FSGDynamicTextAssetId`based in memory caching, and cache management.

```cpp
UCLASS()
class USGDynamicTextAssetSubsystem : public UGameInstanceSubsystem
```

The subsystem is created automatically by the engine when the game instance initializes. 
Access it from any gameplay code:

```cpp
USGDynamicTextAssetSubsystem* Subsystem = GetGameInstance()->GetSubsystem<USGDynamicTextAssetSubsystem>();
```

## Cache

The subsystem maintains an in-memory cache mapping dynamic text asset IDs to loaded providers:

```cpp
UPROPERTY(Transient)
TMap<FSGDynamicTextAssetId, TScriptInterface<ISGDynamicTextAssetProvider>> LoadedObjects;
```

Once loaded, dynamic text assets remain in cache until explicitly removed or the subsystem is deinitialized. 
The `FOnDynamicTextAssetCached` delegate broadcasts when a new provider is added to cache.

## Synchronous API

### GetDynamicTextAsset

Retrieves a dynamic text asset from cache by ID. Returns an empty `TScriptInterface` if not loaded. Does not trigger loading.

```cpp
UFUNCTION(BlueprintPure, Category = "Dynamic Text Asset")
TScriptInterface<ISGDynamicTextAssetProvider> GetDynamicTextAsset(const FSGDynamicTextAssetId& Id) const;

// Type-safe version
template<typename T>
T* GetDynamicTextAsset(const FSGDynamicTextAssetId& Id) const;
```

### LoadDynamicTextAssetFromFile

Loads a dynamic text asset from a file path synchronously. 
If an object with the same ID is already cached, returns the cached version.

```cpp
UFUNCTION(BlueprintCallable, Category = "Dynamic Text Asset|Loading")
TScriptInterface<ISGDynamicTextAssetProvider> LoadDynamicTextAssetFromFile(
    const FString& FilePath,
    UClass* DynamicTextAssetClass = nullptr);

// Type-safe version
template<typename T>
T* LoadDynamicTextAssetFromFile(const FString& FilePath);
```

The `DynamicTextAssetClass` parameter is optional. 
When provided, it determines the UClass to instantiate. 
When `nullptr`, the class is inferred from the file's metadata.

### GetOrLoadDynamicTextAsset

Gets from cache if available, otherwise loads from the specified file path.

```cpp
UFUNCTION(BlueprintCallable, Category = "Dynamic Text Asset|Loading")
TScriptInterface<ISGDynamicTextAssetProvider> GetOrLoadDynamicTextAsset(
    const FSGDynamicTextAssetId& Id,
    const FString& FilePath,
    UClass* DynamicTextAssetClass = nullptr);
```

### LoadAllDynamicTextAssetsOfClass

Scans the file system for all dynamic text assets of a given class and loads them into cache. 
Returns the number of assets loaded. Classes resolve by TypeId first. Legacy class names are
matched exactly against the requested class and its loaded descendants; unloaded classes are
not found by this lookup. Files with unresolved, ambiguous, or
non-instantiable classes are skipped with a warning that includes the file path, TypeId, and
class name. Skipped files are not loaded or cached as the requested base class.

```cpp
UFUNCTION(BlueprintCallable, Category = "Dynamic Text Asset|Loading")
int32 LoadAllDynamicTextAssetsOfClass(UClass* DynamicTextAssetClass, bool bIncludeSubclasses = true);
```

## Asynchronous API

### LoadDynamicTextAssetFromFileAsync

Loads a dynamic text asset from file on a background thread. 
File I/O and decompression (for binary files) happen off the game thread. 
Object creation and deserialization happen on the game thread. 
The callback runs exactly once on the game thread, also when the load fails or the
subsystem is destroyed first. A failed load passes an empty provider and `false`. An
empty path calls back before the function returns.

`DynamicTextAssetClass` is optional. When it is `nullptr`, the class comes from the
file's metadata after the read: the TypeId first, then the class name. If that class
cannot be found, the load fails.

```cpp
void LoadDynamicTextAssetFromFileAsync(
    const FString& FilePath,
    UClass* DynamicTextAssetClass,
    FOnDynamicTextAssetLoaded OnComplete);

// Type-safe version
template<typename T>
void LoadDynamicTextAssetFromFileAsync(
    const FString& FilePath,
    TFunction<void(T*, bool)> OnComplete);
```

### LoadDynamicTextAssetAsync

Loads by ID, automatically searching the file system to find the correct file. 
An optional class hint speeds up the file search. When it is `nullptr`, the class comes
from the file's metadata, exactly as in the by-file load.

The callback runs exactly once on the game thread, also when no file matches the ID, the
read fails, the class cannot be resolved, or the subsystem is destroyed first. A failed
load passes an empty provider and `false`. An invalid or already cached ID calls back
before the function returns.

```cpp
void LoadDynamicTextAssetAsync(const FSGDynamicTextAssetId& Id, const UClass* ClassHint,
    FOnDynamicTextAssetLoaded OnComplete);
```

### Async Status

```cpp
UFUNCTION(BlueprintPure, Category = "Dynamic Text Asset|Loading")
bool IsAsyncLoadInProgress() const;

UFUNCTION(BlueprintPure, Category = "Dynamic Text Asset|Loading")
int32 GetPendingAsyncLoadCount() const;
```

Dispatched loads release their pending count on the game thread before invoking
completion callbacks, including class-resolution failures. The internal loader
decrements on entry, before deserialization and caching; use the callback to consume
the result, not a zero count alone. With no other loads pending, a completed failure
leaves the count at zero and `IsAsyncLoadInProgress()` false.

## Cache Management

```cpp
UFUNCTION(BlueprintPure, Category = "Dynamic Text Asset")
bool IsDynamicTextAssetCached(const FSGDynamicTextAssetId& Id) const;

UFUNCTION(BlueprintPure, Category = "Dynamic Text Asset")
int32 GetCachedObjectCount() const;

UFUNCTION(BlueprintCallable, Category = "Dynamic Text Asset")
bool RemoveFromCache(const FSGDynamicTextAssetId& Id);

UFUNCTION(BlueprintCallable, Category = "Dynamic Text Asset")
void ClearCache();
```

Use `ClearCache()` with caution or sparingly, existing `FSGDynamicTextAssetRef` resolutions will return `nullptr` until the objects are reloaded.

## Asset Bundle API

The subsystem provides lower-level bundle loading for cases where you need direct control over bundle loading independently of DTA loading. See [Asset Bundles](../Core/AssetBundles.md) for the full bundle system.

### Load a Single DTA's Bundle

```cpp
bool LoadSGDTAssetBundle(const FSGDynamicTextAssetId& Id, FName BundleName,
    FStreamableDelegate OnComplete = FStreamableDelegate());
```

Retrieves the cached provider via `GetDynamicTextAsset(Id)`, extracts paths from `GetSGDTAssetBundleData().GetPathsForBundle()`, and uses `FStreamableManager` to async-load them. Returns true if an async load was initiated. Null paths are skipped. When nothing is left to load, it returns false and never calls `OnComplete`.

### Load a Bundle Across All Cached DTAs

```cpp
int32 LoadSGDTAssetBundleForAll(FName BundleName,
    FStreamableDelegate OnComplete = FStreamableDelegate());
```

Iterates all cached providers, collects paths for the named bundle, and batch-loads them. Returns the number of DTAs that had at least one path to load. Null paths are skipped. When no cached DTA has a path in the named bundle, it calls `OnComplete` at once and returns 0.

### Query Bundle Data

```cpp
// C++ pointer access (returns nullptr if not cached)
const FSGDynamicTextAssetBundleData* GetSGDTAssetBundleData(const FSGDynamicTextAssetId& Id) const;

// Blueprint-accessible copy version
UFUNCTION(BlueprintPure, Category = "Dynamic Text Asset|Bundles")
bool GetSGDTAssetBundleDataCopy(const FSGDynamicTextAssetId& Id,
    FSGDynamicTextAssetBundleData& OutBundleData) const;

// Gather all paths for a bundle across the entire cache
UFUNCTION(BlueprintPure, Category = "Dynamic Text Asset|Bundles")
void GetAllPathsForSGDTBundle(FName BundleName, TArray<FSoftObjectPath>& OutPaths) const;
```

## Server Type Override API

The subsystem exposes server-driven type override management for runtime builds.

```cpp
// Apply server-provided type overrides to the type registry
void ApplyServerTypeOverrides(const TSharedPtr<FJsonObject>& ServerData);

// Clear all server type overrides, reverting to local-only type resolution
void ClearServerTypeOverrides();

// Fetch overrides from the server interface and apply them
void FetchAndApplyServerTypeOverrides(FOnServerTypeOverridesComplete OnComplete = FOnServerTypeOverridesComplete());
```

These are no-ops in editor builds (server overlay is runtime-only). See [Type Manifest System](../Advanced/TypeManifestSystem.md) for details on the override JSON format.

## Instanced Class Tracking

The subsystem tracks `UClass` references used by instanced sub-objects on cached DTAs. This prevents garbage collection from collecting classes while any cached DTA still uses them.

```cpp
// Total unique instanced object UClass references across all cached DTAs
UFUNCTION(BlueprintPure, Category = "Dynamic Text Asset|Diagnostics")
int32 GetTrackedInstancedClassCount() const;

// Deduplicated set of all tracked UClass references
UFUNCTION(BlueprintPure, Category = "Dynamic Text Asset|Diagnostics")
TSet<UClass*> GetAllTrackedInstancedClasses() const;

// Tracked UClass references for a specific DTA
UFUNCTION(BlueprintPure, Category = "Dynamic Text Asset|Diagnostics")
TArray<UClass*> GetTrackedInstancedClassesForId(const FSGDynamicTextAssetId& Id) const;
```

When a DTA is removed from cache via `RemoveFromCache()` and its instanced object classes drop to zero references, the `OnInstancedClassesReleased` delegate broadcasts with an `FSGInstancedClassReleaseContext` containing the removed asset ID, released classes, and remaining tracked class count. This is not broadcast during `ClearCache()` (bulk/shutdown operation).

## Delegates

| Delegate | Signature | Description |
|----------|-----------|-------------|
| `FOnDynamicTextAssetLoaded` | `(const TScriptInterface<ISGDynamicTextAssetProvider>& Provider, bool bSuccess)` | Callback for async load completion |
| `FOnDynamicTextAssetCached` | `(const TScriptInterface<ISGDynamicTextAssetProvider>& Provider)` | Broadcast when a provider is added to cache. Dynamic multicast, bindable in Blueprints via `OnDynamicTextAssetCached`. |
| `FOnInstancedClassesReleased` | `(const FSGInstancedClassReleaseContext& Context)` | Broadcast when instanced object classes drop to zero references after a DTA is removed via `RemoveFromCache`. Dynamic multicast, bindable in Blueprints. |

## Server Interface Integration

The subsystem always maintains a valid `ServerInterface` member (never null). 
On initialization, it creates a `USGDynamicTextAssetServerNullInterface` that provides immediate no-op responses. 
This **null object pattern** eliminates null checks throughout the loading flow if no real server backend is configured, 
the null interface causes loading to fall through to local files.

```cpp
void USGDynamicTextAssetSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    ServerInterface = NewObject<USGDynamicTextAssetServerNullInterface>(this);
}
```

See [Server Interface](../Server/ServerInterface.md) for implementation details.

## Loading Flow

1. **Check cache**: If the ID is already cached, return immediately.
2. **Check server**: Query the server interface for updates (no-op if using null interface).
3. **Apply server data**: If the server provides updated data, use it instead of the local file.
4. **Locate file**: Find the file path (provided directly or via file system scan).
5. **Read file**: Read raw contents via `ReadRawFileContents` (handles binary decompression transparently, returns `SerializerTypeId` for binary files).
6. **Resolve serializer**: For binary files, use `FindSerializerForTypeId` with the embedded TypeId. For text files, use `FindSerializerForFile` to match by extension.
7. **Deserialize**: Parse contents, instantiate the object, populate UPROPERTY fields. Trigger migration if needed.
8. **Post load**: Call `PostDynamicTextAssetLoaded()` for custom initialization.
9. **Cache**: Add to `LoadedObjects` mapping and then broadcast `OnDynamicTextAssetCached`.

## Usage Example

```cpp
void AMyGameMode::BeginPlay()
{
    Super::BeginPlay();

    USGDynamicTextAssetSubsystem* Subsystem =
        GetGameInstance()->GetSubsystem<USGDynamicTextAssetSubsystem>();

    // Listen for new providers added to cache
    Subsystem->OnDynamicTextAssetCached.AddDynamic(this, &AMyGameMode::OnDynamicTextAssetCached);

    // Bulk load all weapons at startup
    int32 LoadedCount = Subsystem->LoadAllDynamicTextAssetsOfClass(UWeaponData::StaticClass());
    UE_LOG(LogTemp, Log, TEXT("Loaded %d weapon dynamic text assets"), LoadedCount);
}
```

## Cache Events

```cpp
UPROPERTY(BlueprintAssignable, Category = "Dynamic Text Asset|Events")
FOnDynamicTextAssetCached OnDynamicTextAssetCached;
```

This multicast delegate fires whenever a provider is added to the cache via `AddToCache()`. Subscribe to react to cache additions in both C++ and Blueprints.

## Async Load Status

Two methods provide visibility into pending async operations:

```cpp
// True if any async loads are in flight
bool IsAsyncLoadInProgress() const { return PendingAsyncLoads.GetValue() > 0; }

// Number of pending async operations
int32 GetPendingAsyncLoadCount() const { return PendingAsyncLoads.GetValue(); }
```

The `PendingAsyncLoads` counter is an `FThreadSafeCounter` (atomic), safe to read from any thread. It is incremented before dispatching to the thread pool. The internal game-thread loader decrements on entry, before deserialization, caching, and completion callbacks. A by-Id load that finds no file bypasses that loader and decrements before its failure callback while the subsystem is valid. Use completion callbacks, not a zero count alone, to consume a load's result.

See [Async Loading and Threading](../Advanced/AsyncLoadingAndThreading.md) for the full async pipeline details.

## Splitscreen Support

The subsystem is a `UGameInstanceSubsystem`, so **one instance exists per `UGameInstance`**. In splitscreen, all local players share the same `UGameInstance` and therefore share the same subsystem, the same `LoadedObjects` cache, and the same loaded data. No special handling is required.

This is the correct behavior for a static game data system. Weapon stats, item definitions, quest data, etc. are shared data, not per-player data. If Player 1 loads a dynamic text asset, Player 2 gets it from cache instantly.

| Aspect | Behavior |
|--------|----------|
| Subsystem instances | One per `UGameInstance` (shared across all local players) |
| Cache | Single `LoadedObjects` map shared by all local players |
| Asset data | Shared and read-only, identical for all players |
| Thread safety | All cache operations happen on the game thread |
| `FSGDynamicTextAssetRef` resolution | Resolves via `UGameInstance`, identical for all local players |

If your game requires **per-player data variants** (e.g., player-specific loadout configurations), manage that at the game logic layer rather than in the plugin. The plugin provides the shared base data that all players read from.

[Back to Table of Contents](../TableOfContents.md)
