// Reading the elements of a screen (KeptReading.h).
#include "Changes.h"
#include "Conditions.h"
#include "KeptReading.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>

using namespace Strata;

namespace
{
	using Studio::FThing;
	using Studio::FThings;

	// Reads the elements of a screen in the order they are written.
	class FReading
	{
	public:
		FThings Things{};

		explicit FReading(const std::string& Arch)
		{
			pugi::xml_document Document;
			// not fuzzed: the engine wrote and bounded it
			Document.load_buffer(Arch.data(), Arch.size());
			bOnPaper = Document.document_element().name() == Studio::PaperKind;
			Read(Document.document_element(), 0, "");
		}

	private:
		std::map<std::string, int64_t> Seen{}; // how many of a kind, of a kind and a name, and of a name and the lines it is a column of
		bool bOnPaper = false;                 // where columns go by their number alone

		// `Path`: the fields it is in, each with a slash.
		void Read(const pugi::xml_node& Node, size_t Holder, const std::string& Path) // as deep as the engine lets a view be
		{
			const size_t At = Things.size();
			FThing& Thing = Things.emplace_back();
			Thing.Holder = Holder;
			if (At != 0)
			{
				const FThing& Round = Things.at(Holder);
				Thing.Lists = Round.Lists;
				Thing.bHidden = Round.bHidden;
			}
			Enter(Node, Path, Thing);
			const std::string Within = Thing.Tag == "field" ? Path + Node.attribute("name").value() + "/" : Path;
			for (const pugi::xml_node& Child : Node.children())
			{
				if (Child.type() == pugi::node_element)
				{
					Read(Child, At, Within);
				}
			}
			Thing.End = Things.size();
		}

		// Writes down what an element says itself, beside what it has from all round it.
		void Enter(const pugi::xml_node& Node, const std::string& Path, FThing& Thing)
		{
			const std::string Name = Node.attribute("name").value();
			Thing.Tag = Node.name();
			Thing.Name = Studio::IsPlainName(Name) ? Name : std::string();
			++Seen[Thing.Tag];
			++Seen[Thing.Tag + "|" + Thing.Name];
			Thing.Nth = Seen[Thing.Name.empty() ? Thing.Tag : Thing.Tag + "|" + Thing.Name];
			Thing.Lines = LinesOf(Node, Thing);
			Thing.NthInLines = Thing.Lines.empty() ? 0 : ++Seen[Thing.Tag + "|" + Thing.Name + "|" + Thing.Lines];
			AddAudience(Node, Thing);
			std::string Own = Node.attribute("string").value();
			bool bHolds = false; // other elements
			for (const pugi::xml_node& Child : Node.children())
			{
				Own += Studio::Trimmed(Child.value());
				bHolds = bHolds || Child.type() == pugi::node_element;
			}
			Thing.bOnlyWords = !Own.empty() && !bHolds && Thing.Tag != "field" && Thing.Tag != "button" && Thing.Tag != "filter";
			const std::string& Called = Name.empty() ? Thing.Tag : Name;
			Thing.Words = Own.empty() ? Called : Own;
			if (Thing.Tag == "button")
			{
				EnterButton(Node, Path, Own, Thing);
			}
			else if (Studio::CanBeKept(Thing.Tag) && (!Name.empty() || !Own.empty() || (Node.first_child() == nullptr))) // or it is only a frame round others
			{
				// What tells one without a name from others.
				std::string Told;
				if (Name.empty())
				{
					Told = Own.empty() ? WrittenOn(Node) : "#" + Sha256Hex(Own);
				}
				Thing.Key = Path + "|" + Thing.Tag + "|" + Name + Told;
			}
		}

