// Everybody's share of the server (PersonsShare.h).
#include "server/PersonsShare.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "access/PublicDemo.h"
#include "basics/Addresses.h"
#include "basics/FairTurns.h"
#include "basics/KeptToTheEnd.h"
#include "basics/WithoutThrowing.h"
#include "records/Connections.h"
#include "server/Gate.h"
#include "server/HttpEdge.h"
#include "server/ServerReply.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <string>
#include <thread>
#include <utility>

namespace Strata::Server
{
	constinit std::atomic<int> GSharePatienceMs{60000};
	namespace
	{
		constexpr const char* TooManyRequests = "many of your requests are being worked on already: try again in a moment";
		constexpr int MostWaitingBeside = 32, MostWaitingForOne = 16; // in all for each of these, beside those who wait for a share of the work, and of one person or network
		constexpr int MostWaitingOfGroup = 24;                        // of one customer's networks together (FTurnHolder)

		// This request is outside the gate for as long as this lives (Gate.h).
		class FOutside
		{
		public:
			FOutside() noexcept
			{
				Core::WithoutThrowing("stepping out of the gate", [this]
				{
					FInside::WaitOutside(true);
					bIsOut = true;
				});
			}
			~FOutside()
			{
				if (bIsOut) // untested (always so): stepping out goes wrong only where the system has no lock left to give
				{
					Core::WithoutThrowing("stepping in at the gate again", []
					{ FInside::WaitOutside(false); });
				}
			}
			FOutside(const FOutside&) = delete;
			FOutside& operator=(const FOutside&) = delete;
			FOutside(FOutside&&) = delete;
			FOutside& operator=(FOutside&&) = delete;

		private:
			bool bIsOut = false;
		};

		bool HasTheirAskerGone() noexcept
		{
			try
			{
				return HasAskerGone();
			}
			catch (const std::exception&) // untested: asking a connection throws nothing
			{
				return false; // untested: as above
			}
		}

		std::string AddressIn(const FHeaders& In)
		{
			const auto Found = std::ranges::find(In, RemoteAddress, &std::pair<std::string, std::string>::first);
			return Found == In.end() ? std::string() : Found->second;
		}

		int64_t NumberBelowZero(const std::string& Name) noexcept
		{
			return -1 - NumberCutTo<int64_t>(std::hash<std::string>{}(Name) >> 1U);
		}
	} // namespace

	int PersonsShare() noexcept
	{
		const int Connections = Core::GMostConnections.load();
		const int Threads = AnsweringThreads();
		return std::max(1, (Connections > 0 ? std::min(Connections, Threads) : Threads) / 4);
	}

	Core::FFairTurns& PersonsTurns()
	{
		static Core::TKeptToTheEnd<Core::FFairTurns> const Turns([]() noexcept
		{ return Core::FTurnRules{.MostEach = PersonsShare(), .MostWaiting = MostWaitingForShare, .MostWaitingEach = MostWaitingEach, .MostOfGroup = 2 * PersonsShare(), .MostWaitingOfGroup = MostWaitingEach}; });
		return *Turns; // counts and who waits: memory alone
	}

	Core::FFairTurns& StrangersTurns()
	{
		static Core::TKeptToTheEnd<Core::FFairTurns> const Turns([]() noexcept
		{ return Core::FTurnRules{.Most = 2 * PersonsShare(), .MostEach = PersonsShare(), .MostWaiting = MostWaitingBeside, .MostWaitingEach = MostWaitingForOne, .MostOfGroup = PersonsShare() + (PersonsShare() / 2), .MostWaitingOfGroup = MostWaitingOfGroup}; });
		return *Turns; // counts and who waits: memory alone
	}

	namespace
	{
		// A turn that was taken, until the last who holds it lets it go.
		FHeldTurn HeldBy(Core::FFairTurns& Turns, const Core::FTurnHolder& Holder)
		{
			return {&Turns, [&Turns, Number = Holder.Number](const void*) noexcept
			{ Turns.Leave(Number); }};
		}
	} // namespace

	// review: nothing may be open here (no transaction, no connection's turn, no lock): what it waits for is other requests of the
	// same person, which need all of these. Outside the gate, too, or a change of the apps would wait for one that only waits.
	FHeldTurn TakeTurn(Core::FFairTurns& Turns, const Core::FTurnHolder& Holder, EWhenFull WhenFull, bool* bWaited)
	{
		Core::ECame Came = Turns.Take(Holder, std::chrono::milliseconds::zero());
		if (Came != Core::ECame::Mine && WhenFull == EWhenFull::Wait)
		{
			const FOutside Meanwhile;
			Came = Turns.Take(Holder, std::chrono::milliseconds(GSharePatienceMs.load()), &HasTheirAskerGone);
			if (bWaited != nullptr)
			{
				*bWaited = true;
			}
		}
		if (Came != Core::ECame::Mine)
		{
			return nullptr;
		}
		return HeldBy(Turns, Holder);
	}

	FHeldTurn TakeTurnOrFirst(Core::FFairTurns& Turns, const Core::FTurnHolder& Holder, EWhenFull WhenFull, bool* bWaited)
	{
		return Turns.TakeFirst(Holder) ? HeldBy(Turns, Holder) : TakeTurn(Turns, Holder, WhenFull, bWaited);
	}

