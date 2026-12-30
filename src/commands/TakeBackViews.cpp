// strata views: the screens whose XML was changed in the browser, and the way back to what the apps ship for whoever runs the
// server, when nobody can reach the screen that would do it.
#include "commands/Commands.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "server/ServerSettings.h"
#include "views/OwnChanges.h"

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <string>
#include <vector>

namespace Strata::Commands
{

	namespace
	{
		// Takes "--take-back <which>" out of the words; empty when it is not among them.
		std::string TakeWhich(std::vector<std::string>& Words)
		{
			const auto At = std::ranges::find(Words, "--take-back");
			if (At == Words.end() || At + 1 == Words.end())
			{
				return {};
			}
			const std::string Which = *(At + 1);
			Words.erase(At, At + 2);
			return Which;
		}

		void ListOrTakeBack(const std::string& Which)
		{
			const Host::FEnvPtr Handle = Host::NewEnv(); // access: whoever runs the server, who could delete the views in the database as well
			if (!Which.empty())
			{
				const FEnv Env(Handle.get());
				const size_t Many = Core::TakeBackOwnChanges(Env, Which);
				Env.Commit();
				std::cout << (Many == 1 ? std::string("1 screen is") : std::to_string(Many) + " screens are") << " as the apps ship it again. Who has it open sees it once they load the page again.\n";
				return;
			}
			const std::vector<std::string> Lines = Core::ListOwnChanges(FEnv(Handle.get()));
			for (const std::string& Line : Lines)
			{
				std::cout << Line << "\n";
			}
			std::cout << (Lines.empty() ? "no screen was changed in the browser\n" : "take one back with --take-back <number>, or all with --take-back all\n");
		}
	} // namespace

	int TakeBackViews(const FArguments& Args)
	{
		std::vector<std::string> Left;
		Server::FServerSettings Settings = ReadSettings(Args, Left);
		const std::string Which = TakeWhich(Left);
		if (Left.size() == 1)
		{
			TakeAppsFolder(Left, Settings);
		}
		if (!Left.empty() || Settings.AppsFolders.empty())
		{
			return Usage();
		}
		return OnDatabase(Settings, [&]
		{ ListOrTakeBack(Which); return true; });
	}

} // namespace Strata::Commands
