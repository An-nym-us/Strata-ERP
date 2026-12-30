// How long a request waits for a turn in a test, and turns taken for a while (src/server/PersonsShare.h).
#pragma once
#include "server/PersonsShare.h"

// How long a request waits for its person's others, put back at the end.
struct FSharePatience
{
	explicit FSharePatience(int Milliseconds) noexcept
	{
		Strata::Server::GSharePatienceMs = Milliseconds;
	}
	~FSharePatience()
	{
		Strata::Server::GSharePatienceMs = 60000;
	}
	FSharePatience(const FSharePatience&) = delete;
	FSharePatience(FSharePatience&&) = delete;
	FSharePatience& operator=(const FSharePatience&) = delete;
	FSharePatience& operator=(FSharePatience&&) = delete;
};

// Turns that a holder has for as long as this lives, whatever the rules say.
struct FTurnsTaken
{
	FTurnsTaken(Strata::Core::FFairTurns& InTurns, const Strata::Core::FTurnHolder& InHolder, int InCount)
		: Turns(InTurns), Holder(InHolder), Count(InCount)
	{
		for (int Left = Count; Left != 0; --Left)
		{
			Turns.TakeAnyway(Holder);
		}
	}
	~FTurnsTaken()
	{
		while (Count != 0)
		{
			EndOne();
		}
	}
	FTurnsTaken(const FTurnsTaken&) = delete;
	FTurnsTaken(FTurnsTaken&&) = delete;
	FTurnsTaken& operator=(const FTurnsTaken&) = delete;
	FTurnsTaken& operator=(FTurnsTaken&&) = delete;
	void EndOne() noexcept
	{
		--Count;
		Turns.Leave(Holder.Number);
	}

private:
	Strata::Core::FFairTurns& Turns;
	const Strata::Core::FTurnHolder Holder;
	int Count;
};
