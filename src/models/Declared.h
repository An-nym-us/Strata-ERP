// Models and fields that are declared in records of a database (what people make in Studio), not in an app's code: they join
// the classes of the installed apps, and one that does not fit is left out alone, with the reason.
#pragma once

#include "models/Definitions.h"
#include "models/Registry.h"

#include <cstddef>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{
	// What one app declares out of its records: its name, and models and additions to models as a definition of an app holds them.
	struct FDeclared
	{
		std::string App;
		std::shared_ptr<const FAppDef> Parts;
		// The app is about to go: nothing of this joins the classes, and nobody else gets the names yet, under which its
		// records are still in the database.
		bool bNamesOnly = false;
		// Fields that cannot be now for what the database holds in their places, by model and name, each with the reason.
		std::map<std::pair<std::string, std::string>, std::string> Unfit{};
		// The models, and the fields by model and name, that the database keeps values of for this app: of two parts that say
		// one name such a one has it, whichever is said first. A model stands there with no field.
		std::set<std::pair<std::string, std::string>> Noted{};
	};
	// A declared part that is no part of the classes, and why. Without a field it is the whole model; without a model, all the app
	// declared. In place of a field: a method, a check, an option, or a model with a dot in its name, from which this one would take.
	struct FLeftOut
	{
		std::string App, Model, Field, Why;
		bool operator==(const FLeftOut&) const = default;
	};

	// The most letters of a declared name, "x_" among them: a column, a table and what PostgreSQL calls after them stay within its
	// 63. A model's has fewer, for what the names of its messages and of its files' links add to it.
	inline constexpr size_t MostLettersOfDeclared = 40, MostLettersOfDeclaredModel = 36;
	// The most fields all apps together may declare for one model (a table of PostgreSQL has 1600 columns in its whole life) and
	// in all, and the most models.
	inline constexpr size_t MostDeclaredFields = 200, MostDeclaredInAll = 2000, MostDeclaredModels = 200;
	// The most choices of one declared field.
	inline constexpr size_t MostDeclaredChoices = 100;
	// The most declared fields that show or add up others, all apps together: one may read the next, and each is a step deeper.
	inline constexpr size_t MostDeclaredFollowing = 200;

	// What the apps of a database declared when they were last asked, and what became of it.
	struct FGiven
	{
		std::vector<FDeclared> Sets{};
		std::set<std::string> Unread{}; // apps that could not say what they declare: nothing is concluded from what is missing
		std::vector<FLeftOut> LeftOut{};
		std::map<std::string, std::string> WhyUnread{}; // by app, for people: what it said as it was asked just now

		// Asks for no memory, which moving a set does with one of our compilers.
		void Swap(FGiven& Other) noexcept
		{
			Sets.swap(Other.Sets);
			Unread.swap(Other.Unread);
			WhyUnread.swap(Other.WhyUnread);
			LeftOut.swap(Other.LeftOut);
		}
	};

	// The classes of the apps of `Plain`, set up, with all that fits of what was declared, and what does not.
	struct FFitted
	{
		std::shared_ptr<FRegistry> Classes;
		std::vector<FLeftOut> LeftOut;
	};
	// `Plain`: those apps' classes without anything declared, set up. What a declared part may never do, whoever made its
	// record: take a name that is there, change a part an app ships, name code its app does not bring along, open what is hidden (Declared.cpp).
	FFitted FitDeclared(const FRegistry& Plain, const std::vector<FDeclared>& Given);
	// Whether `Model` has the fields of `Other`: it is the same, takes from it or delegates to it, however far away. By name, as
	// either may have no class now.
	bool HasFieldsOf(const FRegistry& Registry, const std::string& Model, const std::string& Other);
	// Whether two sets, of one app each, declare the same, down to the order it is said in.
	bool DeclareTheSame(const FDeclared& One, const FDeclared& Other);
} // namespace Strata::Core
