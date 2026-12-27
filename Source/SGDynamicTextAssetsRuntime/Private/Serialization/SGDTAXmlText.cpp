// Copyright Start Games, Inc. All Rights Reserved.

#include "Serialization/SGDTAXmlText.h"

#include "Misc/Parse.h"
#include "XmlFile.h"
#include "XmlNode.h"

namespace SGDTAXmlTextInternals
{
	/** Tag of an element whose name is in its attribute. Lists have the same tag, but without the attribute. */
	static const TCHAR* ITEM_TAG = TEXT("Item");

	/** Attribute with the name of an element. */
	static const TCHAR* KEY_ATTRIBUTE = TEXT("key");

	/** A longer text between & and ; is no character reference. */
	static constexpr int32 MAX_REFERENCE_LENGTH = 12;

	/** Returns true for all characters that the parser of the engine reads as white space. */
	bool IsParserWhiteSpace(TCHAR Character)
	{
		return Character <= TEXT(' ');
	}

	bool IsLineBreak(TCHAR Character)
	{
		return Character == TEXT('\n') || Character == TEXT('\r');
	}

	void AppendReference(FString& OutText, TCHAR Character)
	{
		OutText += FString::Printf(TEXT("&#%d;"), static_cast<int32>(Character));
	}

	/**
	 * Decodes the text between & and ;.
	 *
	 * @param Reference The text, for example lt, #10 or #xA
	 * @param OutText Gets the decoded character at its end
	 * @return False if the reference is unknown. OutText is then unchanged.
	 */
	bool AppendDecodedReference(const FString& Reference, FString& OutText)
	{
		if (!Reference.StartsWith(TEXT("#"), ESearchCase::CaseSensitive))
		{
			struct FNamedCharacter
			{
				const TCHAR* Name;
				TCHAR Character;
			};
			static const FNamedCharacter namedCharacters[] = {
				{ TEXT("amp"), TEXT('&') },
				{ TEXT("lt"), TEXT('<') },
				{ TEXT("gt"), TEXT('>') },
				{ TEXT("quot"), TEXT('"') },
				{ TEXT("apos"), TEXT('\'') }
			};
			for (const FNamedCharacter& namedCharacter : namedCharacters)
			{
				if (Reference.Equals(namedCharacter.Name, ESearchCase::CaseSensitive))
				{
					OutText.AppendChar(namedCharacter.Character);
					return true;
				}
			}
			return false;
		}

		const bool bHexadecimal = Reference.Len() > 1 && Reference[1] == TEXT('x');
		const int32 firstDigit = bHexadecimal ? 2 : 1;
		if (Reference.Len() <= firstDigit)
		{
			return false;
		}

		const uint32 base = bHexadecimal ? 16 : 10;
		uint32 codePoint = 0;
		for (int32 index = firstDigit; index < Reference.Len(); ++index)
		{
			const TCHAR digit = Reference[index];
			const bool bValidDigit = bHexadecimal ? FChar::IsHexDigit(digit) : FChar::IsDigit(digit);
			if (!bValidDigit)
			{
				return false;
			}
			codePoint = codePoint * base + static_cast<uint32>(FParse::HexDigit(digit));
			if (codePoint > 0x10FFFF)
			{
				return false;
			}
		}

		// Zero would end the text, and one half of a surrogate pair is no character
		if (codePoint == 0 || (codePoint >= 0xD800 && codePoint <= 0xDFFF))
		{
			return false;
		}

		if (sizeof(TCHAR) == 2 && codePoint > 0xFFFF)
		{
			const uint32 pairValue = codePoint - 0x10000;
			OutText.AppendChar(static_cast<TCHAR>(0xD800 + (pairValue >> 10)));
			OutText.AppendChar(static_cast<TCHAR>(0xDC00 + (pairValue & 0x3FF)));
		}
		else
		{
			OutText.AppendChar(static_cast<TCHAR>(codePoint));
		}
		return true;
	}

#if WITH_EDITOR
	/** An element whose end is not read yet. */
	struct FOpenElement
	{
		/** Tag and attributes, for the path in the message. */
		FString DisplayName;

		/** Place of the first character after the start tag. */
		int32 ContentStart = 0;

		bool bEmptyTag = false;

