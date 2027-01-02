// The server's answers as JSON over HTTP: every route, what it refuses, batches, and the client's pages.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "basics/OpenSslLists.h"
#include "basics/Values.h"
#include "server/OpenSslParts.h"
#include "worlds/EveryWorld.h"
#include "worlds/LoginWorld.h"
#include "worlds/PretendMail.h"

#include <basics/OutsideJson.h>
#include <basics/Secrets.h>
#include <server/Certificate.h>
#include <server/HttpEdge.h>
#include <server/ServerJobs.h>

#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <memory>
#include <mutex>
#include <openssl/asn1.h>
#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/obj_mac.h>
#include <openssl/pem.h>
#include <openssl/safestack.h>
#include <openssl/x509.h>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#	include <WinSock2.h>
#endif

using namespace Strata;

// A model for the remote-interface tests: one method for each kind of argument.
namespace RemoteKeys
{
	inline constexpr TField<int64_t> Points{"points"};
	inline constexpr TMethod<int64_t(int64_t)> Add{"t_add"};
	inline constexpr TMethod<bool(std::string_view)> Rename{"t_rename"};
	inline constexpr TMethod<double(double)> Scale{"t_scale"};
	inline constexpr TMethod<FValue(FValue)> Echo{"t_echo"};
	inline constexpr TMethod<FRecordset(FDomain)> Find{"t_find"};
	inline constexpr TMethod<FRecordset(FVals)> Make{"t_make"};
	inline constexpr TMethod<bool(FRecordset)> Merge{"t_merge"};
	inline constexpr TMethod<bool()> Secret{"_t_secret"};
	inline constexpr TMethod<bool()> Quiet{"t_quiet"}; // without the '_', and for code alone all the same
	inline constexpr TMethod<bool()> Spoil{"t_spoil"};
	inline constexpr TMethod<bool(std::string_view)> Complain{"t_complain"}; // refuses, as the kind it is asked for
	inline constexpr TMethod<int64_t(int64_t)> AtPlace{"t_at_place"};        // the id at a place of its records, whether there is one or not
	inline constexpr TMethod<bool()> Break{"t_break"};                       // fails with a bug, not a refusal
} // namespace RemoteKeys

STRATA_STATIC_APP(AppTremote, "tremote", "1.0", "")
{
	App.Model("t.note")
		.Description("Note")
		.Field("name", Char().Required())
		.Field("points", Integer().Default(0))
		.Field("ratio", Float())
		.Field("done", Boolean())
		.Field("parent_id", Many2one("t.note"))
		.Field("child_ids", One2many("t.note", "parent_id"))
		.Method(RemoteKeys::Add, [](TCall<int64_t(int64_t)>& Self, int64_t Count)
	{
		int64_t Total = 0;
		for (const FRecordset&& Record : Self)
		{
			Base::Write(Record, Self.Env().Vals({{"points", Record.Get(RemoteKeys::Points) + Count}}));
			Total += Record.Get(RemoteKeys::Points);
		}
		return Total;
	}).Method(RemoteKeys::Rename, [](TCall<bool(std::string_view)>& Self, std::string_view Name)
	{ return Base::Write(Self, Self.Env().Vals({{"name", Name}})); })
		.Method(RemoteKeys::Scale, [](TCall<double(double)>&, double Value)
	{ return Value * 2; })
		.Method(RemoteKeys::Echo, [](TCall<FValue(FValue)>&, FValue Value)
	{ return Value; })
		.Method(RemoteKeys::Find, [](const TCall<FRecordset(FDomain)>& Self, FDomain Domain)
	{ return Base::Search(Self, std::move(Domain)); })
		.Method(RemoteKeys::Make, [](TCall<FRecordset(FVals)>& Self, FVals Vals)
	{ return Base::Create(Self, Vals); })
		.Method(RemoteKeys::Merge, [](TCall<bool(FRecordset)>&, FRecordset)
	{ return true; })
		.Method(RemoteKeys::Secret, [](TCall<bool()>&)
	{ return true; })
		.CodeMethods("t_quiet, _t_secret")
		.Method(RemoteKeys::Quiet, [](TCall<bool()>&)
	{ return true; })
		.Method(RemoteKeys::Spoil, [](TCall<bool()>& Self) -> bool
	{
		Base::Write(Self, Self.Env().Vals({{"name", "spoiled"}}));
		throw FError("spoiled on purpose");
	}).Method(RemoteKeys::Complain, [](TCall<bool(std::string_view)>&, std::string_view Kind) -> bool
	{
		if (Kind == "ValidationError")
		{
			throw FValidationError("not such a value");
		}
		if (Kind == "MissingError")
		{
			throw FMissingError("it is gone");
		}
		if (Kind == "AccessError")
		{
			throw FAccessError("not for you");
		}
		if (Kind == "Json")
		{
			const FJsonDoc Kept = FJsonDoc::object();
			return Kept["finished"].get<bool>();
		}
		throw FUserError("it cannot be done now");
	}).Method(RemoteKeys::AtPlace, [](TCall<int64_t(int64_t)>& Self, int64_t Place)
	{ return Self[NumberAs<uint32_t>(Place)].Id(); })
		.Method(RemoteKeys::Break, [](TCall<bool()>& Self)
	{
		if (Self.Env().Raw())
		{
			throw std::out_of_range("vector subscript out of range");
		}
		return false;
	});
}
// A wizard, whose records are not kept for good.
STRATA_STATIC_APP(AppTstep, "tstep", "1.0", "")
{
	App.Model("t.step").Transient().Field("name", Char()).Field("count", Float().Digits(0)).Field("data", Binary());
}

namespace
{
	// Every model described says of each field only what is so of it: a link's model, a list's inverse, the digits of a
	// number with a point, and so on. Some field of some model is drawn with its records' pictures, some is kept on another, and
	// some model has no field that names its records.
	void CheckFieldDescriptions(const FJsonDoc& Models)
	{
		std::set<std::string> Seen;
		bool bNameless = false;
		for (const FJsonDoc& Summary : Models)
		{
			const FJsonDoc Model = Get("/api/models/" + Summary["model"].get<std::string>()).Body;
			bNameless = bNameless || !Model.contains("name_field");
			for (const FJsonDoc& Field : Model["fields"])
			{
				const std::string Type = Field["type"];
				const bool bLink = Type == "many2one" || Type == "one2many" || Type == "many2many";
				for (const auto& [Key, bSo] : {std::pair{"model", bLink}, std::pair{"on_delete", Type == "many2one"}})
				{
					if (Field.contains(Key) != bSo)
					{
						Fail(__FILE__, __LINE__, Model["model"].get<std::string>() + "." + Field["name"].get<std::string>() + (bSo ? " lacks " : " has ") + Key);
					}
				}
				CHECK(!Field.contains("inverse") || Type == "one2many");
				CHECK(!Field.contains("digits") || (Type == "float" && Field["digits"] >= 0));
				CHECK(!Field.contains("size") || Field["size"] > 0);
				CHECK(!Field.contains("currency_field") || Type == "monetary");
				CHECK(!Field.contains("related") || (Field["computed"] == true && !Field["related"].get<std::string>().empty()));
				CHECK(!Field.contains("help") || !Field["help"].get<std::string>().empty());
				CHECK(!Field.contains("selection") || Type == "selection" || Type == "reference");
				CHECK(!Field.contains("file") || Field["model"] == "ir.attachment");
				CHECK(Field.contains("apps") && !Field["apps"].empty()); // to the administrator
				for (const char* Key : {"pictured", "kept_on"})
				{
					if (Field.contains(Key))
					{
						Seen.insert(Key);
					}
				}
				if (Model["model"] == "t.step" && Field["name"] == "count")
				{
					CHECK_EQ(Field["digits"], 0);
				}
			}
		}
		CHECK(bNameless && Seen == (std::set<std::string>{"pictured", "kept_on"}));
	}
} // namespace

// Fees whose working out fails for some bases: for 13 when one is saved, for 7 when what it links to is read.
namespace FeeKeys
{
	inline constexpr TMethod<void()> WorkOutFee{"_t_work_out_fee"};
	inline constexpr TMethod<void()> WorkOutLinks{"_t_work_out_links"};
} // namespace FeeKeys
STRATA_STATIC_APP(AppTfee, "tfee", "1.0", "")
{
	App.Model("t.fee")
		.Description("Fee")
		.Field("base", Integer())
		.Field("active", Boolean().Default(true))
		.Field("fee", Integer().Compute(FeeKeys::WorkOutFee).Depends({"base"}).Stored())
		.Field("friend_ids", Many2many("t.fee").Compute(FeeKeys::WorkOutLinks).Depends({"base"}))
		.Field("partner_id", Many2one("t.fee").Compute(FeeKeys::WorkOutLinks).Depends({"base"}))
		.Method(FeeKeys::WorkOutFee, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			if (One.Get("base").AsInt() == 13)
			{
				throw FUserError("no fee for 13");
			}
			One.Set("fee", One.Get("base").AsInt() * 2);
		}
	}).Method(FeeKeys::WorkOutLinks, [](TCall<void()>& Self)
	{
		for (const FRecordset&& One : Self)
		{
			if (One.Get("base").AsInt() == 7)
			{
				throw FUserError("nothing for 7");
			}
			One.Set("friend_ids", FValue::Ids({}));
			One.Set("partner_id", FValue());
		}
	});
}

