// What an automation may touch (FlowValues.h).
#include "Conditions.h"
#include "Flow.h"
#include "FlowValues.h"
#include "Members.h"
#include "ScreenFields.h"
#include "Windows.h"

#include <Strata/Base.h>
#include <base/models/ir_wording.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>

using namespace Strata;
using Studio::FDocument;
using Studio::MemberAt;

namespace
{
	constexpr int64_t MostLinks = 8; // from a record to a field a text of mail's names

	// Whether a field holds one plain value, so that it can be put into another and written into a text.
	bool HoldsOneValue(const st_field_slot& Slot)
	{
		static constexpr std::array<uint32_t, 10> Types{{ST_F_BOOL, ST_F_INT, ST_F_FLOAT, ST_F_MONETARY, ST_F_CHAR, ST_F_TEXT, ST_F_SELECTION, ST_F_DATE, ST_F_DATETIME, ST_F_MANY2ONE}};
		return std::ranges::find(Types, Slot.type) != Types.end();
	}

	// Whether there is a row that says so of a model.
	bool IsSaid(const FRecordset& Rows, const FDomain& What)
	{
		return Base::SearchCount(Rows, FDomain(What).Limit(1)) > 0;
	}

	// Whether the records of a model stay, and some role may change them: whatever is there for code alone, or is worked out from
	// other tables, gives nobody that right.
	// review: a model that is written by code alone and says in its rows of access that a role writes it would be offered; the
	// engine refuses the change then, as it does everywhere.
	bool IsKeptByPeople(const FEnv& System, const std::string& Model)
	{
		return IsSaid(System["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}, {.Field = "transient", .OperatorCode = ST_EQ, .Value = false}}) &&
		       IsSaid(System["ir.model.access"], FDomain{{.Field = "model_id.model", .OperatorCode = ST_EQ, .Value = Model}, {.Field = "perm_write", .OperatorCode = ST_EQ, .Value = true}, {.Field = "mode", .OperatorCode = ST_EQ, .Value = "allow"}});
	}

	// The model a link leads to.
	std::string LinkedBy(const FRecordset& Records, std::string_view Field)
	{
		return Records.Browse({}).Related(Field).Model();
	}

	bool IsLink(const FRecordset& Records, std::string_view Field)
	{
		const st_field_slot* const Slot = Studio::SlotOf(Records, Field);
		return Slot && Slot->type == ST_F_MANY2ONE;
	}

	// The rows of access that say this ("allow", "remove", "forbid") of reading a model.
	FDomain RowsOfReading(const std::string& Model, const char* Mode)
	{
		return FDomain{{.Field = "model_id.model", .OperatorCode = ST_EQ, .Value = Model}, {.Field = "perm_read", .OperatorCode = ST_EQ, .Value = true}, {.Field = "mode", .OperatorCode = ST_EQ, .Value = Mode}};
	}

	// The roles that have such a row themselves.
	std::set<st_id> RolesWithRow(const FEnv& System, const std::string& Model, const char* Mode)
	{
		std::set<st_id> Out;
		for (const FRecordset&& Row : Base::Search(System["ir.model.access"], RowsOfReading(Model, Mode) && FDomain{{.Field = "group_id", .OperatorCode = ST_NE, .Value = FValue()}}))
		{
			Out.insert(Row.Get("group_id").AsInt());
		}
		return Out;
	}

	// These roles and all that are built on them, but for those of `Without` and what only they lead to.
	std::set<st_id> WithThoseAbove(const FEnv& System, std::set<st_id> Roles, const std::set<st_id>& Without)
	{
		for (size_t Known = 0; Known != Roles.size();)
		{
			Known = Roles.size();
			const std::vector<st_id> Found(Roles.begin(), Roles.end());
			for (const st_id Above : Base::Search(System["res.groups"], FDomain{{.Field = "implied_ids", .OperatorCode = ST_IN, .Value = FValue::Ids(Found)}}).Ids())
			{
				if (!Without.contains(Above))
				{
					Roles.insert(Above);
				}
			}
		}
		return Roles;
	}

	bool MaySeeFields(const FRecordset& Records, const std::vector<std::string>& Fields)
	{
		FDomain Named;
		for (const std::string& Field : Fields)
		{
			Named.Where(Field, ST_NE, FValue());
		}
		return Studio::CanBeAsked(Records, Named);
	}

	// Whether a field there is can be written out for whoever asks: it is not kept from them, nor are the records it links to.
	bool MayBeWrittenOut(const FRecordset& Records, const std::string& Name)
	{
		const st_field_slot& Slot = *Studio::SlotOf(Records, Name);
		// review: one that is worked out each time it is read cannot be searched, and an app has no other way to ask whether it is kept
		// from somebody. It is let through: whoever may not see it finds three dots in the letter, never what it holds.
		const bool bAskable = (Slot.flags & (ST_FF_COMPUTED | ST_FF_STORED)) != ST_FF_COMPUTED;
		const bool bLeadsOn = Slot.type == ST_F_MANY2ONE || Slot.type == ST_F_ONE2MANY || Slot.type == ST_F_MANY2MANY;
		return (!bAskable || MaySeeFields(Records, {Name})) && (!bLeadsOn || Studio::MayRead(Records.Env(), LinkedBy(Records, Name)));
	}

	// Whether a field is one a step can change, by what it is and whose; not whether whoever asks sees it.
	bool IsOpenField(const FRecordset& Records, const st_field_slot& Slot, const std::string& Name)
	{
		static constexpr std::array<std::string_view, 7> Kept{{"id", "create_uid", "create_date", "write_uid", "write_date", "company_id", "parent_path"}};
		constexpr uint32_t Wanted = ST_FF_STORED, Unwanted = ST_FF_COMPUTED | ST_FF_READONLY | ST_FF_SECRET;
		if (!HoldsOneValue(Slot) || (Slot.flags & (Wanted | Unwanted)) != Wanted || std::ranges::find(Kept, Name) != Kept.end())
		{
			return false;
		}
		if (Slot.type != ST_F_MANY2ONE)
		{
			return true;
		}
		const std::string To = LinkedBy(Records, Name); // a colleague can be put in charge, but no role, setting or company given
		return To == "res.users" || Studio::IsOpenToFlows(To);
	}

	bool IsWhole(const Strata::FRecordset& Records, const std::string& Field, const FDocument& Value)
	{
		const uint32_t Type = Studio::SlotOf(Records, Field)->type;
		const bool bEmpty = Value.is_null() || Value == "" || (Value == false && Type != ST_F_BOOL);
		if (bEmpty)
		{
			return !(Studio::SlotOf(Records, Field)->flags & ST_FF_REQUIRED);
		}
		if (Type == ST_F_MANY2ONE)
		{ // to a record they see: the engine asks only whether there is one, and refuses in other words where they may read none
			return Value.is_number_integer() && Studio::MayRead(Records.Env(), LinkedBy(Records, Field)) && !Base::Search(Records.Env()[LinkedBy(Records, Field)], FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Studio::PlainValue(Value)}}).IsEmpty();
		}
		return Value.is_boolean() == (Type == ST_F_BOOL) && Studio::CanBeAsked(Records, FDomain{{.Field = Field, .OperatorCode = ST_EQ, .Value = Studio::PlainValue(Value)}});
	}

