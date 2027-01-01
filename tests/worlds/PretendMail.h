// A mail server for the tests: it listens on this computer, takes letters as a real one does, and keeps them to be looked
// at. What it offers, whom it lets in and what it refuses is the test's to say.
#pragma once

#include "worlds/OfTest.h"

#include <basics/Text.h>

#include <mail/wire/Mime.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

struct evp_pkey_st; // OpenSSL's key

namespace Pretend
{
	// Sends exactly these pieces to a server on this computer, some time between them, and then either leaves or reads what
	// is answered: for requests no client would make.
	std::string SentAsWritten(int Port, const std::vector<std::string>& Pieces, std::chrono::milliseconds Between = {}, bool bLeaves = false);

	// Lets the server connect to this computer on every port, as no settings file can: pretended servers are inside. A test
	// of what is refused sets its own rule after its servers are made.
	void AllowPretendServers();

	// What a server shows to whoever wants an encrypted connection.
	struct FShown
	{
		std::string Certificate{}, Key{};
		std::shared_ptr<evp_pkey_st> OddKey = {}; // in place of Key, one that cannot be written down
		int Newest = 0;                           // the newest encryption it knows (TLS1_1_VERSION); 0: all that OpenSSL does
	};
	// A certificate signed by itself for these names.
	FShown ShownFor(const std::vector<std::string>& Names);
	// One for "localhost" that somebody signed whom nobody knows. `SignerAt`: the web address it names for the signer's own.
	FShown ShownSignedByAnother(const std::string& SignerAt = {});
	// One this computer trusts, as a thief of it could show it: without the key that belongs to it. None where no such one is kept.
	std::optional<FShown> ShownTrustedHere();

	// The server's end of one connection.
	class FTalk
	{
	public:
		FTalk() = default;
		virtual ~FTalk();
		FTalk(const FTalk&) = delete;
		FTalk& operator=(const FTalk&) = delete;
		FTalk(FTalk&&) = delete;
		FTalk& operator=(FTalk&&) = delete;
		virtual bool ReadLine(std::string& Out) = 0; // false: the other end has gone
		virtual std::string ReadBytes(size_t Count) = 0;
		virtual void Write(const std::string& Text) = 0;
		virtual void Encrypt() = 0;
		virtual bool Wait(int Milliseconds) = 0;                 // whether the other end says something in this time
		[[nodiscard]] virtual std::string AskedName() const = 0; // the server the other end wants, as it says when it encrypts
		[[nodiscard]] virtual bool SaidItEnds() const = 0;       // whether the other end ended the encryption, as it has to, and did not just go
	};

	// Connects to a server at a numeric address and has `Say` talk to it; the connection ends with that. False: nobody answers there.
	bool TalkTo(const std::string& Address, int Port, const std::function<void(FTalk&)>& Say);

	// Every line a pretended server was told, for a test to look at.
	class FHeardLines
	{
	public:
		FHeardLines() = default;
		FHeardLines(const FHeardLines&) = delete;
		FHeardLines& operator=(const FHeardLines&) = delete;
		FHeardLines(FHeardLines&&) = delete;
		FHeardLines& operator=(FHeardLines&&) = delete;
		~FHeardLines() = default;

		// The next line the other end says, kept; false when it has gone.
		bool Hear(FTalk& Talk, std::string& Line);
		std::vector<std::string> All() const;

	private:
		mutable std::mutex Mutex{};
		std::vector<std::string> Lines{};
	};

	// How many things this process holds open, connections among them.
	int OpenHandles();
	// Whether another program could listen on this port of 127.0.0.1 as well, asking to share it the way programs may.
	bool CanListenBeside(int Port);

	// A port of this computer where nobody listens, and which nobody else gets while this is there: whoever connects to
	// it is refused. (A port a server has just left may be another test's the next moment, when many run at once.)
	class FNobody
	{
	public:
		FNobody() noexcept(false);
		~FNobody();
		FNobody(const FNobody&) = delete;
		FNobody(FNobody&&) = delete;
		FNobody& operator=(const FNobody&) = delete;
		FNobody& operator=(FNobody&&) = delete;

		int Port = 0;

	private:
		struct FState;
		std::unique_ptr<FState> State;
	};

