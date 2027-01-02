// The front door of many databases (FrontDoor.h).
#include "databases/FrontDoor.h"
#include "Strata/Server.h"
#include "basics/FairTurns.h"
#include "basics/KeptToTheEnd.h"
#include "basics/LongText.h"
#include "databases/DatabaseManager.h"
#include "databases/DatabaseServers.h"
#include "server/HttpEdge.h"

#include "Strata/Sdk.h"
#include "access/PublicDemo.h"
#include "basics/Addresses.h"
#include "databases/DatabaseNames.h"
#include "databases/KnownSenders.h"
#include "server/PersonsShare.h"
#include "server/ServerInput.h"
#include "server/ServerReply.h"
#include "server/SessionHeaders.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>

namespace Strata::Databases
{

	namespace
	{
		namespace Behind = Server::Behind;

		std::string ValueOf(const Server::FHeaders& In, const std::string& Name)
		{
			const auto Found = std::ranges::find(In, Name, &std::pair<std::string, std::string>::first);
			return Found == In.end() ? "" : Found->second;
		}

		// A file of a database's server, fetched a piece at a time while it is sent on. The person's right to it is asked with each.
		class FFileBehind
		{
		public:
			FFileBehind(std::shared_ptr<FDatabaseServer> InServer, std::string InPath, Server::FHeaders InWho) noexcept
				: Server(std::move(InServer)), Path(std::move(InPath)), Who(std::move(InWho))
			{
			}
			std::string Read(uint64_t At, size_t Most)
			{
				if (At < Begin || At >= Begin + Held.size()) // untested (always so): asking again gives the same bytes, only slower
				{
					Server::FReply Got = AskFor(At);
					if (Got.Status != 200) // untested: a file deleted while it is being sent
					{
						throw FError("its server answered " + std::to_string(Got.Status) + " in the middle of it");
					}
					Held = std::move(Got.Body);
					Begin = At;
				}
				return Held.substr(NumberAs<size_t>(At - Begin), Most);
			}

		private:
			// A piece whose person has too much under way there at the moment is asked for again: the download goes on after it.
			[[nodiscard]] Server::FReply AskFor(uint64_t At) const
			{
				const auto Until = std::chrono::steady_clock::now() + std::chrono::milliseconds(Server::GSharePatienceMs.load());
				while (true)
				{
					Server::FReply Got = Server->Ask("GET", Path, "", Who, {{Behind::FileAt, std::to_string(At)}});
					if (Got.Status != 503 || std::chrono::steady_clock::now() > Until) // untested (> as >=): a tick later
					{
						return Got;
					}
					std::this_thread::sleep_for(std::chrono::milliseconds(250));
				}
			}

			std::shared_ptr<FDatabaseServer> Server;
			std::string Path;
			Server::FHeaders Who;
			std::string Held{};
			uint64_t Begin = 0;
		};

		constexpr const char* Busy = "too much is asked of this database at the moment: try again when some of it is done";

		// Whose a login is, of what a database's server said when it was asked (Behind::AsksWhether); 0: nobody's. A person is
		// somebody else in each database.
		int64_t PersonSaid(const std::string& Database, const Server::FReply& Said)
		{
			return Said.Status == 204 ? HolderNamed(Database + " " + Said.Header(Behind::Sender)) : 0;
		}

		// What a request holds at the door: a turn of its sender's, and one of its database's. Refused (503) before anything is
		// asked where there is none.
		// review: the sender's comes first: whoever waits for their own earlier requests holds nothing of the database's
		// meanwhile, which is everybody's who uses it.
		// review: a request counts as its network's until the database's server said whose the login or key it names is, which is
		// asked once in a while (KnownSenders.h), in a turn of the network's: one made up gives nobody a turn more.
		class FTurnsAtDoor
		{
		public:
			FTurnsAtDoor(FDatabaseServer& Server, const std::string& Database, const std::string& Path, const Server::FHeaders& In, FKnownSenders& Known)
				: Writer(HolderNamed(Database))
			{
				const std::string Token = Server::Session::FSentHeaders(In).SessionToken();
				const std::string Key = ValueOf(In, "Authorization");
				const bool bNamed = !Token.empty() || !Key.empty();
				const int64_t Login = HolderNamed(Database + " " + Token + "\n" + Key);
				const auto Now = std::chrono::steady_clock::now();
				int64_t Person = bNamed ? Known.PersonOf(Login, Now) : 0;
				if (Person == 0)
				{
					const std::string Address = ValueOf(In, Server::RemoteAddress);
					Take(Database, {HolderNamed(Database + " " + Core::NetworkOfAddress(Address)), Server::StrangerOf(In).Group}, CustomerAt(Database, In));
					Person = bNamed ? PersonSaid(Database, Server.Ask("GET", Path, "", In, {{Behind::AsksWhether, "1"}})) : 0;
					if (Person == 0)
					{
						return;
					}
					Known.Remember(Login, Person, Now);
					OfDatabase.reset(); // or the network's would be held while the person's are waited for
					OfSender.reset();
				}
				Take(Database, Server::HolderKnownAs(Person, In), Core::GPublicDemo ? CustomerAt(Database, In) : Person);
			}
			FTurnsAtDoor(const FTurnsAtDoor&) = delete;
			FTurnsAtDoor& operator=(const FTurnsAtDoor&) = delete;
			FTurnsAtDoor(FTurnsAtDoor&&) = delete;
			FTurnsAtDoor& operator=(FTurnsAtDoor&&) = delete;
			~FTurnsAtDoor() = default;
			void Answered(Server::FReply& Reply)
			{
				Server::HoldUntilSent(Reply, std::make_shared<std::pair<Server::FHeldTurn, Server::FHeldTurn>>(std::move(OfDatabase), std::move(OfSender)));
			}

