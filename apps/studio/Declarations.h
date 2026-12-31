// What Studio has to know of models and fields before it takes a new one: questions the caller fills, so that nothing here
// depends on how the engine is asked. (Studio needs: ROADMAP 671, `Env.DeclaredField` and `Env.DeclaredModel`.)
#pragma once

#include <Strata/Sdk.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Studio
{
	// Both begin with the strict answer, so that what the caller forgets to say is a no: nothing reads such a field, and no field
	// is made on such a model.
	struct FDeclaredField
	{
		uint32_t Type = ST_F_KEEP; // what it holds: ST_F_CHAR and so on
		std::string Label{};
		std::string LinkedModel{};                       // of a link, and of a list of records
		std::string CurrencyField{};                     // of an amount: the field of its record that says which money it is
		std::vector<std::string> Choices{};              // the keys of a choice
		std::optional<std::vector<std::string>> Roles{}; // who sees it, one of them being enough; an empty list: whoever sees the record
		std::optional<std::vector<std::string>> Reads{}; // what the formula reads, as it names it: of a field Studio works out, and said of no other
		bool bStored = false;                            // kept in the database, not worked out each time it is looked at
		bool bSecret = true;
	};

	struct FDeclaredModel
	{
		bool bAbstract = true;
		bool bPassing = true;     // its records are thrown away after a while (a window's, the settings')
		bool bByCode = true;      // only code writes them
		bool bGivesRights = true; // who may do what is worked out from its records
	};

	struct FDeclarations
	{
		// The model, the field: none where it is not there, and none where the person may not know that it is. What is refused for the
		// one is refused for the other in the same words. The names are as somebody sent them: any text at all.
		std::function<std::optional<FDeclaredModel>(const std::string& Model)> Model{};
		std::function<std::optional<FDeclaredField>(const std::string& Model, const std::string& Name)> Field{};
		// Whether a role of this external id is there: "sale.group_sale_manager".
		std::function<bool(const std::string& Role)> HasRole{};
	};
} // namespace Studio
