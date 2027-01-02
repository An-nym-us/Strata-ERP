// Answers the HTTP routes apps register through the generic hook (ServerAppRoutes.h).
#include "server/ServerAppRoutes.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "basics/HeldMemory.h"
#include "basics/MemoryLimits.h"
#include "basics/OutsideText.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "login/Auth.h"
#include "models/Definitions.h"
#include "mounting/PublicRoute.h"
#include "mounting/Runtime.h"
#include "records/Environment.h"
#include "records/RouteCall.h"
#include "server/FormBody.h"
#include "server/HttpEdge.h"
#include "server/PageRules.h"
#include "server/PersonsShare.h"
#include "server/SenderCounts.h"
#include "server/ServerClassRoutes.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "server/ServerRoutes.h"
#include "server/SessionHeaders.h"
#include "storage/PostgresConnection.h"
#include "storage/Store.h"

#include <Strata/Server.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Server
{

	namespace
	{

		// A route's prefix covers the path as a whole segment: /site covers /site and /site/a, not /sitewide. The path is
		// without its query string, so a '?' in it is part of it: /site?a (sent as /site%3Fa) is not under /site.
		bool Covers(const std::string& Path, const std::string& Prefix)
		{
			if (!Path.starts_with(Prefix))
			{
				return false;
			}
			return Path.size() == Prefix.size() || Prefix.back() == '/' || Path.at(Prefix.size()) == '/';
		}

		// Whether the server answers what is under /api/<Segment> itself.
		bool IsOwnSegment(std::string_view Segment)
		{
			return Segment == "session" || IsKnownPath(Segment);
		}

		// Which paths an app may answer. A user route lies under /api/, never under one of the server's own
		// segments; a public one never under /api, /open or /web, where the web client is, and is never the whole site ("/"). A
		// route that breaks this is never answered, so an app cannot take over the interface or answer it as somebody else.
		bool MayAnswer(const Core::FRouteDef& Route)
		{
			const std::string& Prefix = Route.Prefix;
			const size_t Second = Prefix.find('/', 1);
			const std::string First = Prefix.substr(1, Second == std::string::npos ? std::string::npos : Second - 1);
			if (Route.Access == ST_ROUTE_PUBLIC)
			{
				return !First.empty() && First != "api" && First != "open" && First != std::string_view(ClientPage).substr(1);
			}
			// untested (without "Second == std::string::npos"): "/api" alone has no segment after it, which refuses it all the same
			if (First != "api" || Second == std::string::npos)
			{
				return false;
			}
			const size_t Third = Prefix.find('/', Second + 1);
			const std::string Segment = Prefix.substr(Second + 1, Third == std::string::npos ? std::string::npos : Third - Second - 1);
			return !Segment.empty() && !IsOwnSegment(Segment);
		}

		// The installed apps. One switched off is not among them (Installed is what runs).
		// An app's definition stays where it is until the program ends, so what is given is good without the lock.
		std::vector<const Core::FAppDef*> RunningApps()
		{
			Core::FRuntime& Runtime = Core::TheRuntime();
			const std::shared_lock<std::shared_mutex> Lock(Runtime.Mutex); // a library that turns up is added to the apps while requests are answered (479)
			const Core::FDatabase* Database = Runtime.OpenDatabase();
			std::vector<const Core::FAppDef*> Out;
			// untested (never so): every test asks a server whose database is open; one without has no app to answer
			if (Database == nullptr)
			{
				return Out;
			}
			for (const Core::FAppDef* App : Runtime.Apps.Mounted())
			{
				if (Database->Installed.contains(App->Name))
				{
					Out.push_back(App);
				}
			}
			return Out;
		}

		// The route of an installed app that answers `Path`. Two apps whose prefixes both cover it answer nothing: which one
		// was mounted first must not decide who answers. Within one app, the first route it declared that covers it.
		const Core::FRouteDef* FindRoute(const std::string& Path, uint32_t Access)
		{
			const Core::FRouteDef* Found = nullptr;
			for (const Core::FAppDef* App : RunningApps())
			{
				for (const Core::FRouteDef& Route : App->Routes)
				{
					// untested (without "Route.FunctionPointer"): def_route refuses a route without one; this only never calls none
					if (Route.Access == Access && (Route.FunctionPointer != nullptr) && MayAnswer(Route) && Covers(Path, Route.Prefix))
					{
						if (Found != nullptr)
						{
							return nullptr;
						}
						Found = &Route;
						break;
					}
				}
			}
			return Found;
		}

		// Whether a request for "/" is a mail provider's: it sends whoever signed in there back to this address, with what the
		// web client is to take from it (client/src/chatter/sign-in.js). That is the client's to see, never a page's.
		bool IsBackFromSignIn(const std::string& Query)
		{
			bool bState = false;
			bool bSaid = false;
			for (const std::string& One : Core::Split(Query, '&'))
			{
				bState = bState || One.starts_with("state=");
				bSaid = bSaid || One.starts_with("code=") || One.starts_with("error=");
			}
			return bState && bSaid;
		}

		// The route that answers "/": of the app an administrator chose in Settings, the first that says it may. None while
		// nothing is chosen, or the app is not installed any more: the web client is there then.
		const Core::FRouteDef* FindFrontPage(const std::string& Method, const FHeaders& In)
		{
			if ((Method != "GET" && Method != "HEAD") || IsBackFromSignIn(Session::FSentHeaders(In).Of(Core::Lower(QueryString).c_str())))
			{
				return nullptr;
			}
			std::map<std::string, const Core::FRouteDef*> Offered;
			for (const Core::FAppDef* App : RunningApps())
			{
				for (const Core::FRouteDef& Route : App->Routes)
				{
					if (HasFlag(Route.Flags, ST_ROUTE_FRONT_PAGE) && MayAnswer(Route))
					{
						Offered.emplace(App->Name, &Route);
					}
				}
			}
			if (Offered.empty()) // untested (never so): the setting is then read for nothing
			{
				return nullptr;
			}
			const auto Found = Offered.find(Core::ChosenFrontPage());
			return Found == Offered.end() ? nullptr : Found->second;
		}

		// The headers an app may set on its answer. The session cookie and the server's own security headers stay the
		// server's: a route cannot log anybody in, or loosen what the edge sends.
		bool IsAppHeader(std::string_view Name)
		{
			static constexpr auto AppHeaderNames = FixedSet<std::string_view>({"cache-control", "content-disposition", "content-security-policy", "etag", "last-modified", "location", "referrer-policy", "vary", "x-frame-options"});
			return AppHeaderNames.contains(Core::Lower(Name));
		}

		// A redirect stays on this server: a path of its own, never "//elsewhere" or "/\\elsewhere", which browsers read as another host.
		bool IsOwnLocation(std::string_view Name, std::string_view Value)
		{
			return Core::Lower(Name) != "location" || (Value.starts_with('/') && !Value.starts_with("//") && !Value.starts_with("/\\"));
		}

		bool IsCacheControl(std::string_view Name)
		{
			return Core::Lower(Name) == "cache-control";
		}

		// Whether an app's word on how long its answer may be kept counts: a page anybody was given. What a person was given is
		// kept by no browser and no proxy, whatever the app says of it, nor is a refusal, or the answer to what was sent.
		bool MayBeKept(uint32_t Access, const std::string& Method, int Status) noexcept
		{
			return Access == ST_ROUTE_PUBLIC && (Method == "GET" || Method == "HEAD") && Status < 400;
		}

		// Whether the answer is a page, or something else a browser may show as one: all but JSON.
		bool IsPage(const FReply& Reply)
		{
			return !Core::Lower(Reply.Header("Content-Type")).starts_with("application/json");
		}

		FReply ToServerReply(const st_route_reply& Reply, uint32_t Access, const std::string& Method)
		{
			FReply Out;
			Out.Status = Reply.status >= 100 && Reply.status <= 599 ? Reply.status : 500;
			if (Reply.body != nullptr)
			{
				Out.Body.assign(Reply.body, NumberAs<size_t>(Reply.body_len));
			}
			const std::string ContentType = (Reply.content_type != nullptr) ? std::string(Reply.content_type, NumberAs<size_t>(Reply.content_type_len)) : std::string();
			Out.Headers.emplace_back("Content-Type", ContentType.empty() ? "application/json" : ContentType);
			if (Reply.headers != nullptr)
			{
				for (const st_route_header& Header : Detail::ListOf(Reply.headers, std::min<uint32_t>(Reply.header_count, 64)))
				{
					const std::string_view Name = (Header.name != nullptr) ? std::string_view(Header.name, NumberAs<size_t>(Header.name_len)) : std::string_view();
					const std::string_view Value = (Header.value != nullptr) ? std::string_view(Header.value, NumberAs<size_t>(Header.value_len)) : std::string_view();
					const bool bPlain = std::ranges::none_of(Value, Ascii::IsControl); // no line break that would start a header of the app's own
					const bool bTaken = !IsCacheControl(Name) || MayBeKept(Access, Method, Out.Status);
					if ((Header.value != nullptr) && bPlain && bTaken && IsAppHeader(Name) && IsOwnLocation(Name, Value)) // one without a name is no app header
					{
						Out.Headers.emplace_back(Name, Value);
					}
				}
			}
			if (Access == ST_ROUTE_PUBLIC || IsPage(Out))
			{
				RulePage(Out);
			}
			return Out;
		}

	} // namespace

	FReply CallRoute(const FRouteHandler& Handler, st_env* RawEnv, const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In, const std::function<void()>& KeepChanges)
	{
		const std::string Query = Session::FSentHeaders(In).Of(Core::Lower(QueryString).c_str());
		const std::string Target = PathAsSent(Path) + (Query.empty() ? "" : "?" + Query);
		const st_route_request Request{.method = Method.data(), .method_len = Method.size(), .path = Target.data(), .path_len = Target.size(), .body = Body.data(), .body_len = Body.size()};
		st_route_reply Reply{};
		NeverKeepTwice(*Core::Owner(RawEnv), [&]
		{
			Handler.Function(RawEnv, &Request, &Reply);
			if (Core::Owner(RawEnv)->HasOtherClasses())
			{ // as below, and first: with these classes no try ends better
				throw FError(std::string(Core::OtherClassesWords()));
			}
			if (Core::Owner(RawEnv)->HasClashed())
			{ // whatever the app made of it, even a 500 of its own: the work is done again from the start (DoAgainOnClash)
				throw FError(std::string(Core::RefusalWords("40001")));
			}
			if (const char* const Why = Reply.status >= 500 ? Core::FHeldMemory::TakeRefusal() : nullptr)
			{ // the app says only that it could not answer
				throw FError(Why);
			}
			// review: changes are kept whatever the method was, a GET's too: what guards such requests from other websites
			if (Reply.status >= 100 && Reply.status < 400)
			{
				KeepChanges();
			}
		});
		try
		{
			return ToServerReply(Reply, Handler.Access, Method);
		}
		catch (const Core::FMemoryRefused&) // untested: it takes a server whose memory is used up between the work and its answer
		{
			return NoRoomForAnswer();
		}
	}

	namespace
	{
		// How long the sender of a request is to wait before this route answers them again; 0: not at all. `bCount`: this is
		// the request, and it counts.
		int64_t WaitFor(const Core::FRouteDef& Route, const FHeaders& In, bool bCount)
		{
			const std::string Address = Session::FSentHeaders(In).Of(Core::Lower(RemoteAddress).c_str());
			const FSenderCounts::FLimit Limit{.Most = Route.MostRequests, .Seconds = Route.WithinSeconds};
			const FSenderCounts::FMoment Now = std::chrono::steady_clock::now();
			return bCount ? SenderCounts().Count(Route.Prefix, Address, Limit, Now) : SenderCounts().WaitOf(Route.Prefix, Address, Limit, Now);
		}

		// Whether a form this long is for this route; if not, why.
		std::optional<FReply> RefuseFormOf(const Core::FRouteDef* Route, uint64_t Length)
		{
			if ((Route == nullptr) || Route->MostFormBytes == 0)
			{
				return Problem(415, "send the request body as JSON, with the header Content-Type: application/json");
			}
			if (Length > Route->MostFormBytes)
			{
				return Problem(413, "the form is too large: " + std::to_string(Route->MostFormBytes / 1024) + " KB are taken here, files included");
			}
			return std::nullopt;
		}

		// A public route's changes kept. What the database refuses at the end is told to the stranger without its words,
		// which go to the log; a clash stays one (its words are the same for everyone), so that the work is done again, as do other classes, a
		// fault goes on to be answered as one, with its notice for the operator, and a database that is away as what to ask again.
		void KeepStrangersChanges(Core::FEnv* Env)
		{
			try
			{
				RequirePointed(Env).Commit();
			}
			catch (const FFault&)
			{
				throw;
			}
			catch (const FError& Exception)
			{
				if (Core::IsClash(Exception.what()) || Core::IsOtherClasses(Exception.what()) || Core::IsNoConnection(Exception))
				{
					throw;
				}
				std::cerr << "strata server: what a public route did was refused when kept: " << Core::ForLog(Exception) << "\n";
				RefuseRequest(409, "what was asked could not be kept");
			}
		}

	} // namespace

	bool AnswersAppRoute(const std::string& Path)
	{
		return (FindRoute(Path, ST_ROUTE_PUBLIC) != nullptr) || (FindRoute(Path, ST_ROUTE_USER) != nullptr);
	}

	std::optional<FReply> RefuseForm(const std::string& Path, const FHeaders& In, uint64_t Length)
	{
		const Core::FRouteDef* const Route = FindRoute(Path, ST_ROUTE_PUBLIC);
		if (std::optional<FReply> Refused = RefuseFormOf(Route, Length))
		{
			return Refused;
		}
		const int64_t Wait = WaitFor(RequirePointed(Route), In, false);
		return (Wait != 0) ? std::optional(TooManyFromHere(Wait)) : std::nullopt;
	}

	namespace
	{
		// The work of a public route: what the app answers a stranger, whose turn it is.
		FReply CallPublic(const Core::FRouteDef& Route, const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In)
		{
			const Session::FSentHeaders Sent(In);
			Core::FRouteCall Call{.Address = Sent.Of(Core::Lower(RemoteAddress).c_str()), .Form = {}}; // before the environment, which points at it
			Core::FMemoryShare Fields;
			const std::string Kind = Sent.Of(Core::Lower(BodyKind).c_str());
			const bool bForm = Method == "POST" && IsFormKind(Kind);
			if (bForm)
			{
				if (std::optional<FReply> Refused = RefuseFormOf(&Route, Body.size()))
				{
					return std::move(*Refused);
				}
				Fields.Hold(2 * Body.size()); // beside the body itself: its fields here, and the app's own of them
				Call.Form = ReadForm(Kind, Body);
			}
			Host::FEnvPtr const Environment = Core::OpenPublicRouteEnvironment();
			if (!Environment)
			{
				std::cerr << "strata server: a public route was asked for before base made the public user: upgrade the base app\n";
				return Problem(503, "this page is not open yet");
			}
			Core::FEnv* const Env = Core::Owner(Environment.get());
			Env->RouteCall = &Call;
			Env->Named.WorkForOutside();
			LimitToRequestTime(Env);
			return CallRoute({.Function = Route.FunctionPointer, .Access = Route.Access}, Environment.get(), Method, Path, bForm ? std::string() : Body, In, [&]
			{ KeepStrangersChanges(Env); });
		}

		// The answer of a public route, which `Find` gives, null when there is none. Its sender's turns are taken before the app's
		// code runs: whoever is told to come again has had nothing done.
		std::optional<FReply> AnswerPublic(const std::function<const Core::FRouteDef*()>& Find, const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In, bool& bCounted)
		{
			const Core::FRouteDef* Route = Find();
			if (Route == nullptr)
			{
				return std::nullopt;
			}
			if (const int64_t Wait = bCounted ? 0 : WaitFor(*Route, In, true))
			{
				return TooManyFromHere(Wait);
			}
			bCounted = true;
			std::optional<FPersonsTurn> Turn;
			try
			{
				Turn.emplace(StrangerOf(In), EWhenFull::Wait, StrangersTurns());
			}
			catch (const FProblem&)
			{
				return ComeAgain("many pages are being asked for here: try again in a moment");
			}
			// review: whoever waited was outside the gate meanwhile, and the apps may be others now: the route is looked up anew.
			if (Turn->HasWaited())
			{
				Route = Find();
			}
			if (Route == nullptr) // untested (without it): an app that goes in the very moment somebody waits for its page
			{
				return std::nullopt; // untested: as above
			}
			FReply Out = CallPublic(*Route, Method, Path, Body, In);
			Turn->Answered(Out);
			return Out;
		}
	} // namespace

	std::optional<FReply> AnswerPublicAppRoute(const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In, bool& bCounted)
	{
		const bool bFront = Path == "/";
		std::optional<FReply> Out;
		try
		{
			Out = AnswerPublic([&]
			{ return bFront ? FindFrontPage(Method, In) : FindRoute(Path, ST_ROUTE_PUBLIC); }, Method, Path, Body, In, bCounted);
		}
		catch (const FError& Problem)
		{
			if (Core::IsConnectionLost(Problem))
			{
				Out = NotCarriedOut(); // as for any other fault: that it was the database is not for strangers
			}
			else if (bFront && Core::IsNoConnection(Problem))
			{
				Out = DatabaseAway(); // an app's page may be chosen: nobody can say now
			}
			else
			{
				throw;
			}
		}
		if (Out && bFront)
		{
			Out->Headers.emplace_back(Behind::FrontPage, "1"); // whatever it is, a 404 of the app's own too, no client's page covers it
		}
		return Out;
	}

	std::optional<FReply> AnswerUserAppRoute(const Core::Auth::FWho& Who, const std::string& Method, const std::string& Path, const std::string& Body, const FHeaders& In)
	{
		const Core::FRouteDef* const Route = FindRoute(Path, ST_ROUTE_USER);
		if (Route == nullptr)
		{
			return std::nullopt;
		}
		if (Route->bChangesClasses)
		{
			return AnswerClassRoute(Who, FindClassRoute(Path), Method, Path, Body, In);
		}
		FRequest Request(Who);
		return CallRoute({.Function = Route->FunctionPointer, .Access = Route->Access}, Request.Env()->Raw(), Method, Path, Body, In, [&]
		{ Request.KeepChanges(); });
	}

	FClassRoute FindClassRoute(const std::string& Path)
	{
		const Core::FRouteDef* const Route = FindRoute(Path, ST_ROUTE_USER);
		FClassRoute Out;
		for (const Core::FAppDef* const App : RunningApps())
		{
			const bool bTheirs = Route != nullptr && Route->bChangesClasses && std::ranges::any_of(App->Routes, [Route](const Core::FRouteDef& One) noexcept
			{ return &One == Route; });
			if (bTheirs)
			{
				Out = {.App = App->Name, .Route = Route};
			}
		}
		return Out;
	}

} // namespace Strata::Server
