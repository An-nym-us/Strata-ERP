// Reading which fields a screen shows and lets people fill in (ScreenFields.h).
#include "ScreenFields.h"

#include <Strata/Base.h>
#include <pugixml.hpp>

#include <algorithm>

using namespace Strata;

namespace
{
	// Reads a view as the engine wrote it, or keeps it.
	void Load(pugi::xml_document& Document, const std::string& Arch)
	{
		// not fuzzed: the engine read and bounded it before
		Document.load_buffer(Arch.data(), Arch.size());
	}

	// Whether a condition holds whatever the record says, as a screen writes it: invisible="1".
	bool IsAlways(const pugi::xml_node& Node, const char* Attribute)
	{
		const std::string_view Written = Node.attribute(Attribute).value();
		return Written == "1" || Written == "True" || Written == "true";
	}

	bool IsTurnedOff(const pugi::xml_node& Node, const char* Attribute)
	{
		const std::string_view Written = Node.attribute(Attribute).value();
		return Written == "0" || Written == "False" || Written == "false";
	}

	// Notes what hides or locks an element for some records alone; whichever of the two it does, nobody can fill it in then. A
	// column with "optional" is one that people switch on and off themselves.
	void NoteConditions(const pugi::xml_node& Node, std::set<std::string>& Out)
	{
		for (const char* Attribute : {"invisible", "readonly"}) // "column_invisible" at times is never Studio's
		{
			if (*Node.attribute(Attribute).value() != '\0' && !IsTurnedOff(Node, Attribute))
			{
				Out.insert(Node.attribute(Attribute).value());
			}
		}
		if (*Node.attribute("optional").value() != '\0')
		{
			Out.insert("optional");
		}
	}

	// Whether a field is drawn so that nobody can fill it in: as a share, or as steps that cannot be clicked.
	bool IsOnlyDrawn(const pugi::xml_node& Field)
	{
		const std::string_view Look = Field.attribute("widget").value();
		const std::string_view Options = Field.attribute("options").value(); // {'clickable': '1'}, or True, or true as JSON has it
		const size_t Said = Options.find("clickable");
		const size_t Value = Said == std::string_view::npos ? Said : Options.find_first_of("01TFtf", Said); // none of them is in the word itself
		const bool bClickable = Value != std::string_view::npos && (Options[Value] == '1' || Options[Value] == 'T' || Options[Value] == 't');
		return Look == "percentpie" || (Look == "statusbar" && !bClickable);
	}

	// A list that names no role is for nobody.
	bool IsForNobody(std::string_view Roles)
	{
		return Roles.find_first_not_of(" ,|") == std::string_view::npos;
	}

	// The parts of a text between signs of one kind.
	std::vector<std::string> PartsOf(std::string_view Text, char Between)
	{
		std::vector<std::string> Out;
		for (size_t At = 0; At <= Text.size();)
		{
			const size_t End = std::min(Text.find(Between, At), Text.size());
			Out.emplace_back(Text.substr(At, End - At));
			At = End + 1;
		}
		return Out;
	}

	// The lists of roles an element asks for itself: the one in groups, and each of those in and_groups.
	std::vector<std::string> RolesOf(const pugi::xml_node& Node)
	{
		std::vector<std::string> Out;
		if (const pugi::xml_attribute Beside = Node.attribute("and_groups"))
		{
			Out = PartsOf(Beside.value(), ';');
		}
		if (const pugi::xml_attribute Own = Node.attribute("groups"))
		{
			Out.emplace_back(Own.value());
		}
		return Out;
	}

	// Notes the roles of an element and of all that is in it (Studio::RolesByElement). `Seen`: how many of each there were.
	void NoteRoles(const pugi::xml_node& Node, std::map<std::string, int>& Seen, std::map<std::string, std::string>& Out) // as deep as the engine lets a view be
	{
		const std::string_view Kind = Node.name();
		const std::string Alike = std::string(Kind == "tree" ? "list" : Kind) + "|" + Node.attribute("name").value(); // a client is given "list" for either
		const int Nth = ++Seen[Alike];
		if (const std::vector<std::string> Lists = RolesOf(Node); !Lists.empty()) // one empty list is for nobody, and is said
		{
			std::string& Said = Out[Alike + "|" + std::to_string(Nth)];
			for (const std::string& List : Lists)
			{
				Said += (Said.empty() ? "" : ";") + List;
			}
		}
		for (const pugi::xml_node& Child : Node.children())
		{
			if (Child.type() == pugi::node_element)
			{
				NoteRoles(Child, Seen, Out);
			}
		}
	}