		/** The element is already in the result, so its text is not checked. */
		bool bNameCut = false;

		bool bHasChildren = false;
	};

	/**
	 * Splits a text into words like the parser of the engine.
	 * A quote keeps white space together until the next quote or the end of the line, but not at the start of a word.
	 */
	TArray<FString> SplitIntoWords(const FString& Text)
	{
		TArray<FString> words;
		bool bInWord = false;
		bool bInQuotes = false;
		for (const TCHAR character : Text)
		{
			if (IsLineBreak(character))
			{
				bInWord = false;
				bInQuotes = false;
				continue;
			}
			if (IsParserWhiteSpace(character) && !bInQuotes)
			{
				bInWord = false;
				continue;
			}

			if (!bInWord)
			{
				words.AddDefaulted();
				bInWord = true;
			}
			else if (character == TEXT('"'))
			{
				bInQuotes = !bInQuotes;
			}
			words.Last().AppendChar(character);
		}
		return words;
	}

	/** Removes all comments. A comment without an end is no comment for the parser. */
	FString RemoveComments(const FString& Text)
	{
		static const FString commentStart = TEXT("<!--");
		static const FString commentEnd = TEXT("-->");

		FString result;
		int32 position = 0;
		while (position < Text.Len())
		{
			const int32 start = Text.Find(commentStart, ESearchCase::CaseSensitive, ESearchDir::FromStart, position);
			const int32 end = start == INDEX_NONE ? INDEX_NONE
				: Text.Find(commentEnd, ESearchCase::CaseSensitive, ESearchDir::FromStart, start + commentStart.Len());
			if (end == INDEX_NONE)
			{
				break;
			}
			result += Text.Mid(position, start - position);
			position = end + commentEnd.Len();
		}
		return result + Text.Mid(position);
	}

	/** Returns the place of the bracket that ends a tag, or INDEX_NONE. A bracket between two quotes does not end it. */
	int32 FindTagEnd(const FString& Text, int32 TagStart)
	{
		bool bInWord = false;
		bool bInQuotes = false;
		for (int32 index = TagStart; index < Text.Len(); ++index)
		{
			const TCHAR character = Text[index];
			if (IsLineBreak(character))
			{
				bInWord = false;
				bInQuotes = false;
			}
			else if (bInQuotes)
			{
				bInQuotes = character != TEXT('"');
			}
			else if (character == TEXT('>'))
			{
				return index;
			}
			else if (IsParserWhiteSpace(character))
			{
				bInWord = false;
			}
			else
			{
				bInQuotes = bInWord && character == TEXT('"');
				bInWord = true;
			}
		}
		return INDEX_NONE;
	}

	/** Returns true if a word is an attribute with a value in quotes. */
	bool IsAttribute(const FString& Word)
	{
		int32 equalsIndex = INDEX_NONE;
		if (!Word.FindChar(TEXT('='), equalsIndex) || equalsIndex == 0)
		{
			return false;
		}
		const FString value = Word.Mid(equalsIndex + 1);
		return value.Len() >= 2 && (value[0] == TEXT('"') || value[0] == TEXT('\'')) && value[value.Len() - 1] == value[0];
	}

	/** Returns true if the parser does not give back the whole name in a start tag. */
	bool IsNameCut(const FString& TagText, bool bSelfClosing)
	{
		if (TagText.IsEmpty() || IsParserWhiteSpace(TagText[0]))
		{
			return true;
		}

		const TArray<FString> words = SplitIntoWords(TagText);
		for (int32 index = 1; index < words.Num(); ++index)
		{
			if (!IsAttribute(words[index]))
			{
				return true;
			}
		}

		// A space at the end of the name. Before the end of an empty element it is a common way to write it.
		return words.Num() == 1 && !bSelfClosing && IsParserWhiteSpace(TagText[TagText.Len() - 1]);
	}

	/** Returns true if the parser does not give back the whole text of an element without children. */
	bool IsTextCut(const FString& Content)
	{
		const TArray<FString> words = SplitIntoWords(Content);
		if (words.IsEmpty())
		{
			// Empty lists, maps and structs have a line break between their tags
			int32 lineBreakIndex = INDEX_NONE;
			return !Content.IsEmpty() && !Content.FindChar(TEXT('\n'), lineBreakIndex) && !Content.FindChar(TEXT('\r'), lineBreakIndex);
		}
		return !Content.Equals(FString::Join(words, TEXT(" ")), ESearchCase::CaseSensitive);
	}
#endif
}

