// One record as a data file gives it: its values, each written as text, as an external id or in Python (eval="...").
#pragma once

#include "models/Registry.h"

#include <Strata/Base.h>

#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	class FDataLoad;
	struct FPythonValue;
	struct FReferred;

	// A record looked for by its values, as <field search="..." model="..." use="..."/> writes it.
	struct FSearched
	{
		std::string Conditions{}; // in Python: [('name', '=', 'X')]
		std::string Model{};      // whose records; empty: those the field leads to
		std::string Use{};        // the field of theirs that is given; empty: the record itself
	};

	class FGivenRecord
	{
	public:
		FGivenRecord(FDataLoad& In, const FModelClass* Of);
		FGivenRecord(const FGivenRecord&) = delete;
		FGivenRecord& operator=(const FGivenRecord&) = delete;
		FGivenRecord(FGivenRecord&&) = delete;
		FGivenRecord& operator=(FGivenRecord&&) = delete;
		~FGivenRecord() = default;

		[[nodiscard]] const FField& FieldOf(std::string_view Name) const; // fails when the model has none of that name
		// "field 'name' of res.partner", for what goes wrong with it.
		[[nodiscard]] std::string WhichField(const FField& Field) const;

		void Set(std::string_view Name, const FValue& Value)
		{
			Values.Set(Name, Value);
		}
		// A value written as text, for a field of its type.
		void SetText(const FField& Field, std::string_view Given);
		// A value written in Python, as Odoo's eval="...".
		void SetPython(const FField& Field, std::string_view Source);
		// The record with this external id: a link, a reference, or its number.
		void SetRecord(const FField& Field, std::string_view Id);
		// The record that meets some conditions, or none when none does; several are refused, except for a field that lists
		// records, which gets them all.
		void SetFound(const FField& Field, const FSearched& Asked);
		// Bytes, for a binary field.
		void SetBytes(const FField& Field, std::string_view Bytes);
		// These records and no others, for a field that lists records.
		void SetRecords(const FField& Field, const std::vector<st_id>& Ids);

		// Makes the record, or updates the one that has this external id.
		void Save(const std::string& Id);

	private:
		void Give(const FField& Field, const FValue& Value) noexcept(false); // what a value views is copied, which may need memory
		void GiveRecord(const FField& Field, const FReferred& Target);
		// The field `Name` of a found record that is given to `Field`, null for the record itself; fails when it does not fit.
		[[nodiscard]] const FField* UsedField(const FField& Field, const FModelClass* Found, const std::string& Name) const;
		[[nodiscard]] FValue TextValue(const FField& Field, std::string_view Given) const;
		[[nodiscard]] FValue PythonValue(const FField& Field, const FPythonValue& Python) const;
		// Commands for a field that lists records: Odoo's [(0, 0, {...}), (4, id), (6, 0, [ids])],
		// Command.create({...}) and the rest, or a plain list of ids (these records and no others).
		[[nodiscard]] FValue PythonCommands(const FField& Field, const FPythonValue& Python) const;
		[[nodiscard]] st_command PythonCommand(const FField& Field, const FPythonValue& Item) const;
		[[nodiscard]] st_command SetCommand(const FField& Field, const FPythonValue& List) const;
		[[nodiscard]] st_command SetCommand(const std::vector<st_id>& Ids) const;
		[[nodiscard]] FValue CommandsValue(const std::vector<st_command>& Commands) const;
		// The values of a record a command makes or changes: {'field': value, ...}.
		st_vals* NestedValues(const FModelClass* Of, const FPythonValue& Dict) const;

		FDataLoad& Load;
		const FModelClass* Model;
		FVals Values;
	};

} // namespace Strata::Core
