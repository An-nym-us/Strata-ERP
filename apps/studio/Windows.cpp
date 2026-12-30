// The windows an entry or a button opens, and the copies Studio makes of them (Windows.h).
#include "Conditions.h"
#include "Windows.h"

#include <Strata/Base.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <set>

using namespace Strata;

namespace
{
	// ---- the text of a list or a dictionary in a window action, as Odoo writes them ----

	// Whether a text is one pair of brackets, from its first letter to its last, with all that is in it.
	bool IsOnePair(std::string_view Text, char Opening)
	{
		int Depth = 0;
		char Quote = 0;
		for (size_t At = 0; At < Text.size(); ++At)
		{
			const char Letter = Text[At];
			if (Quote)
			{
				At += Letter == '\\' ? 1 : 0;
				Quote = Letter == Quote ? '\0' : Quote;
				continue;
			}
			Quote = Letter == '\'' || Letter == '"' ? Letter : '\0';
			Depth += HasPart("[{(", {&Letter, 1}) ? 1 : 0;
			Depth -= HasPart("]})", {&Letter, 1}) ? 1 : 0;
			if (Depth <= 0)
			{
				return Depth == 0 && At + 1 == Text.size() && Text.front() == Opening;
			}
		}
		return false;
	}

	bool IsSame(const FValue& One, const FValue& Other)
	{
		if (One.IsNull() || Other.IsNull())
		{
			return One.IsNull() && Other.IsNull();
		}
		return One.Raw.type == ST_STR ? One.AsStr() == Other.AsStr() : One.AsInt() == Other.AsInt();
	}

	// The windows the menus open, by their numbers. `System`: under Sudo.
	FRecordset WindowsInMenus(const FEnv& System)
	{
		std::set<st_id> Numbers;
		for (const FRecordset&& Menu : Base::Search(System["ir.ui.menu"], FDomain()))
		{
			if (const int64_t Number = Studio::NumberOpened(Menu, Studio::WindowModel))
			{
				Numbers.insert(Number);
			}
		}
		return System[Studio::WindowModel].Browse(std::vector<st_id>(Numbers.begin(), Numbers.end())).Exists();
	}

	// Those of them an entry or a button can be made for, whoever asks. `System`: under Sudo.
	FRecordset WindowsToOpen(const FEnv& System)
	{
		std::set<st_id> OfEntries;
		for (const FRecordset&& Entry : Base::Search(System["studio.entry"], FDomain()))
		{
			OfEntries.insert(Entry.Get("action_id").AsInt());
		}
		return WindowsInMenus(System).Filtered([&](const FRecordset& Window)
		{ return !OfEntries.contains(Window.Id()) && Studio::IsOfNoRecord(Window); });
	}
} // namespace

bool Studio::IsReference(const FDocument& Name)
{
	return Name.is_number_integer() || (Name.is_string() && IsPlainName(Name.get<std::string>()));
}

FRecordset Studio::RecordCalled(const FEnv& System, std::string_view Model, const FDocument& Name)
{
	if (Name.is_number_integer())
	{
		return System[Model].Browse({Name.get<st_id>()}).Exists();
	}
	const FRecordset Named = System.Ref(Name.get<std::string>(), false);
	return Named.IsEmpty() || Named.Model() != Model ? System[Model] : Named.Exists(); // one that was deleted keeps its name
}

std::string Studio::WithMore(std::string_view Written, std::string_view Empty, const std::string& More)
{
	const std::string_view Text = Trimmed(Written).empty() ? Empty : Trimmed(Written);
	if (!IsOnePair(Text, Empty.front()))
	{
		return "";
	}
	std::string_view Inside = Trimmed(Text.substr(1, Text.size() - 2));
	Inside = Trimmed(Inside.substr(0, Inside.size() - (Inside.ends_with(',') ? 1 : 0)));
	return Empty.front() + std::string(Inside) + (Inside.empty() ? "" : ", ") + More + Empty.back();
}

bool Studio::IsOfNoRecord(const FRecordset& Window)
{
	return !HasPart(TextIn(Window, "domain"), "active_id") && !HasPart(TextIn(Window, "context"), "active_id");
}

bool Studio::MayRead(const FEnv& Env, const std::string& Model)
{
	try
	{
		Env[Model].CheckAccess(EPerm::Read);
		return true;
	}
	catch (const FError&)
	{
		return false;
	}
}

bool Studio::IsWindowFor(const FEnv& Env, const FRecordset& Window)
{
	if (Env.IsSudo())
	{ // untested (without the model): a window goes with the app of its model
		return !Window.IsEmpty() && Env.HasModel(TextIn(Window, "res_model"));
	}
	return Base::IsWindowThere(Env[WindowModel].Browse(Window.Ids())); // no for none
}

