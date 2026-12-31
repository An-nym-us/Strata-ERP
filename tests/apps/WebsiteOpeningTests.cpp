// Pages for some people alone: who is given one and by which address, that nobody else can tell it from one that is not there, and
// what becomes of the menu, the links, the pictures and the messages.
#include "WebsitePictureWorld.h"
#include "WebsiteWorld.h"
#include "Harness.h"
#include "models/Definitions.h"
#include "mounting/Runtime.h"
#include "records/Environment.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"

#include <base/models/ir_attachment.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace WebsiteTests;

namespace
{
	constexpr const char *PageRoute = "/api/website/page", *PictureRoute = "/api/website/picture/", *SendRoute = "/api/website/send";
	constexpr const char *NoPageToOpen = "There is no page here that you can open.", *OnlyRoleKeepers = "Only who manages access rights keeps a page to roles, or opens it again.";
	constexpr const char *FrontIsForAll = "The front page is for everybody. Make another page the front page first.", *OddRole = "This role cannot be used here.", *NoRole = "Choose at least one role.";

	// A role that code can name, "tests.<Name>", built on another one or on none (0).
	st_id NamedRole(const std::string& Name, st_id Below = 0)
	{
		st_id Out = 0;
		AsSystem([&](FEnv& Env)
		{
			const std::vector<st_id> On = Below == 0 ? std::vector<st_id>() : std::vector<st_id>{Below};
			Out = Base::Create(Env["res.groups"], Env.Vals({{"name", Name}, {"implied_ids", FValue::Ids(On)}})).Id();
			Base::Create(Env["ir.model.data"], Env.Vals({{"module", "tests"}, {"name", Name}, {"model", "res.groups"}, {"res_id", Out}}));
			Env.Commit();
		});
		return Out;
	}

	// The mark of the first form on a page, as its script sends it along.
	std::string EditionIn(const std::string& Html)
	{
		constexpr std::string_view Mark = "data-edition=\"";
		const size_t At = Html.find(Mark);
		return At == std::string::npos ? std::string("00000000") : Html.substr(At + Mark.size(), 8);
	}
	FJsonDoc FormOn(const std::string& Path, const std::string& Edition)
	{
		return {{"path", Path}, {"form", "f1"}, {"edition", Edition}, {"answers", {"Hello"}}, {"website", ""}};
	}

	// A page with a form, and with a picture of that key where one is named.
	FJsonDoc WithForm(const std::string& Key = "")
	{
		FJsonDoc Pieces = ParseJson(R"([{"type": "title", "text": [{"t": "Only here"}]}, {"type": "form", "id": "f1", "name": "Ask", "thanks": "Soon.", "list": [{"title": "What"}]}])");
		if (!Key.empty())
		{
			Pieces.push_back({{"type", "picture"}, {"art", "file:" + Key}, {"alt", "A mill"}});
		}
		return PageOf(Pieces);
	}
	std::string KeyOf(const FJsonDoc& Picture)
	{
		return Picture.at("key").get<std::string>();
	}

	// Beside the editors: somebody with the role "riders", somebody with "guides", which is built on it, and an administrator who
	// neither has it nor arranges the website.
	struct FOpeningWorld : FPictureWorld
	{
		st_id Riders = 0;
		Server::FHeaders Rider{}, Guide{}, Admin{};

		FOpeningWorld() noexcept(false)
			: Riders(NamedRole("riders"))
		{
			const st_id Guides = NamedRole("guides", Riders);
			AsSystem([&](FEnv& Env)
			{
				const st_id Editor = Env.Ref("website.group_website_editor").Id();
				for (const auto& [Login, Role] : {std::pair{"rider", Riders}, std::pair{"guide", Guides}})
				{
					Base::Create(Env["res.users"], Env.Vals({{"name", Login}, {"login", Login}, {"password", NiaPw}, {"group_ids", FValue::Ids({Env.Ref("base.group_user").Id(), Role})}, {"company_id", FValue::Ref(Company)}, {"company_ids", FValue::Ids({Company})}}));
				}
				Base::Write(Env.Ref("base.user_admin"), Env.Vals({{"group_ids", FValue::Ids(&Editor, 1, ST_IDS_REMOVE)}}));
				Env.Commit();
			});
			Rider = MustLogIn("rider", NiaPw);
			Guide = MustLogIn("guide", NiaPw);
			Admin = MustLogIn("admin", AdminPw);
		}
		FOpeningWorld(const FOpeningWorld&) = delete;
		FOpeningWorld& operator=(const FOpeningWorld&) = delete;
		FOpeningWorld(FOpeningWorld&&) = delete;
		FOpeningWorld& operator=(FOpeningWorld&&) = delete;
		~FOpeningWorld() = default;

		// A page as somebody makes it who arranges the website and manages access rights.
		[[nodiscard]] FRemote Make(const FJsonDoc& Values) const
		{
			return On(Second, "website.page", "create", {{"values", Values}});
		}
		// The same, published with this on it.
		[[nodiscard]] st_id Shown(const FJsonDoc& Values, const FJsonDoc& Content) const
		{
			const FRemote Made = Make(Values);
			CHECK_EQ(Made.Error(), std::string());
			const st_id Page = Made.Body.at("id").get<st_id>();
			Release(Page, Content, 0);
			return Page;
		}
		void Show(const FJsonDoc& Values, const FJsonDoc& Content) const
		{
			static_cast<void>(Shown(Values, Content));
		}
		// What a page for the riders says of itself.
		[[nodiscard]] FJsonDoc ForRiders(const char* Name) const
		{
			return {{"name", Name}, {"opens", "roles"}, {"role_ids", {Riders}}};
		}
		[[nodiscard]] FRemote Write(const Server::FHeaders& Who, st_id Page, const FJsonDoc& Values) const
		{
			return On(Who, "website.page", "write", {{"ids", {Page}}, {"values", Values}});
		}
		[[nodiscard]] FRemote TakeDown(st_id Page) const
		{
			return On(Writer, "website.page", "call/take_down", {{"ids", {Page}}, {"args", FJsonDoc::array()}});
		}
		// A picture an editor added.
		[[nodiscard]] FJsonDoc Added(const char* Name, const FJsonDoc& More = FJsonDoc::object()) const
		{
			return Find(Add(Writer, Name, Png, More));
		}
	};

