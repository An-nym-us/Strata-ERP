// Fetching letters from a mailbox. See Imap.h.
#include "Imap.h"
#include "Connection.h"
#include "Smtp.h"

#include "Mime.h"
#include "Strata/Sdk.h"

#include <Strata/sdk/SdkLetters.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace Mail::Wire
{
	namespace
	{

		constexpr int MostAnswers = 200000;

		std::optional<uint64_t> NumberAt(std::string_view Text, size_t At)
		{
			uint64_t Out = 0;
			return Strata::ReadNumber(Text.substr(std::min(At, Text.size())), Out).Error == std::errc() ? std::optional(Out) : std::nullopt;
		}

		// The number of a letter, which IMAP keeps in 32 bits. One past them is refused: cut to them it would be the number of
		// another letter.
		uint32_t InThirtyTwoBits(uint64_t Said)
		{
			if (!std::in_range<uint32_t>(Said))
			{
				throw FWireError(ETrouble::ForGood, "The mailbox gave a number larger than mailboxes have.");
			}
			return Strata::NumberAs<uint32_t>(Said);
		}

		// The number after a word in an answer: "UID 12".
		std::optional<uint64_t> NumberAfter(const std::string& Words, std::string_view Word)
		{
			const std::string Upper = Strata::Ascii::Upper(Words);
			const size_t Found = Upper.find(Word);
			return Found == std::string::npos ? std::nullopt : NumberAt(Words, Found + Word.size());
		}

		// The length of the text a line ends with: "... {120}". None when it ends with no text.
		std::optional<size_t> TextLength(const std::string& Line)
		{
			const size_t Open = Line.ends_with('}') ? Line.rfind('{') : std::string::npos;
			const std::optional<uint64_t> Length = Open == std::string::npos ? std::nullopt : NumberAt(Line, Open + 1);
			return Length ? std::optional(Strata::NumberAs<size_t>(*Length)) : std::nullopt;
		}

		// A name or a password between quotes. One with a line end in it could say a command of its own.
		std::string Quoted(const std::string& Text)
		{
			if (!IsPlain(Text))
			{
				throw FWireError(ETrouble::Login, "This mail server takes plain letters only in a name or a password.");
			}
			std::string Out = "\"";
			for (const char One : Text)
			{
				Out += One == '"' || One == '\\' ? "\\" : "";
				Out += One;
			}
			return Out + "\"";
		}

	} // namespace

	FImap::FImap(const FServerAddress& Address, const FLogin& Login)
		: Connection(Address)
	{
		BeginAnswer();
		if (!Read().Words.starts_with("* OK"))
		{
			throw FWireError(ETrouble::Later, "The mailbox cannot be opened now.");
		}
		if (Address.Safety == ESafety::StartTls)
		{
			Ask("STARTTLS");
			Connection.Encrypt();
		}
		LearnOffers();
		LogIn(Login);
		LearnOffers(); // more may be offered to somebody who is let in
		OpenInbox();
		Connection.KeepOpen();
	}

	FImap::~FImap()
	{
		SayGoodbye(Connection, Listening.empty() ? "bye LOGOUT\r\n" : "DONE\r\nbye LOGOUT\r\n");
	}

	void FImap::BeginAnswer() noexcept
	{
		Room = CommandBytes;
		Connection.ReadUntil(std::chrono::steady_clock::now() + CommandTime);
	}

	void FImap::Spend(size_t Bytes)
	{
		if (Bytes > Room)
		{
			throw FWireError(ETrouble::ForGood, "The mailbox sent more than a letter can be.");
		}
		Room -= Bytes;
	}

	// All it says to one command comes out of one count of bytes, its lines and their ends too.
	// An answer's parts are as long as the server says, and the server is not trusted with more than that limit.
	FImap::FAnswer FImap::Read()
	{
		FAnswer Out;
		for (;;)
		{
			const std::string Line = Connection.ReadLine(size_t{4} << 20U);
			const std::optional<size_t> Length = TextLength(Line);
			Spend(Line.size() + 2);
			if (!Length)
			{
				Out.Words += Line;
				return Out;
			}
			Spend(*Length);
			Out.Words += Line.substr(0, Line.rfind('{')) + "{}";
			Out.Texts.push_back(Connection.ReadBytes(*Length));
		}
	}

	std::string FImap::Say(const std::string& Command)
	{
		const std::string Name = "s" + std::to_string(++Asked);
		Connection.Write(Name + " " + Command + "\r\n");
		return Name;
	}

	std::vector<FImap::FAnswer> FImap::Ask(const std::string& Command, ETrouble Refused)
	{
		return Finish(Say(Command), Refused);
	}

	std::vector<FImap::FAnswer> FImap::Finish(const std::string& Name, ETrouble Refused)
	{
		std::vector<FAnswer> Out;
		BeginAnswer();
		for (int Count = 0; Count < MostAnswers; ++Count)
		{
			FAnswer One = Read();
			if (One.Words.starts_with(Name + " "))
			{
				const std::string End = One.Words.substr(Name.size() + 1);
				if (!Strata::Ascii::Upper(End).starts_with("OK"))
				{
					// The words about a login are not passed on: they may repeat the password they answer, in whatever writing (719).
					throw FWireError(Strata::HasPart(Strata::Ascii::Upper(End), "[UNAVAILABLE]") ? ETrouble::Later : Refused, Refused == ETrouble::Login ? "The mailbox did not let Strata in." : "The mailbox said: " + End);
				}
				Out.push_back({.Words = End, .Texts = {}});
				return Out;
			}
			if (One.Words.starts_with("+"))
			{ // it asks for more where there is no more: an empty line lets it say what is wrong
				Connection.Write("\r\n");
			}
			else
			{
				Out.push_back(std::move(One));
			}
		}
		throw FWireError(ETrouble::ForGood, "What answers there is no mailbox.");
	}

	void FImap::LearnOffers()
	{
		Offers.clear();
		for (const FAnswer& One : Ask("CAPABILITY"))
		{
			const std::string Words = Strata::Ascii::Upper(One.Words);
			for (size_t At = 0; Words.starts_with("* CAPABILITY") && At < Words.size();)
			{
				const size_t End = std::min(Words.find(' ', At), Words.size());
				Offers.insert(Words.substr(At, End - At));
				At = End + 1;
			}
		}
	}

	// A password is only ever sent on a connection nobody else can read.
	void FImap::LogIn(const FLogin& Login)
	{
		if (!Connection.IsPrivate())
		{
			throw FWireError(ETrouble::ForGood, "A password is not sent over a connection that is not encrypted. Choose TLS or STARTTLS for this server.");
		}
		if (!Login.Token.empty())
		{
			Ask("AUTHENTICATE XOAUTH2 " + PermissionText(Login), ETrouble::Login);
		}
		else if (Offers.contains("LOGINDISABLED"))
		{
			// one that would encrypt the connection says no only until it is
			throw FWireError(ETrouble::Login, Offers.contains("STARTTLS") ? "This mailbox takes no password while the connection is not encrypted. Choose TLS or STARTTLS for this server." : "This mailbox takes no password. Sign in with the provider instead.");
		}
		else
		{
			Ask("LOGIN " + Quoted(Login.User) + " " + Quoted(Login.Password), ETrouble::Login);
		}
	}

	void FImap::OpenInbox()
	{
		for (const FAnswer& One : Ask("SELECT INBOX"))
		{
			// Only compared with what it was the last time: a server that gives one past 32 bits is read all the same.
			Edition = Strata::NumberCutTo<uint32_t>(NumberAfter(One.Words, "[UIDVALIDITY ").value_or(Edition));
			Next = InThirtyTwoBits(NumberAfter(One.Words, "[UIDNEXT ").value_or(Next));
		}
	}

	std::vector<FImap::FWaiting> FImap::From(uint64_t Number)
	{
		std::vector<FWaiting> Out;
		for (const FAnswer& One : Ask("UID FETCH " + std::to_string(Number) + ":* (UID RFC822.SIZE)"))
		{
			const std::optional<uint64_t> Uid = NumberAfter(One.Words, "UID ");
			const std::optional<uint64_t> Bytes = NumberAfter(One.Words, "RFC822.SIZE ");
			if (One.Words.starts_with("* ") && Bytes && Uid && *Uid >= Number) // asked for what is past the last letter, a server gives the last one
			{
				Out.push_back({.Number = InThirtyTwoBits(*Uid), .Bytes = Strata::NumberAs<size_t>(*Bytes)});
			}
		}
		std::ranges::stable_sort(Out, {}, &FWaiting::Number);
		return Out;
	}

	std::string FImap::Fetch(uint32_t Number, bool bHeadOnly)
	{
		for (FAnswer& One : Ask("UID FETCH " + std::to_string(Number) + (bHeadOnly ? " (UID BODY.PEEK[HEADER])" : " (UID BODY.PEEK[])")))
		{
			if (!One.Texts.empty() && NumberAfter(One.Words, "UID ") == Number)
			{
				return std::move(One.Texts.front());
			}
		}
		return {}; // somebody deleted it meanwhile
	}

	void FImap::MarkRead(uint32_t Number)
	{
		Ask("UID STORE " + std::to_string(Number) + " +FLAGS.SILENT (\\Seen)");
	}

	bool FImap::CanListen() const
	{
		return Offers.contains("IDLE");
	}

	void FImap::BeginListening()
	{
		Listening = Say("IDLE");
		bNews = false;
		BeginAnswer();
		for (FAnswer One = Read(); !One.Words.starts_with("+"); One = Read())
		{
			if (One.Words.starts_with(Listening + " "))
			{
				throw FWireError(ETrouble::ForGood, "The mailbox said: " + One.Words);
			}
			bNews = true; // something came in just before
		}
	}

	bool FImap::Hears(std::chrono::milliseconds Most)
	{
		bNews = bNews || Connection.Wait(Most);
		return bNews;
	}

	void FImap::EndListening()
	{
		Connection.Write("DONE\r\n");
		Finish(std::exchange(Listening, {}), ETrouble::Later);
	}

} // namespace Mail::Wire
