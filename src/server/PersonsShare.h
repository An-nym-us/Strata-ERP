// Everybody's share of the server: how many requests of one person are worked on at the same time, and how many long answers
// are sent to them or large bodies read from them. Whoever asks for more waits for their own earlier ones, while everybody
// else is answered (376).
#pragma once
#include "Strata/Abi.h"
#include "Strata/Server.h"
#include "basics/FairTurns.h"
#include "basics/LongText.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <utility>

namespace Strata::Server
{
	// How long a request waits for its person's earlier ones, before it is told to come again; changed by tests.
	extern std::atomic<int> GSharePatienceMs;
	// How many requests wait so at most, in all and of one person. Each holds a thread, which the server has more of for them.
	inline constexpr int MostWaitingForShare = 128, MostWaitingEach = 64;

	// How many requests of one person are worked on at once: a quarter of what the server does at the same time.
	int PersonsShare() noexcept;
	// The turns all requests of people take, by PersonsHolder.
	Core::FFairTurns& PersonsTurns();
	// Those of strangers, who are asked for pages of apps, by StrangerOf: as many each, and all of them together twice that, half
	// of what the server does. However many addresses they come from, whoever is logged in is answered beside them.
	Core::FFairTurns& StrangersTurns();

	// What a turn is held by: it goes back when the last of these goes.
	using FHeldTurn = std::shared_ptr<void>;
	enum class EWhenFull : uint8_t
	{
		Wait,     // for others of the same holder to end, GSharePatienceMs at the most
		GoWithout // none, at once
	};
	// A turn for `Holder`; none when none came, or too many wait. Asked for with nothing open that others could be waiting
	// for: while it waits, the request is not inside the server (FInside). `bWaited` is set when it had to wait.
	FHeldTurn TakeTurn(Core::FFairTurns& Turns, const Core::FTurnHolder& Holder, EWhenFull WhenFull = EWhenFull::Wait, bool* bWaited = nullptr);
	// The same, also for whoever has none while others have them all (FFairTurns::TakeFirst).
	FHeldTurn TakeTurnOrFirst(Core::FFairTurns& Turns, const Core::FTurnHolder& Holder, EWhenFull WhenFull = EWhenFull::Wait, bool* bWaited = nullptr);

	// Whose turns a request takes. Somebody who is not logged in is their network (NetworkOfAddress, a number below 0), as one
	// computer may have as many IPv6 addresses as it likes, and is counted beside it with all that one customer may have of such
	// networks (CustomerOfAddress): 65,536 of them, which would else be as many people.
	Core::FTurnHolder StrangerOf(const FHeaders& In);
	// The number of that customer, by an address alone.
	int64_t CustomerOf(const std::string& Address);
	// Somebody who is logged in is their user id, wherever they are; in a public demo, where everybody has the same login, they
	// are the user at their network, and counted as a stranger is beside it. Every share of a person's is asked for with this.
	Core::FTurnHolder PersonsHolder(int64_t Uid, const FHeaders& In);
	// The same from the number it gave (IAnswers::WhoSends).
	Core::FTurnHolder HolderKnownAs(int64_t Number, const FHeaders& In);

	// Answers longer than this are read while they are sent, and hold a thread for as long as their reader takes; the network
	// takes a shorter one at once.
	inline constexpr size_t SentAtOnce = size_t{64} * 1024;
	// How many long answers are sent to one person at a time, beside those that are being made (PersonsShare).
	inline constexpr int MostSentToOne = 16;
	// The turns of those who are answered, from before the work to when the answer is sent: by PersonsHolder, or
	// StrangerOf. Whether an answer is long is known when it is there, and then the work is done: one that could not be sent
	// any more would have to be thrown away, and what it changed done twice.
	Core::FFairTurns& SendingTurns();
	// How many of all these there may be when a stranger is given a first one beyond them: as many threads stay out of the reach
	// of strangers' long answers, however many networks they have.
	inline constexpr int MostFirstBeyond = 32;
	// A turn of these, also for whoever has none while others have them all.
	FHeldTurn TakeSendingTurn(const Core::FTurnHolder& Holder, EWhenFull WhenFull = EWhenFull::Wait, bool* bWaited = nullptr);
	// Leaves the turn with a long answer until it is sent; a short one gives it back.
	void HoldUntilSent(FReply& Reply, FHeldTurn Turn) noexcept;
	inline constexpr const char* TooManySent = "many long answers are being sent to you already: try again when one of them is there";

	// A request's turn among those of the same person, for as long as this lives, and its turn at being sent an answer. What it
	// writes to the disk meanwhile is counted as theirs. Without the turns it is refused (503) before anything is done.
	class FPersonsTurn
	{
	public:
		explicit FPersonsTurn(const Core::FTurnHolder& Holder, EWhenFull WhenFull = EWhenFull::Wait, Core::FFairTurns& Turns = PersonsTurns());
		FPersonsTurn(const FPersonsTurn&) = delete;
		FPersonsTurn& operator=(const FPersonsTurn&) = delete;
		FPersonsTurn(FPersonsTurn&&) = delete;
		FPersonsTurn& operator=(FPersonsTurn&&) = delete;
		~FPersonsTurn() = default;
		[[nodiscard]] bool IsMine() const noexcept
		{
			return Working && Sending;
		}
		// What was known of the person before it was made may be otherwise by now.
		[[nodiscard]] bool HasWaited() const noexcept
		{
			return bWaited;
		}
		// The answer that was made: a long one counts as theirs until it is sent.
		void Answered(FReply& Reply) noexcept
		{
			HoldUntilSent(Reply, std::move(Sending));
		}

	private:
		const Core::FLongText::FWriter Writer;
		bool bWaited = false;
		FHeldTurn Working{}, Sending{};
	};

	// How many requests about one person's own login (/api/session) are worked on at a time: apart from their others, as they
	// log out and look who they are also while those are many, and fewer, as each may wait for another one of them.
	inline constexpr int MostSessionOfOne = 6;
	Core::FFairTurns& SessionTurns();

	// How many looks (POST /api/live) are answered at the same moment, so that what people do themselves never waits behind a
	// crowd of screens that only look: as many as the computer has cores, since a look waits for the database most of its time,
	// and a quarter of them for one person. One too many is told to come again.
	Core::FFairTurns& LookTurns();

	// How many large bodies (uploads) are read from one person at a time, as each holds a thread for as long as it takes to
	// arrive; a browser sends six at once. As many more of theirs wait for these, GSharePatienceMs at the most.
	inline constexpr int MostReadOfOne = 8;
	// The turns they take, by whoever sends (IAnswers::WhoSends).
	Core::FFairTurns& ReadingTurns();
} // namespace Strata::Server
