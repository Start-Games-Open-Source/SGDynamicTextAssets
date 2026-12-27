// Copyright Start Games, Inc. All Rights Reserved.

#include "Serialization/SGDTAYamlText.h"

#include "Misc/Guid.h"
#include "Serialization/SGDTANumberText.h"

#include <string>
#include <vector>

namespace SGDTAYamlTextInternals
{
	/** Ends the number in a placeholder, so that no placeholder is the start of another. */
	static constexpr char PLACEHOLDER_END = 'z';

	/** The texts that fkYAML cannot write itself, and the words that stand for them until it has written the rest. */
	struct FPlaceholders
	{
		/** Start of all placeholders of one call. It has a new GUID, so no text of a file contains it. */
		std::string Prefix;

		/** Final text of each placeholder, by its number. */
		std::vector<std::string> Texts;
	};

	/** Returns the number as a YAML decimal number. */
	std::string ToYamlNumber(double Value)
	{
		FString text = SGDTANumberText::ToShortestExactText(Value);

		// Without a point or an exponent, YAML reads a whole number
		int32 index = INDEX_NONE;
		if (!text.FindChar(TEXT('.'), index) && !text.FindChar(TEXT('e'), index))
		{
			text += TEXT(".0");
		}
		return std::string(TCHAR_TO_UTF8(*text));
	}

	/** Returns true for a text that ends with a colon and that fkYAML writes without quotes. */
	bool NeedsQuotes(const std::string& Text)
	{
		if (Text.empty() || Text.back() != ':')
		{
			return false;
		}
		return fkyaml::node::serialize(fkyaml::node(Text)) == Text;
	}

	/** Puts a placeholder in the place of a value. The anchor and the tag of the value stay. */
	void ReplaceValue(fkyaml::node& Node, const std::string& Text, FPlaceholders& OutPlaceholders)
	{
		const bool bHasAnchor = Node.is_anchor();
		const std::string anchorName = bHasAnchor ? Node.get_anchor_name() : std::string();
		const bool bHasTag = Node.has_tag_name();
		const std::string tagName = bHasTag ? Node.get_tag_name() : std::string();

		Node = fkyaml::node(OutPlaceholders.Prefix + std::to_string(OutPlaceholders.Texts.size()) + PLACEHOLDER_END);
		OutPlaceholders.Texts.push_back(Text);

		// The anchor comes first, because add_anchor_name moves an existing tag away from the node
		if (bHasAnchor)
		{
			Node.add_anchor_name(anchorName);
		}
		if (bHasTag)
		{
			Node.add_tag_name(tagName);
		}
	}

	/** Replaces all values below a node that fkYAML would not write right. Keys of mappings stay as they are. */
	void ReplaceValues(fkyaml::node& Node, FPlaceholders& OutPlaceholders)
	{
		// An alias has only the name of its anchor in the file
		if (Node.is_alias())
		{
			return;
		}

		if (Node.is_sequence())
		{
			for (fkyaml::node& child : Node.as_seq())
			{
				ReplaceValues(child, OutPlaceholders);
			}
			return;
		}

		if (Node.is_mapping())
		{
			for (auto& pair : Node.as_map())
			{
				ReplaceValues(pair.second, OutPlaceholders);
			}
			return;
		}

		if (Node.is_float_number())
		{
			const double value = Node.get_value<double>();
			if (FMath::IsFinite(value))
			{
				ReplaceValue(Node, ToYamlNumber(value), OutPlaceholders);
			}
			return;
		}

		if (Node.is_string())
		{
			const std::string text = Node.get_value<std::string>();
			if (NeedsQuotes(text))
			{
				// fkYAML writes a text with a quotation mark or a backslash in quotes, so this text has none
				ReplaceValue(Node, "\"" + text + "\"", OutPlaceholders);
			}
		}
	}
}

namespace SGDTAYamlText
{
	std::string Write(fkyaml::node&& Node)
	{
		using namespace SGDTAYamlTextInternals;

		// Letters and digits only, with a letter at the start, so fkYAML writes the word without quotes
		FPlaceholders placeholders;
		placeholders.Prefix = "sgdta" + std::string(TCHAR_TO_UTF8(*FGuid::NewGuid().ToString(EGuidFormats::Digits))) + "n";
		ReplaceValues(Node, placeholders);

		const std::string written = fkyaml::node::serialize(Node);

		std::string result;
		result.reserve(written.size());
		size_t position = 0;
		while (true)
		{
			const size_t start = written.find(placeholders.Prefix, position);
			if (start == std::string::npos)
			{
				break;
			}

			const size_t numberStart = start + placeholders.Prefix.size();
			const size_t numberEnd = written.find(PLACEHOLDER_END, numberStart);
			result.append(written, position, start - position);
			result += placeholders.Texts[std::stoul(written.substr(numberStart, numberEnd - numberStart))];
			position = numberEnd + 1;
		}
		result.append(written, position, std::string::npos);
		return result;
	}
}
