// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Turns numbers into text without losing digits.
 * The YAML and the XML serializer both use it. It is private, so it is no promise to game projects.
 */
namespace SGDTANumberText
{
	/**
	 * Returns the shortest text of 15, 16 or 17 digits that reads back as exactly the same number.
	 * Very small and very large numbers have an exponent, and whole numbers have no point.
	 *
	 * @param Value The number. It must be finite, because NaN is never equal to itself.
	 * @return The text of the number
	 */
	FString ToShortestExactText(double Value);

	/**
	 * Returns a text that reads back as exactly the same number.
	 * Keeps the text of the engine (1.5, 42.0) when it is already exact or when the number is not finite.
	 *
	 * @param Value The number, which can also be infinite or NaN
	 * @return The text of the number
	 */
	FString ToExactText(double Value);
}