	// Whether what one field holds can be put into another, with nothing of it lost and nothing guessed.
	bool FitsInto(const FRecordset& Records, const std::string& Field, const Studio::FReachedField& From)
	{
		const uint32_t Type = Studio::SlotOf(Records, Field)->type;
		const auto IsText = [](uint32_t One)
		{ return One == ST_F_CHAR || One == ST_F_TEXT; };
		const auto IsDecimal = [](uint32_t One)
		{ return One == ST_F_FLOAT || One == ST_F_MONETARY; };
		if (Type == ST_F_MANY2ONE)
		{
			return From.Type == Type && LinkedBy(Records, Field) == LinkedBy(From.Holder, From.Name);
		}
		return From.Type == Type || (IsText(Type) && IsText(From.Type)) || (IsDecimal(Type) && (IsDecimal(From.Type) || From.Type == ST_F_INT));
	}

	// The two names of a path, the first empty where it is one of the record's own.
	std::pair<std::string, std::string> PartsOf(std::string_view Path)
	{
		const size_t Dot = Path.find('.');
		return Dot == std::string_view::npos ? std::pair<std::string, std::string>("", Path) : std::pair<std::string, std::string>(Path.substr(0, Dot), Path.substr(Dot + 1));
	}
} // namespace

std::set<std::string> Studio::ModelsForFlows(const FEnv& Env)
{
	std::set<std::string> Out;
	for (const std::string& Model : ModelsInMenus(Env))
	{
		if (IsOpenToFlows(Model) && IsKeptByPeople(Env.Sudo(), Model)) // access: whether it is such a table is asked, and nothing of its records
		{
			Out.insert(Model);
		}
	}
	return Out;
}