	// A field of a record, read as the system.
	template <class ReadType>
	auto Stored(const char* Model, st_id Record, const ReadType& Read)
	{
		const Host::FEnvPtr Handle = Host::NewEnv();
		return Read(FEnv(Handle.get())[Model].Browse({Record}));
	}
	std::string OpensOf(st_id Page)
	{
		return Stored("website.page", Page, [](const FRecordset& One)
		{ return std::string(One.Get("opens").AsStr()) + " " + std::to_string(One.Related("role_ids").Ids().size()); });
	}
	bool IsMarked(const FJsonDoc& Picture)
	{
		return Stored("website.picture", Picture.at("id").get<st_id>(), [](const FRecordset& One)
		{ return One.Get("is_private").AsBool(); });
	}
	// Of each message, the oldest first: whether it is marked, and whether it knows its page.
	std::string MarksOfMessages()
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{
			for (const FRecordset&& One : Base::Search(Env["website.message"], FDomain().OrderBy("id").Limit(30)))
			{
				Out += std::string(One.Get("is_private").AsBool() ? "private" : "open") + (One.Related("page_id").IsEmpty() ? " " : "+page ");
			}
		});
		return Out;
	}

	Server::FReply Opened(const Server::FHeaders& Who, const std::string& Path, const std::string& Query = "")
	{
		Server::FHeaders In = Who;
		In.emplace_back(Server::QueryString, Query);
		return Server::Handle("GET", PageRoute + Path, "", In);
	}
	// Everything of an answer, with one address put in the place of another as long as it.
	std::string WholeOf(const Server::FReply& Answer, std::string_view Address = {}, std::string_view InPlace = {})
	{
		std::string Out = std::to_string(Answer.Status) + "\n";
		for (const auto& [Name, Value] : Answer.Headers)
		{
			Out += Name + ": " + Value + "\n";
		}
		Out += Answer.Body;
		for (size_t At = 0; !Address.empty() && (At = Out.find(Address, At)) != std::string::npos; At += InPlace.size())
		{
			Out.replace(At, Address.size(), InPlace);
		}
		return Out;
	}
	// Two answers are the same to the byte; neither is printed, as a page is long.
	void SameWhole(const std::string& One, const std::string& Other)
	{
		CHECK_EQ(One.size(), Other.size());
		CHECK(One == Other);
	}

	// How somebody was answered: given it (y), not (-), or asked to log in (0).
	char MarkOf(int Status) noexcept
	{
		if (Status == 200)
		{
			return 'y';
		}
		return Status == 401 ? '0' : '-';
	}

	// A page, whom it is for and how it stands, and who is given it: a stranger, a user, one with the role, one with a role built on
	// it, an editor, and the administrator, who has not the role. "Route" holds for the page, a picture on it and a form on it;
	// "Listed" for searching pages and for reading this one.
	struct FTableRow
	{
		const char *Opens, *Stands;
		std::string_view Site, Route, Listed;
	};
	constexpr auto Table = std::to_array<FTableRow>({
		{"everybody", "shown", "yyyyyy", "0yyyyy", "0yyyyy"},
		{"everybody", "down", "------", "0-----", "0---y-"},
		{"everybody", "waits", "------", "0-----", "0---y-"},
		{"people", "shown", "------", "0yyyyy", "0yyyyy"},
		{"people", "down", "------", "0-----", "0---y-"},
		{"people", "waits", "------", "0-----", "0---y-"},
		{"roles", "shown", "------", "0-yyy-", "0---y-"},
		{"roles", "down", "------", "0-----", "0---y-"},
		{"roles", "waits", "------", "0-----", "0---y-"},
		{"none", "shown", "------", "0---y-", "0---y-"}, // for roles, with none left
		{"none", "down", "------", "0-----", "0---y-"},
		{"none", "waits", "------", "0-----", "0---y-"},
	});

	st_id MakeRow(const FOpeningWorld& World, const FTableRow& Row, const std::string& Path, const std::string& Key)
	{
		const std::string Opens = Row.Opens;
		const std::string Stands = Row.Stands;
		FJsonDoc Values{{"name", Path}, {"path", Path}};
		if (Opens != "everybody")
		{
			Values.update(Opens == "people" ? FJsonDoc{{"opens", "people"}} : FJsonDoc{{"opens", "roles"}, {"role_ids", {World.Riders}}});
		}
		if (Stands == "waits")
		{
			Values["publish_at"] = "2199-01-01 00:00:00";
		}
		const st_id Page = World.Shown(Values, WithForm(Key));
		if (Stands == "down")
		{
			CHECK_EQ(World.TakeDown(Page).Error(), std::string());
		}
		if (Opens == "none")
		{
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["website.page"].Browse({Page}), Env.Vals({{"role_ids", FValue::Ids(std::vector<st_id>())}}));
				Env.Commit();
			});
		}
		return Page;
	}

	void TableTests()
	{
		Run("website opening: who is given a page, by whom it is for and whether it is shown, whatever way it is asked for", []
		{
			const FOpeningWorld World;
			const std::string Key = KeyOf(World.Added("The mill"));
			const std::array<const Server::FHeaders, 6> People{Server::FHeaders(), World.Reader, World.Rider, World.Guide, World.Writer, World.Admin};
			std::string Edition;
			for (const FTableRow& Row : Table)
			{
				const std::string Path = std::string(Row.Opens) + "-" + Row.Stands;
				const st_id Page = MakeRow(World, Row, Path, Key);
				Edition = Edition.empty() ? EditionIn(Visit("/site/" + Path).Body) : Edition; // of the first row, whose form all have
				std::map<std::string, std::string> Got;
				for (const Server::FHeaders& Who : People)
				{
					Got["site"] += MarkOf(Visit("/site/" + Path, Who).Status);
					Got["page"] += MarkOf(Opened(Who, "/" + Path).Status);
					Got["picture"] += MarkOf(Server::Handle("GET", PictureRoute + std::to_string(Page) + "/" + Key, "", Who).Status);
					Got["form"] += MarkOf(AskAs(Who, "POST", SendRoute, FormOn(Path, Edition)).Status);
					const FRemote Found = On(Who, "website.page", "search_read", {{"domain", {{"id", "=", Page}}}, {"fields", {"name"}}});
					Got["search"] += Found.Status == 200 && Found.Body.at("records").empty() ? '-' : MarkOf(Found.Status);
					Got["read"] += MarkOf(On(Who, "website.page", "read", {{"ids", {Page}}, {"fields", {"name"}}}).Status);
				}
				CHECK_EQ(Path + " site " + Got["site"], Path + " site " + std::string(Row.Site));
				for (const char* const Way : {"page", "picture", "form"})
				{
					CHECK_EQ(Path + " " + Way + " " + Got[Way], Path + " " + Way + " " + std::string(Row.Route));
				}
				for (const char* const Way : {"search", "read"})
				{
					CHECK_EQ(Path + " " + Way + " " + Got[Way], Path + " " + Way + " " + std::string(Row.Listed));
				}
			}
		});
	}

	void AlikeTests()
	{
		Run("website opening: a stranger finds a private page as one that is not there, to the byte, by an old address and in another language too", []
		{
			const FOpeningWorld World;
			FJsonDoc All = World.Shared();
			All["languages"] = ParseJson(R"([{"code": "en", "name": "English"}, {"code": "fr", "name": "Français"}])");
			World.Share(All, 0);
			const st_id Team = World.Shown({{"name", "Crew"}, {"path", "crew"}, {"opens", "people"}}, WithForm());
			CHECK_EQ(World.Write(World.Writer, Team, {{"path", "team"}}).Error(), std::string());
			World.Show(World.ForRiders("Ride"), WithForm());
			for (const std::string Address : {"team", "crew", "ride"})
			{
				for (const std::string Before : {"/site/", "/site/fr/"})
				{
					const Server::FReply Missing = Visit(Before + "none");
					CHECK_EQ(Missing.Status, 404);
					SameWhole(WholeOf(Visit(Before + Address), Address, "none"), WholeOf(Missing, Address, "none"));
					SameWhole(WholeOf(Visit(Before + Address, World.Rider), Address, "none"), WholeOf(Missing, Address, "none")); // nor does /site look at who asks
					SameWhole(WholeOf(Server::Handle("HEAD", Before + Address, "", {}), Address, "none"), WholeOf(Server::Handle("HEAD", Before + "none", "", {})));
				}
				const auto Sent = [](const std::string& Path)
				{ return WholeOf(Server::Handle("POST", "/site/assets/send", FormOn(Path, "00000000").dump(), {{Server::RemoteAddress, "10.2.0." + std::to_string(Path.size() + static_cast<unsigned char>(Path.front()))}})); };
				SameWhole(Sent(Address), Sent("none"));
			}
		});

		Run("website opening: whoever may not open a page is told the same as where there is none", []
		{
			const FOpeningWorld World;
			World.Show(World.ForRiders("Ride"), WithForm());
			const st_id Down = World.Shown({{"name", "Down"}, {"opens", "people"}}, WithForm());
			CHECK_EQ(World.TakeDown(Down).Error(), std::string());
			const Server::FReply Missing = Opened(World.Reader, "/none");
			CHECK_EQ(Missing.Status, 404);
			CHECK_EQ(FJsonDoc::parse(Missing.Body).at("error").at("message").get<std::string>(), std::string(NoPageToOpen));
			for (const char* const Path : {"/ride", "/down", "/ride/", "/fr/ride", "/../ride", "/%2Fride", "/ride%2F", "/assets/site.css", "/sitemap.xml", "/RIDE"})
			{
				SameWhole(WholeOf(Opened(World.Reader, Path)), WholeOf(Missing));
			}
			const auto Sent = [&](const char* Path)
			{ return WholeOf(Server::Handle("POST", SendRoute, FormOn(Path, "00000000").dump(), World.Reader)); };
			SameWhole(Sent("ride"), Sent("none"));
		});
	}

	// The names of the roles that the settings of all apps answer for, as the sources say them.
	std::set<std::string> NamesAfter(const std::filesystem::path& File, std::string_view Mark, char End)
	{
		const std::ifstream In(File, std::ios::binary);
		std::stringstream Bytes;
		Bytes << In.rdbuf();
		const std::string Text = Bytes.str();
		std::set<std::string> Out;
		for (size_t At = Text.find(Mark); At != std::string::npos; At = Text.find(Mark, At))
		{
			At += Mark.size();
			Out.insert(Text.substr(At, Text.find(End, At) - At));
		}
		return Out;
	}
	template <class VisitType>
	void ForEachSource(const std::filesystem::path& Folder, const VisitType& Visit)
	{
		for (const auto& Entry : std::filesystem::recursive_directory_iterator(Folder))
		{
			if (Entry.path().extension() == ".h" || Entry.path().extension() == ".cpp")
			{
				Visit(Entry.path());
			}
		}
	}

	void SourceTests()
	{
		Run("website opening: no page is kept to a role that a setting answers for, whichever app has that setting", []
		{
			std::set<std::string> Switches;
			ForEachSource(STRATA_SOURCE_DIR "/apps", [&](const std::filesystem::path& File)
			{ Switches.merge(NamesAfter(File, "ImpliedGroup(\"", '"')); });
			CHECK(Switches.size() >= 10);
			// The list in Opening.cpp: what stands in quotes in the function that gives it.
			const std::set<std::string> Functions = NamesAfter(STRATA_SOURCE_DIR "/apps/website/Opening.cpp", "RolesOfSwitches() noexcept", '}');
			CHECK_EQ(Functions.size(), size_t{1});
			std::set<std::string> Listed;
			const std::string List = Functions.empty() ? std::string() : *Functions.begin();
			for (size_t At = List.find('"'); At != std::string::npos; At = List.find('"', At + 1))
			{
				const size_t End = List.find('"', At + 1);
				Listed.insert(List.substr(At + 1, End - At - 1));
				At = End;
			}
			CHECK_EQ(FStrings(Listed.begin(), Listed.end()), FStrings(Switches.begin(), Switches.end()));
		});

		Run("website opening: only these files ask for pages by themselves, each for a reason of its own", []
		{
			// Whoever looks for pages for visitors begins with PagesForEverybody(), or asks MayOpen.
			const std::map<std::string, std::string> Known{
				{"Addresses.cpp", "old addresses and the sitemap: both begin with PagesForEverybody()"},
				{"Messages.cpp", "whether the page of a message is private at the instant it is kept"},
				{"Opening.cpp", "decides who may open a page"},
				{"OpeningRoutes.cpp", "the page of a picture, which MayOpen is asked for"},
				{"Page.cpp", "PublishedAt begins with PagesForEverybody(); the rest is for the editors, or looks for a free address"},
				{"PageDrawing.cpp", "how long the published pages get, which only an editor is told"},
				{"PageTold.cpp", "what the assistant is told of other pages: begins with PagesForEverybody()"},
				{"Picture.cpp", "which pictures the pages show, to mark and to keep them"},
				{"Removal.cpp", "what leads to a page, for its editors"},
				{"Website.cpp", "the page an editor draws"}};
			std::set<std::string> Found;
			ForEachSource(STRATA_SOURCE_DIR "/apps", [&](const std::filesystem::path& File)
			{
				if (!NamesAfter(File, "[\"website.page\"", ']').empty())
				{
					Found.insert(File.filename().string());
				}
			});
			FStrings Expected;
			std::ranges::transform(Known, std::back_inserter(Expected), &std::pair<const std::string, std::string>::first);
			CHECK_EQ(FStrings(Found.begin(), Found.end()), Expected);
		});
	}

	void SystemTests()
	{
		Run("website opening: what works as the system opens no page to somebody who may not open it", []
		{
			const FOpeningWorld World;
			World.Show(World.ForRiders("Ride"), WithForm());
			const Core::FRouteDef* Route = nullptr;
			for (const Core::FAppDef* App : Core::TheRuntime().Apps.Mounted())
			{
				for (const Core::FRouteDef& One : App->Routes)
				{
					Route = One.Prefix == PageRoute ? &One : Route;
				}
			}
			CHECK(Route != nullptr);
			// The route's own function, given the system's rights of this person in the place of theirs.
			const auto AskedInside = [&](st_id Who)
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(Who);
				const std::string Method = "GET";
				const std::string Path = std::string(PageRoute) + "/ride";
				const st_route_request Request{.method = Method.data(), .method_len = Method.size(), .path = Path.data(), .path_len = Path.size(), .body = nullptr, .body_len = 0};
				st_route_reply Reply{};
				Route->FunctionPointer(FEnv(Handle.get()).Sudo().Raw(), &Request, &Reply);
				return Reply.status;
			};
			CHECK_EQ(AskedInside(World.Nia), 404);
			CHECK_EQ(AskedInside(World.Sal), 200); // an editor
		});

		Run("website opening: a role that a setting answers for, put on a page by hand, opens it to nobody who has not got it", []
		{
			const FOpeningWorld World;
			const st_id Late = NamedRole("late");
			World.Show({{"name", "Late"}, {"opens", "roles"}, {"role_ids", {Late}}}, WithForm());
			CHECK_EQ(Opened(World.Reader, "/late").Status, 404);
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Base::Search(Env["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = "base"}, {.Field = "name", .OperatorCode = ST_EQ, .Value = "group_multi_company"}}));
				Base::Write(Base::Search(Env["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = "tests"}, {.Field = "name", .OperatorCode = ST_EQ, .Value = "late"}}), Env.Vals({{"module", "base"}, {"name", "group_multi_company"}}));
				Env.Commit();
			});
			for (const bool bOn : {true, false})
			{
				MultiCompany(bOn);
				CHECK_EQ(Opened(World.Reader, "/late").Status, 404);
				CHECK_EQ(Opened(World.Writer, "/late").Status, 200);
			}
			CHECK_EQ(World.Make({{"name", "Other"}, {"opens", "roles"}, {"role_ids", {Late}}}).Error(), std::string(OddRole));
		});
	}

	// The entries of the menu and the links the tests look for.
	FJsonDoc WithPrivateLinks(FJsonDoc All)
	{
		All["languages"] = ParseJson(R"([{"code": "en", "name": "English"}, {"code": "fr", "name": "Français"}])");
		All["header"].update(ParseJson(R"({"label": "Go there", "to": "/site/team"})"));
		All["menu"] = ParseJson(R"([
			{"id": "m1", "title": "Entry team", "to": "/site/team?from=menu"}, {"id": "m2", "title": "Entry part", "to": "/site/fr/ride#part"}, {"id": "m3", "title": "Entry old", "to": "/site/crew/"},
			{"id": "m4", "title": "Entry all gone", "to": "", "list": [{"id": "m5", "title": "Entry below", "to": "/site/ride/"}]},
			{"id": "m6", "title": "Entry some left", "to": "", "list": [{"id": "m7", "title": "Entry kept", "to": "/site/open"}, {"id": "m8", "title": "Entry gone", "to": "/site/ride"}]},
			{"id": "m9", "title": "Entry later", "to": "/site/later"}, {"id": "m10", "title": "Entry open", "to": "/site/open"}, {"id": "m11", "title": "Entry nowhere", "to": "/site/nowhere"}])");
		const FJsonDoc Below = PageOf(ParseJson(R"([{"type": "words", "text": [{"t": "Below", "to": "/site/ride#below"}]}])"));
		All["footer"] = Below.at("sections");
		return All;
	}
	// The titles of the entries a menu shows.
	std::string EntriesOf(const std::string& Html)
	{
		const std::string Header = InTag(Html, "header");
		std::string Out;
		for (const char* const Name : {"team", "part", "old", "all gone", "below", "some left", "kept", "gone", "later", "open", "nowhere"})
		{
			Out += Has(Header, std::string(">Entry ") + Name + "<") ? std::string(Name) + "," : std::string();
		}
		return Out;
	}

	void MenuTests()
	{
		Run("website opening: the menu shows each reader the pages they may open, and links to private pages say where to log in", []
		{
			const FOpeningWorld World;
			const st_id Team = World.Shown({{"name", "Crew"}, {"path", "crew"}, {"opens", "people"}}, WithForm());
			CHECK_EQ(World.Write(World.Writer, Team, {{"path", "team"}}).Error(), std::string());
			World.Show(World.ForRiders("Ride"), WithForm());
			World.Show({{"name", "Open"}}, PageOf(ParseJson(R"([{"type": "words", "text": [
				{"t": "a", "to": "/site/team"}, {"t": "b", "to": "/site/team?x=1#who"}, {"t": "c", "to": "/site/ride?login"}, {"t": "d", "to": "/sites"}, {"t": "e", "to": "https://other.example/site/team"}, {"t": "f", "to": "/site/open"}, {"t": "g", "to": "/site/fr/crew/"}]},
				{"type": "button", "label": "h", "to": "/site/later#at"}])")));
			CHECK_EQ(World.Make({{"name", "Later"}, {"opens", "people"}}).Error(), std::string());
			World.Share(WithPrivateLinks(World.Shared()), 0);
			const std::string Open = Visit("/site/open").Body;
			CHECK_EQ(EntriesOf(Open), std::string("some left,kept,open,nowhere,"));
			CHECK_EQ(EntriesOf(Visit("/site/none").Body), std::string("some left,kept,open,nowhere,"));
			CHECK_EQ(EntriesOf(Opened(World.Reader, "/team").Body), std::string("team,old,some left,kept,open,nowhere,"));
			CHECK_EQ(EntriesOf(Opened(World.Rider, "/team").Body), std::string("team,part,old,all gone,below,some left,kept,gone,open,nowhere,"));
			for (const char* const Link : {"/site/team?login", "/site/team?x=1&amp;login#who", "/site/ride?login", "/sites", "https://other.example/site/team", "/site/open", "/site/fr/crew/?login", "/site/later?login#at", "/site/ride?login#below"})
			{
				CHECK_EQ(Drawn(Open, "href=\"" + std::string(Link) + "\""), "href=\"" + std::string(Link) + "\"");
			}
			CHECK(Has(InTag(Open, "header"), "href=\"/site/team?login\"")); // its button
			CHECK(Has(Opened(World.Rider, "/team").Body, "href=\"/site/team?from=menu\""));
		});

		Run("website opening: a private page is in no sitemap, whatever becomes of the rule for visitors", []
		{
			const FOpeningWorld World;
			SetOwnAddress("https://example.com");
			World.Show({{"name", "Open"}}, WithForm());
			World.Show({{"name", "Team"}, {"opens", "people"}}, WithForm());
			World.Show(World.ForRiders("Ride"), WithForm());
			const auto Listed = []
			{
				const std::string Map = Visit("/site/sitemap.xml").Body;
				return std::string(Has(Map, "/site/open<") ? "open " : "") + (Has(Map, "/site/team<") ? "team " : "") + (Has(Map, "/site/ride<") ? "ride " : "");
			};
			CHECK_EQ(Listed(), std::string("open "));
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env.Ref("website.website_page_published_rule"), Env.Vals({{"active", false}}));
				Env.Commit();
			});
			CHECK_EQ(Listed(), std::string("open "));
		});
	}

	void LinkTests()
	{
		Run("website opening: a link with the website's own address before it leads to a private page as one without", []
		{
			const FOpeningWorld World;
			SetOwnAddress("https://Example.com");
			World.Show({{"name", "Team"}, {"opens", "people"}}, WithForm());
			World.Show({{"name", "Open"}}, PageOf(ParseJson(R"([{"type": "words", "text": [{"t": "a", "to": "https://example.com/site/team#who"}, {"t": "b", "to": "https://example.com.other/site/team"}]}])")));
			FJsonDoc All = World.Shared();
			All["menu"] = ParseJson(R"([{"id": "m1", "title": "Entry team", "to": "https://example.COM/site/team"}, {"id": "m2", "title": "Entry open", "to": "https://example.com.other/site/team"}])");
			World.Share(All, 0);
			const std::string Open = Visit("/site/open").Body;
			CHECK_EQ(EntriesOf(Open), std::string("open,"));
			CHECK(Has(Open, "href=\"https://example.com/site/team?login#who\"") && Has(Open, "href=\"https://example.com.other/site/team\""));
			CHECK_EQ(EntriesOf(Opened(World.Reader, "/team").Body), std::string("team,open,"));
		});

		Run("website opening: where an app has a page at the address of a private one, links go on leading to the app's", []
		{
			const FWebsiteWorld World({"tshop"}); // WebsitePartTests.cpp: it has a page at "shop"
			World.Release(World.Home, PageOf(ParseJson(R"([{"type": "words", "text": [{"t": "a", "to": "/site/shop"}]}])")), 0);
			FJsonDoc All = World.Shared();
			All["menu"] = ParseJson(R"([{"id": "m1", "title": "Entry open", "to": "/site/shop"}])");
			World.Share(All, 0);
			const std::string Before = Visit("/site").Body;
			CHECK_EQ(EntriesOf(Before), std::string("open,"));
			const FRemote Made = On(World.Writer, "website.page", "create", {{"values", {{"name", "Shop"}, {"path", "shop"}, {"opens", "people"}}}});
			CHECK_EQ(Made.Error(), std::string());
			CHECK(Visit("/site").Body == Before);
			World.Release(Made.Body.at("id").get<st_id>(), WithForm(), 0);
			CHECK(Visit("/site").Body == Before);
			CHECK(Has(Visit("/site/shop").Body, "The shop"));
		});
	}

	void FrontTests()
	{
		Run("website opening: the front page is for everybody, whichever of the two is written first", []
		{
			const FOpeningWorld World;
			World.Release(World.Home, WithForm(), 0);
			CHECK_EQ(World.Write(World.Writer, World.Home, {{"opens", "people"}}).Error(), std::string(FrontIsForAll));
			const st_id Team = World.Shown({{"name", "Team"}, {"opens", "people"}}, WithForm());
			const FRemote Moved = On(World.Writer, "website.page", "call/make_front_page", {{"ids", {Team}}, {"args", FJsonDoc::array()}});
			CHECK_EQ(Moved.Error(), std::string("The front page is for everybody. Show this page to everybody first."));
			CHECK_EQ(World.Write(World.Writer, World.Home, {{"path", "home"}}).Error(), std::string()); // so that the address is free
			CHECK_EQ(World.Write(World.Writer, Team, {{"path", ""}}).Error(), std::string(FrontIsForAll));
			CHECK_EQ(World.Write(World.Writer, World.Home, {{"path", ""}, {"opens", "people"}}).Error(), std::string(FrontIsForAll));
			CHECK_EQ(World.Write(World.Writer, Team, {{"path", ""}, {"opens", "everybody"}}).Error(), std::string());
			CHECK_EQ(Visit("/site").Status, 200);
		});

		Run("website opening: the assistant is told nothing of a private page, and changes none", []
		{
			constexpr TMethod<std::string_view(int64_t, std::string_view, std::string_view)> TellAssistant{"_tell_assistant"};
			constexpr TMethod<std::string_view(int64_t, std::string_view, std::string_view, std::string_view)> WithAnswer{"_with_answer"};
			const FOpeningWorld World;
			const st_id Open = World.Shown({{"name", "Open"}}, WithForm());
			const st_id Team = World.Shown({{"name", "Team"}, {"opens", "people"}}, WithForm());
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
			const FEnv Env(Handle.get());
			const FRecordset Versions = Env["website.page.version"];
			const std::string Text = WithForm().dump();
			const std::string Told(TellAssistant(Versions, Open, Text, ""));
			CHECK(Has(Told, "/site/open") && !Has(Told, "/site/team"));
			CHECK_ERROR("The assistant does not work on private pages.", TellAssistant(Versions, Team, Text, ""));
			CHECK_ERROR("The assistant does not work on private pages.", WithAnswer(Versions, Team, Text, R"({"changes": []})", ""));
		});
	}

	void RoleTests()
	{
		Run("website opening: a page for roles has one to twenty of them, each of which code can name", []
		{
			const FOpeningWorld World;
			std::vector<st_id> Many;
			for (int Nth = 0; Nth < 21; ++Nth)
			{
				Many.push_back(NamedRole("many_" + std::to_string(Nth)));
			}
			const auto WithRoles = [&](size_t Count)
			{ return World.Make({{"name", "Page"}, {"opens", "roles"}, {"role_ids", std::vector<st_id>(Many.begin(), Many.begin() + static_cast<std::ptrdiff_t>(Count))}}).Error(); };
			CHECK_EQ(WithRoles(0), std::string(NoRole));
			CHECK_EQ(World.Make({{"name", "Page"}, {"opens", "roles"}}).Error(), std::string(NoRole));
			CHECK_EQ(WithRoles(1), std::string());
			CHECK_EQ(WithRoles(20), std::string());
			CHECK_EQ(WithRoles(21), std::string("Choose 20 roles at the most."));
			st_id Nameless = 0;
			AsSystem([&](FEnv& Env)
			{
				Nameless = Base::Create(Env["res.groups"], Env.Vals({{"name", "Nameless"}})).Id();
				Env.Commit();
			});
			CHECK_EQ(World.Make({{"name", "Page"}, {"opens", "roles"}, {"role_ids", {Nameless}}}).Error(), std::string(OddRole));
			const st_id Ride = World.Make(World.ForRiders("Ride")).Body.at("id").get<st_id>();
			CHECK_EQ(World.Write(World.Second, Ride, {{"role_ids", FJsonDoc::array()}}).Error(), std::string(NoRole));
			CHECK_EQ(OpensOf(Ride), std::string("roles 1"));
			for (const char* const Opens : {"people", "everybody"}) // another choice leaves no role behind
			{
				CHECK_EQ(World.Write(World.Second, Ride, {{"opens", "roles"}, {"role_ids", {World.Riders}}}).Error(), std::string());
				CHECK_EQ(World.Write(World.Second, Ride, {{"opens", Opens}}).Error(), std::string());
				CHECK_EQ(OpensOf(Ride), std::string(Opens) + " 0");
			}
			CHECK_EQ(World.Write(World.Second, Ride, {{"role_ids", {World.Riders}}}).Error(), std::string()); // a page for everybody has none
			CHECK_EQ(OpensOf(Ride), std::string("everybody 0"));
		});

		Run("website opening: only who manages access rights keeps a page to roles or opens it again, and every editor does the rest", []
		{
			const FOpeningWorld World;
			const FJsonDoc Riders = World.ForRiders("Mine");
			const auto Made = [&](const FJsonDoc& Values)
			{ return On(World.Writer, "website.page", "create", {{"values", Values}}); };
			CHECK_EQ(Made({{"name", "Mine"}, {"opens", "roles"}}).Error(), std::string(OnlyRoleKeepers));
			CHECK(Made(Riders).Status != 200 && Made({{"name", "Mine"}, {"role_ids", {World.Riders}}}).Status != 200);
			CHECK_EQ(On(World.Writer, "website.page", "create", {{"values", {{"name", "Mine"}}}, {"context", {{"default_opens", "roles"}}}}).Error(), std::string(OnlyRoleKeepers));
			const st_id Open = World.Shown({{"name", "Open"}}, WithForm());
			CHECK_EQ(World.Write(World.Writer, Open, {{"opens", "roles"}}).Error(), std::string(OnlyRoleKeepers));
			CHECK(World.Write(World.Writer, Open, {{"role_ids", {World.Riders}}}).Status != 200);
			CHECK_EQ(World.Write(World.Writer, Open, {{"opens", "people"}}).Error(), std::string());
			CHECK_EQ(World.Write(World.Writer, Open, {{"opens", "everybody"}}).Error(), std::string());
			const st_id Ride = World.Shown(World.ForRiders("Ride"), WithForm());
			for (const char* const Opens : {"people", "everybody", "roles"})
			{
				CHECK_EQ(World.Write(World.Writer, Ride, {{"opens", Opens}}).Error(), std::string(OnlyRoleKeepers));
			}
			CHECK_EQ(OpensOf(Ride), std::string("roles 1"));
			const auto Copied = [&](const FJsonDoc& Values)
			{ return On(World.Writer, "website.page", "copy", {{"ids", {Ride}}, {"values", Values}}); };
			CHECK_EQ(Copied({{"name", "Copy"}, {"opens", "everybody"}}).Error(), std::string(OnlyRoleKeepers));
			CHECK_EQ(Copied({{"name", "Copy"}}).Error(), std::string());
			const FJsonDoc Copy = On(World.Writer, "website.page", "search_read", {{"domain", {{"name", "=", "Copy"}}}, {"fields", {"opens", "is_published"}}}).Body.at("records");
			CHECK(Copy.size() == 1 && Copy[0]["is_published"] == false);
			CHECK_EQ(OpensOf(Copy.at(0).at("id").get<st_id>()), std::string("roles 1"));
			CHECK_EQ(World.Write(World.Writer, Ride, {{"name", "Rides"}, {"path", "rides"}}).Error(), std::string());
			CHECK_EQ(World.TakeDown(Ride).Error(), std::string());
			World.Release(Ride, WithForm(), 1);
			CHECK_EQ(Opened(World.Rider, "/rides").Status, 200);
			CHECK_EQ(On(World.Writer, "website.page", "unlink", {{"ids", {Ride}}}).Error(), std::string());
			CHECK_EQ(Opened(World.Rider, "/rides").Status, 404);
		});

		Run("website opening: a page whose only role was deleted is for the editors, who go on with it as with any other", []
		{
			const FOpeningWorld World;
			const st_id Gone = NamedRole("gone");
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"group_ids", FValue::Ids(&Gone, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			const st_id Page = World.Shown({{"name", "Gone"}, {"opens", "roles"}, {"role_ids", {Gone}}}, WithForm());
			CHECK_EQ(Opened(World.Reader, "/gone").Status, 200);
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["res.groups"].Browse({Gone}));
				Env.Commit();
			});
			CHECK_EQ(OpensOf(Page), std::string("roles 0"));
			CHECK_EQ(Opened(World.Reader, "/gone").Status, 404);
			CHECK_EQ(Visit("/site/gone").Status, 404);
			CHECK_EQ(Opened(World.Writer, "/gone").Status, 200);
			CHECK_EQ(World.Write(World.Writer, Page, {{"name", "Still"}, {"path", "still"}}).Error(), std::string());
			CHECK_EQ(World.TakeDown(Page).Error(), std::string());
			World.Release(Page, WithForm(), 1);
			CHECK_EQ(Opened(World.Writer, "/still").Status, 200);
			CHECK_EQ(On(World.Writer, "website.page", "copy", {{"ids", {Page}}}).Error(), std::string());
			CHECK_EQ(World.Write(World.Second, Page, {{"opens", "roles"}}).Error(), std::string(NoRole)); // who says it anew says for whom
		});
	}

	void PictureTests()
	{
		Run("website opening: a picture on private pages alone is not there for strangers, until something public shows it", []
		{
			const FOpeningWorld World;
			const FJsonDoc Mill = World.Added("The mill");
			const FJsonDoc Never = World.Added("Never shown");
			const std::string Key = KeyOf(Mill);
			const auto Stands = [&]
			{
				const int Status = Visit(AddressOf(Mill)).Status;
				CHECK_EQ(IsMarked(Mill), Status == 404);
				return Status;
			};
			CHECK_EQ(Stands(), 200);
			const st_id Team = World.Shown({{"name", "Team"}, {"opens", "people"}}, WithForm(Key));
			CHECK_EQ(Stands(), 404);
			CHECK_EQ(Visit(AddressOf(Never)).Status, 200); // it never was on one
			const std::string Html = Opened(World.Reader, "/team").Body;
			CHECK(Has(Html, "<img src=\"" + std::string(PictureRoute) + std::to_string(Team) + "/" + Key + "\"") && !Has(Html, "/site/assets/picture/"));
			const st_id Open = World.Shown({{"name", "Open"}}, WithForm(Key)); // on a public page too
			CHECK_EQ(Stands(), 200);
			CHECK(Has(Opened(World.Reader, "/team").Body, "<img src=\"" + AddressOf(Mill) + "\""));
			World.Release(Open, WithForm(), 1);
			CHECK_EQ(Stands(), 404);
			CHECK_EQ(World.Write(World.Writer, Team, {{"opens", "everybody"}}).Error(), std::string()); // moved to where all see it, and back
			CHECK_EQ(Stands(), 200);
			CHECK_EQ(World.Write(World.Writer, Team, {{"opens", "people"}}).Error(), std::string());
			CHECK_EQ(Stands(), 404);
			FJsonDoc All = World.Shared();
			const FJsonDoc Before = All;
			All["header"]["art"] = PictureNamed(Mill);
			World.Share(All, 0);
			CHECK_EQ(Stands(), 200);
			World.Share(Before, 1);
			CHECK_EQ(Stands(), 404);
			CHECK_EQ(World.Write(World.Writer, Open, {{"picture", PictureNamed(Mill)}}).Error(), std::string()); // for shared links
			CHECK_EQ(Stands(), 200);
			CHECK_EQ(World.TakeDown(Open).Error(), std::string());
			CHECK_EQ(Stands(), 404);
		});

		Run("website opening: a picture that was private stays so when its page is changed, taken down, published again or deleted", []
		{
			const FOpeningWorld World;
			const FJsonDoc Mill = World.Added("The mill");
			const FJsonDoc Early = World.Added("Cut early", PartOf(Mill)); // before the page is there
			const st_id Team = World.Shown({{"name", "Team"}, {"opens", "people"}}, WithForm(KeyOf(Mill)));
			const FJsonDoc Late = World.Added("Cut late", PartOf(Mill));
			const auto NoneIsThere = [&]
			{
				for (const FJsonDoc* const One : {&Mill, &Early, &Late})
				{
					CHECK_EQ(Visit(AddressOf(*One)).Status, 404);
				}
			};
			NoneIsThere();
			World.Release(Team, WithForm(KeyOf(Late)), 1); // cut anew
			NoneIsThere();
			CHECK_EQ(World.TakeDown(Team).Error(), std::string());
			NoneIsThere();
			World.Release(Team, WithForm(), 2); // replaced
			NoneIsThere();
			CHECK_EQ(On(World.Writer, "website.page", "unlink", {{"ids", {Team}}}).Error(), std::string());
			NoneIsThere();
			World.Show({{"name", "Open"}}, WithForm(KeyOf(Early)));
			CHECK_EQ(Visit(AddressOf(Early)).Status, 200); // the one that is shown, and no other of its kind
			CHECK_EQ(Visit(AddressOf(Mill)).Status, 404);
			CHECK_EQ(Visit(AddressOf(Late)).Status, 404);
		});

		Run("website opening: a part of a public picture is marked from the start where another part of it is on a private page", []
		{
			const FOpeningWorld World;
			const FJsonDoc Mill = World.Added("The mill");
			World.Show({{"name", "Open"}}, WithForm(KeyOf(Mill)));
			const FJsonDoc First = World.Added("First part", PartOf(Mill));
			CHECK(!IsMarked(First));
			World.Show({{"name", "Team"}, {"opens", "people"}}, WithForm(KeyOf(First)));
			const FJsonDoc Second = World.Added("Second part", PartOf(Mill));
			CHECK_EQ(Visit(AddressOf(Mill)).Status, 200);
			CHECK_EQ(Visit(AddressOf(First)).Status, 404);
			CHECK_EQ(Visit(AddressOf(Second)).Status, 404);
		});

		Run("website opening: a picture is given out with the page that shows it alone, and to editors", []
		{
			const FOpeningWorld World;
			const FJsonDoc Mill = World.Added("The mill");
			const FJsonDoc Boat = World.Added("The boat");
			const st_id Team = World.Shown({{"name", "Team"}, {"opens", "people"}, {"picture", PictureNamed(Boat)}}, WithForm());
			const st_id Ride = World.Shown(World.ForRiders("Ride"), WithForm(KeyOf(Mill)));
			const auto Given = [&](const Server::FHeaders& Who, const std::string& Page, const std::string& Key, const char* Method = "GET")
			{ return Server::Handle(Method, PictureRoute + Page + "/" + Key, "", Who).Status; };
			CHECK_EQ(Given(World.Reader, std::to_string(Team), KeyOf(Boat)), 200);
			CHECK_EQ(Given(World.Reader, std::to_string(Team), KeyOf(Mill)), 404); // another page's
			CHECK_EQ(Given(World.Reader, std::to_string(Ride), KeyOf(Mill)), 404);
			CHECK_EQ(Given(World.Rider, std::to_string(Ride), KeyOf(Mill)), 200);
			CHECK_EQ(Given(World.Rider, std::to_string(Ride), KeyOf(Mill), "POST"), 405);
			CHECK_EQ(Given(World.Writer, "0", KeyOf(Mill)), 200);
			CHECK_EQ(Given(World.Rider, "0", KeyOf(Mill)), 404);
			CHECK_EQ(Given({}, "0", KeyOf(Mill)), 401);
			for (const char* const Page : {"", "-1", "00x", "99999999999999999999", "9999999"})
			{
				CHECK_EQ(Given(World.Rider, Page, KeyOf(Mill)), 404);
			}
			CHECK_EQ(Given(World.Writer, "0", ""), 404);
			CHECK_EQ(Given(World.Writer, "0", "../" + KeyOf(Mill)), 404);
			const Server::FReply File = Server::Handle("GET", PictureRoute + std::string("0/") + KeyOf(Mill), "", World.Writer);
			CHECK(File.Body == std::string(Png) && File.Header("Content-Type") == "image/png");
			const FRemote Drawn = Draw(World.Writer, Ride, WithForm(KeyOf(Mill)));
			CHECK_EQ(Drawn.Error(), std::string());
			CHECK(Has(Drawn.Body.at("html").get<std::string>(), "<img src=\"" + std::string(PictureRoute) + "0/" + KeyOf(Mill) + "\""));
		});

		Run("website opening: nobody marks a picture or a message by hand", []
		{
			const FOpeningWorld World;
			CHECK_EQ(World.Add(World.Writer, "By hand", Png, {{"is_private", true}}).Status, 422);
			const FJsonDoc Mill = World.Added("The mill");
			CHECK_EQ(On(World.Writer, "website.picture", "write", {{"ids", {Mill["id"]}}, {"values", {{"is_private", true}}}}).Status, 422);
			World.Release(World.Home, WithForm(), 0);
			CHECK_EQ(AskAs({}, "POST", "/site/assets/send", FormOn("", EditionAt(""))).Error(), std::string());
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
			const FEnv Env(Handle.get());
			const FRecordset Message = Base::Search(Env["website.message"], FDomain().Limit(1));
			CHECK_ERROR("The server alone says which page a message came from.", Base::Write(Message, Env.Vals({{"is_private", true}})));
			CHECK_ERROR("The server alone says which page a message came from.", Base::Write(Message, Env.Vals({{"page_id", FValue()}})));
			CHECK_ERROR("A picture stays what it is.", Base::Write(Env["website.picture"].Browse({Mill["id"].get<st_id>()}), Env.Vals({{"is_private", true}})));
			const st_id File = Base::AddFile(Env, "hills.png", "\x89PNG\r\n\x1a\n more").Id();
			const FRecordset Marked = Base::Create(Env["website.picture"], Env.Vals({{"name", "By an app"}, {"picture", FValue::Ref(File)}, {"is_private", true}}));
			CHECK(!Marked.Get("is_private").AsBool());
		});
	}

	void FormTests()
	{
		Run("website opening: one person sends twenty forms in ten minutes, and keeps nobody else from sending", []
		{
			const FOpeningWorld World;
			World.Show({{"name", "Team"}, {"opens", "people"}}, WithForm());
			const FJsonDoc Form = FormOn("team", EditionIn(Opened(World.Reader, "/team").Body));
			const auto Send = [&](const Server::FHeaders& Who)
			{ return AskAs(Who, "POST", SendRoute, Form); };
			for (int Nth = 0; Nth < 20; ++Nth)
			{
				CHECK_EQ(Send(World.Reader).Status, 200);
			}
			CHECK_EQ(Send(World.Reader).Status, 429);
			const FRemote Another = Send(World.Rider);
			CHECK_EQ(Another.Error(), std::string());
			CHECK(Another.Body == FJsonDoc({{"thanks", "Soon."}, {"onward", ""}}));
			CHECK_EQ(AskAs(World.Rider, "GET", SendRoute).Status, 405);
			CHECK_EQ(AskAs(World.Rider, "POST", SendRoute, {{"to", "sale.order"}, {"path", "team"}}).Status, 404); // no form of the page's
			CHECK_EQ(AskAs(World.Rider, "POST", SendRoute, FormOn("team", "00000000")).Status, 422);
		});

		Run("website opening: what was sent from a private page is marked, also when the page became so later, and stays marked", []
		{
			const FOpeningWorld World;
			FJsonDoc All = World.Shared();
			FJsonDoc Footer = WithForm()["sections"];
			Footer[0]["items"][1]["id"] = "f2";
			All["footer"] = Footer;
			World.Share(All, 0);
			const st_id Open = World.Shown({{"name", "Open"}}, WithForm());
			World.Show({{"name", "Team"}, {"opens", "people"}}, WithForm());
			const std::string Edition = EditionIn(Visit("/site/open").Body);
			CHECK_EQ(AskAs({}, "POST", "/site/assets/send", FormOn("open", Edition)).Error(), std::string());
			CHECK_EQ(AskAs(World.Reader, "POST", SendRoute, FormOn("team", Edition)).Error(), std::string());
			FJsonDoc Below = FormOn("team", Edition);
			Below["form"] = "f2";
			CHECK_EQ(AskAs(World.Reader, "POST", SendRoute, Below).Error(), std::string());
			CHECK_EQ(MarksOfMessages(), std::string("open+page private+page private+page "));
			CHECK_EQ(World.Write(World.Writer, Open, {{"opens", "people"}}).Error(), std::string());
			CHECK_EQ(MarksOfMessages(), std::string("private+page private+page private+page "));
			CHECK_EQ(World.Write(World.Writer, Open, {{"opens", "everybody"}}).Error(), std::string());
			CHECK_EQ(MarksOfMessages(), std::string("private+page private+page private+page "));
			CHECK_EQ(On(World.Writer, "website.page", "unlink", {{"ids", {Open}}}).Error(), std::string());
			CHECK_EQ(MarksOfMessages(), std::string("private private+page private+page "));
		});
	}

	void RouteTests()
	{
		Run("website opening: a private page is drawn for its people, in the language of its address, and says nothing for search engines", []
		{
			const FOpeningWorld World;
			SetOwnAddress("https://example.com");
			FJsonDoc All = World.Shared();
			All["languages"] = ParseJson(R"([{"code": "en", "name": "English"}, {"code": "fr", "name": "Français"}])");
			World.Share(All, 0);
			FJsonDoc Content = WithForm();
			Content["texts"] = ParseJson(R"({"fr": {"Only here": "Ici seulement"}})");
			const st_id Team = World.Shown({{"name", "Crew"}, {"path", "crew"}, {"opens", "people"}, {"description", "Not for all"}}, Content);
			CHECK_EQ(World.Write(World.Writer, Team, {{"path", "team"}}).Error(), std::string());
			const Server::FReply Page = Opened(World.Reader, "/team");
			CHECK_EQ(Page.Status, 200);
			CHECK_EQ(Page.Header("Content-Type"), std::string("text/html; charset=utf-8"));
			CHECK(Has(Page.Header("Content-Security-Policy"), "script-src 'self'") && Has(Page.Header("Content-Security-Policy"), "connect-src 'self'") && Has(Page.Header("Content-Security-Policy"), "default-src 'none'"));
			CHECK(Has(Page.Body, "Only here") && Has(Page.Body, "<html lang=\"en\"") && Has(Page.Body, "data-path=\"team\"") && Has(Page.Body, "<meta name=\"robots\" content=\"noindex\">"));
			for (const char* const Told : {"og:", "rel=\"canonical\"", "rel=\"alternate\"", "Not for all", "data-first-visit", "data-section", "data-label", "typed-words"})
			{
				CHECK_EQ(std::string(Has(Page.Body, Told) ? Told : ""), std::string());
			}
			const Server::FReply French = Opened(World.Reader, "/fr/team");
			CHECK(French.Status == 200 && Has(French.Body, "Ici seulement") && Has(French.Body, "<html lang=\"fr\"") && Has(French.Body, "data-path=\"fr/team\""));
			SameWhole(WholeOf(Opened(World.Reader, "/crew")), WholeOf(Page)); // drawn where it stands now, and leading nowhere
			SameWhole(WholeOf(Opened(World.Reader, "/team/")), WholeOf(Page));
			SameWhole(WholeOf(Opened(World.Reader, "/team", std::string(2001, 'x'))), WholeOf(Page)); // a query that long is none
		});

		Run("website opening: the route answers who is logged in and only reads, and nothing it says is kept", []
		{
			const FOpeningWorld World;
			World.Show({{"name", "Team"}, {"opens", "people"}}, WithForm());
			CHECK_EQ(Opened({}, "/team").Status, 401);
			CHECK_EQ(Opened({}, "/none").Status, 401);
			CHECK_EQ(Server::Handle("POST", std::string(PageRoute) + "/team", "{}", World.Reader).Status, 405);
			CHECK_EQ(Server::Handle("HEAD", std::string(PageRoute) + "/team", "", World.Reader).Status, 200);
			World.Release(World.Home, WithForm(), 0);
			CHECK_EQ(Opened(World.Reader, "").Status, 200); // the front page, which is for everybody
			std::string ErrorText;
			Server::FServer Http;
			CHECK(Http.Start("127.0.0.1", 0, ErrorText));
			for (const auto& [Path, Status] : {std::pair{"/team", 200}, std::pair{"/none", 404}})
			{
				const Server::FReply Kept = Server::Request("127.0.0.1", Http.Port(), "GET", PageRoute + std::string(Path), "", World.Reader);
				CHECK_EQ(Kept.Status, Status);
				CHECK_EQ(Kept.Header("Cache-Control"), std::string("no-store"));
			}
			CHECK_EQ(Server::Request("127.0.0.1", Http.Port(), "HEAD", PageRoute + std::string("/team"), "", World.Reader).Status, 200);
		});

		Run("website opening: what a page holds is the editors' alone, however a user asks for it", []
		{
			const FOpeningWorld World;
			AsSystem([&](FEnv& Env)
			{
				const st_id Exports = Env.Ref("base.group_allow_export").Id();
				Base::Write(Env["res.users"].Browse({World.Nia, World.Sal}), Env.Vals({{"group_ids", FValue::Ids(&Exports, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			const st_id Page = World.Shown({{"name", "Open"}}, WithForm());
			const auto Refuses = [&](const char* Action, const FJsonDoc& Body)
			{
				const FRemote Reader = On(World.Reader, "website.page", Action, Body);
				CHECK_EQ(std::string(Action) + (Reader.Status >= 400 && Reader.Status < 500 ? " refused" : " given"), std::string(Action) + " refused");
				CHECK_EQ(On(World.Writer, "website.page", Action, Body).Status, 200);
			};
			Refuses("read", {{"ids", {Page}}, {"fields", {"name", "content"}}});
			Refuses("search", {{"domain", {{"content", "!=", false}}}});
			Refuses("search", {{"order", "content desc"}});
			Refuses("export", {{"fields", {"content"}}, {"format", "csv"}});
			const FRemote Grouped = On(World.Reader, "website.page", "read_group", {{"groupby", {"content"}}, {"aggregates", {"__count"}}});
			CHECK(Grouped.Status >= 400 && Grouped.Status < 500);
			CHECK_EQ(On(World.Reader, "website.page", "read", {{"ids", {Page}}, {"fields", {"name", "opens"}}}).Status, 200);
		});
	}

	// The way in: what a missing page says of it, what a page that came by it says of itself, and the roles the editor offers.
	void DoorTests()
	{
		Run("website opening: a missing page has a way in while a private page is published, and only where a page could be", []
		{
			const FOpeningWorld World;
			const auto HasDoor = [](const char* Address)
			{ return Has(Visit(Address).Body, "data-door"); };
			CHECK(!HasDoor("/site/none"));
			const st_id Team = World.Shown({{"name", "Team"}, {"opens", "people"}}, WithForm());
			const Server::FReply Missing = Visit("/site/none");
			CHECK(Has(Missing.Body, "<p class=\"door\" data-door=\"/api/website/page/none\" data-login=\"/web#/s/website.open?to=%2Fsite%2Fnone\""));
			CHECK(Has(Missing.Header("Content-Security-Policy"), "connect-src 'self'"));
			CHECK(!HasDoor("/site/NONE") && !HasDoor("/site/assets/none"));
			CHECK_EQ(World.TakeDown(Team).Error(), std::string());
			CHECK(!HasDoor("/site/none"));
		});

		Run("website opening: a page that came by the way in says where from, and who finds none reads who they are", []
		{
			const FOpeningWorld World;
			World.Show({{"name", "Team"}, {"opens", "people"}}, WithForm());
			const Server::FReply Page = Opened(World.Rider, "/team");
			CHECK(Has(Page.Body, "<body data-behind=\"/api/website/page/team\" data-here=\"/site/team\">") && Has(Page.Body, "data-send=\"/api/website/send\""));
			CHECK_EQ(FJsonDoc::parse(Opened(World.Rider, "/none").Body).at("as").get<std::string>(), std::string("rider"));
		});

		Run("website opening: the editor is told the roles only of who manages access rights, and none of a switch", []
		{
			const FOpeningWorld World;
			CHECK(!AskAs(World.Writer, "GET", "/api/website/kit").Body.contains("roles"));
			st_id Switch = 0;
			AsSystem([&](FEnv& Env)
			{ Switch = Env.Ref("base.group_multi_company").Id(); });
			const FJsonDoc Roles = AskAs(World.Second, "GET", "/api/website/kit").Body.at("roles");
			std::set<st_id> Offered;
			for (const FJsonDoc& One : Roles)
			{
				Offered.insert(One.at("key").get<st_id>());
			}
			CHECK(Offered.contains(World.Riders) && !Offered.contains(Switch));
		});
	}

	void AppsWebsiteOpeningTestsEach()
	{
		TableTests();
		AlikeTests();
		DoorTests();
		SourceTests();
		SystemTests();
		MenuTests();
		LinkTests();
		FrontTests();
		RoleTests();
		PictureTests();
		FormTests();
		RouteTests();
	}
} // namespace

extern const FArea AppsWebsiteOpeningTests;
constinit const FArea AppsWebsiteOpeningTests("website opening", {}, AppsWebsiteOpeningTestsEach);