namespace
{
	void RemoteTests()
	{
		const std::string Notes = "/api/models/t.note";
		auto Note = [&](const FJsonDoc& Values)
		{ return Post(Notes + "/create", FJsonDoc{{"values", Values}}).Body.at("id").get<st_id>(); };
		auto AllIds = [&]
		{ return Post(Notes + "/search", ParseJson(R"({"limit": 0})")).Body.at("ids"); };

		Run("remote: the server describes its apps, models, fields and methods", [&]
		{
			CHECK(Fresh({"tremote", "tstep"}));
			FRemote Info = Get("/api");
			CHECK_EQ(Info.Status, 200);
			CHECK(Info.Body["installed"] == ParseJson(R"(["base", "tremote", "tstep"])"));
			CHECK_EQ(Info.Body["interface"].get<int>(), STRATA_ABI_VERSION);
			CHECK_EQ(Info.Body["default_limit"], Server::DefaultLimit); // what a list shows at first
			bool bInstalled = false;
			const FRemote Apps = Get("/api/apps");
			for (const FJsonDoc& Item : Apps.Body)
			{
				if (Item["name"] == "tremote")
				{
					bInstalled = Item["installed"].get<bool>();
				}
			}
			CHECK(bInstalled);
			FRemote Models = Get("/api/models");
			CHECK(std::ranges::find(Models.Body, ParseJson(R"({"model": "t.note", "description": "Note", "order": "id", "abstract": false, "transient": false})")) != Models.Body.end());

			FRemote Described = Get(Notes);
			CHECK_EQ(Described.Status, 200);
			FStrings Names;
			FJsonDoc ByName = FJsonDoc::object();
			for (const FJsonDoc& Item : Described.Body["fields"])
			{
				Names.push_back(Item["name"]);
				ByName[std::string_view(Names.back())] = Item;
			}
			CHECK_EQ(Names, (FStrings{"name", "points", "ratio", "done", "parent_id", "child_ids", "create_date", "write_date", "create_uid", "write_uid"})); // in the order they were declared
			CHECK(ByName["create_uid"]["model"] == "res.users" && ByName["create_uid"]["readonly"] == true && ByName["write_uid"]["on_delete"] == "set null");
			CHECK(ByName["name"]["type"] == "char" && ByName["name"]["required"] == true);
			CHECK(ByName["points"]["type"] == "integer" && ByName["points"]["default"] == 0);
			CHECK(ByName["parent_id"]["model"] == "t.note" && ByName["parent_id"]["on_delete"] == "set null");
			CHECK(ByName["child_ids"]["type"] == "one2many" && ByName["child_ids"]["inverse"] == "parent_id");
			FJsonDoc Methods = FJsonDoc::object();
			for (const FJsonDoc& Item : Described.Body["methods"])
			{
				Methods[Item["name"].get<std::string_view>()] = Item;
			}
			CHECK(Methods["t_add"]["args"] == ParseJson(R"(["integer"])") && Methods["t_add"]["returns"] == "integer" && Methods["t_add"]["remote"] == true);
			CHECK(Methods["create"]["args"] == ParseJson(R"(["values"])") && Methods["create"]["returns"] == "records" && Methods["create"]["apps"] == ParseJson(R"(["base"])"));
			CHECK(Methods["search"]["args"] == ParseJson(R"(["conditions"])"));
			CHECK(Methods["_t_secret"]["remote"] == false); // an app's own helper
			CHECK(Methods["t_quiet"]["remote"] == false);   // as the model says of it
			CHECK(Methods["t_merge"]["remote"] == false);   // takes records, which cannot come from outside
			CHECK_EQ(Described.Body["name_field"], "name");
			CHECK(ByName["name"]["apps"] == ParseJson(R"(["tremote"])"));
			CHECK(!ByName["name"].contains("kept_on") && !ByName["parent_id"].contains("pictured") && ByName["create_uid"]["pictured"] == true); // a user has a face, a note none
			CHECK(!Has(Get("/api/models/t.step").Body.at("methods").dump(), "t_add"));                                                           // another model's
			CheckFieldDescriptions(Models.Body);

			FRemote const Missing = Get("/api/models/t.nothing");
			CHECK_EQ(Missing.Status, 404);
			CHECK(Has(Missing.Error(), "there is no model 't.nothing'"));
			CHECK_EQ(Get("/elsewhere").Status, 404);
			CHECK_EQ(Post("/api/models").Status, 405);
			CHECK_EQ(Get(Notes + "/search").Status, 405);
			CHECK_EQ(Post(Notes + "/explode").Status, 404);
		});

		Run("remote: create, read, search, write and unlink, each request its own transaction", [&]
		{
			CHECK(Fresh({"tremote"}));
			FRemote Made = Post(Notes + "/create", ParseJson(R"({"values": {"name": "first", "points": 3, "ratio": 0.5, "done": true}})"));
			CHECK_EQ(Made.Status, 200);
			const st_id First = Made.Body["id"].get<st_id>();
			CHECK(First > 0);
			{ // it was committed: another environment finds it
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK_EQ(Base::Search(Env["t.note"], FDomain{{"name", ST_EQ, "first"}}).Ids(), (std::vector<st_id>{First}));
			}
			const st_id Second = Note({{"name", "second"}, {"parent_id", First}});

			FRemote Read = Post(Notes + "/read", FJsonDoc{{"ids", IdList({First, Second})}});
			CHECK_EQ(Read.Status, 200);
			FJsonDoc Item = Read.Body["records"][0];
			FJsonDoc Entry = Read.Body["records"][1];
			CHECK(Item["id"] == First && Item["name"] == "first" && Item["points"] == 3 && Item["ratio"] == 0.5 && Item["done"] == true);
			CHECK(Item["parent_id"].is_null());
			CHECK(Item["child_ids"] == IdList({Second}));
			CHECK(Entry["parent_id"] == (FJsonDoc{{"id", First}, {"name", "first"}})); // a link comes with the name to show
			CHECK(Entry["points"] == 0);                                               // the default
			CHECK(Entry["ratio"].is_null() && Entry["child_ids"] == FJsonDoc::array());

			FRemote Found = Post(Notes + "/search", ParseJson(R"({"domain": [["points", ">", 2]], "fields": ["name"]})"));
			CHECK(Found.Body["ids"] == IdList({First}) && Found.Body["more"] == false);
			CHECK(Found.Body["records"] == FJsonDoc::array({FJsonDoc{{"id", First}, {"name", "first"}}}));
			CHECK(Post(Notes + "/search", ParseJson(R"({"domain": [["parent_id.name", "=", "first"]]})")).Body.at("ids") == IdList({Second}));
			CHECK(Post(Notes + "/search", ParseJson(R"({"domain": [["child_ids", "=", null]]})")).Body.at("ids") == IdList({Second}));

			// Pages: results come in id order, and "more" says whether to ask again.
			FRemote Page = Post(Notes + "/search", FJsonDoc{{"domain", FJsonDoc::array({FJsonDoc::array({"id", "in", IdList({First, Second})})})}, {"limit", 1}});
			CHECK(Page.Body["ids"] == IdList({First}) && Page.Body["more"] == true);
			Page = Post(Notes + "/search", FJsonDoc{{"domain", FJsonDoc::array({FJsonDoc::array({"id", ">", First})})}, {"limit", 1}});
			CHECK(Page.Body["ids"] == IdList({Second}) && Page.Body["more"] == false);
			// "|", "&" and "!" stand before what they apply to; "order" and "offset" choose the page; count only counts.
			const st_id Third = Note({{"name", "third"}, {"points", 7}});
			CHECK(Post(Notes + "/search", ParseJson(R"({"domain": ["|", ["points", ">", 5], ["name", "=", "second"]]})")).Body.at("ids") == IdList({Second, Third}));
			CHECK(Post(Notes + "/search", ParseJson(R"({"domain": ["!", ["points", ">", 2]]})")).Body.at("ids") == IdList({Second}));
			CHECK(Post(Notes + "/search", ParseJson(R"({"domain": ["&", "!", ["name", "=", "first"], "|", ["points", "=", 3], ["points", "=", 0]]})")).Body.at("ids") == IdList({Second}));
			CHECK(Post(Notes + "/search", ParseJson(R"({"order": "points desc, name"})")).Body.at("ids") == IdList({Third, First, Second}));
			Page = Post(Notes + "/search", ParseJson(R"({"order": "name", "offset": 1, "limit": 1})"));
			CHECK(Page.Body["ids"] == IdList({Second}) && Page.Body["more"] == true);
			Page = Post(Notes + "/search", ParseJson(R"({"order": "name", "offset": 2, "limit": 1})"));
			CHECK(Page.Body["ids"] == IdList({Third}) && Page.Body["more"] == false);
			CHECK(Post(Notes + "/count", ParseJson(R"({"domain": [["points", ">", 2]]})")).Body.at("count") == 2);
			CHECK(Post(Notes + "/count", ParseJson("{}")).Body.at("count") == 3);
			Refused(__LINE__, Notes + "/search", R"({"domain": ["|", ["points", ">", 5]]})", 400, "incomplete");
			Refused(__LINE__, Notes + "/search", R"({"domain": ["or", ["points", ">", 5], ["points", "<", 1]]})", 400, "only \"|\" (or)");
			Refused(__LINE__, Notes + "/search", R"({"order": "name sideways"})", 400, "is not understood");
			Refused(__LINE__, Notes + "/search", R"({"offset": -1})", 400, "\"offset\" is a whole number");
			CHECK(Post(Notes + "/unlink", FJsonDoc{{"ids", IdList({Third})}}).Body.at("ok") == true);

			CHECK(Post(Notes + "/write", FJsonDoc{{"ids", IdList({First})}, {"values", {{"points", 10}, {"name", "renamed"}}}}).Body.at("ok") == true);
			Read = Post(Notes + "/read", FJsonDoc{{"ids", IdList({First})}, {"fields", {"name", "points"}}});
			CHECK(Read.Body["records"] == FJsonDoc::array({FJsonDoc{{"id", First}, {"name", "renamed"}, {"points", 10}}}));

			// A save from a screen says what the screen showed of the fields it changes: where somebody saved something else
			// there meanwhile, nothing is overwritten, and the answer says what is there now.
			const auto Save = [&](st_id Id, const FJsonDoc& Values, const FJsonDoc& Was)
			{ return Post(Notes + "/write", FJsonDoc{{"ids", IdList({Id})}, {"values", Values}, {"was", Was}}); };
			CHECK(Save(First, {{"points", 11}}, {{"points", 10}}).Body.at("ok") == true);
			const FRemote Stale = Save(First, {{"points", 12}, {"name", "stale"}}, {{"points", 10}, {"name", "renamed"}}); // the screen still shows 10
			CHECK(Stale.Status == 409 && Stale.Body["error"]["name"] == "ChangedMeanwhile");
			CHECK(Stale.Body["error"]["details"]["theirs"] == FJsonDoc({{"points", 11}}));                                                             // only the field that differs
			CHECK(Stale.Body["error"]["details"]["by"]["id"].is_number() && !Stale.Body["error"]["details"]["by"]["name"].get<std::string>().empty()); // who saved last
			CHECK(Post(Notes + "/read", FJsonDoc{{"ids", IdList({First})}, {"fields", {"name", "points"}}}).Body.at("records").at(0) == FJsonDoc({{"id", First}, {"name", "renamed"}, {"points", 11}}));
			CHECK(Save(First, {{"name", "named again"}}, {{"name", "renamed"}}).Body.at("ok") == true);           // what changed in a field it leaves alone is no clash
			CHECK(Save(First, {{"points", 12}}, Stale.Body["error"]["details"]["theirs"]).Body.at("ok") == true); // theirs seen, mine kept
			// A link is the record it points at, whatever that one is called by now; none is none.
			const FJsonDoc ParentShown = Post(Notes + "/read", FJsonDoc{{"ids", IdList({Second})}, {"fields", {"parent_id"}}}).Body.at("records").at(0).at("parent_id");
			CHECK(Save(Second, {{"parent_id", First}}, {{"parent_id", ParentShown}}).Body.at("ok") == true);
			CHECK(Save(Second, {{"points", 1}}, {{"parent_id", {{"id", First}, {"name", "as it was called"}}}}).Body.at("ok") == true);
			CHECK(Save(Second, {{"points", 2}}, {{"parent_id", First}}).Body.at("ok") == true);
			CHECK(Save(Second, {{"parent_id", nullptr}}, {{"parent_id", nullptr}}).Body.at("error").at("details").at("theirs").at("parent_id").at("id") == First);
			CHECK(Save(Second, {{"parent_id", nullptr}}, {{"parent_id", First}}).Body.at("ok") == true);
			// A list is the records in it, in whatever order.
			const st_id Holder = Note({{"name", "holder"}});
			CHECK(Post(Notes + "/write", FJsonDoc{{"ids", IdList({First, Second})}, {"values", {{"parent_id", Holder}}}}).Status == 200);
			CHECK(Save(Holder, {{"points", 5}}, {{"child_ids", IdList({First, Second})}}).Body.at("ok") == true);
			CHECK(Save(Holder, {{"points", 6}}, {{"child_ids", IdList({Second, First})}}).Body.at("ok") == true);
			for (const FJsonDoc& Shown : {IdList({First}), IdList({First, Second, Holder}), IdList({First, Holder}), IdList({First, First}), FJsonDoc::array(), FJsonDoc(), FJsonDoc(3)})
			{
				CHECK_EQ(Save(Holder, {{"points", 8}}, {{"child_ids", Shown}}).Status, 409);
			}
			CHECK(Save(Holder, {{"points", 7}}, {{"points", 6}}).Body.at("ok") == true);
			CHECK(Post(Notes + "/write", FJsonDoc{{"ids", IdList({First, Second})}, {"values", {{"parent_id", nullptr}}}}).Status == 200);
			CHECK(Post(Notes + "/unlink", FJsonDoc{{"ids", IdList({Holder})}}).Body.at("ok") == true);
			const FRemote Each = Post(Notes + "/write", ParseJsonWithIds(R"({"each": [{"id": #, "values": {"points": 20}, "was": {"points": 12}}, {"id": #, "values": {"points": 21}, "was": {"points": 0}}]})", {First, Second}));
			CHECK(Each.Status == 409 && Each.Body["error"]["details"]["theirs"] == FJsonDoc({{"points", 2}})); // the second is not as shown: neither is saved
			CHECK(Post(Notes + "/read", FJsonDoc{{"ids", IdList({First})}, {"fields", {"points"}}}).Body.at("records").at(0).at("points") == 12);
			const auto NotSaved = [&](const FJsonDoc& Ids, const FJsonDoc& Was, const char* Words)
			{
				const FRemote Got = Post(Notes + "/write", FJsonDoc{{"ids", Ids}, {"values", {{"points", 1}}}, {"was", Was}});
				return Got.Status == 400 && Has(Got.Body["error"]["message"].get<std::string>(), Words);
			};
			CHECK(NotSaved(IdList({First, Second}), {{"points", 12}}, "\"was\" goes with one record"));
			CHECK(NotSaved(IdList({First}), 3, "\"was\" goes with one record"));
			CHECK(NotSaved(IdList({First}), {{"nowhere", 3}}, "nowhere"));

			// Lists of records: remove some, add some, or replace the list.
			auto ParentOfSecond = [&]
			{ return Post(Notes + "/read", FJsonDoc{{"ids", IdList({Second})}, {"fields", {"parent_id"}}}).Body.at("records").at(0).at("parent_id"); };
			CHECK(Post(Notes + "/write", FJsonDoc{{"ids", IdList({First})}, {"values", {{"child_ids", {{"remove", IdList({Second})}}}}}}).Status == 200);
			CHECK(ParentOfSecond().is_null());
			CHECK(Post(Notes + "/write", FJsonDoc{{"ids", IdList({First})}, {"values", {{"child_ids", {{"add", IdList({Second})}}}}}}).Status == 200);
			CHECK(ParentOfSecond()["id"] == First);
			CHECK(Post(Notes + "/write", FJsonDoc{{"ids", IdList({First})}, {"values", {{"child_ids", FJsonDoc::array()}}}}).Status == 200);
			CHECK(ParentOfSecond().is_null());

			CHECK(Post(Notes + "/unlink", FJsonDoc{{"ids", IdList({Second})}}).Body.at("ok") == true);
			FRemote const Gone = Post(Notes + "/read", FJsonDoc{{"ids", IdList({Second})}});
			CHECK_EQ(Gone.Status, 404);
			CHECK(Has(Gone.Error(), "does not exist"));
			CHECK(AllIds() == IdList({First}));
		});

		Run("remote: a request that fails leaves nothing behind", [&]
		{
			CHECK(Fresh({"tremote"}));
			const st_id Keep = Note({{"name", "keep"}});
			FRemote const Spoiled = Post(Notes + "/call/t_spoil", FJsonDoc{{"ids", IdList({Keep})}}); // changes the name, then fails
			CHECK_EQ(Spoiled.Status, 422);
			CHECK(Has(Spoiled.Error(), "spoiled on purpose"));
			CHECK(Post(Notes + "/read", FJsonDoc{{"ids", IdList({Keep})}, {"fields", {"name"}}}).Body.at("records").at(0).at("name") == "keep");
			CHECK_EQ(Post(Notes + "/create", ParseJson(R"({"values": {"points": 1}})")).Status, 422); // a note needs a name
			CHECK(AllIds() == IdList({Keep}));
			// A bug is no refusal: the client learns that it failed, the log what.
			const auto Broken = Post(Notes + "/call/t_break", FJsonDoc{{"ids", IdList({Keep})}});
			CHECK(Broken.Status == 500 && !Has(Broken.Error(), "subscript"));
			const FJsonDoc Rpc = Post("/api/rpc", FJsonDoc{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "t.note.t_break"}, {"params", {{"ids", IdList({Keep})}}}}).Body;
			CHECK(Rpc["error"]["code"] == -32603 && !Has(Rpc.dump(), "subscript"));
			// So is an app that asks JSON of its own for what it has not.
			const FRemote Missing = Post(Notes + "/call/t_complain", FJsonDoc{{"ids", IdList({Keep})}, {"args", {"Json"}}});
			CHECK_EQ(Missing.Status, 500);
			CHECK_EQ(Missing.Error(), "the server could not carry out the request");
		});