FString SGDTAXmlText::Escape(const FString& Text)
{
	using namespace SGDTAXmlTextInternals;

	FString result;
	result.Reserve(Text.Len());
	for (int32 index = 0; index < Text.Len(); ++index)
	{
		const TCHAR character = Text[index];
		switch (character)
		{
			case TEXT('&'):
			{
				result += TEXT("&amp;");
				break;
			}
			case TEXT('<'):
			{
				result += TEXT("&lt;");
				break;
			}
			case TEXT('>'):
			{
				result += TEXT("&gt;");
				break;
			}
			case TEXT('"'):
			{
				result += TEXT("&quot;");
				break;
			}
			case TEXT('\''):
			{
				result += TEXT("&apos;");
				break;
			}
			case TEXT(' '):
			{
				if (index == 0 || index == Text.Len() - 1 || IsParserWhiteSpace(Text[index - 1]))
				{
					AppendReference(result, character);
				}
				else
				{
					result.AppendChar(character);
				}
				break;
			}
			default:
			{
				if (IsParserWhiteSpace(character))
				{
					AppendReference(result, character);
				}
				else
				{
					result.AppendChar(character);
				}
				break;
			}
		}
	}
	return result;
}

FString SGDTAXmlText::Unescape(const FString& Text)
{
	using namespace SGDTAXmlTextInternals;

	FString result;
	result.Reserve(Text.Len());
	int32 position = 0;
	while (position < Text.Len())
	{
		if (Text[position] == TEXT('&'))
		{
			const int32 lastPosition = FMath::Min(position + MAX_REFERENCE_LENGTH, Text.Len() - 1);
			int32 endPosition = position + 1;
			while (endPosition <= lastPosition && Text[endPosition] != TEXT(';'))
			{
				++endPosition;
			}
			if (endPosition <= lastPosition
				&& AppendDecodedReference(Text.Mid(position + 1, endPosition - position - 1), result))
			{
				position = endPosition + 1;
				continue;
			}
		}
		result.AppendChar(Text[position]);
		++position;
	}
	return result;
}

FString SGDTAXmlText::EscapeAttribute(const FString& Text)
{
	using namespace SGDTAXmlTextInternals;

	FString result;
	result.Reserve(Text.Len());
	for (const TCHAR character : Text)
	{
		if (character < TEXT(' ') || character == TEXT('&') || character == TEXT('<')
			|| character == TEXT('>') || character == TEXT('"'))
		{
			AppendReference(result, character);
		}
		else
		{
			result.AppendChar(character);
		}
	}
	return result;
}

bool SGDTAXmlText::CanBeElementName(const FString& Name)
{
	// The parser reads <!-- as the start of a comment only when the file has the end of one too
	if (Name.IsEmpty() || Name.StartsWith(TEXT("!--"), ESearchCase::CaseSensitive))
	{
		return false;
	}

	bool bOnlySafeCharacters = true;
	for (const TCHAR character : Name)
	{
		const bool bSafe = (character >= TEXT('a') && character <= TEXT('z'))
			|| (character >= TEXT('A') && character <= TEXT('Z'))
			|| (character >= TEXT('0') && character <= TEXT('9'))
			|| character == TEXT('_');
		if (!bSafe)
		{
			bOnlySafeCharacters = false;
			break;
		}
	}
	if (bOnlySafeCharacters)
	{
		return true;
	}

	// Ask the parser itself, because it has its own rules
	const FXmlFile testFile(FString::Printf(TEXT("<%s>x</%s>"), *Name, *Name), EConstructMethod::ConstructFromBuffer);
	const FXmlNode* testNode = testFile.IsValid() ? testFile.GetRootNode() : nullptr;
	return testNode && testNode->GetTag().Equals(Name, ESearchCase::CaseSensitive)
		&& testNode->GetContent().Equals(TEXT("x"), ESearchCase::CaseSensitive);
}

