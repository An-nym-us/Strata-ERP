// strata passwd and strata master-password: passwords set from the console by whoever runs the server.
#include "commands/Commands.h"
#include "Strata/Host.h"
#include "server/ServerSettings.h"

#include "databases/DatabaseManager.h"
#include "databases/ManagerState.h"
#include "login/Passwords.h"
#include "login/TwoFactor.h"

#include <exception>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#	define WIN32_LEAN_AND_MEAN
#	include "basics/WindowsNames.h"
#else
#	include <termios.h>
#	include <unistd.h>
#endif

namespace Strata::Commands
{

	namespace
	{

		// A line typed at the console, which does not show it. From a file or another program it is read as it comes.
		std::string ReadHidden()
		{
#ifdef _WIN32
			auto* const Console = GetStdHandle(STD_INPUT_HANDLE);
			DWORD Mode = 0;
			const bool bConsole = (GetConsoleMode(Console, &Mode) != 0) && (SetConsoleMode(Console, Mode & ~static_cast<DWORD>(ENABLE_ECHO_INPUT)) != 0);
#else
			termios Mode{};
			const bool bConsole = tcgetattr(STDIN_FILENO, &Mode) == 0;
			termios Hidden = Mode;
			Hidden.c_lflag &= ~static_cast<tcflag_t>(ECHO);
			tcsetattr(STDIN_FILENO, TCSANOW, &Hidden);
#endif
			std::string Line;
			std::getline(std::cin, Line);
			if (bConsole)
			{
#ifdef _WIN32
				SetConsoleMode(Console, Mode);
#else
				tcsetattr(STDIN_FILENO, TCSANOW, &Mode);
#endif
			}
			if (!Line.empty() && Line.back() == '\r')
			{
				Line.pop_back();
			}
			return Line;
		}

	} // namespace

	int SetMasterPassword(const FArguments& Args)
	{
		std::vector<std::string> Left;
		const Server::FServerSettings Settings = ReadSettings(Args, Left);
		if (!Left.empty())
		{
			return Usage();
		}
		std::cout << "new master password of the database manager (it does not show as you type): " << std::flush;
		const std::string New = ReadHidden();
		std::cout << "\nthe same again: " << std::flush;
		const bool bSame = ReadHidden() == New;
		std::cout << "\n";
		if (!bSame)
		{
			std::cerr << "not changed: the two are not the same\n";
			return 1;
		}
		Databases::KeepMasterPassword(Settings.File, New);
		std::cout << "kept, sealed, as admin_passwd in " << Settings.File << ": a server that runs takes it up when it is started again\n";
		// review: the password is changed, whatever comes next: the installers go on only on 0. Nothing is made here, neither the
		// manager's database nor its folder; servers started with the new password know no pass of the old one.
		try
		{ // what was let in with the old one is let in no more, on any server, even before they are started again
			if (Databases::FManagerState(Settings).EndPassesIfKept())
			{
				std::cout << "the passes given for the old one are ended\n";
			}
		}
		catch (const std::exception&)
		{
			std::cerr << "warning: PostgreSQL could not be reached, so the passes given for the old one were not ended at once: servers started again with the new one know none of them\n";
		}
		return 0;
	}

	int ChangePassword(const FArguments& Args)
	{
		std::vector<std::string> Left;
		Server::FServerSettings Settings = ReadSettings(Args, Left);
		const bool bTwoFactorOff = std::erase(Left, "--two-factor-off") > 0;
		if (Left.size() == 2)
		{
			TakeAppsFolder(Left, Settings);
		}
		if (Left.size() != 1 || Left.front().starts_with('-') || Settings.AppsFolders.empty())
		{
			return Usage();
		}
		const std::string& Login = Left.front();
		if (Settings.Storage.empty())
		{
			std::cerr << "say which database: db_name in the settings file, --db <storage>, or STRATA_DATABASE\n";
			return 2;
		}
		std::string ErrorText;
		if (!MayLoadApps(Settings))
		{
			return 1;
		}
		MountAll(Settings);
		if (!HasKeyFolder(Settings))
		{
			return 1; // untested: as in HasKeyFolder
		}
		const FOwnFolders Folders(Settings); // untested: the commands are in no test; what an upgrade does without the key is ("email out: an upgrade seals")
		if (!Host::Open(Settings.Storage, ErrorText))
		{
			std::cerr << "could not open the database: " << ErrorText << "\n";
			return 1;
		}
		std::cout << "new password for " << Login << " (it does not show as you type): " << std::flush;
		const std::string New = ReadHidden();
		std::cout << "\n";
		if (!Core::Auth::SetPassword(Login, New, ErrorText))
		{
			std::cerr << "not changed: " << ErrorText << "\n";
			return 1;
		}
		std::cout << "the password of " << Login << " is changed, and their open sessions are ended\n";
		if (bTwoFactorOff)
		{
			std::cout << (Core::Auth::TwoFactor::TurnOffAtConsole(Login) ? "two-factor login is switched off for them\n" : "two-factor login was not on for them\n");
		}
		return Host::Close(ErrorText) ? 0 : 1;
	}

} // namespace Strata::Commands
