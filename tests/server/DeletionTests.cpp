// Deleting very many records: they are gone for everybody at once, and a job removes them in steps, each saved, that can
// be stopped, carried on after a restart, and refused halfway.
#include "basics/KeptToTheEnd.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "records/Environment.h"
#include "storage/Store.h"
#include "worlds/LoginWorld.h"
#include "worlds/OfTest.h"

#include "access/AgentLimits.h"
#include "jobs/Jobs.h"
#include "live/ChangeLog.h"
#include <base/models/ir_job.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	constinit TOfTest<std::function<void(const FEnv&)>> GInStep; // what a test does in the middle of a lot, when a line goes
	int GUnlinks = 0;                                            // how often the items' own version of unlink ran
} // namespace

// What is deleted by the thousand here: items in a box, each of a company.
struct FGoItem : TModel<FGoItem>
{
	STRATA_MODEL_CLASS(FGoItem)
	static constexpr auto _name = "tgo.item";
	static constexpr auto _description = "Item";
	FChar Name = Char("name").Required();
	FInteger Amount = Integer("amount");
	FMany2one CompanyId = Many2one("company_id", "res.company");
	FMany2one BoxId = Many2one("box_id", "tgo.box").OnDelete(Cascade); // its parts: the box keeps its total stored
	FRecordRule Ours = Rule("tgo_item_ours", FLocText("TGo", "Ours", "Items of the companies worked in"), FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = UserCompanies}}).Global();

	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(FSuper Super)
	{
		for (const FRecordset&& Item : Sudo())
		{ // whoever asks: whether they may delete it at all is the framework's to say
			if (Item.Get("name").AsStr() == "kept")
			{
				throw FError("this item is kept");
			}
		}
		++GUnlinks;
		const bool bDone = Super();
		Base::Unlink(Base::Search(Env().Sudo()["tgo.note"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "goes too"}})); // as mail clears inboxes
		return bDone;
	}
};

struct FGoBox : TModel<FGoBox>
{
	STRATA_MODEL_CLASS(FGoBox)
	static constexpr auto _name = "tgo.box";
	static constexpr auto _description = "Box";
	FChar Name = Char("name").Required();
	FOne2many ItemIds = One2many("item_ids", "tgo.item", "box_id");
	FMany2many PickedIds = Many2many("picked_ids", "tgo.item");
	FInteger Total = Integer("total").Compute("_compute_total").Depends({"item_ids.amount"}).Store();
	FChar Kept = Char("kept").Groups("base.group_system"); // what a remark may be about that only Settings sees
	STRATA_METHOD("_compute_total", ComputeTotal)
	void ComputeTotal_Implementation()
	{
		for (const FRecordset& Box : *this)
		{
			int64_t Sum = 0;
			for (const FRecordset&& Item : Box.Related("item_ids"))
			{
				Sum += Item.Get("amount").AsInt();
			}
			Box.Set("total", Sum);
		}
	}
};

// A note about an item outlives it: its link is emptied.
struct FGoNote : TModel<FGoNote>
{
	STRATA_MODEL_CLASS(FGoNote)
	static constexpr auto _name = "tgo.note";
	static constexpr auto _description = "Note";
	FChar Name = Char("name").Required();
	FMany2one ItemId = Many2one("item_id", "tgo.item");
};

// A line goes with its item, and a part with its line.
struct FGoLine : TModel<FGoLine>
{
	STRATA_MODEL_CLASS(FGoLine)
	static constexpr auto _name = "tgo.line";
	static constexpr auto _description = "Line";
	FMany2one ItemId = Many2one("item_id", "tgo.item").Required().OnDelete(Cascade);
	FBoolean Secret = Boolean("secret");
	FRecordRule Open = Rule("tgo_line_open", FLocText("TGo", "OpenLines", "Not the secret lines"), FDomain{{.Field = "secret", .OperatorCode = ST_EQ, .Value = false}}).Global();

	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(FSuper Super)
	{
		if (*GInStep)
		{
			(*GInStep)(Env());
		}
		return Super();
	}
};

struct FGoPart : TModel<FGoPart>
{
	STRATA_MODEL_CLASS(FGoPart)
	static constexpr auto _name = "tgo.part";
	static constexpr auto _description = "Part";
	FMany2one LineId = Many2one("line_id", "tgo.line").Required().OnDelete(Cascade);
};

// As long as there is one, its item, or its line, is not deleted.
struct FGoKeeper : TModel<FGoKeeper>
{
	STRATA_MODEL_CLASS(FGoKeeper)
	static constexpr auto _name = "tgo.keeper";
	static constexpr auto _description = "Keeper";
	FMany2one ItemId = Many2one("item_id", "tgo.item").OnDelete(Restrict);
	FMany2one LineId = Many2one("line_id", "tgo.line").OnDelete(Restrict);
	FMany2one Quietly = Many2one("quietly_id", "tgo.item").OnDelete(Restrict).Groups("base.group_system");
	FBoolean Secret = Boolean("secret");
	FRecordRule Open = Rule("tgo_keeper_open", FLocText("TGo", "Open", "Not the secret ones"), FDomain{{.Field = "secret", .OperatorCode = ST_EQ, .Value = false}}).Global();
};

// Seen only while its item has an amount: a rule that looks through a link.
struct FGoTag : TModel<FGoTag>
{
	STRATA_MODEL_CLASS(FGoTag)
	static constexpr auto _name = "tgo.tag";
	static constexpr auto _description = "Tag";
	FMany2one ItemId = Many2one("item_id", "tgo.item");
	FRecordRule OfItems = Rule("tgo_tag_of_items", FLocText("TGo", "OfItems", "Tags of items with an amount"), FDomain{{.Field = "item_id.amount", .OperatorCode = ST_GT, .Value = 0}}).Global();
};

// A remark on a box, which whoever may read the box may read: its access is the box's, and nothing hides a box. It may be
// about one of the box's fields, and is hidden with it. It says that it is there, without reading anything of its own.
static constexpr TMethod<void()> SayHere{"_tgo_say_here"};

// Its own version of unlink deletes nothing: it puts the shelf away.
struct FGoShelf : TModel<FGoShelf>
{
	STRATA_MODEL_CLASS(FGoShelf)
	static constexpr auto _name = "tgo.shelf";
	static constexpr auto _description = "Shelf";
	FBoolean Away = Boolean("away");

	STRATA_METHOD("unlink", OnUnlink)
	bool OnUnlink_Implementation(FSuper /*unused*/)
	{
		for (const FRecordset& Shelf : *this)
		{
			Shelf.Set("away", true);
		}
		return true;
	}
};

STRATA_STATIC_APP(AppTgo, "tgo", "1.0", "")
{
	App.Register<FGoItem, FGoBox, FGoNote, FGoLine, FGoPart, FGoKeeper, FGoTag, FGoShelf>();
	App.Model("tgo.remark").Attr("access_through", "box_id").AboutField("about").Field("about", Char()).Field("box_id", Many2one("tgo.box").Required().OnDelete(Cascade)).Field("here", Char().Compute(SayHere)).Method(SayHere, [](TCall<void()>& Self)
	{
		for (const FRecordset&& Remark : Self)
		{
			Remark.Set("here", "here");
		}
	});
	static Core::TKeptToTheEnd<std::string> const Rows([]
	{
		std::string Out = "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\n";
		for (const std::string Model : {"item", "box", "note", "line", "part", "keeper", "tag", "shelf"})
		{
			Out.append("go_").append(Model).append("_user,").append(Model).append(",model_tgo_").append(Model).append(",base.group_user,1,1,1,0\n");
			Out.append("go_").append(Model).append("_allowed,").append(Model).append(",model_tgo_").append(Model).append(",base.group_allow_import,1,1,1,1\n"); // who may delete, here
		}
		return Out;
	}()); // the bytes must outlive the app
	App.Data("security/ir.model.access.csv", *Rows);
}

namespace
{
	// Runs `Body` as this user, in an environment of its own.
	void As(st_id Uid, const std::function<void(FEnv&)>& Body)
	{
		const Host::FEnvPtr Handle = Host::NewEnvAs(Uid);
		FEnv Env(Handle.get());
		Body(Env);
	}