FString SGDTAXmlText::MakeStartTag(const FString& Name, FString& OutEndTag)
{
	using namespace SGDTAXmlTextInternals;

	if (CanBeElementName(Name))
	{
		OutEndTag = Name;
		return Name;
	}
	OutEndTag = ITEM_TAG;
	return FString::Printf(TEXT("%s %s=\"%s\""), ITEM_TAG, KEY_ATTRIBUTE, *EscapeAttribute(Name));
}

FString SGDTAXmlText::GetElementName(const FXmlNode& Node)
{
	using namespace SGDTAXmlTextInternals;

	if (Node.GetTag() == ITEM_TAG)
	{
		// GetAttribute gives the same empty text for a missing and for an empty attribute
		for (const FXmlAttribute& attribute : Node.GetAttributes())
		{
			if (attribute.GetTag() == KEY_ATTRIBUTE)
			{
				return Unescape(attribute.GetValue());
			}
		}
	}
	return Node.GetTag();
}

const FXmlNode* SGDTAXmlText::FindChildByName(const FXmlNode& Node, const FString& Name)
{
	for (const FXmlNode* child : Node.GetChildrenNodes())
	{
		if (child && GetElementName(*child).Equals(Name, ESearchCase::IgnoreCase))
		{
			return child;
		}
	}
	return nullptr;
}

#if WITH_EDITOR
TArray<FString> SGDTAXmlText::FindCutElements(const FString& FileText)
{
	using namespace SGDTAXmlTextInternals;

	// The root and the data section are the first two open elements
	static constexpr int32 DATA_DEPTH = 2;

	const FString text = RemoveComments(FileText);
	TArray<FString> cutElements;
	TArray<FOpenElement> openElements;

	const auto isInData = [&openElements]()
	{
		return openElements.Num() >= DATA_DEPTH && openElements[DATA_DEPTH - 1].DisplayName == TEXT("data");
	};
	const auto addCutElement = [&openElements, &cutElements](const FString& LastName)
	{
		FString path;
		for (int32 index = DATA_DEPTH; index < openElements.Num(); ++index)
		{
			path += openElements[index].DisplayName + TEXT("/");
		}
		cutElements.Add(path + LastName);
	};

	int32 position = 0;
	while (position < text.Len())
	{
		if (text[position] != TEXT('<'))
		{
			++position;
			continue;
		}

		const int32 tagStart = position;
		const int32 tagEnd = FindTagEnd(text, tagStart + 1);
		if (tagEnd == INDEX_NONE)
		{
			break;
		}
		position = tagEnd + 1;
		FString tagText = text.Mid(tagStart + 1, tagEnd - tagStart - 1);

		// The lines above the root
		if (openElements.IsEmpty() && (tagText.StartsWith(TEXT("?")) || tagText.StartsWith(TEXT("!"))))
		{
			continue;
		}

		if (tagText.StartsWith(TEXT("/")))
		{
			if (openElements.IsEmpty())
			{
				continue;
			}
			if (tagText.Len() == 1 && !openElements.Last().bEmptyTag)
			{
				// This does not end an element: it is an empty value whose name is empty too
				if (isInData())
				{
					addCutElement(TEXT("</>"));
				}
				continue;
			}
			const FOpenElement closedElement = openElements.Pop();
			if (isInData() && !closedElement.bNameCut && !closedElement.bHasChildren
				&& IsTextCut(text.Mid(closedElement.ContentStart, tagStart - closedElement.ContentStart)))
			{
				addCutElement(closedElement.DisplayName);
			}
			continue;
		}

		const bool bSelfClosing = tagText.EndsWith(TEXT("/"));
		if (bSelfClosing)
		{
			tagText.LeftChopInline(1);
		}

		FOpenElement element;
		element.DisplayName = tagText.IsEmpty() ? FString(TEXT("<>")) : FString::Join(SplitIntoWords(tagText), TEXT(" "));
		element.ContentStart = position;
		element.bEmptyTag = tagText.IsEmpty();
		element.bNameCut = isInData() && IsNameCut(tagText, bSelfClosing);
		if (element.bNameCut)
		{
			addCutElement(element.DisplayName);
		}

		if (!openElements.IsEmpty())
		{
			openElements.Last().bHasChildren = true;
		}
		if (!bSelfClosing)
		{
			openElements.Add(MoveTemp(element));
		}
	}
	return cutElements;
}
#endif
