// Keeping what was kept on a screen that an app has changed (KeptThings.h).
#include "Changes.h"
#include "Conditions.h"
#include "KeptThings.h"
#include "ScreenWords.h"
#include "Strata/Sdk.h"
#include "studio/Documents.h"

#include <pugixml.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	// Stands for a role where a part is hidden from everybody: such a one is looked after like one that is kept to roles.
	constexpr std::string_view Nobody = "studio.nobody";

	using FLists = std::set<std::string>; // of roles, "sale.group_sale_manager,base.group_system": people need one of each

	// One element of a screen.
	struct FThing
	{
		std::string Tag{}, Name{}; // as a change names it; without a name where only its number tells it
		int64_t Nth = 0;           // of those that are alike in both
		std::string Lines{};       // of a column of lines on a form, the field that holds them
		int64_t NthInLines = 0;    // of such a column, among those of its name in the tables of that field
		std::string Key{};         // what it is known by, whatever comes before it; empty for one that says nothing
		std::string Words{};       // what a person is told it is
		size_t Holder = 0;         // the number of what it is in; the outermost is in itself
		size_t End = 0;            // the number after the last that is in it
		bool bHidden = false;      // from everybody, by the app
		bool bOnlyWords = false;   // a heading, a sentence: nothing of a record, and nothing to press
		FLists Lists{};            // asked by it and by all round it
	};
	using FThings = std::deque<FThing>; // each stays where it was made: moving a set may throw on Windows

	std::string Trimmed(std::string_view Text)
	{
		const size_t From = Text.find_first_not_of(" \t\r\n");
		return From == std::string_view::npos ? std::string() : std::string(Text.substr(From, Text.find_last_not_of(" \t\r\n") - From + 1));
	}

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
				Own += Trimmed(Child.value());
				bHolds = bHolds || Child.type() == pugi::node_element;
			}
			Thing.bOnlyWords = !Own.empty() && !bHolds && Thing.Tag != "field" && Thing.Tag != "button" && Thing.Tag != "filter";
			const std::string& Called = Name.empty() ? Thing.Tag : Name;
			Thing.Words = Own.empty() ? Called : Own;
			if (Studio::CanBeKept(Thing.Tag) && (!Name.empty() || !Own.empty() || (Node.first_child() == nullptr))) // or it is only a frame round others
			{
				const bool bAsWritten = Thing.Tag == "button" || (Name.empty() && Own.empty()); // a button's name is only what it runs
				// What tells it from others of its name.
				std::string Told;
				if (bAsWritten)
				{
					Told = WrittenOn(Node, Own);
				}
				else if (Name.empty())
				{
					Told = "#" + Sha256Hex(Own);
				}
				Thing.Key = Path + "|" + Thing.Tag + "|" + Name + Told;
			}
		}

		// The field whose lines an element is a column of, as a place says it (Changes.h); empty for any other.
		[[nodiscard]] std::string LinesOf(const pugi::xml_node& Node, const FThing& Thing) const
		{
			const pugi::xml_node List = Node.parent(), Field = List.parent();
			const std::string Lines = Field.attribute("name").value();
			const bool bColumn = !bOnPaper && Thing.Tag == "field" && !Thing.Name.empty() && std::string_view(List.name()) == "list" && std::string_view(Field.name()) == "field";
			return bColumn && Studio::IsPlainName(Lines) && Lines.find('.') == std::string::npos ? Lines : std::string();
		}

		// All that is written on an element, with its words, but the roles it asks for.
		static std::string WrittenOn(const pugi::xml_node& Node, const std::string& Words)
		{
			std::string Written = Words + "\n";
			for (const pugi::xml_attribute& One : Node.attributes())
			{
				Written += std::string_view(One.name()).ends_with("groups") ? std::string() : std::string(One.name()) + "=" + One.value() + "\n";
			}
			return "#" + Sha256Hex(Written);
		}

		static void AddAudience(const pugi::xml_node& Node, FThing& Thing)
		{
			const auto Add = [&](std::string_view List)
			{ Thing.Lists.insert(Trimmed(List)); };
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

	bool IsOfPart(const Studio::FDocument& Change) // and not of the whole screen
	{
		return Studio::CanBeKept(Studio::TextOf(Studio::PlaceOf(Change, "what"), "tag"));
	}
	bool HidesFromAll(const Studio::FDocument& Change)
	{
		return Studio::TextOf(Change, "do") == "set" && Studio::TextOf(Change, "attribute") == "invisible" && Studio::TextOf(Change, "value") == "1" && IsOfPart(Change);
	}
	// Whether it may be about another part as soon as an app puts something before: several buttons may run the same.
	// review: the first of a name is taken for the one it was, also where an app puts another one of that name before it
	bool IsByNumber(const Studio::FDocument& Change)
	{
		const Studio::FDocument What = Studio::PlaceOf(Change, "what");
		return Studio::TextOf(What, "name").empty() || Studio::NumberOf(What, "nth", 1) > 1 || Studio::TextOf(What, "tag") == "button";
	}
	bool RemovesByNumber(const Studio::FDocument& Change)
	{
		return Studio::TextOf(Change, "do") == "remove" && IsByNumber(Change);
	}
	bool KeepsByNumber(const Studio::FDocument& Change)
	{
		return (Studio::TextOf(Change, "do") == "roles" || Studio::TextOf(Change, "do") == "remove" || HidesFromAll(Change)) && IsByNumber(Change); // what is added is no part yet, and has no number
	}
	// Says when a part of a printed document is printed.
	bool IsCondition(const Studio::FDocument& Change)
	{
		return Studio::TextOf(Change, "do") == "when";
	}
	// Words or anything else of such a part.
	bool SetsByNumber(const Studio::FDocument& Change)
	{
		const std::string Doing = Studio::TextOf(Change, "do");
		return (Doing == "set" || Doing == "say" || Doing == "when") && IsByNumber(Change) && IsOfPart(Change) && !HidesFromAll(Change);
	}

	// The role that shows on a screen where such a change ends up.
	std::string MarkOf(const Studio::FDocument& Change)
	{
		return "studio.at_" + Sha256Hex(Change.dump());
	}

	std::string ListText(const Studio::FDocument& Change)
	{
		std::string Out;
		for (const std::string& Role : Studio::RolesNamed(Change))
		{
			Out += (Out.empty() ? "" : ",") + Role;
		}
		return Out;
	}

	Studio::FDocument PlaceOf(const FThing& Thing)
	{
		Studio::FDocument Place{{"tag", Thing.Tag}, {"nth", Thing.Lines.empty() ? Thing.Nth : Thing.NthInLines}};
		if (!Thing.Name.empty())
		{
			Place["name"] = Thing.Name;
		}
		if (!Thing.Lines.empty())
		{
			Place["lines"] = Thing.Lines;
		}
		return Place;
	}

	// The change that keeps an element to a list of roles, or hides it where that is Nobody: on paper it is taken off.
	Studio::FDocument Keeping(const Studio::FDocument& Place, const std::string& List, bool bOnPaper)
	{
		if (List == Nobody)
		{
			if (bOnPaper)
			{
				return {{"do", "remove"}, {"what", Place}};
			}
			return {{"do", "set"}, {"what", Place}, {"attribute", "invisible"}, {"value", "1"}};
		}
		Studio::FDocument Roles = Studio::FDocument::array();
		for (size_t From = 0; From <= List.size();)
		{
			const size_t End = std::min(List.find(',', From), List.size());
			Roles.push_back(List.substr(From, End - From));
			From = End + 1;
		}
		return {{"do", "roles"}, {"what", Place}, {"roles", std::move(Roles)}};
	}

	// The screen with these changes, where a part one of them hides from everybody asks for the role nobody has, and one whose words
	// they change by its number asks for their mark and says what the app says.
	FThings ThingsWith(const Studio::FLook& Look, Studio::FDocument Changes)
	{
		for (Studio::FDocument& Change : Changes)
		{
			if (HidesFromAll(Change) || SetsByNumber(Change))
			{
				const std::string Role = HidesFromAll(Change) ? std::string(Nobody) : MarkOf(Change);
				Change = Studio::FDocument{{"do", "roles"}, {"what", Studio::PlaceOf(Change, "what")}, {"roles", Studio::FDocument::array({Role})}};
			}
		}
		return FReading(Look(Changes)).Things;
	}

	// The screen as some changes leave it. Nothing where they have no place on it any more, as those of an older version may not.
	FThings ThingsAfter(const Studio::FLook& Look, const Studio::FDocument& Changes)
	{
		try
		{
			return FReading(Look(Changes)).Things;
		}
		catch (const FError&)
		{
			return {};
		}
	}

	// How often each thing is on a screen, and whom it is kept from each time, in the order they stand there.
	using FTimes = std::map<std::string, std::vector<FLists>>;

	// What a change of words by a number ends up on.
	struct FWordedOn
	{
		std::string Key{};              // of that thing, or of the first in it where it is only a frame
		FLists Lists{};                 // it is kept to
		std::optional<size_t> Within{}; // how many others of its kind stand round that first one, inside it; not said by older versions
	};
	using FWorded = std::map<std::string, FWordedOn>; // by the mark of the change

	FLists Common(const FLists& One, const FLists& Other)
	{
		FLists Out;
		std::ranges::set_intersection(One, Other, std::inserter(Out, Out.end()));
		return Out;
	}
	FLists Without(const FLists& One, const FLists& Other)
	{
		FLists Out;
		std::ranges::set_difference(One, Other, std::inserter(Out, Out.end()));
		return Out;
	}

	// How many elements of this kind a thing stands in, or is, up to the one with the number `Outer`, which is not counted.
	size_t CountWithin(const FThings& Things, size_t Thing, size_t Outer)
	{
		size_t Out = 0;
		const std::string& Tag = Things.at(Outer).Tag;
		for (size_t At = Thing; At > Outer; At = Things.at(At).Holder)
		{
			Out += Things.at(At).Tag == Tag ? size_t{1} : size_t{0};
		}
		return Out;
	}

	// `Among`: the lists that are asked for.
	FWorded WordedOf(const FThings& Things, const Studio::FDocument& Changes, const FLists& Among)
	{
		FWorded Out;
		for (const Studio::FDocument& Change : Changes)
		{
			if (SetsByNumber(Change))
			{
				const std::string Mark = MarkOf(Change);
				const auto Itself = std::ranges::find_if(Things, [&](const FThing& Thing)
				{ return Thing.Lists.contains(Mark); });
				const auto Says = std::find_if(Itself, Things.end(), [&](const FThing& Thing)
				{ return !Thing.Key.empty() && Thing.Lists.contains(Mark); });
				FWordedOn On;
				if (Itself != Things.end())
				{
					On.Lists = Common(Itself->Lists, Among);
				}
				if (Says != Things.end())
				{
					On.Key = Says->Key;
					On.Within = CountWithin(Things, NumberAs<size_t>(Says - Things.begin()), NumberAs<size_t>(Itself - Things.begin()));
				}
				Out[Mark] = std::move(On);
			}
		}
		return Out;
	}

	Studio::FDocument WrittenDown(const FWorded& Worded)
	{
		Studio::FDocument Out = Studio::FDocument::object();
		for (const auto& [Mark, On] : Worded)
		{
			Studio::FDocument Parts = Studio::FDocument::array({On.Key, On.Lists});
			if (On.Within)
			{
				Parts.push_back(*On.Within);
			}
			Out.emplace(Mark, std::move(Parts));
		}
		return Out;
	}
	FWorded WordedFrom(const Studio::FDocument& Written)
	{
		FWorded Out;
		for (const auto& [Mark, On] : Written.items())
		{
			Out[Mark] = {.Key = On.at(0).get<std::string>(), .Lists = On.at(1).get<FLists>(), .Within = On.size() > 2 ? std::optional(On.at(2).get<size_t>()) : std::nullopt};
		}
		return Out;
	}

	// Whether elements of this kind are a group, a tab or a set of tabs: an app may put one in place of another.
	bool IsFrame(std::string_view Tag)
	{
		return Tag == "group" || Tag == "page" || Tag == "notebook";
	}
	// Whether a key is that of such a one that goes by a name. It says nothing itself but its title.
	bool IsOfNamedFrame(const std::string& Key)
	{
		const size_t Tag = Key.find('|') + 1, Name = Key.find('|', Tag) + 1;
		return IsFrame(Key.substr(Tag, Name - Tag - 1)) && Studio::IsPlainName(Key.substr(Name));
	}

	// How far in a thing stands in a part that was kept, counted in elements of the part's kind.
	struct FDepth
	{
		size_t Within = 0; // between the two, and the thing itself where it is one
		size_t Round = 0;  // round the part
	};
	// A part that was kept and that says nothing, or only its name: it is found by what was in it. And one of the same kind that was
	// not kept, to tell the two apart.
	struct FPart
	{
		std::string Key{}, Tag{};
		int64_t Nth = 0;                       // as a change names it
		FLists Lists{};                        // it is kept to, beyond what is round it
		std::map<std::string, FDepth> Holds{}; // by the key of each thing in it
	};

	// The elements of a kind that a thing stands in, or is, from the inside out.
	std::vector<size_t> RoundOf(const FThings& Things, size_t Thing, const std::string& Tag)
	{
		std::vector<size_t> Out;
		for (size_t At = Thing; At != 0; At = Things.at(At).Holder)
		{
			if (Things.at(At).Tag == Tag)
			{
				Out.push_back(At);
			}
		}
		return Out;
	}

	FPart PartAt(const FThings& Things, size_t At, FLists Lists)
	{
		const FThing& Thing = Things.at(At);
		FPart Out{.Key = Thing.Key, .Tag = Thing.Tag, .Nth = Thing.Nth, .Lists = std::move(Lists)};
		const size_t Round = RoundOf(Things, Thing.Holder, Thing.Tag).size();
		for (size_t Inner = At + 1; Inner < Thing.End; ++Inner)
		{
			if (!Things.at(Inner).Key.empty())
			{
				Out.Holds.emplace(Things.at(Inner).Key, FDepth{.Within = CountWithin(Things, Inner, At), .Round = Round});
			}
		}
		return Out;
	}
	// `Among`: the lists that are asked for.
	std::vector<FPart> PartsOf(const FThings& Things, const FLists& Among)
	{
		const auto OwnOf = [&](const FThing& Thing)
		{ return Common(Without(Thing.Lists, Things.at(Thing.Holder).Lists), Among); };
		const auto SaysNothing = [](const FThing& Thing)
		{ return Thing.Key.empty() || IsOfNamedFrame(Thing.Key); };
		std::set<std::string> Tags; // of those that are kept
		for (const FThing& Thing : Things)
		{
			if (SaysNothing(Thing) && !OwnOf(Thing).empty())
			{
				Tags.insert(Thing.Tag);
			}
		}
		std::vector<FPart> Out;
		for (size_t At = 1; At < Things.size(); ++At)
		{
			const FThing& Thing = Things.at(At);
			FLists Own = OwnOf(Thing);
			if (Tags.contains(Thing.Tag) && (SaysNothing(Thing) || Own.empty()))
			{
				Out.push_back(PartAt(Things, At, std::move(Own)));
			}
		}
		return Out;
	}

	std::set<std::string> KeysWithin(const FThings& Things, size_t Outer)
	{
		std::set<std::string> Out;
		for (size_t At = Outer; At < Things.at(Outer).End; ++At)
		{
			Out.insert(Things.at(At).Key);
		}
		return Out;
	}
	// The element without a name that has the number of a part now; 0 for none.
	size_t NumberedAs(const FThings& Things, const FPart& Part)
	{
		const auto Found = std::ranges::find_if(Things, [&](const FThing& Thing)
		{ return Thing.Name.empty() && Thing.Tag == Part.Tag && Thing.Nth == Part.Nth; });
		return Found == Things.end() ? 0 : NumberAs<size_t>(Found - Things.begin());
	}

	Studio::FDocument WrittenDown(const std::vector<FPart>& Parts)
	{
		Studio::FDocument Out = Studio::FDocument::array();
		for (const FPart& Part : Parts)
		{
			Studio::FDocument Holds = Studio::FDocument::object();
			for (const auto& [Key, Depth] : Part.Holds)
			{
				Holds.emplace(Key, Studio::FDocument::array({Depth.Within, Depth.Round}));
			}
			Out.push_back({{"key", Part.Key}, {"tag", Part.Tag}, {"nth", Part.Nth}, {"lists", Part.Lists}, {"holds", std::move(Holds)}});
		}
		return Out;
	}
	std::vector<FPart> PartsFrom(const Studio::FDocument& Written)
	{
		std::vector<FPart> Out;
		for (const Studio::FDocument& One : Written)
		{
			FPart Part{.Key = One.at("key").get<std::string>(), .Tag = One.at("tag").get<std::string>(), .Nth = One.at("nth").get<int64_t>(), .Lists = One.at("lists").get<FLists>()};
			for (const auto& [Key, Depth] : One.at("holds").items())
			{
				Part.Holds[Key] = {.Within = Depth.at(0).get<size_t>(), .Round = Depth.at(1).get<size_t>()};
			}
			Out.push_back(std::move(Part));
		}
		return Out;
	}

	// The lists these changes ask for.
	FLists ListsIn(const Studio::FDocument& Changes)
	{
		FLists Out;
		for (const Studio::FDocument& Change : Changes)
		{
			if (Studio::TextOf(Change, "do") == "roles")
			{
				Out.insert(ListText(Change));
			}
			else if (HidesFromAll(Change) || RemovesByNumber(Change))
			{
				Out.emplace(Nobody);
			}
		}
		return Out;
	}

	FTimes TimesOf(const FThings& Things, const FLists& Among)
	{
		FTimes Out;
		for (const FThing& Thing : Things)
		{
			if (!Thing.Key.empty())
			{
				Out[Thing.Key].push_back(Common(Thing.Lists, Among));
			}
		}
		return Out;
	}

	FLists AllOf(const std::vector<FLists>& Times)
	{
		FLists Out;
		for (const FLists& Lists : Times)
		{
			Out.insert(Lists.begin(), Lists.end());
		}
		return Out;
	}

	// The lists of what was kept and is not on a screen now, or not as often.
	struct FMissing
	{
		FLists Any{};    // of something that may be anything new
		FLists Frames{}; // of groups and tabs that had a name; where a list is not among the others too, all that was in them is there
	};

	// What a version remembers of its screen (Studio::ThingsOn).
	struct FRemembered
	{
		std::map<std::string, size_t> Open{}; // and how often each was there
		FTimes Kept{};
		std::map<std::string, FLists> Gone{};
		FWorded Worded{};
		std::vector<FPart> Parts{};            // not said by older versions
		std::map<std::string, FLists> Since{}; // what came into a kept part after that: new, and kept to these lists wherever it goes
		FLists Lists{};                        // all there are

		explicit FRemembered(const Studio::FDocument& Things)
		{
			if (Things.is_null())
			{
				return;
			}
			Open = Things.value("open", std::map<std::string, size_t>());
			Kept = Things.value("kept", FTimes());
			Gone = Things.value("gone", std::map<std::string, FLists>());
			Worded = WordedFrom(Things.value("worded", Studio::FDocument::object()));
			Parts = PartsFrom(Things.value("parts", Studio::FDocument::array()));
			Since = Things.value("since", std::map<std::string, FLists>());
			for (const auto& [Key, Times] : Kept)
			{
				Lists.merge(AllOf(Times));
			}
			for (const auto& [Key, Asked] : Gone)
			{
				Lists.insert(Asked.begin(), Asked.end());
			}
		}

		// Whether it stood on the screen when the version was kept.
		[[nodiscard]] bool WasThere(const std::string& Key) const
		{
			return Open.contains(Key) || Kept.contains(Key);
		}
		[[nodiscard]] bool Knows(const std::string& Key) const
		{
			return WasThere(Key) || Gone.contains(Key);
		}
		// Whether something with this key, there `Times` times now, may be what is missing: it was not there, or was open and is there
		// more often. Which of them came nobody can say.
		[[nodiscard]] bool IsNew(const std::string& Key, size_t Times) const
		{
			const auto Had = Open.find(Key);
			return Had == Open.end() ? !Knows(Key) : Had->second < Times;
		}
		// What a thing was kept to, all times it was there together: none for what was open, and for what is not known.
		[[nodiscard]] FLists ListsOf(const std::string& Key) const
		{
			const auto Times = Kept.find(Key);
			if (Times != Kept.end())
			{
				return AllOf(Times->second);
			}
			const auto Lost = Gone.find(Key);
			return Lost != Gone.end() ? Lost->second : FLists();
		}
		// Whether this one, there `Times` times now, is kept as it was: not of one that was there more often or less, and not kept
		// alike each time. Of those nobody can say which is which now.
		[[nodiscard]] bool IsSureOf(const std::string& Key, size_t Times) const
		{
			const auto Had = Kept.find(Key);
			return Had == Kept.end() || Had->second.size() == Times || std::ranges::all_of(Had->second, [&](const FLists& One)
			{ return One == Had->second.front(); });
		}
		// What a thing is to be kept to that is there `Times` times now, where it stands there for the time `Turn` (from 0): what it was
		// then, all of it together where that is not sure. What is new is kept to `OfNew`, and to what it was kept to since it came.
		[[nodiscard]] FLists ListsFor(const std::string& Key, size_t Turn, size_t Times, const FLists& OfNew) const
		{
			const auto Had = Kept.find(Key);
			if (Had != Kept.end() && Had->second.size() == Times)
			{
				return Had->second.at(Turn);
			}
			return IsNew(Key, Times) ? ListsOfNew(Key, OfNew) : ListsOf(Key);
		}
		// What something new is kept to: `OfNew`, and what it was kept to since it came.
		[[nodiscard]] FLists ListsOfNew(const std::string& Key, const FLists& OfNew) const
		{
			FLists Out = OfNew;
			if (const auto Came = Since.find(Key); Came != Since.end())
			{
				Out.insert(Came->second.begin(), Came->second.end());
			}
			return Out;
		}
		// Of what was hidden from everybody nothing new is thought to be it: that was tidied away, not kept from somebody.
		// review: a frame that is gone while each thing that was in it is there says nothing any more but its title. So what is new is
		// open then, as while nothing is missing, but for mere words and a new frame round nothing but what was kept (FAsking)
		[[nodiscard]] FMissing MissingOn(const FTimes& Now) const
		{
			FMissing Out;
			const auto Miss = [&Out](const std::string& Key, FLists Asked)
			{ (IsOfNamedFrame(Key) ? Out.Frames : Out.Any).merge(Asked); };
			for (const auto& One : Kept)
			{
				if (!IsThere(One, Now))
				{
					Miss(One.first, AllOf(One.second));
				}
			}
			for (const auto& [Key, Asked] : Since)
			{
				if (!Now.contains(Key))
				{
					Miss(Key, Asked);
				}
			}
			Out.Any.erase(std::string(Nobody));
			Out.Frames.erase(std::string(Nobody));
			return Out;
		}
		// Has what came into a kept part and went again be missed no longer, unless something that was kept went too: it may come back
		// with that. For the same reason it is not forgotten, but gone as well, where something an earlier version kept is gone. Only
		// for when all is saved: until then it may be on its way to another place.
		void ForgetWhatWent(const FTimes& Now)
		{
			if (std::ranges::any_of(Kept, [&](const auto& One)
			{ return !IsThere(One, Now); }))
			{
				return;
			}
			std::map<std::string, FLists> Went;
			std::ranges::copy_if(Since, std::inserter(Went, Went.end()), [&](const auto& One)
			{ return !Now.contains(One.first); });
			std::erase_if(Since, [&](const auto& One)
			{ return Went.contains(One.first); });
			std::erase_if(Went, [&](const auto& One)
			{ return !IsAnyAway(One.second, Now); });
			Gone.merge(Went);
		}

	private:
		// Whether something that an earlier version kept to one of these lists is still gone.
		[[nodiscard]] bool IsAnyAway(const FLists& Asked, const FTimes& Now) const
		{
			return std::ranges::any_of(Gone, [&](const auto& One)
			{ return !Now.contains(One.first) && !Common(One.second, Asked).empty(); });
		}
		// Whether something that was kept is on a screen as often as it was.
		static bool IsThere(const FTimes::value_type& Was, const FTimes& Now)
		{
			const auto Found = Now.find(Was.first);
			return Found != Now.end() && Found->second.size() >= Was.second.size();
		}
	};

	// Asks for the lists the things of a screen lack, each on as few elements as hold nothing that is known not to have it.
	class FAsking
	{
	public:
		Studio::FDocument Asked = Studio::FDocument::array();

		FAsking(const FThings& InThings, const FRemembered& InKnown, bool bInOnPaper)
			: Things(InThings), Known(InKnown), bOnPaper(bInOnPaper), Now(TimesOf(InThings, InKnown.Lists)), Wanted(InThings.size()), Lacking(InThings.size()), Came(InThings.size()), New(InThings.size())
		{
			const FMissing Missing = Known.MissingOn(Now);
			OfFrames = Missing.Frames;
			FLists OfWords = Missing.Any; // what mere words are kept to that are new: they may be the title of what is gone
			OfWords.insert(OfFrames.begin(), OfFrames.end());
			std::map<std::string, size_t> Turns;
			for (size_t At = 0; At < Things.size(); ++At)
			{
				const FThing& Thing = Things.at(At);
				const std::string& Key = Thing.Key;
				const size_t Turn = Turns[Key]++;
				const size_t Times = Key.empty() ? 0 : Now.at(Key).size();
				const bool bNew = !Key.empty() && Known.IsNew(Key, Times);
				New.at(At) = bNew;
				if (const auto Since = Known.Since.find(Key); Since != Known.Since.end())
				{
					Came.at(At) = Since->second;
				}
				if (Key.empty() || (bNew && Thing.bHidden)) // what nobody sees shows nothing
				{
					continue;
				}
				Wanted.at(At) = Known.ListsFor(Key, Turn, Times, Thing.bOnlyWords ? OfWords : Missing.Any);
				Lacking.at(At) = Without(Wanted.at(At), Thing.Lists);
				if (!Lacking.at(At).empty() && (bNew || !Known.IsSureOf(Key, Times)))
				{
					Doubtful.insert(At);
				}
			}
			for (const FPart& Part : Known.Parts)
			{
				if (!Now.contains(Part.Key)) // or it is asked for itself
				{
					KeepWhatCame(Part);
				}
			}
			AskAll();
		}
		FAsking(const FAsking&) = delete;
		FAsking& operator=(const FAsking&) = delete;
		FAsking(FAsking&&) = delete;
		FAsking& operator=(FAsking&&) = delete;
		~FAsking() = default;

		// What is kept though it may be nothing that was, in words.
		[[nodiscard]] std::vector<std::string> Unsure() const
		{
			std::vector<std::string> Out;
			Out.reserve(Doubtful.size());
			for (const size_t At : Doubtful)
			{
				Out.push_back(Studio::Shortened(Things.at(At).Words));
			}
			return Out;
		}

		// By their keys, the lists new things are kept to only because they may be what is missing: once that is there, they are open.
		[[nodiscard]] const std::map<std::string, FLists>& OnlyGuessed() const noexcept
		{
			return Guessed;
		}

	private:
		const FThings& Things;
		const FRemembered& Known;
		const bool bOnPaper;
		const FTimes Now;
		std::vector<FLists> Wanted{}, Lacking{};
		std::vector<FLists> Came{}; // the lists of the kept parts each came into: it is kept as they were, and no guess
		std::vector<bool> New{};
		std::set<size_t> Doubtful{};
		std::map<std::string, FLists> Guessed{};
		FLists OfFrames{}; // of nothing but frames that are gone

		// Whether an element is, or holds, something that was there and is not to have the list.
		[[nodiscard]] bool HoldsOthers(size_t Frame, const std::string& List) const
		{
			for (size_t At = Frame; At < Things.at(Frame).End; ++At)
			{
				if (Known.WasThere(Things.at(At).Key) && !Wanted.at(At).contains(List))
				{
					return true;
				}
			}
			return false;
		}
		// Whether all that is known in a frame is to have the list, and something of it lacks it: it may be the frame that was kept.
		[[nodiscard]] bool IsAllFor(size_t Frame, const std::string& List) const
		{
			bool bLacks = false;
			for (size_t At = Frame; At < Things.at(Frame).End; ++At)
			{
				if (Known.Knows(Things.at(At).Key) && !Wanted.at(At).contains(List))
				{
					return false;
				}
				bLacks = bLacks || Lacking.at(At).contains(List);
			}
			return bLacks;
		}

		// The elements that may be a kept part now, going by one thing it held and how far in that stood: those of its kind round it, as
		// far from it as the part was or as far in as the part was, and all between the two.
		[[nodiscard]] std::vector<size_t> PlacesRound(size_t Thing, const FPart& Part, const FDepth& Was) const
		{
			const std::vector<size_t> Round = RoundOf(Things, Thing, Part.Tag);
			if (Round.size() <= Was.Round) // the part is of another kind now, or the thing left it
			{
				size_t Frame = Things.at(Thing).Holder;
				while (Frame != 0 && !IsFrame(Things.at(Frame).Tag) && Things.at(Frame).Tag != "div")
				{
					Frame = Things.at(Frame).Holder;
				}
				if (Frame != 0 && Things.at(Frame).Tag != Part.Tag)
				{
					return {Frame};
				}
				if (!Part.Key.empty())
				{
					return {};
				}
			}
			const size_t FromOutside = Round.size() - std::min(Was.Round + 1, Round.size());
			const size_t First = std::min(Was.Within, FromOutside), End = std::min(std::max(Was.Within, FromOutside) + 1, Round.size());
			return {Round.begin() + NumberAs<std::ptrdiff_t>(First), Round.begin() + NumberAs<std::ptrdiff_t>(End)};
		}
		// All of them, but not one that is another too and has a further one in it round each thing: it was only put round the part.
		[[nodiscard]] std::set<size_t> PlacesOf(const FPart& Part, const std::string& List) const
		{
			std::set<size_t> Out;
			std::set<size_t> Nearest; // to one of the things
			for (size_t At = 1; At < Things.size(); ++At)
			{
				const auto Held = Part.Holds.find(Things.at(At).Key);
				if (Held == Part.Holds.end() || !Wanted.at(At).contains(List))
				{
					continue;
				}
				std::vector<size_t> Places = PlacesRound(At, Part, Held->second);
				std::erase_if(Places, [&](size_t Place)
				{ return Known.WasThere(Things.at(Place).Key); });
				Out.insert(Places.begin(), Places.end());
				if (!Places.empty())
				{
					Nearest.insert(Places.front());
				}
			}
			std::erase_if(Out, [&](size_t Place)
			{ return !Nearest.contains(Place) && IsAnother(Place, Part); });
			return Out;
		}

		// Whether an element is another that was there, or round it: it holds all that one held, and that was more than is of this part.
		[[nodiscard]] bool IsAnother(size_t Place, const FPart& Part) const
		{
			const std::set<std::string> Held = KeysWithin(Things, Place);
			return std::ranges::any_of(Known.Parts, [&](const FPart& Other)
			{
				if (Now.contains(Other.Key)) // it is known by its name
				{
					return Held.contains(Other.Key) && !Part.Holds.contains(Other.Key);
				}
				const bool bAll = std::ranges::all_of(Other.Holds, [&](const auto& One)
				{ return Held.contains(One.first); });
				return bAll && std::ranges::any_of(Other.Holds, [&](const auto& One)
				{ return !Part.Holds.contains(One.first); });
			});
		}

		// Keeps what is new where a kept part stands now as that was kept, whatever else is there. Unless one such place holds nothing
		// that everybody saw and is no other part, the part may as well be the one that has its number: but not one with a title in which
		// all is new.
		void KeepWhatCame(const FPart& Part)
		{
			for (const std::string& List : Part.Lists)
			{
				std::set<size_t> Places = PlacesOf(Part, List);
				if (Part.Key.empty() && std::ranges::all_of(Places, [&](size_t Place)
				{ return HoldsOthers(Place, List) || IsAnother(Place, Part); }))
				{
					const size_t Place = NumberedAs(Things, Part);
					const std::string& Key = Things.at(Place).Key;
					if (Place != 0 && (Key.empty() || (!Known.WasThere(Key) && HoldsKnown(Place, List))) && !IsAnother(Place, Part))
					{
						Places.insert(Place);
					}
				}
				for (const size_t Place : Places)
				{
					KeepNewIn(Place, List);
				}
			}
		}
		void KeepNewIn(size_t Place, const std::string& List)
		{
			for (size_t At = Place; At < Things.at(Place).End; ++At)
			{
				const FThing& Thing = Things.at(At);
				const bool bFromNobody = Thing.bHidden || Wanted.at(At).contains(std::string(Nobody)); // hidden from everybody as it is
				if (Thing.Key.empty() || bFromNobody || Known.WasThere(Thing.Key) || HoldsOthers(At, List))
				{
					continue;
				}
				Came.at(At).insert(List);
				Wanted.at(At).insert(List);
				if (!Thing.Lists.contains(List))
				{
					Lacking.at(At).insert(List);
					Doubtful.insert(At);
				}
			}
		}

		// Whether a thing is known, or anything in it, also as what came into a part kept to this list. One that is all new is only
		// guessed to be what is missing, frame or not.
		[[nodiscard]] bool HoldsKnown(size_t Thing, const std::string& List) const
		{
			for (size_t At = Thing; At < Things.at(Thing).End; ++At)
			{
				if (Known.Knows(Things.at(At).Key) || Came.at(At).contains(List))
				{
					return true;
				}
			}
			return false;
		}

		void AskAll()
		{
			FLists All = AllOf(Lacking);
			// What is taken off paper last, and the last first: the numbers of what stands before it stay.
			const bool bTakesOff = bOnPaper && All.erase(std::string(Nobody)) > 0;
			for (const std::string& List : All)
			{
				Ask(0, List);
			}
			if (bTakesOff)
			{
				const size_t Others = Asked.size();
				Ask(0, std::string(Nobody));
				std::reverse(Asked.begin() + NumberAs<std::ptrdiff_t>(Others), Asked.end());
			}
		}

		void Ask(size_t At, const std::string& List) // as deep as the engine lets a view be
		{
			const FThing& Thing = Things.at(At);
			// One without words, or a new one that may stand for the one that is gone.
			const bool bAllOfIt = (Thing.Key.empty() || (New.at(At) && OfFrames.contains(List))) && IsAllFor(At, List);
			if (Studio::CanBeKept(Thing.Tag) && (Lacking.at(At).contains(List) || bAllOfIt))
			{
				const bool bGuess = (New.at(At) && !bAllOfIt && !Came.at(At).contains(List)) || !HoldsKnown(At, List);
				Asked.push_back(Keeping(PlaceOf(Thing), List, bOnPaper));
				for (size_t Within = At; Within < Thing.End; ++Within)
				{
					if (New.at(Within) && bAllOfIt && !Things.at(Within).bHidden)
					{
						Doubtful.insert(Within);
					}
					else if (New.at(Within) && !Thing.Key.empty() && !New.at(At) && Without(Lacking.at(Within), Lacking.at(At)).empty())
					{
						Doubtful.erase(Within); // it is in a part that was kept, and hidden with that
					}
					if (bGuess && !Came.at(Within).contains(List))
					{
						Guessed[Things.at(Within).Key].insert(List);
					}
				}
				return;
			}
			for (size_t Child = At + 1; Child < Thing.End; Child = Things.at(Child).End)
			{
				Ask(Child, List);
			}
		}
	};

	// Whether what was in a kept part that goes by its number is in the one that has this number now, as far as it is there.
	bool IsWhereItWas(const FThings& Things, const FTimes& Now, const FPart& Part)
	{
		const size_t Numbered = NumberedAs(Things, Part);
		const std::set<std::string> Held = Numbered == 0 ? std::set<std::string>() : KeysWithin(Things, Numbered);
		return !Part.Key.empty() || Part.Lists.empty() || std::ranges::all_of(Part.Holds, [&](const auto& One)
		{ return !Now.contains(One.first) || Held.contains(One.first); });
	}

	// Whether all that is remembered is kept to what it was, each time it is there, and nothing new is there that may stand for what
	// is missing: that is to be told, also where it is kept already. `bNoMore`: nor is anything kept to more than it was.
	bool IsAsItWas(const FThings& Things, const FRemembered& Known, bool bNoMore)
	{
		const FTimes Now = TimesOf(Things, Known.Lists);
		if (!std::ranges::all_of(Known.Parts, [&](const FPart& Part)
		{ return IsWhereItWas(Things, Now, Part); }))
		{
			return false;
		}
		const FMissing Missing = Known.MissingOn(Now);
		const bool bMissing = !Missing.Any.empty() || !Missing.Frames.empty();
		return std::ranges::all_of(Now, [&](const auto& One)
		{
			const auto& [Key, Times] = One;
			if (Known.IsNew(Key, Times.size()) && bMissing)
			{
				return false;
			}
			for (size_t At = 0; At < Times.size(); ++At)
			{
				const FLists Was = Known.ListsFor(Key, At, Times.size(), Missing.Any);
				const FLists& Is = Times.at(At);
				if (!Without(Was, Is).empty() || (bNoMore && Known.Knows(Key) && !Without(Is, Was).empty()))
				{
					return false;
				}
			}
			return true;
		});
	}

	// What came into a kept part since a version was kept, with the lists it is kept to there: `Things` is the screen with all that
	// is kept. Not what also stands in the open, and not what is there that is `Guessed` alone (FAsking).
	// review: it stays kept until somebody publishes or it goes (ForgetWhatWent), also where an app only had it in a kept part while its
	// views were loaded
	std::map<std::string, FLists> CameSince(const FThings& Things, const FRemembered& Known, const std::map<std::string, FLists>& Guessed)
	{
		std::map<std::string, FLists> Out = Known.Since;
		for (const auto& [Key, Times] : TimesOf(Things, Known.Lists))
		{
			if (Known.Knows(Key))
			{
				continue;
			}
			FLists Held = Times.front();
			for (const FLists& One : Times)
			{
				Held = Common(Held, One);
			}
			if (const auto Guess = Guessed.find(Key); Guess != Guessed.end())
			{
				Held = Without(Held, Guess->second);
			}
			if (!Held.empty())
			{
				Out[Key].merge(Held);
			}
		}
		return Out;
	}

	// Keeps every part of the screen to all there is: for when more would have to be said than an arrangement holds. What was hidden
	// from everybody is for those who arrange screens then, who would not see the screen at all else.
	Studio::FDocument AllKept(const FThings& Things, FLists Lists)
	{
		if (Lists.erase(std::string(Nobody)) > 0)
		{
			Lists.emplace("base.group_system");
		}
		Studio::FDocument Out = Studio::FDocument::array();
		for (size_t At = 1; At < Things.size();)
		{
			const FThing& Thing = Things.at(At);
			const bool bWhole = Studio::CanBeKept(Thing.Tag); // or what is in it is kept: a board's one card is no part
			for (const std::string& List : bWhole ? Lists : FLists())
			{
				Out.push_back(Keeping(PlaceOf(Thing), List, false));
			}
			At = bWhole ? Thing.End : At + 1;
		}
		return Out;
	}

	// Says a condition again for every part it was about.
	void PutConditions(const FThings& Now, const Studio::FDocument& Change, const FWordedOn& Was, Studio::FDocument& Out)
	{
		const std::string Tag = Studio::TextOf(Studio::PlaceOf(Change, "what"), "tag");
		for (const FThing& Thing : Now)
		{
			if (Was.Key.empty() || Thing.Key != Was.Key)
			{
				continue;
			}
			const FThing* Part = &Thing;
			size_t Inner = Was.Within.value_or(0); // of its kind, to be passed over
			while ((Part->Tag != Tag || Inner > 0) && Part != &Now.front())
			{
				Inner -= Part->Tag == Tag ? size_t{1} : size_t{0};
				Part = &Now.at(Part->Holder);
			}
			if (Part->Tag == Tag && Inner == 0)
			{
				Out.push_back(Change);
				Out.back()["what"] = PlaceOf(*Part);
			}
		}
	}

	// Takes out the words that were typed for one part and stand on another now, or on one that is not kept from all it was kept
	// from, and puts a condition back on its own part. `Now`: the screen with these changes.
	void PutWordsInPlace(const FThings& Now, const FRemembered& Known, Studio::FSafeChanges& Safe)
	{
		const FWorded Worded = WordedOf(Now, Safe.Changes, Known.Lists);
		Studio::FDocument Out = Studio::FDocument::array();
		Studio::FDocument Conditions = Studio::FDocument::array(); // last, as the numbers are those the parts have then
		for (const Studio::FDocument& Change : Safe.Changes)
		{
			const auto Was = SetsByNumber(Change) ? Known.Worded.find(MarkOf(Change)) : Known.Worded.end();
			if (Was != Known.Worded.end())
			{
				const FWordedOn& Is = Worded.at(Was->first);
				const FWordedOn& Had = Was->second;
				if (Is.Key != Had.Key || (Had.Within && Is.Within != Had.Within) || !Without(Had.Lists, Is.Lists).empty())
				{
					const size_t Before = Conditions.size();
					if (IsCondition(Change))
					{
						PutConditions(Now, Change, Had, Conditions);
					}
					if (Conditions.size() == Before)
					{
						Safe.WordsLost.push_back(Change);
					}
					continue;
				}
			}
			Out.push_back(Change);
		}
		Out.insert(Out.end(), Conditions.begin(), Conditions.end());
		Safe.Changes = std::move(Out);
	}
} // namespace