FVals Studio::WindowLike(const FRecordset& Window, const std::string& Name, const std::string& Domain, const std::string& Context)
{
	FVals Out = Window.Env().Vals({{"name", Name}, {"domain", Domain}, {"context", Context}});
	for (const char* Copied : {"res_model", "view_mode", "view_id", "search_view_id", "limit", "help"})
	{
		Out.Set(Copied, Window.Get(Copied));
	}
	return Out;
}

int64_t Studio::KeepWindow(const FEnv& System, int64_t Number, const FVals& Wanted)
{
	const FRecordset Window = Number ? System[WindowModel].Browse({Number}).Exists() : System[WindowModel];
	return KeepRecord(Window, Wanted, std::array<std::string_view, 9>{{"domain", "context", "name", "res_model", "view_mode", "view_id", "search_view_id", "limit", "help"}});
}

void Studio::WriteWhatDiffers(const FRecordset& Record, const FVals& Wanted, std::span<const std::string_view> Fields)
{
	if (std::ranges::any_of(Fields, [&](std::string_view Field)
	{ return !IsSame(Record.Get(Field), Wanted.Get(Field)); }))
	{
		Base::Write(Record, Wanted);
	}
}

st_id Studio::KeepRecord(const FRecordset& Record, const FVals& Wanted, std::span<const std::string_view> Fields)
{
	if (Record.IsEmpty())
	{
		return Base::Create(Record, Wanted).Id();
	}
	WriteWhatDiffers(Record, Wanted, Fields);
	return Record.Id();
}

st_id Studio::KeepWithRoles(const FRecordset& Record, const FVals& Wanted, std::span<const std::string_view> Fields, const std::vector<st_id>& Roles)
{
	FVals Whole = Wanted;
	Whole.Set("group_ids", FValue::Ids(Roles));
	std::vector<st_id> Had = Record.Related("group_ids").Ids();
	std::ranges::stable_sort(Had);
	if (!Record.IsEmpty() && Had != Roles)
	{
		Base::Write(Record, Whole);
	}
	return KeepRecord(Record, Record.IsEmpty() ? Whole : Wanted, Fields);
}

FRecordset Studio::WithAllBelow(const FRecordset& Records, std::string_view Above)
{
	FRecordset All = Records;
	for (FRecordset Level = Records; !Level.IsEmpty();)
	{
		Level = Base::Search(Records, FDomain{{.Field = Above, .OperatorCode = ST_IN, .Value = FValue::Ids(Level)}}.WithArchived()) - All;
		All = All | Level;
	}
	return All;
}

int64_t Studio::NumberOpened(const FRecordset& Menu, std::string_view Model)
{
	const std::string Opens = TextIn(Menu, "action"), Kind = std::string(Model) + ",";
	int64_t Number = 0;
	return Opens.starts_with(Kind) && std::from_chars(Opens.data() + Kind.size(), Opens.data() + Opens.size(), Number).ec == std::errc() ? Number : 0;
}

FRecordset Studio::CopiesOf(const FRecordset& Rows)
{
	std::vector<st_id> Numbers;
	for (const FRecordset&& Row : Rows)
	{
		Numbers.push_back(Row.Get("action_id").AsInt());
	}
	return Rows.Env()[WindowModel].Browse(Numbers).Exists();
}

std::map<st_id, std::string> Studio::KeysOf(const FEnv& System, std::string_view Model)
{
	std::map<st_id, std::string> Out;
	for (const FRecordset&& Named : Base::Search(System["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}}))
	{
		if (const std::string Key = TextIn(Named, "module") + "." + TextIn(Named, "name"); IsPlainName(Key)) // untested (always so): only somebody who writes such a name by hand gives another; its record goes by its number
		{
			Out.try_emplace(Named.Get("res_id").AsInt(), Key);
		}
	}
	return Out;
}

std::vector<Studio::FOpenable> Studio::OpenableWindows(const FEnv& Env)
{
	const FEnv System = Env.Sudo(); // access: IsWindowFor asks of each window whether it is there for them
	std::map<st_id, std::string> Keys = KeysOf(System, WindowModel);
	std::vector<FOpenable> Out;
	for (const FRecordset&& Window : WindowsToOpen(System))
	{
		if (IsWindowFor(Env, Window))
		{
			Out.push_back({Window, Keys[Window.Id()]});
		}
	}
	return Out;
}

std::set<std::string> Studio::ModelsInMenus(const FEnv& Env)
{
	std::set<std::string> Out;
	for (const FRecordset&& Window : WindowsToOpen(Env.Sudo())) // access: MayRead asks of each model whether it is there for them
	{
		if (const std::string Model = TextIn(Window, "res_model"); MayRead(Env, Model))
		{
			Out.insert(Model);
		}
	}
	return Out;
}
