// The notes on a record are for the company's own people, whatever else of the record somebody may see: whoever does not hold
// base.group_user is not told of them in any way, writes none, and gets none by email.
#include "worlds/LetterWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"
#include "worlds/SentFiles.h"

#include <cstdint>

using namespace Strata;

namespace
{
	// The sales world, and somebody from outside in it: may read orders and write comments on them, and is no Internal User.
	struct FNotesWorld : FOutWorld
	{
		Server::FHeaders AsGuest;
		int64_t Note = 0, Comment = 0;

		explicit FNotesWorld(const FStrings& Apps = {"sale"}) noexcept(false)
			: FOutWorld(Apps)
		{
			AsSystem([&](FEnv& Env)
			{
				const st_id Role = Base::Create(Env["res.groups"], Env.Vals({{"name", "Guests"}})).Id();
				for (const char* Model : {"sale.model_sale_order", "base.model_res_users", "base.model_res_partner", "mail.model_mail_notification"})
				{
					Base::Create(Env["ir.model.access"], Env.Vals({{"name", Model}, {"model_id", FValue::Ref(Env.Ref(Model).Id())}, {"group_id", FValue::Ref(Role)}, {"perm_read", true}, {"perm_write", true}}));
				}
				Base::Write(Env["res.users"].Browse({Nia}), Env.Vals({{"group_ids", FValue::Ids({Role})}}));
				Env.Commit();
			});
			AsGuest = LogIn("nia", NiaPw);
			Comment = Say(AsSal, Own, "We ship today").Body["result"].get<int64_t>();
			Note = Say(AsSal, Own, "The margin is thin", {}, "note").Body["result"].get<int64_t>();
		}
		FNotesWorld(const FNotesWorld&) = delete;
		FNotesWorld& operator=(const FNotesWorld&) = delete;
		FNotesWorld(FNotesWorld&&) = delete;
		FNotesWorld& operator=(FNotesWorld&&) = delete;
		~FNotesWorld() = default;
		// Makes the guest one of the company's people, or takes that away again.
		void Hire(bool bInside)
		{
			AsSystem([&](FEnv& Env)
			{
				const st_id Internal = Env.Ref("base.group_user").Id();
				Base::Write(Env["res.users"].Browse({Nia}), Env.Vals({{"group_ids", FValue::Ids(&Internal, 1, bInside ? ST_IDS_ADD : ST_IDS_REMOVE)}}));
				Env.Commit();
			});
			AsGuest = LogIn("nia", NiaPw);
		}
		[[nodiscard]] static FJsonDoc OfOrder(st_id Order)
		{
			return FJsonDoc::array({FJsonDoc::array({"res_id", "=", Order})});
		}
	};

