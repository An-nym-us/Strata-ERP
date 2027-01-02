// The model classes of one database: every model with its fields, methods and rules, put together from what the installed apps declare.
#pragma once

#include "models/ModelClass.h"

#include <atomic>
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

	// What an administrator is to know of an installed app, though nothing is wrong and nobody has to do anything about it.
	struct FAppNote
	{
		std::string App, Text;
		bool bGoes = false; // it runs now and will not with a later Strata: somebody has to see to it before then
	};
	// Whether a definition adds to a model that may not be there (a class with _optional): it is then left out.
	bool IsOptional(const FModelDef& Definition);

	class FRegistry
	{
	public:
		// One of the settings apps declare: the fields of res.config.settings and res.users.settings.
		struct FSetting
		{
			enum class ELevel : uint8_t
			{
				Database, // one value
				Company,  // one for each company that set it
				User      // one for each user who set it
			};
			using enum ELevel;
			ELevel Level = Company;
			uint32_t Slot = 0;
			FModelClass* Model = nullptr;
			bool bSecret = false; // its value is never sent to a client, only whether there is one
			[[nodiscard]] const FField& Field() const
			{
				return Model->Fields.at(Slot);
			}
		};

		FRegistry() = default;
		FRegistry(const FRegistry&) = delete;
		FRegistry& operator=(const FRegistry&) = delete;
		FRegistry(FRegistry&&) = delete;
		FRegistry& operator=(FRegistry&&) = delete;
		~FRegistry() = default;

		// ---- how it is made: each app, those it needs before it, then all of it once ----

		// Takes an app's models and what it adds to others'; throws Strata::FError.
		void AddApp(const FAppDef& App);
		// Takes what one of those apps declared in records of the database, once every app is taken: `Parts` lives as long as
		// this does, and is none of AllApps(). FitDeclared (Declared.h) says what may be in it.
		void AddDeclared(std::shared_ptr<const FAppDef> Parts);
		// Works out what the models are made of: their inheritance, methods, fields, links, rules and settings.
		void Setup();
		// From now on the apps' services and event subscribers are found here: only in classes that come into use, not in
		// those made to be compared with others.
		void ConnectApps();

		// ---- what it holds ----

		// Every model, each at the place Abi.index says.
		[[nodiscard]] const std::vector<std::unique_ptr<FModelClass>>& AllModels() const noexcept
		{
			return Models;
		}
		[[nodiscard]] FModelClass* ModelAt(uint32_t Index) const
		{
			return Models.at(Index).get();
		}
		// The model of that name; null for none.
		[[nodiscard]] FModelClass* Get(st_name Name) const
		{
			const auto FoundEntry = ByName.find(Name);
			return FoundEntry == ByName.end() ? nullptr : FoundEntry->second;
		}
		// The table of a model that has to be there, as those of the base app are; throws Strata::FError where it is not.
		const std::string& TableOf(const char* Name) const;
		// Which classes these are: no others of this program have the number, or had it.
		[[nodiscard]] uint64_t SerialNumber() const noexcept
		{
			return Serial;
		}
		// Which of the classes the database was ever worked with these are (IStore::ClassesNumber); 0 for some that are only
		// made to be looked at.
		[[nodiscard]] int64_t NumberInDatabase() const noexcept
		{
			return InDatabase.load();
		}
		void NoteNumberInDatabase(int64_t Number) noexcept
		{
			InDatabase.store(Number);
		}
		// The apps it is made of, in the order they are set up.
		[[nodiscard]] const std::vector<const FAppDef*>& AllApps() const noexcept
		{
			return Apps;
		}
		// What those apps declared in records of the database, app by app.
		[[nodiscard]] const std::vector<std::shared_ptr<const FAppDef>>& AllFromRecords() const noexcept
		{
			return FromRecords;
		}
		// What was left out of an installed app without anything being wrong: the part of it that adds to a model no app defines.
		[[nodiscard]] const std::vector<FAppNote>& AllNotes() const noexcept
		{
			return Notes;
		}
		// Who is told of an event; null when nobody is.
		[[nodiscard]] const std::vector<FSubDef>* SubscribersOf(st_name Event) const;
		// What makes the service of that name: the first app that declares it does; null when none does.
		[[nodiscard]] const FServiceDef* ServiceOf(st_name Name) const;
		[[nodiscard]] std::set<const FServiceDef*> AllServices() const;
		// When the next registry takes over from this one: the database-wide services of apps that went then (the records
		// part's FServices), and the next one itself. An environment that began under this one may still use them, and those
		// that went later still; they go with the last such environment (270).
		void HandOver(std::shared_ptr<const FRegistry> Next, std::shared_ptr<void> Gone) noexcept
		{
			Successor = std::move(Next);
			ServicesGone = std::move(Gone);
		}
		[[nodiscard]] void* KeptServicesGone() const noexcept
		{
			return ServicesGone.get();
		}
		[[nodiscard]] const FRegistry* NextRegistry() const noexcept
		{
			return Successor.get();
		}
		// The computed fields that are worked out from this value of the context; null for none.
		[[nodiscard]] const FField::FTargets* WorkedOutFromContext(st_name Key) const;
		[[nodiscard]] const std::map<st_name, FSetting>& AllSettings() const noexcept
		{
			return Settings;
		}
		// The setting of that name; nullptr for none.
		[[nodiscard]] const FSetting* SettingOf(st_name Key) const
		{
			const auto Found = Settings.find(Key);
			return Found == Settings.end() ? nullptr : &Found->second;
		}
		// The yes-or-no setting that answers for this role; 0 for none.
		[[nodiscard]] st_name SwitchOf(const std::string& Role) const
		{
			const auto Found = Switches.find(Role);
			return Found == Switches.end() ? 0 : Found->second;
		}

	private:
		static uint64_t NextSerialNumber() noexcept;
		uint64_t Serial = NextSerialNumber();
		std::atomic<int64_t> InDatabase{0};
		std::shared_ptr<const FRegistry> Successor{};
		std::shared_ptr<void> ServicesGone{};
		std::vector<std::unique_ptr<FModelClass>> Models{};
		std::unordered_map<st_name, FModelClass*> ByName{};
		std::vector<const FAppDef*> Apps{};
		std::vector<std::shared_ptr<const FAppDef>> FromRecords{};
		std::vector<FAppNote> Notes{};
		std::deque<FModelDef> Made{};            // the definitions of MakeOwnTables
		std::vector<const FModelDef*> Waiting{}; // optional ones, until the model they add to is made, if it ever is
		std::unordered_map<st_name, std::vector<FSubDef>> Subs{};
		std::unordered_map<st_name, const FServiceDef*> Services{};
		std::unordered_map<st_name, FField::FTargets> ContextDependents{}; // context key -> computed fields worked out from it
		std::map<st_name, FSetting> Settings{};
		std::map<std::string, st_name> Switches{}; // a role name a yes-or-no setting answers for -> the setting

		void Add(const FModelDef& Definition);
		void AddWaiting(st_name Model);
		void NoteLeftOut();
		FModelClass* MakeModel(const FModelDef& Definition, const std::string& App);
		[[nodiscard]] std::vector<FNode> BasesOf(const FModelDef& Definition, const FModelClass& Model, const std::string& App) const;
		void MakeOwnTables(FInheritance& Inheritance);
		void SetupSettings();
		void WarnOfDeprecated();
	};
	// The classes of these apps, set up and not in use yet.
	std::shared_ptr<FRegistry> MakeRegistry(const std::set<std::string>& Apps);
} // namespace Strata::Core