Studio::FDocument Studio::WithLines(const FLook& Look, const FDocument& Changes, const std::set<std::string>& Names)
{
	const auto IsToBeLookedUp = [&](const FDocument& Change)
	{
		const FDocument What = TextOf(Change, "do") == "roles" ? PlaceOf(Change, "what") : FDocument::object();
		return TextOf(What, "tag") == "field" && Names.contains(TextOf(What, "name")) && MemberOf(What, "lines") == nullptr;
	};
	FDocument Out = Changes;
	FThings Things;
	bool bRead = false; // whether that is the screen still
	for (size_t At = 0; At < Changes.size(); ++At)
	{
		if (IsToBeLookedUp(Changes[At]))
		{
			if (!bRead)
			{
				Things = ThingsAfter(Look, FDocument(Changes.begin(), Changes.begin() + NumberAs<std::ptrdiff_t>(At)));
				bRead = true;
			}
			const FDocument What = PlaceOf(Changes[At], "what");
			const auto Found = std::ranges::find_if(Things, [&](const FThing& Thing)
			{ return Thing.Tag == "field" && Thing.Name == TextOf(What, "name") && Thing.Nth == NumberOf(What, "nth", 1); });
			if (Found != Things.end() && !Found->Lines.empty())
			{
				Out[At]["what"] = PlaceOf(*Found);
			}
		}
		bRead = bRead && TextOf(Changes[At], "do") == "roles"; // which moves nothing
	}
	return Out;
}

