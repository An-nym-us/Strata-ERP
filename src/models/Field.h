// What a field of a model is: its type, its options, what it is worked out from, and the values it can hold.
#pragma once

#include "models/Definitions.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	struct FModelClass;

	constexpr bool IsMany(uint32_t Ftype) noexcept
	{
		return Ftype == ST_F_ONE2MANY || Ftype == ST_F_MANY2MANY;
	}

	struct FField
	{
		// The small members stand together, so that no memory is lost between them; the texts and lists they go with follow.
		st_name Name = 0;
		uint32_t Type = 0;
		uint32_t Slot = 0;
		uint32_t Flags = 0;
		st_name Comodel = 0;
		st_name ModelsWith = 0;       // a mixin: the choices are the models that take it
		uint32_t DefaultMethodId = 0; // of DefaultMethod, as the next two of SearchMethod and GroupExpand
		uint32_t SearchMethodId = 0;
		uint32_t GroupExpandId = 0;
		st_name Inverse = 0;        // one2many: the many2one on the other model
		uint32_t Ondelete = 0;      // many2one: an st_ondelete
		uint32_t Compute = 0;       // its method id; 0 for a related field
		uint32_t InverseId = 0;     // of InverseName
		st_name CurrencyName = 0;   // Monetary: CurrencyField as a name
		st_name ContextDefault = 0; // "default_<name>": the context key that gives this field its default
		st_name ViaLink = 0;
		st_name ParentModel = 0;
		int Digits = -1;         // Float: decimals kept; -1: as many as the number has
		uint32_t Size = 0;       // Char: the most characters kept; 0: no limit
		bool bIndex = false;     // the database keeps an index on it
		bool bTextIndex = false; // and one that finds any part of its text
		bool bCopy = true;       // carried over when a record is duplicated
		bool bHasDefault = false;
		bool bCheckCompany = false; // a link held to records that all the record's companies share (CheckCompanies)
		bool bForDatabase = false;  // a setting with one value for the whole database (FRegistry::SetupSettings)
		bool bWriteThrough = false; // a related field that may be set: the value goes to the record it is read from
		bool bEndsReadOnly = false; // such a field whose value goes to one that is read-only: an app's own code may set it, nobody from outside
		bool bOverwritable = false; // a stored computed field a person may set: the value stays until what it is worked out from changes
		bool bFollowed = false;     // some method is told when it changes (AfterChanges)
		bool bInherited = false;    // reached through a delegation link
		bool bFromRecords = false;  // declared in records of the database (FModelDef::bFromRecords), and not only changed there
		std::string Label{}, Column{}, Help{};
		FVal DefaultValue{};
		std::vector<std::pair<std::string, std::string>> Selection{};
		std::vector<std::string> Formerly{}; // what it was called in older versions of its app (RenamedFrom)
		std::string RuleText{};              // of a computed one declared in records: the rule its method goes by
		std::vector<std::string> Apps{};     // apps that contributed a definition
		std::vector<std::string> Groups{};   // the roles (external ids) that see the field; none: everyone does
		std::vector<st_name> Marks{};        // every attribute switched on for it, an app's own included (fields_with)
		// A setting's own options: the ir.config_parameter key it takes the place of, the role name it answers for.
		std::string Replaces{}, ImpliedGroup{};
		std::string CurrencyField{}; // Monetary: the many2one naming the currency
		std::string Domain{};        // links: which records a client offers, as declared
		std::string DefaultMethod{}; // the method that gives the default, if one does
		std::string SearchMethod{};  // the method that turns a condition on this computed field into conditions on others, if one does
		std::string GroupExpand{};   // the method that gives the columns of a board grouped by this link, if one does
		// Relational fields, resolved once every model's fields are known.
		FModelClass* LinkedModel = nullptr;                                    // the model the field refers to
		std::string RelationTableName{}, RelationColumn1{}, RelationColumn2{}; // many2many
		using FTargets = std::vector<std::pair<FModelClass*, uint32_t>>;
		FTargets Watchers{}; // many2one: one2many fields elsewhere that list records by this field
		FTargets Mirrors{};  // many2many: other fields showing the same relation table
		// Computed and related fields.
		std::string ComputeName{};          // the method that works the value out
		std::vector<st_name> Related{};     // a related field: the path it reads
		std::vector<st_name> SumOf{};       // a total: the list of children, then the number added up (none: they are counted)
		std::vector<std::string> Depends{}; // the paths the value is worked out from, as declared
		std::vector<FTargets> Inputs{};     // the same field by field, with those of every field its method sets beside it
		bool bReadsOthers = false;          // some of them are another record's, a list of records, or a value that is not stored
		std::string InverseName{};          // the method that takes a value given for a computed field
		std::vector<st_name> ContextKeys{}; // a computed field that is not stored: context values it is worked out from
		std::vector<st_name> AddsUp{};      // the same: the models whose records it adds up (DependsOnModels)
		// "When this field changes on some records, work `Slot` of `Target` out again
		// for the records of `Target` that reach them through `Path`" (an empty path:
		// for those same records). `bBoth`: the change moves links, so the records
		// reached before the change count as well as those reached after it.
		struct FTrigger
		{
			FModelClass* Target;
			uint32_t Slot;
			std::string Path;
			bool bBoth;
		};
		std::vector<FTrigger> Triggers{};

		[[nodiscard]] bool Required() const noexcept
		{
			return HasFlag(Flags, ST_FF_REQUIRED);
		}
		// Whether nobody may set it from outside.
		[[nodiscard]] bool IsReadOnly() const noexcept
		{
			return HasFlag(Flags, ST_FF_READONLY) || bEndsReadOnly;
		}
		[[nodiscard]] bool Computed() const noexcept
		{
			return HasFlag(Flags, ST_FF_COMPUTED);
		}
		[[nodiscard]] bool Stored() const noexcept
		{
			return HasFlag(Flags, ST_FF_STORED);
		}
		// Whether an app may be told of its changes by its name (ir.follow): one value kept with the record itself.
		[[nodiscard]] bool MayBeFollowed() const noexcept
		{
			return Stored() && !bInherited && !IsMany(Type) && Type != ST_F_BINARY;
		}
		// Worked out as whoever reads it, so its value is theirs: computed, not stored and not related (those are the same for
		// everyone and worked out with everything in reach). A related one that people declared shows each reader what they may
		// see: an app's author answers for what is shown through a link, a record in the database does not.
		[[nodiscard]] bool WorkedOutAsReader() const noexcept
		{
			return Computed() && !Stored() && (Related.empty() || bFromRecords);
		}
		// Whether the value kept of it is its reader's alone, so code under sudo and the user each have their own: worked out as
		// its reader, and not one that can be written, which holds what was written for everyone until its inverse takes it.
		[[nodiscard]] bool HeldForItsReader() const noexcept
		{
			return WorkedOutAsReader() && InverseId == 0;
		}
	};

	// What a reference field holds: a record of any model, written "res.partner,5".
	struct FReferred
	{
		std::string Model{};
		st_id Id = 0;

		[[nodiscard]] std::string Text() const;
		static bool Parse(std::string_view Text, FReferred& Out); // false when it is not such a text
	};

	// Whether a selection has this choice, or a reference may name this model.
	bool HasChoice(const FField& Field, std::string_view Choice);
	// How a value of a field of this type is kept in the cache: 'f' a number with a fraction, 's' text, and so on.
	char KindLetter(uint32_t Type) noexcept;
	// Converts a value to the field's storage type; false with a message if it cannot.
	bool ConvertToFieldType(const FField& Field, const FVal& In, FVal& Out, std::string& ErrorText);
	// Whether the field is declared with the attribute `Mark` ("tracking"). Written "@tracking": only where the field is
	// worked out and kept, one value with each record, so that it changes by itself when something else does.
	// "->res.partner" is no attribute: the field links to one record of that model; "=>res.partner": to any number.
	bool IsMarked(const FField& Field, st_name Mark);
	// A value written as text ("true", "100", "2026-12-31"; FVal::Text writes it), for a field of
	// this type that holds one value. Null when it was read into `Out`, else what it should have been.
	const char* FromText(uint32_t Type, const std::string& Text, FVal& Out);
	const char* TypeName(uint32_t Ftype) noexcept;
} // namespace Strata::Core
