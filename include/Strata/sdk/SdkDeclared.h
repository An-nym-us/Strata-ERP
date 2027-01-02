// How models and fields are declared, for code that works with models it does not know: what an app offers to choose from, and
// what it refuses. FEnv::DeclaredField and FEnv::DeclaredModel give them, to whoever the environment works for. And what an
// app declared out of records and is left out for now (FApp::DeclareFromRecords, FEnv::LeftOutOf).
#pragma once

#include "SdkChecks.h"
#include "SdkText.h"
#include "SdkValue.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace Strata
{

	// A field, as whoever asks may know it. What Sudo() is told of roles, and of hidden and secret fields, is not to be passed on.
	struct FDeclaredField // since 19
	{
		std::string Label{};
		std::string LinkedModel{};                                  // of a link or list; empty for any other
		std::string CurrencyField{};                                // of an amount: the field with its currency, where that is there for them
		std::vector<std::pair<std::string, std::string>> Choices{}; // value and label
		std::vector<std::string> Roles{};                           // the roles it is kept for, told to the system alone
		uint32_t Type = 0;                                          // an st_ftype
		uint32_t Size = 0;                                          // of a text: the most characters; 0: any number
		int Digits = -1;                                            // of a number: its decimals; -1: as many as it has
		bool bRequired = false;
		bool bReadonly = false;
		bool bStored = false;
		bool bComputed = false;
		bool bSecret = false;    // nobody but the system is told of such a field, unless it is a setting
		bool bIndexed = false;   // a search by it alone finds its records by an index
		bool bInherited = false; // it is kept on a record this one delegates to
		bool bForRoles = false;  // it is kept for some roles
	};

	// A model, as whoever asks may know it.
	struct FDeclaredModel // since 19
	{
		std::string Label{};
		uint32_t Allowed = 0;   // what their roles let them do, as EPerm's bits; which records is the rules' to say
		bool bAbstract = false; // it has no records of its own
		bool bPassing = false;  // a wizard: its records go after a while
		bool bByCode = false;   // its records are changed by code alone
		bool bAccess = false;   // it says who may do what
		bool bThrough = false;  // who may reach a record is said by the one it belongs to

		// Whether their roles let them do this, and all of it when several are asked for at once.
		[[nodiscard]] bool May(EPerm Perm) const noexcept
		{
			return (Allowed & static_cast<uint32_t>(Perm)) == static_cast<uint32_t>(Perm);
		}
	};

	// A model or field an app declared out of records that is not in the classes now, because it does not fit or the app itself
	// left it out. What it holds is kept.
	struct FPartLeftOut // since 19
	{
		std::string Model{}; // empty: all the app declares, which could not be read
		std::string Field{}; // empty: the whole model
		std::string Why{};   // for administrators: it may name what others do not see
	};

	namespace Detail
	{
		inline std::string OwnText(const st_str& Text)
		{
			return {Text.ptr, NumberAs<size_t>(Text.len)};
		}

		// What the host said of a field, in memory of the app's own.
		inline FDeclaredField FieldFrom(const st_declared_field& Said)
		{
			const auto Is = [&](st_declared_flag Flag) noexcept
			{ return HasFlag(Said.flags, Flag); };
			FDeclaredField Out;
			Out.Label = OwnText(Said.label);
			Out.LinkedModel = Said.linked_model != 0 ? NameStr(Said.linked_model) : std::string();
			Out.CurrencyField = Said.currency_field != 0 ? NameStr(Said.currency_field) : std::string();
			const size_t Pairs = Said.nchoices;
			const TListView<const st_str> Choices = ListOf(Said.choices, Pairs * 2);
			for (size_t At = 0; At < Choices.size(); At += 2)
			{
				Out.Choices.emplace_back(OwnText(Choices.at(At)), OwnText(Choices.at(At + 1)));
			}
			for (const st_str& Role : ListOf(Said.roles, Said.nroles))
			{
				Out.Roles.push_back(OwnText(Role));
			}
			Out.Type = Said.type;
			Out.Size = Said.size;
			Out.Digits = Said.digits;
			Out.bRequired = Is(ST_DF_REQUIRED);
			Out.bReadonly = Is(ST_DF_READONLY);
			Out.bStored = Is(ST_DF_STORED);
			Out.bComputed = Is(ST_DF_COMPUTED);
			Out.bSecret = Is(ST_DF_SECRET);
			Out.bIndexed = Is(ST_DF_INDEXED);
			Out.bInherited = Is(ST_DF_INHERITED);
			Out.bForRoles = Is(ST_DF_FOR_ROLES);
			return Out;
		}

		inline FDeclaredModel ModelFrom(const st_declared_model& Said)
		{
			const auto Is = [&](st_declared_model_flag Flag) noexcept
			{ return HasFlag(Said.flags, Flag); };
			FDeclaredModel Out;
			Out.Label = OwnText(Said.label);
			Out.Allowed = Said.may;
			Out.bAbstract = Is(ST_DM_ABSTRACT);
			Out.bPassing = Is(ST_DM_PASSING);
			Out.bByCode = Is(ST_DM_BY_CODE);
			Out.bAccess = Is(ST_DM_ACCESS);
			Out.bThrough = Is(ST_DM_THROUGH);
			return Out;
		}
	} // namespace Detail

} // namespace Strata
