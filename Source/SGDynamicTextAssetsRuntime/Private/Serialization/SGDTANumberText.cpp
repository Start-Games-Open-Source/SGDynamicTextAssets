// Copyright Start Games, Inc. All Rights Reserved.

#include "Serialization/SGDTANumberText.h"

namespace SGDTANumberText
{
	FString ToShortestExactText(double Value)
	{
		FString text = FString::Printf(TEXT("%.15g"), Value);
		if (FCString::Atod(*text) == Value)
		{
			return text;
		}

		text = FString::Printf(TEXT("%.16g"), Value);
		if (FCString::Atod(*text) == Value)
		{
			return text;
		}

		// 17 digits are always enough for a double
		return FString::Printf(TEXT("%.17g"), Value);
	}

	FString ToExactText(double Value)
	{
		// The engine writes only six places after the point
		const FString engineText = FString::SanitizeFloat(Value);
		if (!FMath::IsFinite(Value))
		{
			return engineText;
		}

		if (FCString::Atod(*engineText) == Value)
		{
			return engineText;
		}

		return ToShortestExactText(Value);
	}
}
