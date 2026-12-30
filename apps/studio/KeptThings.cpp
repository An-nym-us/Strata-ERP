// Keeping what was kept on a screen that an app has changed (KeptThings.h).
#include "Changes.h"
#include "Conditions.h"
#include "KeptThings.h"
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

	constexpr size_t LongestName = 60; // bytes of what a person is told a thing is

	using FLists = std::set<std::string>; // of roles, "sale.group_sale_manager,base.group_system": people need one of each

	// One element of a screen.
	struct FThing
	{
		std::string Tag{}, Name{}; // as a change names it; without a name where only its number tells it
		int64_t Nth = 0;           // of those that are alike in both
		std::string Key{};         // what it is known by, whatever comes before it; empty for one that says nothing
		std::string Words{};       // what a person is told it is
		size_t Holder = 0;         // the number of what it is in; the outermost is in itself
		size_t End = 0;            // the number after the last that is in it
		bool bHidden = false;      // from everybody, by the app
		FLists Lists{};            // asked by it and by all round it
	};
	using FThings = std::deque<FThing>; // each stays where it was made: moving a set may throw on Windows

	std::string Trimmed(std::string_view Text)
	{
		const size_t From = Text.find_first_not_of(" \t\r\n");
		return From == std::string_view::npos ? std::string() : std::string(Text.substr(From, Text.find_last_not_of(" \t\r\n") - From + 1));
	}

	// The first characters of what a thing says, whole ones.
	std::string Shortened(std::string Words)
	{
		size_t End = std::min(Words.size(), LongestName);
		while (End < Words.size() && (NumberCutTo<uint32_t>(NumberCutTo<unsigned char>(Words.at(End))) & 0xC0U) == 0x80U)
		{
			--End;
		}
		Words.resize(End);
		return Words;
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
			Read(Document.document_element(), 0, "");
		}

	private:
		std::map<std::string, int64_t> Seen{}; // how many of a kind, and of a kind and a name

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
			AddAudience(Node, Thing);
			std::string Own = Node.attribute("string").value();
			for (const pugi::xml_node& Child : Node.children())
			{
				Own += Trimmed(Child.value());
			}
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
		return IsByNumber(Change) && (Studio::TextOf(Change, "do") == "roles" || Studio::TextOf(Change, "do") == "remove" || HidesFromAll(Change));
	}
	// Words or anything else of such a part.
	bool SetsByNumber(const Studio::FDocument& Change)
	{
		return Studio::TextOf(Change, "do") == "set" && IsByNumber(Change) && IsOfPart(Change) && !HidesFromAll(Change);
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
		Studio::FDocument Place{{"tag", Thing.Tag}, {"nth", Thing.Nth}};
		if (!Thing.Name.empty())
		{
			Place["name"] = Thing.Name;
		}
		return Place;
	}

	// The change that keeps an element to a list of roles, or hides it where that is Nobody.
	Studio::FDocument Keeping(const Studio::FDocument& Place, const std::string& List)
	{
		if (List == Nobody)
		{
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

	// How often each thing is on a screen, and whom it is kept from each time, in the order they stand there.
	using FTimes = std::map<std::string, std::vector<FLists>>;

	// What each change of words by a number ends up on, by the mark of the change: the key of that thing, or of the first in it
	// where it is only a frame, and those of the lists `Among` it is kept to.
	using FWorded = std::map<std::string, std::pair<std::string, FLists>>;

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
				Out[Mark] = {Says == Things.end() ? std::string() : Says->Key, Itself == Things.end() ? FLists() : Common(Itself->Lists, Among)};
			}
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

	// What a version remembers of its screen (Studio::ThingsOn).
	struct FRemembered
	{
		std::map<std::string, size_t> Open{}; // and how often each was there
		FTimes Kept{};
		std::map<std::string, FLists> Gone{};
		FWorded Worded{};
		FLists Lists{}; // all there are

		explicit FRemembered(const Studio::FDocument& Things)
		{
			if (Things.is_null())
			{
				return;
			}
			Open = Things.value("open", std::map<std::string, size_t>());
			Kept = Things.value("kept", FTimes());
			Gone = Things.value("gone", std::map<std::string, FLists>());
			Worded = Things.value("worded", FWorded());
			for (const auto& [Key, Times] : Kept)
			{
				Lists.merge(AllOf(Times));
			}
			for (const auto& [Key, Asked] : Gone)
			{
				Lists.insert(Asked.begin(), Asked.end());
			}
		}

		[[nodiscard]] bool Knows(const std::string& Key) const
		{
			return Open.contains(Key) || Kept.contains(Key) || Gone.contains(Key);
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
		// then, all of it together where that is not sure, and `OfMissing` where it is new.
		[[nodiscard]] FLists ListsFor(const std::string& Key, size_t Turn, size_t Times, const FLists& OfMissing) const
		{
			const auto Had = Kept.find(Key);
			if (Had != Kept.end() && Had->second.size() == Times)
			{
				return Had->second.at(Turn);
			}
			return IsNew(Key, Times) ? OfMissing : ListsOf(Key);
		}
		// The lists of all that was kept and is not on this screen, or not as often. Of what was hidden from everybody nothing new is
		// thought to be it: that was tidied away, not kept from somebody.
		[[nodiscard]] FLists ListsOfMissing(const FTimes& Now) const
		{
			FLists Out;
			for (const auto& [Key, Times] : Kept)
			{
				const auto Found = Now.find(Key);
				Out.merge(Found != Now.end() && Found->second.size() >= Times.size() ? FLists() : AllOf(Times));
			}
			Out.erase(std::string(Nobody));
			return Out;
		}
	};

	// Asks for the lists the things of a screen lack, each on as few elements as hold nothing that is known not to have it.
	class FAsking
	{
	public:
		Studio::FDocument Asked = Studio::FDocument::array();

		FAsking(const FThings& InThings, const FRemembered& InKnown)
			: Things(InThings), Known(InKnown), Wanted(InThings.size()), Lacking(InThings.size()), New(InThings.size())
		{
			const FTimes Now = TimesOf(Things, Known.Lists);
			const FLists OfMissing = Known.ListsOfMissing(Now);
			std::map<std::string, size_t> Turns;
			FLists All;
			for (size_t At = 0; At < Things.size(); ++At)
			{
				const FThing& Thing = Things.at(At);
				const std::string& Key = Thing.Key;
				const size_t Turn = Turns[Key]++;
				const size_t Times = Key.empty() ? 0 : Now.at(Key).size();
				const bool bNew = !Key.empty() && Known.IsNew(Key, Times);
				New.at(At) = bNew;
				if (Key.empty() || (bNew && Thing.bHidden)) // what nobody sees shows nothing
				{
					continue;
				}
				Wanted.at(At) = Known.ListsFor(Key, Turn, Times, OfMissing);
				FLists& Lacks = Lacking.at(At);
				Lacks = Without(Wanted.at(At), Thing.Lists);
				All.insert(Lacks.begin(), Lacks.end());
				if (!Lacks.empty() && (bNew || !Known.IsSureOf(Key, Times)))
				{
					Doubtful.insert(At);
				}
			}
			for (const std::string& List : All)
			{
				Ask(0, List);
			}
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
				Out.push_back(Shortened(Things.at(At).Words));
			}
			return Out;
		}

	private:
		const FThings& Things;
		const FRemembered& Known;
		std::vector<FLists> Wanted{}, Lacking{};
		std::vector<bool> New{};
		std::set<size_t> Doubtful{};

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

		void Ask(size_t At, const std::string& List) // as deep as the engine lets a view be
		{
			const FThing& Thing = Things.at(At);
			const bool bAllOfIt = Thing.Key.empty() && IsAllFor(At, List);
			if (Studio::CanBeKept(Thing.Tag) && (Lacking.at(At).contains(List) || bAllOfIt))
			{
				Asked.push_back(Keeping(PlaceOf(Thing), List));
				for (size_t Within = At; bAllOfIt && Within < Thing.End; ++Within)
				{
					if (New.at(Within) && !Things.at(Within).bHidden)
					{
						Doubtful.insert(Within);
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

	// Whether all that is remembered is kept to what it was, each time it is there, and nothing new is there that may stand for what
	// is missing: that is to be told, also where it is kept already. `bNoMore`: nor is anything kept to more than it was.
	bool IsAsItWas(const FThings& Things, const FRemembered& Known, bool bNoMore)
	{
		const FTimes Now = TimesOf(Things, Known.Lists);
		const FLists OfMissing = Known.ListsOfMissing(Now);
		return std::ranges::all_of(Now, [&](const auto& One)
		{
			const auto& [Key, Times] = One;
			if (Known.IsNew(Key, Times.size()) && !OfMissing.empty())
			{
				return false;
			}
			for (size_t At = 0; At < Times.size(); ++At)
			{
				const FLists Was = Known.ListsFor(Key, At, Times.size(), OfMissing);
				const FLists& Is = Times.at(At);
				if (!Without(Was, Is).empty() || (bNoMore && Known.Knows(Key) && !Without(Is, Was).empty()))
				{
					return false;
				}
			}
			return true;
		});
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
				Out.push_back(Keeping(PlaceOf(Thing), List));
			}
			At = bWhole ? Thing.End : At + 1;
		}
		return Out;
	}

	// The changes but for the words that were typed for one part and stand on another now, or on one that is not kept from all it was
	// kept from. `Now`: the screen with them.
	Studio::FDocument WithWordsInPlace(const FThings& Now, const Studio::FDocument& Changes, const FRemembered& Known)
	{
		const FWorded Worded = WordedOf(Now, Changes, Known.Lists);
		Studio::FDocument Out = Studio::FDocument::array();
		for (const Studio::FDocument& Change : Changes)
		{
			const auto Was = SetsByNumber(Change) ? Known.Worded.find(MarkOf(Change)) : Known.Worded.end();
			if (Was != Known.Worded.end())
			{
				const auto& [Key, Lists] = Worded.at(Was->first);
				if (Key != Was->second.first || !Without(Was->second.second, Lists).empty())
				{
					continue;
				}
			}
			Out.push_back(Change);
		}
		return Out;
	}
} // namespace

bool Studio::AnyKeptByNumber(const FDocument& Changes)
{
	return std::ranges::any_of(Changes, KeepsByNumber);
}

Studio::FDocument Studio::ThingsOn(const FLook& Look, const FDocument& Changes, const FDocument& Before)
{
	const FRemembered Known(Before);
	FLists Lists = ListsIn(Changes);
	if (Lists.empty() && Known.Lists.empty())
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
	if (std::ranges::any_of(Changes, RemovesByNumber))
	{
		for (const auto& [Key, Times] : TimesOf(ThingsWith(Look, FDocument::array()), {}))
		{
			Gone[Key].emplace(Nobody);
		}
	}
	std::erase_if(Gone, [&](const auto& One)
	{ return Now.contains(One.first); });
	return {{"open", Open}, {"kept", Kept}, {"gone", Gone}, {"worded", WordedOf(Things, Changes, Lists)}};
}

Studio::FSafeChanges Studio::WithThingsKept(const FLook& Look, const FDocument& Changes, const FDocument& Things, bool bAll)
{
	const FRemembered Known(Things);
	FSafeChanges Out{.Changes = Changes, .Unsure = {}, .bWordsLost = false};
	if (Known.Lists.empty())
	{
		return Out;
	}
	FThings Now = ThingsWith(Look, Changes);
	if (!IsAsItWas(Now, Known, bAll))
	{
		Out.Changes = FDocument::array();
		std::ranges::copy_if(Changes, std::back_inserter(Out.Changes), std::not_fn(KeepsByNumber));
		Now = ThingsWith(Look, Out.Changes);
		const FAsking Asking(Now, Known);
		Out.Changes.insert(Out.Changes.end(), Asking.Asked.begin(), Asking.Asked.end());
		Out.Unsure = Asking.Unsure();
		if (Out.Changes.size() > MostChanges)
		{
			Out.Changes = AllKept(ThingsWith(Look, FDocument::array()), Known.Lists);
		}
		Now = ThingsWith(Look, Out.Changes);
	}
	const size_t All = Out.Changes.size();
	Out.Changes = WithWordsInPlace(Now, Out.Changes, Known);
	Out.bWordsLost = Out.Changes.size() < All;
	return Out;
}
