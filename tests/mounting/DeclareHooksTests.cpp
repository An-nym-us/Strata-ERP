// Fields and models an app declares out of its records (DeclareHooks.h): they are part of the classes from the moment these are
// made, stay when other apps come and go, go with the app that declares them, and wait where it cannot say what they are.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "mounting/AppsTurn.h"
#include "mounting/DeclaredDigest.h"
#include "mounting/FieldNotes.h"
#include "mounting/Runtime.h"
#include "mounting/ServersAtStart.h"
#include "records/ClassesAlone.h"
#include "records/Database.h"
#include "records/Environment.h"
#include "storage/Store.h"
#include "worlds/HeardLog.h"
#include "worlds/LoginWorld.h"
#include "worlds/OtherServer.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	enum class EHook : uint8_t
	{
		Says,        // what its rows say
		Throws,      // after the first of them
		AsksBadly,   // for a field there is not
		ThrowsOther, // something that is no exception of C++'s own
		Saves,       // what it did, which would outlive the asking
		TakesNumber, // which would be gone for good
		SaysNothing  // as if there were no rows
	};
	constinit EHook GHook = EHook::Says;
	constinit int GAsked = 0;
	constinit int GRows = 0; // what it saw when it was asked last

	constexpr TMethod<void()> SumUp{"_t_declared_sum"};
	constexpr TMethod<void()> RefuseLess{"_t_declared_refuse"};
	constexpr TMethod<FValue()> StartAt{"_t_declared_start"};
	constinit int64_t GTimes = 2; // the rule SumUp goes by

	// Fields and checks that go by code of the app.
	bool DeclareByCode(FDeclaring& Made, const FRecordset& Row)
	{
		const std::string Kind(Row.Get("kind").AsStr());
		const std::string Field(Row.Get("name").AsStr());
		const std::vector<std::string> From{std::string(Row.Get("comodel").AsStr())};
		if (Kind != "sum" && Kind != "check" && Kind != "start")
		{
			return false;
		}
		FModelBuilder Model = Made.Extend(Row.Get("model").AsStr());
		if (Kind == "sum")
		{
			Model.Field(Field, Integer().Compute(SumUp).Stored().Depends(From).RuleText(Row.Get("rule").AsStr()).Readonly(!Row.Get("given").AsBool())).Method(SumUp, [](TCall<void()>& Self)
			{
				for (uint32_t At = 0; At < Self.Num(); ++At)
				{
					Self[At].Set("x_sum", Self[At].Get("x_count").AsInt() * GTimes);
				}
			});
		}
		else if (Kind == "check")
		{
			Model.Constrains(RefuseLess.Text, From).Method(RefuseLess, [](TCall<void()>& Self)
			{
				for (uint32_t At = 0; At < Self.Num(); ++At)
				{
					if (Self[At].Get("x_count").AsInt() < 0)
					{
						throw FError("it counts less than nothing");
					}
				}
			});
		}
		else
		{
			Model.Field(Field, Integer().DefaultFrom(StartAt.Text)).Method(StartAt, [](TCall<FValue()>& /*Self*/) noexcept
			{ return FValue(11); });
		}
		return true;
	}

	void DeclareRow(FDeclaring& Made, const FRecordset& Row)
	{
		if (DeclareByCode(Made, Row))
		{
			return;
		}
		const std::string Model(Row.Get("model").AsStr());
		const std::string Field(Row.Get("name").AsStr());
		const std::string Kind(Row.Get("kind").AsStr());
		if (Kind == "model")
		{
			Made.Model(Model).Field("x_name", Char());
		}
		else if (Kind == "walk")
		{
			Made.Model(Model).Inherit("t.dmixed").Field("x_name", Char()).Field("x_about", Reference({{"t.dtwin", "Twin"}}));
		}
		else if (Kind == "ruled")
		{
			FModelBuilder Club = Made.Model(Model);
			Club.Field("x_name", Char()).Field("x_open", Boolean());
			if (Row.Get("comodel").AsStr() == "open")
			{
				Club.Rule("x_open_only", NSLOCTEXT("TDeclares", "OpenOnly", "Those that are open"), FDomain{{.Field = "x_open", .OperatorCode = ST_EQ, .Value = true}}, EPerm::Read, true);
			}
		}
		else if (Kind == "out")
		{
			Made.LeaveOut(Model, Field, Row.Get("comodel").AsStr());
		}
		else if (Kind == "choices")
		{
			Made.Extend(Model).Field(Field, SelectionOf({{"s", "Small"}, {std::string(Row.Get("comodel").AsStr()), "Large"}}));
		}
		else if (Kind == "number")
		{
			Made.Extend(Model).Field(Field, Integer().Default(int64_t{7}));
		}
		else if (Kind == "needed")
		{
			Made.Extend(Model).Field(Field, Integer().Required().Default(int64_t{7}));
		}
		else if (Kind == "link")
		{
			Made.Extend(Model).Field(Field, Many2one(std::string(Row.Get("comodel").AsStr())));
		}
		else if (Kind == "shows")
		{
			Made.Extend(Model).Field(Field, Related(std::string(Row.Get("comodel").AsStr())));
		}
		else
		{
			Made.Extend(Model).Field(Field, Char());
		}
	}

	// What the app does before it says anything, of what it may not do there.
	void DoWhatItMayNot(const FEnv& Env)
	{
		if (GHook == EHook::ThrowsOther)
		{
			throw 3;
		}
		if (GHook == EHook::Saves)
		{
			Env.Commit();
		}
		if (GHook == EHook::TakesNumber)
		{
			static_cast<void>(Base::Search(Env["t.declared"], FDomain().Limit(1)).TakeNumberBeside("counter"));
		}
	}
	void DeclareFromRows(const FEnv& Env, FDeclaring& Made)
	{
		++GAsked;
		DoWhatItMayNot(Env);
		const FRecordset Rows = Base::Search(Env["t.declared"], (GHook == EHook::AsksBadly) ? FDomain{{.Field = "nothing", .OperatorCode = ST_EQ, .Value = 1}} : FDomain().OrderBy("id"));
		GRows = NumberAs<int>(Rows.Num());
		for (const FRecordset&& Row : Rows)
		{
			if (GHook != EHook::SaysNothing)
			{
				DeclareRow(Made, Row);
			}
			if (GHook == EHook::Throws)
			{
				throw FError("it lost its place");
			}
		}
		Base::Create(Env["t.declared"], Env.Vals({{"model", "written by the hook"}})); // is taken back
	}
} // namespace

STRATA_STATIC_APP(AppTdeclares, "tdeclares", "1.0", "")
{
	App.Model("t.declared").Field("model", Char()).Field("name", Char()).Field("kind", Char()).Field("comodel", Char()).Field("company_id", Many2one("res.company")).Field("counter", Integer()).Field("rule", Char()).Field("given", Boolean());
	App.DeclareFromRecords([](FEnv Env, FDeclaring& Made)
	{ DeclareFromRows(Env, Made); });
}
STRATA_STATIC_APP(AppTdtwin, "tdtwin", "1.0", "")
{
	App.Model("t.dtwin").Field("name", Char());
	App.DeclareFromRecords([](FEnv /*Env*/, FDeclaring& Made)
	{
		Made.Extend("res.partner").Field("x_note", Integer()).Field("x_walk", Many2one("x_walk")); // a model that the other app declares, or nobody
	});
}