bool Studio::CanBeAsked(const FRecordset& Records, const FDomain& Conditions)
{
	try
	{
		Base::Search(Records, FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = FValue::Ref(0)}} && Conditions);
		return true;
	}
	catch (const FFault&) // a mistake of ours or of the app's, not a refusal
	{
		throw;
	}
	catch (const FError&)
	{
		return false;
	}
}

std::optional<Studio::FReachedField> Studio::ReachedBy(const FRecordset& Records, std::string_view Path)
{
	const auto [Link, Name] = PartsOf(Path);
	if (!IsFieldPath(Path) || (!Link.empty() && !IsLink(Records, Link)) || !MaySeeFields(Records, {std::string(Path)}))
	{
		return std::nullopt;
	}
	const FRecordset Holder = Link.empty() ? Records.Browse({}) : Records.Browse({}).Related(Link);
	const st_field_slot* const Slot = SlotOf(Holder, Name);
	return Slot && HoldsOneValue(*Slot) ? std::optional(FReachedField{Holder, Name, Slot->type}) : std::nullopt;
}

bool Studio::CanBeWrittenOut(const FRecordset& Records, std::string_view Path)
{
	if (std::ranges::count(Path, '.') > MostLinks || !Base::LeadsToField(Records.Env(), Records.Env().Hold(Records.Model()), Path))
	{
		return false;
	}
	FRecordset Holder = Records.Browse({});
	for (std::string_view Rest = Path;;)
	{
		const size_t Dot = std::min(Rest.find('.'), Rest.size());
		const std::string Name(Rest.substr(0, Dot));
		if (!MayBeWrittenOut(Holder, Name))
		{
			return false;
		}
		if (Dot == Rest.size())
		{
			return true;
		}
		Holder = Holder.Related(Name);
		Rest.remove_prefix(Dot + 1);
	}
}

bool Studio::LinksTo(const FRecordset& Records, std::string_view Field, std::string_view Model)
{
	return IsPlainName(Field) && IsLink(Records, Field) && LinkedBy(Records, Field) == Model && MaySeeFields(Records, {std::string(Field)});
}

std::vector<std::string> Studio::SettableFields(const FRecordset& Records)
{
	const st_model& Model = *Records.Raw().cache->model;
	std::vector<std::string> Out;
	for (std::ptrdiff_t At = 0; At <= std::ptrdiff_t(Model.fmask); ++At)
	{
		const st_field_slot& Slot = *std::next(Model.ftab, At);
		if (const std::string Name = Slot.name ? Detail::NameStr(Slot.name) : std::string(); !Name.empty() && IsOpenField(Records, Slot, Name))
		{
			Out.push_back(Name);
		}
	}
	std::ranges::stable_sort(Out);
	if (!MaySeeFields(Records, Out)) // most often all are there for them, and one question is enough
	{
		std::erase_if(Out, [&](const std::string& Name)
		{ return !MaySeeFields(Records, {Name}); });
	}
	return Out;
}

