// What stands between the server and PostgreSQL (DatabaseRelay.h): it knows of PostgreSQL's protocol where a message ends, and which
// one begins a COMMIT, holds the rows of a COPY or says that a statement is done.
#include "worlds/DatabaseRelay.h"
#include "Strata/Host.h"

#include <libpq-fe.h>

#include <functional>
#include <optional>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>

using namespace Strata;

namespace
{
	// The next message of PostgreSQL's protocol: a letter, but before a connection's very first one, its length in four bytes, which
	// counts itself, and what it says. Empty: the other end has gone.
	std::string NextMessage(Pretend::FTalk& From, bool bVeryFirst)
	{
		const size_t Size = bVeryFirst ? 4 : 5;
		std::string Out = From.ReadBytes(Size);
		if (Out.size() < Size)
		{
			return "";
		}
		size_t Length = 0;
		for (const char Byte : Out.substr(Size - 4))
		{
			Length = Length * 256 + NumberCutTo<unsigned char>(Byte);
		}
		const std::string Says = From.ReadBytes(Length - 4);
		return Says.size() < Length - 4 ? "" : Out + Says;
	}
} // namespace

FDatabaseRelay::FDatabaseRelay() noexcept(false)
	: OfAllTests(Program().Postgres)
{
	std::ignore = NameOnServer("relay"); // from here the run has its own connections, which do not go through this
	const std::unique_ptr<PGconn, decltype(&PQfinish)> Direct(PQconnectdb(OfAllTests.c_str()), &PQfinish);
	const char* const Said = PQhostaddr(Direct.get());
	const std::string Address = Said == nullptr || *Said == '\0' ? "127.0.0.1" : Said; // none where it is reached by a file
	Listener = std::make_unique<Pretend::FListener>(false, [this, Address, Port = std::stoi(PQport(Direct.get()))](Pretend::FTalk& Server)
	{ Serve(Server, Address, Port); }, "127.0.0.1", std::nullopt, true);
	Program().Postgres += " host=127.0.0.1 hostaddr=127.0.0.1 port=" + std::to_string(Listener->Port) + " sslmode=disable gssencmode=disable password='"; // the last one named counts
	// The password is said as well: one of a password file goes by the port.
	for (const char Letter : std::string(PQpass(Direct.get())))
	{
		Program().Postgres += Letter == '\'' || Letter == '\\' ? std::string{'\\', Letter} : std::string{Letter};
	}
	Program().Postgres += "'";
}

FDatabaseRelay::~FDatabaseRelay()
{
	TakeDown("ending the relay", [this]
	{
		Program().Postgres = OfAllTests;
		std::string ErrorText;
		Host::Close(ErrorText); // its connections go through this
		bStop = true;
		Listener.reset();
	});
}

void FDatabaseRelay::BreakNext(EBreak Where) noexcept
{
	Break = Where;
}

void FDatabaseRelay::BeAway(bool bNow)
{
	bAway = bNow;
	CHECK(!bNow || Becomes([this]() noexcept
	{ return Connections == 0; }));
}

void FDatabaseRelay::PassOn(Pretend::FTalk& From, Pretend::FTalk& To, std::atomic<bool>& bOver, std::atomic<bool>& bCommits, bool bAsks)
{
	for (bool bVeryFirst = bAsks; !bStop && !bAway && !bOver;)
	{
		if (!From.Wait(20))
		{
			continue;
		}
		std::string Said;
		for (bool bMore = true; bMore; bMore = !bOver && From.Wait(0))
		{
			const std::string Message = NextMessage(From, std::exchange(bVeryFirst, false));
			if (Message.empty() || IsCut(Message, bCommits, bAsks))
			{
				bOver = true;
			}
			Said += Message;
		}
		if (!bOver)
		{
			To.Write(Said);
		}
	}
}

bool FDatabaseRelay::IsCut(const std::string& Message, std::atomic<bool>& bCommits, bool bAsks) noexcept
{
	const EBreak Where = Break;
	const bool bCommit = bAsks && Message.starts_with('Q') && Message.ends_with(std::string_view("COMMIT\0", 7));
	bCommits = bCommits || (bCommit && Where == EBreak::AfterCommit);
	const bool bUnsent = bAsks && ((bCommit && Where == EBreak::BeforeCommit) || (Message.starts_with('d') && Where == EBreak::InCopy));
	// 'C': a statement is done, and which kind it was is said after the letter and the length.
	const bool bKind = (Where == EBreak::InStatement && Message.find("INSERT") == 5) || (Where == EBreak::InQuestion && Message.find("SELECT") == 5);
	const bool bUnheard = !bAsks && Message.starts_with('C') && (bCommits || bKind);
	const bool bCut = bUnsent || bUnheard;
	if (bCut)
	{
		Break = EBreak::Nowhere;
	}
	return bCut;
}

void FDatabaseRelay::Serve(Pretend::FTalk& Server, const std::string& Address, int Port)
{
	++Connections;
	std::ignore = !bAway && Pretend::TalkTo(Address, Port, [&](Pretend::FTalk& Postgres)
	{
		std::atomic<bool> bOver = false;
		std::atomic<bool> bCommits = false;
		std::thread Back([&]
		{ PassOn(Postgres, Server, bOver, bCommits, false); });
		PassOn(Server, Postgres, bOver, bCommits, true);
		Back.join();
	});
	--Connections;
}

void CheckLost(const FRemote& Got)
{
	CHECK_EQ(Got.Status, 500);
	CHECK_EQ(Got.Body, FJsonDoc({{"error", {{"message", "the connection to the database was lost: whether this was done is not known"}, {"name", "connection_lost"}}}}));
}
