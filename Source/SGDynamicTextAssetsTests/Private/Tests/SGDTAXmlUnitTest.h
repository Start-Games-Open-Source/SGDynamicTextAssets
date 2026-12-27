// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/SGDynamicTextAsset.h"
#include "Core/SGDynamicTextAssetRef.h"
#include "GameplayTagContainer.h"

#include "SGDTAXmlUnitTest.generated.h"

/**
 * Minimal struct for XML serializer nested USTRUCT round-trip tests.
 */
USTRUCT()
struct FTestXmlItemStats
{
	GENERATED_BODY()

	/** Base armor rating. */
	UPROPERTY()
	int32 BaseArmor = 0;

	/** Maximum durability. */
	UPROPERTY()
	int32 MaxDurability = 0;

	/** Text with white space that the XML parser of the engine does not keep. */
	UPROPERTY()
	FString Note;
};

/**
 * Extended USGDynamicTextAsset subclass for XML serializer unit testing.
 * Adds complex-type properties (TArray, TMap, TSet, nested struct, soft ref)
 * to cover all required round-trip test cases for FSGDynamicTextAssetXmlSerializer.
 * Editor-only, not exposed to Blueprint.
 */
UCLASS(NotBlueprintable, NotBlueprintType, MinimalAPI, Hidden, ClassGroup = "Start Games")
class USGDynamicTextAssetXmlUnitTest : public USGDynamicTextAsset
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
	FTestXmlItemStats TestStats;

	/** Test soft object reference for TSoftObjectPtr round-trip. */
	UPROPERTY()
	TSoftObjectPtr<UObject> TestMeshRef;

	/** Test dynamic text asset reference for FSGDynamicTextAssetRef round-trip (ID only). */
	UPROPERTY()
	FSGDynamicTextAssetRef TestRef;

	/** Test doubles that need up to 17 digits, and doubles with a short text. */
	UPROPERTY()
	TArray<double> TestPreciseDoubles;

	/** Test floats that need up to 17 digits as a double. */
	UPROPERTY()
	TArray<float> TestPreciseFloats;

	/** Test text with several lines. */
	UPROPERTY()
	FString TestDescription;

	/** Test texts with white space that the XML parser of the engine does not keep. */
	UPROPERTY()
	TArray<FString> TestTexts;

	/** Test map with keys that cannot be the name of an XML element. */
	UPROPERTY()
	TMap<FString, int32> TestSpecialKeys;

	/** Test map whose values are texts with white space. */
	UPROPERTY()
	TMap<FString, FString> TestTextMap;

	/** Test gameplay tag round-trip. A tag has a text import, but no text export. */
	UPROPERTY()
	FGameplayTag TestGameplayTag;

	/** Test gameplay tag container round-trip. */
	UPROPERTY()
	FGameplayTagContainer TestGameplayTags;
};
