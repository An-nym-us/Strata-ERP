// Sending the crash reports kept from earlier starts to Sentry, or to a server of one's own that speaks its protocol:
// once after a start, on a thread of its own, so that a server that cannot be reached never stops or slows a start.
#pragma once

#include <filesystem>
#include <string>
#include <thread>

namespace Strata::Server
{
	// Where crash reports go (sentry_dsn, sentry_ca_file): nowhere while the address is empty.
	struct FSentrySetting
	{
		std::string Address{};     // https://<key>@<host>[:port][/path]/<project>, as Sentry gives it
		std::string TrustedFile{}; // who signed that server's certificate, when the system does not know them

		[[nodiscard]] bool IsOn() const noexcept
		{
			return !Address.empty();
		}
	};

	// Sends every kept report once, the oldest first, and takes each it sent away; what was not sent stays for the next
	// start. Only the kind of fault, where it was in the code, the build and the system leave: never the words of the
	// error, which may hold a name.
	void SendKeptCrashes(const FSentrySetting& Setting, const std::filesystem::path& Folder);

	// SendKeptCrashes on a thread of its own, waited for when this goes. A server without a files folder (an empty `Folder`) keeps no
	// report and sends none: the folder it happens to run in is not looked into.
	class FCrashSender
	{
	public:
		FCrashSender(const FSentrySetting& Setting, const std::filesystem::path& Folder);
		~FCrashSender();
		FCrashSender(const FCrashSender&) = delete;
		FCrashSender& operator=(const FCrashSender&) = delete;
		FCrashSender(FCrashSender&&) = delete;
		FCrashSender& operator=(FCrashSender&&) = delete;

	private:
		std::thread Sending{};
	};
} // namespace Strata::Server
