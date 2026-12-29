// Putting apps in the order they are set up in: what each needs is there and fits, and nothing goes round in a circle.
#include "mounting/AppOrder.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "models/Definitions.h"
#include "mounting/AppProblems.h"
#include "mounting/AppVersions.h"
#include "mounting/Runtime.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// Finds circles, through "depends" and the "after" that count. Each is said once, from its first app by name.
		class FCircleSearch
		{
		public:
			FCircleSearch(const FMountedApps& MountedApps, const std::set<std::string>& WantedApps)
				: Apps(MountedApps), Want(WantedApps)
			{
			}
			FCircleSearch(const FCircleSearch&) = delete;
			FCircleSearch& operator=(const FCircleSearch&) = delete;
			FCircleSearch(FCircleSearch&&) = delete;
			FCircleSearch& operator=(FCircleSearch&&) = delete;
			~FCircleSearch() = default;

			std::vector<Host::FAppProblem> Find()
			{
				for (const std::string& Name : Want)
				{
					if (State[Name] == EState::New)
					{
						Walk(Name);
					}
				}
				return std::move(Found);
			}

		private:
			enum class EState : uint8_t
			{
				New,
				Walking,
				Done
			};

			void Walk(const std::string& Name)
			{
				State[Name] = EState::Walking;
				Path.push_back(Name);
				const FAppDef* const App = Apps.Find(Name);
				for (const std::string& Next : App ? AppsToSetUpBefore(*App, Want) : std::vector<std::string>())
				{
					if ((!Want.contains(Next)) || (Apps.Find(Next) == nullptr) || State[Next] == EState::Done)
					{
						continue;
					}
					if (State[Next] == EState::Walking)
					{
						AddCircle(Next);
						continue;
					}
					Walk(Next);
				}
				Path.pop_back();
				State[Name] = EState::Done;
			}

			// The path has come back to this app.
			void AddCircle(const std::string& Name)
			{
				std::string Circle;
				for (auto At = std::ranges::find(Path, Name); At != Path.end(); ++At)
				{
					Circle += *At + " -> ";
				}
				Found.push_back(Problem(Host::FAppProblem::Error, Name, "app '" + Name + "' depends on itself through other apps: " + Circle + Name));
			}

			const FMountedApps& Apps;
			const std::set<std::string>& Want;
			std::map<std::string, EState> State{};
			std::vector<std::string> Path{};
			std::vector<Host::FAppProblem> Found{};
		};

		// What is wrong with one thing an app needs; "" when it is there and fits.
		std::string NeedProblem(const FMountedApps& Apps, const std::set<std::string>& Want, const std::string& Name, const FAppDef::FNeed& Need)
		{
			const FAppDef* const NeededApp = Apps.Find(Need.App);
			if (NeededApp == nullptr)
			{
				return "app '" + Name + "' depends on '" + Need.App + "', which is not mounted";
			}
			if (!Want.contains(Need.App))
			{
				return "app '" + Name + "' needs app '" + Need.App + "'";
			}
			if (!DoesVersionFit(Need.Min, NeededApp->Version))
			{
				return "app '" + Name + "' needs " + Need.App + " " + VersionRangeText(Need.Min) + ", and " + Need.App + " " + NeededApp->Version + " is mounted";
			}
			return "";
		}

	} // namespace

	std::vector<std::string> AppsToSetUpBefore(const FAppDef& App, const std::set<std::string>& Want)
	{
		std::vector<std::string> Out = App.Depends;
		for (const std::string& Other : App.After)
		{
			if (Want.contains(Other))
			{
				Out.push_back(Other);
			}
		}
		return Out;
	}

	std::vector<Host::FAppProblem> NeedsProblems(const FRuntime& Runtime, const std::set<std::string>& Want)
	{
		std::vector<Host::FAppProblem> Out;
		for (const std::string& Name : Want)
		{
			const FAppDef* const App = Runtime.Apps.Find(Name);
			if (App == nullptr)
			{
				Out.push_back(Problem(Host::FAppProblem::Error, Name, NotMounted(Runtime, Name) + ". Put it back, or open the database without the app: strata apps check --off " + Name));
				continue;
			}
			for (const FAppDef::FNeed& Need : App->Needs)
			{
				if (std::string Text = NeedProblem(Runtime.Apps, Want, Name, Need); !Text.empty())
				{
					Out.push_back(Problem(Host::FAppProblem::Error, Name, std::move(Text)));
				}
			}
		}
		for (Host::FAppProblem& Circle : FCircleSearch(Runtime.Apps, Want).Find())
		{
			Out.push_back(std::move(Circle));
		}
		return Out;
	}

	std::vector<const FAppDef*> SetUpOrder(const FRuntime& Runtime, const std::set<std::string>& Want)
	{
		const std::vector<Host::FAppProblem> Problems = NeedsProblems(Runtime, Want);
		if (!Problems.empty())
		{
			std::string Text;
			for (const Host::FAppProblem& Found : Problems)
			{
				Text += (Text.empty() ? "" : "; ") + Found.Text;
			}
			throw FError(Text);
		}
		std::vector<const FAppDef*> Out;
		std::set<std::string> Placed;
		while (Out.size() < Want.size())
		{
			const FAppDef* Next = nullptr;
			for (const std::string& Name : Want) // in the order of their names
			{
				const FAppDef& App = RequirePointed(Runtime.Apps.Find(Name));
				const std::vector<std::string> Before = AppsToSetUpBefore(App, Want);
				const bool bReady = (!Placed.contains(Name)) && (Name == "base" || (!Want.contains("base")) || (Placed.contains("base"))) &&
				                    std::ranges::all_of(Before, [&](const std::string& Other)
				{ return Placed.contains(Other); });
				if (bReady)
				{
					Next = &App;
					break;
				}
			}
			if (Next == nullptr)
			{
				throw FError("the apps cannot be put in order"); // NeedsProblems finds every circle first
			}
			Placed.insert(Next->Name);
			Out.push_back(Next);
		}
		return Out;
	}

	std::set<std::string> WithInheriting(const FMountedApps& Apps, const std::set<std::string>& Names, const std::set<std::string>& Installed)
	{
		std::set<std::string> Out = Names;
		for (size_t Had = 0; Had != Out.size();) // until none joins: one may inherit through an app that joined just now
		{
			Had = Out.size();
			for (const std::string& Name : Installed)
			{
				const std::vector<std::string>& Inherited = Apps.Find(Name)->Depends; // every installed app is mounted
				if ((Out.contains("base")) || std::ranges::any_of(Inherited, [&](const std::string& Other)
				{ return Out.contains(Other); }))
				{
					Out.insert(Name);
				}
			}
		}
		return Out;
	}

} // namespace Strata::Core
