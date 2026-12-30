// Records which functions a request goes through, in order, and writes them down as they come: a file for each request, which the
// Insight hub reads and removes (tools/insight/hub.mjs). Part of the Insight build alone. Nothing of what the functions are given
// or answer is kept, only which they are and when.
#include "basics/Insight.h"
#include "basics/InsightFolder.h"
#include "basics/InsightRequest.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#	define STRATA_INSIGHT_SHOWN __declspec(dllexport)
#else
#	define STRATA_INSIGHT_SHOWN __attribute__((visibility("default")))
#endif

extern "C" STRATA_INSIGHT_SHOWN void strata_insight_enter(uint32_t Function) noexcept;
extern "C" STRATA_INSIGHT_SHOWN void strata_insight_leave() noexcept;

namespace Strata::Insight
{
	namespace
	{
		constexpr std::string_view Mark = "x-strata-insight"; // the header the traced client sends, in small letters
		constexpr size_t LongestMark = 64;
		constexpr size_t WrittenAtOnce = 4096;  // calls and ends that are kept before they are written
		constexpr uint64_t MostCalls = 300'000; // of one request: what comes after is counted and not written
		constexpr uint32_t Ended = 0;           // in place of a function: the one at work ended
		constexpr auto SeenSoon = std::chrono::milliseconds(50);

		struct FStep
		{
			uint32_t Function = Ended;
			int64_t After = 0; // microseconds since the request began
		};

		// A text between quotes, as JSON has it. What is no plain letter is left out: it is only shown.
		std::string Quoted(std::string_view Text)
		{
			std::string Out = "\"";
			for (const char Letter : Text)
			{
				if (Letter >= ' ' && Letter <= '~' && Letter != '"' && Letter != '\\')
				{
					Out += Letter;
				}
			}
			return Out + "\"";
		}

		// What is written of one request.
		class FRecording
		{
		public:
			FRecording(std::string_view Asked, std::string_view Method, std::string_view Path)
			{
				static constinit std::atomic<uint64_t> Made{0};
				const int64_t Now = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
				Steps.reserve(WrittenAtOnce);
				File.open(std::filesystem::path(Folder) / (std::to_string(Now) + "-" + std::to_string(Made++) + ".ndjson"), std::ios::binary);
				File << "{\"request\":" << Quoted(Asked) << ",\"method\":" << Quoted(Method) << ",\"path\":" << Quoted(Path) << ",\"start\":" << Now << "}\n";
				File.flush();
			}
			~FRecording() = default;
			FRecording(const FRecording&) = delete;
			FRecording& operator=(const FRecording&) = delete;
			FRecording(FRecording&&) = delete;
			FRecording& operator=(FRecording&&) = delete;

			void Began(uint32_t Function)
			{
				if (Left > 0 || Calls >= MostCalls)
				{
					++Left; // everything inside one that is left out is left out too, so that each end finds its beginning
					++LeftOut;
					return;
				}
				++Calls;
				Note(Function);
			}
			void Ends()
			{
				if (Left > 0)
				{
					--Left;
					return;
				}
				Note(Ended);
			}
			void Close()
			{
				Write();
				File << "{\"done\":true,\"leftOut\":" << LeftOut << "}\n";
				File.close();
			}

		private:
			void Note(uint32_t Function)
			{
				const auto Now = std::chrono::steady_clock::now();
				Steps.push_back({.Function = Function, .After = std::chrono::duration_cast<std::chrono::microseconds>(Now - Begun).count()});
				if (Steps.size() >= WrittenAtOnce || Now - Written > SeenSoon)
				{
					Write();
					Written = Now;
				}
			}
			void Write()
			{
				if (Steps.empty())
				{
					return;
				}
				std::string Line = "[";
				for (const FStep& Step : Steps)
				{
					Line += std::to_string(Step.Function) + "," + std::to_string(Step.After) + ",";
				}
				Line.back() = ']';
				File << Line << "\n";
				File.flush();
				Steps.clear();
			}

			std::ofstream File{};
			std::vector<FStep> Steps{};
			std::chrono::steady_clock::time_point Begun = std::chrono::steady_clock::now();
			std::chrono::steady_clock::time_point Written = Begun;
			uint64_t Calls = 0;
			uint64_t Left = 0;
			uint64_t LeftOut = 0;
		};

		constinit thread_local FRecording* AtWork = nullptr; // of the request this thread answers; none: nothing is recorded
		constinit thread_local bool bNoting = false;         // what the recording itself calls is not recorded

		// Does a step of the recording. One that fails ends it: the request itself goes on.
		template <class FWork>
		void Recorded(FWork Work) noexcept
		{
			if (AtWork == nullptr || bNoting)
			{
				return;
			}
			bNoting = true;
			try
			{
				Work(*AtWork);
			}
			catch (...)
			{
				const std::unique_ptr<FRecording> Gone(AtWork);
				AtWork = nullptr;
			}
			bNoting = false;
		}

		char Small(char Letter) noexcept
		{
			return Letter >= 'A' && Letter <= 'Z' ? static_cast<char>(Letter - 'A' + 'a') : Letter;
		}

		// What the client marked the request with, or nothing where it did not or it is no mark of ours.
		std::string_view MarkOf(const Server::FHeaders& Headers) noexcept
		{
			const auto Found = std::ranges::find_if(Headers, [](const auto& Header)
			{ return std::ranges::equal(Header.first, Mark, {}, &Small); });
			return Found == Headers.end() || Found->second.size() > LongestMark ? std::string_view() : std::string_view(Found->second);
		}
	} // namespace

	void Enter(uint32_t Function) noexcept
	{
		Recorded([Function](FRecording& Recording)
		{ Recording.Began(Function); });
	}

	void Leave() noexcept
	{
		Recorded([](FRecording& Recording)
		{ Recording.Ends(); });
	}

	FRequest::FRequest(const std::string& Method, const std::string& Path, const Server::FHeaders& Headers) noexcept
	{
		const std::string_view Asked = MarkOf(Headers);
		if (AtWork != nullptr || Asked.empty())
		{
			return;
		}
		bNoting = true;
		try
		{
			AtWork = std::make_unique<FRecording>(Asked, Method, Path).release();
			bMine = true;
		}
		catch (...)
		{
			AtWork = nullptr; // it cannot be written down: the request is answered all the same
		}
		bNoting = false;
	}

	FRequest::~FRequest()
	{
		if (bMine)
		{
			Recorded([](FRecording& Recording)
			{ Recording.Close(); });
			const std::unique_ptr<FRecording> Gone(AtWork);
			AtWork = nullptr;
		}
	}
} // namespace Strata::Insight

void strata_insight_enter(uint32_t Function) noexcept
{
	Strata::Insight::Enter(Function);
}

void strata_insight_leave() noexcept
{
	Strata::Insight::Leave();
}
