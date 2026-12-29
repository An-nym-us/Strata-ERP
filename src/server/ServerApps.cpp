// The apps as administrators see and change them (ServerApps.h).
#include "server/ServerApps.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "basics/Texts.h"
#include "basics/WorkMeasure.h"
#include "login/Auth.h"
#include "mounting/AppsTurn.h"
#include "server/Gate.h"
#include "server/ServerInput.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"

#include <algorithm>
#include <chrono>
#include <functional>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Server
{

	namespace
	{

		// Every request waits behind the shut gate meanwhile: longer is for the administrator to decide, by trying again.
		constexpr std::chrono::seconds TurnWaitedFor{5};

		// What an app says it is for, in the language of the request.
		std::string AppSummary(const Host::FAppInfo& App)
		{
			return Host::Translate(std::string(Core::GLang), "app." + App.Name, "summary", App.Summary);
		}

		// What uninstalling an app would delete, for the question that is asked first: its models that have
		// records, with how many, the most first.
		FReply WhatGoes(const std::string& App)
		{
			std::vector<Host::FDeletedRecords> Deleted;
			std::string ErrorText;
			if (!Host::WhatUninstallDeletes(App, Deleted, ErrorText))
			{
				RefuseRequest(422, ErrorText);
			}
			std::ranges::stable_sort(Deleted, std::ranges::greater{}, &Host::FDeletedRecords::Count);
			FJson Out = FJson::object();
			Out["records"] = FJson::array();
			for (const Host::FDeletedRecords& One : Deleted)
			{
				if (One.Count != 0)
				{
					Out["records"].push_back({{"model", One.Model}, {"description", One.Description}, {"count", One.Count}});
				}
			}
			return Reply(Out);
		}

		// Uninstalling deletes all the app keeps, for good: whoever asks for it has to name the app once more.
		void RequireConfirmed(const std::string& App, const std::string& Body)
		{
			const FJson Given = ReadBody(Body);
			if (!Given.contains("confirm") || Given["confirm"] != App)
			{
				RefuseRequest(422, "uninstalling '" + App + R"(' deletes all its records for good: confirm it with its name, {"confirm": ")" + App + "\"}");
			}
		}

		// Does one thing to the apps; what it found goes into `Out`. False when it could not be done, with the reason.
		bool CarryOut(const std::string& Action, const std::string& App, FJson& Out, std::string& ErrorText)
		{
			if (Action == "look" && App.empty())
			{
				if (!Host::LooksForNewApps())
				{
					ErrorText = "this server looks for apps when it starts, and only then (apps_read_once)";
					return false;
				}
				std::vector<std::string> Errors; // each is in the list too, as a refused library
				Out["found"] = Host::LookAgain(Errors);
				return true;
			}
			if (!App.empty() && Action == "install")
			{
				return Host::Install({App}, ErrorText);
			}
			if (!App.empty() && Action == "upgrade")
			{
				return Host::Upgrade({App}, ErrorText);
			}
			if (!App.empty() && Action == "uninstall")
			{
				return Host::Uninstall(App, ErrorText);
			}
			if (!App.empty() && Action == "run_anyway")
			{
				return Host::RunWeak(App, ErrorText);
			}
			RefuseRequest(404, "under /api/apps there are look, <app>/install, <app>/upgrade, <app>/what_goes, <app>/changes, <app>/uninstall and <app>/run_anyway");
		}

	} // namespace

	FJson AppsJson()
	{
		FJson Out = FJson::array();
		const std::vector<Host::FAppInfo> Apps = Host::Apps();
		for (const Host::FAppInfo& Info : Apps)
		{
			FJson NeededBy = FJson::array(); // of those in use: they keep it from being removed
			for (const Host::FAppInfo& Other : Apps)
			{
				if (Other.State != "uninstalled" && std::ranges::find(Other.Depends, Info.Name) != Other.Depends.end())
				{
					NeededBy.push_back(Other.Name);
				}
			}
			Out.push_back({{"name", Info.Name}, {"version", Info.Version}, {"newer", Info.Newer}, {"summary", AppSummary(Info)}, {"icon", Host::Picture(Info.Name, "static/icon.svg")}, {"depends", Info.Depends}, {"needed_by", std::move(NeededBy)}, {"state", Info.State}, {"installed", Info.State == "installed"}});
		}
		for (const Host::FRefused& Each : Host::Refused())
		{
			Out.push_back({{"name", Each.Name}, {"state", "refused"}, {"why", Each.Why}, {"weak", Each.bWeak}, {"installed", false}});
		}
		return Out;
	}

	FReply ChangeApps(const Core::Auth::FWho& Who, const std::string& Method, const std::vector<std::string>& Parts, const std::string& Body)
	{
		const std::string Action = Parts.size() > 4 ? "" : Parts.back();
		const std::string App = Parts.size() == 4 ? Parts.at(2) : "";
		{
			const FInside Inside(Gate());
			const FRequest ClientRequest(Who);
			if (!IsAdministrator())
			{
				RefuseRequest(404, NoSuchPath(Parts.at(1)));
			}
			if (Method != "POST")
			{
				RefuseRequest(405, "use POST to change the apps");
			}
			if (Action == "what_goes" && !App.empty())
			{
				return WhatGoes(App);
			}
			if (Action == "changes" && !App.empty())
			{
				return WhatItChanges(ClientRequest, App);
			}
		}
		if (Action == "uninstall" && !App.empty())
		{
			RequireConfirmed(App, Body);
		}
		FJson Out = FJson::object();
		std::string ErrorText;
		const FAlone Alone(Gate());
		const Core::FTurnPatience Patience(TurnWaitedFor);
		const Core::FWorkMeasure AsLongAsItTakes; // a change of the apps broken off halfway through (limit_time_request) would only begin anew
		if (!CarryOut(Action, App, Out, ErrorText))
		{
			RefuseRequest(422, ErrorText);
		}
		std::cerr << "strata server: user " << Who.Uid << ": apps, " << Action << " " << App << "\n"; // who changed what the server runs
		const FSpoken Language(ReadBody(Body));
		Out["apps"] = AppsJson();
		return Reply(Out);
	}

} // namespace Strata::Server
