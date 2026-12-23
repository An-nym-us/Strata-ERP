// Sending kept crash reports to Sentry: each file is read as a stranger's, made into an envelope without the error's
// words, and posted over a checked encrypted connection.
#include <httplib.h>

#include "server/CrashSending.h"
#include "server/CheckedClient.h"
#include "crashes/CrashCatcher.h"
#include "basics/Text.h"

#include <Strata/Sdk.h>

#include <fstream>
#include <iostream>
#include <sstream>

namespace Strata::Server
{
	void SendKeptCrashes(const FSentrySetting& Setting, const std::filesystem::path& Folder)
	{
		const Crashes::FSentryPlace Place = Crashes::ReadSentryAddress(Setting.Address);
		httplib::Client Client(Place.Scheme + "://" + Place.Host + ":" + std::to_string(Place.Port));
		Client.set_connection_timeout(std::chrono::seconds(10)); // untested: a server that is not there is waited for longer
		Client.set_read_timeout(std::chrono::seconds(10));       // untested: one that does not answer is waited for longer
		CheckServersOf(Client, Setting.TrustedFile);
		for (const std::filesystem::path& Kept : Crashes::QueuedCrashes(Folder))
		{
			std::ostringstream Text;
			Text << std::ifstream(Kept, std::ios::binary).rdbuf();
			Crashes::FCrashReport Report;
			try
			{
				Report = Crashes::ReportFromText(Text.str()); // a file anybody who may write to the folder could have put there
			}
			catch (const FError&)
			{
				std::filesystem::remove(Kept);
				continue;
			}
			const httplib::Result Said = Client.Post(Crashes::EnvelopePath(Place), {{"X-Sentry-Auth", Crashes::SentryAuthorization(Place)}}, Crashes::EnvelopeOf(Report), "application/x-sentry-envelope");
			// untested (Said->status < 200; always so): no server ends with an answer below 200
			if (!Said || Said->status < 200 || Said->status > 299)
			{
				std::cerr << "Crash reports are not sent to " << Place.Host << ": " << (Said ? "it answers " + std::to_string(Said->status) : httplib::to_string(Said.error())) << "; they are sent at the next start\n";
				return;
			}
			std::filesystem::remove(Kept);
		}
	}

	FCrashSender::FCrashSender(const FSentrySetting& Setting, const std::filesystem::path& Folder)
	{
		if (Setting.IsOn())
		{
			Sending = std::thread([Setting, Folder]
			{
				try
				{
					SendKeptCrashes(Setting, Folder);
				}
				catch (const std::exception& Problem) // untested: the folder went away while it was read
				{
					std::cerr << "Crash reports are not sent: " << Problem.what() << "\n";
				}
			});
		}
	}

	FCrashSender::~FCrashSender()
	{
		if (Sending.joinable())
		{
			Sending.join();
		}
	}
} // namespace Strata::Server