		Run("remote: a method that asks its records for a place behind their end fails alone, and the server goes on", [&]
		{
			CHECK(Fresh({"tremote"}));
			const st_id First = Note({{"name", "first"}});
			const st_id Second = Note({{"name", "second"}});
			const auto At = [&](int64_t Place)
			{ return Post(Notes + "/call/t_at_place", FJsonDoc{{"ids", IdList({First, Second})}, {"args", {Place}}}); };
			CHECK_EQ(At(1).Body.value("result", st_id{0}), Second);
			for (const int64_t Place : {int64_t{2}, int64_t{UINT32_MAX}})
			{
				const FRemote Behind = At(Place);
				CHECK(Behind.Status == 500 && !Behind.Body.contains("result") && !Has(Behind.Error(), "place")); // a bug: what it was is the log's
			}
			CHECK_EQ(At(0).Body.value("result", st_id{0}), First);
		});

		Run("remote: a method that fails with a bug says so on its way through the plain-C interface", [&]
		{
			CHECK(Fresh({"tremote"}));
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Record = Base::Create(Env["t.note"], Env.Vals({{"name", "n"}}));
			bool bFault = false;
			bool bRefusal = false;
			try
			{
				RemoteKeys::Break(Record);
			}
			catch (const FFault& Fault)
			{
				bFault = Has(Fault.what(), "out of range");
			}
			try
			{
				RemoteKeys::Spoil(Record);
			}
			catch (const FError& Refusal)
			{
				bRefusal = Has(Refusal.what(), "spoiled on purpose") && dynamic_cast<const FFault*>(&Refusal) == nullptr;
			}
			CHECK(bFault && bRefusal);
			Env.Rollback();
		});

		Run("remote: a refusal keeps the kind Odoo gives it, for an app's code and in the answer", [&]
		{
			CHECK(Fresh({"tremote"}));
			constexpr auto Kinds = std::to_array<std::pair<const char*, int>>({{"UserError", 422}, {"ValidationError", 422}, {"MissingError", 404}, {"AccessError", 403}});
			for (const auto& [Kind, Status] : Kinds)
			{
				const FRemote Told = Post(Notes + "/call/t_complain", FJsonDoc{{"ids", FJsonDoc::array()}, {"args", FJsonDoc::array({Kind})}});
				CHECK_EQ(Told.Status, Status);
				CHECK_EQ(Told.Body["error"]["name"], Kind);
			}
			const FRemote Unnamed = Post(Notes + "/create", ParseJson(R"({"values": {"points": 1}})"));
			CHECK_EQ(Unnamed.Body["error"]["name"], "ValidationError");                         // a required field left empty
			CHECK(!Post("/api/nowhere", FJsonDoc::object()).Body.at("error").contains("name")); // no model refused: there is no such address
			auto Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Gone = Base::Create(Env["t.note"], Env.Vals({{"name", "n"}}));
			Base::Unlink(Gone);
			bool bMissing = false;
			try
			{
				std::ignore = Gone.Get("name");
			}
			catch (const FMissingError& Refusal)
			{
				bMissing = Has(Refusal.what(), "does not exist");
			}
			CHECK(bMissing);
		});

		Run("remote: who a request came from is said by a trusted proxy alone, and only as an address (371)", [&]
		{
			const std::vector<std::string> Trusted = {"127.0.0.1", "10.0.0.2"};
			const auto Behind = [&](const char* From, const char* Said)
			{ return Server::AddressBehind(From, Said, Trusted); };
			CHECK_EQ(Behind("127.0.0.1", "203.0.113.7"), "203.0.113.7");
			CHECK_EQ(Behind("127.0.0.1", "2001:db8::1"), "2001:db8::1");
			CHECK_EQ(Behind("198.51.100.1", "203.0.113.7"), "198.51.100.1"); // a visitor says what they like: not believed
			CHECK_EQ(Behind("127.0.0.1", ""), "127.0.0.1");
			// Each proxy adds who reached it: what the visitor wrote comes first, and is passed over.
			CHECK_EQ(Behind("127.0.0.1", "1.1.1.1, 203.0.113.7"), "203.0.113.7");
			CHECK_EQ(Behind("127.0.0.1", "1.1.1.1, 203.0.113.7, 10.0.0.2"), "203.0.113.7"); // two proxies of ours
			CHECK_EQ(Behind("127.0.0.1", "10.0.0.2,127.0.0.1"), "127.0.0.1");               // none but ours
			for (const char* Wrong : {"evil.example", "203.0.113.7:443", "[2001:db8::1]", "203.0.113.7\r\nX: y", "1.1.1.1, nonsense", ","})
			{
				CHECK_EQ(Behind("127.0.0.1", Wrong), "127.0.0.1");
			}
			// The system reads an address up to a zero byte: what comes after must not ride along (found by the fuzzer).
			static constexpr std::string_view Hidden("2001:db8::\0\0\0\0\0\0"
			                                         "1,127.0.0.1",
			                                         27);
			CHECK_EQ(Server::AddressBehind("127.0.0.1", std::string(Hidden), Trusted), "127.0.0.1");
		});

