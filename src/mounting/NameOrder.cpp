// What only the names of apps decide: where two apps change one thing and neither says that it comes after the other.
#include "mounting/AppOrder.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "mounting/Apps.h"
#include "mounting/Runtime.h"
#include "records/Environment.h"

#include <Strata/Base.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Host
{
	using namespace Strata::Core;

	namespace
	{

		// Goes through the installed apps and notes every such pair, with what it is about.
		class FNameOrder
		{
		public:
			explicit FNameOrder(const FRegistry& Installed);
			FNameOrder(const FNameOrder&) = delete;
			FNameOrder& operator=(const FNameOrder&) = delete;
			FNameOrder(FNameOrder&&) = delete;
			FNameOrder& operator=(FNameOrder&&) = delete;
			~FNameOrder() = default;

			void LookAtModels();
			void LookAtEventsAndRecords();
			void LookAtViews(const Strata::FEnv& AppEnv);
			[[nodiscard]] std::vector<std::string> Found() const
			{
				return {Out.begin(), Out.end()};
			}

		private:
			// Every two apps of `Apps` (in the order they take effect) that neither depends on nor names the other.
			void Look(const std::string& Where, const std::vector<std::string>& Apps, const char* Why = "of their names");
			std::vector<std::string> InOrder(std::vector<std::string> Apps);

			const FRegistry& ModelRegistry;
			std::map<std::string, size_t> Place{}; // where each app comes in the order they are set up in
			// What comes before each app for a reason: what it depends on and what it names in "after", followed through.
			std::map<std::string, std::set<std::string>> Before{};
			std::set<std::string> Out{};
		};

		FNameOrder::FNameOrder(const FRegistry& Installed)
			: ModelRegistry(Installed)
		{
			std::set<std::string> Names;
			for (const FAppDef* App : ModelRegistry.AllApps())
			{
				const std::string& Name = RequirePointed(App).Name;
				Place.emplace(Name, Place.size());
				Names.insert(Name);
			}
			for (const FAppDef* App : ModelRegistry.AllApps())
			{
				const FAppDef& Asked = RequirePointed(App);
				std::set<std::string>& Mine = Before[Asked.Name];
				for (const std::string& Other : AppsToSetUpBefore(Asked, Names))
				{
					Mine.insert(Other);
					Mine.insert(Before[Other].begin(), Before[Other].end());
				}
			}
		}

		void FNameOrder::Look(const std::string& Where, const std::vector<std::string>& Apps, const char* Why)
		{
			for (size_t First = 0; First < Apps.size(); ++First)
			{
				for (size_t Second = First + 1; Second < Apps.size(); ++Second)
				{
					const std::string& One = Apps.at(First);
					const std::string& Two = Apps.at(Second);
					if (One != Two && One != "base" && (!Before[Two].contains(One)) && (!Before[One].contains(Two)))
					{
						Out.insert(std::format("{}: '{}' comes before '{}' only because {}", Where, One, Two, Why));
					}
				}
			}
		}

		std::vector<std::string> FNameOrder::InOrder(std::vector<std::string> Apps)
		{
			std::ranges::stable_sort(Apps, [&](const std::string& Left, const std::string& Right)
			{ return Place[Left] < Place[Right]; });
			return Apps;
		}

		void FNameOrder::LookAtModels()
		{
			for (const auto& Model : ModelRegistry.AllModels())
			{
				for (uint32_t Method = 0; Method < Model->Chains.Num(); ++Method)
				{
					if (Model->Chains.AppsOf(Method).size() > 1)
					{
						Look(Model->NameText + ", method " + NameToText(MethodName(Method)), InOrder(Model->Chains.AppsOf(Method)));
					}
				}
				for (const Core::FField& Field : Model->Fields)
				{
					if (!Field.bInherited && Field.Apps.size() > 1)
					{
						Look(Model->NameText + ", field " + NameToText(Field.Name), InOrder(Field.Apps));
					}
				}
			}
		}

		void FNameOrder::LookAtEventsAndRecords()
		{
			// Subscribers to one event are called in the order of their apps.
			std::map<std::string, std::vector<std::string>> Events;
			std::map<std::string, std::vector<std::string>> Writers;
			for (const FAppDef* App : ModelRegistry.AllApps())
			{
				const FAppDef& Asked = RequirePointed(App);
				for (const FSubDef& Sub : Asked.Subs)
				{
					Events[NameToText(Sub.Event)].push_back(Asked.Name);
				}
				for (const std::string& Id : DataIds(Asked))
				{
					Writers[Id].push_back(Asked.Name);
				}
			}
			for (const auto& [Event, Apps] : Events)
			{
				Look("event " + Event, Apps);
			}
			// A record two apps' data files give keeps the values of the one loaded last.
			for (const auto& [Id, Apps] : Writers)
			{
				Look("record " + Id, Apps, "of their names, or which was installed or upgraded last");
			}
		}

		// Changes to one view at the same priority are applied in the order their records were made.
		void FNameOrder::LookAtViews(const Strata::FEnv& AppEnv)
		{
			std::map<st_id, std::string> Owner;
			std::map<st_id, std::string> Named; // a view: the app its record is from; its external id
			const FRecordset Ids = Base::Search(AppEnv["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = "ir.ui.view"}});
			for (uint32_t Index = 0; Index < Ids.Num(); ++Index)
			{
				const FRecordset Row = Ids[Index];
				const st_id View = Row.Get("res_id").AsInt();
				Owner[View] = std::string(Row.Get("module").AsStr());
				Named[View] = Owner[View] + "." + std::string(Row.Get("name").AsStr());
			}
			const FRecordset Changes = Base::Search(AppEnv["ir.ui.view"], FDomain{{.Field = "inherit_id", .OperatorCode = ST_NE, .Value = FValue()}}.OrderBy("priority, id"));
			std::map<std::pair<int64_t, int64_t>, std::vector<std::string>> Changers; // (view changed, priority): the apps, in order
			for (uint32_t Index = 0; Index < Changes.Num(); ++Index)
			{
				const auto From = Owner.find(Changes[Index].Id());
				if (From != Owner.end()) // a view made in code, with no external id, is no app's
				{
					Changers[{Changes[Index].Get("inherit_id").AsInt(), Changes[Index].Get("priority").AsInt()}].push_back(From->second);
				}
			}
			for (const auto& [Key, Apps] : Changers)
			{
				const auto Name = Named.find(static_cast<st_id>(Key.first));
				Look("view " + (Name == Named.end() ? std::to_string(Key.first) : Name->second), Apps, "their changes were made in that order (by their names, or which was installed first)");
			}
		}

	} // namespace

	std::vector<std::string> NameDecided()
	{
		FRuntime& Runtime = TheRuntime();
		std::unique_lock<std::shared_mutex> const Lock(Runtime.Mutex);
		FDatabase& Database = Runtime.OwningDatabase();
		FNameOrder Order(*Database.ModelRegistry);
		Order.LookAtModels();
		Order.LookAtEventsAndRecords();
		Core::FEnv Env(&Database);
		Order.LookAtViews(Strata::FEnv(&Env.Abi));
		return Order.Found();
	}

} // namespace Strata::Host
