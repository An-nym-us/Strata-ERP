// The check of a database's apps against the libraries that are mounted: every problem at once, before anything is opened.
#include "mounting/AppProblems.h"
#include "mounting/AppOrder.h"
#include "mounting/AppVersions.h"
#include "mounting/Runtime.h"
#include "mounting/StoredApps.h"

#include <algorithm>

namespace Strata::Core
{

	using Host::FAppProblem;

	FAppProblem Problem(FAppProblem::EKind Kind, const std::string& App, std::string Text)
	{
		FAppProblem Out;
		Out.Kind = Kind;
		Out.App = App;
		Out.Text = std::move(Text);
		return Out;
	}

	std::string NotMounted(const FRuntime& Runtime, const std::string& Name)
	{
		const FAppLibraries::FRefusal* const Refused = Runtime.Libraries.RefusalOf(Name);
		return "app '" + Name + "' is not mounted" + (!Refused ? std::string(": no library for it was found") : ": its library was refused: " + Refused->Path + ": " + Refused->Why);
	}

	std::string BuildProblems(const FMountedApps& Apps, const FAppDef& App, const std::map<std::string, std::string>& Choices, std::vector<FAppProblem>& Out)
	{
		std::string Key, Seen;
		for (const FAppDef::FNeed& Need : App.Needs)
		{
			const FAppDef* const NeededApp = Apps.Find(Need.App);
			if (Need.Built.empty() || !NeededApp)
			{
				continue; // nothing recorded, or said by NeedsProblems
			}
			const FAppDef& Other = *NeededApp;
			const std::string Saw = Need.App + " " + Need.Built + (Need.Interface.empty() ? "" : " (headers " + Need.Interface + ")");
			const std::string Now = Need.App + " " + Other.Version + (Other.Interface.empty() ? "" : " (headers " + Other.Interface + ")");
			if (MajorVersion(Need.Built) != MajorVersion(Other.Version))
			{
				Out.push_back(Problem(FAppProblem::Error, App.Name,
				                      "app '" + App.Name + "' was built against " + Saw + ", and " + Now + " is mounted: a new major version breaks what was built against an older one. Rebuild " + App.Name + ", or switch it off"));
			}
			// A newer version of the same major one keeps all it had: nothing has to be built again for it.
			else if (const int Moved = CompareVersions(Need.Built, Other.Version); Moved > 0 || (Moved == 0 && !Need.Interface.empty() && !Other.Interface.empty() && Need.Interface != Other.Interface))
			{
				Key += (Key.empty() ? "" : ", ") + Need.App + " " + Other.Version + ":" + Other.Interface;
				Seen += (Seen.empty() ? "" : "; ") + Saw + ", and " + Now + " is mounted";
			}
		}
		if (Key.empty())
		{
			return Key;
		}
		const auto Choice = Choices.find(App.Name);
		if (Choice != Choices.end() && Choice->second == AnywayChoice(Key))
		{
			Out.push_back(Problem(FAppProblem::Note, App.Name, "app '" + App.Name + "' runs anyway, as the admin chose, though it was built against " + Seen));
		}
		else
		{
			Out.push_back(Problem(FAppProblem::Warning, App.Name,
			                      "app '" + App.Name + "' was built against " + Seen + ". It may misbehave: rebuild it, run it anyway or switch it off (strata apps check)"));
		}
		return Key;
	}

	namespace
	{

		// The apps of one database, from what is stored to which of them run and what stands in the way.
		class FStartCheck
		{
		public:
			FStartCheck(const FRuntime& MountedIn, FStoredApps& Database, std::set<std::string>& SwitchedOff)
				: Runtime(MountedIn), Stored(Database), Off(SwitchedOff), Want(Database.Installed)
			{
				Want.insert("base");
				Off.clear();
			}

			std::vector<FAppProblem> Run()
			{
				SwitchOffChosen();
				InstallAlong();
				SwitchOffWhatNeedsThem();
				CheckNeeds();
				// Every installed app's library must be there, and not older than the database. One that is lost
				// for good can be switched off, and the database opens without it (the owner, 2026-12-11).
				for (const std::string& Name : Want)
				{
					CheckLibrary(Name);
				}
				return std::move(Out);
			}

		private:
			void Say(FAppProblem::EKind Kind, const std::string& App, std::string Text)
			{
				Out.push_back(Problem(Kind, App, std::move(Text)));
			}

			void SwitchOffChosen()
			{
				for (const auto& [App, Choice] : Stored.Choices)
				{
					if (Choice == "off" && Want.count(App) && App != "base")
					{
						Off.insert(App);
						Say(FAppProblem::Note, App,
						    "app '" + App + "' is switched off by the admin: nothing of it runs or shows, its tables and records are kept (strata apps check --on " + App + " brings it back)");
					}
				}
			}

