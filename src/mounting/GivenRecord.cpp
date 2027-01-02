// The values of a record in a data file, read for the fields they are for: plain text, external ids, and Python.
#include "mounting/GivenRecord.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "basics/PythonText.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "mounting/DataLoad.h"
#include "mounting/WrittenConditions.h"
#include "records/Environment.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// A copy in the request's memory, where what a value points to has to be.
		template <class T>
		const T* Kept(FEnv& Env, const std::vector<T>& Items)
		{
			// bytes: room for as many, filled one by one
			T* const Copy = static_cast<T*>(Detail::TakeMemory(&Env.Abi, sizeof(T) * std::max<size_t>(1, Items.size())));
			std::ranges::copy(Items, Detail::ListOf(Copy, Items.size()).begin());
			return Copy;
		}

		// One entry of a list of commands, however it is spelled: the operation (the op of an st_command, -1 for none)
		// and what it is given.
		struct FWrittenCommand
		{
			int OperatorCode = -1;
			std::vector<const FPythonValue*> Given{};
		};

		// Command.link(ref('a'))
		FWrittenCommand ReadNamedCommand(const FPythonValue& Item)
		{
			static constexpr std::array<std::string_view, 7> Names{{"create", "update", "delete", "unlink", "link", "clear", "set"}};
			FWrittenCommand Out;
			if (const auto Found = std::ranges::find(Names, Item.Text.substr(8)); Found != Names.end())
			{
				Out.OperatorCode = NumberAs<int>(Found - Names.begin());
			}
			for (const FPythonValue& Arg : Item.Items)
			{
				Out.Given.push_back(&Arg);
			}
			return Out;
		}

		// (4, ref('a')), (1, ref('a'), {...}), (6, 0, [ref('a')])
		FWrittenCommand ReadNumberedCommand(const FPythonValue& Item)
		{
			FWrittenCommand Out;
			const int OperatorCode = Out.OperatorCode = NumberAs<int>(Item.Items.at(0).Number);
			const size_t Has = Item.Items.size();
			if ((OperatorCode == 0 || OperatorCode == 6) && Has > 2)
			{
				Out.Given.push_back(&Item.Items.at(2));
			}
			else if (OperatorCode == 1 && Has > 2)
			{
				Out.Given.push_back(&Item.Items.at(1));
				Out.Given.push_back(&Item.Items.at(2));
			}
			else if (OperatorCode >= 2 && OperatorCode <= 4 && Has > 1)
			{
				Out.Given.push_back(&Item.Items.at(1));
			}
			return Out;
		}

		FWrittenCommand ReadCommand(const FPythonValue& Item)
		{
			if (Item.Kind == FPythonValue::Call && Item.Text.starts_with("Command."))
			{
				return ReadNamedCommand(Item);
			}
			if (Item.Kind == FPythonValue::List && !Item.Items.empty() && Item.Items.at(0).Kind == FPythonValue::Int && Item.Items.at(0).Number >= 0 && Item.Items.at(0).Number <= 6)
			{
				return ReadNumberedCommand(Item);
			}
			return {};
		}

	} // namespace

	FGivenRecord::FGivenRecord(FDataLoad& In, const FModelClass* Of)
		: Load(In), Model(Of), Values(In.AppEnv().Vals())
	{
	}

	const FField& FGivenRecord::FieldOf(std::string_view Name) const
	{
		const FField* const Named = Model->FieldNamed(FindPermanentName(Name)); // looked up, not added: a name nobody has is no field
		if (Named == nullptr)
		{
			Load.Fail("model '" + Model->NameText + "' has no field '" + std::string(Name) + "'");
		}
		return *Named;
	}

	std::string FGivenRecord::WhichField(const FField& Field) const
	{
		return "field '" + NameToText(Field.Name) + "' of " + Model->NameText;
	}

	void FGivenRecord::Give(const FField& Field, const FValue& Value) noexcept(false)
	{
		GApi->vals_set(Values.Raw(), Field.Name, Value.Raw);
	}

	void FGivenRecord::SetText(const FField& Field, std::string_view Given)
	{
		Give(Field, TextValue(Field, Given));
	}

	void FGivenRecord::SetPython(const FField& Field, std::string_view Source)
	{
		Give(Field, PythonValue(Field, ReadPython(Source, [this](std::string_view Id)
		{ return Load.RecordOf(Id).Id; })));
	}

	void FGivenRecord::SetRecord(const FField& Field, std::string_view Id)
	{
		GiveRecord(Field, Load.RecordOf(Id));
	}

	void FGivenRecord::GiveRecord(const FField& Field, const FReferred& Target)
	{
		if (Field.Type == ST_F_REFERENCE)
		{
			Give(Field, Load.AppEnv().Hold(Target.Text()));
			return;
		}
		Give(Field, Field.Type == ST_F_MANY2ONE ? FValue::Ref(Target.Id) : FValue(Target.Id));
	}

	void FGivenRecord::SetBytes(const FField& Field, std::string_view Bytes)
	{
		Give(Field, FValue::Bytes(Bytes));
	}

	const FField* FGivenRecord::UsedField(const FField& Field, const FModelClass* Found, const std::string& Name) const
	{
		const FField* const Used = Name.empty() || Name == "id" ? nullptr : RequirePointed(Found).FieldNamed(FindPermanentName(Name));
		if (Used == nullptr && !Name.empty() && Name != "id")
		{
			Load.Fail("model '" + RequirePointed(Found).NameText + "' has no field '" + Name + "' to use");
		}
		const bool bGivesLink = (Used == nullptr) || Used->Type == ST_F_MANY2ONE;
		const FModelClass* const LeadsTo = (Used == nullptr) ? Found : Used->LinkedModel;
		const bool bTakesLink = Field.Type == ST_F_MANY2ONE || IsMany(Field.Type);
		const bool bFits = bTakesLink ? bGivesLink && LeadsTo == Field.LinkedModel : (Used == nullptr) || (!bGivesLink && !IsMany(Used->Type));
		if (!bFits)
		{
			Load.Fail("what is found is not what the field takes: " + ((Used == nullptr) ? "records of " + RequirePointed(Found).NameText : "'" + Name + "' of " + RequirePointed(Found).NameText));
		}
		return Used;
	}

	void FGivenRecord::SetFound(const FField& Field, const FSearched& Asked)
	{
		const std::string Of = Asked.Model.empty() && (Field.LinkedModel != nullptr) ? Field.LinkedModel->NameText : Asked.Model;
		if (Of.empty())
		{
			Load.Fail("the field leads to no records of one model: say whose are looked for with model=\"...\"");
		}
		const FModelClass* const Found = Load.ModelOf(Of, "search=\"...\"");
		const FField* const Used = UsedField(Field, Found, Asked.Use);
		// fuzzed: DataXml
		const FPythonValue Written = ReadPython(Asked.Conditions, [this](std::string_view Id)
		{ return Load.RecordOf(Id).Id; }, "search");
		const FWrittenConditions Conditions(Written);
		const bool bMany = IsMany(Field.Type);
		const FRecordset Records = Base::Search(Load.AppEnv()[Of], FDomain(Conditions.Domain()).Limit(bMany ? 0 : 2));
		if (bMany)
		{
			std::vector<st_id> Ids;
			Ids.reserve(Records.Num());
			for (uint32_t Index = 0; Index < Records.Num(); ++Index)
			{
				Ids.push_back((Used == nullptr) ? Records[Index].Id() : Records[Index].Get(NameToText(Used->Name)).AsInt()); // 0, where the link is empty, is no record's
			}
			SetRecords(Field, Ids);
		}
		else if (Records.Num() > 1)
		{
			Load.Fail("several records of " + Of + " meet the conditions, where one is wanted: narrow them, or name the record with ref=\"...\"");
		}
		else if (Records.IsEmpty())
		{
			Give(Field, {});
		}
		else if (Used == nullptr)
		{
			GiveRecord(Field, {.Model = Of, .Id = Records.Id()});
		}
		else
		{
			Give(Field, Records.Get(NameToText(Used->Name)));
		}
	}

	void FGivenRecord::SetRecords(const FField& Field, const std::vector<st_id>& Ids)
	{
		Give(Field, CommandsValue({SetCommand(Ids)}));
	}

	void FGivenRecord::Save(const std::string& Id)
	{
		Load.MakeOrUpdateRecord(Model, Id, Values);
	}

	FValue FGivenRecord::TextValue(const FField& Field, std::string_view Given) const
	{
		const bool bKeepSpace = Field.Type == ST_F_TEXT || Field.Type == ST_F_HTML;
		const std::string Text(bKeepSpace ? Given : Trimmed(Given));
		if (IsMany(Field.Type))
		{
			Load.Fail(WhichField(Field) + " lists records: give it with eval=\"[...]\", or in a CSV column named '" + NameToText(Field.Name) + "/id'");
		}
		FVal Value;
		if (const char* Kind = FromText(Field.Type, Text, Value))
		{
			Load.Fail("'" + Text + "' is not " + Kind + " (" + WhichField(Field) + ")");
		}
		return Value.IsText() ? FValue(Load.AppEnv().Hold(Text)) : FValue(Value.View());
	}

	FValue FGivenRecord::PythonValue(const FField& Field, const FPythonValue& Python) const
	{
		if (IsMany(Field.Type))
		{
			return PythonCommands(Field, Python);
		}
		const bool bNumber = Field.Type == ST_F_FLOAT || Field.Type == ST_F_MONETARY;
		const bool bYesOrNo = Python.Kind == FPythonValue::Bool;
		const bool bWhole = Python.Kind == FPythonValue::Int;
		if (Python.Kind == FPythonValue::None)
		{
			return {};
		}
		if ((bYesOrNo || bWhole) && Field.Type == ST_F_BOOL)
		{
			return {Python.Number != 0};
		}
		if (bYesOrNo && (Python.Number == 0))
		{
			return {}; // False: nothing, as Odoo writes it
		}
		if (bWhole && Field.Type == ST_F_MANY2ONE)
		{
			return FValue::Ref(Python.Number);
		}
		if (bWhole)
		{
			if (bNumber)
			{
				return NumberCutTo<double>(Python.Number);
			}
			return Field.Type == ST_F_INT ? FValue(Python.Number) : TextValue(Field, std::to_string(Python.Number));
		}
		if (Python.Kind == FPythonValue::Float && bNumber)
		{
			return {Python.Real};
		}
		if (Python.Kind == FPythonValue::Float && Field.Type == ST_F_INT)
		{
			const int64_t Nearest = std::llround(Python.Real);
			return {Nearest};
		}
		if (Python.Kind == FPythonValue::Str)
		{
			return TextValue(Field, Python.Text);
		}
		Load.Fail("that value does not fit " + WhichField(Field));
	}

	FValue FGivenRecord::CommandsValue(const std::vector<st_command>& Commands) const
	{
		return {Detail::PointerValue<ST_COMMANDS>(Kept(Load.HostEnv(), Commands), NumberAs<uint32_t>(Commands.size()))};
	}

	st_command FGivenRecord::SetCommand(const std::vector<st_id>& Ids) const
	{
		st_command Command{};
		Command.op = ST_CMD_SET;
		Command.ids = Kept(Load.HostEnv(), Ids);
		Command.n = NumberAs<uint32_t>(Ids.size());
		return Command;
	}

	st_command FGivenRecord::SetCommand(const FField& Field, const FPythonValue& List) const
	{
		const bool bRecords = List.Kind == FPythonValue::List && std::ranges::all_of(List.Items, [](const FPythonValue& Item) noexcept
		{ return Item.Kind == FPythonValue::Int; });
		if (!bRecords)
		{
			Load.Fail(WhichField(Field) + ": a list of records is expected, like [ref('a'), ref('b')]");
		}
		std::vector<st_id> Ids;
		Ids.reserve(List.Items.size());
		for (const FPythonValue& Item : List.Items)
		{
			Ids.push_back(Item.Number);
		}
		return SetCommand(Ids);
	}

	FValue FGivenRecord::PythonCommands(const FField& Field, const FPythonValue& Python) const
	{
		if (Python.Kind == FPythonValue::None || (Python.Kind == FPythonValue::Bool && (Python.Number == 0)))
		{
			st_command Clear{};
			Clear.op = ST_CMD_CLEAR;
			return CommandsValue({Clear});
		}
		if (Python.Kind != FPythonValue::List)
		{
			Load.Fail(WhichField(Field) + " lists records: give it a list");
		}
		const bool bPlain = std::ranges::all_of(Python.Items, [](const FPythonValue& Item) noexcept
		{ return Item.Kind == FPythonValue::Int; });
		if (bPlain)
		{
			return CommandsValue({SetCommand(Field, Python)});
		}
		std::vector<st_command> Commands;
		Commands.reserve(Python.Items.size());
		for (const FPythonValue& Item : Python.Items)
		{
			Commands.push_back(PythonCommand(Field, Item));
		}
		return CommandsValue(Commands);
	}

	st_command FGivenRecord::PythonCommand(const FField& Field, const FPythonValue& Item) const
	{
		static constexpr std::array<size_t, 7> Needs{{1, 2, 1, 1, 1, 0, 1}};
		const auto [OperatorCode, Given] = ReadCommand(Item);
		if (OperatorCode < 0 || Given.size() != Needs.at(static_cast<size_t>(OperatorCode)))
		{
			Load.Fail(WhichField(Field) + ": each entry is a command, like (0, 0, {'name': 'x'}), (4, ref('a')), (6, 0, [ref('a')]) or Command.link(ref('a'))");
		}
		st_command Command{};
		if (OperatorCode == ST_CMD_SET)
		{
			Command = SetCommand(Field, *Given.at(0));
			return Command;
		}
		Command.op = NumberAs<uint32_t>(OperatorCode);
		if (OperatorCode == ST_CMD_CREATE)
		{
			Command.vals = NestedValues(Field.LinkedModel, *Given.at(0));
		}
		else if (OperatorCode != ST_CMD_CLEAR)
		{
			if (Given.at(0)->Kind != FPythonValue::Int)
			{
				Load.Fail(WhichField(Field) + ": a command names its record with ref('id')");
			}
			Command.id = Given.at(0)->Number;
			if (OperatorCode == ST_CMD_UPDATE)
			{
				Command.vals = NestedValues(Field.LinkedModel, *Given.at(1));
			}
		}
		return Command;
	}

	st_vals* FGivenRecord::NestedValues(const FModelClass* Of, const FPythonValue& Dict) const
	{
		if (Dict.Kind != FPythonValue::Dict || (Of == nullptr))
		{
			Load.Fail("the values of a record are written {'field': value, ...}");
		}
		FGivenRecord Nested(Load, Of);
		for (size_t Index = 0; Index + 1 < Dict.Items.size(); Index += 2)
		{
			if (Dict.Items.at(Index).Kind != FPythonValue::Str)
			{
				Load.Fail("the values of a record are written {'field': value, ...}");
			}
			const FField& Field = Nested.FieldOf(Dict.Items.at(Index).Text);
			Nested.Give(Field, Nested.PythonValue(Field, Dict.Items.at(Index + 1)));
		}
		return Nested.Values.Raw();
	}

	const char* FromText(uint32_t Type, const std::string& Text, FVal& Out)
	{
		Out = FVal{};
		switch (Type)
		{
			case ST_F_BOOL:
				Out.Type = ST_BOOL;
				Out.IntValue = static_cast<int64_t>(Text == "1" || Text == "true" || Text == "True");
				return (Out.IntValue != 0) || Text.empty() || Text == "0" || Text == "false" || Text == "False" ? nullptr : "true or false";
			case ST_F_INT:
			case ST_F_MANY2ONE:
				Out.Type = Type == ST_F_INT ? ST_INT : ST_REF;
				{ // digits and nothing else: no number too large for 64 bits, no spaces or other signs after it
					const std::optional<int64_t> Whole = WholeNumber(Text);
					Out.IntValue = Whole.value_or(0);
					return Whole ? nullptr : "a whole number";
				}
			case ST_F_FLOAT:
			case ST_F_MONETARY:
				Out.Type = ST_FLOAT;
				// written in decimals, and one there is: not hex, nan or inf, nor too large for a double
				return ReadNumber(Text, Out.FloatValue).bWholeText && std::isfinite(Out.FloatValue) ? nullptr : "a number";
			case ST_F_DATE:
			{
				FDateValue Day;
				const bool bRead = FDateValue::Parse(Text, Day);
				Out.Type = ST_DATE;
				Out.IntValue = Day.Days;
				return bRead ? nullptr : "a date (write it like 2026-12-31)";
			}
			case ST_F_DATETIME:
			{
				FDatetimeValue Moment;
				const bool bRead = FDatetimeValue::Parse(Text, Moment);
				Out.Type = ST_DATETIME;
				Out.IntValue = Moment.Micros;
				return bRead ? nullptr : "a date and time (write it like 2026-12-31 18:30:00)";
			}
			default:
				Out = FVal::OfStr(Text);
				return nullptr;
		}
	}

} // namespace Strata::Core
