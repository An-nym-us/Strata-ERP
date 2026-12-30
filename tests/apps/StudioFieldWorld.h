// Pretended models for the tests of fields and formulas made in Studio (apps/studio, FieldCheck.h), and one function a fuzz
// target can call. No database: what the checks ask of the engine is answered from the lists below.
#pragma once

#include "Strata/Base.h"

#include <studio/FieldCheck.h>
#include <studio/FormulaRun.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace StudioFields
{
	using Studio::FDeclaredField;
	using Studio::FDocument;

	// A field as an app declares it: kept, and seen by whoever sees the record where `Field` names no roles.
	inline FDeclaredField Kept(FDeclaredField Field)
	{
		Field.bStored = true;
		Field.bSecret = false;
		if (!Field.Roles)
		{
			Field.Roles.emplace();
		}
		return Field;
	}
	inline FDeclaredField NotStored(FDeclaredField Field)
	{
		FDeclaredField Out = Kept(std::move(Field));
		Out.bStored = false;
		return Out;
	}
	inline FDeclaredField Secret(FDeclaredField Field)
	{
		FDeclaredField Out = Kept(std::move(Field));
		Out.bSecret = true;
		return Out;
	}
	// A model with records that people keep; with `Being`, one that is this besides.
	inline Studio::FDeclaredModel ModelOf(bool Studio::FDeclaredModel::* Being = nullptr)
	{
		Studio::FDeclaredModel Out{.bAbstract = false, .bPassing = false, .bByCode = false, .bGivesRights = false};
		if (Being != nullptr)
		{
			Out.*Being = true;
		}
		return Out;
	}

	inline std::map<std::string, Studio::FDeclaredModel> AllModels()
	{
		std::map<std::string, Studio::FDeclaredModel> Out;
		Out.emplace("shop.order", ModelOf());
		Out.emplace("shop.customer", ModelOf());
		Out.emplace("res.users", ModelOf());
		Out.emplace("res.groups", ModelOf());
		Out.emplace("res.company", ModelOf());
		Out.emplace("ir.ui.menu", ModelOf());
		Out.emplace("studio.screen", ModelOf());
		Out.emplace("shop.abstract", ModelOf(&Studio::FDeclaredModel::bAbstract));
		Out.emplace("shop.window", ModelOf(&Studio::FDeclaredModel::bPassing));
		Out.emplace("shop.log", ModelOf(&Studio::FDeclaredModel::bByCode));
		Out.emplace("shop.team", ModelOf(&Studio::FDeclaredModel::bGivesRights));
		return Out;
	}
	inline std::map<std::string, FDeclaredField> FieldsOfOrder()
	{
		std::map<std::string, FDeclaredField> Out;
		Out.emplace("number", Kept({.Type = ST_F_CHAR, .Label = "Number"}));
		Out.emplace("note", Kept({.Type = ST_F_TEXT, .Label = "Note"}));
		Out.emplace("pieces", Kept({.Type = ST_F_INT, .Label = "Pieces"}));
		Out.emplace("weight", Kept({.Type = ST_F_FLOAT, .Label = "Weight"}));
		Out.emplace("total", Kept({.Type = ST_F_MONETARY, .Label = "Total", .CurrencyField = "currency_id"}));
		Out.emplace("paid", Kept({.Type = ST_F_MONETARY, .Label = "Paid", .CurrencyField = "currency_id"}));
		Out.emplace("cost", Kept({.Type = ST_F_MONETARY, .Label = "Cost", .CurrencyField = "home_currency_id"}));
		Out.emplace("urgent", Kept({.Type = ST_F_BOOL, .Label = "Urgent"}));
		Out.emplace("ordered", Kept({.Type = ST_F_DATE, .Label = "Ordered"}));
		Out.emplace("sent", Kept({.Type = ST_F_DATETIME, .Label = "Sent"}));
		Out.emplace("state", Kept({.Type = ST_F_SELECTION, .Label = "State", .Choices = {"draft", "sale"}}));
		Out.emplace("currency_id", Kept({.Type = ST_F_MANY2ONE, .Label = "Currency", .LinkedModel = "res.currency"}));
		Out.emplace("home_currency_id", Kept({.Type = ST_F_MANY2ONE, .Label = "Home currency", .LinkedModel = "res.currency"}));
		Out.emplace("shown_currency_id", NotStored({.Type = ST_F_MANY2ONE, .Label = "Shown currency", .LinkedModel = "res.currency"}));
		Out.emplace("secret_currency_id", Secret({.Type = ST_F_MANY2ONE, .Label = "Secret currency", .LinkedModel = "res.currency"}));
		Out.emplace("customer_id", Kept({.Type = ST_F_MANY2ONE, .Label = "Customer", .LinkedModel = "shop.customer"}));
		Out.emplace("agent_id", Kept({.Type = ST_F_MANY2ONE, .Label = "Agent", .LinkedModel = "shop.customer", .Roles = std::vector<std::string>{"shop.chief"}}));
		Out.emplace("lines", Kept({.Type = ST_F_ONE2MANY, .Label = "Lines", .LinkedModel = "shop.line"}));
		Out.emplace("tags", Kept({.Type = ST_F_MANY2MANY, .Label = "Tags", .LinkedModel = "shop.tag"}));
		Out.emplace("picture", Kept({.Type = ST_F_BINARY, .Label = "Picture"}));
		Out.emplace("letter", Kept({.Type = ST_F_HTML, .Label = "Letter"}));
		Out.emplace("password", Secret({.Type = ST_F_CHAR, .Label = "Password"}));
		Out.emplace("age", NotStored({.Type = ST_F_INT, .Label = "Age"}));
		Out.emplace("margin", Kept({.Type = ST_F_FLOAT, .Label = "Margin", .Roles = std::vector<std::string>{"shop.chief", "shop.boss"}}));
		Out.emplace("each", Kept({.Type = ST_F_MONETARY, .Label = "Each", .CurrencyField = "currency_id", .Reads = std::vector<std::string>{"total", "pieces"}})); // made in Studio
		Out.emplace("bonus", Kept({.Type = ST_F_FLOAT, .Label = "Bonus", .Roles = std::vector<std::string>{"shop.boss", "shop.chief"}}));
		return Out;
	}
	inline std::map<std::string, std::map<std::string, FDeclaredField>> AllFields()
	{
		std::map<std::string, FDeclaredField> Customer;
		Customer.emplace("name", Kept({.Type = ST_F_CHAR, .Label = "Name"}));
		Customer.emplace("discount", Kept({.Type = ST_F_FLOAT, .Label = "Discount"}));
		Customer.emplace("credit", Kept({.Type = ST_F_MONETARY, .Label = "Credit", .CurrencyField = "currency_id"}));
		Customer.emplace("since", Kept({.Type = ST_F_DATE, .Label = "Since"}));
		Customer.emplace("rate", Kept({.Type = ST_F_FLOAT, .Label = "Rate", .Reads = std::vector<std::string>{"discount"}})); // made in Studio
		Customer.emplace("parent_id", Kept({.Type = ST_F_MANY2ONE, .Label = "Parent", .LinkedModel = "shop.customer"}));
		std::map<std::string, std::map<std::string, FDeclaredField>> Out;
		Out.emplace("shop.order", FieldsOfOrder());
		Out.emplace("shop.customer", std::move(Customer));
		return Out;
	}

	// An order, the customer it links to, and models that take no fields. A test adds or changes what it needs.
	struct FPretendModels
	{
		std::map<std::string, Studio::FDeclaredModel> Models = AllModels();
		std::map<std::string, std::map<std::string, FDeclaredField>> Fields = AllFields();

		// The questions, answered from these lists, which have to live as long.
		[[nodiscard]] Studio::FDeclarations Declared() const
		{
			Studio::FDeclarations Out;
			Out.Model = [this](const std::string& Model)
			{
				const auto Found = Models.find(Model);
				return Found == Models.end() ? std::nullopt : std::optional(Found->second);
			};
			Out.Field = [this](const std::string& Model, const std::string& Name) -> std::optional<FDeclaredField>
			{
				const auto Of = Fields.find(Model);
				if (Of == Fields.end() || !Of->second.contains(Name))
				{
					return std::nullopt;
				}
				return Of->second.at(Name);
			};
			Out.HasRole = [](const std::string& Role)
			{ return Role == "shop.chief" || Role == "shop.boss" || Role == "shop.seller" || Role.starts_with("shop.many"); };
			return Out;
		}
	};

	// The definition of a field of one of the kinds, with what that kind has to say.
	inline FDocument FieldOf(const std::string& Kind)
	{
		FDocument Out{{"name", "x_made"}, {"label", "Made"}, {"kind", Kind}};
		if (Kind == "money")
		{
			Out["currency_field"] = "currency_id";
		}
		if (Kind == "choice")
		{
			Out["choices"] = FDocument::array({{{"key", "draft"}, {"label", "Draft"}}, {{"key", "sale"}, {"label", "Sold"}}, {{"key", "big"}, {"label", "Large"}}});
		}
		if (Kind == "link" || Kind == "several")
		{
			Out["linked_model"] = "shop.customer";
		}
		return Out;
	}
	inline FDocument WorkedOutBy(const std::string& Kind, const FDocument& Formula)
	{
		FDocument Out = FieldOf(Kind);
		Out["formula"] = Formula;
		return Out;
	}

	using FNamedValues = std::map<std::string, Strata::FValue>; // by the way to the field: "customer_id.discount"

	// What the formula gives for a record with these values; a field that is not named is empty.
	inline Studio::FWorkedOut ResultOf(const Studio::FFormula& Formula, const FNamedValues& Named, int CurrencyDigits = 2)
	{
		std::vector<Strata::FValue> Values;
		for (const Studio::FFormulaField& Field : Formula.Fields)
		{
			const auto Found = Named.find(Field.Path);
			Values.push_back(Found == Named.end() ? Strata::FValue() : Found->second);
		}
		return Studio::FFormulaRun(Formula, Values).WorkOut(CurrencyDigits);
	}

	// `Long` holds what the last of them names. Three records: one with nothing in it, an ordinary one, and one at the ends of what a field can hold.
	inline std::vector<FNamedValues> SomeRecords(std::string_view Long)
	{
		FNamedValues Ordinary{{"number", "S00012"}, {"note", "Handle with care"}, {"pieces", 3}, {"weight", 0.1}, {"total", 420.0}, {"paid", 120.5}, {"cost", 99.99}, {"urgent", true}, {"ordered", Strata::FDateValue::Of(2026, 12, 31)}, {"sent", Strata::FDatetimeValue::Of(2027, 1, 2, 23, 59)}, {"state", "sale"}, {"customer_id", Strata::FValue::Ref(7)}, {"margin", 0.25}, {"each", 140.0}, {"bonus", 5.0}, {"customer_id.name", "Ada"}, {"customer_id.discount", 7.5}, {"customer_id.since", Strata::FDateValue::Of(2020, 2, 29)}};
		FNamedValues Extreme{{"number", Long}, {"note", Long}, {"pieces", INT64_MIN}, {"weight", 1e-300}, {"total", -999999999999999.0}, {"paid", 1e300}, {"cost", HUGE_VAL}, {"urgent", false}, {"ordered", Strata::FDateValue::Of(9999, 12, 31)}, {"sent", Strata::FDatetimeValue::Of(1, 1, 1)}, {"state", "gone"}, {"customer_id", Strata::FValue::Ref(INT64_MAX)}, {"margin", -0.0}, {"customer_id.discount", 999999999999999999.0}};
		return {{}, std::move(Ordinary), std::move(Extreme)};
	}

	// What is wrong with a result, empty where it is one the field can hold.
	inline std::string FaultOf(const Studio::FWorkedOut& Result, Studio::EFieldKind Kind)
	{
		using Studio::EFieldKind;
		if (std::holds_alternative<std::monostate>(Result))
		{
			return {};
		}
		bool bFits = false;
		if (const auto* Number = std::get_if<double>(&Result))
		{
			bFits = (Kind == EFieldKind::Decimal || Kind == EFieldKind::Money) && std::abs(*Number) <= 1e18;
		}
		else if (const auto* Text = std::get_if<std::string>(&Result))
		{
			bFits = (Kind == EFieldKind::ShortText || Kind == EFieldKind::Choice) && Studio::FirstCharacters(*Text, Studio::LongestText).size() == Text->size();
		}
		else if (const auto* Day = std::get_if<Strata::FDateValue>(&Result))
		{
			bFits = Kind == EFieldKind::Day && Studio::IsKeptDay(*Day);
		}
		else
		{
			bFits = Kind == (std::holds_alternative<bool>(Result) ? EFieldKind::YesNo : EFieldKind::Whole);
		}
		return bFits ? std::string() : "a formula gave what its field cannot hold";
	}

	// For a fuzz target: reads `Input` as an editor's definition of a field, or as a formula alone, which is then tried for every
	// kind, and works it out for some records. What is refused leaves as Strata::FError; what is given back is a fault, empty for none.
	inline std::string TryAnything(std::string_view Input)
	{
		const FPretendModels Models;
		const Studio::FDeclarations Declared = Models.Declared();
		const FDocument Sent = Studio::Received(Input);
		std::vector<FDocument> Definitions;
		if (Sent.is_object() && Sent.contains("kind"))
		{
			Definitions.push_back(Sent);
		}
		else
		{
			for (const Studio::FFieldKind& Kind : Studio::FieldKinds)
			{
				Definitions.push_back(WorkedOutBy(std::string(Kind.Word), Sent));
			}
		}
		const std::string Long(100000, 'a');
		std::string Fault;
		size_t Refused = 0;
		for (const FDocument& Definition : Definitions)
		{
			try
			{
				const Studio::FFieldDefinition Made = Studio::FFieldCheck(Definition, Declared).Check("shop.order");
				for (const FNamedValues& Record : Made.Formula ? SomeRecords(Long) : std::vector<FNamedValues>())
				{
					Fault += FaultOf(ResultOf(*Made.Formula, Record), Made.Kind.Kind);
				}
			}
			catch (const Strata::FError&)
			{
				++Refused;
				if (Refused == Definitions.size())
				{
					throw;
				}
			}
		}
		return Fault;
	}
} // namespace StudioFields