bool Studio::IsSettable(const FRecordset& Records, std::string_view Field)
{
	const std::string Name(Field);
	const st_field_slot* const Slot = IsPlainName(Field) ? SlotOf(Records, Field) : nullptr;
	return Slot && IsOpenField(Records, *Slot, Name) && MaySeeFields(Records, {Name});
}

bool Studio::CanBecome(const FRecordset& Records, const std::string& Field, const FDocument& Value)
{
	const uint32_t Type = SlotOf(Records, Field)->type;
	if (Value.contains("is"))
	{
		return IsWhole(Records, Field, Value["is"]);
	}
	if (Value.contains("today"))
	{
		return Type == ST_F_DATE || Type == ST_F_DATETIME;
	}
	if (Value.contains("owner"))
	{
		return Type == ST_F_MANY2ONE && LinkedBy(Records, Field) == "res.users";
	}
	const std::optional<FReachedField> From = ReachedBy(Records, TextIn(MemberAt(Value, "field")));
	return From && FitsInto(Records, Field, *From);
}

FValue Studio::ValueFor(const FRecordset& Record, const std::string& Field, const FDocument& Value)
{
	if (Value.contains("is"))
	{
		const FDocument& Fixed = Value["is"];
		return Fixed.is_null() || Fixed == "" ? FValue() : PlainValue(Fixed);
	}
	if (Value.contains("today"))
	{
		const int64_t Days = Value["today"].get<int64_t>();
		return SlotOf(Record, Field)->type == ST_F_DATE ? FValue(FDateValue{Today().Days + Days}) : FValue(Now().AddDays(static_cast<double>(Days)));
	}
	if (Value.contains("owner"))
	{
		return FValue::Ref(Record.Env().Uid());
	}
	const auto [Link, Name] = PartsOf(TextIn(MemberAt(Value, "field")));
	const FRecordset Holder = Link.empty() ? Record : Record.Related(Link).Seen();
	return Holder.IsEmpty() ? FValue() : Holder.Get(Name);
}

bool Studio::HasMessages(const FRecordset& Records)
{
	return Records.HasField("message_follower_ids") && Records.Env().HasModel("mail.template");
}

bool Studio::MayEverRead(const FRecordset& Records, st_id User)
{
	const FEnv System = Records.Env().Sudo(); // access: read are roles and their rows of access, for a yes or no that whoever tries the automation is told as well
	const std::string Model = Records.Model();
	const std::vector<st_id> Held = System["res.users"].Browse({User}).Related("group_ids").Ids();
	const auto HoldsOneOf = [&](const std::set<st_id>& Roles)
	{ return std::ranges::any_of(Held, [&](st_id Role)
	  { return Roles.contains(Role); }); };
	if (HoldsOneOf(WithThoseAbove(System, RolesWithRow(System, Model, "forbid"), {})))
	{
		return false;
	}
	return IsSaid(System["ir.model.access"], RowsOfReading(Model, "allow") && FDomain{{.Field = "group_id", .OperatorCode = ST_EQ, .Value = FValue()}}) || // everybody may
	       HoldsOneOf(WithThoseAbove(System, RolesWithRow(System, Model, "allow"), RolesWithRow(System, Model, "remove")));
}

FDomain Studio::InCompany(const FRecordset& Records, st_id Company)
{
	const st_field_slot* const Slot = SlotOf(Records, "company_id");
	if (!Slot || Slot->type != ST_F_MANY2ONE || !(Slot->flags & ST_FF_STORED))
	{
		return {}; // whose such a record is, its app's own rules say
	}
	return FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "company_id", .OperatorCode = ST_CHILD_OF, .Value = FValue::Ref(Company)}};
}