	// Listens on a free port until it goes out of scope, and gives each connection to `Serve`, one after the other, or with
	// bTogether each at once on a thread of its own (a `Serve` then ends by itself once it is told to, before the listener goes).
	// Making one lets the server connect to pretended servers (AllowPretendServers).
	class FListener
	{
	public:
		FListener(bool bTls, std::function<void(FTalk&)> InServe, std::string InAddress = "127.0.0.1", const std::optional<FShown>& Shown = {}, bool bTogether = false);
		~FListener();
		FListener(const FListener&) = delete;
		FListener(FListener&&) = delete;
		FListener& operator=(const FListener&) = delete;
		FListener& operator=(FListener&&) = delete;

		std::string Address; // one of this computer's own that no other reaches
		int Port = 0;
		std::string Certificate{}; // what it shows: its own, for "localhost" and 127.0.0.1, where nothing else was said

	private:
		struct FState;
		std::unique_ptr<FState> State;
		std::thread Thread{};
	};

	struct FTaken
	{
		std::string From{}, To{}, Raw{};
		bool bLetters = false; // whether it was said that an address holds letters beyond ASCII
		[[nodiscard]] Mail::Wire::FLetter Letter() const
		{
			return Mail::Wire::Parse(Raw);
		}
	};

	// Takes letters (SMTP).
	class FPostOffice
	{
	public:
		enum class ESafety : uint8_t
		{
			None,
			StartTls,
			Tls
		};
		explicit FPostOffice(ESafety InSafety = ESafety::Tls, const std::string& Address = "127.0.0.1", const std::optional<FShown>& Shown = {}) noexcept(false);
		FPostOffice(const FPostOffice&) = delete;
		FPostOffice& operator=(const FPostOffice&) = delete;
		FPostOffice(FPostOffice&&) = delete;
		FPostOffice& operator=(FPostOffice&&) = delete;
		~FPostOffice() = default;

		// What it wants and how it answers; set while it waits for what a client says next.
		std::string User{}, Password{}, Token{};         // empty: lets anybody in, and nobody has to say who they are
		std::string Offers = "AUTH PLAIN LOGIN XOAUTH2"; // what it says it can; it takes a password in no other way
		std::string OffersOpen = "STARTTLS";             // the same before the connection is encrypted, where that comes later
		std::string Unknown{};                           // an address it refuses for good
		std::string Hello = "220 pretend mail server";
		std::string Verdict = "250 taken";         // what it says to a letter it has read
		std::map<std::string, std::string> Says{}; // what it answers in place of its own, by how a command begins
		std::atomic<bool> bAsksWhy = true;         // of a permission it does not take: first a question, as Google's does
		std::atomic<bool> bBusy = false;           // takes nothing now
		std::atomic<bool> bHangsUp = false;        // takes the letter, and goes before it says so
		std::string Injected{};                    // what somebody in between adds to the answer to STARTTLS
		std::function<void()> WhileTaken{};        // what happens elsewhere while it takes a letter

		std::vector<FTaken> Taken() const;
		// The last letter it took; a test that has none ends there, in words.
		FTaken LastTaken() const;
		// Every line it was told, but the letters'.
		std::vector<std::string> Heard() const
		{
			return Lines.All();
		}
		int Connections() const noexcept
		{
			return Count;
		}
		int Port() const noexcept
		{
			return Listener->Port;
		}
		const std::string& Address() const noexcept
		{
			return Listener->Address;
		}
		const std::string& Certificate() const noexcept
		{
			return Listener->Certificate;
		}

	private:
		ESafety Safety;
		mutable std::mutex Mutex{};
		std::vector<FTaken> Letters{};
		FHeardLines Lines{};
		std::atomic<int> Count = 0;
		std::unique_ptr<FListener> Listener{}; // the last, so that it stops first

		void Serve(FTalk& Talk);
		std::string LetIn(FTalk& Talk, const std::string& Line);
		std::string Begin(const std::string& Line, bool bIn, FTaken& Now) const;
		void Take(FTalk& Talk, FTaken& Now);
	};

