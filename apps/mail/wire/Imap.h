// Fetching letters from a mailbox (IMAP, RFC 3501 and 2177), as a mail program does. Letters are only read: nothing in the
// mailbox is moved or deleted, and one that was taken is marked as read.
#pragma once

#include "Smtp.h"

#include <chrono>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace Mail::Wire
{

	class FImap
	{
	public:
		// Connects, logs in and opens the inbox. Throws an FWireError, as all of the rest does.
		FImap(const FServerAddress& Address, const FLogin& Login);
		~FImap();
		FImap(const FImap&) = delete;
		FImap(FImap&&) = delete;
		FImap& operator=(const FImap&) = delete;
		FImap& operator=(FImap&&) = delete;

		// Each letter has a number that stays its own for as long as `Edition` is the same; a later one has a higher number.
		uint32_t Edition = 0;
		uint32_t Next = 1; // the number the next letter gets
		// What the server is given for one command: so many bytes of answer, and so much time. One that takes more of either
		// is not listened to any more.
		size_t CommandBytes = size_t{64} << 20U;
		std::chrono::milliseconds CommandTime = std::chrono::minutes(10);

		struct FWaiting
		{
			uint32_t Number = 0;
			size_t Bytes = 0;
		};
		// The letters from this number on, the oldest first.
		std::vector<FWaiting> From(uint64_t Number);
		// A letter as it came; or only what stands above its text.
		std::string Fetch(uint32_t Number, bool bHeadOnly = false);
		void MarkRead(uint32_t Number);

		// Whether the server says by itself when a letter comes.
		[[nodiscard]] bool CanListen() const;
		// Between these two the server tells of what happens in the mailbox, and nothing else is asked of it.
		void BeginListening();
		void EndListening();
		// Whether something has happened there, or does within this time.
		bool Hears(std::chrono::milliseconds Most);

	private:
		// One answer of the server: its words, and the texts it sent by their length, each standing in the words as "{}".
		struct FAnswer
		{
			std::string Words{};
			std::vector<std::string> Texts{};
		};

		FConnection Connection;
		std::set<std::string> Offers{};
		std::string Listening{}; // the name of the command that listens, while it does
		bool bNews = false;
		int Asked = 0;   // how many commands were sent: each has a name of its own
		size_t Room = 0; // how many bytes the server may still send to the command it is answering

		// From now on the server answers something new: it has all the bytes and all the time of one command for it.
		void BeginAnswer() noexcept;
		// Takes what the server sent from what it may still send. Throws when that is more.
		void Spend(size_t Bytes);
		FAnswer Read();
		std::string Say(const std::string& Command);
		// Sends a command and reads until its end. Gives what came before; throws unless it ended well.
		std::vector<FAnswer> Ask(const std::string& Command, ETrouble Refused = ETrouble::ForGood);
		std::vector<FAnswer> Finish(const std::string& Name, ETrouble Refused);
		void LearnOffers();
		void LogIn(const FLogin& Login);
		void OpenInbox();
	};

} // namespace Mail::Wire