			// What an installed app has come to need since its last version.
			void InstallAlong()
			{
				std::vector<std::string> Look(Want.begin(), Want.end());
				for (size_t At = 0; At < Look.size(); ++At) // grows: what is installed along may need another in turn
				{
					const std::string Name = Look[At];
					const FAppDef* const App = Runtime.Apps.Find(Name);
					if (!App || Off.count(Name))
					{
						continue;
					}
					for (const std::string& NeededApp : App->Depends)
					{
						if (Runtime.Apps.Find(NeededApp) && Want.insert(NeededApp).second)
						{
							Stored.Installed.insert(NeededApp);
							Look.push_back(NeededApp);
							Say(FAppProblem::Note, NeededApp, "app '" + NeededApp + "' is installed along: '" + Name + "' needs it since its last version");
						}
					}
				}
			}

			void SwitchOffWhatNeedsThem()
			{
				for (bool bMore = !Off.empty(); bMore;) // what needs a switched-off app cannot run either
				{
					bMore = false;
					for (const std::string& Name : Want)
					{
						const FAppDef* const App = Runtime.Apps.Find(Name);
						if (Off.count(Name) || !App)
						{
							continue;
						}
						for (const std::string& NeededApp : App->Depends)
						{
							if (Off.count(NeededApp))
							{
								Off.insert(Name);
								Say(FAppProblem::Note, Name, "app '" + Name + "' is switched off too: it needs '" + NeededApp + "', which is switched off");
								bMore = true;
								break;
							}
						}
					}
				}
			}

			void CheckNeeds()
			{
				std::set<std::string> Active;
				for (const std::string& Name : Want)
				{
					if (!Off.count(Name))
					{
						Active.insert(Name);
					}
				}
				for (FAppProblem& Found : NeedsProblems(Runtime, Active))
				{
					Out.push_back(std::move(Found));
				}
			}

			void CheckLibrary(const std::string& Name)
			{
				const FAppDef* const App = Runtime.Apps.Find(Name);
				if (!App)
				{
					if (Off.count(Name)) // one that would run is said above
					{
						Say(FAppProblem::Note, Name, NotMounted(Runtime, Name) + ". It is switched off, so the database opens without it");
					}
					return;
				}
				const auto Was = Stored.Versions.find(Name);
				if (Was != Stored.Versions.end() && !Was->second.empty() && CompareVersions(App->Version, Was->second) < 0)
				{
					Say(FAppProblem::Error, Name,
					    "app '" + Name + "' is at version " + App->Version + " in its library, older than the database, which has it at " + Was->second + ": mount that version or a newer one");
				}
				if (!Off.count(Name))
				{
					BuildProblems(Runtime.Apps, *App, Stored.Choices, Out);
					const FAppLibraries::FWeak* const Weak = Runtime.Libraries.FindWeak(Name);
					if (Weak && Weak->bRuns) // untested (without "Weak->bRuns"): a library that does not run is no mounted app
					{
						Say(FAppProblem::Note, Name, "app '" + Name + "' runs anyway, as the admin chose, though it was built without " + Weak->Missing);
					}
				}
			}

			const FRuntime& Runtime;
			FStoredApps& Stored;
			std::set<std::string>& Off;
			std::set<std::string> Want; // every app to look at: the installed ones, base and what is installed along
			std::vector<FAppProblem> Out;
		};

	} // namespace

	std::vector<FAppProblem> StartProblems(const FRuntime& Runtime, FStoredApps& Stored, std::set<std::string>& Off)
	{
		return FStartCheck(Runtime, Stored, Off).Run();
	}

	void AddClassProblems(const FStoredApps& Stored, const std::set<std::string>& Off, std::vector<FAppProblem>& Problems)
	{
		if (std::any_of(Problems.begin(), Problems.end(), [](const FAppProblem& Found)
		{ return Found.Kind == FAppProblem::Error; }))
		{
			return;
		}
		std::set<std::string> Running{"base"};
		std::set_difference(Stored.Installed.begin(), Stored.Installed.end(), Off.begin(), Off.end(), std::inserter(Running, Running.end()));
		try
		{
			const std::shared_ptr<FRegistry> Classes = MakeRegistry(Running);
			for (const FAppWarning& Found : Classes->AllWarnings())
			{
				Problems.push_back(Problem(FAppProblem::Warning, Found.App, "app '" + Found.App + "' was built for an older Strata and runs as it did; built again for this one it is refused until this is changed: " + Found.Text));
			}
		}
		catch (const FError& Wrong)
		{
			Problems.push_back(Problem(FAppProblem::Error, "", Wrong.what()));
		}
	}

} // namespace Strata::Core