bool Studio::AnyKeptByNumber(const FDocument& Changes)
{
	return std::ranges::any_of(Changes, KeepsByNumber);
}

Studio::FDocument Studio::ThingsOn(const FLook& Look, const FDocument& Changes, const FDocument& Before)
{
	const FRemembered Known(Before);
	FLists Lists = ListsIn(Changes);
	const bool bConditions = std::ranges::any_of(Changes, [](const FDocument& Change)
	{ return IsCondition(Change) && IsByNumber(Change); });
	if (Lists.empty() && Known.Lists.empty() && !bConditions)
	{
		return nullptr;
	}
	Lists.insert(Known.Lists.begin(), Known.Lists.end());
	const FThings Things = ThingsWith(Look, Changes);
	const FTimes Now = TimesOf(Things, Lists);
	std::map<std::string, size_t> Open;
	FTimes Kept;
	for (const auto& [Key, Times] : Now)
	{
		if (AllOf(Times).empty())
		{
			Open[Key] = Times.size();
		}
		else
		{
			Kept[Key] = Times;
		}
	}
	std::map<std::string, FLists> Gone = Known.Gone;
	for (const auto& [Key, Times] : Known.Kept)
	{
		Gone[Key] = AllOf(Times);
	}
	for (const auto& [Key, Asked] : Known.Since)
	{
		Gone[Key] = Asked;
	}
	if (std::ranges::any_of(Changes, RemovesByNumber))
	{
		for (const auto& [Key, Times] : TimesOf(ThingsWith(Look, FDocument::array()), {}))
		{
			Gone[Key].emplace(Nobody);
		}
	}
	std::erase_if(Gone, [&](const auto& One)
	{ return Now.contains(One.first); });
	return {{"open", Open}, {"kept", Kept}, {"gone", Gone}, {"worded", WrittenDown(WordedOf(Things, Changes, Lists))}, {"parts", WrittenDown(PartsOf(Things, Lists))}};
}

