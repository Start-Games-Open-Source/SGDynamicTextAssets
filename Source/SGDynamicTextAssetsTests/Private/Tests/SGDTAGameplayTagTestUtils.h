// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#include "GameplayTagContainer.h"
#include "UObject/UnrealType.h"

/**
 * Gameplay tags for the JSON, XML and YAML tests.
 */
namespace SGDTAGameplayTagTestUtils
{
	/**
	 * Creates a tag without registering it.
	 * A registered tag would show in the tag picker of every project that uses the plugin.
	 */
	inline FGameplayTag MakeTag(const TCHAR* TagText)
	{
		FGameplayTag tag;
		const FNameProperty* nameProperty = FindFProperty<FNameProperty>(FGameplayTag::StaticStruct(), TEXT("TagName"));
		if (ensure(nameProperty))
		{
			nameProperty->SetPropertyValue_InContainer(&tag, FName(TagText));
		}
		return tag;
	}
}