	void SeeingTests()
	{
		Run("notes: a colleague reads them, somebody from outside finds, counts, groups and reads the messages without them", []
		{
			const FNotesWorld World;
			CHECK_EQ(FNotesWorld::Messages(World.AsSal, World.Own).size(), 2U);
			const FJsonDoc Theirs = FNotesWorld::Messages(World.AsGuest, World.Own);
			CHECK_EQ(Theirs.size(), 1U);
			CHECK_EQ(Theirs[0]["body"], "We ship today");
			const FJsonDoc Domain = FNotesWorld::OfOrder(World.Own);
			CHECK_EQ(On(World.AsGuest, "sale.order.message", "count", {{"domain", Domain}}).Body["count"], 1);
			CHECK_EQ(On(World.AsSal, "sale.order.message", "count", {{"domain", Domain}}).Body["count"], 2);
			CHECK(!Has(On(World.AsGuest, "sale.order.message", "read_group", {{"domain", Domain}, {"groupby", {"kind"}}, {"aggregates", {"__count"}}}).Body.dump(), "note"));
			CHECK(Has(On(World.AsSal, "sale.order.message", "read_group", {{"domain", Domain}, {"groupby", {"kind"}}, {"aggregates", {"__count"}}}).Body.dump(), "note"));
			CHECK_EQ(On(World.AsGuest, "sale.order", "search", {{"domain", {{"message_ids.body", "ilike", "margin"}}}, {"fields", {"name"}}}).Body["records"].size(), 0U); // nor by the order it is on
			CHECK_EQ(On(World.AsSal, "sale.order", "search", {{"domain", {{"message_ids.body", "ilike", "margin"}}}, {"fields", {"name"}}}).Body["records"].size(), 1U);
			CHECK_EQ(On(World.AsGuest, "sale.order", "read", {{"ids", {World.Own}}, {"fields", {"message_ids"}}}).Body["records"][0]["message_ids"].size(), 1U);
		});

		Run("notes: asked for by its number, one is answered to somebody from outside as one that is not there", []
		{
			const FNotesWorld World;
			const FRemote Kept = On(World.AsGuest, "sale.order.message", "read", {{"ids", {World.Note}}, {"fields", {"body"}}});
			const FRemote Gone = On(World.AsGuest, "sale.order.message", "read", {{"ids", {987654}}, {"fields", {"body"}}});
			CHECK_EQ(SaidOf(Kept, World.Note), SaidOf(Gone, 987654));
			CHECK_EQ(On(World.AsSal, "sale.order.message", "read", {{"ids", {World.Note}}, {"fields", {"body"}}}).Body["records"][0]["body"], "The margin is thin");
		});

		Run("notes: the server says who has them: the screen draws no place for them to anybody else", []
		{
			FNotesWorld World;
			CHECK_EQ(FNotesWorld::Receivers(World.AsSal, World.Own)["notes"], true);
			CHECK_EQ(FNotesWorld::Receivers(World.AsGuest, World.Own)["notes"], false);
			World.Hire(true);
			CHECK_EQ(FNotesWorld::Receivers(World.AsGuest, World.Own)["notes"], true);
			CHECK_EQ(FNotesWorld::Messages(World.AsGuest, World.Own).size(), 2U); // one written before is there, too
		});

		Run("notes: an app built for interface 18 that adds to messages and notes runs, and hides no less of them", []
		{
			std::string Why;
			CHECK(Host::LoadApp(STRATA_FIXTURES_DIR "/adds-to-notes-18" STRATA_LIB_EXT, Why));
			CHECK_EQ(Why, std::string());
			const FNotesWorld World({"sale", "adds_to_notes"});
			const FJsonDoc Ask{{"domain", FNotesWorld::OfOrder(World.Own)}, {"fields", {"body", "fixture_mark"}}};
			CHECK_EQ(On(World.AsSal, "sale.order.message", "search", Ask).Body["records"].size(), 2U);
			const FJsonDoc Theirs = On(World.AsGuest, "sale.order.message", "search", Ask).Body["records"];
			CHECK_EQ(Theirs.size(), 1U);
			CHECK_EQ(Theirs[0]["fixture_mark"], "marked");
			CHECK_EQ(On(World.AsGuest, "sale.order.message", "count", {{"domain", {{"fixture_mark", "=", "marked"}}}}).Body["count"], 1); // nor by what the app added
			const FRemote Kept = On(World.AsGuest, "sale.order.message", "read", {{"ids", {World.Note}}, {"fields", {"fixture_mark"}}});
			CHECK_EQ(SaidOf(Kept, World.Note), SaidOf(On(World.AsGuest, "sale.order.message", "read", {{"ids", {987654}}, {"fields", {"fixture_mark"}}}), 987654));
			CHECK_EQ(FNotesWorld::Receivers(World.AsGuest, World.Own)["notes"], false);
		});

		Run("notes: the file of one is as hidden as the note", []
		{
			const FKeptFiles Files;
			const FNotesWorld World;
			const st_id Paper = Add(World.AsSal, "9.50", "costs.txt");
			CHECK_EQ(FNotesWorld::Send(World.AsSal, World.Own, {{"body", "our costs"}, {"kind", "note"}, {"files", {Paper}}})["emails"], 0);
			CHECK_EQ(Get(World.AsAdmin, Paper).Status, 200);
			CHECK_EQ(Get(World.AsGuest, Paper).Status, 404);
		});
	}