		private:
			// Somebody nobody knows is at the door of a database what one customer may have of networks, together.
			static int64_t CustomerAt(const std::string& Database, const Server::FHeaders& In)
			{
				return HolderNamed(Database + " customer " + Core::CustomerOfAddress(ValueOf(In, Server::RemoteAddress)));
			}
			// `AtDatabase`: who the sender is among those of the database.
			void Take(const std::string& Database, const Core::FTurnHolder& Sender, int64_t AtDatabase)
			{
				OfSender = Server::TakeSendingTurn(Sender);
				OfDatabase = OfSender ? Server::TakeTurn(DoorTurns(), {AtDatabase, HolderNamed(Database)}) : nullptr;
				if (!OfDatabase)
				{
					throw Server::FProblem(503, OfSender ? Busy : Server::TooManySent, "busy");
				}
			}

			const Core::FLongText::FWriter Writer; // the disk's room is shared by database here
			Server::FHeldTurn OfDatabase{}, OfSender{};
		};

		class FAnswersOfDatabases : public Server::IAnswers
		{
		public:
			FAnswersOfDatabases(std::string InFilter, std::shared_ptr<FDatabaseServers> InServers, std::shared_ptr<FDatabaseManager> InManager) noexcept(std::is_nothrow_default_constructible_v<FKnownSenders>)
				: Filter(std::move(InFilter)), Servers(std::move(InServers)), Manager(std::move(InManager))
			{
			}
			FAnswersOfDatabases(const FAnswersOfDatabases&) = delete;
			FAnswersOfDatabases& operator=(const FAnswersOfDatabases&) = delete;
			FAnswersOfDatabases(FAnswersOfDatabases&&) = delete;
			FAnswersOfDatabases& operator=(FAnswersOfDatabases&&) = delete;
			~FAnswersOfDatabases() override = default;
			bool IsThere(const Server::FHeaders& In) override
			{
				return ServerFor(In) || HasManager(In);
			}
			std::optional<Server::FReply> AnswerToKey(const std::string& Path, const Server::FHeaders& In) const override
			{
				return Manager ? Manager->LetIn(Path, In) : std::nullopt;
			}
			bool IsKnown(const std::string& Path, const Server::FHeaders& In) override
			{
				return IsForManager(Path, In) ? Manager->IsKnown(In) : WhoSends(Path, In) != 0;
			}
			int64_t WhoSends(const std::string& Path, const Server::FHeaders& In) override
			{
				const std::string Name = NameFor(In);
				const std::shared_ptr<FDatabaseServer> Server = IsForManager(Path, In) ? nullptr : Servers->Of(Name);
				if (!Server)
				{
					return 0;
				}
				const FTurnsAtDoor Turns(*Server, Name, Path, In, Known);
				const Server::FReply Said = Server->Ask("GET", Path, "", In, {{Behind::AsksWhether, "1"}});
				if (Said.Status == 503)
				{
					throw Server::FProblem(503, Server::ParseBody(Said.Body).at("error").at("message").get<std::string>(), "busy");
				}
				return PersonSaid(Name, Said);
			}
			std::optional<Server::FReply> RefuseForm(const std::string& Path, const Server::FHeaders& In, uint64_t Length) override
			{
				const std::shared_ptr<FDatabaseServer> Server = ServerFor(In);
				if (!Server)
				{ // the manager takes no forms
					return Server::Problem(415, "send the request body as JSON, with the header Content-Type: application/json");
				}
				const FTurnsAtDoor Turns(*Server, NameFor(In), Path, In, Known);
				Server::FReply Said = Server->Ask("GET", Path, "", In, {{Behind::AsksForm, std::to_string(Length)}});
				return Said.Status == 204 ? std::nullopt : std::optional(std::move(Said));
			}
			Server::FReply Answer(const std::string& Method, const std::string& Path, const std::string& Body, const Server::FHeaders& In) override
			{
				return Server::AnswerOrProblem(Method + " " + Path, [&]
				{ return IsForManager(Path, In) ? AnswerOfManager(Method, Path, Body, In) : AnswerOf(NameFor(In), Method, Path, Body, In); });
			}