namespace
{
	enum class EMisuse : uint8_t
	{
		None,
		Hook,          // gives a hook, as if it were being mounted
		OtherModel,    // gives a field to a model of its own code, by a handle it kept
		NoReason,      // leaves something out and does not say why
		OnOtherThread, // says it on a thread of its own
	};
	constinit EMisuse GMisuse = EMisuse::None;
	constinit st_modeldef* GModelOfCode = nullptr;
	constinit st_appdef* GMadeKept = nullptr;
	constinit st_modeldef* GModelKept = nullptr;

	// An app that speaks to the host's interface by itself, as one in another language would.
	void STRATA_CALL DeclareByHand(st_env* /*Env*/, st_appdef* Made)
	{
		GMadeKept = Made;
		GModelKept = GApi->def_model(Made, Detail::MakePermanentName("res.partner"), 1);
		const st_name Field = Detail::MakePermanentName("x_by_hand");
		GApi->def_field(GModelKept, Field, ST_F_CHAR);
		if (GMisuse == EMisuse::Hook)
		{
			GApi->def_hook(Made, ST_HOOK_INSTALL, [](st_env* /*Env*/) noexcept {});
		}
		else if (GMisuse == EMisuse::OtherModel)
		{
			GApi->def_field(GModelOfCode, Field, ST_F_CHAR);
		}
		else if (GMisuse == EMisuse::NoReason)
		{
			GApi->def_leave_out(Made, Detail::MakePermanentName("res.partner"), Field, "", 0);
		}
		else if (GMisuse == EMisuse::OnOtherThread)
		{
			std::jthread([Field]() noexcept
			{ GApi->def_field(GModelKept, Field, ST_F_INT); })
				.join();
		}
	}
	void DefineByHand(FApp& App)
	{
		App.Model("t.dbyhand").Field("name", Char());
	}
	int STRATA_CALL DefineAndAsk(const st_host_api* Api, st_appdef* AppDef) noexcept
	{
		if (Api == nullptr)
		{
			return 0;
		}
		GModelOfCode = Api->def_model(AppDef, Api->make_permanent_name("t.dcode", 7), 0);
		Api->def_from_records(AppDef, &DeclareByHand);
		return Detail::TDefineTramp<&DefineByHand>::FunctionPointer(Api, AppDef);
	}
	const st_app_info* STRATA_CALL AppTdbyhand() noexcept
	{
		static const st_app_info Info = Detail::MakeInfo("tdbyhand", "1.0", "", "", &DefineAndAsk);
		return &Info;
	}
} // namespace

STRATA_STATIC_APP(AppTdshop, "tdshop", "1.0", "")
{
	App.Model("t.dshop").Field("name", Char()).Field("open", Boolean()).Rule("open_shop", NSLOCTEXT("TDshop", "OpenShop", "Shops that are open"), FDomain{{.Field = "open", .OperatorCode = ST_EQ, .Value = true}}, EPerm::Read, true);
	App.Model("t.dmixed").Abstract().Field("mixed", Char());
}
STRATA_STATIC_APP(AppTdwrites, "tdwrites", "1.0", "tdeclares")
{
	App.OnInstall([](FEnv Env)
	{ Base::Create(Env["t.declared"], Env.Vals({{"model", "res.partner"}, {"name", "x_written"}})); });
}
STRATA_STATIC_APP(AppTdtakes, "tdtakes", "1.0", "")
{
	App.Extend("res.partner").Field("x_note", Char());
}
// Renames the database's schema, "x" to "x_away" or back: nothing in it is found meanwhile, as when the server is gone.
namespace
{
	constinit bool GTakesAway = false;
	void RenameSchema(const std::string& Storage, const char* From, const char* To)
	{
		RunByHand(Storage, std::string("DO $$ BEGIN EXECUTE pg_catalog.format('ALTER SCHEMA %I RENAME TO %I', '") + From + "', '" + To + "'); END $$");
	}
	std::string SchemaOf(const std::string& Storage)
	{
		const size_t From = Storage.find('[') + 1;
		return Storage.substr(From, Storage.find(']') - From);
	}
} // namespace
STRATA_STATIC_APP(AppTdaway, "tdaway", "1.0", "")
{
	App.Model("t.daway").Field("name", Char());
	App.Extend("res.partner").Field("t_away", Char());
	App.OnInstall([](FEnv Env)
	{
		if (GTakesAway)
		{
			const std::string Schema = SchemaOf(Program().Opened);
			RenameSchema(Program().Opened, Schema.c_str(), (Schema + "_away").c_str());
			throw FError("the database went away");
		}
		Base::Create(Env["t.daway"], Env.Vals({{"name", "set up"}}));
	});
}
namespace
{
	struct FFailToCome
	{
		[[noreturn]] void operator()(FEnv /*Env*/) const
		{
			throw FError("it does not want to be here");
		}
	};
	struct FFailToGo
	{
		[[noreturn]] void operator()(FEnv /*Env*/) const
		{
			throw FError("it does not want to go");
		}
	};
} // namespace
STRATA_STATIC_APP(AppTdfails, "tdfails", "1.0", "")
{
	App.Model("t.dfails").Field("name", Char());
	App.OnInstall(FFailToCome{});
	App.OnUninstall(FFailToGo{});
}

namespace
{
	// A database with the declaring app and a shop, of which two rows make a note and a link on contacts, one a note on the shop
	// and one a model.
	struct FDeclaresWorld
	{
		std::string Storage;
		st_id Contact = 0, Shop = 0;