	void WritingTests()
	{
		Run("notes: somebody from outside writes none, and changes or takes back none, not even one of their own from before", []
		{
			FNotesWorld World;
			CHECK_EQ(FNotesWorld::Say(World.AsGuest, World.Own, "thank you").Status, 200);
			const FRemote Refused = FNotesWorld::Say(World.AsGuest, World.Own, "psst", {}, "note");
			CHECK_EQ(Refused.Status, 403);
			CHECK(Has(Refused.Body.dump(), "Notes are written by people of the company alone."));
			CHECK_EQ(FNotesWorld::Call(World.AsGuest, "sale.order", {World.Own}, "message_send", {FJsonDoc{{"body", "psst"}, {"kind", "note"}}.dump()}).Status, 403);
			World.Hire(true);
			const int64_t Theirs = FNotesWorld::Say(World.AsGuest, World.Own, "while I worked here", {}, "note").Body["result"].get<int64_t>();
			CHECK_EQ(FNotesWorld::Call(World.AsGuest, "sale.order", {World.Own}, "message_update", {Theirs, "while I work here", FJsonDoc::array()}).Status, 200);
			World.Hire(false);
			const auto RequireRefused = [&](const char* Method, const FJsonDoc& Args)
			{ CHECK(Has(FNotesWorld::Call(World.AsGuest, "sale.order", {World.Own}, Method, Args).Body.dump(), "Only a comment or a note you wrote yourself can be changed.")); };
			RequireRefused("message_update", {Theirs, "changed", FJsonDoc::array()});
			RequireRefused("message_delete", {Theirs});
			CHECK_EQ(FNotesWorld::Messages(World.AsSal, World.Own)[0]["body"], "while I work here");
		});

		Run("notes: one that names somebody from outside tells them nothing, and names left in an inbox go with the job", []
		{
			FNotesWorld World;
			CHECK_EQ(FNotesWorld::Say(World.AsSal, World.Own, "@nia is late", {World.Nia}, "note").Status, 200);
			CHECK(FNotesWorld::Inbox(World.AsGuest, false).empty());
			CHECK_EQ(FNotesWorld::Say(World.AsSal, World.Own, "@nia hello", {World.Nia}).Status, 200);
			CHECK_EQ(FNotesWorld::Inbox(World.AsGuest, false).size(), 1U);
			World.Hire(true);
			const int64_t Told = FNotesWorld::Say(World.AsSal, World.Own, "@nia see this", {World.Nia}, "note").Body["result"].get<int64_t>();
			CHECK_EQ(FNotesWorld::Inbox(World.AsGuest, false).size(), 2U);
			World.Hire(false);
			CHECK_EQ(FNotesWorld::Inbox(World.AsGuest, false).size(), 1U);
			CHECK_EQ(FNotesWorld::Call(World.AsSal, "sale.order", {World.Own}, "message_update", {Told, "@nia see that", {World.Nia}}).Status, 200);
			CHECK(!Has(FNotesWorld::Inbox(World.AsGuest, false).dump(), "see that"));
		});

		Run("notes: none goes out by email, by a receiver of its own or in the text of a letter", []
		{
			const FNotesWorld World;
			CHECK(Has(Wrong(FNotesWorld::Send(World.AsSal, World.Own, {{"body", "x"}, {"kind", "note"}, {"addresses", {"eve@else.example"}}})), "A note is for colleagues only"));
			FNotesWorld::Deliver();
			CHECK_EQ(World.Office.Taken().size(), 0U);
			AsSystem([&](FEnv& Env)
			{
				const auto Make = [&](const char* Text)
				{ return Base::Create(Env["mail.template"], Env.Vals({{"name", "t"}, {"model", "sale.order"}, {"body", Text}})).Id(); };
				for (const char* Text : {"{{message_ids}}", "{{message_ids.body}}", "{{user_id.partner_id.message_ids.body}}"})
				{
					CHECK_ERROR("names a field there is not", Make(Text));
				}
				const st_id Old = Make("Hello");
				Env.Commit();
				PutRaw("mail_template", Old, "body", FValue(std::string_view("{{message_ids.body}}, {{name}}"))); // one kept before they were refused
				const FRemote Filled = FNotesWorld::Call(World.AsSal, "sale.order", {World.Own}, "message_text", {Old, FJsonDoc::array()});
				CHECK(Has(Filled.Body.dump(), "O-own") && !Has(Filled.Body.dump(), "margin") && !Has(Filled.Body.dump(), "ship"));
			});
		});
	}

	void AppsNotesTestsEach()
	{
		SeeingTests();
		WritingTests();
	}
} // namespace

extern const FArea AppsNotesTests;
constinit const FArea AppsNotesTests("notes", {}, AppsNotesTestsEach);