		private:
			// Its long answers are whole databases: so many are sent to one address at a time.
			Server::FReply AnswerOfManager(const std::string& Method, const std::string& Path, const std::string& Body, const Server::FHeaders& In)
			{
				Server::FHeldTurn Sending = Server::TakeSendingTurn(Server::StrangerOf(In));
				if (!Sending)
				{
					throw Server::FProblem(503, Server::TooManySent, "busy");
				}
				Server::FReply Reply = Manager->Answer(Method, Path, Body, In);
				Server::HoldUntilSent(Reply, std::move(Sending));
				return Reply;
			}

			Server::FReply AnswerOf(const std::string& Name, const std::string& Method, const std::string& Path, const std::string& Body, const Server::FHeaders& In)
			{
				Server::FReply Reply;
				const std::shared_ptr<FDatabaseServer> Server = Servers->Of(Name);
				if (!Server)
				{ // who may use the manager is told that it is the only thing here
					Reply = Server::Problem(404, "there is nothing here", HasManager(In) ? "NoDatabaseHere" : "");
					return Reply;
				}
				FTurnsAtDoor Turns(*Server, Name, Path, In, Known);
				Reply = Server->Ask(Method, Path, Body, In);
				if (std::erase_if(Reply.Headers, [](const auto& One)
				{ return One.first == Behind::FileSize; }) != 0U)
				{
					Reply.Read = [File = std::make_shared<FFileBehind>(Server, Path, In)](uint64_t At, size_t Most)
					{ return File->Read(At, Most); };
				}
				Turns.Answered(Reply);
				return Reply;
			}

			// The name is the one the edge read from the request and found the server's own; two databases never share an address.
			std::shared_ptr<FDatabaseServer> ServerFor(const Server::FHeaders& In)
			{
				return Servers->Of(NameFor(In));
			}
			[[nodiscard]] std::string NameFor(const Server::FHeaders& In) const
			{
				return NameByAddress(Filter, ValueOf(In, Server::HostName));
			}

			[[nodiscard]] bool HasManager(const Server::FHeaders& In) const
			{
				return Manager && Manager->IsFor(In);
			}
			// To anybody else it is a path like any other that leads nowhere.
			[[nodiscard]] bool IsForManager(const std::string& Path, const Server::FHeaders& In) const
			{
				const std::string Place = Server::DatabasesPath;
				return (Path == Place || Path.starts_with(Place + "/")) && HasManager(In);
			}

			const std::string Filter;
			const std::shared_ptr<FDatabaseServers> Servers;
			const std::shared_ptr<FDatabaseManager> Manager;
			FKnownSenders Known{};
		};
	} // namespace

	int DatabasesShare() noexcept
	{
		return (Server::AnsweringThreads() + Server::MostWaitingForShare) / 4;
	}

	Core::FFairTurns& DoorTurns()
	{
		static Core::TKeptToTheEnd<Core::FFairTurns> const Turns([]() noexcept
		{ return Core::FTurnRules{.MostEach = DatabasesShare() / 2, .MostWaitingEach = DatabasesShare() / 8, .MostOfGroup = DatabasesShare(), .MostWaitingOfGroup = DatabasesShare() / 4}; });
		return *Turns; // counts and who waits: memory alone
	}

	int64_t HolderNamed(const std::string& Name) noexcept
	{
		return NumberCutTo<int64_t>(std::hash<std::string>{}(Name) >> 1U) + 1;
	}

	std::shared_ptr<Server::IAnswers> AnswersOfDatabases(std::string Filter, std::shared_ptr<FDatabaseServers> Servers, std::shared_ptr<FDatabaseManager> Manager)
	{
		return std::make_shared<FAnswersOfDatabases>(std::move(Filter), std::move(Servers), std::move(Manager));
	}

} // namespace Strata::Databases