Studio::FSafeChanges Studio::WithThingsKept(const FLook& Look, const FStanding& Standing)
{
	const FDocument& Changes = Standing.Changes;
	FRemembered Known(Standing.Things);
	FSafeChanges Out{.Changes = Changes, .Unsure = {}, .WordsLost = FDocument::array(), .Things = Standing.Things};
	if (Known.Lists.empty() && Known.Worded.empty())
	{
		return Out;
	}
	FThings Now = ThingsWith(Look, Changes);
	if (Standing.bSettled)
	{
		Known.ForgetWhatWent(TimesOf(Now, Known.Lists));
		Out.Things["gone"] = Known.Gone;
	}
	std::map<std::string, FLists> Guessed;
	if (!IsAsItWas(Now, Known, Standing.bAll))
	{
		Out.Changes = FDocument::array();
		std::ranges::copy_if(Changes, std::back_inserter(Out.Changes), std::not_fn(KeepsByNumber));
		Now = ThingsWith(Look, Out.Changes);
		const FAsking Asking(Now, Known, Standing.Kind == PaperKind);
		Out.Changes.insert(Out.Changes.end(), Asking.Asked.begin(), Asking.Asked.end());
		Out.Unsure = Asking.Unsure();
		Guessed = Asking.OnlyGuessed();
		if (Out.Changes.size() > MostChanges)
		{
			Out.Changes = AllKept(ThingsWith(Look, FDocument::array()), Known.Lists);
		}
		Now = ThingsWith(Look, Out.Changes);
	}
	const std::map<std::string, FLists> Since = CameSince(Now, Known, Guessed);
	Out.Things.erase("since");
	if (!Since.empty())
	{
		Out.Things["since"] = Since;
	}
	PutWordsInPlace(Now, Known, Out);
	return Out;
}
