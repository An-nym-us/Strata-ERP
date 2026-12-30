// Asking after each reading, copy and change of XML whether there was memory for all of it (WholeXml.h).
#include "views/WholeXml.h"
#include "views/XmlShape.h"

#include <cstddef>
#include <new>
#include <string>
#include <string_view>
#include <utility>

namespace Strata::Core
{
	namespace
	{
		// Takes what is printed as it comes. A stream would keep it to itself that there was no memory for a piece.
		struct FTextWriter : pugi::xml_writer
		{
			std::string Text{};

			void write(const void* Data, size_t Size) override
			{
				Text.append(static_cast<const char*>(Data), Size);
			}
		};
	} // namespace

	void RequireWritten(bool bWritten)
	{
		if (!bWritten)
		{
			throw std::bad_alloc();
		}
	}

	pugi::xml_parse_result ReadXml(pugi::xml_document& Document, std::string_view Text, pugi::xml_encoding Encoding)
	{
		// not fuzzed here: each caller says which fuzz target reads its texts
		const pugi::xml_parse_result Read = Document.load_buffer(Text.data(), Text.size(), pugi::parse_default, Encoding);
		RequireWritten(Read.status != pugi::status_out_of_memory);
		return Read;
	}

	// Every element and attribute has a name, and every text a letter: whatever is left out, there are fewer letters.
	void RequireWholeCopy(const pugi::xml_node& Copy, const pugi::xml_node& Original)
	{
		RequireWritten(XmlShape(Copy).Characters == XmlShape(Original).Characters);
	}

	pugi::xml_node AppendWholeCopy(pugi::xml_node& To, const pugi::xml_node& Original)
	{
		const pugi::xml_node Copy = To.append_copy(Original);
		RequireWholeCopy(Copy, Original);
		return Copy;
	}

	void WriteAttribute(pugi::xml_node Node, const char* Name, const std::string& Value)
	{
		pugi::xml_attribute Attribute = Node.attribute(Name);
		if (!Attribute)
		{
			Attribute = Node.append_attribute(Name);
			RequireWritten(Attribute.set_name(Name)); // again: whether there was memory for it the first time was not said
		}
		RequireWritten(Attribute.set_value(Value.c_str()));
	}

	std::string PrintedXml(const pugi::xml_node& Node, bool bIndented)
	{
		FTextWriter Out;
		Node.print(Out, bIndented ? "  " : "", bIndented ? pugi::format_indent : pugi::format_raw);
		return std::move(Out.Text);
	}

} // namespace Strata::Core
