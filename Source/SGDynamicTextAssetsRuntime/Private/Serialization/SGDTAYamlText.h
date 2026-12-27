// Copyright Start Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

THIRD_PARTY_INCLUDES_START
#include <fkYAML/node.hpp>
THIRD_PARTY_INCLUDES_END

/**
 * Writes YAML text without losing values. All plugin code writes YAML with this function.
 * It is private, so it is no promise to game projects.
 */
namespace SGDTAYamlText
{
	/**
	 * Writes a node as YAML text.
	 * fkYAML writes decimal numbers with only six digits, and it writes a text that ends with a colon in a form that it
	 * cannot read back. This function keeps all digits and puts such a text in double quotes. The rest of the layout,
	 * with anchors, tags and aliases, is the one of fkYAML.
	 * Throws the exceptions of fkYAML.
	 *
	 * @param Node The root node. It is changed by the call, so it must not be used afterwards.
	 * @return The YAML text (UTF-8)
	 */
	std::string Write(fkyaml::node&& Node);
}
