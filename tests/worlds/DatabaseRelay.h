// Connections to PostgreSQL that break where a test wants them to, or cannot be made.
#pragma once

#include "Harness.h"
#include "worlds/PretendMail.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

// Where a connection to PostgreSQL breaks: once an INSERT was carried out, or a question (a SELECT), whose answer does not arrive, or
// as the rows of a COPY are sent, which do not; as a COMMIT is sent, which does not arrive, or once it was done, and its answer does
// not.
enum class EBreak : uint8_t
{
	Nowhere,
	InStatement,
	InQuestion,
	InCopy,
	BeforeCommit,
	AfterCommit
};

// Stands between the server and PostgreSQL for the storages opened while it is there: passes everything on both ways, and cuts one
// connection at both ends where it is told to. It stands before the test's world.
class FDatabaseRelay
{
public:
	FDatabaseRelay() noexcept(false);
	~FDatabaseRelay();
	FDatabaseRelay(const FDatabaseRelay&) = delete;
	FDatabaseRelay& operator=(const FDatabaseRelay&) = delete;
	FDatabaseRelay(FDatabaseRelay&&) = delete;
	FDatabaseRelay& operator=(FDatabaseRelay&&) = delete;

	// The next of these statements, on whichever connection, breaks it there.
	void BreakNext(EBreak Where) noexcept;
	// PostgreSQL goes away, with every connection to it, and each new one ends before a word is said; or it is back.
	void BeAway(bool bNow);

private:
	// Passes on what one end says, all that is there at once, until either end has gone or the connection is cut. Both ways of a
	// connection share `bOver` and `bCommits`: a COMMIT was passed on whose answer is not.
	void PassOn(Pretend::FTalk& From, Pretend::FTalk& To, std::atomic<bool>& bOver, std::atomic<bool>& bCommits, bool bAsks);
	// Whether the connection ends before this message of the server's (`bAsks`) or of PostgreSQL's is passed on.
	bool IsCut(const std::string& Message, std::atomic<bool>& bCommits, bool bAsks) noexcept;
	void Serve(Pretend::FTalk& Server, const std::string& Address, int Port);

	std::string OfAllTests; // the settings the other tests go on with
	std::atomic<EBreak> Break = EBreak::Nowhere;
	std::atomic<bool> bStop = false;
	std::atomic<bool> bAway = false;
	std::atomic<int> Connections = 0;
	std::unique_ptr<Pretend::FListener> Listener{}; // the last, so that it stops first
};

// What is answered where the connection to the database broke: not that nothing was done, and nothing of PostgreSQL's words.
void CheckLost(const FRemote& Got);
