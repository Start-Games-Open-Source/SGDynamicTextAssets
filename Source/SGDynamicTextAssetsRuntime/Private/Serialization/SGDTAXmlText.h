// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class FXmlNode;

/**
 * Writes texts and names so that the XML parser of the engine gives them back unchanged, and reads them again.
 * The parser ends the name of an element at a space, joins the words of a text with one space,
 * and does not decode the text of an element.
 * The XML serializer and the per-property bundle extender both use it. It is private, so it is no promise to game projects.
 */
namespace SGDTAXmlText
{
	/**
	 * Escapes a text for the content of an element.
	 * White space that the parser would change becomes a character reference, for example &#10; for a line break.
	 * A single space between two words stays as it is.
	 *
	 * @param Text The text to escape
	 * @return The text for the file
	 */
	FString Escape(const FString& Text);

	/**
	 * Decodes the content of an element: the five names of XML, and decimal and hexadecimal character references.
	 * Decodes each place only once. An unknown reference stays as it is.
	 *
	 * @param Text The content as the parser gives it
	 * @return The decoded text
	 */
	FString Unescape(const FString& Text);

	/**
	 * Escapes a text for the value of an attribute, only with character references.
	 * The parser decodes the five names in an attribute itself, some of them twice, but leaves character references alone.
	 * Use Unescape for the value that the parser gives.
	 *
	 * @param Text The text to escape
	 * @return The text for the file, without the quotes around it
	 */
	FString EscapeAttribute(const FString& Text);

	/**
	 * Returns true if the parser gives back the name of an element unchanged.
	 * This is not the same as a valid XML name: the parser also accepts names such as 1 or R&D.
	 *
	 * @param Name The name to check
	 * @return True if the name can be the tag of an element
	 */
	bool CanBeElementName(const FString& Name);

	/**
	 * Returns the start tag of an element with a name, without the brackets.
	 * A name that cannot be a tag is in the attribute "key" of an Item element.
	 *
	 * @param Name The name of the element
	 * @param OutEndTag Gets the tag for the end of the element
	 * @return The name, or for example Item key="Fire Sword"
	 */
	FString MakeStartTag(const FString& Name, FString& OutEndTag);

	/**
	 * Returns the name of an element: the attribute "key" of an Item element, or the tag of any other element.
	 *
	 * @param Node The element
	 * @return The name, which is empty when the attribute is there but empty
	 */
	FString GetElementName(const FXmlNode& Node);

	/**
	 * Finds the first child with a name. Upper and lower case do not matter.
	 *
	 * @param Node The parent
	 * @param Name The name to look for
	 * @return The child, or null when there is none
	 */
	const FXmlNode* FindChildByName(const FXmlNode& Node, const FString& Name);

#if WITH_EDITOR
	/**
	 * Finds the elements in the data section of a file whose name or text the parser cuts.
	 * Looks at the text of the file, because the parser gives only what is left.
	 *
	 * @param FileText The text of a file that the parser can load
	 * @return The path of each such element below the data section
	 */
	TArray<FString> FindCutElements(const FString& FileText);
#endif
}