		explicit FDeclaresWorld(const char* Name)
			: Storage(Reopenable(Name))
		{
			GHook = EHook::Says;
			std::string Why;
			CHECK(Start(Storage, &Why) && Install({"tdeclares", "tdshop"}, &Why));
			CHECK_EQ(Why, "");
			AsSystem([&](FEnv& Env)
			{
				const st_id Other = Base::Create(Env["res.company"], Env.Vals({{"name", "Another company"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id();
				Base::Create(Env["t.declared"], Env.Vals({{"model", "res.partner"}, {"name", "x_note"}, {"company_id", 1}}));
				Base::Create(Env["t.declared"], Env.Vals({{"model", "res.partner"}, {"name", "x_shop"}, {"kind", "link"}, {"comodel", "t.dshop"}, {"company_id", Other}}));
				Base::Create(Env["t.declared"], Env.Vals({{"model", "t.dshop"}, {"name", "x_note"}}));
				Base::Create(Env["t.declared"], Env.Vals({{"model", "x_trip"}, {"kind", "model"}}));
				Env.Commit();
			});
			CHECK(!Has("res.partner", "x_note")); // the classes are made when the database is opened, or its apps change
			CHECK_EQ(Reopen(Storage), "");
			AsSystem([&](FEnv& Env)
			{
				Shop = Base::Create(Env["t.dshop"], Env.Vals({{"name", "Corner"}, {"x_note", "opens late"}})).Id();
				Contact = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ann"}, {"x_note", "likes tea"}, {"x_shop", Shop}})).Id();
				Base::Create(Env["x_trip"], Env.Vals({{"x_name", "To the sea"}}));
				Env.Commit();
			});
		}

		static bool Has(const char* Model, const char* Field)
		{
			const Core::FModelClass* const Class = Core::TheRuntime().OwningDatabase().ModelRegistry->Get(Core::FindPermanentName(Model));
			return Class != nullptr && Class->FieldNamed(Core::FindPermanentName(Field)) != nullptr;
		}
		// What is in all of them: "likes tea, Corner, opens late, To the sea".
		[[nodiscard]] std::string Held() const
		{
			std::string Out;
			AsSystem([&](FEnv& Env)
			{
				const FRecordset Ann = Env["res.partner"].Browse({Contact});
				Out = std::string(Ann.Get("x_note").AsStr()) + ", " + std::string(Env["t.dshop"].Browse({Ann.Get("x_shop").AsInt()}).Get("name").AsStr()) + ", " +
				      std::string(Env["t.dshop"].Browse({Shop}).Get("x_note").AsStr()) + ", " + std::string(Base::Search(Env["x_trip"], {}).Get("x_name").AsStr());
			});
			return Out;
		}
		// Whether the notes of the fields say that this one is gone; nothing noted counts as gone.
		static bool IsNotedGone(const char* Table, const char* Column)
		{
			bool bGone = true;
			AsSystem([&](FEnv& Env)
			{
				for (const Core::FFieldNote& Note : Core::HostEnv(Env["res.partner"])->Store().LoadFieldNotes())
				{
					bGone = (Note.Table == Table && Note.Column == Column) ? Note.bGone : bGone;
				}
			});
			return bGone;
		}
	};
	constexpr const char* AllHeld = "likes tea, Corner, opens late, To the sea";

	void EachOfWhatIsAsked()
	{
		Run("declared by an app: fields and models from its rows are there once the database opens again, with what people put in them; it sees every row and writes none", []
		{
			const FDeclaresWorld World("declaresopens");
			CHECK_EQ(World.Held(), AllHeld);
			GAsked = 0;
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK_EQ(World.Held(), AllHeld);
			CHECK_EQ(GAsked, 1);
			CHECK_EQ(GRows, 4); // those of two companies, and none it wrote itself
			CHECK(!FDeclaresWorld::IsNotedGone("res_partner", "x_note") && !FDeclaresWorld::IsNotedGone("x_trip", "x_name"));
		});

		Run("declared by an app: another app that is installed, upgraded and uninstalled leaves them as they are, and so does one that fails at it", []
		{
			const FDeclaresWorld World("declaresothers");
			std::string Why;
			CHECK(!Install({"tdfails"}, &Why));
			CHECK(::Has(Why, "it does not want to be here"));
			CHECK_EQ(World.Held(), AllHeld);
			CHECK(Host::Upgrade({"tdshop"}, Why = {}));
			CHECK_EQ(World.Held(), AllHeld);
			std::vector<Host::FDeletedRecords> Deleted;
			CHECK(Host::WhatUninstallDeletes("tdshop", Deleted, Why));
			FStrings Named;
			for (const Host::FDeletedRecords& One : Deleted)
			{
				Named.push_back(One.Model);
			}
			CHECK_EQ(Sorted(Named), FStrings({"res.partner.x_shop", "t.dshop"})); // the link to it too, whoever declared it: it leads to no table then
			GAsked = 0;
			CHECK(Host::Uninstall("tdshop", Why));
			CHECK_EQ(GAsked, 1); // once it is gone, as another server is
			CHECK(!FDeclaresWorld::Has("res.partner", "x_shop") && FDeclaresWorld::Has("res.partner", "x_note") && FDeclaresWorld::Has("x_trip", "x_name"));
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env["res.partner"].Browse({World.Contact}).Get("x_note").AsStr(), "likes tea"); });
		});

		Run("declared by an app: a change of apps during which the database goes away leaves the server with the apps it had, and all they declared (661)", []
		{
			if (!OnPostgres())
			{
				Skip("only PostgreSQL can go away");
				return;
			}
			const FDeclaresWorld World("declaresaway");
			const auto Classes = []
			{ return Core::TheRuntime().OwningDatabase().ModelRegistry; };
			const auto Contacts = [&]() -> Core::FModelClass&
			{ return RequirePointed(Classes()->Get(Core::FindPermanentName("res.partner"))); };
			Contacts().OffRecords = {World.Contact};
			const int64_t Number = Classes()->NumberInDatabase();
			const std::string Schema = SchemaOf(World.Storage);
			std::string Why;
			GTakesAway = true;
			const bool bInstalled = Install({"tdaway"}, &Why);
			GTakesAway = false;
			RenameSchema(World.Storage, (Schema + "_away").c_str(), Schema.c_str());
			CHECK(!bInstalled && ::Has(Why, "the database went away"));
			CHECK(Classes()->Get(Core::FindPermanentName("t.daway")) == nullptr && !FDeclaresWorld::Has("res.partner", "t_away"));
			CHECK(!Core::TheRuntime().OwningDatabase().Installed.contains("tdaway"));
			CHECK_EQ(Classes()->NumberInDatabase(), Number);
			CHECK(Contacts().OffRecords == std::vector<st_id>{World.Contact}); // what a switched-off app put there stays out of sight
			Contacts().OffRecords.clear();
			CHECK_EQ(World.Held(), AllHeld);

			CHECK_EQ(Reopen(World.Storage), ""); // the next start sets it up whole
			CHECK_EQ(World.Held(), AllHeld);
			AsSystem([](FEnv& Env)
			{ CHECK_EQ(Base::Search(Env["t.daway"], {}).Get("name").AsStr(), "set up"); });
		});

		Run("declared by an app: they go with it, as is said before; one whose uninstall fails keeps them, and none is asked meanwhile", []
		{
			const FDeclaresWorld World("declaresgoes");
			std::string Why;
			std::vector<Host::FDeletedRecords> Deleted;
			GAsked = 0;
			CHECK(Host::WhatUninstallDeletes("tdeclares", Deleted, Why));
			FStrings Named;
			for (const Host::FDeletedRecords& One : Deleted)
			{
				Named.push_back(One.Model + " " + std::to_string(One.Count));
			}
			CHECK_EQ(Sorted(Named), FStrings({"res.partner.x_note 1", "res.partner.x_shop 1", "t.declared 4", "t.dshop.x_note 1", "x_trip 1"}));
			CHECK(Host::Uninstall("tdeclares", Why));
			CHECK_EQ(GAsked, 0);
			CHECK(!FDeclaresWorld::Has("res.partner", "x_note") && FDeclaresWorld::Has("t.dshop", "name"));
			CHECK(Install({"tdeclares"}, &Why)); // with no row any more
			CHECK(!FDeclaresWorld::Has("res.partner", "x_note") && !FDeclaresWorld::Has("x_trip", "x_name"));
			CHECK_EQ(Reopen(World.Storage), "");
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["t.declared"], Env.Vals({{"model", "res.partner"}, {"name", "x_note"}}));
				Env.Commit();
			});
			CHECK_EQ(Reopen(World.Storage), "");
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env["res.partner"].Browse({World.Contact}).Get("x_note").AsStr(), ""); });
		});
	}

	// Somebody who works here, with no right but what everybody inside has.
	st_id MakeReader()
	{
		st_id Reader = 0;
		AsSystem([&](FEnv& Env)
		{
			Reader = Base::Create(Env["res.users"], Env.Vals({{"name", "Rita"}, {"login", "rita"}, {"group_ids", FValue::Ids({Env.Ref("base.group_user").Id()})}})).Id();
			Env.Commit();
		});
		return Reader;
	}
	// Lets everybody inside read the records of a model.
	void LetRead(const char* Model)
	{
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Row = Base::Search(Env["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}});
			Base::Create(Env["ir.model.access"], Env.Vals({{"name", Model}, {"model_id", Row.Id()}, {"group_id", Env.Ref("base.group_user").Id()}, {"perm_read", true}}));
			Env.Commit();
		});
	}
	void Declare(const char* Model, const char* Name, const char* Kind, const char* Comodel)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Create(Env["t.declared"], Env.Vals({{"model", Model}, {"name", Name}, {"kind", Kind}, {"comodel", Comodel}}));
			Env.Commit();
		});
	}
	// Changes one value in the row that declares this model or field.
	void DeclareOther(const char* Model, const char* Name, const char* What, const char* Value)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Base::Search(Env["t.declared"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}, {.Field = "name", .OperatorCode = ST_EQ, .Value = Name}}), Env.Vals({{What, Value}}));
			Env.Commit();
		});
	}

	void EachOfWhoSeesIt()
	{
		Run("declared by an app: what shows a field of another record shows each reader what they may see there, whoever read it before", []
		{
			const FDeclaresWorld World("declaresshows");
			const st_id Reader = MakeReader();
			Declare("res.partner", "x_shop_name", "shows", "x_shop.name");
			CHECK_EQ(Reopen(World.Storage), "");
			const auto SeenBy = [&]
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(Reader);
				const FEnv Env(Handle.get());
				const FRecordset Ann = Env["res.partner"].Browse({World.Contact});
				const std::string AsSudo(Ann.Sudo().Get("x_shop_name").AsStr());
				const std::string Own(Ann.Get("x_shop_name").AsStr());
				return AsSudo + ", " + Own + ", " + std::string(Ann.Sudo().Get("x_shop_name").AsStr());
			};
			const auto SetOpen = [&](bool bOpen)
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["t.dshop"].Browse({World.Shop}), Env.Vals({{"open", bOpen}}));
					Env.Commit();
				});
			};
			SetOpen(true);
			CHECK_EQ(SeenBy(), "Corner, , Corner"); // no right to shops at all
			LetRead("t.dshop");
			CHECK_EQ(SeenBy(), "Corner, Corner, Corner");
			SetOpen(false); // now a rule keeps the record from them
			CHECK_EQ(SeenBy(), "Corner, , Corner");
		});

		Run("declared by an app: a name another app declares too is not theirs while the first one's values are there", []
		{
			const FDeclaresWorld World("declarestwin");
			std::string Why;
			CHECK(Install({"tdtwin"}, &Why));
			CHECK_EQ(World.Held(), AllHeld);
			CHECK(Host::Uninstall("tdeclares", Why));
			CHECK_EQ(Why, "");
			CHECK(FDeclaresWorld::Has("res.partner", "x_note")); // the other one's now, with nothing in it
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env["res.partner"].Browse({World.Contact}).Get("x_note").AsInt(), 0); });
		});
	}

	void EachOfItsRules()
	{
		Run("declared by an app: a model's record rule holds from the moment the model is there, closes it while its row is missing, and goes when it is declared no more", []
		{
			const FDeclaresWorld World("declaresrules");
			const st_id Reader = MakeReader();
			Declare("x_club", "", "ruled", "open");
			CHECK_EQ(Reopen(World.Storage), "");
			const auto Rules = []
			{
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{ Count = Base::SearchCount(Env["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = "tdeclares"}, {.Field = "name", .OperatorCode = ST_EQ, .Value = "x_open_only"}}); });
				return Count;
			};
			const auto SeenByReader = [&]
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(Reader);
				const FEnv Env(Handle.get());
				return Base::SearchCount(Env["x_club"], FDomain());
			};
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["x_club"], Env.Vals({{"x_name", "Chess"}, {"x_open", true}}));
				Base::Create(Env["x_club"], Env.Vals({{"x_name", "Secret"}}));
				Env.Commit();
			});
			CHECK_ERROR("x_club", SeenByReader()); // nobody but the system, until somebody is given a right to it
			LetRead("x_club");
			CHECK_EQ(Rules(), 1);
			CHECK_EQ(SeenByReader(), 1);
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env.Ref("tdeclares.x_open_only"));
				Env.Commit();
			});
			CHECK_EQ(SeenByReader(), 0);
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK_EQ(SeenByReader(), 1);
			DeclareOther("x_club", "", "comodel", "");
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK_EQ(Rules(), 0);
			CHECK_EQ(SeenByReader(), 2);
		});
	}

	void EachOfTheirValues()
	{
		Run("declared by an app: the records there get a new field's fixed value; one that is back keeps what it held, and fills only what has to have a value", []
		{
			const FDeclaresWorld World("declaresvalues");
			Declare("t.dshop", "x_count", "number", "");
			Declare("t.dshop", "x_must", "needed", "");
			const auto Values = [](const char* Shop)
			{
				std::string Out;
				AsSystem([&](FEnv& Env)
				{
					const FRecordset Found = Base::Search(Env["t.dshop"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Shop}});
					Out = std::to_string(Found.Get("x_count").AsInt()) + " " + std::to_string(Found.Get("x_must").AsInt());
				});
				return Out;
			};
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK_EQ(Values("Corner"), "7 7");
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["t.dshop"].Browse({World.Shop}), Env.Vals({{"x_count", 3}, {"x_must", 4}}));
				Env.Commit();
			});
			GHook = EHook::SaysNothing;
			CHECK_EQ(Reopen(World.Storage), "");
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["t.dshop"], Env.Vals({{"name", "Late"}}));
				Env.Commit();
			});
			GHook = EHook::Says;
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK_EQ(Values("Corner"), "3 4");
			CHECK_EQ(Values("Late"), "0 7");
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK_EQ(Values("Late"), "0 7");
		});

		Run("declared by an app: a field whose place holds values of another kind is left out, they stay, and the operator is told until it fits again", []
		{
			const FDeclaresWorld World("declaresother");
			const auto Told = []
			{
				std::string Words;
				AsSystem([&](FEnv& Env)
				{
					for (const FRecordset&& Notice : Base::Search(Env["ir.notice"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "declared"}}))
					{
						Words += std::string(Notice.Get("name").AsStr()) + "\n";
					}
				});
				return Words;
			};
			CHECK_EQ(Told(), "");
			DeclareOther("t.dshop", "x_note", "kind", "number");
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK(!FDeclaresWorld::Has("t.dshop", "x_note") && FDeclaresWorld::Has("res.partner", "x_note"));
			CHECK(::Has(Told(), "x_note (its place in the database holds values of another kind)"));
			DeclareOther("t.dshop", "x_note", "kind", "");
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK_EQ(World.Held(), AllHeld);
			CHECK_EQ(Told(), "");
		});

		Run("declared by an app: a name whose values are in the database stays with who declared it, also when an app before it says the same name", []
		{
			const std::string Storage = Reopenable("declaresfirst");
			GHook = EHook::Says;
			std::string Why;
			CHECK(Start(Storage, &Why) && Install({"tdtwin"}, &Why));
			st_id Ann = 0;
			AsSystem([&](FEnv& Env)
			{
				Ann = Base::Create(Env["res.partner"], Env.Vals({{"name", "Ann"}, {"x_note", 5}})).Id();
				Env.Commit();
			});
			CHECK(Install({"tdeclares"}, &Why));
			Declare("res.partner", "x_note", "", "");
			CHECK_EQ(Reopen(Storage), "");
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env["res.partner"].Browse({Ann}).Get("x_note").AsInt(), 5); });
		});

		Run("declared by an app: what an app writes as it is installed is there at once; one whose code takes a name in use here is refused", []
		{
			const FDeclaresWorld World("declareswrites");
			std::string Why;
			CHECK(Install({"tdwrites"}, &Why));
			CHECK_EQ(Why, "");
			CHECK(FDeclaresWorld::Has("res.partner", "x_written"));
			CHECK(!Install({"tdtakes"}, &Why));
			CHECK(::Has(Why, "app 'tdtakes' brings 'res.partner.x_note', and this database keeps what was made in it under that name with the app 'tdeclares'"));
			CHECK_EQ(World.Held(), AllHeld);
		});
	}

	// A model that waits for the shop's mixin, with one record: about the twin app's own, with a file, and with a contact's link to it.
	st_id MakeWalk(const FDeclaresWorld& World)
	{
		std::string Why;
		CHECK(Install({"tdtwin"}, &Why));
		AsSystem([&](FEnv& Env)
		{
			Base::Create(Env["t.declared"], Env.Vals({{"model", "x_walk"}, {"kind", "walk"}}));
			Env.Commit();
		});
		CHECK_EQ(Reopen(World.Storage), "");
		st_id Walk = 0;
		AsSystem([&](FEnv& Env)
		{
			const st_id Twin = Base::Create(Env["t.dtwin"], Env.Vals({{"name", "Tim"}})).Id();
			Walk = Base::Create(Env["x_walk"], Env.Vals({{"x_name", "Up the hill"}, {"x_about", "t.dtwin," + std::to_string(Twin)}})).Id();
			Base::Create(Env["ir.attachment"], Env.Vals({{"name", "map.txt"}, {"res_model", "x_walk"}, {"res_id", Walk}}));
			Base::Write(Env["res.partner"].Browse({World.Contact}), Env.Vals({{"x_walk", Walk}}));
			Env.Commit();
		});
		CHECK(Host::Uninstall("tdshop", Why));
		CHECK_EQ(Why, "");
		CHECK(!FDeclaresWorld::Has("x_walk", "x_name") && !FDeclaresWorld::IsNotedGone("res_partner", "name"));
		return Walk;
	}
	int64_t MapsOfWalks()
	{
		int64_t Count = 0;
		AsSystem([&](FEnv& Env)
		{ Count = Base::SearchCount(Env["ir.attachment"], FDomain{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = "x_walk"}}); });
		return Count;
	}

	void EachOfWhatWaitsAsAnotherGoes()
	{
		Run("declared by an app: a model that waits keeps no name of a record that goes meanwhile, and all else", []
		{
			const FDeclaresWorld World("declareswalk");
			const st_id Walk = MakeWalk(World);
			std::string Why;
			CHECK(Host::Uninstall("tdtwin", Why));
			CHECK_EQ(MapsOfWalks(), 1);
			CHECK(Install({"tdshop", "tdtwin"}, &Why));
			AsSystem([&](FEnv& Env)
			{
				const FRecordset There = Env["x_walk"].Browse({Walk});
				CHECK_EQ(There.Get("x_name").AsStr(), "Up the hill");
				CHECK_EQ(There.Get("x_about").AsStr(), "");
			});
		});

		Run("declared by an app: a model that waits goes with the app that declared it, with its files and what is left of links to it", []
		{
			const FDeclaresWorld World("declareswalkgoes");
			MakeWalk(World);
			std::string Why;
			std::vector<Host::FDeletedRecords> Deleted;
			CHECK(Host::WhatUninstallDeletes("tdeclares", Deleted, Why));
			FStrings Named;
			for (const Host::FDeletedRecords& One : Deleted)
			{
				Named.push_back(One.Model + " " + std::to_string(One.Count));
			}
			CHECK_EQ(Sorted(Named), FStrings({"ir.attachment 1", "res.partner.x_note 1", "res.partner.x_walk 1", "t.declared 4", "x_trip 1", "x_walk 1"})); // the row about the shop's own model went with the shop
			CHECK(Host::Uninstall("tdeclares", Why));
			CHECK_EQ(Why, "");
			CHECK_EQ(MapsOfWalks(), 0);
		});
	}

	// The database opened again while the app's function does this; what the server's log says of it.
	std::string OpenedWhile(EHook Hook, const std::string& Storage)
	{
		GHook = Hook;
		const FHeardLog Log;
		CHECK_EQ(Reopen(Storage), "");
		return Log.Text();
	}

	void EachOfWhatWaits()
	{
		Run("declared by an app: when it cannot say what they are the database opens without them, tells why, and lets nothing of them go", []
		{
			const FDeclaresWorld World("declaresfails");
			for (const auto& [Hook, Words] : {std::pair{EHook::Throws, "it lost its place"}, {EHook::AsksBadly, "nothing"}, {EHook::ThrowsOther, "unknown error"}, {EHook::Saves, "saves nothing"}, {EHook::TakesNumber, "takes no number"}})
			{
				const std::string Log = OpenedWhile(Hook, World.Storage);
				CHECK(::Has(Log, "app 'tdeclares': the fields and models made in this database could not be read, and are missing until they can be"));
				CHECK(::Has(Log, Words));
				CHECK(!FDeclaresWorld::Has("res.partner", "x_note") && !FDeclaresWorld::Has("x_trip", "x_name")); // not even the one it had said
				CHECK(!FDeclaresWorld::IsNotedGone("res_partner", "x_note") && !FDeclaresWorld::IsNotedGone("res_partner", "x_shop") && !FDeclaresWorld::IsNotedGone("x_trip", "x_name"));
				std::string Why;
				CHECK(!Host::DeleteKept("tdeclares", "res.partner", "x_note", Why));
				CHECK(!Host::DeleteKept("tdeclares", "x_trip", "", Why));
				std::vector<Host::FKeptData> Kept;
				CHECK(Host::WhatIsKept("tdeclares", Kept, Why = {}) && Kept.empty());
				// Nor does another app that comes and goes meanwhile.
				CHECK(Host::Upgrade({"tdshop"}, Why));
			}
			CHECK_EQ(OpenedWhile(EHook::Says, World.Storage), "");
			CHECK_EQ(World.Held(), AllHeld);
		});

		Run("declared by an app: when it cannot say it as another app is installed, what it said before goes on", []
		{
			const FDeclaresWorld World("declaresgoeson");
			std::string Why;
			CHECK(Host::Uninstall("tdshop", Why));
			GHook = EHook::Throws;
			const FHeardLog Log;
			CHECK(Install({"tdshop"}, &Why));
			CHECK(::Has(Log.Text(), "stay as they were read before"));
			CHECK(FDeclaresWorld::Has("res.partner", "x_note") && FDeclaresWorld::Has("res.partner", "x_shop") && FDeclaresWorld::Has("x_trip", "x_name"));
			GHook = EHook::Says;
		});

		Run("declared by an app: a server that follows another and cannot say what is declared stays behind with the classes it has, and nothing of the database is touched", []
		{
			const FDeclaresWorld World("declaresfollow");
			const std::string Noted = Core::FingerprintOf(Core::TheRuntime().OwningDatabase().Given);
			const int64_t First = ClassesNumberHere();
			const int64_t Second = ChangeClassesElsewhere(Noted);
			std::string Why;
			GHook = EHook::Throws;
			{
				const FHeardLog Log;
				CHECK(!Host::FollowStoredApps(Why));
				CHECK(::Has(Why, "app 'tdeclares'") && ::Has(Why, "could not be read here"));
				CHECK(::Has(Log.Text(), "it lost its place"));
			}
			CHECK(ClassesNumberHere() == First && FDeclaresWorld::Has("res.partner", "x_note") && FDeclaresWorld::Has("x_trip", "x_name"));
			GHook = EHook::Says;
			CHECK(Host::FollowStoredApps(Why = {}));
			CHECK_EQ(Why, "");
			CHECK_EQ(ClassesNumberHere(), Second);
			CHECK_EQ(World.Held(), AllHeld);
			CHECK(!FDeclaresWorld::IsNotedGone("res_partner", "x_note") && !FDeclaresWorld::IsNotedGone("x_trip", "x_name"));

			// One row more than the other server had read: what it noted is not what is declared now.
			AsSystem([](FEnv& Env)
			{
				Base::Create(Env["t.declared"], Env.Vals({{"model", "res.partner"}, {"name", "x_later"}}));
				Env.Commit();
			});
			ChangeClassesElsewhere(Noted);
			CHECK(!Host::FollowStoredApps(Why));
			CHECK(::Has(Why, "are others here"));
			CHECK(ClassesNumberHere() == Second && !FDeclaresWorld::Has("res.partner", "x_later"));
		});

		Run("declared by an app: a link that waits holds what it leads to; one whose row is gone lets go of it, and its values come back with the row", []
		{
			const FDeclaresWorld World("declareswaits");
			const auto Second = [&] { // one more contact with a shop of its own, which is deleted
				st_id Made = 0;
				AsSystem([&](FEnv& Env)
				{
					Made = Base::Create(Env["t.dshop"], Env.Vals({{"name", "Short-lived"}})).Id();
					Env.Commit();
				});
				return Made;
			};
			const st_id Gone = Second();
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["res.partner"], Env.Vals({{"name", "Bob"}, {"x_shop", Gone}}));
				Env.Commit();
			});
			OpenedWhile(EHook::SaysNothing, World.Storage);
			CHECK(!FDeclaresWorld::Has("res.partner", "x_shop"));
			CHECK(FDeclaresWorld::IsNotedGone("res_partner", "x_note") && FDeclaresWorld::IsNotedGone("res_partner", "x_shop") && FDeclaresWorld::IsNotedGone("x_trip", "x_name"));
			std::string Why;
			std::vector<Host::FKeptData> Kept;
			CHECK(Host::WhatIsKept("tdeclares", Kept, Why) && Kept.size() == 4);
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Env["t.dshop"].Browse({Gone})); // nobody could take a link away that nobody sees
				Env.Commit();
			});
			CHECK_EQ(OpenedWhile(EHook::Says, World.Storage), "");
			CHECK_EQ(World.Held(), AllHeld);
			if (!OnPostgres())
			{
				return; // it is the database that lets go of links no class knows, and memory has no such rules
			}
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Base::SearchCount(Env["res.partner"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "Bob"}, {.Field = "x_shop", .OperatorCode = ST_EQ, .Value = false}}), 1); });
		});

		Run("declared by an app: one part that does not fit is left out alone, and the log says which and why", []
		{
			const FDeclaresWorld World("declaresoneout");
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["t.declared"], Env.Vals({{"model", "res.partner"}, {"name", "x_lost"}, {"kind", "link"}, {"comodel", "t.nowhere"}}));
				Base::Create(Env["t.declared"], Env.Vals({{"model", "res.partner"}, {"name", "email"}}));
				Env.Commit();
			});
			const std::string Log = OpenedWhile(EHook::Says, World.Storage);
			CHECK(::Has(Log, "'res.partner.x_lost', made in this database, is left out: ") && ::Has(Log, "'res.partner.email', made in this database, is left out: "));
			CHECK_EQ(World.Held(), AllHeld);
			CHECK(!FDeclaresWorld::Has("res.partner", "x_lost"));
		});

		Run("declared by an app: work that began before the classes were made anew goes on with those it began with", []
		{
			const FDeclaresWorld World("declaresopen");
			const Host::FEnvPtr Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			const FRecordset Ann = Env["res.partner"].Browse({World.Contact});
			CHECK_EQ(Ann.Get("x_note").AsStr(), "likes tea");
			GHook = EHook::SaysNothing;
			std::string Why;
			if (OnPostgres()) // in memory one works at a time
			{
				Env.Commit();
				CHECK(Host::Uninstall("tdshop", Why));
				CHECK(Install({"tdshop"}, &Why));
				CHECK(!FDeclaresWorld::Has("res.partner", "x_note"));
				CHECK_EQ(Ann.Get("x_note").AsStr(), "likes tea"); // its column waits with its values
			}
			GHook = EHook::Says;
		});
	}

	// What a shop counts, and what is worked out from it: "7, 14".
	std::string CountAndSum(const char* Shop)
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{
			const FRecordset Found = Base::Search(Env["t.dshop"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = Shop}});
			Out = std::to_string(Found.Get("x_count").AsInt()) + ", " + std::to_string(Found.Get("x_sum").AsInt());
		});
		return Out;
	}
	void SetCount(const FDeclaresWorld& World, int64_t Count)
	{
		AsSystem([&](FEnv& Env)
		{
			Base::Write(Env["t.dshop"].Browse({World.Shop}), Env.Vals({{"x_count", Count}}));
			Env.Commit();
		});
	}

	void EachOfItsMethods()
	{
		Run("declared by an app: a field its method works out is filled when it is new or has another rule, also when nobody saw it change, and not otherwise", []
		{
			const FDeclaresWorld World("declaressums");
			GTimes = 2;
			Declare("t.dshop", "x_count", "number", "");
			Declare("t.dshop", "x_sum", "sum", "x_count");
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK_EQ(CountAndSum("Corner"), "7, 14");
			SetCount(World, 3);
			CHECK_EQ(CountAndSum("Corner"), "3, 6");
			GTimes = 5;
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK_EQ(CountAndSum("Corner"), "3, 6"); // nobody said that it goes by another rule
			DeclareOther("t.dshop", "x_sum", "rule", "times five");
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK_EQ(CountAndSum("Corner"), "3, 15");
			GTimes = 7;
			OpenedWhile(EHook::Throws, World.Storage); // nobody works anything out meanwhile
			CHECK(!FDeclaresWorld::Has("t.dshop", "x_sum"));
			CHECK_EQ(OpenedWhile(EHook::Says, World.Storage), "");
			CHECK_EQ(CountAndSum("Corner"), "3, 21");
			GTimes = 8;
			OpenedWhile(EHook::SaysNothing, World.Storage);
			CHECK_EQ(OpenedWhile(EHook::Says, World.Storage), "");
			CHECK_EQ(CountAndSum("Corner"), "3, 24");
		});

		Run("declared by an app: a worked-out field people may set keeps what they set while it is away, and is worked out again by another rule", []
		{
			const FDeclaresWorld World("declaresgiven");
			GTimes = 2;
			Declare("t.dshop", "x_count", "number", "");
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["t.declared"], Env.Vals({{"model", "t.dshop"}, {"name", "x_sum"}, {"kind", "sum"}, {"comodel", "x_count"}, {"given", true}}));
				Env.Commit();
			});
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK_EQ(CountAndSum("Corner"), "7, 14");
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["t.dshop"].Browse({World.Shop}), Env.Vals({{"x_sum", 99}}));
				Env.Commit();
			});
			OpenedWhile(EHook::Throws, World.Storage);
			CHECK_EQ(OpenedWhile(EHook::Says, World.Storage), "");
			CHECK_EQ(CountAndSum("Corner"), "7, 99");
			DeclareOther("t.dshop", "x_sum", "rule", "another");
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK_EQ(CountAndSum("Corner"), "7, 14");
		});

		Run("declared by an app: its check refuses what is saved, and its method gives a new record's value", []
		{
			const FDeclaresWorld World("declareschecks");
			Declare("t.dshop", "x_count", "number", "");
			Declare("t.dshop", "", "check", "x_count");
			Declare("t.dshop", "x_start", "start", "");
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK_ERROR("less than nothing", SetCount(World, -1));
			SetCount(World, 0);
			AsSystem([&](FEnv& Env)
			{
				CHECK_EQ(Base::Create(Env["t.dshop"], Env.Vals({{"name", "Late"}})).Get("x_start").AsInt(), 11);
				CHECK_EQ(Env["t.dshop"].Browse({World.Shop}).Get("x_start").AsInt(), 0); // only what is made from now on
			});
		});
	}

	// What an app is told is left out: "model.field: why", each on a line.
	std::string LeftOutTold(const FEnv& Env, const char* App)
	{
		std::string Out;
		for (const FPartLeftOut& One : Env.LeftOutOf(App))
		{
			Out += One.Model + "." + One.Field + ": " + One.Why + "\n";
		}
		return Out;
	}
	std::string LeftOutTold(const char* App)
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{ Out = LeftOutTold(Env, App); });
		return Out;
	}

	void EachOfWhatIsLeftOut()
	{
		Run("left out by the app itself: it is not there, what it holds is never offered nor deleted, and it is back with it", []
		{
			const FDeclaresWorld World("declaresleaves");
			DeclareOther("res.partner", "x_shop", "comodel", "the shop is closed");
			DeclareOther("res.partner", "x_shop", "kind", "out");
			DeclareOther("x_trip", "", "comodel", "no trips now");
			DeclareOther("x_trip", "", "kind", "out");
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK(!FDeclaresWorld::Has("res.partner", "x_shop") && !FDeclaresWorld::Has("x_trip", "x_name") && FDeclaresWorld::Has("res.partner", "x_note"));
			CHECK_EQ(LeftOutTold("tdeclares"), "x_trip.: no trips now\nres.partner.x_shop: the shop is closed\n");
			CHECK_EQ(LeftOutTold("tdshop"), "");
			std::string Why;
			std::vector<Host::FKeptData> Kept;
			CHECK(Host::WhatIsKept("tdeclares", Kept, Why) && Kept.empty());
			CHECK(!Host::DeleteKept("tdeclares", "res.partner", "x_shop", Why));
			CHECK(::Has(Why, "has it again as soon as it fits"));
			CHECK(!Host::DeleteKept("tdeclares", "x_trip", "", Why));
			DeclareOther("res.partner", "x_shop", "kind", "link");
			DeclareOther("res.partner", "x_shop", "comodel", "t.dshop");
			DeclareOther("x_trip", "", "kind", "model");
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK_EQ(World.Held(), AllHeld);
			CHECK_EQ(LeftOutTold("tdeclares"), "");
		});

		Run("left out by the app itself: all that it adds to a model of another app, however often it speaks of it", []
		{
			const FDeclaresWorld World("declaresleavesall");
			Declare("t.dshop", "x_count", "number", "");
			Declare("t.dshop", "", "out", "nothing for shops");
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK(!FDeclaresWorld::Has("t.dshop", "x_note") && !FDeclaresWorld::Has("t.dshop", "x_count") && FDeclaresWorld::Has("res.partner", "x_shop"));
			CHECK_EQ(LeftOutTold("tdeclares"), "t.dshop.: nothing for shops\n");
			std::string Why;
			CHECK(!Host::DeleteKept("tdeclares", "t.dshop", "x_note", Why));
			CHECK(::Has(Why, "has it again as soon as it fits"));
			AsSystem([&](FEnv& Env)
			{
				Base::Unlink(Base::Search(Env["t.declared"], FDomain{{.Field = "kind", .OperatorCode = ST_EQ, .Value = "out"}}));
				Env.Commit();
			});
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK_EQ(World.Held(), AllHeld);
		});

		Run("left out: what waits goes when what it leads to goes, and with the app that declared it, as is said before", []
		{
			const FDeclaresWorld World("declareswaitsgoes");
			DeclareOther("res.partner", "x_shop", "comodel", "the shop is closed");
			DeclareOther("res.partner", "x_shop", "kind", "out");
			DeclareOther("x_trip", "", "comodel", "no trips now");
			DeclareOther("x_trip", "", "kind", "out");
			CHECK_EQ(Reopen(World.Storage), "");
			const auto Named = [](const char* App)
			{
				std::string Why;
				std::vector<Host::FDeletedRecords> Deleted;
				CHECK(Host::WhatUninstallDeletes(App, Deleted, Why));
				FStrings Out;
				for (const Host::FDeletedRecords& One : Deleted)
				{
					Out.push_back(One.Model + " " + std::to_string(One.Count));
				}
				return Sorted(Out);
			};
			CHECK_EQ(Named("tdshop"), FStrings({"res.partner.x_shop 1", "t.dshop 1"}));
			std::string Why;
			CHECK(Host::Uninstall("tdshop", Why));
			CHECK_EQ(Why, "");
			const FStrings Declared = Named("tdeclares");
			CHECK(std::ranges::find(Declared, "x_trip 1") != Declared.end() && std::ranges::find(Declared, "res.partner.x_note 1") != Declared.end());
			CHECK(std::ranges::find(Declared, "res.partner.x_shop 1") == Declared.end()); // it went with the shops it led to
			CHECK(Host::Uninstall("tdeclares", Why));
			CHECK_EQ(Why, "");
			CHECK(FDeclaresWorld::IsNotedGone("x_trip", "x_name"));
		});

		Run("left out: the system and administrators are told what and why, and nobody else", []
		{
			const FDeclaresWorld World("declarestold");
			const st_id Reader = MakeReader();
			Declare("res.partner", "x_lost", "link", "t.nowhere");
			Declare("res.partner", "x_choice", "choices", "l");
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK(FDeclaresWorld::Has("res.partner", "x_choice"));
			CHECK(::Has(LeftOutTold("tdeclares"), "res.partner.x_lost: "));
			{
				const Host::FEnvPtr Handle = Host::NewEnvAs(Reader);
				const FEnv Env(Handle.get());
				CHECK_ERROR("administrators alone", LeftOutTold(Env, "tdeclares"));
				CHECK_EQ(Env["res.partner"].Browse({World.Contact}).Id(), World.Contact); // the refusal is over with that
			}
			DeclareOther("res.partner", "x_choice", "comodel", "l=x"); // would be another choice than was meant
			OpenedWhile(EHook::Says, World.Storage);
			CHECK(::Has(LeftOutTold("tdeclares"), ".: it could not be read"));
		});
	}

	void EachOfItsHandles()
	{
		Run("declaring by hand: what is good until the function returns is refused after it, on another thread, and for anything but models and fields", []
		{
			const std::string Storage = Reopenable("declaresbyhand");
			GHook = EHook::Says;
			std::string Why;
			CHECK(Start(Storage, &Why) && Install({"tdbyhand", "tdtwin"}, &Why)); // two that declare, one after the other
			CHECK(FDeclaresWorld::Has("res.partner", "x_by_hand") && FDeclaresWorld::Has("res.partner", "x_note"));
			const auto Opened = [&](EMisuse Misuse)
			{
				GMisuse = Misuse;
				return OpenedWhile(EHook::Says, Storage);
			};
			CHECK(::Has(Opened(EMisuse::Hook), "models and fields are all an app can declare out of records"));
			CHECK(!FDeclaresWorld::Has("res.partner", "x_by_hand"));
			CHECK(::Has(Opened(EMisuse::OtherModel), "given for something else than what is being defined"));
			CHECK(!FDeclaresWorld::Has("t.dcode", "x_by_hand"));
			CHECK(::Has(Opened(EMisuse::NoReason), "with the reason"));
			const std::string Log = Opened(EMisuse::OnOtherThread);
			CHECK(::Has(Log, "while nobody asked it for one, or on another thread") && !::Has(Log, "could not be read"));
			AsSystem([&](FEnv& Env)
			{
				const auto ByHand = Env.DeclaredField("res.partner", "x_by_hand");
				CHECK(ByHand && ByHand->Type == ST_F_CHAR);
			});

			CHECK(!::Has(Opened(EMisuse::None), "tdbyhand"));
			const FHeardLog After;
			GApi->def_field(GModelKept, Detail::MakePermanentName("x_later"), ST_F_CHAR);
			CHECK(GApi->def_model(GMadeKept, Detail::MakePermanentName("x_later"), 0) == nullptr);
			GApi->def_field(GModelOfCode, Detail::MakePermanentName("x_later"), ST_F_CHAR);
			GApi->def_from_records(nullptr, &DeclareByHand);
			CHECK_EQ(std::ranges::count(After.Text(), '\n'), 4);
			CHECK_EQ(Reopen(Storage), "");
			CHECK(!FDeclaresWorld::Has("res.partner", "x_later") && !FDeclaresWorld::Has("t.dcode", "x_later") && FDeclaresWorld::Has("res.partner", "x_by_hand"));
		});
	}

	// All that says which classes the database has: its columns, the notes of the fields, the apps and the number.
	std::string WhatIsStored()
	{
		Core::IStore& Store = Core::TheRuntime().OwningDatabase().Connections.LiveSchema();
		std::string Out = std::to_string(Store.ClassesNumberNow());
		for (const std::string& App : Sorted(Store.LoadApps()))
		{
			Out += " " + App;
		}
		for (const auto& [Table, Columns] : Store.ColumnSorts())
		{
			for (const auto& [Column, Sort] : Columns)
			{
				Out += "\n" + Table + "." + Column;
			}
		}
		for (const Core::FFieldNote& Note : Store.LoadFieldNotes())
		{
			Out += "\n" + Note.Table + "." + Note.Column + " of " + Note.App + (Note.bGone ? ", gone" : "");
		}
		return Out;
	}

	void EachOfWhatIsMadeWithin()
	{
		Run("declared by an app: classes made within one open transaction are gone with it, and everybody's once it is saved; nothing else is begun on its thread meanwhile", []
		{
			const FDeclaresWorld World("declareswithin");
			Core::FRuntime& Runtime = Core::TheRuntime();
			Core::FDatabase& Database = Runtime.OwningDatabase();
			const std::shared_ptr<Core::FRegistry> Classes = Database.ModelRegistry;
			const std::string Stored = WhatIsStored();
			const auto Change = [&](bool bKeep)
			{
				const std::scoped_lock<std::timed_mutex> Mine(Runtime.ClassesChange);
				const Core::FAppsTurn Turn(Database.Connections);
				const Core::FClassesAlone Alone;
				const auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				Core::FEnv& Around = *Core::Owner(Handle.get());
				Base::Create(Env["t.declared"], Env.Vals({{"model", "res.partner"}, {"name", "x_extra"}}));
				Core::FMadeClasses Made = Database.MakeClassesWithin(Around, Database.Installed);
				CHECK(RequirePointed(Made.Registry->Get(Core::FindPermanentName("res.partner"))).FieldNamed(Core::FindPermanentName("x_extra")) != nullptr);
				CHECK(!FDeclaresWorld::Has("res.partner", "x_extra"));
				Core::RenewFieldNotes(Around.Store(), *Made.Registry, {}, Database.NotAllThere());
				const int64_t Number = Around.Store().NewClassesNumber(Core::FingerprintOf(Made.Given));
				const auto Beside = Host::NewEnv();
				CHECK_ERROR("nothing else is begun beside it", Base::Search(FEnv(Beside.get())["res.partner"], {}));
				if (bKeep)
				{
					Core::FReadyClasses Ready = Core::FDatabase::PrepareToTake(std::move(Made), Database.Installed);
					Core::SaveChangeOfApps(Turn, Around, *Ready.Registry, Number);
					Database.TakeClasses(Ready);
				}
				else
				{
					Env.Rollback();
				}
				Database.ForgetPlans();
			};
			{ // work that goes on is not waited for without an end, and the same may be tried again
				const auto Working = Host::NewEnv();
				const FEnv Other(Working.get());
				Base::Search(Other["res.partner"], {});
				Core::GClassesAlonePatienceMs = 50;
				const Core::FClassesAlone Alone;
				const auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK_ERROR("are in use by work that takes long", Base::Search(Env["res.partner"], {}));
				Other.Rollback();
				CHECK(!Base::Search(Env["res.partner"], {}).IsEmpty());
				Core::GClassesAlonePatienceMs = 5000;
			}
			Change(false);
			CHECK(Database.ModelRegistry == Classes);
			CHECK_EQ(WhatIsStored(), Stored);
			CHECK_EQ(World.Held(), AllHeld);

			Change(true);
			CHECK(FDeclaresWorld::Has("res.partner", "x_extra"));
			CHECK(!FDeclaresWorld::IsNotedGone("res_partner", "x_extra"));
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["res.partner"].Browse({World.Contact}), Env.Vals({{"x_extra", "new"}}));
				Env.Commit();
			});
			CHECK_EQ(World.Held(), AllHeld);
			CHECK_EQ(Reopen(World.Storage), "");
			CHECK_EQ(World.Held(), AllHeld);
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Env["res.partner"].Browse({World.Contact}).Get("x_extra").AsStr(), "new"); });
		});
	}

	void MountingDeclareHooksTestsEach()
	{
		EachOfWhatIsMadeWithin();
		EachOfWhatIsAsked();
		EachOfWhoSeesIt();
		EachOfItsRules();
		EachOfTheirValues();
		EachOfWhatWaitsAsAnotherGoes();
		EachOfWhatWaits();
		EachOfItsMethods();
		EachOfWhatIsLeftOut();
		EachOfItsHandles();
	}
} // namespace

extern const FArea MountingDeclareHooksTests;
constinit const FArea MountingDeclareHooksTests("declared by apps", {&AppTdeclares, &AppTdshop, &AppTdwrites, &AppTdtakes, &AppTdfails, &AppTdaway, &AppTdtwin, &AppTdbyhand}, MountingDeclareHooksTestsEach);
