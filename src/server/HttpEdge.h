// Where requests come in from the network: which are read at all, for how long, and how answers go out. What may be done
// with one that is let in is not decided here but by Handle() (Strata/Server.h).
#pragma once
#include "Strata/Server.h"

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace httplib
{
	class Server;
}

namespace Strata::Core
{
	class FServedCertificate;
}

namespace Strata::Server
{
	// A port the server listens on is its own: one another program listens on is refused, never shared.
	void ListenAloneOn(httplib::Server& Http);

	// Whether an address is this computer's own, which no other can reach.
	bool IsLocalAddress(const std::string& Address);

	// Who a request came from, when it came through proxies (371). `From` is the address that connected; only when it is
	// one of `Trusted` is `ForwardedFor` (X-Forwarded-For, each proxy adding the address it was reached from) read, from
	// its end: the first address there that is not a trusted proxy is the visitor's. Anything else, or anything that is
	// not an address, leaves `From`: what a visitor writes in the header themselves is never taken.
	std::string AddressBehind(const std::string& From, const std::string& ForwardedFor, const std::vector<std::string>& Trusted);

	// Whether whoever sent the request this thread answers has closed the connection meanwhile, encrypted or not. False for a
	// request that did not come over the network, as in tests, and while it cannot be told.
	// Behind the front door of many databases the sender is the front door, which keeps its connection to this server
	// open until the answer comes, whatever the browser did: there a browser that went is not seen (ROADMAP 428).
	bool HasAskerGone();

	// Where the manager of many databases is asked (src/databases/DatabaseManager.h), and where a backup is sent to it in pieces.
	inline constexpr const char* DatabasesPath = "/api/databases";
	inline constexpr const char* BackupPiecesPath = "/api/databases/upload/";
	// Among the headers of a request that is let in: "1" when it says itself that another server passed it on.
	inline constexpr const char* PassedOn = "Passed-On";
	// A path as a request line writes it again: '%', '?' and '#' that are part of it as %25, %3F and %23, so that what reads
	// the line finds the same path, and nothing of it taken for a query or a fragment; a space, a control byte and DEL as
	// %XX too, as a request line holds none.
	std::string PathAsSent(std::string_view Path);

	// Who answers the requests that are let in: this server itself, or the one of the database a request is for (src/databases).
	class IAnswers
	{
	public:
		virtual ~IAnswers() = default;
		// Whether there is anything at the address a request was sent to, the client's pages included.
		virtual bool IsThere(const FHeaders& In) = 0;
		// Whether the request's login or key is somebody's: a large body is read from nobody else.
		virtual bool IsKnown(const std::string& Path, const FHeaders& In) = 0;
		virtual FReply Answer(const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In) = 0;
	};
	// This server, with the database it has open.
	std::shared_ptr<IAnswers> AnswersOfThisServer();

	// What a server behind a front door and that door say to each other, among the headers of a request and of its answer.
	namespace Behind
	{
		inline constexpr const char* Secret = "Front-Secret";        // that a request comes from the front door
		inline constexpr const char* AsksWhether = "Front-Known";    // "1": whether the sender is known (204) or not (401) is all that is asked
		inline constexpr const char* FileSize = "Front-File-Size";   // the answer is a file this long, and its bytes are asked for a piece at a time:
		inline constexpr const char* FileAt = "Front-File-At";       // from this byte on
		inline constexpr uint64_t FilePiece = uint64_t(1024) * 1024; // and so many at the most
	} // namespace Behind

	struct FEdgeSetup
	{
		const Core::FServedCertificate* Certificate = nullptr; // what connections are encrypted with; none: they are not, and only this computer is answered
		std::shared_ptr<IAnswers> Answers;
		std::string Secret;                      // set: a server behind a front door, which answers nobody who does not say it, and believes whoever does
		std::function<void()> TakeUpGiven;       // called once a certificate was given on the Settings screen of this server, which shows it from then on
		std::vector<std::string> TrustedProxies; // addresses of the proxies trusted to say who a request came from (AddressBehind)
	};
	// Everything the server does with a request, until it is answered and after.
	void SetUpAnswers(httplib::Server& Http, const FEdgeSetup& Setup);

	// For tests: how long a body that is not large may take to arrive, in place of 20 seconds.
	void SetSmallBodyTime(std::chrono::milliseconds Time);
} // namespace Strata::Server