	// What an element takes over from all that is round it.
	struct FSurroundings
	{
		Studio::FFieldsOwner Of{};
		std::string Lines{}; // the field whose lines these are, by its path; empty outside them
		bool bShown = true;
		bool bFilled = true;
		bool bSaved = true; // what holds the lines can be saved
		Studio::FRoleLists Roles{};
		std::set<std::string> OnlyWhen{};
	};

	class FFieldReading
	{
	public:
		Studio::FScreenFields Found{};
		std::map<std::string, Studio::FFieldsOwner> Made{}; // Studio::NewPlacesOf

		// `Top`: the outermost element of a form, a list or another kind of screen. As the client has it, "create" and "edit" say
		// what can be done there; lines can be added only where they can be changed as well.
		void ReadScreen(const pugi::xml_node& Top, FSurroundings Round)
		{
			const std::string_view Kind = Top.name();
			const bool bTyped = Kind == "form" || ((Kind == "list" || Kind == "tree") && Top.attribute("editable"));
			const bool bCreates = !IsTurnedOff(Top, "create");
			Round.bFilled = Round.bFilled && bTyped;
			Round.bSaved = Round.bSaved && (!IsTurnedOff(Top, "edit") || (bCreates && Round.Lines.empty()));
			if (Round.bFilled && Round.bSaved && bCreates)
			{
				Made.try_emplace(Round.Lines, Round.Of);
			}
			ReadInside(Top, Round);
		}

	private:
		void ReadInside(const pugi::xml_node& Node, const FSurroundings& Round) // as deep as the engine lets a view be
		{
			for (const pugi::xml_node& Child : Node.children())
			{
				if (Child.type() == pugi::node_element)
				{
					const FSurroundings Within = Entered(Child, Round);
					std::string_view(Child.name()) == "field" ? ReadField(Child, Within) : ReadInside(Child, Within);
				}
			}
		}

		static FSurroundings Entered(const pugi::xml_node& Node, FSurroundings Round)
		{
			Round.bShown = Round.bShown && !IsAlways(Node, "invisible") && !IsAlways(Node, "column_invisible");
			for (std::string& List : RolesOf(Node))
			{
				Round.bShown = Round.bShown && !IsForNobody(List);
				Round.Roles.insert(std::move(List));
			}
			Round.bFilled = Round.bFilled && Round.bShown && !IsAlways(Node, "readonly");
			NoteConditions(Node, Round.OnlyWhen);
			return Round;
		}

		void ReadField(const pugi::xml_node& Node, const FSurroundings& Round)
		{
			const std::string Name = Node.attribute("name").value();
			const FRecordset& Holder = Round.Of.Holder;
			const st_field_slot* const Slot = Holder.Raw().cache ? Studio::SlotOf(Holder, Name) : nullptr;
			if (!Slot)
			{
				return; // untested (always so): the engine opens no screen with a field that is not there
			}
			const std::string Path = Studio::PathWithin(Round.Lines, Name);
			Studio::FScreenField& Field = Found[Path];
			Field.Of = Round.Of;
			const bool bAsked = *Node.attribute("required").value() != '\0' && !IsTurnedOff(Node, "required");
			Field.Places.push_back({.bShown = Round.bShown, .bFilled = Round.bFilled && !IsOnlyDrawn(Node), .bAsked = bAsked, .Roles = Round.Roles, .OnlyWhen = Round.OnlyWhen, .Label = Node.attribute("string").value()});
			if (Slot->type == ST_F_ONE2MANY || Slot->type == ST_F_MANY2MANY)
			{
				// Whoever does not have the table, or not now, adds no line that could miss anything: only what is within it counts.
				FSurroundings Lines = Round;
				Lines.Of = {.Holder = Holder.Related(Name), .Outer = Holder.Model()};
				Lines.Lines = Path;
				Lines.Roles.clear();
				Lines.OnlyWhen.clear();
				for (const char* Kind : {"list", "tree"})
				{
					for (const pugi::xml_node& Screen : Node.children(Kind))
					{
						ReadScreen(Screen, Lines);
					}
				}
			}
		}
	};

	// Whether it is the link from a line back to what holds it, which is made with the line.
	bool IsWayBack(const Studio::FFieldsOwner& Line, std::string_view Name)
	{
		return Studio::SlotOf(Line.Holder, Name)->type == ST_F_MANY2ONE && !Line.Outer.empty() && Line.Holder.Related(Name).Model() == Line.Outer;
	}

