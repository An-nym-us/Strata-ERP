// Reading, copying and writing XML whole or not at all. Where the library used here (pugixml) finds no memory, it leaves out
// what did not fit and says nothing, or says it in an answer that is easily not looked at; a part of a view copied without its
// `groups` would be shown to everybody. Each of these throws std::bad_alloc instead: it is no fault of the view.
#pragma once

#include <pugixml.hpp>

#include <string>
#include <string_view>

namespace Strata::Core
{

	// What the library answers when it is to keep something: a name, a value, a variable.
	void RequireWritten(bool bWritten);

	// Reads a text as the library does, and answers what it does: what is no XML is for the caller to refuse or leave.
	pugi::xml_parse_result ReadXml(pugi::xml_document& Document, std::string_view Text, pugi::xml_encoding Encoding = pugi::encoding_auto);

	// That a copy holds every name, value and text of its original.
	void RequireWholeCopy(const pugi::xml_node& Copy, const pugi::xml_node& Original);
	// Puts a copy of an element last inside another, or in a document.
	pugi::xml_node AppendWholeCopy(pugi::xml_node& To, const pugi::xml_node& Original);

	// Sets an attribute, a new one where the element has none of that name.
	void WriteAttribute(pugi::xml_node Node, const char* Name, const std::string& Value);

	// An element with all that is in it, as text: without a space added, or indented for a person to read.
	std::string PrintedXml(const pugi::xml_node& Node, bool bIndented = false);

} // namespace Strata::Core
