// Strata/Server.h
//
// The remote interface: other programs (a browser, a script) use the models
// through JSON over HTTP. Every request runs in its own environment and its
// own transaction, which is committed if the request succeeds and thrown away
// if it fails.
//
// Every request is a user's: it carries the session cookie that logging in gave,
// or an API key ("Authorization: Bearer <key>"). Without one the answer is 401.
//   POST /api/session/login                 {"login": ..., "password": ...}: sets the cookie
//   POST /api/session/logout
//   GET  /api/session                       who the request is for
//   POST /api/session/password              {"old": ..., "new": ...}: change one's own password
//   POST /api/session/password/give         {"id": user, "new": ..., "password": one's own}: for who manages users
//   GET  /api/session/apikeys               one's own keys;  POST {"name", "password"} makes one, shown once
//   POST /api/session/apikeys/revoke        {"id": ...}
//   .../api/session/twofactor, .../begin, .../confirm, .../codes, .../off, .../of   two-factor login (README, "Logging in")
//   .../api/session/passkeys, .../question, .../login, .../begin, .../remove, .../of   passkeys
//   GET  /api/session/logins                where one is logged in
//   POST /api/session/logins/end            {"id": ...}, or {"others": true} for every one but this
//
//   POST /api/live                          what is different now on an open screen (README, "Live screens")
//
//   GET  /api                               the server and its installed apps
//   GET  /api/apps                          every mounted app
//   GET  /api/models                        the models
//   GET  /api/models/<model>                one model: its fields and methods
//   POST /api/models/<model>/search         {"domain": [[field, op, value], ...], "limit": 100, "fields": [...]}
//   POST /api/models/<model>/read           {"ids": [...], "fields": [...]}
//   POST /api/models/<model>/create         {"values": {...}}
//   POST /api/models/<model>/write          {"ids": [...], "values": {...}}
//   POST /api/models/<model>/unlink         {"ids": [...]}
//   POST /api/models/<model>/call/<method>  {"ids": [...], "args": [...]}
//
// A failed request answers {"error": {"message": "..."}} with a 4xx or 5xx status.
//
// The same actions are available as JSON-RPC 2.0, one call or a batch per request:
//   POST /api/rpc          each call is its own transaction
//   POST /api/rpc/atomic   the whole batch is one transaction: all of it is kept, or none
//   {"jsonrpc": "2.0", "id": 1, "method": "res.partner.create", "params": {"values": {...}}}
// "method" is "<model>.<action>" and "params" is the body the plain route takes.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace Strata::Server
{

	using FHeaders = std::vector<std::pair<std::string, std::string>>;

	struct FReply
	{
		int Status = 200;   // 0 from Request(): the server could not be reached, and `Body` says why
		std::string Body{}; // JSON
		// A file, in place of `Body`: its length, and what gives up to `Most` bytes of it from a place on. Read while it is sent.
		std::function<std::string(uint64_t At, size_t Most)> Read = {};
		uint64_t Size = 0;
		FHeaders Headers{}; // from Handle(): the cookies to set and when to try again; from Request(): everything the server sent
		// What a long answer holds until the last of it is sent: its reader's turn at being sent one. Let go of with it.
		std::shared_ptr<void> Held = {};
		[[nodiscard]] std::string Header(const std::string& Name) const;
	};

	// What the network address a request came from is called among its headers: the server writes it, never the client.
	inline constexpr const char* RemoteAddress = "Remote-Address";
	// Sent as "1" with what a window asks by itself, once a minute or when others saved something: nobody did anything, so
	// the login does not last longer for it.
	inline constexpr const char* AskedByItself = "Asked-By-Itself";
	// The user a page was showing when it asked: one logged in as somebody else since, in another tab of the same browser, is
	// refused (409, user_changed) before anything is done, and the page loads again as them.
	inline constexpr const char* AskedForUser = "Asked-For-User";
	// And among them, whether the request came over an encrypted connection ("1"): the cookies are then marked for such alone.
	inline constexpr const char* EncryptedConnection = "Encrypted-Connection";

	// And among them, the name the request was addressed to, without its port: passkeys are made for one name.
	inline constexpr const char* HostName = "Host-Name";
	// And the address of this server's pages as that request had it ("https://erp.example.com:8443"); empty unless encrypted.
	inline constexpr const char* PageAddress = "Page-Address";
	// And the query string as it was sent, what followed the first '?' ("a=1&b=%26"): the path Handle() is given is without
	// it, so a '?' of the path itself, sent as %3F, stays part of the path. Only app routes read it (FApp::Route).
	inline constexpr const char* QueryString = "Query-String";
	// And the Content-Type of its body, which says how a form is written. Only app routes read it.
	inline constexpr const char* BodyKind = "Body-Kind";

	// Answers one request without any network involved. This is what the HTTP
	// server calls for each request it accepts.
	// `In`: the request's Cookie and Authorization headers, which say who it is for, and what the list of a
	// person's logins shows: the User-Agent header and RemoteAddress. A request
	// for no one is answered 401, except the session routes (POST /api/session/login).
	FReply Handle(const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In = {});

	// Every path Handle() answers, with <model>, <id> and <method> where a name goes, made from the
	// lists requests are matched against: a path that is not here is answered 404.
	std::vector<std::string> Paths();

	// How long a change of the apps waits for the work that is going on to end before it is refused.
	inline constexpr int GatePatience = 30'000; // milliseconds
	// For tests: a shorter wait.
	void SetGatePatience(int Milliseconds) noexcept;
	// For tests: whether a change of the apps waits for the work going on, or is being made.
	bool IsChangeWaiting();

	// Searches return at most this many records unless the request sets "limit".
	inline constexpr unsigned DefaultLimit = 100;

	class IAnswers;

	class FServer
	{
	public:
		FServer() noexcept(false); // throws where there is no memory
		~FServer();                // stops it
		FServer(const FServer&) = delete;
		FServer& operator=(const FServer&) = delete;
		FServer(FServer&&) = delete;
		FServer& operator=(FServer&&) = delete;

		// Before Start(): connections are encrypted (HTTPS) with this certificate and its key (PEM texts). The server then
		// answers under the names and addresses the certificate is for, and no other.
		bool Encrypt(const std::string& Certificate, const std::string& Key, std::string& ErrorText);
		// Where to look whether there is a newer certificate and key: once an hour (StartJobs), and at once after one was
		// given on the Settings screen of this server, so that one that ends, or one given on another server, is
		// replaced while the server runs. `Look` throws when there is nothing usable; the one in use then stays.
		void RenewCertificateFrom(std::function<std::pair<std::string, std::string>()> Look) noexcept;
		// For a front door, before Start(): where to look, with the server's own certificate, for those given on the
		// Settings screens of the databases behind it (database, certificate, key), and which database a name opens.
		// A connection that asks for a name is shown its database's certificate when that one is made for the name.
		void RenewDatabaseCertificatesFrom(std::function<std::vector<std::tuple<std::string, std::string, std::string>>()> Look,
		                                   std::function<std::string(const std::string&)> DatabaseOf) noexcept;
		// Looks now. True: connections from here on get another certificate than before.
		bool RenewCertificate();
		// Before Start(): asks for a certificate with `Ask` a few seconds after the start and then once an hour, on a thread
		// of its own (asking may take minutes), and takes up at once what it says is new. Stops with the server.
		void AskForCertificatesWith(std::function<bool()> Ask) noexcept;
		// Before Start(), for a server that runs no jobs (the front door of many databases): looks for a newer certificate a
		// few seconds after the start and then once an hour, on a thread of its own, and says when the one in use ends soon.
		void LookForCertificatesHourly() noexcept;

		// Starts answering requests on background threads. Without Encrypt() only addresses of this
		// computer are accepted ("127.0.0.1", "localhost", "::1"): passwords and records never cross a
		// network readable. Requests that a web page on another site makes are refused.
		// `Port` 0 picks a free one. It refuses to start when the password hash (Argon2id)
		// fails its self-test against RFC 9106's published value.
		bool Start(const std::string& Address, int Port, std::string& ErrorText);
		[[nodiscard]] int Port() const noexcept;
		// Before Start(): also serve the web client's built pages (client/dist) at "/".
		bool ServeClient(const std::string& Folder, std::string& ErrorText);
		// Before Start(), for a front door: others answer its requests (src/server/HttpEdge.h).
		void AnswerWith(std::shared_ptr<IAnswers> Answers) noexcept;
		// Before Start(): it answers a front door alone, which says this secret with every request.
		void StandBehind(const std::string& Secret);
		// Before Start(): the addresses of the proxies trusted to say who a request came from (proxy_from).
		void TrustProxies(std::vector<std::string> Addresses) noexcept;
		// Runs the background jobs (ir.job), this many at the same time, plans those that are scheduled (ir.cron)
		// every so often, and once an hour does DoHourlyWork(). Stops with the server. Without Start() the
		// server does nothing else: one of several that share a database.
		void StartJobs(int Workers = 2, int EverySeconds = 60);
		// Clears out wizards' records and looks for a newer certificate, now.
		void DoHourlyWork();
		void Wait();                 // returns once the server has stopped
		void Stop();                 // stops it and waits until it has
		void RequestStop() noexcept; // only asks it to stop: for a signal handler, while another thread is in Wait()

	private:
		struct FImpl;
		std::unique_ptr<FImpl> Impl;

		void KeepAskingForCertificates();
		void LookForNewerCertificate();
	};

	// How many seconds a statement a request sends to the database may take before it is stopped and the request refused (as
	// Odoo's limit_time_real, 120 unless said); 0: as long as it takes. Background jobs have no limit.
	void LimitRequestTime(int Seconds) noexcept;

	// A request to a server, for tests and small tools. `Trusted`: the certificate the connection is encrypted with, which
	// has to be for `Address`; empty for a plain one.
	FReply Request(const std::string& Address, int Port, const std::string& Method, const std::string& Path, const std::string& Body = "",
	               const FHeaders& Headers = {}, const std::string& ContentType = "application/json", const std::string& Trusted = "");

} // namespace Strata::Server
