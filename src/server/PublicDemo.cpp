// Which requests a public demo answers (PublicDemo.h).
#include "server/PublicDemo.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/KeptToTheEnd.h"
#include "basics/WorkMeasure.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"

#include "access/PublicDemo.h"
#include "basics/LongText.h"
#include "records/Files.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Server
{

	namespace
	{
		constexpr const char* DemoRefusal = "this is a public demo: that is switched off here, for everybody";

		// review: the whole list. What stands under these is open too, so nothing that reaches the computer, another
		// database or another server may be put there.
		bool IsOpen(const std::string& Method, const std::vector<std::string>& Parts)
		{
			static constexpr auto Whole = FixedSet<std::string_view>({"actions", "live", "menus", "models", "rpc"});
			static constexpr auto Session = FixedSet<std::string_view>({"login", "logout", "companies"});
			if (Parts.empty() || Parts.front() != "api")
			{ // the pages, and what apps answer beside /api: looked at, never written to
				return Method == "GET" || Method == "HEAD" || (!Parts.empty() && Parts.front() == "open");
			}
			if (Parts.size() == 1 || Whole.contains(Parts.at(1)))
			{
				return true;
			}
			if (Parts.at(1) == "files")
			{ // read; what is brought here fills the disk
				return Method == "GET";
			}
			return Parts.at(1) == "session" && Parts.size() < 4 && (Parts.size() == 2 || Session.contains(Parts.at(2)));
		}

		constexpr const char* TooMuchWritten = "this public demo writes no more than 4 MB at once: change fewer records, or put less in each";
		constexpr const char* DiskIsFull = "this public demo has no room for anything new until it is put back to its beginning: records can be read and deleted";

		std::atomic<int64_t> GDemoDiskBytes{int64_t{2048} * 1024 * 1024};

		// Whether the demo has used up its part of the disk. Asked again at most every other second, by whoever writes next;
		// the others go by the last answer meanwhile, and one request writes little (MostDemoWritten). PostgreSQL looks at every
		// file of the database for it, 50 seconds long where there were 200,000 (2026-12-23): one asks at a time, and the longer
		// it took, the longer the answer holds, so that at most a fifth of the time goes into asking.
		class FDemoDisk
		{
		public:
			FDemoDisk() noexcept = default;
			FDemoDisk(const FDemoDisk&) = delete;
			FDemoDisk& operator=(const FDemoDisk&) = delete;
			FDemoDisk(FDemoDisk&&) = delete;
			FDemoDisk& operator=(FDemoDisk&&) = delete;
			~FDemoDisk() = delete; // kept to the end of the program (DemoDisk)

			void AskAgain()
			{
				const std::scoped_lock<std::mutex> Lock(Asking);
				Next = {};
			}
			bool IsFull(const FRequest& ClientRequest)
			{
				const std::unique_lock<std::mutex> Asker(Asking, std::try_to_lock);
				if (!Asker || std::chrono::steady_clock::now() < Next)
				{
					return bFull;
				}
				const auto Began = std::chrono::steady_clock::now();
				bFull = Taken(ClientRequest) > GDemoDiskBytes; // untested (> as >=): to the byte, either way is a limit
				const auto Ended = std::chrono::steady_clock::now();
				Next = Ended + std::max<std::chrono::steady_clock::duration>(std::chrono::seconds(2), 4 * (Ended - Began)); // untested: how long PostgreSQL takes is not in a test's hands
				return bFull;
			}

		private:
			// access: under sudo, as it is the server's own disk: only whether it is full is told, never how much
			static int64_t Taken(const FRequest& ClientRequest)
			{
				const Strata::FEnv Env = Strata::FEnv(ClientRequest.Env()->Raw()).Sudo();
				return ClientRequest.Env()->Store().BytesOnDisk() + Core::BytesOfFiles(Env["ir.attachment"]);
			}

			std::mutex Asking{};
			std::chrono::steady_clock::time_point Next{}; // held by Asking
			std::atomic<bool> bFull{false};
		};

		FDemoDisk& DemoDisk() noexcept
		{
			static Core::TKeptToTheEnd<FDemoDisk> const Disk; // a request may still ask when the program ends
			return *Disk;
		}
	} // namespace

	void LimitDemoDisk(int Megabytes)
	{
		GDemoDiskBytes = NumberAs<int64_t>(Megabytes) * 1024 * 1024;
		Core::FLongText::SetMostOnDisk(Core::GPublicDemo ? NumberAs<uint64_t>(MostDemoFiles()) : 0); // answers on their way out are visitors' too
		DemoDisk().AskAgain();
	}

	int64_t MostDemoFiles() noexcept
	{
		return GDemoDiskBytes / 4;
	}

	void LimitDemoWriting() noexcept
	{
		if (Core::GPublicDemo)
		{
			Core::FWorkMeasure::MayWrite(MostDemoWritten, TooMuchWritten);
		}
	}

	void LimitDemoWriting(const FRequest& ClientRequest, const std::string& Action)
	{
		LimitDemoWriting();
		if (Core::GPublicDemo && Action != "unlink" && DemoDisk().IsFull(ClientRequest)) // what is deleted makes room, and works out a few values anew
		{
			Core::FWorkMeasure::MayWrite(0, DiskIsFull);
		}
	}

	std::optional<FReply> RefusedInPublicDemo(const std::string& Method, const std::vector<std::string>& Parts)
	{
		if (!Core::GPublicDemo || IsOpen(Method, Parts))
		{
			return std::nullopt;
		}
		return Problem(403, DemoRefusal, "PublicDemo");
	}

	void RequireOpenInPublicDemo(const Core::FModelClass& Model, const std::string& Action, const FJson& In)
	{
		static constexpr auto Reading = FixedSet<std::string_view>({"count", "default_get", "exists", "export", "fields_get", "get_views", "linked_counts", "name_search", "read", "read_group", "search", "search_read"});
		const bool bFills = Action == "import";
		const bool bToPrinter = Action == "print" && In.contains("printer");
		if (bFills || bToPrinter || (Core::IsClosedInPublicDemo(Model) && !Reading.contains(Action)))
		{
			RefuseInPublicDemo();
		}
	}

	void RefuseInPublicDemo()
	{
		if (Core::GPublicDemo)
		{
			throw FProblem(403, DemoRefusal, "PublicDemo");
		}
	}

	void RequireMethodOpenInPublicDemo(const std::string& Method)
	{
		// review: an app's own methods are open, and tests/server/PublicDemoTests.cpp names each one that was looked at. These make
		// records by the million, which fills the disk whatever a request may bring, or put a visitor's words before everybody
		// who comes without a login.
		static constexpr auto Closed = FixedSet<std::string_view>({"fill_tasks", "fill_ten_thousand", "make_front_page", "publish", "take_down"});
		if (Closed.contains(Method))
		{
			RefuseInPublicDemo();
		}
	}

} // namespace Strata::Server
