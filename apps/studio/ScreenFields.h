// Reading a screen: which fields it shows, to whom, under what name, and which of them can be filled in on it for something new.
#pragma once

#include <Strata/Sdk.h>

#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Studio
{
	// Lists of roles, "sales.manager,sales.seller": whoever looks has to have one of each.
	using FRoleLists = std::set<std::string>;

	// One place where a field stands.
	struct FFieldPlace
	{
		bool bShown = false;              // to somebody, at some time
		bool bFilled = false;             // a person can fill it in there, at some time
		bool bAsked = false;              // the screen asks for it, always or under a condition of its own
		FRoleLists Roles{};               // of the element and of all that is round it; of a column those within its table
		std::set<std::string> OnlyWhen{}; // what hides or locks it there for some records and not for others, as it is written
		std::string Label{};              // the words the screen itself has for it, empty for the field's own
	};

	// Whose fields they are.
	struct FFieldsOwner
	{
		Strata::FRecordset Holder{}; // none, of the model the fields are of
		std::string Outer{};         // for fields of lines: the model of what holds them
	};

	struct FScreenField
	{
		FFieldsOwner Of{};
		std::vector<FFieldPlace> Places{};
	};

	// By name; a field of the lines in another by both names, "order_line/name".
	using FScreenFields = std::map<std::string, FScreenField>;

	// The name of a field in FScreenFields; `Lines`: that of the field whose lines it is of, empty for the screen's own records.
	std::string PathWithin(const std::string& Lines, std::string_view Name);

	// What the engine knows of a field of a model that is there (`Holder`: any of its records, or none); null where it has no such field.
	const st_field_slot* SlotOf(const Strata::FRecordset& Holder, std::string_view Name);

	// The same of the field at the end of a path along links to one record, "partner_id.country_id.code", ten steps long at the most.
	// Nobody's rights are asked.
	const st_field_slot* SlotAlong(const Strata::FRecordset& Holder, std::string_view Path);

	// Reads a screen of the model (`Holder`: none of its records) from its XML with its roles (Base::WholeView), or without.
	FScreenFields FieldsOf(const Strata::FRecordset& Holder, const std::string& Arch);

	// Where people can make something new on a screen and save it: "" for its own records, else the field that holds the lines.
	std::map<std::string, FFieldsOwner> NewPlacesOf(const Strata::FRecordset& Holder, const std::string& Arch);

	// Whether something new cannot be saved while the field is empty, and nothing but a person fills it in. `bStays`: it stays
	// on the screen, hidden, so that what the model's own methods put in it when a form opens is saved. `FilledIn`: whether a
	// person fills in another field of the same records on that screen.
	bool HasToBeFilled(const FFieldsOwner& Of, std::string_view Name, bool bStays, const std::function<bool(const std::string&)>& FilledIn);

	// Whether the screen alone asks for the field, which the model does without, and nothing but a person fills it in: an app may
	// refuse something new without it, in a check that only the app knows.
	bool IsAskedFor(const FScreenField& Field, std::string_view Name);

	// The words a screen has for itself, those of its outermost element; empty where it has none.
	std::string TitleOf(const std::string& Arch);

	// Whether every button with this id, a plain name, is the form's own and stands in a bar, or in a box of smart buttons where not
	// the bar alone is its place.
	bool IsButtonInPlace(const std::string& Arch, const std::string& Id, bool bBarAlone);

	// A smart button that counts what links to the record on a form (type="linked"), whether a view names it or the engine made it.
	struct FLinkedButton
	{
		std::string Name{}; // the link, "sale.order.partner_id"
		int64_t Window = 0; // what it opens, by its number
		bool bMade = false; // by the engine: it is in no view
	};

	// Those of the form itself, in their order; what is within a field is another record's.
	std::vector<FLinkedButton> LinkedButtonsOn(const std::string& Arch);

	// Whether a search has a filter of this name, a plain one, and every one it has goes by conditions and by no date.
	bool AreFiltersByRules(const std::string& Arch, const std::string& Name);

	// Whether a form has a box of smart buttons of its own.
	bool HasBox(const std::string& Arch);

	// Whether a form shows the messages of its record beside it, where a letter is written. Those in a tab do not count: the engine takes
	// a button that writes only where they are the form's own child.
	bool HasMessages(const std::string& Arch);

	// Whether every button that asks for this role beside the app's is the form's own and stands right in this element, an XPath's step.
	bool AreAllIn(const std::string& Arch, const std::string& Role, const std::string& Holder);

	// The roles elements ask for themselves, of those that ask for any: "field|email|1" (its kind, its name, and which of those
	// that are alike in both it is, in the order they are written) -> its lists, with ";" between them.
	std::map<std::string, std::string> RolesByElement(const std::string& Arch);

	// The fields one change of a view that changes another is about, by its number (-1: all of them), as `left_out` of
	// Base::WholeView counts them: what it puts in, else the field it changes.
	std::vector<std::string> FieldsInChange(const std::string& Arch, int64_t Number);
} // namespace Studio
