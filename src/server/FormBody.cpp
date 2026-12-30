// Reading the forms a browser sends (FormBody.h).
#include "wire/HttpLibrary.h"

#include "Strata/Sdk.h"
#include "records/RouteCall.h"

#include "basics/Text.h"
#include "basics/Values.h"
#include "server/FormBody.h"
#include "server/ServerReply.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Server
{
	namespace
	{
		constexpr std::string_view Written = "application/x-www-form-urlencoded", InParts = "multipart/form-data";

		// The kind alone, without what follows it ("; boundary=...").
		std::string KindOf(std::string_view ContentType)
		{
			return Core::Lower(Core::Trimmed(ContentType.substr(0, ContentType.find(';'))));
		}

		void RequireText(const std::string& Text)
		{
			if (!Core::IsUtf8(Text) || Strata::HasPart(Text, '\0'))
			{
				RefuseRequest(400, "the form holds bytes that are no text");
			}
		}

		// Room for one more field, and a name that is one.
		void RequireField(const std::vector<Core::FFormField>& Fields, const std::string& Name)
		{
			if (Fields.size() >= MostFormFields)
			{
				RefuseRequest(400, "the form has more than " + std::to_string(MostFormFields) + " fields");
			}
			RequireText(Name);
			if (Name.empty() || Name.size() > LongestFieldName)
			{
				RefuseRequest(400, "a field of the form has no name, or one that is too long");
			}
		}

		// The name a file was sent with, as one that can be written down: without the folder it was in.
		std::string FileNameOf(const std::string& Given)
		{
			std::string Name = Given;
			std::erase_if(Name, Ascii::IsControl); // first: what is left without them may be ".." or name a folder
			Name = httplib::sanitize_filename(Name);
			RequireText(Name);
			Name = Core::CutAtLetter(Name, LongestFieldName);
			return Name.empty() ? "file" : Name;
		}

		std::string FileKindOf(const std::string& Given)
		{
			const bool bPlain = !Given.empty() && Given.size() <= 100 && std::ranges::none_of(Given, [](char Letter) noexcept
			{ return Letter < ' ' || Letter > '~'; });
			return bPlain ? Given : "application/octet-stream";
		}

		std::vector<Core::FFormField> ReadWritten(const std::string& Body)
		{
			std::vector<Core::FFormField> Fields;
			for (size_t At = 0; At < Body.size();)
			{
				const size_t End = std::min(Body.find('&', At), Body.size());
				const std::string One = Body.substr(At, End - At);
				At = End + 1;
				if (One.empty())
				{
					continue;
				}
				const size_t Equals = std::min(One.find('='), One.size());
				const std::string Name = httplib::decode_query_component(One.substr(0, Equals), true);
				RequireField(Fields, Name);
				Fields.push_back({.Name = Name, .Value = Equals < One.size() ? httplib::decode_query_component(One.substr(Equals + 1), true) : std::string(), .FileName = "", .ContentType = ""});
			}
			return Fields;
		}

		std::vector<Core::FFormField> ReadParts(const std::string& ContentType, const std::string& Body)
		{
			std::vector<Core::FFormField> Fields;
			std::string Boundary;
			bool bRead = httplib::detail::parse_multipart_boundary(ContentType, Boundary);
			httplib::detail::FormDataParser Parser;
			Parser.set_boundary(std::move(Boundary));
			bRead = bRead && Parser.parse(Body.data(), Body.size(), [&](const httplib::FormData& Part)
			{
				RequireField(Fields, Part.name);
				const bool bFile = !Part.filename.empty();
				Fields.push_back({.Name=Part.name, .Value="", .FileName=bFile ? FileNameOf(Part.filename) : "", .ContentType=bFile ? FileKindOf(Part.content_type) : Part.content_type});
				return true; }, [&](const char* Data, size_t Size)
			{
				Fields.back().Value.append(Data, Size);
				return true; });
			if (!bRead || !Parser.is_valid())
			{
				RefuseRequest(400, "the form did not arrive whole, or is no form");
			}
			// A browser sends the place of a file nobody chose as a part with a kind, no file name and no bytes.
			std::erase_if(Fields, [](const Core::FFormField& Field) noexcept
			{ return Field.FileName.empty() && !Field.ContentType.empty() && Field.Value.empty(); });
			for (Core::FFormField& Field : Fields)
			{
				Field.ContentType = Field.FileName.empty() ? "" : Field.ContentType; // a text is a text
			}
			return Fields;
		}
	} // namespace

	bool IsFormKind(std::string_view ContentType)
	{
		const std::string Kind = KindOf(ContentType);
		return Kind == Written || Kind == InParts;
	}

	// review: the two readers of what strangers send as a form. The library cuts it up (its parser and its %XX); bounded are the
	// size (the route's, before it is read), the fields and their names here, and the headers of a part by the library.
	std::vector<Core::FFormField> ReadForm(const std::string& ContentType, const std::string& Body)
	{
		std::vector<Core::FFormField> Fields = KindOf(ContentType) == Written ? ReadWritten(Body) : ReadParts(ContentType, Body);
		for (const Core::FFormField& Field : Fields)
		{
			if (Field.FileName.empty())
			{
				RequireText(Field.Value);
			}
		}
		return Fields;
	}
} // namespace Strata::Server
