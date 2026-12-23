// The model classes of one database: every model with its fields, methods and rules, put together from what the installed apps declare.
#pragma once

#include "models/ModelClass.h"

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace Strata::Core
{

	class FInheritance;

	// What an administrator is to know of an installed app that runs all the same.
	struct FAppWarning
	{
		std::string App, Text;
	};

	class FRegistry
	{
	public:
		// One of the settings apps declare: the fields of res.config.settings and res.users.settings.
		struct FSetting
		{
			enum
			{
				Database, // one value
				Company,  // one for each company that set it
				User      // one for each user who set it
			} Level = Company;
			FModelClass* Model = nullptr;
			uint32_t Slot = 0;
			bool bSecret = false; // its value is never sent to a client, only whether there is one
			const FField& Field() const
			{
				return Model->Fields[Slot];
			}
		};

		// ---- how it is made: each app, those it needs before it, then all of it once ----

		// Takes an app's models and what it adds to others'; throws Strata::FError.
		void AddApp(const FAppDef& App);
		// Works out what the models are made of: their inheritance, methods, fields, links, rules and settings.
		void Setup();
		// From now on the apps' services and event subscribers are found here: only in classes that come into use, not in
		// those made to be compared with others.
		void ConnectApps();

		// ---- what it holds ----

		// Every model, each at the place Abi.index says.
		const std::vector<std::unique_ptr<FModelClass>>& AllModels() const
		{
			return Models;
		}
		FModelClass* ModelAt(uint32_t Index) const
		{
			return Models[Index].get();
		}
		// The model of that name; null for none.
		FModelClass* Get(st_name Name) const
		{
			auto FoundEntry = ByName.find(Name);
			return FoundEntry == ByName.end() ? nullptr : FoundEntry->second;
		}
		// The apps it is made of, in the order they are set up.
		const std::vector<const FAppDef*>& AllApps() const
		{
			return Apps;
		}
		// What newer apps would be refused for, and an app built before that goes on with.
		const std::vector<FAppWarning>& AllWarnings() const
		{
			return Warnings;
		}
		// Who is told of an event; null when nobody is.
		const std::vector<FSubDef>* SubscribersOf(st_name Event) const;
		// What makes the service of that name: the first app that declares it does; null when none does.
		const FServiceDef* ServiceOf(st_name Name) const;
		std::set<const FServiceDef*> AllServices() const;
		// When the next registry takes over from this one: the database-wide services of apps that went then (the records
		// part's FServices), and the next one itself. An environment that began under this one may still use them, and those
		// that went later still; they go with the last such environment (270).
		void HandOver(std::shared_ptr<const FRegistry> Next, std::shared_ptr<void> Gone)
		{
			Successor = std::move(Next);
			ServicesGone = std::move(Gone);
		}
		void* KeptServicesGone() const
		{
			return ServicesGone.get();
		}
		const FRegistry* NextRegistry() const
		{
			return Successor.get();
		}
		// The computed fields that are worked out from this value of the context; null for none.
		const FField::FTargets* WorkedOutFromContext(st_name Key) const;
		const std::map<st_name, FSetting>& AllSettings() const
		{
			return Settings;
		}
		// The setting of that name; nullptr for none.
		const FSetting* SettingOf(st_name Key) const
		{
			const auto Found = Settings.find(Key);
			return Found == Settings.end() ? nullptr : &Found->second;
		}
		// The yes-or-no setting that answers for this role; 0 for none.
		st_name SwitchOf(const std::string& Role) const
		{
			const auto Found = Switches.find(Role);
			return Found == Switches.end() ? 0 : Found->second;
		}

	private:
		std::shared_ptr<const FRegistry> Successor;
		std::shared_ptr<void> ServicesGone;
		std::vector<std::unique_ptr<FModelClass>> Models;
		std::unordered_map<st_name, FModelClass*> ByName;
		std::vector<const FAppDef*> Apps;
		std::vector<FAppWarning> Warnings;
		std::deque<FModelDef> Made; // the definitions of MakeOwnTables
		std::unordered_map<st_name, std::vector<FSubDef>> Subs;
		std::unordered_map<st_name, const FServiceDef*> Services;
		std::unordered_map<st_name, FField::FTargets> ContextDependents; // context key -> computed fields worked out from it
		std::map<st_name, FSetting> Settings;
		std::map<std::string, st_name> Switches; // a role name a yes-or-no setting answers for -> the setting

		void Add(const FModelDef& Definition);
		FModelClass* MakeModel(const FModelDef& Definition, const std::string& App);
		std::vector<FNode> BasesOf(const FModelDef& Definition, const FModelClass& Model, const std::string& App) const;
		void MakeOwnTables(FInheritance& Inheritance);
		void SetupSettings();
	};
	// The classes of these apps, set up and not in use yet.
	std::shared_ptr<FRegistry> MakeRegistry(const std::set<std::string>& Apps);
	// The tables and columns the database has for the one set of classes and not for the other.
	FStoredParts PartsOnlyIn(const FRegistry& With, const FRegistry& Without);
} // namespace Strata::Core
