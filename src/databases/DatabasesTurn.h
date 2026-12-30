// Whose turn it is to make, copy, back up, bring back or remove the databases of a PostgreSQL user, and the piece of work it
// was taken for, which every server shows (ManagerState.h). One server has it at a time, whichever computer asks. It is a row
// of the manager's database, held with a lease: its holder renews it every few seconds, and once a holder that died stops,
// it is free again when the lease is up. A transaction pooler (PgBouncer) keeps it as it is, where a session's lock is lost.
// While its holder acts on a database by name it also holds a second row, which nobody takes the turn past.
#pragma once

#include "basics/Crypto.h"
#include "databases/ManagerState.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

namespace Strata::Databases
{

	// How often the holder of a turn renews it: well within the shortest lease.
	inline constexpr std::chrono::seconds TurnRenewed{10};

	// Another server has the turn; the words say for what.
	struct FTurnTaken : FError
	{
		FTurnTaken() = delete; // it says what is wrong
		using FError::FError;
		[[nodiscard]] const char* what() const noexcept override;
	};

	// The piece of work under way, or done last, as everybody sees it.
	struct FWorkState
	{
		std::string What{}, Name{}, Problem{}; // What is empty while there was none
		uint64_t Done = 0, Of = 0;
		bool bGoing = false;
		std::string Backup{}; // the file of the backup it made (ManagerState.h)
		std::string Under{};  // whose it is: what SHA-256 makes of the sealed master password of the server that does it
		bool bToStop = false; // somebody asked for it to stop, and it goes on until it notices
	};
	FWorkState ReadWork(FManagerState& State);
	// Asks the work under way to stop, whichever server does it, when it was begun under the same master password; false when
	// there is none, or it is a removal.
	bool StopWork(FManagerState& State, const std::string& Under);

	class FDatabasesTurn
	{
	public:
		// Takes it for a piece of work, for `LeaseLength` unless it is renewed. Throws FTurnTaken while another has it, at once:
		// what that one works on is said only when it was begun under the same master password (`Under`).
		FDatabasesTurn(FManagerState& InState, const std::string& What, const std::string& Name, std::chrono::seconds InLease, const std::string& Under = "");
		~FDatabasesTurn(); // gives it back as Finish() last said, unless another server has it
		FDatabasesTurn(const FDatabasesTurn&) = delete;
		FDatabasesTurn& operator=(const FDatabasesTurn&) = delete;
		FDatabasesTurn(FDatabasesTurn&&) = delete;
		FDatabasesTurn& operator=(FDatabasesTurn&&) = delete;

		// How far the work is (of `Of` bytes; 0 while that is not known). Throws when it is to stop: this server stops, it
		// lost the turn, or somebody asked for it (StopWork), which it throws for once: what is cleared away after that is not
		// stopped again.
		void Tell(uint64_t InDone, uint64_t InOf);
		// Tell(), to be given to what tells how far it is.
		FTellProgress Teller()
		{
			return [this](uint64_t InDone, uint64_t InOf)
			{ Tell(InDone, InOf); };
		}
		// Whether it is still this server's, the server is not stopping, and nobody asked for the work to stop.
		bool MayGoOn() const noexcept;
		// Does `Act` while the turn is surely this server's: nobody takes it before `Act` is done, however long this server
		// stood still before, and the lease is renewed meanwhile. Throws, and does nothing, when the turn is another's by now.
		// Whatever acts on a database by its name after a wait does so in here.
		void WhileHeld(const std::function<void()>& Act);
		// This server stops: the work is to end at the next Tell.
		void Stop() noexcept;
		// The work made this backup.
		void NoteBackup(const std::string& File);
		// The work ended, as `Problem` says (empty: it went well), and the turn is given back.
		void Finish(const std::string& Problem);

	private:
		// Says that the turn is still held, on a connection of its own; notes when it is not.
		void Renew(FManagerState::FConnection& Connection);

		FManagerState& State;
		const std::string Owner = Core::Crypto::Hex(Core::Crypto::RandomBytes(16));
		const std::chrono::seconds LeaseLength;
		std::string Ended = "the server stopped before it was done"; // what Finish() said last
		std::atomic<bool> bStopping{false}, bLost{false};
		std::atomic<bool> bUnwanted{false}, bToldSo{false}; // somebody asked for the work to stop; Tell() threw for it
		std::atomic<uint64_t> Done{0}, Of{0};
		std::chrono::steady_clock::time_point Written{}; // when how far it is was written last; long ago at first
		std::jthread Renewing{};                         // last: it uses all the others
	};

} // namespace Strata::Databases