	// So many go at once from here on: fewer than the setting's screen takes, so that a few records are many.
	void SetAtOnce(const FEnv& Env, int Count)
	{
		Env.SetSetting("delete_at_once", 100);
		Base::Write(Base::Search(Env["ir.setting"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "delete_at_once"}}), Env.Vals({{"value", std::to_string(Count)}}));
	}

	// Ann may delete items of her company, Ben may delete none, and Cas may delete those of the other company only. Three are
	// deleted in one go.
	struct FGoWorld
	{
		const std::string Where;
		st_id Admin = 0, Ann = 0, Ben = 0, Cas = 0, Home = 0, Away = 0;

		explicit FGoWorld(std::string InWhere = Storage("going")) noexcept(false)
			: Where(std::move(InWhere))
		{
			*GInStep = nullptr;
			GUnlinks = 0;
			CHECK(Start(Where) && Install({"tgo"}));
			AsSystem([&](FEnv& Env)
			{
				Admin = Env.Ref("base.user_admin").Id();
				Home = Env.Ref("base.main_company").Id();
				Away = Base::Create(Env["res.company"], Env.Vals({{"name", "Away"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				const st_id Allowed = Env.Ref("base.group_allow_import").Id();
				const auto User = [&](const char* Login, st_id Company, std::vector<st_id> Roles)
				{
					Roles.push_back(Env.Ref("base.group_user").Id());
					return Base::Create(Env["res.users"], Env.Vals({{"name", Login}, {"login", Login}, {"group_ids", FValue::Ids(Roles)}, {"company_id", FValue::Ref(Company)}, {"company_ids", FValue::Ids({Company})}})).Id();
				};
				Ann = User("ann", Home, {Allowed});
				Ben = User("ben", Home, {});
				Cas = User("cas", Away, {Allowed});
				Base::Write(Base::Search(Env["ir.cron"], FDomain()), Env.Vals({{"active", false}})); // only what the tests plan runs
				SetAtOnce(Env, 3);
				Env.Commit();
			});
		}
		~FGoWorld()
		{
			TakeDown("letting the jobs go on", []
			{
				*GInStep = nullptr;
				Core::Jobs::Interrupt(false);
			});
		}
		FGoWorld(const FGoWorld&) = delete;
		FGoWorld& operator=(const FGoWorld&) = delete;
		FGoWorld(FGoWorld&&) = delete;
		FGoWorld& operator=(FGoWorld&&) = delete;

		// So many items of the home company, "item 0" and on, each with a line that has a part.
		std::vector<st_id> Items(int Count) const
		{
			std::vector<st_id> Ids;
			AsSystem([&](FEnv& Env)
			{
				for (int Index = 0; Index < Count; ++Index)
				{
					Ids.push_back(Base::Create(Env["tgo.item"], Env.Vals({{"name", "item " + std::to_string(Index)}, {"amount", 10}, {"company_id", FValue::Ref(Home)}})).Id());
					const FRecordset Line = Base::Create(Env["tgo.line"], Env.Vals({{"item_id", FValue::Ref(Ids.back())}}));
					Base::Create(Env["tgo.part"], Env.Vals({{"line_id", FValue::Ref(Line.Id())}}));
				}
				Env.Commit();
			});
			return Ids;
		}
	};

	st_id Made(const char* Model, const std::function<FVals(FEnv&)>& Values)
	{
		st_id Id = 0;
		AsSystem([&](FEnv& Env)
		{
			Id = Base::Create(Env[Model], Values(Env)).Id();
			Env.Commit();
		});
		return Id;
	}
	// Ann deletes these items; gives the job that goes on with it, 0 for none.
	st_id Delete(const FGoWorld& World, const std::vector<st_id>& Ids, bool bSudo = false)
	{
		st_id Job = 0;
		As(World.Ann, [&](FEnv& Env)
		{
			const FRecordset Items = Env["tgo.item"].Browse(Ids);
			CHECK(Base::Unlink(bSudo ? Items.Sudo() : Items));
			Job = Core::Owner(Env.Raw())->DeletionJob;
			Env.Commit();
		});
		return Job;
	}
	// How many rows a table still holds, marked or not.
	int64_t Stored(const char* Table)
	{
		int64_t Count = 0;
		AsSystem([&](FEnv& Env)
		{ Count = Core::Owner(Env.Raw())->Store().Count(Table, {}); });
		return Count;
	}
	// What the system, which no rule narrows, finds of a model.
	int64_t Found(const char* Model, const FDomain& Domain = FDomain())
	{
		int64_t Count = 0;
		AsSystem([&](FEnv& Env)
		{ Count = Base::SearchCount(Env[Model], Domain); });
		return Count;
	}
	std::pair<int, std::string> RunDue()
	{
		std::string Problems;
		const int Ran = Host::RunDueJobs(Problems);
		return {Ran, Problems};
	}
	// Runs the next job whose turn it is, once: what gives it up leaves it waiting, for its turn to come at once.
	void RunOne()
	{
		std::string Problems;
		if (const std::optional<Core::Jobs::FTaken> Job = Core::Jobs::TakeNext())
		{
			Core::Jobs::RunTaken(*Job, Problems);
		}
	}
	// A job as the system sees it, as "<state> <done>/<total> <problem>".
	std::string Seen(st_id Id)
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Job = Env["ir.job"].Browse({Id});
			Out = std::string(Job.Get("state").AsStr()) + " " + std::to_string(Job.Get("done_count").AsInt()) + "/" + std::to_string(Job.Get("total_count").AsInt()) + (Job.Get("problem").IsNull() ? "" : " " + std::string(Job.Get("problem").AsStr()));
		});
		return Out;
	}
	void MakeDue(st_id Id)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Env["ir.job"].Browse({Id}), Env.Vals({{"nextcall", Now().AddSeconds(-5)}}));
			Env.Commit();
		});
	}
	// Nothing is left of a deletion that is over: no row of its own, no mark.
	bool NothingLeft()
	{
		return Stored("ir_deletion") == 0 && Stored("ir_deletion_record") == 0;
	}

	void EdgeTests()
	{
		Run("big deletes: as many as go at once are deleted there and then, and one more goes on in the background", []
		{
			const FGoWorld World;
			const std::vector<st_id> Ids = World.Items(8);
			CHECK_EQ(Delete(World, {}), st_id{0});
			CHECK_EQ(Delete(World, {Ids.at(0), Ids.at(1), Ids.at(2)}), st_id{0}); // exactly as many
			CHECK_EQ(Stored("tgo_item"), 5);
			CHECK_EQ(Found("ir.job"), 0);

			const st_id Job = Delete(World, {Ids.at(3), Ids.at(4), Ids.at(5), Ids.at(6)});
			CHECK(Job != 0);
			CHECK_EQ(Found("tgo.item"), 1); // gone at once
			CHECK_EQ(Stored("tgo_item"), 5);
			CHECK_EQ(Seen(Job), std::string("waiting 0/0"));
			CHECK_EQ(GUnlinks, 3); // the empty one too; of the four it was asked whether it lets them go, before they were marked
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(std::string(Env["ir.job"].Browse({Job}).Get("name").AsStr()), std::string("Deleting 4 records: Item"));
				CHECK_EQ(Env["ir.job"].Browse({Job}).Related("user_id").Id(), World.Ann);
				const FRecordset Deletion = Base::Search(Env["ir.deletion"], FDomain());
				CHECK(Deletion.Num() == 1 && Deletion.Get("res_model").AsStr() == "tgo.item" && Deletion.Get("total_count").AsInt() == 4 && Deletion.Related("job_id").Id() == Job);
			});
			CHECK(RunDue() == std::pair(1, std::string()));
			CHECK_EQ(Seen(Job), std::string("done 4/4"));
			CHECK_EQ(Stored("tgo_item"), 1);
			CHECK_EQ(Stored("tgo_line"), 1); // what goes with them went
			CHECK_EQ(Stored("tgo_part"), 1);
			CHECK_EQ(GUnlinks, 5); // and once in each of the two steps, which saves what it does with the items it is about
			CHECK(NothingLeft());
			CHECK_EQ(Delete(World, {Ids.at(7)}), st_id{0});
			CHECK_EQ(Stored("tgo_item"), 0);
		});
		Run("big deletes: the server's own work, code that decides who may do what, and an unlink inside another are done at once", []
		{
			const FGoWorld World;
			World.Items(5);
			AsSystem([&](FEnv& Env)
			{
				CHECK(Base::Unlink(Base::Search(Env["tgo.item"], FDomain())));
				CHECK_EQ(Core::Owner(Env.Raw())->DeletionJob, st_id{0});
				CHECK_EQ(Core::Owner(Env.Raw())->Store().Count("tgo_item", {}), 0);
				Env.Commit();
			});
			const std::vector<st_id> Asked = World.Items(4);
			As(World.Ann, [&](FEnv& Env) { // her agent leaves nothing to run on after it, whether it is stopped or not
				const auto Limits = std::make_shared<Core::FAgentLimits>();
				Limits->Apps["tgo"] = ST_PERM_ALL;
				Core::Owner(Env.Raw())->Who.Agent = Limits;
				CHECK(Base::Unlink(Env["tgo.item"].Browse(Asked)));
				CHECK_EQ(Core::Owner(Env.Raw())->DeletionJob, st_id{0});
				CHECK_EQ(Core::Owner(Env.Raw())->Store().Count("tgo_item", {}), 0);
				Core::Owner(Env.Raw())->Who.Agent = nullptr; // an agent saves nothing half done itself
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				for (int Index = 0; Index < 5; ++Index)
				{
					Base::Create(Env["res.groups"], Env.Vals({{"name", "Role " + std::to_string(Index)}}));
				}
				Env.Commit();
			});
			As(World.Admin, [&](FEnv& Env)
			{
				CHECK(Base::Unlink(Base::Search(Env["res.groups"], FDomain{{"name", ST_EQ_LIKE, "Role _"}})));
				CHECK_EQ(Core::Owner(Env.Raw())->DeletionJob, st_id{0});
				Env.Commit();
			});
			CHECK_EQ(Found("res.groups", FDomain{{"name", ST_EQ_LIKE, "Role _"}}), 0);
			// five lines that go with three items: the lines are more than go at once, but they go inside the delete of the items
			const std::vector<st_id> Ids = World.Items(3);
			Made("tgo.line", [&](FEnv& Env)
			{ return Env.Vals({{"item_id", FValue::Ref(Ids.at(0))}}); });
			Made("tgo.line", [&](FEnv& Env)
			{ return Env.Vals({{"item_id", FValue::Ref(Ids.at(0))}}); });
			CHECK_EQ(Delete(World, Ids), st_id{0});
			CHECK_EQ(Stored("tgo_line"), 0);
			CHECK_EQ(Found("ir.job"), 0);
		});
		Run("big deletes: what an app's own unlink deletes afterwards, few or many, does not hide the job of the records asked for", []
		{
			const FGoWorld World;
			for (const int Others : {0, 1, 4})
			{
				const std::vector<st_id> Ids = World.Items(4);
				for (int Index = 0; Index < Others; ++Index)
				{
					Made("tgo.note", [](FEnv& Env)
					{ return Env.Vals({{"name", "goes too"}}); });
				}
				CHECK_EQ(Found("ir.job", FDomain{{"id", ST_EQ, Delete(World, Ids)}, {"name", ST_EQ, "Deleting 4 records: Item"}}), 1);
				CHECK_EQ(Found("tgo.note"), Others); // that goes when the items do
				RunDue();
				CHECK(Stored("tgo_item") == 0 && Stored("tgo_note") == 0 && NothingLeft());
			}
		});
		Run("big deletes: an app whose unlink does something else than deleting has done it, and nothing is marked", []
		{
			const FGoWorld World;
			As(World.Ann, [&](FEnv& Env)
			{
				const FRecordset Shelves = Env["tgo.shelf"].CreateMany(std::vector<FVals>(4, Env.Vals({{"away", false}})));
				CHECK(Base::Unlink(Shelves));
				CHECK_EQ(Core::Owner(Env.Raw())->DeletionJob, st_id{0});
				Env.Commit();
			});
			CHECK_EQ(Found("tgo.shelf", FDomain{{"away", ST_EQ, true}}), 4);
			CHECK(Found("ir.job") == 0 && NothingLeft());
		});
		Run("big deletes: one under sudo runs under sudo, and a small one after it needs no job", []
		{
			const FGoWorld World;
			const std::vector<st_id> Ids = World.Items(5);
			As(World.Ben, [&](FEnv& Env) { // who may not delete items themselves, but whose button does so for them
				const FRecordset Items = Env["tgo.item"].Sudo();
				CHECK(Base::Unlink(Items.Browse({Ids.at(0), Ids.at(1), Ids.at(2), Ids.at(3)})));
				CHECK(Core::Owner(Env.Raw())->DeletionJob != 0);
				CHECK(Base::Unlink(Items.Browse({Ids.at(4)})));
				Env.Commit();
			});
			CHECK(RunDue() == std::pair(1, std::string()));
			CHECK_EQ(Stored("tgo_item"), 0);
		});
	}

	void HidingTests()
	{
		Run("big deletes: from the moment they are marked nobody finds, counts, reads or changes them, the system neither", []
		{
			const FGoWorld World;
			const std::vector<st_id> Ids = World.Items(5);
			const st_id Stays = Ids.at(4);
			const st_id Job = Delete(World, {Ids.at(0), Ids.at(1), Ids.at(2), Ids.at(3)});
			for (const st_id Who : {World.Ann, World.Ben, st_id{0}})
			{
				const auto Look = [&](FEnv& Env)
				{
					const FRecordset Items = Env["tgo.item"];
					CHECK_EQ(Base::Search(Items, FDomain()).Ids(), std::vector<st_id>{Stays});
					CHECK_EQ(Base::SearchCount(Items, FDomain{{"id", ST_IN, FValue::Ids(Ids)}}), 1);
					CHECK_EQ(Base::Search(Items, FDomain{{"id", ST_EQ, Ids.at(0)}}).Num(), uint32_t{0});
					const auto Totals = Items.ReadGroup(FDomain(), {}, {"__count", "amount:sum"});
					CHECK(Totals.at(0).at(0).AsInt() == 1 && Totals.at(0).at(1).AsInt() == 10);
					CHECK(Items.Browse({Ids.at(0)}).Exists().IsEmpty());
					CHECK_EQ(Items.Browse(Ids).Exists().Ids(), std::vector<st_id>{Stays});
					CHECK_ERROR("does not exist", Items.Browse({Ids.at(1)}).Get("name"));
					int Walked = 0;
					Cast<FGoItem>(Items).ForEachBatch(FDomain(), 2, [&](FGoItem& Batch)
					{ Walked += NumberAs<int>(Batch.Num()); });
					CHECK_EQ(Walked, 1);
				};
				Who ? As(Who, Look) : AsSystem(Look);
			}
			As(World.Ann, [&](FEnv& Env)
			{
				for (const FRecordset&& Item : Env["tgo.item"].Browse({Ids.at(2), Stays}))
				{ // read together, and each for what it is
					if (Item.Id() == Stays)
					{
						CHECK_EQ(std::string(Item.Get("name").AsStr()), std::string("item 4"));
					}
					else
					{
						CHECK_ERROR("does not exist", Item.Get("name"));
					}
				}
			});
			As(World.Ann, [&](FEnv& Env)
			{
				CHECK_ERROR("does not exist", Base::Write(Env["tgo.item"].Browse({Ids.at(0)}), Env.Vals({{"name", "back"}})));
				Env.Rollback();
				CHECK_ERROR("does not exist", Base::Unlink(Env["tgo.item"].Browse({Ids.at(0), Stays})));
				Env.Rollback();
			});
			CHECK_EQ(Seen(Job), std::string("waiting 0/0"));
			CHECK_EQ(Stored("tgo_item"), 5);
			CHECK(RunDue() == std::pair(1, std::string()));
			CHECK_EQ(Stored("tgo_item"), 1);
		});
		Run("big deletes: records that belong to another are out of reach from the moment they are marked, though nothing hides that one (417)", []
		{
			const FGoWorld World;
			std::vector<st_id> Remarks;
			AsSystem([&](FEnv& Env)
			{
				const st_id Box = Base::Create(Env["tgo.box"], Env.Vals({{"name", "box"}})).Id();
				for (const char* About : {"name", "name", "name", "name", "name", "kept"})
				{
					Remarks.push_back(Base::Create(Env["tgo.remark"], Env.Vals({{"box_id", FValue::Ref(Box)}, {"about", About}})).Id());
				}
				Env.Commit();
			});
			As(World.Ben, [&](FEnv& Env) { // before anything is deleted, only what the remark is about hides it
				CHECK_EQ(Base::Search(Env["tgo.remark"], FDomain()).Num(), 5U);
				CHECK_ERROR("does not exist", Env["tgo.remark"].Browse({Remarks.at(5)}).Get("here"));
			});
			As(World.Ann, [&](FEnv& Env)
			{
				CHECK(Base::Unlink(Env["tgo.remark"].Browse({Remarks.at(0), Remarks.at(1), Remarks.at(2), Remarks.at(3)})));
				CHECK(Core::Owner(Env.Raw())->DeletionJob > 0);
				Env.Commit();
			});
			As(World.Ben, [&](FEnv& Env)
			{
				const FRecordset All = Env["tgo.remark"];
				CHECK_EQ(Base::Search(All, FDomain()).Ids(), std::vector<st_id>{Remarks.at(4)});
				CHECK_EQ(std::string(All.Browse({Remarks.at(4)}).Get("here").AsStr()), std::string("here"));
				CHECK_ERROR("does not exist", All.Browse({Remarks.at(0)}).Get("here"));
				CHECK_ERROR("not exist", All.Browse({Remarks.at(1), Remarks.at(4)}).CheckAccess(EPerm::Read));
			});
			As(World.Admin, [&](FEnv& Env) { // who sees every field they may be about: only the marks hide them
				const FRecordset All = Env["tgo.remark"];
				CHECK_EQ(Base::Search(All, FDomain()).Ids(), (std::vector<st_id>{Remarks.at(4), Remarks.at(5)}));
				CHECK_ERROR("does not exist", All.Browse({Remarks.at(0)}).Get("here"));
			});
		});
		Run("big deletes: a rule that looks through a link counts none that is going, and who deleted them reads them no more at once", []
		{
			const FGoWorld World;
			const std::vector<st_id> Ids = World.Items(5);
			const st_id OnGoing = Made("tgo.tag", [&](FEnv& Env)
			{ return Env.Vals({{"item_id", FValue::Ref(Ids.at(0))}}); });
			const st_id OnStaying = Made("tgo.tag", [&](FEnv& Env)
			{ return Env.Vals({{"item_id", FValue::Ref(Ids.at(4))}}); });
			As(World.Ben, [&](FEnv& Env)
			{ CHECK_EQ(Base::Search(Env["tgo.tag"], FDomain()).Ids(), (std::vector<st_id>{OnGoing, OnStaying})); });
			As(World.Ann, [&](FEnv& Env)
			{
				const FRecordset Items = Env["tgo.item"].Browse({Ids.at(0), Ids.at(1), Ids.at(2), Ids.at(3)});
				CHECK_EQ(std::string(Items.Browse({Ids.at(0)}).Get("name").AsStr()), std::string("item 0")); // read before
				CHECK(Base::Unlink(Items));
				CHECK(Items.Exists().IsEmpty());
				CHECK_ERROR("does not exist", Items.Browse({Ids.at(0)}).Get("name"));
				Env.Commit();
			});
			As(World.Ben, [&](FEnv& Env)
			{
				CHECK_EQ(Base::Search(Env["tgo.tag"], FDomain{{"item_id.amount", ST_GT, 0}}).Ids(), std::vector<st_id>{OnStaying});
				CHECK_EQ(Base::Search(Env["tgo.tag"], FDomain()).Ids(), std::vector<st_id>{OnStaying});
			});
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Base::Search(Env["tgo.tag"], FDomain{{"item_id.amount", ST_GT, 0}}).Ids(), std::vector<st_id>{OnStaying}); });
		});
		Run("big deletes: a link to one that is going reads as empty, in lists and groups too, and is emptied when it goes", []
		{
			const FGoWorld World;
			const std::vector<st_id> Ids = World.Items(5);
			const st_id Box = Made("tgo.box", [&](FEnv& Env)
			{ return Env.Vals({{"name", "box"}, {"item_ids", FValue::Ids(Ids)}, {"picked_ids", FValue::Ids({Ids.at(0), Ids.at(4)})}}); });
			const st_id About = Made("tgo.note", [&](FEnv& Env)
			{ return Env.Vals({{"name", "about 0"}, {"item_id", FValue::Ref(Ids.at(0))}}); });
			const st_id Other = Made("tgo.note", [&](FEnv& Env)
			{ return Env.Vals({{"name", "about 4"}, {"item_id", FValue::Ref(Ids.at(4))}}); });
			const st_id None = Made("tgo.note", [&](FEnv& Env)
			{ return Env.Vals({{"name", "about nothing"}}); });
			st_id Job = 0;
			As(World.Ann, [&](FEnv& Env) { // also for the one who deletes them, who had read the link before
				const FRecordset Note = Env["tgo.note"].Browse({About});
				CHECK_EQ(Note.Related("item_id").Id(), Ids.at(0));
				CHECK_EQ(Env["tgo.box"].Browse({Box}).Related("item_ids").Num(), uint32_t{5});
				CHECK_EQ(Env["tgo.box"].Browse({Box}).Related("picked_ids").Num(), uint32_t{2});
				CHECK(Base::Unlink(Env["tgo.item"].Browse({Ids.at(0), Ids.at(1), Ids.at(2), Ids.at(3)})));
				Job = Core::Owner(Env.Raw())->DeletionJob;
				CHECK(Note.Related("item_id").IsEmpty());
				CHECK_EQ(Env["tgo.box"].Browse({Box}).Related("item_ids").Ids(), std::vector<st_id>{Ids.at(4)});
				CHECK_EQ(Env["tgo.box"].Browse({Box}).Related("picked_ids").Ids(), std::vector<st_id>{Ids.at(4)});
				Env.Commit();
			});
			As(World.Ben, [&](FEnv& Env)
			{
				const FRecordset Notes = Env["tgo.note"];
				const FRecordset Boxes = Env["tgo.box"].Browse({Box});
				CHECK(Notes.Browse({About}).Get("item_id").IsNull());
				CHECK_EQ(Notes.Browse({Other}).Related("item_id").Id(), Ids.at(4));
				CHECK_EQ(Boxes.Related("item_ids").Ids(), std::vector<st_id>{Ids.at(4)});
				CHECK_EQ(Boxes.Related("picked_ids").Ids(), std::vector<st_id>{Ids.at(4)});
				const auto Which = [&](const FDomain& Domain)
				{ return Base::Search(Notes, FDomain(Domain).OrderBy("id")).Ids(); };
				CHECK_EQ(Which(FDomain{{"item_id.name", ST_LIKE, "item"}}), std::vector<st_id>{Other}); // nor through the link
				CHECK_EQ(Which(FDomain{{"item_id", ST_EQ, FValue()}}), (std::vector<st_id>{About, None}));
				CHECK_EQ(Which(FDomain{{"item_id", ST_NE, FValue()}}), std::vector<st_id>{Other});
				CHECK_EQ(Which(FDomain{{"item_id", ST_EQ, FValue::Ref(Ids.at(0))}}), std::vector<st_id>{});
				CHECK_EQ(Which(FDomain{{"item_id", ST_NE, FValue::Ref(Ids.at(4))}}), (std::vector<st_id>{About, None}));
				CHECK_EQ(Which(FDomain{{"item_id", ST_IN, FValue::Ids({Ids.at(0), Ids.at(4)})}}), std::vector<st_id>{Other});
				CHECK_EQ(Which(FDomain{{"item_id", ST_NOT_IN, FValue::Ids({Ids.at(0), Ids.at(4)})}}), (std::vector<st_id>{About, None}));
				CHECK_ERROR("'Item' links to a record that does not exist", Base::Create(Notes, Env.Vals({{"name", "late"}, {"item_id", FValue::Ref(Ids.at(1))}})));
				Env.Rollback();
				CHECK_ERROR("'Item' links to a record that does not exist", Base::Write(Notes.Browse({None}), Env.Vals({{"item_id", FValue::Ref(Ids.at(1))}})));
				Env.Rollback();
				Base::Write(Notes.Browse({None}), Env.Vals({{"item_id", FValue::Ref(Ids.at(4))}})); // one that stays can be linked to
				Base::Create(Notes, Env.Vals({{"name", "about nothing either"}}));
				Base::Write(Notes.Browse({Other}), Env.Vals({{"item_id", FValue()}}));
				Env.Rollback();
				const auto Groups = Notes.ReadGroup(FDomain(), {"item_id"}, {"__count"});
				CHECK_EQ(Groups.size(), size_t{2}); // "about 0" is with the one about nothing
				CHECK(Groups.at(0).at(0).AsInt() == Ids.at(4) && Groups.at(0).at(1).AsInt() == 1 && Groups.at(1).at(0).IsNull() && Groups.at(1).at(1).AsInt() == 2);
				int Filled = 0;
				Cast<FGoNote>(Notes).ForEachBatch(FDomain().OrderBy("id"), 1, [&](FGoNote& Note) // the second batch brings the link along with the search
				{ Filled += Note.Related("item_id").IsEmpty() ? 0 : 1; });
				CHECK_EQ(Filled, 1);
			});
			AsSystem([&](FEnv& Env) { // read together with one that is not there at all
				for (const FRecordset&& Note : Env["tgo.note"].Browse({Other, None + 1000}))
				{
					if (Note.Id() == Other)
					{
						CHECK_EQ(Note.Related("item_id").Id(), Ids.at(4));
					}
				}
			});
			CHECK_EQ(Found("tgo.line"), 1); // what goes with them is gone as well, and what goes with that
			CHECK_EQ(Found("tgo.part"), 1);
			CHECK_EQ(Stored("tgo_part"), 5);
			CHECK_EQ(Found("tgo.note"), 3); // what stays, stays
			CHECK(RunDue() == std::pair(1, std::string()));
			CHECK_EQ(Seen(Job), std::string("done 4/4"));
			AsSystem([&](FEnv& Env)
			{
				const auto Rows = Core::Owner(Env.Raw())->Store().Read("tgo_note", {About, Other, None}, {"item_id"});
				CHECK(Rows.at(0).at(0).IsNull() && Rows.at(1).at(0).IntValue == Ids.at(4) && Rows.at(2).at(0).IsNull());
			});
			CHECK_EQ(Stored("tgo_line"), 1);
		});
		Run("big deletes: a walk over records that link to them finds the links empty, also where they came along with the search", []
		{
			const FGoWorld World;
			const std::vector<st_id> Ids = World.Items(5);
			for (const st_id Item : {Ids.at(4), Ids.at(0), Ids.at(4)})
			{
				Made("tgo.note", [&](FEnv& Env)
				{ return Env.Vals({{"name", "about"}, {"item_id", FValue::Ref(Item)}}); });
			}
			Delete(World, {Ids.at(0), Ids.at(1), Ids.at(2), Ids.at(3)});
			AsSystem([&](FEnv& Env)
			{
				std::vector<st_id> Linked;
				Cast<FGoNote>(Env["tgo.note"]).ForEachBatch(FDomain(), 1, [&](FGoNote& Note)
				{ Linked.push_back(Note.Get("item_id").IsNull() ? 0 : Note.Related("item_id").Id()); });
				CHECK_EQ(Linked, (std::vector<st_id>{Ids.at(4), 0, Ids.at(4)}));
			});
		});
		Run("big deletes: several at once keep to their own records, and one of a model that is gone is nobody's", []
		{
			const FGoWorld World;
			const std::vector<st_id> Items = World.Items(5);
			std::vector<st_id> Boxes;
			AsSystem([&](FEnv& Env) { // one box has the number of the item that stays, and one that of an item that goes
				for (const st_id Id : {Items.at(0), Items.at(4), Items.at(4) + 1, Items.at(4) + 2, Items.at(4) + 3})
				{
					Core::Owner(Env.Raw())->StoreToChange().InsertAt("tgo_box", Id, Core::FRow{{"name", Core::FVal::From(FValue("box").Raw)}});
					Boxes.push_back(Id);
				}
				Env.Commit();
			});
			Delete(World, {Items.at(0), Items.at(1), Items.at(2), Items.at(3)});
			As(World.Ann, [&](FEnv& Env)
			{
				Base::Unlink(Env["tgo.box"].Browse({Boxes.at(1), Boxes.at(2), Boxes.at(3), Boxes.at(4)}));
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["ir.deletion"], Env.Vals({{"res_model", "tgo.left"}}));
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Base::Search(Env["tgo.item"], FDomain()).Ids(), std::vector<st_id>{Items.at(4)});
				CHECK_EQ(Base::Search(Env["tgo.box"], FDomain().OrderBy("id")).Ids(), std::vector<st_id>{Boxes.at(0)});
			});
		});
		Run("big deletes: records grouped by a link of the record they delegate to are grouped while some of those go", []
		{
			const FGoWorld World;
			const auto ByCompany = []
			{
				size_t Groups = 0;
				AsSystem([&](FEnv& Env)
				{ Groups = Env["res.users"].ReadGroup(FDomain(), {"parent_id"}, {"__count"}).size(); });
				return Groups;
			};
			const size_t Before = ByCompany();
			As(World.Admin, [&](FEnv& Env)
			{
				const std::vector<FVals> Rows(4, Env.Vals({{"name", "goes"}}));
				Base::Unlink(Env["res.partner"].CreateMany(Rows));
				CHECK(Core::Owner(Env.Raw())->DeletionJob != 0);
				Env.Commit();
			});
			CHECK_EQ(ByCompany(), Before);
		});
		Run("big deletes: an open screen hears that they are gone, and that they are there again", []
		{
			const FGoWorld World;
			const std::vector<st_id> Ids = World.Items(4);
			Live::FChangeLog& Log = Live::Changes();
			Log.Listen();
			const auto Told = [&](const std::string& Before)
			{
				const auto Changed = Log.Since(Before, "tgo.item");
				return Changed ? std::set<st_id>(Changed->begin(), Changed->end()) : std::set<st_id>();
			};
			std::string Before = Log.Place();
			const st_id Job = Delete(World, Ids);
			CHECK(Told(Before) == std::set<st_id>(Ids.begin(), Ids.end()));
			Before = Log.Place();
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["ir.job"].Browse({Job}));
				Env.Commit();
			});
			CHECK(Told(Before) == std::set<st_id>(Ids.begin(), Ids.end()));
		});
		Run("big deletes: over HTTP the answer names the job, and the records are nowhere", []
		{
			FLoginWorld World(true, {"sale", "tgo"});
			FLoginWorld::GiveImportRole(World.Sal);
			std::vector<st_id> Ids;
			AsSystem([&](FEnv& Env)
			{
				for (int Index = 0; Index < 5; ++Index)
				{
					Ids.push_back(Base::Create(Env["tgo.item"], Env.Vals({{"name", "item " + std::to_string(Index)}, {"company_id", FValue::Ref(World.Company)}})).Id());
				}
				SetAtOnce(Env, 3);
				// Somebody else who may read items: to one without a role the whole model is not there, which would say nothing.
				const st_id UserRole = Env.Ref("base.group_user").Id();
				Base::Write(Env["res.users"].Browse({World.Nia}), Env.Vals({{"group_ids", FValue::Ids(&UserRole, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const Server::FHeaders Nia = LogIn("nia", NiaPw);
			CHECK_EQ(On(Nia, "tgo.item", "search_read", {{"domain", FJsonDoc::array()}, {"fields", {"name"}}}).Body.at("records").size(), size_t{5});
			CHECK_EQ(On(Sal, "tgo.item", "unlink", {{"ids", {Ids.at(4)}}}).Body, (FJsonDoc{{"ok", true}})); // so few: nothing more to say
			const FRemote Said = On(Sal, "tgo.item", "unlink", {{"ids", {Ids.at(0), Ids.at(1), Ids.at(2), Ids.at(3)}}});
			CHECK(Said.Status == 200 && Said.Body["ok"] == true && Said.Body["job"].get<st_id>() > 0);
			CHECK_EQ(On(Nia, "tgo.item", "search_read", {{"domain", FJsonDoc::array()}, {"fields", {"name"}}}).Body.at("records").size(), size_t{0});
			CHECK_EQ(On(Nia, "tgo.item", "read", {{"ids", {Ids.at(0)}}, {"fields", {"name"}}}).Status, 403); // as of any record that is not there or not theirs to see
			const FRemote Job = On(Sal, "ir.job", "read", {{"ids", {Said.Body["job"]}}, {"fields", {"name", "progress", "problem", "settled", "nextcall", "failures", "stopping", "date_done", "saves_as_it_goes", "result"}}});
			CHECK_EQ(Job.Status, 200); // what the job's window reads (client/src/jobs/jobs.js, JOB_FIELDS and result)
			CHECK_EQ(Job.Body["records"][0]["name"].get<std::string>(), std::string("Deleting 4 records: Item"));
			RunDue();
			CHECK_EQ(Seen(Said.Body["job"].get<st_id>()), std::string("done 4/4"));
			CHECK_EQ(Stored("tgo_item"), 0);
		});
		Run("big deletes: what was said on a record goes out of reach with it, for whoever asks, and is there again when it is", []
		{
			const FLoginWorld World(true, {"sale", "tgo"});
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			std::vector<st_id> Orders{World.Own};
			AsSystem([&](FEnv& Env)
			{
				for (int Index = 0; Index < 4; ++Index)
				{
					Orders.push_back(Base::Create(Env["sale.order"], Env.Vals({{"name", "O" + std::to_string(Index)}, {"partner_id", FValue::Ref(World.Partner)}, {"user_id", FValue::Ref(World.Sal)}, {"company_id", FValue::Ref(World.Company)}})).Id());
				}
				Env.Commit();
			});
			CHECK_EQ(On(Sal, "sale.order", "call/message_post", {{"ids", {World.Own}}, {"args", {"what was said", "comment", FJsonDoc::array()}}}).Status, 200);
			st_id Message = 0;
			const auto Messages = [&]
			{ return On(Sal, "sale.order.message", "search_read", {{"domain", FJsonDoc::array({FJsonDoc::array({"body", "ilike", "what was said"})})}, {"fields", {"body"}}}).Body.at("records"); };
			Message = Messages()[0]["id"].get<st_id>();
			const auto Reads = [&](st_id Id)
			{ return On(Sal, "sale.order.message", "read", {{"ids", {Id}}, {"fields", {"body"}}}).Status; };
			CHECK_EQ(Reads(Message), 200);
			st_id Job = 0;
			AsSystem([&](FEnv& Env)
			{ SetAtOnce(Env, 3); Env.Commit(); });
			As(2, [&](FEnv& Env)
			{
				CHECK(Base::Unlink(Env["sale.order"].Browse(Orders).Sudo()));
				Job = Core::Owner(Env.Raw())->DeletionJob;
				Env.Commit();
			});
			CHECK(Job > 0 && Stored("sale_order_message") > 0);
			CHECK_EQ(Messages(), FJsonDoc::array());
			CHECK(Reads(Message) != 200 && Reads(Message) == Reads(987654321));                              // as one that never was
			CHECK_EQ(Found("sale.order.message", FDomain{{"id", ST_EQ, static_cast<int64_t>(Message)}}), 0); // the system neither
			AsSystem([&](FEnv& Env)
			{ Base::Unlink(Env["ir.job"].Browse({Job})); Env.Commit(); });
			CHECK(Messages().size() == 1 && Reads(Message) == 200);
		});
	}

	void RefusalTests()
	{
		Run("big deletes: who may not delete them marks nothing: not without the right, not in another company, not past a record that holds one", []
		{
			const FGoWorld World;
			const std::vector<st_id> Ids = World.Items(5);
			const auto Refused = [&](st_id Who, const char* Why, const std::vector<st_id>& Which)
			{
				As(Who, [&](FEnv& Env)
				{
					CHECK_ERROR(Why, Base::Unlink(Env["tgo.item"].Browse(Which)));
					Env.Rollback();
				});
				CHECK(NothingLeft());
				CHECK_EQ(Found("tgo.item"), 5);
				CHECK_EQ(Found("ir.job"), 0);
			};
			Refused(World.Ben, "you may not unlink", {Ids.at(0), Ids.at(1), Ids.at(2), Ids.at(3)});
			Refused(World.Cas, "do not exist, or you may not delete them", {Ids.at(0), Ids.at(1), Ids.at(2), Ids.at(3)});
			const st_id Keeper = Made("tgo.keeper", [&](FEnv& Env)
			{ return Env.Vals({{"item_id", FValue::Ref(Ids.at(3))}}); });
			Refused(World.Ann, "cannot delete this Item: 1 Keeper record still refers to it", {Ids.at(0), Ids.at(1), Ids.at(2), Ids.at(3)});
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["tgo.keeper"].Browse({Keeper}), Env.Vals({{"secret", true}}));
				Env.Commit();
			});
			Refused(World.Ann, ("record tgo.item(" + std::to_string(Ids.at(3)) + ") does not exist, or you may not delete it").c_str(), {Ids.at(0), Ids.at(1), Ids.at(2), Ids.at(3)}); // as a rule would say (509)
			As(World.Ben, [&](FEnv& Env)
			{ CHECK_ERROR("cannot delete this Item: 1 Keeper record still refers to it", Base::Unlink(Env["tgo.item"].Sudo().Browse({Ids.at(0), Ids.at(1), Ids.at(2), Ids.at(3)}))); });
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["tgo.keeper"].Browse({Keeper}));
				Base::Write(Env["tgo.item"].Browse({Ids.at(2)}), Env.Vals({{"name", "kept"}}));
				Env.Commit();
			});
			Refused(World.Ann, "this item is kept", {Ids.at(0), Ids.at(1), Ids.at(2), Ids.at(3)}); // an app's own version of unlink
			CHECK(Delete(World, {Ids.at(0), Ids.at(1), Ids.at(3), Ids.at(4)}) != 0);
			CHECK_EQ(Found("tgo.item"), 1);
		});
		Run("delete: what a hidden record holds is refused word for word as what is not there: by itself, in a batch, and when it holds what would go along (509)", []
		{
			const FLoginWorld World(true, {"sale", "tgo"});
			// Each of these is held by something: a hidden record, one further down, one of a hidden line, a hidden link, and one all may see.
			constexpr size_t ByHidden = 0;
			constexpr size_t LineByHidden = 1;
			constexpr size_t HiddenLine = 2;
			constexpr size_t ByHiddenLink = 3;
			constexpr size_t Openly = 4;
			constexpr size_t Count = 5;
			std::vector<st_id> Items;
			AsSystem([&](FEnv& Env)
			{
				const st_id Allowed = Env.Ref("base.group_allow_import").Id();
				Base::Write(Env["res.users"].Browse({World.Sal}), Env.Vals({{"group_ids", FValue::Ids(&Allowed, 1, ST_IDS_ADD)}}));
				std::vector<st_id> Lines;
				for (size_t Index = 0; Index < Count; ++Index)
				{
					Items.push_back(Base::Create(Env["tgo.item"], Env.Vals({{"name", "held"}, {"company_id", FValue::Ref(World.Company)}})).Id());
					Lines.push_back(Base::Create(Env["tgo.line"], Env.Vals({{"item_id", FValue::Ref(Items.back())}, {"secret", Index == HiddenLine}})).Id());
				}
				const FRecordset Keepers = Env["tgo.keeper"];
				Base::Create(Keepers, Env.Vals({{"item_id", FValue::Ref(Items.at(ByHidden))}, {"secret", true}}));
				Base::Create(Keepers, Env.Vals({{"line_id", FValue::Ref(Lines.at(LineByHidden))}, {"secret", true}}));
				Base::Create(Keepers, Env.Vals({{"line_id", FValue::Ref(Lines.at(HiddenLine))}}));
				Base::Create(Keepers, Env.Vals({{"quietly_id", FValue::Ref(Items.at(ByHiddenLink))}}));
				Base::Create(Keepers, Env.Vals({{"line_id", FValue::Ref(Lines.at(Openly))}}));
				Env.Commit();
			});
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			const auto Alone = [&](st_id Id)
			{ return SaidOf(On(Sal, "tgo.item", "unlink", {{"ids", {Id}}}), Id); };
			const auto InBatch = [&](st_id Id)
			{ return SaidOf(AskAs(Sal, "POST", "/api/rpc/atomic", FJsonDoc::array({{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tgo.item.unlink"}, {"params", {{"ids", {Id}}}}}})), Id); };
			constexpr st_id Nowhere = 987654321;
			CHECK(Has(Alone(Nowhere), "record tgo.item(N) does not exist, or you may not delete it") && Has(InBatch(Nowhere), "tgo.item(N) does not exist"));
			for (const size_t Held : {ByHidden, LineByHidden, HiddenLine, ByHiddenLink})
			{
				CHECK_EQ(Alone(Items.at(Held)), Alone(Nowhere));
				CHECK_EQ(InBatch(Items.at(Held)), InBatch(Nowhere));
			}
			CHECK(Has(Alone(Items.at(Openly)), "cannot delete this Line: 1 Keeper record still refers to it through 'Line'")); // what they may know of is said
			CHECK_EQ(Found("tgo.item"), static_cast<int64_t>(Count));
			// Of several picked, the one that is held is named, as a rule names the one it keeps; whoever works under sudo is told all.
			const st_id Free = Made("tgo.item", [&](FEnv& Env)
			{ return Env.Vals({{"name", "free"}, {"company_id", FValue::Ref(World.Company)}}); });
			As(World.Sal, [&](FEnv& Env)
			{
				CHECK_ACCESS("record tgo.item(" + std::to_string(Items.at(ByHidden)) + ") does not exist", Base::Unlink(Env["tgo.item"].Browse({Free, Items.at(ByHidden)})));
				CHECK_ERROR("cannot delete this Line: 1 Keeper record", Base::Unlink(Env["tgo.item"].Sudo().Browse({Items.at(LineByHidden)})));
			});
		});
		Run("big deletes: what only a step finds ends the job with a notice, and what was not removed is there again", []
		{
			const FGoWorld World;
			const std::vector<st_id> Ids = World.Items(8);
			AsSystem([&](FEnv& Env) { // the line of the fifth item is held, which a look at the items alone does not tell
				const st_id Line = Base::Search(Env["tgo.line"], FDomain{{.Field = "item_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Ids.at(4))}}).Id();
				Base::Create(Env["tgo.keeper"], Env.Vals({{"line_id", FValue::Ref(Line)}}));
				Env.Commit();
			});
			const st_id Job = Delete(World, Ids);
			CHECK_EQ(Found("tgo.item"), 0);
			const auto [Ran, Problems] = RunDue();
			CHECK_EQ(Ran, 1);
			CHECK(Has(Problems, "cannot delete this Line: 1 Keeper record still refers to it"));
			CHECK_EQ(Seen(Job), std::string("failed 0/0 cannot delete this Line: 1 Keeper record still refers to it through 'Line'. What was not deleted yet is there again."));
			CHECK_EQ(Found("tgo.item"), 5); // the first three are gone for good
			CHECK_EQ(Stored("tgo_item"), 5);
			CHECK(NothingLeft());
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Notice = Base::Search(Env["ir.notice"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "job"}});
				CHECK(Notice.Num() == 1 && Has(std::string(Notice.Get("name").AsStr()), "Deleting 8 records: Item"));
			});
			As(World.Ben, [&](FEnv& Env)
			{ CHECK_EQ(Base::Search(Env["tgo.item"], FDomain().OrderBy("id")).Ids(), (std::vector<st_id>{Ids.at(3), Ids.at(4), Ids.at(5), Ids.at(6), Ids.at(7)})); });
			As(World.Ann, [&](FEnv& Env) { // there is nothing to go on with: they are picked anew, or not
				Cast<FIrJob>(Env["ir.job"].Browse({Job})).TryAgain();
				Env.Commit();
			});
			CHECK(Has(RunDue().second, "pick the records anew"));
			CHECK(Has(Seen(Job), "failed"));
			CHECK_EQ(Found("tgo.item"), 5);
		});
		Run("big deletes: what an app deletes with them is there again too when the records are", []
		{
			const FGoWorld World;
			const std::vector<st_id> Ids = World.Items(4);
			AsSystem([&](FEnv& Env)
			{
				const st_id Line = Base::Search(Env["tgo.line"], FDomain{{.Field = "item_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Ids.at(0))}}).Id();
				Base::Create(Env["tgo.keeper"], Env.Vals({{"line_id", FValue::Ref(Line)}}));
				Base::Create(Env["tgo.note"], Env.Vals({{"name", "goes too"}}));
				Env.Commit();
			});
			Delete(World, Ids);
			CHECK(Has(RunDue().second, "cannot delete this Line"));
			CHECK(Found("tgo.item") == 4 && Found("tgo.note") == 1);
		});
		Run("big deletes: one that somebody changed since it was read is not deleted unseen, before the marking nor after it", []
		{
			const FGoWorld World;
			const std::vector<st_id> Ids = World.Items(4);
			As(World.Ann, [&](FEnv& Env)
			{
				const FRecordset Items = Env["tgo.item"].Browse(Ids);
				for (const FRecordset&& Item : Items)
				{ // as the app's own unlink reads them
					CHECK(!Item.Sudo().Get("name").IsNull());
				}
				AsSystem([&](FEnv& Other)
				{
					Base::Write(Other["tgo.item"].Browse({Ids.at(3)}), Other.Vals({{"name", "kept"}}));
					Other.Commit();
				});
				CHECK_ERROR("", Base::Unlink(Items));
				Env.Rollback();
			});
			CHECK(Found("tgo.item") == 4 && NothingLeft());
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["tgo.item"].Browse({Ids.at(3)}), Env.Vals({{"name", "item 3"}}));
				Env.Commit();
			});
			CHECK(Delete(World, Ids) != 0);
			AsSystem([&](FEnv& Env) { // by a transaction that was under way when they were marked
				Core::Owner(Env.Raw())->Store().Update("tgo_item", {Ids.at(0)}, {{"name", Core::FVal::OfStr("kept")}});
				Env.Commit();
			});
			CHECK(Has(RunDue().second, "this item is kept"));
			CHECK(Found("tgo.item") == 4 && NothingLeft());
		});
		Run("big deletes: what was worked out while they were gone is worked out anew when they are there again", []
		{
			const FGoWorld World;
			const std::vector<st_id> Ids = World.Items(4);
			const st_id Box = Made("tgo.box", [&](FEnv& Env)
			{ return Env.Vals({{"name", "box"}, {"item_ids", FValue::Ids({Ids.at(0), Ids.at(1), Ids.at(2)})}}); });
			const st_id Last = Made("tgo.box", [&](FEnv& Env) // of the one mark that is left to a second round
			{ return Env.Vals({{"name", "last"}, {"item_ids", FValue::Ids({Ids.at(3)})}}); });
			const auto Total = [](st_id OfBox)
			{
				int64_t Is = 0;
				AsSystem([&](FEnv& Env)
				{ Is = Env["tgo.box"].Browse({OfBox}).Get("total").AsInt(); });
				return Is;
			};
			AsSystem([&](FEnv& Env)
			{
				const st_id Line = Base::Search(Env["tgo.line"], FDomain{{.Field = "item_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Ids.at(0))}}).Id();
				Base::Create(Env["tgo.keeper"], Env.Vals({{"line_id", FValue::Ref(Line)}}));
				Env.Commit();
			});
			CHECK(Total(Box) == 30 && Total(Last) == 10);
			Delete(World, Ids);
			As(World.Ben, [&](FEnv& Env) { // a total is worked out again when somebody changes something in it
				for (const st_id Into : {Box, Last})
				{
					Base::Create(Env["tgo.item"], Env.Vals({{"name", "new"}, {"amount", 1}, {"box_id", FValue::Ref(Into)}, {"company_id", FValue::Ref(World.Home)}}));
				}
				Env.Commit();
			});
			CHECK(Total(Box) == 1 && Total(Last) == 1);
			RunDue();
			CHECK_EQ(Found("tgo.item"), 6);
			CHECK(Total(Box) == 31 && Total(Last) == 11);
		});
		Run("big deletes: who loses the right to delete meanwhile, or is archived, deletes no more: the rest is there again", []
		{
			const FGoWorld World;
			const std::vector<st_id> Ids = World.Items(8);
			const st_id First = Delete(World, {Ids.at(0), Ids.at(1), Ids.at(2), Ids.at(3)});
			AsSystem([&](FEnv& Env)
			{
				const st_id Role = Env.Ref("base.group_allow_import").Id();
				Base::Write(Env["res.users"].Browse({World.Ann}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_REMOVE)}}));
				Env.Commit();
			});
			CHECK(Has(RunDue().second, "you may not unlink"));
			CHECK(Has(Seen(First), "failed"));
			CHECK_EQ(Found("tgo.item"), 8);
			AsSystem([&](FEnv& Env)
			{
				const st_id Role = Env.Ref("base.group_allow_import").Id();
				Base::Write(Env["res.users"].Browse({World.Ann}), Env.Vals({{"group_ids", FValue::Ids(&Role, 1, ST_IDS_ADD)}}));
				Env.Commit();
			});
			Delete(World, {Ids.at(0), Ids.at(1), Ids.at(2), Ids.at(3)});
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.users"].Browse({World.Ann}), Env.Vals({{"active", false}}));
				Env.Commit();
			});
			CHECK_EQ(Found("tgo.item"), 4);
			RunDue();
			CHECK_EQ(Found("tgo.item"), 8);
			CHECK(NothingLeft());
		});
	}

	void StoppingTests()
	{
		Run("big deletes: one can be stopped and carried on, and what is marked stays gone meanwhile", []
		{
			const FGoWorld World;
			const std::vector<st_id> Ids = World.Items(7);
			const st_id Job = Delete(World, Ids);
			int Lots = 0;
			*GInStep = [&](const FEnv&)
			{
				if (++Lots == 2)
				{ // the lot under way is finished and saved first
					Core::Jobs::Interrupt(true);
				}
			};
			RunOne();
			CHECK_EQ(Lots, 2);
			CHECK_EQ(Seen(Job), std::string("waiting 0/0"));
			CHECK_EQ(Stored("tgo_item"), 1);
			CHECK_EQ(Stored("ir_deletion_record"), 1); // each lot takes its marks with it
			CHECK_EQ(Found("tgo.item"), 0);
			Core::Jobs::Interrupt(false);
			As(World.Ann, [&](FEnv& Env)
			{
				Cast<FIrJob>(Env["ir.job"].Browse({Job})).Stop();
				Env.Commit();
			});
			CHECK_EQ(Seen(Job), std::string("stopped 0/0"));
			CHECK_EQ(RunDue().first, 0);
			CHECK_EQ(Found("tgo.item"), 0); // stopped is not given up: they stay gone
			As(World.Ann, [&](FEnv& Env)
			{
				Cast<FIrJob>(Env["ir.job"].Browse({Job})).TryAgain();
				Env.Commit();
			});
			*GInStep = [&](const FEnv&) { // what was done before counts from the start
				++Lots;
				Core::Jobs::Beat();
				CHECK_EQ(Seen(Job), std::string("running 6/7"));
			};
			CHECK(RunDue() == std::pair(1, std::string()));
			CHECK_EQ(Lots, 3);
			CHECK_EQ(Seen(Job), std::string("done 7/7"));
			CHECK(Stored("tgo_item") == 0 && NothingLeft());
		});
		Run("big deletes: another server, or this one after a restart, goes on where it was left", []
		{
			const std::string Where = Program().Postgres.empty() ? std::string("memory:deletion") : FreshSchema("deletion");
			st_id Job = 0;
			{
				const FGoWorld World(Where);
				Job = Delete(World, World.Items(7));
				*GInStep = [Lots = 0](const FEnv&) mutable
				{
					if (++Lots == 2)
					{
						throw std::runtime_error("the power went");
					}
				};
				CHECK(Has(RunDue().second, "the power went"));
				CHECK_EQ(Stored("tgo_item"), 4); // the second lot was not saved
			}
			std::string ErrorText;
			CHECK(Host::Close(ErrorText));
			CHECK(Host::Open(Where, ErrorText));
			CHECK_EQ(Found("tgo.item"), 0); // the database says what is marked, not the server
			CHECK(Has(Seen(Job), "waiting"));
			MakeDue(Job);
			CHECK(RunDue() == std::pair(1, std::string()));
			CHECK_EQ(Seen(Job), std::string("done 7/7"));
			CHECK(Stored("tgo_item") == 0 && NothingLeft());
		});
		Run("big deletes: one that fails each time is tried again, its records still gone, and given up in the end: then they are there again", []
		{
			const FGoWorld World;
			const st_id Job = Delete(World, World.Items(4));
			*GInStep = Throwing(std::runtime_error("a fault"));
			for (int Try = 1; Try <= 5; ++Try)
			{
				CHECK_EQ(RunDue().first, 1);
				CHECK_EQ(Found("tgo.item"), Try < 5 ? 0 : 4);
				MakeDue(Job);
			}
			CHECK(Has(Seen(Job), "failed"));
			CHECK(NothingLeft());
		});
		Run("big deletes: one whose server was lost five times over is given up too", []
		{
			const FGoWorld World;
			const st_id Job = Delete(World, World.Items(4));
			AsSystem([&](FEnv& Env) { // taken by a server nobody has heard of since, and that for the fifth time
				Base::Write(Env["ir.job"].Browse({Job}), Env.Vals({{"state", "running"}, {"failures", 4}, {"seen_at", Now().AddSeconds(-1000)}}));
				Env.Commit();
			});
			CHECK_EQ(RunDue().first, 0);
			CHECK(Has(Seen(Job), "failed"));
			CHECK(Found("tgo.item") == 4 && NothingLeft());
		});
		Run("big deletes: when the row of the job goes, so does the delete: what is left is there again", []
		{
			const FGoWorld World;
			const st_id Job = Delete(World, World.Items(4));
			CHECK_EQ(Found("tgo.item"), 0);
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["ir.job"].Browse({Job}));
				Env.Commit();
			});
			CHECK(Found("tgo.item") == 4 && NothingLeft());
		});
		Run("big deletes: what was changed just before is not lost when they are there again", []
		{
			const FGoWorld World;
			const std::vector<st_id> Ids = World.Items(1);
			std::vector<st_id> Boxes;
			Boxes.reserve(4);
			for (int Index = 0; Index < 4; ++Index)
			{
				Boxes.push_back(Made("tgo.box", [](FEnv& Env)
				{ return Env.Vals({{"name", "box"}}); }));
			}
			st_id Job = 0;
			As(World.Ann, [&](FEnv& Env) { // one value waits to be saved, and one to be worked out
				Base::Write(Env["tgo.box"].Browse({Boxes.at(1)}), Env.Vals({{"name", "named anew"}}));
				Base::Write(Env["tgo.item"].Browse(Ids), Env.Vals({{"box_id", FValue::Ref(Boxes.at(0))}}));
				Base::Unlink(Env["tgo.box"].Browse(Boxes));
				Job = Core::Owner(Env.Raw())->DeletionJob;
				Env.Commit();
			});
			AsSystem([&](FEnv& Env)
			{
				Core::Owner(Env.Raw())->Store().Remove("ir_deletion_record", Core::Owner(Env.Raw())->Store().Search("ir_deletion_record", {}, {}));
				const auto Rows = Core::Owner(Env.Raw())->Store().Read("tgo_box", {Boxes.at(0), Boxes.at(1)}, {"total", "name"});
				CHECK(Job != 0 && Rows.at(0).at(0).IntValue == 10 && Rows.at(1).at(1).StringValue == "named anew");
			});
		});
		Run("big deletes: a record takes along what goes with it, also what was on its way out by itself", []
		{
			const FGoWorld World;
			const std::vector<st_id> Ids = World.Items(5);
			st_id Job = 0;
			As(World.Ann, [&](FEnv& Env)
			{
				Base::Unlink(Base::Search(Env["tgo.line"], FDomain{{.Field = "item_id", .OperatorCode = ST_NE, .Value = FValue::Ref(Ids.at(4))}}));
				Job = Core::Owner(Env.Raw())->DeletionJob;
				Env.Commit();
			});
			CHECK(Job != 0);
			CHECK_EQ(Delete(World, {Ids.at(0), Ids.at(4)}), st_id{0});
			CHECK_EQ(Stored("tgo_line"), 3);
			CHECK(RunDue() == std::pair(1, std::string()));
			CHECK_EQ(Seen(Job), std::string("done 4/4"));
			CHECK(Stored("tgo_line") == 0 && Stored("tgo_part") == 0 && Stored("tgo_item") == 3 && NothingLeft());
		});
		Run("big deletes: a step tries again where somebody else was at the same records, or it took too long, and nowhere else", []
		{
			for (const char* Passes : {"40001", "55P03", "57014", "53200"})
			{
				CHECK(Core::MayPassNextTime(Core::RefusalWords(Passes)));
			}
			CHECK(!Core::MayPassNextTime(Core::RefusalWords("22001")) && !Core::MayPassNextTime("this item is kept"));
		});
		Run("big deletes: one that went with another record meanwhile does not stop the rest", []
		{
			const FGoWorld World;
			const std::vector<st_id> Ids = World.Items(5);
			const st_id Job = Delete(World, {Ids.at(0), Ids.at(1), Ids.at(2), Ids.at(3)});
			AsSystem([&](FEnv& Env)
			{
				Core::Owner(Env.Raw())->Store().Remove("tgo_item", {Ids.at(1)}); // as when something they all go with was deleted
				Env.Commit();
			});
			CHECK(RunDue() == std::pair(1, std::string()));
			CHECK_EQ(Seen(Job), std::string("done 4/4"));
			CHECK(Stored("tgo_item") == 1 && NothingLeft());
		});
	}

	void TogetherTests()
	{
		Run("big deletes: others work on in the same tables while thousands are removed, and never meet one of them", []
		{
			const FGoWorld World;
			constexpr int Many = 2000;
			constexpr int AtOnce = 100;
			std::vector<st_id> Ids;
			st_id Stays = 0;
			AsSystem([&](FEnv& Env)
			{
				std::vector<FVals> Rows;
				for (int Index = 0; Index <= Many; ++Index)
				{
					Rows.push_back(Env.Vals({{"name", Index == Many ? "stays" : "goes"}, {"amount", 1}, {"company_id", FValue::Ref(World.Home)}}));
				}
				Ids = Env["tgo.item"].CreateMany(Rows).Ids();
				Stays = Ids.back();
				Ids.pop_back();
				for (int Index = 0; Index < Many; Index += AtOnce)
				{ // one in each lot
					Base::Create(Env["tgo.line"], Env.Vals({{"item_id", FValue::Ref(Ids.at(static_cast<size_t>(Index)))}}));
				}
				SetAtOnce(Env, AtOnce);
				Env.Commit();
			});
			const st_id Job = Delete(World, Ids);
			std::atomic<bool> bOver{false};
			std::atomic<int> Rounds{0};
			*GInStep = [&Rounds, Lots = 0](const FEnv&) mutable { // in the middle of every lot, with nothing of it saved, the other user gets on with a whole round
				++Lots;
				CHECK(Becomes([&]() noexcept
				{ return Rounds >= Lots; }));
			};
			std::pair<int, std::string> Ended;
			std::thread Server([&]
			{
				Ended = RunDue();
				bOver = true;
			});
			for (bool bFirst = true; bFirst || !bOver; bFirst = false)
			{ // another user changes the record that stays, makes one, and looks at everything: each time saved, nothing waits long
				As(World.Ben, [&](FEnv& Env)
				{
					const FRecordset Items = Env["tgo.item"];
					Base::Write(Items.Browse({Stays}), Env.Vals({{"amount", Rounds.load()}}));
					const st_id Made = Base::Create(Items, Env.Vals({{"name", "new"}, {"amount", 0}, {"company_id", FValue::Ref(World.Home)}})).Id();
					CHECK(Base::Search(Items, FDomain{{"name", ST_EQ, "goes"}}).IsEmpty());
					CHECK_EQ(Base::SearchCount(Items, FDomain()), int64_t{Rounds} + 2);
					CHECK_EQ(Items.ReadGroup(FDomain(), {}, {"amount:sum"}).at(0).at(0).AsInt(), int64_t(Rounds));
					Env.Commit();
					CHECK_EQ(Items.Browse({Made}).Exists().Num(), uint32_t{1});
				});
				++Rounds;
			}
			Server.join();
			CHECK(Ended == std::pair(1, std::string()));
			CHECK(Rounds >= Many / AtOnce);
			CHECK_EQ(Seen(Job), "done " + std::to_string(Many) + "/" + std::to_string(Many));
			CHECK_EQ(Stored("tgo_item"), int64_t{Rounds} + 1);
			CHECK(NothingLeft());
		});
	}

	void ServerDeletionTestsEach()
	{
		EdgeTests();
		HidingTests();
		RefusalTests();
		StoppingTests();
		TogetherTests();
	}
} // namespace

extern const FArea ServerDeletionTests;
constinit const FArea ServerDeletionTests("big deletes", {&AppTgo}, ServerDeletionTestsEach);
