// The conditions of filters and links: written into a view, and looked over before (Filters.h).
#include "Filters.h"
#include "ChangeParts.h"
#include "Changes.h"
#include "Checks.h"
#include "Conditions.h"
#include "FieldKinds.h"
#include "ScreenFields.h"
#include "ScreenRules.h"
#include "Windows.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace Studio
{
	namespace
	{
		// Of the calendar.
		constexpr std::array<std::string_view, 6> Parts{{"hour", "day", "week", "month", "quarter", "year"}};
		// How many months or years a filter by a date reaches at the most, as far as a client reads them.
		constexpr int64_t FarthestTime = 24;
		// Of one link.
		constexpr size_t MostLimits = 20;

		// The field a new filter groups by, as "date_order" or "date_order:month"; empty where it holds conditions.
		std::string GroupedBy(const FDocument& New)
		{
			const std::string Asked = TextOf(New, "group_by");
			const size_t Colon = Asked.find(':');
			if (!Asked.empty() && (!IsPlainName(Asked.substr(0, Colon)) || (Colon != std::string::npos && !IsAmong(Parts, Asked.substr(Colon + 1)))))
			{
				RefuseChange();
			}
			return Asked;
		}

		bool IsByDate(const FDocument& New)
		{
			return MemberOf(New, "date") != nullptr;
		}

		// How far a filter by a date reaches, in months or in years from now, as a client reads it: start_month="-2" end_month="0".
		std::string ReachText(const FDocument& New, const char* Key, const std::string& Unit)
		{
			const FDocument* const Said = MemberOf(New, Key);
			const auto IsTime = [](const FDocument& One)
			{ return One.is_number_integer() && !IsTooGreat(One) && One >= -FarthestTime && One <= FarthestTime; };
			if ((Said == nullptr) || !Said->is_array() || Said->size() != 2 || !std::ranges::all_of(*Said, IsTime) || Said->front() > Said->back())
			{
				RefuseChange();
			}
			return " start_" + Unit + "=\"" + Said->front().dump() + "\" end_" + Unit + "=\"" + Said->back().dump() + "\"";
		}

		std::string DateFilterOf(const FDocument& New)
		{
			RequireOnly(New, {"tag", "name", "date", "months", "years"});
			const std::string Field = TextOf(New, "date");
			if (!IsPlainName(Field))
			{
				RefuseChange();
			}
			return " date=\"" + Field + "\"" + ReachText(New, "months", "month") + ReachText(New, "years", "year");
		}

		// The filter a change adds, null for any other change. Only what is added was looked at by LayerOf: a filter written beside any other
		// change is made nowhere, and may be of any shape.
		const FDocument* FilterAdded(const FDocument& Change)
		{
			const FDocument* const New = TextOf(Change, "do") == "add" ? MemberOf(Change, "new") : nullptr;
			return (New != nullptr) && TextOf(*New, "tag") == "filter" ? New : nullptr;
		}

		std::vector<std::string> FieldsAsked(const FDocument& Asking)
		{
			const FDocument None;
			return FieldsIn(ListOf(Asking, "conditions", None));
		}

		// The fields a change searches or groups by: those of a new filter, and of the rules an app's filter is given.
		std::vector<std::string> FieldsSearched(const FDocument& Change)
		{
			const FDocument* const New = FilterAdded(Change);
			if (New == nullptr)
			{
				return TextOf(Change, "do") == "rules" ? FieldsAsked(Change) : std::vector<std::string>();
			}
			const std::string Field = IsByDate(*New) ? TextOf(*New, "date") : GroupedBy(*New);
			return Field.empty() ? FieldsAsked(*New) : std::vector<std::string>{Field.substr(0, Field.find(':'))};
		}

		// Refuses a filter by a date that the records do not keep in the database.
		void RequireDay(const FRecordset& Records, const std::string& Field)
		{
			const st_field_slot* const Slot = SlotOf(Records, Field);
			if ((Slot == nullptr) || (Slot->flags & ST_FF_STORED) == 0 || (Slot->flags & ST_FF_SECRET) != 0 || (Slot->type != ST_F_DATE && Slot->type != ST_F_DATETIME))
			{
				throw FError(FLocText::Format(LOCTEXT("NoSuchDay", "'{0}' is no day these records keep."), Field));
			}
		}

		// The records a way through links ends at, which has a field of the last name on it. `Way`: one RequireSearchable took.
		FRecordset RecordsBefore(const FRecordset& Records, std::string_view Way)
		{
			FRecordset Out = Records;
			for (size_t Point = Way.find('.'); Point != std::string_view::npos; Point = Way.find('.'))
			{
				Out = Out.Related(Way.substr(0, Point));
				Way.remove_prefix(Point + 1);
			}
			return Out;
		}

		// Refuses a day that is counted from the one it is asked on: "today -7d" in place of 2027-01-31.
		void RequireWrittenDays(const FRecordset& Records, const FDocument& Conditions) // as deep as a document is read
		{
			for (const FDocument& One : Conditions)
			{
				if (!One.is_array())
				{
					continue;
				}
				const auto& Way = One[0].get_ref<const std::string&>();
				const std::string Field = Way.substr(Way.rfind('.') + 1);
				const FRecordset Holder = RecordsBefore(Records, Way);
				if (One[1] == "any" || One[1] == "not any")
				{
					RequireWrittenDays(Holder.Related(Field), One[2]);
					continue;
				}
				const st_field_slot* const Slot = SlotOf(Holder, Field);
				const bool bDay = (Slot != nullptr) && (Slot->type == ST_F_DATE || Slot->type == ST_F_DATETIME);
				const auto IsInWords = [](const FDocument& Value)
				{ return Value.is_string() && (Value.get_ref<const std::string&>().empty() || Value.get_ref<const std::string&>().front() < '0' || Value.get_ref<const std::string&>().front() > '9'); };
				if (bDay && (One[2].is_array() ? std::ranges::any_of(One[2], IsInWords) : IsInWords(One[2])))
				{
					throw FError(LOCTEXT("LimitInWords", "A limit cannot name days in words."));
				}
			}
		}

		// The names of the filters a window's starting values tick: {'search_default_late': 1}. What is ticked with nothing is not.
		std::vector<std::string> FiltersTicked(std::string_view Context)
		{
			constexpr std::string_view Beginning = "search_default_";
			std::vector<std::string> Out;
			for (size_t At = Context.find(Beginning); At != std::string_view::npos; At = Context.find(Beginning))
			{
				Context.remove_prefix(At + Beginning.size());
				const auto End = std::ranges::find_if_not(Context, IsNameLetter);
				const std::string_view Name = Context.substr(0, NumberAs<size_t>(End - Context.begin()));
				Context.remove_prefix(Name.size());
				const size_t Value = Context.find_first_not_of("'\": ");
				const std::string_view Said = Context.substr(std::min(Value, Context.size()));
				if (!Name.empty() && !Said.starts_with('0') && !Said.starts_with("False") && !Said.starts_with("None"))
				{
					Out.emplace_back(Name);
				}
			}
			return Out;
		}
	} // namespace

	FDocument StartingFilters(const FEnv& Env, const FRecordset& View)
	{
		FDocument Out = FDocument::array();
		for (const FOpenable& One : OpenableWindows(Env))
		{
			const FRecordset Search = One.Window.Related("search_view_id");
			if (TextIn(One.Window, "res_model") != TextIn(View, "model") || (!Search.IsEmpty() && Search.Id() != View.Id()))
			{
				continue;
			}
			for (const std::string& Name : FiltersTicked(TextIn(One.Window, "context")))
			{
				Out.push_back({{"filter", Name}, {"window", TextIn(One.Window, "name")}});
			}
		}
		return Out;
	}

	std::string FilterOf(const FDocument& New)
	{
		const std::string Beginning = "<filter name=\"" + TextOf(New, "name") + "\"";
		if (IsByDate(New))
		{
			return Beginning + DateFilterOf(New) + "/>";
		}
		const std::string Grouped = GroupedBy(New);
		const FDocument None;
		return Beginning + (Grouped.empty() ? " domain=\"" + Escaped(ConditionsText(ListOf(New, "conditions", None))) : " context=\"" + Escaped("{'group_by': '" + Grouped + "'}")) + "\"/>";
	}

	std::string RulesOf(const FDocument& Change)
	{
		RequireOnly(Change, {"do", "what", "conditions"});
		const FDocument What = PlaceOf(Change, "what");
		RequireOnly(What, {"tag", "name", "nth"});
		if (TextOf(What, "tag") != "filter" || TextOf(What, "name").empty())
		{
			RefuseChange();
		}
		const FDocument None;
		return SettingOf(What, "domain", ConditionsText(ListOf(Change, "conditions", None)));
	}

	std::string LimitOf(const FDocument& Change)
	{
		RequireHeld(bLimitsHold);
		RequireOnly(Change, {"do", "what", "conditions"});
		const FDocument What = PlaceOf(Change, "what");
		RequireOnly(What, {"tag", "name", "lines", "nth"});
		if (TextOf(What, "tag") != "field" || TextOf(What, "name").empty())
		{
			RefuseChange();
		}
		const FDocument None = FDocument::array();
		const FDocument& Conditions = ListOf(Change, "conditions", None);
		if (Conditions.empty())
		{
			throw FError(LOCTEXT("LimitEmpty", "Say which can be chosen."));
		}
		const std::string Text = ConditionsText(Conditions);
		if (FieldsIn(Conditions).size() > MostLimits)
		{
			throw FError(FLocText::Format(LOCTEXT("LimitLong", "At most {0} rules."), MostLimits));
		}
		return SettingOf(What, "and_domain", Text);
	}

	void RequireSearches(const FRecordset& Records, const FDocument& Changes, const std::function<std::string()>& Shipped)
	{
		std::string Arch;
		for (const FDocument& Change : Changes)
		{
			if (const FDocument* const New = FilterAdded(Change); (New != nullptr) && IsByDate(*New))
			{
				RequireDay(Records, TextOf(*New, "date"));
			}
			if (TextOf(Change, "do") == "rules")
			{
				Arch = Arch.empty() ? Shipped() : Arch;
				if (!AreFiltersByRules(Arch, TextOf(PlaceOf(Change, "what"), "name")))
				{
					RefuseChange();
				}
			}
			RequireSearchable(Records, FieldsSearched(Change));
		}
	}

	// review: that no limit names a field that is kept from whoever arranges: the search is made as them, and refuses it in the words for one
	// that is not there. Somebody else at the screen may see less than they do; to them the client offers what the server lets them search
	void RequireLimits(const FEnv& Env, const FRecordset& Records, const FDocument& Changes)
	{
		for (const FDocument& Change : Changes)
		{
			if (TextOf(Change, "do") != "limit")
			{
				continue;
			}
			const FDocument What = PlaceOf(Change, "what");
			const std::string Field = TextOf(What, "name");
			const FRecordset Holder = RecordsAt(Records, What);
			const st_field_slot* const Slot = SlotOf(Holder, Field);
			const bool bLinks = (Slot != nullptr) && (Slot->flags & ST_FF_SECRET) == 0 && (Slot->type == ST_F_MANY2ONE || Slot->type == ST_F_MANY2MANY);
			const std::string Linked = bLinks ? Holder.Related(Field).Model() : std::string();
			if (!bLinks || !MayRead(Env, Linked))
			{
				throw FError(FLocText::Format(LOCTEXT("NoLink", "'{0}' links to no records."), Field));
			}
			const FDocument None;
			const FDocument& Conditions = ListOf(Change, "conditions", None);
			RequireSearchable(Env[Linked], FieldsIn(Conditions));
			RequireWrittenDays(Env[Linked], Conditions);
		}
	}
} // namespace Studio

#undef LOCTEXT_NAMESPACE
