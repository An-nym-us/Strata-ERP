// Where requests come in from the network: which are read at all, for how long, and how answers go out. What may be done
// with one that is let in is not decided here but by Handle() (Strata/Server.h).
#pragma once
#include "Strata/Server.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace httplib
{
	class Server;
} // namespace httplib

namespace Strata::Core
{
	class FFairTurns;
	class FServedCertificate;
} // namespace Strata::Core

namespace Strata::Server
{
	// A port the server listens on is its own: one another program listens on is refused, never shared.
	void ListenAloneOn(httplib::Server& Http);
	// Takes the port it is to listen on, any free one for 0, and gives which that is; -1 when it cannot be had.
	int TakePort(httplib::Server& Http, const std::string& Address, int Port);

	// Whether an address is this computer's own, which no other can reach.
	bool IsLocalAddress(const std::string& Address) noexcept;

	// Who a request came from, when it came through proxies (371). `From` is the address that connected; only when it is
	// one of `Trusted` is `ForwardedFor` (X-Forwarded-For, each proxy adding the address it was reached from) read, from
	// its end: the first address there that is not a trusted proxy is the visitor's. Anything else, or anything that is
	// not an address, leaves `From`: what a visitor writes in the header themselves is never taken.
	std::string AddressBehind(const std::string& From, const std::string& ForwardedFor, const std::vector<std::string>& Trusted);

	// Whether whoever sent the request this thread answers has closed the connection meanwhile, encrypted or not. False for a
	// request that did not come over the network, as in tests, and while it cannot be told.
	// Behind the front door of many databases the sender is the front door, which closes its connection to this server when
	// the browser it asks for went away (databases/AskerWatch.h).
	bool HasAskerGone();
	// The same question to be asked from another thread, while this one waits for something and writes nothing of the answer:
	// it may not be asked any more once this thread goes on. None where HasAskerGone() could not tell.
	std::function<bool()> AskerOfThisThread();

	// Where the manager of many databases is asked (src/databases/DatabaseManager.h), and where a backup is sent to it in pieces.
	inline constexpr const char* DatabasesPath = "/api/databases";
	// Where a browser fetches a backup, with a word in a form that the manager gave its page a moment before.
	inline constexpr const char* BackupFetchPath = "/api/databases/fetch";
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
		IAnswers() = default;
		virtual ~IAnswers();
		IAnswers(const IAnswers&) = delete;
		IAnswers& operator=(const IAnswers&) = delete;
		IAnswers(IAnswers&&) = delete;
		IAnswers& operator=(IAnswers&&) = delete;
		// Whether there is anything at the address a request was sent to, the client's pages included.
		virtual bool IsThere(const FHeaders& In) = 0;
		// What a page is asked for with that is answered before anything else, also where nothing is there: an address with a key
		// in it. Nothing: it is asked like any other.
		virtual std::optional<FReply> AnswerToKey(const std::string& Path, const FHeaders& In) const noexcept(false); // who answers for databases asks one
		// Whether the request's login or key is somebody's: a large body is read from nobody else.
		virtual bool IsKnown(const std::string& Path, const FHeaders& In) = 0;
		// Why a form of `Length` bytes, sent by nobody in particular, is not read; nothing, when it is (ServerAppRoutes.h).
		virtual std::optional<FReply> RefuseForm(const std::string& Path, const FHeaders& In, uint64_t Length) = 0;
		// The number of the person who sends it, whatever logins and keys they have: of one person so many large bodies are read
		// at a time (PersonsShare.h). 0 when it is not known; those are not counted.
		virtual int64_t WhoSends(const std::string& Path, const FHeaders& In) = 0;
		virtual FReply Answer(const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In) = 0;
	};
	// This server, with the database it has open.
	std::shared_ptr<IAnswers> AnswersOfThisServer();

	// What a server behind a front door and that door say to each other, among the headers of a request and of its answer.
	namespace Behind
	{
		inline constexpr const char* Secret = "Front-Secret";        // that a request comes from the front door
		inline constexpr const char* AsksWhether = "Front-Known";    // "1": whether the sender is known (204) or not (401) is all that is asked,
		inline constexpr const char* Sender = "Front-Sender";        // and in the answer who it is (IAnswers::WhoSends)
		inline constexpr const char* AsksForm = "Front-Form";        // how long a form is: whether it is read (204), or why not, is all that is asked
		inline constexpr const char* FrontPage = "Front-Page";       // "1": the answer for "/" is an app's page; without it the web client is there
		inline constexpr const char* FileSize = "Front-File-Size";   // the answer is a file this long, and its bytes are asked for a piece at a time:
		inline constexpr const char* FileAt = "Front-File-At";       // from this byte on
		inline constexpr uint64_t FilePiece = uint64_t{1024} * 1024; // and so many at the most
	} // namespace Behind

	struct FEdgeSetup
	{
		const Core::FServedCertificate* Certificate = nullptr; // what connections are encrypted with; none: they are not, and only this computer is answered
		std::shared_ptr<IAnswers> Answers;
		std::string Secret;                      // set: a server behind a front door, which answers nobody who does not say it, and believes whoever does
		std::function<void()> TakeUpGiven;       // called once a certificate was given on the Settings screen of this server, which shows it from then on
		std::vector<std::string> TrustedProxies; // addresses of the proxies trusted to say who a request came from (AddressBehind)
		std::string Client;                      // the folder of the web client's pages, which are at ClientPage whatever answers "/"; empty: none
	};
	// Everything the server does with a request, until it is answered and after.
	void SetUpAnswers(httplib::Server& Http, const FEdgeSetup& Setup);

	// How many requests are answered at the same time.
	int AnsweringThreads() noexcept;

	// Whether a large body still arrives fast enough to be waited for: at least LeastBytes in each stretch of time. However
	// large it is and however long it takes, a slow connection gets there; who sends a letter now and then does not.
	class FBodyPace
	{
	public:
		using FClock = std::chrono::steady_clock;
		static constexpr std::chrono::milliseconds Stretch{60000};
		static constexpr uint64_t LeastBytes = uint64_t{120} * 1024; // 2 KB a second

		explicit FBodyPace(FClock::time_point Start, std::chrono::milliseconds InStretch = Stretch) noexcept
			: Length(InStretch), End(Start + InStretch)
		{
		}
		FBodyPace(const FBodyPace&) = delete;
		FBodyPace& operator=(const FBodyPace&) = delete;
		FBodyPace(FBodyPace&&) = delete;
		FBodyPace& operator=(FBodyPace&&) = delete;
		~FBodyPace() = default;
		// `Bytes` more arrived by `Now`.
		bool MayGoOn(uint64_t Bytes, FClock::time_point Now) noexcept;

	private:
		const std::chrono::milliseconds Length;
		FClock::time_point End; // of the stretch under way
		uint64_t Arrived = 0;   // in it
	};

	// For tests: how long a body that is not large may take to arrive, in place of 20 seconds, and how long a stretch of a
	// large one is (FBodyPace).
	void SetSmallBodyTime(std::chrono::milliseconds Time) noexcept;
	void SetLargeBodyStretch(std::chrono::milliseconds Time) noexcept;
	// The turns at which large forms are read from strangers, by StrangerOf.
	Core::FFairTurns& LargeForms();
} // namespace Strata::Server