		// A button by what it runs, and by its name alone where that lasts: Studio gives its own one, beside the number they open.
		static void EnterButton(const pugi::xml_node& Node, const std::string& Path, const std::string& Words, FThing& Thing)
		{
			const auto Said = [&Node](const char* Attribute)
			{ return std::string(Node.attribute(Attribute).value()); };
			const std::string Lasting = Said("id"), Name = Said("name");
			if (Lasting.starts_with("studio_") && Studio::IsPlainName(Lasting))
			{
				Thing.Name = Lasting;
				Thing.Runs = Path + "|button|" + Lasting;
			}
			else
			{
				Thing.Runs = Path + "|button|" + Name + "#" + Said("type") + (Name.empty() ? "#" + Said("special") : std::string());
			}
			Thing.Key = Thing.Runs;
			Thing.Telling = {Lasting, PartOf(Node), Together(Node, {"context", "args"}), Hashed(Words + Together(Node, {"help", "confirm"})), Together(Node, {"invisible", "column_invisible", "readonly", "required"})};
		}
		// Which part of the screen an element stands in: the nearest one round it with a name or a title, or else the one right in the screen.
		static std::string PartOf(const pugi::xml_node& Node)
		{
			std::string Out;
			for (pugi::xml_node Round = Node.parent(); Round.parent().type() == pugi::node_element; Round = Round.parent())
			{
				const std::string Name = Round.attribute("name").value(), Title = Round.attribute("string").value();
				Out = std::string(Round.name()) + "|" + (Name.empty() ? Title : Name);
				if (!Name.empty() || !Title.empty())
				{
					break;
				}
			}
			return Out;
		}
		// What an element says in some attributes, as one short text; empty where it has none of them.
		static std::string Together(const pugi::xml_node& Node, std::initializer_list<const char*> Attributes)
		{
			std::string Out;
			for (const char* Attribute : Attributes)
			{
				const std::string Value = Node.attribute(Attribute).value();
				Out += Value.empty() ? std::string() : std::string(Attribute) + "=" + Value + "\n";
			}
			return Hashed(Out);
		}
		static std::string Hashed(const std::string& Text)
		{
			return Text.empty() ? Text : Sha256Hex(Text);
		}

		// The field whose lines an element is a column of, or a button in or at the top of their list, as a place says it (Changes.h);
		// empty for any other.
		[[nodiscard]] std::string LinesOf(const pugi::xml_node& Node, const FThing& Thing) const
		{
			const bool bButton = Thing.Tag == "button", bAtTop = bButton && std::string_view(Node.parent().name()) == "header";
			const pugi::xml_node List = bAtTop ? Node.parent().parent() : Node.parent(), Field = List.parent();
			const std::string Lines = Field.attribute("name").value();
			const bool bNamed = (bButton || Thing.Tag == "field") && !Thing.Name.empty();
			const bool bInLines = !bOnPaper && bNamed && std::string_view(List.name()) == "list" && std::string_view(Field.name()) == "field";
			return bInLines && Studio::IsPlainName(Lines) && Lines.find('.') == std::string::npos ? Lines : std::string();
		}

		// All that is written on an element without a name or words, but the roles it asks for.
		static std::string WrittenOn(const pugi::xml_node& Node)
		{
			std::string Written = "\n";
			for (const pugi::xml_attribute& One : Node.attributes())
			{
				Written += std::string_view(One.name()).ends_with("groups") ? std::string() : std::string(One.name()) + "=" + One.value() + "\n";
			}
			return "#" + Sha256Hex(Written);
		}

		static void AddAudience(const pugi::xml_node& Node, FThing& Thing)
		{
			const auto Add = [&](std::string_view List)
			{ Thing.Lists.emplace(Studio::Trimmed(List)); };
			if (const pugi::xml_attribute Own = Node.attribute("groups"))
			{
				Add(Own.value());
			}
			std::string_view Beside = Node.attribute("and_groups").value();
			while (!Beside.empty())
			{
				const size_t End = std::min(Beside.find(';'), Beside.size());
				Add(Beside.substr(0, End));
				Beside.remove_prefix(std::min(End + 1, Beside.size()));
			}
			for (const char* Condition : {"invisible", "column_invisible"})
			{
				const std::string_view Said = Node.attribute(Condition).value();
				Thing.bHidden = Thing.bHidden || Said == "1" || Said == "True" || Said == "true";
			}
		}
	};
} // namespace

Studio::FThings Studio::ReadThings(const std::string& Arch)
{
	return FReading(Arch).Things;
}
