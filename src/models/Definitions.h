// What apps declare, as the host keeps it: models, fields, methods, rules, services and what an app ships.
#pragma once

#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Strata::Core
{

	// ---- definitions (what apps declare; shared by every database) ----------------

	struct FAppDef;

	struct FFieldDef
	{
		st_name Name = 0;
		uint32_t Type = ST_F_KEEP;
		std::vector<std::pair<st_name, FVal>> Attributes{};
		std::string WhyOut{}; // of one declared in records: why its app leaves it out for now; "": it does not
	};

	struct FMethodImpl
	{
		uint32_t Method = 0;
		void* FunctionPointer = nullptr;
		st_thunk Thunk = nullptr;
		bool bFirst = false; // the framework's own part before every app's version, which nobody is told of as a version
	};

	// Search operators as Odoo writes them, each name once; the spellings after the first of an operator are also read.
	inline constexpr auto OpNames = std::to_array<std::pair<const char*, st_op>>({{"=", ST_EQ}, {"!=", ST_NE}, {"<", ST_LT}, {"<=", ST_LE}, {">", ST_GT}, {">=", ST_GE}, {"like", ST_LIKE}, {"ilike", ST_ILIKE}, {"in", ST_IN}, {"not in", ST_NOT_IN}, {"not like", ST_NOT_LIKE}, {"not ilike", ST_NOT_ILIKE}, {"=like", ST_EQ_LIKE}, {"=ilike", ST_EQ_ILIKE}, {"child_of", ST_CHILD_OF}, {"parent_of", ST_PARENT_OF}, {"any", ST_ANY}, {"not any", ST_NOT_ANY}, {"<>", ST_NE}, {"==", ST_EQ}});
	// The operator with this name or spelling; none when there is none.
	std::optional<st_op> OperatorNamed(std::string_view Text) noexcept;
	// What the refusal of any other name says to do.
	inline constexpr const char* OperatorsToUse = "use =, !=, <, <=, >, >=, like, not like, ilike, not ilike, =like, =ilike, in, not in, child_of, parent_of, any or not any";

	// Where each condition of a domain ends: for the one that starts at an index, the index after its last term. An "and" and
	// an "or" apply to the next two conditions, "not", "any" and "not any" to the next one. Past `Count`: it is incomplete.
	template <class FOperatorAt>
	std::vector<uint32_t> ConditionEnds(uint32_t Count, FOperatorAt OperatorAt)
	{
		std::vector<uint32_t> Ends(static_cast<size_t>(Count) + 2, Count + 1); // nothing starts at the end or past it
		for (uint32_t Index = Count; Index-- > 0;)
		{
			const uint32_t OperatorCode = OperatorAt(Index);
			const uint32_t After = Index + 1;
			if (OperatorCode == ST_AND || OperatorCode == ST_OR)
			{
				Ends.at(Index) = Ends.at(std::min(Ends.at(After), Count + 1));
			}
			else if (OperatorCode == ST_NOT || OperatorCode == ST_ANY || OperatorCode == ST_NOT_ANY)
			{
				Ends.at(Index) = Ends.at(After);
			}
			else
			{
				Ends.at(Index) = After;
			}
		}
		return Ends;
	}

	// A rule as an app declares it.
	struct FConstraintDef
	{
		uint32_t Kind = 0;
		st_name Name = 0; // the rule's name, or the method's
		std::vector<st_name> Fields{};
		struct FCondition
		{
			st_name Field;
			uint32_t OperatorCode;
			FVal Value;
			std::vector<st_id> Ids;
		};
		std::vector<FCondition> Check{};
		std::string Message{};
	};
	// Search conditions as an app gave them, kept by the host (their texts and id lists are copied).
	std::vector<FConstraintDef::FCondition> KeepConditions(const st_domain* Domain);
	// The same conditions as search terms again; they point into `Conditions`, which must outlive them.
	std::vector<st_term> TermsOf(const std::vector<FConstraintDef::FCondition>& Conditions);

	// A record rule as an app declares it (def_rule): the ir.rule "<app>.<Key>".
	struct FRecordRuleDef
	{
		st_name Key = 0;
		std::string TextKey{};  // "Namespace,Key": what its sentence is translated under
		std::string Sentence{}; // what administrators read; the ir.rule's name
		std::vector<FConstraintDef::FCondition> Domain{};
		uint32_t Perms = ST_PERM_ALL;
		uint32_t Flags = 0; // st_rule_flags
	};
	// Conditions written as Odoo writes a domain, for ir.rule's domain_force: shown and compared, never
	// read back. A stand-in for the user is written as Odoo's rule context has it (user.id, company_ids).
	std::string DomainText(const std::vector<FConstraintDef::FCondition>& Conditions);
	// A record rule an app's code switches on for a role (def_rule_on).
	struct FRuleSwitchDef
	{
		std::string Rule;  // as given: a key of the declaring app's, or "<app>.<key>"
		std::string Role;  // the role's external id
		uint32_t Mode = 0; // st_rule_mode
	};

	struct FModelDef
	{
		FModelDef() = default;
		FModelDef(const FModelDef&) = default;
		FModelDef& operator=(const FModelDef&) = default;
		FModelDef(FModelDef&&) noexcept(false) = default; // a std::deque takes memory for the one it leaves behind, on Windows
		FModelDef& operator=(FModelDef&&) noexcept(false) = default;
		~FModelDef() = default;

		FAppDef* App = nullptr;
		st_name Name = 0;
		bool bExtends = false;
		bool bFromRecords = false; // read from records of the database, not from the app's code
		std::vector<st_name> Inherit{};
		std::vector<std::pair<st_name, st_name>> Delegates{}; // parent model -> link field
		std::vector<std::pair<st_name, FVal>> Attributes{};
		std::deque<FFieldDef> Fields{};
		std::vector<FMethodImpl> Methods{};
		std::vector<FConstraintDef> Constraints{};
		std::vector<FRecordRuleDef> RecordRules{};
		std::vector<FRuleSwitchDef> RuleSwitches{};
		std::string WhyOut{}; // as a field's, of the whole model

		[[nodiscard]] const FVal* Attr(st_name Key) const noexcept;
		FFieldDef& Field(st_name Wanted);
	};

	struct FServiceDef
	{
		st_name Name;
		uint32_t Scope;
		st_service_new Make;
		st_service_free Free;
	};
	struct FHookDef
	{
		uint32_t Kind;
		st_hook_fn FunctionPointer;
	};
	// The largest form a public route may take. It is read from strangers: whole, and into memory.
	inline constexpr uint64_t LargestForm = uint64_t{10} * 1024 * 1024;
	// An HTTP route an app answers itself: a path prefix and who may call it.
	struct FRouteDef
	{
		std::string Prefix;
		uint32_t Access = 0; // st_route_access
		st_route_fn FunctionPointer = nullptr;
		// What only a public one may say (def_public_route).
		uint32_t Flags = 0;                           // st_public_route_flag
		uint64_t MostFormBytes = 0;                   // 0: it takes no forms
		uint32_t MostRequests = 0, WithinSeconds = 0; // of one sender; 0: no limit
		// What only one for signed-in users may be (def_class_route): FunctionPointer runs before the classes change, and After,
		// where there is one, with the new ones.
		bool bChangesClasses = false;
		st_route_fn After = nullptr;
	};
	struct FSubDef
	{
		st_name Event;
		st_event_fn FunctionPointer;
		void* User;
	};

	struct FAppDef
	{
		FAppDef() = default;
		FAppDef(const FAppDef&) = default;
		FAppDef& operator=(const FAppDef&) = default;
		FAppDef(FAppDef&&) noexcept(false) = default; // as FModelDef
		FAppDef& operator=(FAppDef&&) noexcept(false) = default;
		~FAppDef() = default;

		std::string Name{}, Version{}, Summary{}, Path{}, Error{};
		std::string WithoutMemory = "out of memory"; // what Error becomes when there is none left to say why
		std::vector<std::string> Depends{};          // the names of the apps in Needs
		// One app this one depends on: the oldest version it accepts ("": any; "1.2" takes 1.2 or
		// newer, below 2.0), and the version and interface of it that the build saw ("": not known).
		struct FNeed
		{
			std::string App{}, Min{}, Built{}, Interface{};
		};
		std::vector<FNeed> Needs{};
		std::vector<std::string> After{};  // apps it is set up after when they are installed too; no need for them
		std::set<uint32_t> UnknownCalls{}; // the numbers of the methods it calls that no app had declared yet when it was mounted
		std::string Interface{};           // a fingerprint of this app's headers, given by its build; "" if not known
		std::deque<FModelDef> Models{};
		std::vector<FServiceDef> Services{};
		std::vector<FHookDef> Hooks{};
		// What it declares out of the records of the database, each time its classes are made: with the classes that have nothing
		// declared in them, it gives models and fields as it gives its own.
		std::vector<st_declare_fn> FromRecords{};
		std::vector<FRouteDef> Routes{};
		std::vector<FSubDef> Subs{};
		// What it ships besides code; the bytes live in the app's library.
		struct FFile
		{
			std::string Name; // "data/sequences.xml"; for texts, the language
			std::string_view Bytes;
		};
		std::vector<FFile> Data{}, Texts{}, Pictures{}; // Pictures: what lies in static/, for menus and for file="..." in a data file
		struct FMigration
		{
			std::string Version;
			st_hook_fn FunctionPointer;
		};
		std::vector<FMigration> Migrations{};
	};
	// The definition of one of an app's own models, for the host to add methods to; throws when the app has none.
	st_modeldef* ModelDefOf(FAppDef& App, std::string_view Model);
	// Whether an external id's module, or an app's name, is one no app can have ("__export__",
	// "__import__"): the only external ids made outside the system, as an app's ids say which records it owns.
	constexpr bool IsOutsideApps(std::string_view Module) noexcept
	{
		return Module.starts_with("__");
	}
} // namespace Strata::Core