		Run("remote: a request is answered with as many records as it asks for, all of them with 0", [&]
		{
			CHECK(Fresh({"tremote"}));
			constexpr size_t Many = 10'001; // the owner, 2026-12-22: no cap on what a search finds; there was one of 10,000 for a while (376)
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Env["t.note"].CreateMany(std::vector<FVals>(Many, Env.Vals({{"name", "many"}})));
				Env.Commit();
			}
			for (const char* Asked : {R"({"limit": 0})", R"({"limit": 100000})", R"({"limit": 10001})"})
			{
				const FRemote All = Post(Notes + "/search", ParseJson(Asked));
				CHECK(All.Body["ids"].size() == Many && All.Body["more"] == false);
				CHECK_EQ(Post(Notes + "/name_search", ParseJson(Asked)).Body.at("result").size(), Many);
			}
			const FRemote AllButOne = Post(Notes + "/search", ParseJson(R"({"limit": 10000})"));
			CHECK(AllButOne.Body["ids"].size() == Many - 1 && AllButOne.Body["more"] == true);
			const FJsonDoc Ids = Post(Notes + "/search", ParseJson(R"({"limit": 0})")).Body.at("ids");
			CHECK_EQ(Post(Notes + "/read", FJsonDoc{{"ids", Ids}, {"fields", {"name"}}}).Body.at("records").size(), Many);
		});

		Run("remote: what a client sends is checked before it reaches a model", [&]
		{
			CHECK(Fresh({"tremote", "tstep"}));
			const std::string Create = Notes + "/create";
			const std::string Search = Notes + "/search";
			const std::string Call = Notes + "/call/";
			REFUSED(Create, R"({"values": {"name": 5}})", 400, "field 't.note.name' expects text");
			REFUSED(Create, R"({"values": {"name": "n", "points": "many"}})", 400, "field 't.note.points' expects a whole number");
			REFUSED(Create, R"({"values": {"name": "n", "points": 1.5}})", 400, "expects a whole number");
			REFUSED(Create, R"({"values": {"name": "n", "ratio": "x"}})", 400, "expects a number");
			REFUSED(Create, R"({"values": {"name": "n", "done": 1}})", 400, "expects true or false");
			REFUSED(Create, R"({"values": {"name": "n", "parent_id": "x"}})", 400, "expects a record id");
			REFUSED(Create, R"({"values": {"name": "n", "child_ids": 5}})", 400, "expects a list of record ids");
			const auto IdsUpTo = [](int Most)
			{
				std::string List = "[";
				for (int Id = 1; Id <= Most; ++Id)
				{
					List += (Id > 1 ? "," : "") + std::to_string(Id);
				}
				return List + "]";
			};
			const std::string Million = IdsUpTo(1000000);
			const std::string MillionAndOne = IdsUpTo(1000001);
			CHECK_EQ(Asked("POST", Notes + "/exists", R"({"ids": )" + Million + "}").Status, 200); // as many as may be
			REFUSED(Notes + "/exists", (R"({"ids": )" + MillionAndOne + "}").c_str(), 400, "\"ids\" names at most 1000000 records; reach more with search conditions");
			REFUSED(Create, (R"({"values": {"name": "n", "child_ids": [[6, 0, )" + MillionAndOne + "]]}}").c_str(), 400, "names at most 1000000 records");
			REFUSED(Create, R"({"values": {"name": "n", "nope": 1}})", 400, "model 't.note' has no field 'nope'");
			REFUSED(Create, R"({"vals": {"name": "n"}})", 400, "'vals' is not understood by create, which takes \"values\"");
			REFUSED(Create, R"({"values": 5})", 400, "must be an object of field names and values");
			REFUSED(Create, R"({"values": {"name": "n", "child_ids": ["x"]}})", 400, "field 't.note.child_ids' expects a list of record ids");
			REFUSED(Create, R"({"values": {"name": "n", "child_ids": {"add": [1], "too": 1}}})", 400, "expects a list of record ids, or {\"add\": [...]} or {\"remove\": [...]}");
			REFUSED(Create, R"({"values": {"name": "n", "child_ids": {"remove": [1], "too": 1}}})", 400, "or {\"remove\": [...]}");
			REFUSED(Create, R"({"values": {"name": "n", "child_ids": {"take": [1]}}})", 400, "or {\"remove\": [...]}");
			for (const char* Commands : {R"([[4, 1], "x"])", R"([[4, 1], []])", R"([[4, 1], ["x"]])", R"([[4, 0]])", R"([[4, -1]])", R"([[4, "x"]])", R"([[0, 0, 5]])", R"([[1, 1, 5]])"})
			{
				Refused(__LINE__, Create, (R"({"values": {"name": "n", "child_ids": )" + std::string(Commands) + "}}").c_str(), 400, "takes a list of record ids, or commands");
			}
			REFUSED("/api/models/t.step/create", R"({"values": {"data": 5}})", 400, "expects its bytes as base64 text");
			REFUSED(Notes + "/write", R"({"ids": [1]})", 400, "\"values\" is missing: the field values to change");
			REFUSED(Create, R"({})", 400, "\"values\" is missing");
			REFUSED(Create, R"([1])", 400, "must be a JSON object");
			REFUSED(Create, R"({"values": )", 400, "not valid JSON");
			REFUSED(Search, R"({"domain": [["points", "~", 1]]})", 400, "is not a search operator");
			REFUSED(Search, R"({"domain": [["nope", "=", 1]]})", 400, "has no field 'nope'");
			REFUSED(Search, R"({"domain": [["name.length", "=", 1]]})", 400, "does not lead to other records");
			REFUSED(Search, R"({"domain": [["points", "=", "x"]]})", 422, "expects a whole number");
			REFUSED(Search, R"({"domain": "all"})", 400, "search conditions are a list");
			REFUSED(Search, R"({"domain": [["points", ">"]]})", 400, "a search condition is [field, operator, value]");
			for (const char* Condition : {R"({"a": 1, "b": 2, "c": 3})", R"([5, "=", 1])", R"(["name", 5, 1])"})
			{
				Refused(__LINE__, Search, (R"({"domain": [)" + std::string(Condition) + "]}").c_str(), 400, "a search condition is [field, operator, value]");
			}
			REFUSED(Search, R"({"domain": [["id.name", "=", 1]]})", 400, "has no field 'id'");
			REFUSED(Search, R"({"domain": [["points", "in", ["x", 3]]]})", 422, "expects a whole number"); // values, not ids, when one is no number
			std::string Deep = "parent_id";
			for (int Step = 0; Step < 8; ++Step)
			{
				Deep += ".parent_id";
			}
			REFUSED(Search, (R"({"domain": [[")" + Deep + R"(", "=", 1]]})").c_str(), 400, "a search path goes through at most 8 fields");
			CHECK_EQ(Post(Search, FJsonDoc{{"domain", {{Deep.substr(0, Deep.rfind('.')), "=", 1}}}}).Status, 200);
			REFUSED(Search, R"({"limit": -1})", 400, "\"limit\" is a whole number");
			for (const char* Companies : {"5", R"(["x"])"})
			{
				Refused(__LINE__, Search, (R"({"context": {"allowed_company_ids": )" + std::string(Companies) + "}}").c_str(), 400, "\"allowed_company_ids\" in the context is a list of company ids");
			}
			CHECK_EQ(Post(Search, ParseJson(R"({"context": {"tags": ["a"], "params": {"view": 1}}})")).Status, 200); // lists and objects in a context are the client's
			REFUSED(Search, R"({"fields": ["nope"]})", 400, "has no field 'nope'");
			REFUSED(Notes + "/read", R"({})", 400, "\"ids\" is missing");
			REFUSED(Notes + "/read", R"({"ids": [0]})", 400, "\"ids\" is a list of record ids");
			REFUSED(Notes + "/read", R"({"ids": 5})", 400, "\"ids\" is a list of record ids");
			REFUSED(Notes + "/read", R"({"ids": ["x"]})", 400, "\"ids\" is a list of record ids");
			REFUSED(Notes + "/name_search", R"({"name": 5})", 400, "\"name\" is the text to look for");
			REFUSED(Notes + "/name_search", R"({"limit": "x"})", 400, "\"limit\" is a whole number");
			REFUSED(Notes + "/onchange", R"({"id": "x"})", 400, "\"id\" is the id of the record being edited");
			REFUSED(Notes + "/onchange", R"({"field": 5})", 400, "\"field\" is the name of the field that was changed");
			CHECK_EQ(Post(Notes + "/onchange", ParseJson(R"({"id": null, "values": {"name": "n"}, "field": "name"})")).Status, 200);
			CHECK_EQ(Remote("POST", Notes + "/count").Status, 200); // no body at all is an empty one
			REFUSED(Call + "t_add", R"({"ids": [1]})", 400, "method 't_add' takes 1 argument");
			REFUSED(Call + "t_add", R"({"ids": [1], "args": ["x"]})", 400, "argument 1 of 't_add' expects a whole number");
			REFUSED(Call + "t_rename", R"({"ids": [1], "args": [7]})", 400, "expects text");
			REFUSED(Call + "_t_secret", R"({})", 403, "internal to its app");
			REFUSED(Call + "t_quiet", R"({})", 403, "method 't_quiet' is called by code alone and cannot be called from outside");
			REFUSED(Call + "t_merge", R"({"args": [[1]]})", 400, "takes records as an argument");
			REFUSED(Call + "nothing", R"({})", 404, "model 't.note' has no method 'nothing'");
			CHECK(AllIds() == FJsonDoc::array());
		});

		Run("remote: methods are called by name, with arguments of the right type", [&]
		{
			CHECK(Fresh({"tremote"}));
			const st_id NoteA = Note({{"name", "a"}, {"points", 1}});
			const st_id NoteB = Note({{"name", "b"}, {"points", 2}});
			auto Call = [&](const char* Method, const FJsonDoc& Args, const FJsonDoc& Ids = FJsonDoc::array())
			{
				return Post(Notes + "/call/" + Method, FJsonDoc{{"ids", Ids}, {"args", Args}});
			};
			CHECK(Call("t_add", ParseJson("[5]"), IdList({NoteA, NoteB})).Body.at("result") == 13); // 6 + 7
			CHECK(Post(Notes + "/read", FJsonDoc{{"ids", IdList({NoteA, NoteB})}, {"fields", {"points"}}}).Body.at("records") ==
			      FJsonDoc::array({FJsonDoc{{"id", NoteA}, {"points", 6}}, FJsonDoc{{"id", NoteB}, {"points", 7}}}));
			CHECK(Call("t_rename", ParseJson(R"(["new"])"), IdList({NoteA})).Body.at("result") == true);
			CHECK(Call("display_name", ParseJson("[]"), IdList({NoteA})).Body.at("result") == "new");
			CHECK(Call("t_scale", ParseJson("[2.5]")).Body.at("result") == 5.0);
			CHECK(Call("t_scale", ParseJson("[2]")).Body.at("result") == 4.0); // a whole number is a number
			CHECK(Call("t_echo", ParseJson(R"(["hi"])")).Body.at("result") == "hi");
			CHECK(Call("t_echo", ParseJson("[7]")).Body.at("result") == 7);
			CHECK(Call("t_echo", ParseJson("[1.5]")).Body.at("result") == 1.5);
			CHECK(Call("t_echo", ParseJson("[true]")).Body.at("result") == true);
			CHECK(Call("t_echo", ParseJson("[null]")).Body.at("result").is_null());
			CHECK(Call("t_echo", ParseJson("[[1, 2]]")).Body.at("result") == ParseJson("[1, 2]"));
			CHECK(Call("t_find", ParseJson(R"([[["points", ">", 6]]])")).Body.at("result") == IdList({NoteB}));
			CHECK(Call("search", ParseJson("[[]]")).Body.at("result") == IdList({NoteA, NoteB}));
			CHECK_EQ(Post(Notes + "/name_search").Body.at("result").size(), size_t{2}); // no name: all of them
			const FJsonDoc Made = Call("t_make", ParseJson(R"([{"name": "made", "parent_id": 1}])")).Body.at("result");
			CHECK(Made.is_array() && Made.size() == 1);
			CHECK(AllIds().size() == 3);
			for (const int Nothing : {0, -1}) // links to none
			{
				const st_id Orphan = Note({{"name", "orphan"}, {"parent_id", Nothing}});
				CHECK(Post(Notes + "/read", FJsonDoc{{"ids", IdList({Orphan})}, {"fields", {"parent_id"}}}).Body.at("records").at(0).at("parent_id").is_null());
			}
		});

		Run("remote: the sample apps work the same from outside", [&]
		{
			CHECK(Start(Storage("remote")));
			CHECK(Install({"sale", "loyalty"}));
			const std::string Partners = "/api/models/res.partner";
			const std::string Orders = "/api/models/sale.order";
			const std::string Lines = "/api/models/sale.order.line";
			auto Make = [&](const std::string& Model, const FJsonDoc& Values)
			{ return Post(Model + "/create", FJsonDoc{{"values", Values}}).Body.at("id").get<st_id>(); };
			const st_id Ada = Make(Partners, {{"name", "Ada"}, {"email", "ada@example.com"}, {"kind", "reseller"}});
			const st_id Order = Make(Orders, {{"name", "R-1"}, {"partner_id", Ada}, {"amount", 50}});
			const st_id Desk = Make(Lines, {{"name", "Desk"}, {"order_id", Order}, {"price", 300.0}});
			const st_id Lamp = Make(Lines, {{"name", "Lamp"}, {"order_id", Order}, {"price", 40}});

			FJsonDoc Got = Post(Orders + "/read", FJsonDoc{{"ids", IdList({Order})}}).Body.at("records").at(0);
			CHECK(Got["partner_id"] == (FJsonDoc{{"id", Ada}, {"name", "Ada"}}));
			CHECK(Got["line_ids"] == IdList({Desk, Lamp}));
			CHECK(Got["total_amount"] == 340.0);              // worked out from the lines
			CHECK(Got["partner_email"] == "ada@example.com"); // read through the link
			CHECK(Got["state"] == "draft");

			CHECK(Post(Orders + "/call/confirm", FJsonDoc{{"ids", IdList({Order})}}).Body.at("result") == true);
			CHECK(Post(Orders + "/call/total", FJsonDoc{{"ids", IdList({Order})}}).Body.at("result") == 340.0);
			const st_id Big = Make(Orders, {{"name", "R-2"}, {"partner_id", Ada}, {"amount", 500}});
			CHECK(Post(Orders + "/call/action_cancel", FJsonDoc{{"ids", IdList({Big})}}).Body.at("result") == true);
			const FRemote Over = Post(Orders + "/call/confirm", FJsonDoc{{"ids", IdList({Big})}});
			CHECK_EQ(Over.Status, 422);
			CHECK(Has(Over.Error(), "Order R-2 is cancelled"));
			const st_id Lined = Post(Orders + "/create", FJsonDoc{{"values", {{"name", "R-3"}, {"partner_id", Ada}, {"line_ids", ParseJson(R"([[0, 0, {"name": "Sofa", "price": 390}], [0, 0, {"name": "Rug", "price": 20}]])")}}}}).Body.at("id").get<st_id>();
			CHECK(Post(Orders + "/unlink", FJsonDoc{{"ids", IdList({Lined})}}).Status == 200);
			Got = Post(Orders + "/search", FJsonDoc{{"domain", FJsonDoc::array({FJsonDoc::array({"partner_id", "=", Ada})})}, {"fields", {"state"}}}).Body.at("records");
			CHECK(Got == FJsonDoc::array({FJsonDoc{{"id", Order}, {"state", "sale"}}, FJsonDoc{{"id", Big}, {"state", "cancel"}}}));
			CHECK(Post(Partners + "/call/greeting", FJsonDoc{{"ids", IdList({Ada})}}).Body.at("result") == "Hello Ada (reseller) *member*"); // three apps, one method

			// A form that is still being filled in saves nothing and uses nothing up: the next record gets the next
			// id, the next order the next number, and what an app does when a record is saved has not happened.
			const st_id Before = Make(Partners, {{"name", "Before"}, {"email", "b@example.com"}});
			for (int Turn = 0; Turn < 5; ++Turn)
			{
				CHECK(Post(Partners + "/onchange", FJsonDoc{{"values", {{"name", "Typing"}}}, {"field", "name"}}).Status == 200);
				CHECK(Post(Partners + "/onchange", FJsonDoc{{"id", Ada}, {"values", {{"name", "Ada L."}}}, {"field", "name"}}).Status == 200);
			}
			CHECK_EQ(Make(Partners, {{"name", "After"}, {"email", "a@example.com"}}), Before + 1);
			const st_id First = Make(Orders, {{"partner_id", Ada}});
			const FRemote Typed = Post(Orders + "/onchange", FJsonDoc{{"values", {{"name", "New"}, {"partner_id", Ada}}}, {"field", "partner_id"}});
			CHECK(Typed.Status == 200 && Typed.Body["value"]["partner_email"] == "ada@example.com" && !Typed.Body["value"].contains("name"));
			const st_id Second = Make(Orders, {{"partner_id", Ada}});
			CHECK_EQ(Second, First + 1);
			Got = Post(Orders + "/read", FJsonDoc{{"ids", IdList({First, Second})}, {"fields", {"name"}}}).Body.at("records");
			CHECK(Got[0]["name"] == "S00001" && Got[1]["name"] == "S00002");
			CHECK(Post(Partners + "/read", FJsonDoc{{"ids", IdList({Ada})}, {"fields", {"name"}}}).Body.at("records").at(0).at("name") == "Ada");

			CHECK(Post(Orders + "/search", ParseJson(R"({"domain": [["line_ids.price", ">", 100]]})")).Body.at("ids") == IdList({Order}));
			CHECK(Post(Partners + "/search", ParseJson(R"({"domain": [["order_ids.total_amount", ">=", 340]]})")).Body.at("ids") == IdList({Ada}));
			CHECK(Has(Post(Partners + "/search", ParseJson(R"({"domain": [["revenue", ">=", 340]]})")).Error(), "search the children instead"));
			FRemote const Set = Post(Orders + "/write", FJsonDoc{{"ids", IdList({Order})}, {"values", {{"total_amount", 1}}}});
			CHECK_EQ(Set.Status, 422);
			CHECK(Has(Set.Error(), "cannot be set directly"));
			FRemote const Choice = Post(Orders + "/write", FJsonDoc{{"ids", IdList({Order})}, {"values", {{"state", "nope"}}}});
			CHECK_EQ(Choice.Status, 422);
			CHECK(Has(Choice.Error(), "does not have the choice 'nope'"));
			CHECK_EQ(Post(Partners + "/unlink", FJsonDoc{{"ids", IdList({Ada})}}).Status, 422); // she has orders
			CHECK(Post(Partners + "/search", ParseJson(R"({"domain": [["name", "=", "Ada"]]})")).Body.at("ids") == IdList({Ada}));

			const FRemote Described = Get(Orders);
			FJsonDoc Fields = FJsonDoc::object();
			for (const FJsonDoc& Item : Described.Body["fields"])
			{
				const std::string Name = Item.at("name").get<std::string>();
				Fields[std::string_view(Name)] = Item;
			}
			CHECK(Fields["total_amount"]["computed"] == true && Fields["total_amount"]["stored"] == true && Fields["total_amount"]["readonly"] == true);
			CHECK(Fields["total_amount"]["depends"] == ParseJson(R"(["line_ids.price_subtotal"])"));
			CHECK(Fields["partner_email"]["related"] == "partner_id.email" && Fields["partner_email"]["searchable"] == false);
			CHECK(Fields["state"]["selection"] == ParseJson(R"([{"value": "draft", "label": "Quotation"}, {"value": "sent", "label": "Quotation Sent"}, {"value": "sale", "label": "Sales Order"}, {"value": "cancel", "label": "Cancelled"}])"));
			CHECK(Fields["partner_id"]["on_delete"] == "restrict" && Fields["partner_id"]["model"] == "res.partner");

			const st_id Card = Make("/api/models/loyalty.card", {{"name", "Nia"}, {"points", 7}, {"email", "nia@example.com"}});
			Got = Post("/api/models/loyalty.card/read", FJsonDoc{{"ids", IdList({Card})}, {"fields", {"label", "name", "partner_id"}}}).Body.at("records").at(0);
			CHECK(Got["label"] == "Nia (7)" && Got["name"] == "Nia" && Got["partner_id"]["name"] == "Nia");
		});

		Run("remote: JSON-RPC 2.0, one call or a batch in one request", [&]
		{
			CHECK(Fresh({"tremote"}));
			auto Rpc = [&](const FJsonDoc& Body)
			{ return Remote("POST", "/api/rpc", Body); };
			FRemote One = Rpc(ParseJson(R"({"jsonrpc": "2.0", "id": 1, "method": "t.note.create", "params": {"values": {"name": "a", "points": 1}}})"));
			CHECK_EQ(One.Status, 200);
			CHECK(One.Body["jsonrpc"] == "2.0" && One.Body["id"] == 1 && !One.Body.contains("error"));
			const st_id Created = One.Body["result"]["id"].get<st_id>();

			FJsonDoc Calls = ParseJson(R"([
            {"jsonrpc": "2.0", "id": "x", "method": "t.note.create", "params": {"values": {"name": "b"}}},
            {"jsonrpc": "2.0", "id": 2, "method": "t.note.create", "params": {"values": {"points": 5}}},
            {"jsonrpc": "2.0", "method": "t.note.create", "params": {"values": {"name": "quiet"}}},
            {"jsonrpc": "2.0", "id": 3, "method": "t.note.search", "params": {"fields": ["name"]}},
            {"jsonrpc": "2.0", "id": 4, "method": "t.nothing.read", "params": {"ids": [1]}},
            {"jsonrpc": "2.0", "id": 5, "method": "t.note.t_add", "params": {"ids": [1], "args": ["x"]}},
            {"id": 6, "method": "t.note.search"},
            7,
            {"jsonrpc": "2.0", "id": 8, "method": "t.note.t_add", "params": {"ids": [1], "args": [4]}},
            {"jsonrpc": "2.0", "id": 9, "method": "models"},
            {"jsonrpc": "2.0", "id": 10, "method": "t.note.search", "params": [1]}
        ])");
			Calls[5]["params"]["ids"] = IdList({Created});
			Calls[8]["params"]["ids"] = IdList({Created});
			FRemote const Batch = Rpc(Calls);
			CHECK_EQ(Batch.Status, 200);
			CHECK(Batch.Body.is_array() && Batch.Body.size() == 10); // the call without an id gets no answer
			const FJsonDoc& Item = Batch.Body;
			CHECK(Item[0]["id"] == "x" && Item[0]["result"]["id"].is_number());
			CHECK(Item[1]["id"] == 2 && Item[1]["error"]["code"] == -32000 && !Item[1].contains("result")); // refused by the model; the rest goes on
			FStrings Names;
			for (const FJsonDoc& Rec : Item[2]["result"]["records"])
			{
				Names.push_back(Rec["name"]);
			}
			CHECK_EQ(Names, (FStrings{"a", "b", "quiet"})); // calls run in the order given, each kept as it finishes
			CHECK(Item[3]["id"] == 4 && Item[3]["error"]["code"] == -32601);
			CHECK(Item[4]["id"] == 5 && Item[4]["error"]["code"] == -32602);
			CHECK(Item[5]["id"] == 6 && Item[5]["error"]["code"] == -32600);
			CHECK(Item[6]["id"].is_null() && Item[6]["error"]["code"] == -32600);
			CHECK(Item[7]["id"] == 8 && Item[7]["result"]["result"] == 5);
			CHECK(Item[8]["result"].is_array());
			CHECK(Item[9]["error"]["code"] == -32602);

			const Server::FReply Quiet = Asked("POST", "/api/rpc", R"({"jsonrpc": "2.0", "method": "t.note.search"})");
			CHECK_EQ(Quiet.Status, 204);
			CHECK(Quiet.Body.empty());
			CHECK(JsonOf(Asked("POST", "/api/rpc", "{oops")).at("error").at("code") == -32700);
			CHECK(Rpc(ParseJson("[]")).Body.at("error").at("code") == -32600);
			FJsonDoc Many = FJsonDoc::array();
			for (int Nth = 0; Nth < 1000; ++Nth)
			{
				Many.push_back(ParseJson(R"({"jsonrpc": "2.0", "id": 1, "method": "nothing"})"));
			}
			CHECK_EQ(Rpc(Many).Body.size(), size_t{1000}); // as many as may be: each is answered
			Many.push_back(Many[0]);
			const FRemote TooMany = Rpc(Many);
			CHECK(TooMany.Body["error"]["code"] == -32600 && Has(TooMany.Body["error"]["message"].get<std::string>(), "at most 1000 calls"));
			const FJsonDoc Read = Core::ReadOutsideJson(R"({"b": [1, {"z": 2, "y": 3}], "a": 2, "a": 3})");
			CHECK_EQ(Read.dump(), std::string(R"({"a":3,"b":[1,{"y":3,"z":2}]})")); // sorted, and of a key given twice the last
			CHECK(Core::ReadOutsideJson(std::string(65, '[') + std::string(65, ']')).is_discarded());
			CHECK(Core::ReadOutsideJson(std::string(64, '[') + std::string(64, ']')).is_array());
			CHECK(Core::ReadOutsideJson("{oops").is_discarded());
			for (const auto& [Text, Said] : {std::pair(std::string("{oops"), "at line 1, column 2"), std::pair(std::string(65, '['), "nested deeper than 64")})
			{
				std::string Why;
				try
				{
					Core::ReadOutsideJson(Text, true);
				}
				catch (const FJsonDoc::parse_error& Problem)
				{
					Why = Problem.what();
				}
				CHECK(Has(Why, Said));
			}
			// An object of very many keys is read in a time that grows with them, not with their square: refused at once
			std::string Wide = R"({"values": {)";
			for (int Nth = 0; Nth < 400000; ++Nth)
			{
				Wide += (Nth ? ",\"k" : "\"k") + std::to_string(Nth) + "\": 0";
			}
			Wide += "}}";
			CHECK_EQ(Asked("POST", "/api/models/t.note/create", Wide).Status, 400);
			// Read by the kind that sorts its keys, which is what keeps it quick (read as before, it took many minutes): told
			// apart by the order, not by a clock, which a busy computer slows down.
			const Server::FReply Unsorted = Asked("POST", "/api/models/t.note/create", R"({"values": {"zz_none": 0, "aa_none": 0}})");
			CHECK_EQ(Unsorted.Status, 400);
			CHECK(Has(Unsorted.Body, "aa_none") && !Has(Unsorted.Body, "zz_none"));
			CHECK(Rpc(ParseJson(R"({"jsonrpc": "2.0", "id": 1, "method": "model", "params": {"model": "t.note"}})")).Body.at("result").at("model") == "t.note");
			CHECK(Rpc(ParseJson(R"({"jsonrpc": "2.0", "id": 1, "method": "nothing"})")).Body.at("error").at("code") == -32601);
		});

		Run("remote: an all-or-nothing batch is one transaction", [&]
		{
			CHECK(Fresh({"tremote"}));
			auto Atomic = [&](const FJsonDoc& Body)
			{ return Remote("POST", "/api/rpc/atomic", Body); };
			FRemote Bad = Atomic(ParseJson(R"([
            {"jsonrpc": "2.0", "id": 1, "method": "t.note.create", "params": {"values": {"name": "a"}}},
            {"jsonrpc": "2.0", "id": 2, "method": "t.note.create", "params": {"values": {"points": 5}}},
            {"jsonrpc": "2.0", "id": 3, "method": "t.note.create", "params": {"values": {"name": "c"}}}
        ])"));
			CHECK(Bad.Body[0]["error"]["code"] == -32002 && Has(Bad.Body[0]["error"]["message"], "not kept: call 2"));
			CHECK(Bad.Body[1]["error"]["code"] == -32000);
			CHECK(Bad.Body[2]["error"]["code"] == -32002 && Has(Bad.Body[2]["error"]["message"], "not run: call 2"));
			CHECK(AllIds() == FJsonDoc::array());

			FRemote Good = Atomic(ParseJson(R"([
            {"jsonrpc": "2.0", "id": 1, "method": "t.note.create", "params": {"values": {"name": "a", "points": 1}}},
            {"jsonrpc": "2.0", "id": 2, "method": "t.note.create", "params": {"values": {"name": "b", "points": 2}}},
            {"jsonrpc": "2.0", "id": 3, "method": "t.note.search", "params": {"domain": [["points", ">", 0]], "fields": ["name"]}}
        ])"));
			CHECK(Good.Body[0]["result"]["id"].is_number() && Good.Body[1]["result"]["id"].is_number());
			CHECK(Good.Body[2]["result"]["ids"].size() == 2); // a later call sees what the earlier ones did
			CHECK(AllIds().size() == 2);
		});

		Run("remote: a path that leads nowhere, or is asked for the wrong way, is told so", [&]
		{
			CHECK(Fresh({"tremote"}));
			const auto Told = [](const char* Method, const std::string& Path, const char* Body, int Status, const char* Words)
			{
				const Server::FReply Got = Asked(Method, Path, Body);
				return Got.Status == Status && Has(Got.Body, Words) ? std::string() : std::string(Method) + " " + Path + " answered " + std::to_string(Got.Status) + ": " + Got.Body;
			};
			const std::string Live = R"({"live": true})";
			for (const std::string& Wrong : {Told("GET", "/", "", 404, "the interface is under /api"), Told("GET", "/elsewhere/session", "", 404, "the interface is under /api"),
			                                 Told("PUT", "/api/models", "", 405, "use GET or POST"), Told("POST", "/api/rpc/other", "{}", 404, "JSON-RPC lives at"),
			                                 Told("GET", "/api/rpc", "", 405, "use POST for JSON-RPC"), Told("GET", "/api/actions", "", 404, "there is no 'actions' under /api"),
			                                 Told("GET", "/api/sheets/other", "", 404, "there is no 'sheets' under /api"), Told("POST", "/api/actions/1/search", Live.c_str(), 404, "there is no 'actions' under /api"),
			                                 Told("GET", "/api/models/t.note/search", Live.c_str(), 405, "use POST for 'search'"), Told("POST", "/api/models/t.note/call", "{}", 404, "there is no 'call'"),
			                                 Told("POST", "/api/models/t.note/search/t_add", "{}", 404, "there is no 'search'"), Told("POST", "/api/models/t.note/search/a", "{}", 404, "there is no 'search'"),
			                                 Told("POST", Notes + "/call/t_add", R"({"ids": [], "args": {"a": 1}})", 400, "given as the list")})
			{
				CHECK_EQ(Wrong, std::string());
			}
			// A path comes without its query string (the edge gives that apart, Server::QueryString): a '?' is a letter of it.
			CHECK_EQ(Told("GET", "/api/models?x=/y", "", 404, "there is no 'models?x=' under /api"), std::string());
		});

		Run("remote: JSON-RPC calls written wrongly are told so, under their own id where they have one", [&]
		{
			CHECK(Fresh({"tremote"}));
			const FRemote Batch = Remote("POST", "/api/rpc", ParseJson(R"([
            {"id": "s", "method": "info"},
            {"jsonrpc": "2.0", "id": {"o": 1}, "method": "info"},
            {"jsonrpc": "1.0", "id": 3, "method": "info"},
            {"jsonrpc": "2.0", "id": 4},
            {"jsonrpc": "2.0", "id": 5, "method": 5},
            {"jsonrpc": "2.0", "id": [6], "method": "info"},
            {"jsonrpc": "2.0", "id": null, "method": "info"},
            {"jsonrpc": "2.0", "id": 8, "method": "info"},
            {"jsonrpc": "2.0", "id": 9, "method": "model", "params": {}},
            {"jsonrpc": "2.0", "id": 10, "method": "model", "params": {"model": 5}},
            {"jsonrpc": "2.0", "id": 11, "method": "t.note.search", "params": [1]},
            {"jsonrpc": "2.0", "id": 12, "method": "apps"}
        ])"));
			CHECK(Batch.Body.is_array() && Batch.Body.size() == 12);
			const FJsonDoc Ids = FJsonDoc::array({"s", nullptr, 3, 4, 5, nullptr, nullptr, 8, 9, 10, 11, 12});
			for (size_t Index = 0; Index < 6; ++Index)
			{
				CHECK(Batch.Body[Index]["id"] == Ids[Index] && Batch.Body[Index]["error"]["code"] == -32600);
			}
			CHECK(Batch.Body[6]["id"].is_null() && Batch.Body[6]["result"]["name"] == "strata"); // an id of null is answered
			CHECK(Batch.Body[7]["id"] == 8 && Batch.Body[7]["result"]["name"] == "strata");
			const auto Said = [&](size_t Index)
			{ return Batch.Body[Index]["error"].value("message", std::string()); };
			CHECK(Has(Said(8), "\"model\" is missing") && Has(Said(9), "\"model\" is missing") && Has(Said(10), "\"params\" must be an object"));
			CHECK(Batch.Body[11]["id"] == 12 && !Batch.Body[11].contains("error"));
			const FRemote Empty = Remote("POST", "/api/rpc", FJsonDoc::object());
			CHECK(Empty.Body["id"].is_null() && Has(Empty.Body["error"]["message"].get<std::string>(), "a call looks like"));
			const FRemote Quiet = Remote("POST", "/api/rpc", ParseJson(R"([{"jsonrpc": "2.0", "method": "info"}, {"jsonrpc": "2.0", "id": 2, "method": "info"}])"));
			CHECK(Quiet.Body.size() == 1 && Quiet.Body[0]["id"] == 2); // a call without an id is told nothing
		});

		Run("remote: a value that cannot be worked out fails the request, whether when it is saved or read", [&]
		{
			CHECK(Fresh({"tremote", "tfee"}));
			const FRemote Unsaved = Post("/api/models/t.fee/create", {{"values", {{"base", 13}}}});
			CHECK(Unsaved.Status == 409 && Has(Unsaved.Error(), "no fee for 13"));
			const st_id Seven = Post("/api/models/t.fee/create", {{"values", {{"base", 7}}}}).Body.at("id");
			CHECK_EQ(Post("/api/models/t.fee/read", {{"ids", {Seven}}, {"fields", {"fee"}}}).Body.at("records").at(0).at("fee"), FJsonDoc(14));
			for (const char* Field : {"friend_ids", "partner_id"})
			{
				const FRemote Read = Post("/api/models/t.fee/read", {{"ids", {Seven}}, {"fields", {Field}}});
				CHECK(Read.Status >= 400 && Has(Read.Error(), "nothing for 7"));
			}
			const FRemote Together = Remote("POST", "/api/rpc/atomic", ParseJson(R"([
            {"jsonrpc": "2.0", "id": 1, "method": "t.fee.create", "params": {"values": {"base": 1}}},
            {"jsonrpc": "2.0", "id": 2, "method": "t.fee.create", "params": {"values": {"base": 13}}}
        ])"));
			CHECK(Together.Body.size() == 2 && Together.Body[0]["error"]["code"] == -32001 && Together.Body[1]["error"]["code"] == -32001); // the saving failed: none was kept
			CHECK_EQ(Post("/api/models/t.fee/search", FJsonDoc::object()).Body.at("ids").size(), size_t{1});
		});

		Run("remote: over HTTP, only this computer and its own pages may ask", [&]
		{
			CHECK(Fresh({"tremote"}));
			std::string ErrorText;
			{
				Server::FServer Elsewhere;
				CHECK(!Elsewhere.Start("0.0.0.0", 0, ErrorText)); // anyone on the network could reach it
				CHECK(Has(ErrorText, "without encrypted connections"));
			}
			Server::FServer Server;
			CHECK(Server.Start("127.0.0.1", 0, ErrorText));
			const int Port = Server.Port();
			CHECK(Port > 0);
			auto Ask = [&](const char* Method, const std::string& Path, const std::string& Body = "", const Server::FHeaders& Headers = {},
			               const std::string& Type = "application/json")
			{
				return Server::Request("127.0.0.1", Port, Method, Path, Body, AdminHeaders(Headers), Type);
			};
			const std::string Create = Notes + "/create";
			const std::string One = R"({"values": {"name": "over the wire"}})";

			Server::FReply const Info = Ask("GET", "/api");
			CHECK_EQ(Info.Status, 200);
			CHECK(JsonOf(Info).at("name") == "strata");
			CHECK_EQ(Ask("POST", Create, One).Status, 200);
			CHECK_EQ(Ask("GET", "/favicon.ico").Status, 404);
			CHECK(JsonOf(Ask("GET", "/favicon.ico")).at("error").at("message").is_string());

			// What a page of another website can make a browser send is refused.
			CHECK_EQ(Ask("POST", Create, One, {}, "text/plain").Status, 415);
			CHECK_EQ(Ask("POST", Create, One, {{"Origin", "http://evil.example"}}).Status, 403);
			CHECK_EQ(Ask("POST", Create, One, {{"Origin", "http://localhost.evil.example"}}).Status, 403);
			CHECK_EQ(Ask("GET", "/api", "", {{"Host", "evil.example"}}).Status, 403);
			// A page served from this computer (the web client while it is being developed) may ask.
			Server::FReply const Local = Ask("GET", "/api", "", {{"Origin", "http://localhost:5173"}});
			CHECK_EQ(Local.Status, 200);
			CHECK_EQ(Local.Header("Access-Control-Allow-Origin"), std::string("http://localhost:5173"));
			CHECK_EQ(Local.Header("Vary"), std::string("Origin")); // a cache keeps the answer apart from that of other pages
			Server::FReply const Pre = Ask("OPTIONS", Create, "", {{"Origin", "http://localhost:5173"}, {"Access-Control-Request-Method", "POST"}});
			CHECK_EQ(Pre.Status, 204);
			CHECK(Has(Pre.Header("Access-Control-Allow-Methods"), "POST") && Pre.Body.empty());
			CHECK(Pre.Header("Access-Control-Allow-Headers") == "Content-Type" && Pre.Header("Access-Control-Max-Age") == "600");
			for (const char* Unknown : {"file://localhost", "null"})
			{ // a page from a file on the disk, or one that will not say where it is from
				CHECK_EQ(Ask("POST", Create, One, {{"Origin", Unknown}}).Status, 403);
			}
			CHECK(AllIds().size() == 1);

			// A batch is one request on the wire.
			Server::FReply const Batch = Ask("POST", "/api/rpc", R"([{"jsonrpc": "2.0", "id": 1, "method": "t.note.create", "params": {"values": {"name": "x"}}},
                                                         {"jsonrpc": "2.0", "id": 2, "method": "t.note.create", "params": {"values": {"name": "y"}}}])");
			CHECK_EQ(Batch.Status, 200);
			CHECK(JsonOf(Batch).size() == 2);

			// Many requests at once: each has its own environment, connection and transaction.
			std::atomic<int> Ok{0};
			std::vector<std::thread> Threads;
			Threads.reserve(8);
			for (int ThreadIndex = 0; ThreadIndex < 8; ++ThreadIndex)
			{
				Threads.emplace_back([&]
				{
					for (int Index = 0; Index < 20; ++Index)
					{
						if (Server::Request("127.0.0.1", Port, "POST", Create, One, Program().AsAdmin).Status == 200)
						{
							++Ok;
						}
					}
				});
			}
			for (auto& Worker : Threads)
			{
				Worker.join();
			}
			CHECK_EQ(Ok.load(), 160);
			CHECK(AllIds().size() == 163);

			Server.Stop();
			const Server::FReply Gone = Ask("GET", "/api");
			CHECK(Gone.Status == 0 && !Gone.Body.empty()); // nobody is listening any more, which is said
		});
	}

	void UnusualRequestTests()
	{
		Run("remote: a request that is badly written, comes too slowly or only in part is not carried out", []
		{
			FLoginWorld const World;
			std::string ErrorText;
			Server::FServer Server;
			CHECK(Server.Start("127.0.0.1", 0, ErrorText));
			const int Port = Server.Port();
			CHECK(!Server.Start("127.0.0.1", 0, ErrorText) && Server.Port() == Port && Has(ErrorText, "already running"));
			{
				Server::FServer Second;
				CHECK(!Second.Start("127.0.0.1", Port, ErrorText) && Has(ErrorText, "could not listen on 127.0.0.1:") && Second.Port() == 0); // the port is not shared
				CHECK(!Pretend::CanListenBeside(Port));                                                                                       // nor with another program that asks to share it
			}
			CHECK_EQ(Server::Request("127.0.0.1", Port, "GET", "/api/session").Status, 401);
			// The server is asked for by a name that is this computer's, written the way addresses are.
			const auto Under = [&](const char* Name)
			{ return Server::Request("127.0.0.1", Port, "GET", "/api/session", "", {{"Host", Name}}).Status; };
			for (const char* Own : {"localhost", "LOCALHOST:8711", "127.0.0.1:1", "[::1]", "[::1]:8711"})
			{
				CHECK_EQ(Under(Own), 401);
			}
			for (const char* Other : {"[::1", "[::1]8711", "localhost:", "localhost:abc", "localhost:123456", "localhost:80:80"})
			{
				CHECK_EQ(Under(Other), 403);
			}
			const Server::FReply Plain = Server::Request("127.0.0.1", Port, "GET", "/api/session");
			CHECK(Plain.Header("Access-Control-Allow-Origin").empty() && Plain.Header("Vary").empty()); // no page asked
			CHECK(Has(Server::Request("127.0.0.1", Port, "GET", "/api/session", "", {{"Transfer-Encoding", "chunked"}}).Body, "only a POST request has a body"));
			// What nothing answers is told in the same words as everything else.
			const std::string Nothing = Pretend::SentAsWritten(Port, {"DELETE /api HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n"});
			CHECK(Has(Nothing, " 404 ") && Has(Nothing, "the interface is under /api"));

			std::string Head = "POST /api/models/res.partner/create HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\nContent-Type: application/json\r\n";
			for (const auto& [Name, Value] : LogIn("sal", SalPw))
			{
				Head.append(Name).append(": ").append(Value).append("\r\n");
			}
			const auto Made = [&](const char* Name, size_t Length)
			{
				const std::string Body = FJsonDoc{{"values", {{"name", Name}}}}.dump();
				return std::vector<std::string>{Head + "Content-Length: " + std::to_string(Length ? Length : Body.size()) + "\r\n\r\n" + Body.substr(0, 5), Body.substr(5)};
			};
			const auto Contacts = [](const char* Name)
			{
				int64_t Out = 0;
				AsSystem([&](FEnv& Env)
				{ Out = Base::SearchCount(Env["res.partner"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Name}}); });
				return Out;
			};
			CHECK(Has(Pretend::SentAsWritten(Port, Made("In two pieces", 0)), " 200 ") && Contacts("In two pieces") == 1);
			// What arrived reads well, but there was to be more: the one who sent it is gone.
			Pretend::SentAsWritten(Port, Made("Cut off", 100), {}, true);
			// One who stays and sends no more (the server waits five seconds for the next piece): that is unfinished, not slow.
			const std::string Unfinished = Pretend::SentAsWritten(Port, Made("Unfinished", 100));
			CHECK(Has(Unfinished, " 400 ") && !Has(Unfinished, "took too long to arrive"));
			CHECK_EQ(Contacts("Unfinished"), int64_t{0});
			// Longer than it may take: no time at all, so that whatever comes is late however busy the computer is. Sent in one piece, for
			// nothing may be on its way when the server ends the connection.
			Server::SetSmallBodyTime(std::chrono::milliseconds(0));
			const std::vector<std::string> Slow = Made("Too slow", 0);
			const std::string Late = Pretend::SentAsWritten(Port, {Slow.at(0) + Slow.at(1)});
			CHECK(Has(Late, " 408 ") && Has(Late, "took too long to arrive"));
			Server.Stop();
			CHECK_EQ(Contacts("Cut off"), int64_t{0});
			CHECK_EQ(Contacts("Too slow"), int64_t{0});
		});

		Run("remote: the server runs the jobs that are due, and once an hour clears away what wizards left and looks for a newer certificate", []
		{
			const FLoginWorld World(true, {"sale", "tstep"});
			std::string ErrorText;
			const Core::FCertificate Old = Core::MakeCertificate({"127.0.0.1"});
			const Core::FCertificate New = Core::MakeCertificate({"127.0.0.1"});
			Server::FServer Server;
			CHECK(Server.Encrypt(Old.Certificate, Old.Key, ErrorText));
			bool bThere = false;
			Server.RenewCertificateFrom([&]() -> std::pair<std::string, std::string>
			{
				if (!bThere)
				{
					throw FError("there is none");
				}
				return {New.Certificate, New.Key};
			});
			CHECK(Server.Start("127.0.0.1", 0, ErrorText));
			const auto Left = []
			{
				int64_t Out = 0;
				AsSystem([&](FEnv& Env)
				{ Out = Base::SearchCount(Env["t.step"], FDomain()); });
				return Out;
			};
			AsSystem([](FEnv& Env)
			{
				Base::Create(Env["t.step"], Env.Vals());
				Env.Commit();
			});
			Server.DoHourlyWork(); // a certificate that cannot be had stops nothing
			CHECK_EQ(Left(), int64_t{1});
			AsSystem([&](FEnv& Env)
			{ PutRaw("t_step", Base::Search(Env["t.step"], FDomain()).Id(), "create_date", FValue(FDatetimeValue{FDatetimeValue::Now().Micros - (int64_t{3700} * 1000000)})); });
			bThere = true;
			Server.DoHourlyWork();
			CHECK_EQ(Left(), int64_t{0});
			CHECK_EQ(Server::Request("127.0.0.1", Server.Port(), "GET", "/api/session", "", {}, "application/json", New.Certificate).Status, 401);
			Server.Stop();
		});

		Run("remote: the hourly work comes by itself, and only once its time has passed again", []
		{
			Begin({});
			std::mutex Guard;
			std::condition_variable Looked;
			std::vector<std::chrono::steady_clock::time_point> Looks; // when the server looked for a newer certificate
			Server::FServer Server;
			Server.RenewCertificateFrom([&]() -> std::pair<std::string, std::string>
			{
				const std::scoped_lock<std::mutex> Lock(Guard);
				Looks.push_back(std::chrono::steady_clock::now());
				Looked.notify_all();
				throw FError("there is none");
			});
			Server::FJobThreads::SetHourlyWorkAfter(3); // seconds, and a turn each second
			Server.StartJobs(1);
			{
				std::unique_lock<std::mutex> Lock(Guard);
				CHECK(Looked.wait_for(Lock, std::chrono::seconds(60), [&]
				{ return Looks.size() >= 2; }));
				CHECK(Looks.size() >= 2 && Looks.at(1) - Looks.at(0) > std::chrono::milliseconds(2900)); // not at every turn
			}
			Server.Stop();
		});
	}

	void ClientPagesTest()
	{
		Run("the web client's pages are served next to /api", [&]
		{
			namespace fs = std::filesystem;
			const fs::path Folder = OwnTempPath("client_pages");
			fs::remove_all(Folder);
			fs::create_directories(Folder / "assets");
			std::string ErrorText;
			{
				Server::FServer Empty;
				CHECK(!Empty.ServeClient(Folder.string(), ErrorText) && Has(ErrorText, "there is no index.html in"));
			}
			std::ofstream(Folder / "index.html") << "<!doctype html><title>Strata</title><script src=\"/assets/app.js\"></script>";
			std::ofstream(Folder / "assets" / "app.js") << "console.log('strata')";
			CHECK(Fresh({}));
			Server::FServer Server;
			CHECK(Server.ServeClient(Folder.string(), ErrorText));
			CHECK(Server.Start("127.0.0.1", 0, ErrorText));
			const Server::FReply Page = Server::Request("127.0.0.1", Server.Port(), "GET", "/");
			CHECK(Page.Status == 200 && Has(Page.Body, "<title>Strata</title>") && Has(Page.Header("Content-Type"), "text/html"));
			CHECK_EQ(Page.Header("Cache-Control"), std::string("no-cache")); // a client built again is seen at once
			// What the browser is told it may do with the pages: only this server's own scripts, no other site's frame.
			CHECK(Has(Page.Header("Content-Security-Policy"), "script-src 'self';") && Has(Page.Header("Content-Security-Policy"), "frame-ancestors 'none'"));
			CHECK(Has(Page.Header("Content-Security-Policy"), "frame-src 'self' blob:")); // the Print Station prints a PDF it made itself
			CHECK(Page.Header("X-Frame-Options") == "DENY" && Page.Header("X-Content-Type-Options") == "nosniff" && Page.Header("Referrer-Policy") == "no-referrer");
			// Asked with HEAD, as scanners ask, the page says the same rules (httplib's file handler sees GET only).
			const Server::FReply Head = Server::Request("127.0.0.1", Server.Port(), "HEAD", "/");
			CHECK(Head.Status == 200 && Head.Header("Content-Security-Policy") == Page.Header("Content-Security-Policy") && Head.Header("X-Frame-Options") == "DENY" &&
			      Head.Header("Referrer-Policy") == "no-referrer");
			// Asked whether its copy is still good, the answer "not modified" says the same rules (httplib answers it before the
			// file handler).
			const Server::FReply Same = Server::Request("127.0.0.1", Server.Port(), "GET", "/", "", {{"If-None-Match", Page.Header("ETag")}});
			CHECK(Same.Status == 304 && Same.Header("Content-Security-Policy") == Page.Header("Content-Security-Policy") && Same.Header("X-Frame-Options") == "DENY" &&
			      Same.Header("X-Content-Type-Options") == "nosniff" && Same.Header("Referrer-Policy") == "no-referrer");
			const Server::FReply Script = Server::Request("127.0.0.1", Server.Port(), "GET", "/assets/app.js");
			CHECK(Script.Status == 200 && Script.Body == "console.log('strata')" && Script.Header("Cache-Control").empty());
			const Server::FReply Info = Server::Request("127.0.0.1", Server.Port(), "GET", "/api", "", AdminHeaders());
			CHECK(Info.Status == 200 && Has(Info.Body, "\"interface\""));
			CHECK(Info.Header("X-Content-Type-Options") == "nosniff" && Info.Header("Cache-Control") == "no-store");
			CHECK_EQ(Server::Request("127.0.0.1", Server.Port(), "GET", "/nothing.txt").Status, 404);
			CHECK(!Server.ServeClient(Folder.string(), ErrorText) && Has(ErrorText, "before the server starts"));
			Server.Stop();
			fs::remove_all(Folder);
		});
	}

	void NoFileBesideThePagesTest()
	{
		Run("the web client's folder is all that is served of the computer's files, however another is named (473)", []
		{
			namespace fs = std::filesystem;
			const fs::path Around = OwnTempPath("beside_the_pages");
			const fs::path Folder = Around / "client";
			fs::remove_all(Around);
			fs::create_directories(Folder / "assets");
			std::ofstream(Folder / "index.html") << "<!doctype html>";
			std::ofstream(Folder / "assets" / "app.js") << "the page's own";
			std::ofstream(Around / "strata.conf") << "db_password = never shown";
			CHECK(Fresh({}));
			std::string ErrorText;
			Server::FServer Server;
			CHECK(Server.ServeClient(Folder.string(), ErrorText));
			CHECK(Server.Start("127.0.0.1", 0, ErrorText));
			const auto Get = [&](const std::string& Path)
			{ return Server::Request("127.0.0.1", Server.Port(), "GET", Path); };
			CHECK_EQ(Get("/assets/%61pp.js").Body, "the page's own"); // what is written with % arrives, so the names below do as well
			std::string Whole;
			for (const char Letter : fs::absolute(Around / "strata.conf").generic_string())
			{
				Whole += Letter == ':' ? std::string("%3a") : std::string(1, Letter);
			}
			for (const std::string& Path : {std::string("/../strata.conf"), std::string("/%2e%2e/strata.conf"), std::string("/..%2fstrata.conf"), std::string("/..%5cstrata.conf"),
			                                std::string("/assets/..%5c..%5cstrata.conf"), std::string("/assets/../../strata.conf"), std::string("/%2e%2e%5cstrata.conf"), "/" + Whole, "/assets/" + Whole, "//" + Whole})
			{
				const Server::FReply Got = Get(Path);
				Everything::Hold(Got.Status >= 400 && !Has(Got.Body, "never shown"), Path, std::to_string(Got.Status));
			}
			Server.Stop();
			fs::remove_all(Around);
		});
	}

	// How many certificates somebody who connects is shown: both ends are here, and no network is between them.
	int CertificatesShown(Core::FServedCertificate& Served) noexcept
	{
		SSL_CTX* const ServerContext = SSL_CTX_new(TLS_server_method());
		SSL_CTX* const ClientContext = SSL_CTX_new(TLS_client_method());
		Served.ServeWith(ServerContext);
		SSL* const Serving = SSL_new(ServerContext);
		SSL* const Connecting = SSL_new(ClientContext);
		BIO* ServerEnd = nullptr;
		BIO* ClientEnd = nullptr;
		BIO_new_bio_pair(&ServerEnd, 0, &ClientEnd, 0);
		SSL_set_bio(Serving, ServerEnd, ServerEnd);
		SSL_set_bio(Connecting, ClientEnd, ClientEnd);
		SSL_set_accept_state(Serving);
		SSL_set_connect_state(Connecting);
		for (int Turn = 0; Turn < 10; ++Turn)
		{
			SSL_do_handshake(Connecting);
			SSL_do_handshake(Serving);
		}
		const STACK_OF(X509)* const Shown = SSL_get_peer_cert_chain(Connecting);
		const int Count = (Shown != nullptr) ? Core::OpenSsl::CountInList<X509>(Shown) : 0;
		SSL_free(Serving);
		SSL_free(Connecting);
		SSL_CTX_free(ServerContext);
		SSL_CTX_free(ClientContext);
		return Count;
	}

	// A certificate read, for what the server's own functions do not say of it.
	std::unique_ptr<X509, decltype(&X509_free)> CertificateIn(const std::string& Text)
	{
		BIO* const Memory = BIO_new_mem_buf(Text.data(), NumberAs<int>(Text.size()));
		X509* const Out = PEM_read_bio_X509(Memory, nullptr, nullptr, nullptr);
		BIO_free(Memory);
		return {Out, X509_free};
	}
	// The same certificate signed by an office that gives out certificates, and the office's own, which whoever trusts it has.
	std::pair<std::string, std::string> SignedByAnOffice(const std::string& Text)
	{
		const auto Written = [](X509* Certificate)
		{
			BIO* const Memory = BIO_new(BIO_s_mem());
			PEM_write_bio_X509(Memory, Certificate);
			char* Bytes = nullptr;
			const auto Size = BIO_get_mem_data(Memory, &Bytes);
			const std::string Out(Bytes, NumberAs<size_t>(Size));
			BIO_free(Memory);
			return Out;
		};
		const Core::OpenSsl::FPrivateKey Key = Core::OpenSsl::NewKey();
		const std::unique_ptr<X509, decltype(&X509_free)> Office(X509_new(), X509_free);
		X509_NAME* const Name = X509_get_subject_name(Office.get());
		X509_NAME_add_entry_by_txt(Name, "CN", MBSTRING_UTF8, Detail::BytesOf("An office").data(), -1, -1, 0);
		X509_set_issuer_name(Office.get(), Name);
		ASN1_INTEGER_set(X509_get_serialNumber(Office.get()), 1);
		X509_gmtime_adj(X509_getm_notBefore(Office.get()), -60);
		X509_gmtime_adj(X509_getm_notAfter(Office.get()), 3600);
		X509_set_pubkey(Office.get(), Key.get());
		X509_sign(Office.get(), Key.get(), EVP_sha256());
		const auto Certificate = CertificateIn(Text);
		X509_set_issuer_name(Certificate.get(), Name);
		X509_sign(Certificate.get(), Key.get(), EVP_sha256());
		return {Written(Certificate.get()), Written(Office.get())};
	}

	void EncryptedTests()
	{
		using Core::FCertificate;
		Run("encrypted: Strata's own certificate is for the names it is given, keeps until it ends or a name is new, and is never half of a pair", []
		{
			namespace fs = std::filesystem;
			const std::vector<std::string> Names{"localhost", "127.0.0.1", "erp.example.com"};
			const FCertificate Made = Core::MakeCertificate(Names);
			for (const std::string& Name : Names)
			{
				CHECK(Core::IsCertificateFor(Made.Certificate, Name));
			}
			CHECK(Core::IsCertificateFor(Made.Certificate, "ERP.example.com"));
			for (const char* Name : {"", "example.com", "a.erp.example.com", "127.0.0.2", "localhost.example.com", "Strata"})
			{
				CHECK(!Core::IsCertificateFor(Made.Certificate, Name));
			}
			CHECK(Core::IsOwnCertificate(Made.Certificate) && !Core::IsOwnCertificate(SignedByAnOffice(Made.Certificate).first));
			// It is for showing who this server is, and good for nothing else: whoever trusts it trusts nothing signed with it.
			const auto Read = CertificateIn(Made.Certificate);
			CHECK_EQ(X509_get_version(Read.get()), X509_VERSION_3); // the only one that may say which names it is for
			CHECK_EQ(X509_get_version(Read.get()), long(X509_VERSION_3));
			CHECK(X509_check_ca(Read.get()) == 0 && X509_get_ext_by_NID(Read.get(), NID_basic_constraints, -1) >= 0);
			CHECK(X509_get_key_usage(Read.get()) == KU_DIGITAL_SIGNATURE && X509_get_extended_key_usage(Read.get()) == XKU_SSL_SERVER);
			CHECK_EQ(Core::CertificateFingerprint(Made.Certificate).size(), size_t((32 * 3) - 1));
			CHECK_ERROR("not a name or an address", Core::MakeCertificate({"a.example,IP:10.0.0.1"}));
			CHECK_ERROR("cannot be read", Core::IsCertificateFor("no certificate", "localhost"));

			const fs::path Folder = OwnTempPath("certificate");
			fs::remove_all(Folder);
			const FCertificate First = Core::OwnCertificate(Folder.string(), Names);
			CHECK_EQ(Core::OwnCertificate(Folder.string(), Names).Certificate, First.Certificate); // people trusted it: it stays
			CHECK_EQ(Core::OwnCertificate(Folder.string(), {"localhost"}).Certificate, First.Certificate);
			const FCertificate More = Core::OwnCertificate(Folder.string(), {"localhost", "new.example.com"});
			CHECK(More.Certificate != First.Certificate && Core::IsCertificateFor(More.Certificate, "new.example.com"));
			// It stays one for the names of before: a computer back on yesterday's network needs no other.
			CHECK(Core::NamesOfCertificate(More.Certificate) == (std::vector<std::string>{"localhost", "new.example.com", "127.0.0.1", "erp.example.com"}));
			CHECK_EQ(Core::OwnCertificate(Folder.string(), Names).Certificate, More.Certificate);
			std::vector<std::string> Many(Core::MostCertificateNames - 1, "a.example");
			for (size_t Index = 0; Index < Many.size(); ++Index)
			{
				Many.at(Index) = "n" + std::to_string(Index) + ".example";
			}
			CHECK_EQ(Core::NamesOfCertificate(Core::OwnCertificate(Folder.string(), Many).Certificate).size(), Core::MostCertificateNames); // and no more of them than that
			CHECK(Core::NamesOfCertificate(Core::MakeCertificate({"::1"}).Certificate) == (std::vector<std::string>{"0:0:0:0:0:0:0:1"}));
			const int Left = Core::CertificateDaysLeft(First.Certificate); // asked once: a second may begin between two askings
			CHECK(Left == Core::CertificateDays - 1 || Left == Core::CertificateDays);
			const int Ended = Core::CertificateDaysLeft(Core::MakeCertificate({"localhost"}, -1).Certificate);
			CHECK(Ended == -1 || Ended == -2); // a slow computer comes to the second line a second later
			CHECK_ERROR("no folder to keep", Core::OwnCertificate("", Names));
			// An address is kept once, however it is written.
			const std::string Six = (Folder / "six").string();
			Core::OwnCertificate(Six, {"::1"});
			CHECK_EQ(Core::NamesOfCertificate(Core::OwnCertificate(Six, {"::1", "a.example"}).Certificate).size(), size_t{2});
			const auto Put = [&](const char* File, const std::string& Text)
			{ std::ofstream(Folder / File, std::ios::binary) << Text; };
			const auto Kept = [&](int Days) { // whether one that ends in so many days is still used
				const FCertificate Old = Core::MakeCertificate({"localhost"}, Days);
				Put("strata.crt", Old.Certificate);
				Put("strata.key", Old.Key);
				return Core::OwnCertificate(Folder.string(), {"localhost"}).Certificate == Old.Certificate;
			};
			CHECK(Kept(Core::RenewDays + 1) && !Kept(Core::RenewDays - 1) && !Kept(-1));
			// Another one's key, and then no certificate at all: both are made again.
			CHECK(Kept(Core::RenewDays + 1));
			Put("strata.key", First.Key);
			CHECK(Core::OwnCertificate(Folder.string(), {"localhost"}).Key != First.Key);
			Put("strata.crt", "nothing");
			CHECK(Core::IsCertificateFor(Core::OwnCertificate(Folder.string(), {"localhost"}).Certificate, "localhost"));

			const std::string File = (Folder / "strata.crt").string();
			const std::string KeyFile = (Folder / "strata.key").string();
			CHECK_EQ(Core::ReadCertificate(File, KeyFile).Certificate, Core::OwnCertificate(Folder.string(), {"localhost"}).Certificate);
			CHECK_ERROR("nothing to read in", Core::ReadCertificate(File, KeyFile + ".no"));
			CHECK_ERROR("nothing to read in", Core::ReadCertificate(File + ".no", KeyFile));
			Put("strata.key", First.Key);
			ERR_clear_error();
			CHECK_ERROR("is not the one the certificate in", Core::ReadCertificate(File, KeyFile));
			// What OpenSSL said of something refused is not left for the next connection to stumble over.
			CHECK_EQ(ERR_peek_error(), 0UL);
			CHECK_ERROR("cannot be read", Core::IsOwnCertificate("no certificate"));
			CHECK_EQ(ERR_peek_error(), 0UL);
			Core::FServedCertificate().Take(Made);
			CHECK_EQ(ERR_peek_error(), 0UL);
			Core::MakeCertificate({"localhost"});
			CHECK_EQ(ERR_peek_error(), 0UL);
			Put("strata.key", "-----BEGIN ENCRYPTED PRIVATE KEY-----\nMIIB\n-----END ENCRYPTED PRIVATE KEY-----\n");
			CHECK_ERROR("not protected by a password", Core::ReadCertificate(File, KeyFile)); // and nobody is asked for one
			CHECK_ERROR("cannot write", Core::WritePrivateFile(Folder / "no such folder" / "strata.key", "a key"));
			CHECK_EQ(ERR_peek_error(), 0UL);
			fs::remove_all(Folder);

			const std::vector<std::string> Own = Core::NamesOfThisComputer();
			CHECK(Own.size() > 3 && Own.at(0) == "localhost"); // and what it is called
			constexpr int Room = 256;
			std::array<char, Room> Called{};
			CHECK(gethostname(Called.data(), Room) != 0 || Own.at(3) == Core::Lower(Called.data()));
			CHECK(Core::IsCertificateFor(Core::MakeCertificate(Own).Certificate, Own.at(3)));
			CHECK(!Core::OwnCertificateFolder().empty());
		});

		Run("encrypted: other computers may connect then, under the certificate's names only, and the login's cookie never crosses unencrypted", []
		{
			FLoginWorld const World;
			std::string ErrorText;
			const FCertificate Pair = Core::MakeCertificate({"localhost", "127.0.0.2", "erp.example.com"});
			const FCertificate Other = Core::MakeCertificate({"127.0.0.2"});
			Server::FServer Server;
			CHECK(!Server.Encrypt(Pair.Certificate, Other.Key, ErrorText) && Has(ErrorText, "cannot be encrypted"));
			CHECK(Server.Encrypt(Pair.Certificate, Pair.Key, ErrorText));
			CHECK(Server.Start("127.0.0.2", 0, ErrorText)); // not this computer's usual address, and yet one no firewall asks about
			CHECK(!Server.Encrypt(Pair.Certificate, Pair.Key, ErrorText) && Has(ErrorText, "before it starts"));
			const int Port = Server.Port();
			const std::string Login = FJsonDoc{{"login", "sal"}, {"password", SalPw}}.dump();
			const auto Ask = [&](const char* Method, const std::string& Path, const std::string& Body = "", const Server::FHeaders& Headers = {})
			{ return Server::Request("127.0.0.2", Port, Method, Path, Body, Headers, "application/json", Pair.Certificate); };
			const Server::FReply Entered = Ask("POST", "/api/session/login", Login);
			CHECK_EQ(Entered.Status, 200);
			CHECK(Has(Entered.Header("Set-Cookie"), "; HttpOnly; SameSite=Strict; Secure"));
			// Its cookies are called so that no page read unencrypted can plant one; the plain names count for nothing here.
			const std::string Token = CookieSet(Entered, "__Host-session_id");
			CHECK(!Token.empty() && !CookieSet(Entered, "__Host-strata_device").empty() && CookieSet(Entered, "session_id").empty());
			CHECK_EQ(Ask("GET", "/api/session", "", {{"Cookie", "session_id=planted; __Host-session_id=" + Token}}).Status, 200);
			CHECK_EQ(Ask("GET", "/api/session", "", With(Token)).Status, 401);
			// A browser takes such a name only for the whole host, and nobody else's beside it: two of one name are nobody's (592).
			CHECK(Has(Entered.Header("Set-Cookie"), "; Path=/; "));
			CHECK_EQ(Ask("GET", "/api/session", "", {{"Cookie", "__Host-session_id=" + Token + "; __Host-session_id=planted"}}).Status, 401);
			CHECK_EQ(Ask("GET", "/api/session", "", {{"Cookie", "__Host-session_id=planted; __Host-session_id=" + Token}}).Status, 401);
			CHECK_EQ(Server::Handle("GET", "/api/session", "", {{"Cookie", "__Host-session_id=" + Token}}).Status, 401);
			CHECK(Entered.Header("Strict-Transport-Security").empty()); // its own certificate: nobody is locked out before they trusted it
			// A connection that is not encrypted, or whose certificate is another one's, is none.
			CHECK_EQ(Server::Request("127.0.0.2", Port, "GET", "/api/session").Status, 0);
			CHECK_EQ(Server::Request("127.0.0.2", Port, "GET", "/api/session", "", {}, "application/json", Other.Certificate).Status, 0);
			// By its names, and for its own pages.
			const std::string Own = "erp.example.com:" + std::to_string(Port);
			CHECK_EQ(Ask("GET", "/api/session", "", {{"Host", Own}}).Status, 401);
			CHECK_EQ(Ask("GET", "/api/session", "", {{"Host", "ERP.example.com"}, {"Origin", "https://erp.example.com"}}).Status, 401);
			CHECK_EQ(Ask("GET", "/api/session", "", {{"Host", "evil.example"}}).Status, 403);
			CHECK_EQ(Ask("GET", "/api/session", "", {{"Host", ""}}).Status, 403);
			for (const char* Origin : {"http://erp.example.com", "https://localhost:5173", "https://evil.example", "https://erp.example.com:1"})
			{
				CHECK_EQ(Ask("GET", "/api/session", "", {{"Host", "erp.example.com"}, {"Origin", Origin}}).Status, 403);
			}
			Server.Stop();
		});

		Run("remote: a large request is only read from somebody who is logged in", []
		{
			FLoginWorld const World;
			std::string ErrorText;
			Server::FServer Server;
			CHECK(Server.Start("127.0.0.1", 0, ErrorText));
			const auto Ask = [&](size_t Size, const Server::FHeaders& Headers)
			{ return Server::Request("127.0.0.1", Server.Port(), "POST", "/api/models/res.partner/search", BlankQuestion(Size), Headers).Status; };
			CHECK_EQ(Ask(size_t{64} * 1024, {}), 401);
			CHECK_EQ(Ask((64 * 1024) + 1, {}), 413);
			CHECK_EQ(Ask((64 * 1024) + 1, {{"Cookie", "session_id=made-up"}}), 413);
			CHECK_EQ(Ask((64 * 1024) + 1, LogIn("sal", SalPw)), 200);
			// An AI agent is known by its own key, at its own door.
			const std::string Key = "Bearer " + AskAs(LogIn("sal", SalPw), "POST", "/api/session/agents", {{"name", "a"}, {"password", SalPw}, {"apps", FJsonDoc::array({{{"app", "sale"}, {"look", true}}})}}).Body.at("key").get<std::string>();
			const auto Agent = [&](const Server::FHeaders& Headers)
			{ return Server::Request("127.0.0.1", Server.Port(), "POST", "/api/mcp", R"({"jsonrpc": "2.0", "id": 1, "method": "ping"})" + std::string(size_t{64} * 1024, ' '), Headers).Status; };
			CHECK_EQ(Agent({{"Authorization", Key}}), 200);
			CHECK_EQ(Agent(LogIn("sal", SalPw)), 413);
			CHECK_EQ(Ask((64 * 1024) + 1, {{"Authorization", Key}}), 413);
			CHECK_EQ(Server::Request("127.0.0.1", Server.Port(), "POST", "/api/session/login", "", {{"Transfer-Encoding", "chunked"}}).Status, 411); // it says no length
			// What says only a few words is no larger from anybody (840): over the wire it is refused before it has come.
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const auto FewWords = [&](const char* Path, size_t Size)
			{ return Server::Request("127.0.0.1", Server.Port(), "POST", Path, BlankQuestion(Size), Sal); };
			for (const char* const Path : {"/api/session/password", "/api/session", "/api/session/", "//api//session/password", "/api/%73ession/password", "/api/databases/enter", "/api//databases"})
			{ // however the address is spelled that such a request is answered at
				const Server::FReply Large = FewWords(Path, (64 * 1024) + 1);
				CHECK(Large.Status == 413 && Has(Large.Body, "no larger than 64 KB"));
				CHECK(FewWords(Path, size_t{64} * 1024).Status != 413);
			}
			// One that does not say how long it is, is asked to, also by who is logged in: nothing of it is read.
			for (const char* const Path : {"/api/session/password", "/api/databases/enter", "/api/models/res.partner/search"})
			{
				const Server::FHeaders Sent{{"Cookie", Sal.front().second}, {"Transfer-Encoding", "chunked"}};
				CHECK_EQ(Server::Request("127.0.0.1", Server.Port(), "POST", Path, "", Sent).Status, 411);
			}
			CHECK_EQ(Server::Request("127.0.0.1", Server.Port(), "POST", "/api/apps/look", "{}" + std::string(size_t{64} * 1024, ' '), Sal).Status, 404); // read, and then answered as whoever may not ask it is
			const Server::FReply Within = Server::Handle("POST", "/api/session/password", "{}" + std::string(size_t{64} * 1024, ' '), Sal);
			CHECK(Within.Status == 413 && Has(Within.Body, "no larger than 64 KB"));
			CHECK_EQ(Server::Handle("POST", "/api/session/password", "{}" + std::string((size_t{64} * 1024) - 2, ' '), Sal).Status, 422);
			// Nothing but a POST brings a body, of any size and from anybody.
			const auto Get = [&](const char* Length)
			{ return Server::Request("127.0.0.1", Server.Port(), "GET", "/api/session", "", {{"Content-Length", Length}}); };
			CHECK_EQ(Get("0").Status, 401);
			CHECK(Get("1").Status == 400 && Has(Get("1").Body, "only a POST request has a body"));
			CHECK_EQ(Server::Request("127.0.0.1", Server.Port(), "GET", "/api/session", "", {{"Transfer-Encoding", "chunked"}}).Status, 400);
			// A page served from elsewhere on this computer can read why it was refused.
			const Server::FReply Told = Server::Request("127.0.0.1", Server.Port(), "POST", "/api/session/login", "{}", {{"Origin", "http://localhost:5173"}}, "text/plain");
			CHECK(Told.Status == 415 && Told.Header("Access-Control-Allow-Origin") == "http://localhost:5173");
			CHECK(Server::Request("127.0.0.1", Server.Port(), "POST", "/api/session/login", "{}", {{"Origin", "https://evil.example"}}).Header("Access-Control-Allow-Origin").empty());
			Server.Stop();
		});

		Run("encrypted: a newer certificate is taken up while the server runs, and one that cannot be used is not", []
		{
			FLoginWorld const World;
			std::string ErrorText;
			const Core::FCertificate Old = Core::MakeCertificate({"127.0.0.1"});
			const Core::FCertificate New = Core::MakeCertificate({"127.0.0.1"});
			std::pair<std::string, std::string> Found{Old.Certificate, Old.Key};
			Server::FServer Server;
			CHECK(Server.Encrypt(Old.Certificate, Old.Key, ErrorText) && !Server.RenewCertificate()); // nowhere to look
			Server.RenewCertificateFrom([&]
			{ return Found; });
			CHECK(Server.Start("127.0.0.1", 0, ErrorText));
			const auto Trusting = [&](const FCertificate& One)
			{ return Server::Request("127.0.0.1", Server.Port(), "GET", "/api/session", "", {}, "application/json", One.Certificate).Status; };
			CHECK(!Server.RenewCertificate() && Trusting(Old) == 401 && Trusting(New) == 0);
			Found = {New.Certificate, Old.Key};
			CHECK_ERROR("not the one the certificate was made for", Server.RenewCertificate());
			CHECK_EQ(Trusting(Old), 401);
			Found.second = New.Key;
			CHECK(Server.RenewCertificate() && !Server.RenewCertificate());
			CHECK(Trusting(New) == 401 && Trusting(Old) == 0);
			Server.Stop();
		});

		Run("encrypted: with a certificate of an office's, browsers are told to come encrypted only", []
		{
			FLoginWorld const World;
			std::string ErrorText;
			const FCertificate Own = Core::MakeCertificate({"127.0.0.1"});
			const auto [Given, Office] = SignedByAnOffice(Own.Certificate);
			Server::FServer Server;
			CHECK(Server.Encrypt(Given, Own.Key, ErrorText) && Server.Start("127.0.0.1", 0, ErrorText));
			const Server::FReply Reply = Server::Request("127.0.0.1", Server.Port(), "GET", "/api/session", "", {}, "application/json", Office);
			CHECK(Reply.Status == 401 && Has(Reply.Header("Strict-Transport-Security"), "max-age="));
			Server.Stop();
		});

		Run("encrypted: a certificate is shown together with those it was signed by", []
		{
			const FCertificate Own = Core::MakeCertificate({"localhost"});
			const FCertificate Above = Core::MakeCertificate({"above.example"});
			const FCertificate Top = Core::MakeCertificate({"top.example"});
			Core::FServedCertificate Served;
			Served.Take({.Certificate = Own.Certificate + Above.Certificate + Top.Certificate, .Key = Own.Key});
			CHECK(Served.IsFor("localhost") && !Served.IsFor("above.example"));
			CHECK_EQ(CertificatesShown(Served), 3);
			Served.Take(Own);
			CHECK_EQ(CertificatesShown(Served), 1);
		});
	}

	void ServerRemoteTestsEach()
	{
		RemoteTests();
		UnusualRequestTests();
		ClientPagesTest();
		NoFileBesideThePagesTest();
		EncryptedTests();
	}
} // namespace

extern const FArea ServerRemoteTests;
constinit const FArea ServerRemoteTests("remote", {&AppTremote, &AppTstep, &AppTfee}, ServerRemoteTestsEach);