	Core::FFairTurns& SendingTurns()
	{
		static Core::TKeptToTheEnd<Core::FFairTurns> const Turns([]() noexcept
		{
			const int MostEach = MostSentToOne + PersonsShare();
			return Core::FTurnRules{.Most = AnsweringThreads(), .MostEach = MostEach, .MostWaiting = MostWaitingBeside, .MostWaitingEach = MostWaitingForOne, .MostOfGroup = 2 * MostEach, .MostWaitingOfGroup = MostWaitingOfGroup, .MostWithFirst = AnsweringThreads() + MostFirstBeyond};
		});
		return *Turns; // counts and who waits: memory alone
	}

	Core::FFairTurns& LookTurns()
	{
		static Core::TKeptToTheEnd<Core::FFairTurns> const Turns([]() noexcept
		{
			const int Most = std::max(8, static_cast<int>(std::thread::hardware_concurrency())); // untested (always so): the computer's
			return Core::FTurnRules{.Most = Most, .MostEach = Most / 4, .MostOfGroup = Most / 2};
		});
		return *Turns; // counts: memory alone
	}

	// review: a few people who read slowly may have all the turns there are; whoever has none gets one all the same, so that
	// it takes as many people as there are threads left to keep everybody waiting. Strangers are people only up to a number:
	// of one customer's networks twice what one of them may have (a mobile network may put many people in one /48), and in all
	// MostFirstBeyond more than there are turns.
	FHeldTurn TakeSendingTurn(const Core::FTurnHolder& Holder, EWhenFull WhenFull, bool* bWaited)
	{
		return TakeTurnOrFirst(SendingTurns(), Holder, WhenFull, bWaited);
	}

	int64_t CustomerOf(const std::string& Address)
	{
		return NumberBelowZero(Core::CustomerOfAddress(Address));
	}

	Core::FTurnHolder StrangerOf(const FHeaders& In)
	{
		const std::string Address = AddressIn(In);
		return {NumberBelowZero(Core::NetworkOfAddress(Address)), CustomerOf(Address)};
	}

	// review: whatever counts by person has to ask here, or one visitor of a public demo uses up what all of them have.
	Core::FTurnHolder PersonsHolder(int64_t Uid, const FHeaders& In)
	{
		if ((Uid == 0) || !Core::GPublicDemo)
		{
			return Uid;
		}
		const size_t Number = std::hash<std::string>{}(std::to_string(Uid) + " " + Core::NetworkOfAddress(AddressIn(In)));
		return HolderKnownAs(NumberCutTo<int64_t>((Number >> 1U) | 1U), In); // not 0, which is nobody
	}

	Core::FTurnHolder HolderKnownAs(int64_t Number, const FHeaders& In)
	{
		return {Number, Core::GPublicDemo ? CustomerOf(AddressIn(In)) : 0};
	}

	void HoldUntilSent(FReply& Reply, FHeldTurn Turn) noexcept
	{
		if (Reply.Read || Reply.Body.size() > SentAtOnce) // untested (> as >=): to the byte
		{
			Reply.Held = std::move(Turn);
		}
	}

	FPersonsTurn::FPersonsTurn(const Core::FTurnHolder& Holder, EWhenFull WhenFull, Core::FFairTurns& Turns)
		: Writer(Holder)
	{
		// review: what is taken first is held while the other is waited for. Strangers share few turns to work: a few of them who
		// read slowly would hold all of those, waiting for their own long answers to end. A person's are nobody else's.
		const bool bSendingFirst = &Turns == &StrangersTurns();
		if (bSendingFirst)
		{
			Sending = TakeSendingTurn(Holder, WhenFull, &bWaited);
		}
		if (Sending || !bSendingFirst)
		{
			Working = TakeTurn(Turns, Holder, WhenFull, &bWaited);
		}
		if (Working && !Sending)
		{
			Sending = TakeSendingTurn(Holder, WhenFull, &bWaited);
		}
		if (!IsMine() && WhenFull == EWhenFull::Wait)
		{
			throw FProblem(503, Working ? TooManySent : TooManyRequests, "busy");
		}
	}

	Core::FFairTurns& SessionTurns()
	{
		static Core::TKeptToTheEnd<Core::FFairTurns> const Turns([]() noexcept
		{ return Core::FTurnRules{.MostEach = MostSessionOfOne, .MostWaiting = MostWaitingBeside, .MostWaitingEach = MostWaitingForOne, .MostOfGroup = 4 * MostSessionOfOne, .MostWaitingOfGroup = MostWaitingOfGroup}; });
		return *Turns; // counts and who waits: memory alone
	}

	Core::FFairTurns& ReadingTurns()
	{
		static Core::TKeptToTheEnd<Core::FFairTurns> const Turns([]() noexcept
		{ return Core::FTurnRules{.MostEach = MostReadOfOne, .MostWaitingEach = MostReadOfOne, .MostOfGroup = 2 * MostReadOfOne, .MostWaitingOfGroup = 2 * MostReadOfOne}; });
		return *Turns; // counts and who waits: memory alone
	}
} // namespace Strata::Server