	// A provider one signs in at (OAuth 2): its sign-in page is played by the test, which knows what the page would be asked.
	class FProvider
	{
	public:
		FProvider() noexcept(false);
		FProvider(const FProvider&) = delete;
		FProvider& operator=(const FProvider&) = delete;
		FProvider(FProvider&&) = delete;
		FProvider& operator=(FProvider&&) = delete;
		~FProvider() = default;
		std::string Code = "the-code", Refresh = "the-refresh", Access = "the-access"; // what it gives and takes
		std::string Address = "sal@own.example";                                       // who signs in
		std::string Trouble{};                                                         // an error it answers with
		std::string Claims{};                                                          // what it says of who signs in, as JSON, instead of the address
		std::string WholeAnswer{};                                                     // all it says, whatever it is asked
		std::string Status = "200 OK";                                                 // and how it gives that
		std::atomic<int> Lasts = 3600;                                                 // the seconds a permission is good for
		std::atomic<bool> bGivesNewEachTime = false;                                   // with each permission a new word to ask for the next, and the one before is taken no more
		std::function<void()> WhileAsked{};                                            // what happens elsewhere before it answers
		// The forms it was sent, as they came.
		std::vector<std::string> Asked() const;
		std::string TokenUrl() const
		{
			return "https://" + Listener->Address + ":" + std::to_string(Listener->Port) + "/token";
		}
		const std::string& Certificate() const noexcept
		{
			return Listener->Certificate;
		}

	private:
		mutable std::mutex Mutex{};
		std::vector<std::string> Forms{};
		std::unique_ptr<FListener> Listener{}; // the last, so that it stops first
		void Serve(FTalk& Talk);
		std::string Answer(const std::string& Form);
	};

	// A mailbox to fetch letters from (IMAP).
	class FMailbox
	{
	public:
		explicit FMailbox(FPostOffice::ESafety InSafety = FPostOffice::ESafety::Tls, const std::string& Address = "127.0.0.1") noexcept(false);
		FMailbox(const FMailbox&) = delete;
		FMailbox& operator=(const FMailbox&) = delete;
		FMailbox(FMailbox&&) = delete;
		FMailbox& operator=(FMailbox&&) = delete;
		~FMailbox() = default;

		std::string User = "in", Password = "secret", Token{}; // whom it lets in
		std::string Offers = "IDLE";                           // what it says it can
		std::optional<std::string> OffersWithin{};             // the same to somebody who is let in, where that is something else
		std::map<std::string, std::string> Says{};             // what it answers in place of its own, by how a command begins; "%" is the command's name
		std::string BeforeListening{};                         // what it says before it begins to listen
		std::atomic<uint32_t> Edition = 7;
		std::atomic<size_t> LieAboutSize = 0; // the length it says every letter has
		std::atomic<size_t> SaidSize = 0;     // the size it gives for every letter when asked what there is
		std::atomic<uint32_t> Gone = 0;       // the letter somebody deletes before it is fetched
		std::atomic<uint32_t> BreaksAt = 0;   // the letter at which the connection breaks
		// What it does, or what happens elsewhere, when it is asked for a letter and before it gives it.
		std::function<void(FTalk&)> WhileFetched{};

		// A letter comes in. Gives its number.
		uint32_t Put(const std::string& Raw);
		void Remove(uint32_t Number);
		// The numbers of those marked as read.
		std::vector<uint32_t> Read() const;
		// Every line it was told.
		std::vector<std::string> Heard() const
		{
			return Lines.All();
		}
		int Connections() const noexcept
		{
			return Count;
		}
		// How often somebody began to listen for letters to come.
		int Listened() const noexcept
		{
			return Listening;
		}
		int Port() const noexcept
		{
			return Listener->Port;
		}
		const std::string& Certificate() const noexcept
		{
			return Listener->Certificate;
		}

	private:
		struct FKept
		{
			uint32_t Number = 0;
			std::string Raw;
			bool bRead = false;
		};
		FPostOffice::ESafety Safety;
		mutable std::mutex Mutex{};
		std::vector<FKept> Letters{};
		FHeardLines Lines{};
		uint32_t Next = 1;
		std::atomic<int> Count = 0, Listening = 0;
		std::unique_ptr<FListener> Listener{}; // the last, so that it stops first

		void Serve(FTalk& Talk);
		bool LetIn(FTalk& Talk, const std::string& Command);
		std::string Opened();
		std::string Fetched(const std::string& Command);
		void MarkRead(uint32_t Number);
		void Idle(FTalk& Talk);
	};

} // namespace Pretend