	bool IsGiven(const FVals& Values, std::string_view Name)
	{
		return Values.Has(Name) && !Values.Get(Name).IsNull();
	}

	// What the model's own methods make of a form for something new when it opens. Nothing where they need more than is there yet.
	FVals ProposedFrom(const FRecordset& Holder, const FVals& Defaults)
	{
		try
		{
			return Base::Onchange(Holder, Defaults, "");
		}
		catch (const FError&)
		{
			return Holder.Env().Vals();
		}
	}

	// Whether the records need a link that nobody gives on the screen and that has no value to start with: something else makes
	// what it leads to, from what is typed (a company's contact, from the company's name).
	bool HasLinkToMake(const Studio::FFieldsOwner& Of, const FVals& Defaults, const std::function<bool(const std::string&)>& FilledIn)
	{
		return std::ranges::any_of(Of.Holder.FieldsWith("required"), [&](const std::string& Name)
		{ return Studio::SlotOf(Of.Holder, Name)->type == ST_F_MANY2ONE && !IsWayBack(Of, Name) && !IsGiven(Defaults, Name) && !FilledIn(Name); });
	}

	// The changes a view that changes another holds, as the engine counts them: the elements in its <data>, or side by side
	// without one.
	std::vector<pugi::xml_node> ChangesIn(const pugi::xml_document& Document)
	{
		std::vector<pugi::xml_node> Out;
		const auto Add = [&](const pugi::xml_node& One)
		{
			if (One.type() == pugi::node_element)
			{
				Out.push_back(One);
			}
		};
		for (const pugi::xml_node& Top : Document.children())
		{
			if (std::string_view(Top.name()) == "data")
			{
				std::ranges::for_each(Top.children(), Add);
			}
			else
			{
				Add(Top);
			}
		}
		return Out;
	}

	// The fields an element holds, those of lines inside another field not counted.
	void AddFieldsIn(const pugi::xml_node& Node, std::vector<std::string>& Out)
	{
		for (const pugi::xml_node& Child : Node.children())
		{
			if (std::string_view(Child.name()) == "field")
			{
				Out.emplace_back(Child.attribute("name").value());
			}
			else
			{
				AddFieldsIn(Child, Out);
			}
		}
	}

	// `Holder`: none of the records the screen is of.
	FFieldReading ReadingOf(const FRecordset& Holder, const std::string& Arch)
	{
		pugi::xml_document Document;
		Load(Document, Arch);
		FFieldReading Out;
		FSurroundings Round;
		Round.Of.Holder = Holder;
		Out.ReadScreen(Document.document_element(), std::move(Round));
		return Out;
	}
} // namespace

std::string Studio::PathWithin(const std::string& Lines, std::string_view Name)
{
	return (Lines.empty() ? Lines : Lines + "/") + std::string(Name);
}

const st_field_slot* Studio::SlotOf(const FRecordset& Holder, std::string_view Name)
{
	return st_find_slot(Holder.Raw().cache->model, Detail::MakePermanentName(Name));
}

const st_field_slot* Studio::SlotAlong(const FRecordset& Holder, std::string_view Path)
{
	constexpr int MostSteps = 10;
	FRecordset At = Holder.Browse({});
	for (int Step = 0; Step < MostSteps; ++Step)
	{
		const size_t Dot = std::min(Path.find('.'), Path.size());
		const std::string Name(Path.substr(0, Dot));
		const st_field_slot* const Slot = SlotOf(At, Name);
		if (!Slot || Dot == Path.size())
		{
			return Slot;
		}
		if (Slot->type != ST_F_MANY2ONE)
		{
			return nullptr;
		}
		At = At.Related(Name);
		Path.remove_prefix(Dot + 1);
	}
	return nullptr;
}

Studio::FScreenFields Studio::FieldsOf(const FRecordset& Holder, const std::string& Arch)
{
	return ReadingOf(Holder, Arch).Found;
}

std::map<std::string, Studio::FFieldsOwner> Studio::NewPlacesOf(const FRecordset& Holder, const std::string& Arch)
{
	return ReadingOf(Holder, Arch).Made;
}

