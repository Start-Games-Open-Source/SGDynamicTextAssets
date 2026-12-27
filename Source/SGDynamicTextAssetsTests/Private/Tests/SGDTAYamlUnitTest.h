// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/SGDynamicTextAsset.h"
#include "Core/SGDynamicTextAssetRef.h"
#include "GameplayTagContainer.h"

#include "SGDTAYamlUnitTest.generated.h"

/**
 * Minimal struct for YAML serializer nested USTRUCT round-trip tests.
 */
USTRUCT()
struct FTestYamlItemStats
{
	GENERATED_BODY()

	/** Base armor rating. */
	UPROPERTY()
	int32 BaseArmor = 0;

	/** Maximum durability. */
	UPROPERTY()
	int32 MaxDurability = 0;
};

/**
 * Struct for YAML texts that end with a colon.
 * The first and the last entry by name are texts, because the place of such a text in its block matters.
 */
USTRUCT()
struct FTestYamlColonTexts
{
	GENERATED_BODY()

	/** First entry of the block in the file. */
	UPROPERTY()
	FString AlphaText;

	/** Entry between the two texts. */
	UPROPERTY()
	int32 MiddleCount = 0;

	/** Last entry of the block in the file. */
	UPROPERTY()
	FString OmegaText;
};

/**
 * Extended USGDynamicTextAsset subclass for YAML serializer unit testing.
 * Adds complex-type properties (TArray, TMap, TSet, nested struct, soft ref)
 * to cover all required round-trip test cases for FSGDynamicTextAssetYamlSerializer.
 * Editor-only, not exposed to Blueprint.
 */
UCLASS(NotBlueprintable, NotBlueprintType, MinimalAPI, Hidden, ClassGroup = "Start Games")
class USGDynamicTextAssetYamlUnitTest : public USGDynamicTextAsset
{
	GENERATED_BODY()

public:

	/** Test float property for basic round-trip. */
	UPROPERTY()
	float TestDamage = 0.0f;

	/** Test string property for basic round-trip. */
	UPROPERTY()
	FString TestName;

	/** Test integer property for basic round-trip. */
	UPROPERTY()
	int32 TestCount = 0;

	/** Test array property for TArray<FString> round-trip. */
	UPROPERTY()
	TArray<FString> TestTags;

	/** Test map property for TMap<FString, int32> round-trip. */
	UPROPERTY()
	TMap<FString, int32> TestAttributes;

	/** Test set property for TSet<FString> round-trip. */
	UPROPERTY()
	TSet<FString> TestKeywords;

	/** Test nested struct property for USTRUCT round-trip. */
	UPROPERTY()
	FTestYamlItemStats TestStats;

	/** Test soft object reference for TSoftObjectPtr round-trip. */
	UPROPERTY()
	TSoftObjectPtr<UObject> TestMeshRef;

	/** Test dynamic text asset reference for FSGDynamicTextAssetRef round-trip (ID only). */
	UPROPERTY()
	FSGDynamicTextAssetRef TestRef;

	/** Test doubles that need up to 17 digits. */
	UPROPERTY()
	TArray<double> TestPreciseDoubles;

	/** Test floats that need up to 17 digits as a double. */
	UPROPERTY()
	TArray<float> TestPreciseFloats;

	/** Test texts with an entry that ends with a colon. */
	UPROPERTY()
	TArray<FString> TestColonTexts;

	/** Test struct with texts that end with a colon. */
	UPROPERTY()
	FTestYamlColonTexts TestColonStruct;

	/** Test array of structs with texts that end with a colon. */
	UPROPERTY()
	TArray<FTestYamlColonTexts> TestColonStructs;

	/** Test gameplay tag round-trip. A tag has a text import, but no text export. */
	UPROPERTY()
	FGameplayTag TestGameplayTag;

	/** Test gameplay tag container round-trip. */
	UPROPERTY()
	FGameplayTagContainer TestGameplayTags;
};
