// What a database keeps about its apps: which are installed, at which version, and what its admin chose about them.
#include "mounting/StoredApps.h"
#include "Strata/Sdk.h"
#include "storage/Store.h"

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		constexpr std::string_view ChoicePrefix = "strata.apps."; // ir.config_parameter keys: strata.apps.<app> = "off" or "run anyway: ..."

		// Keeps the admin's choice for one app in ir.config_parameter ("" takes it away).
		void KeepChoice(IStore& Store, const std::string& App, const std::string& Value)
		{
			FStoreTerm Term;
			Term.Column = "key";
			Term.OperatorCode = ST_EQ;
			Term.Value = FVal::OfStr(std::string(ChoicePrefix) + App);
			// access: none, the system keeps an administrator's choice about an app
			const std::vector<st_id> Ids = Store.Search("ir_config_parameter", {Term}, {});
			if (Value.empty())
			{
				Store.Remove("ir_config_parameter", Ids);
			}
			else if (!Ids.empty())
			{
				Store.Update("ir_config_parameter", Ids, FRow{{"value", FVal::OfStr(Value)}});
			}
			else
			{
				Store.Insert("ir_config_parameter", FRow{{"key", FVal::OfStr(std::string(ChoicePrefix) + App)}, {"value", FVal::OfStr(Value)}});
			}
		}

	} // namespace

	std::string FStoredApps::VersionOf(const std::string& App) const
	{
		const auto Version = Versions.find(App);
		return Version == Versions.end() ? std::string() : Version->second;
	}

	FStoredApps ReadStoredApps(IStore& Store)
	{
		const int64_t Number = Store.ClassesNumberNow(); // before the rest: a change in between is then seen the next time
		std::set<std::string> Installed;
		std::map<std::string, std::string> Versions;
		std::map<std::string, std::string> Choices;
		// access: none, the system reads which apps are installed and the choices kept about them, before any user exists
		for (const std::string& Name : Store.LoadApps())
		{
			Installed.insert(Name);
		}
		if (Installed.empty())
		{
			return {.ClassesNumber = Number}; // a new database: its tables are not there yet
		}
		// access: none, the system reads which apps are installed and the choices kept about them, before any user exists
		const std::vector<st_id> Modules = Store.Search("ir_module_module", {}, {});
		for (const std::vector<FVal>& Row : Store.Read("ir_module_module", Modules, {"name", "state", "latest_version"}))
		{
			if (Row.size() == 3 && Row.at(1).Text() == "installed")
			{
				Versions[Row.at(0).Text()] = Row.at(2).IsNull() ? "" : Row.at(2).Text();
				// Its own row says installed, the list does not: its removal saved the list and stopped before its deletion was
				// saved (one transaction with that row). Nothing of it went, and it is installed as it was (problem 272).
				Installed.insert(Row.at(0).Text());
			}
		}
		std::map<std::string, std::string> Builds = Store.LoadAppBuilds(); // access: none, as above; no model reaches it
		// access: none, as above
		const std::vector<st_id> Parameters = Store.Search("ir_config_parameter", {}, {});
		for (const std::vector<FVal>& Row : Store.Read("ir_config_parameter", Parameters, {"key", "value"}))
		{
			if (Row.size() == 2 && Row.at(0).Text().starts_with(ChoicePrefix))
			{
				Choices[Row.at(0).Text().substr(ChoicePrefix.size())] = Row.at(1).Text();
			}
		}
		return {.Installed = std::move(Installed), .Versions = std::move(Versions), .Choices = std::move(Choices), .ClassesNumber = Number, .Builds = std::move(Builds)};
	}

	std::set<std::string> AppsToRun(const FStoredApps& Stored, const std::set<std::string>& Off)
	{
		std::set<std::string> Want{"base"};
		for (const std::string& Name : Stored.Installed)
		{
			if (!Off.contains(Name))
			{
				Want.insert(Name);
			}
		}
		return Want;
	}

	void KeepChoices(IStore& Store, const std::map<std::string, std::string>& Choices)
	{
		Store.Begin(); // untested: without a transaction each would be kept by itself, which only a lost connection shows
		try
		{
			for (const auto& [App, Value] : Choices)
			{
				KeepChoice(Store, App, Value);
			}
			Store.Commit();
		}
		catch (...)
		{
			Store.Rollback(); // untested: only a database that fails halfway comes here
			throw;            // untested: as above
		}
	}

	std::string WeakChoice(const std::string& Missing)
	{
		return "run without: " + Missing;
	}

	std::string AnywayChoice(const std::string& Mismatch)
	{
		return "run anyway: " + Mismatch;
	}

} // namespace Strata::Core
