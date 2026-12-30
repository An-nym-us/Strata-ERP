// A connection to another server, for mail and for Redis: encrypted, and only with the server it says it is.
// The encryption and the checking of certificates are OpenSSL's. Built into the host and into the mail app, which knows it
// under its own names (apps/mail/wire/Connection.h).
#pragma once

#include "OutgoingRule.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

struct ssl_ctx_st; // OpenSSL's
struct x509_store_st;

namespace Strata::Network
{

	// Text in another character set as UTF-8. An unknown set is read as Windows' western one. What a server says is written
	// down for people this way, whatever bytes it sent.
	std::string ToUtf8(std::string_view Bytes, const std::string& CharacterSet);

	// What became of an attempt that did not work.
	enum class ETrouble : uint8_t
	{
		Later,   // the server is away or busy: try again after a while
		ForGood, // it was refused: the same again would be refused again
		Unsure,  // it was handed over, and the connection broke before the server said so: it may have arrived
		Login    // the name or the password is wrong, or the permission was withdrawn
	};

	class FWireError : public std::runtime_error
	{
	public:
		// `What` may hold what a server said. It is kept as text, whatever bytes those were: it is written down for people.
		FWireError(ETrouble InTrouble, const std::string& What);
		FWireError(ETrouble InTrouble, const std::string& What, const std::string& InReason);

		[[nodiscard]] ETrouble Trouble() const noexcept
		{
			return Kind;
		}
		[[nodiscard]] const char* what() const noexcept override;
		// What whoever runs the server is told, where people are told less: why no connection could be made. Else what() again.
		[[nodiscard]] const std::string& Reason() const noexcept
		{
			return *Told;
		}

	private:
		ETrouble Kind;
		std::shared_ptr<const std::string> Told; // shared: an error is copied while it is thrown, and that copy must not fail
	};

	// All a person is told of a connection that could not be made, whatever the reason: a name nobody has, an address the
	// server does not connect to (OutgoingRule.h), a port nobody answers on, an encryption that failed. The same words for
	// each, so that nobody learns from Strata what there is in the network it runs in (ROADMAP 460), and where the reason is.
	inline constexpr const char* NoConnection = "Could not connect to the server. Why is in the server's log, for whoever runs it.";
	// Writes to the server's log, on one line, why nothing came of a connection.
	void NoteInLog(const std::string& Host, int Port, const std::string& Why);
	// Ends an attempt to connect: writes `Why` to the log, for whoever runs the server, and throws an FWireError that says
	// NoConnection and keeps `Why` as its Reason.
	[[noreturn]] void FailToConnect(ETrouble Trouble, const std::string& Host, int Port, const std::string& Why);

	enum class ESafety : uint8_t
	{
		None,     // nothing is encrypted: no password is sent this way, but to this computer itself
		StartTls, // the connection begins open and is encrypted before anything is said on it
		Tls       // encrypted from the first byte
	};

	struct FServerAddress
	{
		std::string Host{};
		int Port = 0;
		ESafety Safety = ESafety::Tls;
		std::string Certificate = {}; // of a server that signs its own, as PEM: trusted for this connection
		// How long the server may take over one answer. Everything up to the end of the login has twice that together, so that
		// one slow answer fits, and a server that says a little now and then does not hold whoever waits for it.
		std::chrono::milliseconds Patience = std::chrono::seconds(30);
		// Where a connection may go: as the settings file of this server says for the addresses people name, unless said
		// otherwise. An app has the host's rule from the model ir.outgoing; left as it is there, nothing inside is connected to.
		FOutgoingRule Rule = RuleOfTheSettings();
	};

	// Has an OpenSSL context another library connects with judge certificates as FConnection does: by what this computer
	// trusts, Windows itself included, and nothing a certificate names is fetched (ROADMAP 461). On Windows that library is not
	// to add the system's roots by itself (httplib: enable_system_ca(false)); elsewhere it does.
	void JudgeAsThisComputer(ssl_ctx_st* Context) noexcept;
	// What is done with a root that Windows trusts for servers only up to some date.
	enum class ELimitedRoots : uint8_t
	{
		LeaveOut, // Windows is asked about what it signed (JudgeAsThisComputer)
		TakeToo   // where nobody can be asked: the date is then not looked at
	};
	// Adds the roots this computer trusts for servers. One that cannot be read is not trusted.
	void AddRootsOfThisComputer(x509_store_st* Trusted, ELimitedRoots Limited) noexcept;
#ifdef _WIN32
	// The same of one store of Windows' (HCERTSTORE).
	void AddRootsForServers(void* Store, x509_store_st* Trusted, ELimitedRoots Limited) noexcept;
#endif

	// What whoever runs the server does about a certificate this computer cannot judge, for the log.
	inline constexpr const char* MissingRootRemedy = " If its signer is one everybody knows, this computer has not got that root certificate yet: install it here, or give it under Certificate beside the server's address.";

	class FConnection
	{
	public:
		// Connects to an address its rule allows, and encrypts at once where the address says Tls. Throws an FWireError, as
		// all of the rest does: NoConnection when it could not connect, not sooner than the rule says.
		explicit FConnection(FServerAddress InAddress);
		~FConnection();
		FConnection(const FConnection&) = delete;
		FConnection& operator=(const FConnection&) = delete;
		FConnection(FConnection&&) = delete;
		FConnection& operator=(FConnection&&) = delete;

		// Encrypts a connection that began open (StartTls). What came before it, unencrypted, is refused and not read on.
		void Encrypt();
		[[nodiscard]] bool IsEncrypted() const noexcept;
		// Whether a password may be sent: nobody on the way can read it, the connection being encrypted or to this computer itself.
		[[nodiscard]] bool IsPrivate() const noexcept;
		// The server has let us in: the time for connecting is over with that, and only each answer has its own from now on.
		void KeepOpen() noexcept;

		void Write(std::string_view Text);
		// The same, and whether it was sent: false when the connection broke.
		bool TryWrite(std::string_view Text);
		// One line without its end. A server that sends one longer than `Most` is not listened to.
		std::string ReadLine(size_t Most = 65536);
		std::string ReadBytes(size_t Count);
		// Waits until the server says something, this long at the most.
		bool Wait(std::chrono::milliseconds Most);
		// From now on the server has until this moment to send what is read: after it, it is not waited for any more.
		void ReadUntil(std::chrono::steady_clock::time_point Moment) noexcept;

	private:
		struct FSocket;
		std::unique_ptr<FSocket> Socket;
		FServerAddress Address;
		std::string Came{}; // read from the connection and not asked for yet
		// As much as is encrypted in one piece at the most: none of it stays behind in OpenSSL, where Wait would not see it.
		// Kept here, not on the stack of each read.
		static constexpr size_t PieceSize = 16384;
		std::vector<char> Piece = std::vector<char>(PieceSize);
		std::chrono::steady_clock::time_point Deadline = (std::chrono::steady_clock::time_point::max)(); // in brackets: windows.h may have made max a macro
		std::chrono::steady_clock::time_point EntryEnds{};                                               // when connecting and logging in is given up
		void ReadMore();
	};

} // namespace Strata::Network