bool Studio::HasToBeFilled(const FFieldsOwner& Of, std::string_view Name, bool bStays, const std::function<bool(const std::string&)>& FilledIn)
{
	const st_field_slot* const Slot = Studio::SlotOf(Of.Holder, Name);
	const auto Is = [&](uint32_t Flag)
	{ return (Slot->flags & Flag) != 0; };
	// A tick nobody sets is no.
	if (!Is(ST_FF_REQUIRED) || Is(ST_FF_READONLY) || Slot->type == ST_F_BOOL || IsWayBack(Of, Name))
	{
		return false;
	}
	const FVals Defaults = Base::DefaultGet(Of.Holder);
	if (IsGiven(Defaults, Name) || (bStays && IsGiven(ProposedFrom(Of.Holder, Defaults), Name)))
	{
		return false;
	}
	// review: of a field that is worked out and can be typed into, an app is not told whether it is read through a link or by a
	// method. Either comes by itself, but for one read through a link that is only made from what is typed in it.
	return !Is(ST_FF_COMPUTED) || HasLinkToMake(Of, Defaults, FilledIn);
}

bool Studio::IsAskedFor(const FScreenField& Field, std::string_view Name)
{
	return std::ranges::any_of(Field.Places, &FFieldPlace::bAsked) && (Studio::SlotOf(Field.Of.Holder, Name)->flags & ST_FF_REQUIRED) == 0 && !IsGiven(Base::DefaultGet(Field.Of.Holder), Name);
}

std::string Studio::TitleOf(const std::string& Arch)
{
	pugi::xml_document Document;
	Load(Document, Arch);
	return Document.document_element().attribute("string").value();
}

bool Studio::IsButtonInPlace(const std::string& Arch, const std::string& Id, bool bBarAlone)
{
	pugi::xml_document Document;
	Load(Document, Arch);
	const std::string Holders = bBarAlone ? "parent::header" : "parent::header or parent::div[@name='button_box']";
	return !Document.select_node(("//button[@id='" + Id + "'][ancestor::field or not(" + Holders + ")]").c_str());
}

std::vector<Studio::FLinkedButton> Studio::LinkedButtonsOn(const std::string& Arch)
{
	pugi::xml_document Document;
	Load(Document, Arch);
	std::vector<FLinkedButton> Out;
	for (const pugi::xpath_node& Found : Document.select_nodes("//button[@type='linked'][not(ancestor::field)]"))
	{
		const pugi::xml_node Button = Found.node();
		const pugi::xml_attribute Own = Button.attribute("action"); // one made for one record, which a view may name
		Out.push_back({.Name = Button.attribute("name").value(), .Window = (Own.empty() ? Button.attribute("opens") : Own).as_llong(), .bMade = !Button.attribute("made").empty()});
	}
	return Out;
}

bool Studio::AreFiltersByRules(const std::string& Arch, const std::string& Name)
{
	pugi::xml_document Document;
	Load(Document, Arch);
	const std::string Filter = "//filter[@name='" + Name + "']";
	return !Document.select_node(Filter.c_str()).node().empty() && Document.select_node((Filter + "[not(string(@domain)) or @date]").c_str()).node().empty();
}

bool Studio::HasBox(const std::string& Arch)
{
	pugi::xml_document Document;
	Load(Document, Arch);
	return !Document.select_node("//div[@name='button_box'][not(ancestor::field)]").node().empty();
}

bool Studio::HasMessages(const std::string& Arch)
{
	pugi::xml_document Document;
	Load(Document, Arch);
	return !Document.document_element().child("chatter").empty();
}

bool Studio::AreAllIn(const std::string& Arch, const std::string& Role, const std::string& Holder)
{
	pugi::xml_document Document;
	Load(Document, Arch);
	return !Document.select_node(("//button[contains(@and_groups, '" + Role + "')][ancestor::field or not(parent::" + Holder + ")]").c_str());
}

std::map<std::string, std::string> Studio::RolesByElement(const std::string& Arch)
{
	pugi::xml_document Document;
	Load(Document, Arch);
	std::map<std::string, int> Seen;
	std::map<std::string, std::string> Out;
	NoteRoles(Document.document_element(), Seen, Out);
	return Out;
}

std::vector<std::string> Studio::FieldsInChange(const std::string& Arch, int64_t Number)
{
	pugi::xml_document Document;
	Load(Document, Arch);
	std::vector<std::string> Out;
	int64_t At = 0;
	for (const pugi::xml_node& Change : ChangesIn(Document))
	{
		if (Number < 0 || At == Number)
		{
			const size_t Before = Out.size();
			AddFieldsIn(Change, Out);
			if (Out.size() == Before && std::string_view(Change.name()) == "field")
			{
				Out.emplace_back(Change.attribute("name").value());
			}
		}
		++At;
	}
	return Out;
}
