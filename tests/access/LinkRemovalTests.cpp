// What a user takes out of a list: only what they may see of it. A link to a record kept from them stays, however it is
// asked for, and the answer is the one for a number no record has (problem 448). The same for every model there is, a role
// at a time, is in tests/whole/RoleSightTests.cpp.
#include "worlds/LoginWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "records/Environment.h"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <initializer_list>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace Strata;

namespace
{
	constexpr TMethod<void()> CountAllLines{"_t_count_all_lines"};
} // namespace
// Boxes that hold things, a list each side of one link, and lines of their own. Each is seen by whom it is of, or by all when
// it is nobody's; a thing of a company also only by who works there. `all_lines` counts whoever's lines, as code may. A tag is
// of a model that hides none of its records from whoever may read any, and has none archived.
STRATA_STATIC_APP(AppTbond, "tbond", "1.0", "sale")
{
	const FDomain Own = FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "user_id", .OperatorCode = ST_EQ, .Value = Strata::UserId}};
	App.Model("t.bond.box")
		.Field("name", Char())
		.Field("user_id", Many2one("res.users"))
		.Field("thing_ids", Many2many("t.bond.thing").Relation("t_bond_rel", "box_id", "thing_id"))
		.Field("tag_ids", Many2many("t.bond.tag"))
		.Field("line_ids", One2many("t.bond.line", "box_id"))
		.Field("all_lines", Integer().Compute(CountAllLines).Depends({"line_ids"}))
		.Method(CountAllLines, [](TCall<void()>& Self)
	{
		for (uint32_t At = 0; At < Self.Num(); ++At)
		{
			Self[At].Set("all_lines", NumberAs<int64_t>(Self[At].Sudo().Related("line_ids").Num()));
		}
	}).Rule("own_box", NSLOCTEXT("TBond", "OwnBox", "The user's own boxes, and nobody's"), Own, EPerm::All, true);
	App.Model("t.bond.tag").Field("name", Char());
	App.Model("t.bond.thing")
		.Field("name", Char())
		.Field("active", Boolean().Default(true))
		.Field("user_id", Many2one("res.users"))
		.Field("company_id", Many2one("res.company"))
		.Field("box_ids", Many2many("t.bond.box").Relation("t_bond_rel", "thing_id", "box_id"))
		.Rule("own_thing", NSLOCTEXT("TBond", "OwnThing", "The user's own things, and nobody's"), Own, EPerm::All, true)
		.Rule("company_thing", NSLOCTEXT("TBond", "CompanyThing", "Things of the user's companies, or of none"), FDomain{{.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "company_id", .OperatorCode = ST_IN, .Value = Strata::UserCompanies}}, EPerm::All, true);
	App.Model("t.bond.line")
		.Field("name", Char())
		.Field("box_id", Many2one("t.bond.box"))
		.Field("user_id", Many2one("res.users"))
		.Field("fixed", Boolean())
		.Rule("own_line", NSLOCTEXT("TBond", "OwnLine", "The user's own lines, and nobody's"), Own, EPerm::Read, true)
		.Rule("loose_line", NSLOCTEXT("TBond", "LooseLine", "Lines that are not fixed"), FDomain{{.Field = "fixed", .OperatorCode = ST_NE, .Value = true}}, EPerm::Write, true);
}

namespace
{
	constexpr st_id Nothing = 987654321; // a number no record has

	struct FBondWorld : FLoginWorld
	{
		st_id Box = 0, HiddenBox = 0;
		st_id Mine = 0, Shared = 0, Put = 0;           // seen by sal; the last archived
		st_id Theirs = 0, Elsewhere = 0, TheirPut = 0; // not: sam's, another company's, sam's archived one
		st_id Line = 0, FixedLine = 0, HiddenLine = 0; // sal may not change the second, nor see the third
		st_id Red = 0, Blue = 0;                       // tags; the box has the first
		st_id Clerk = 0;                               // sees boxes, and no thing or line at all
		Server::FHeaders AsSal{};

		FBondWorld() noexcept(false) : FLoginWorld(true, {"sale", "tbond"})
		{
			AsSystem([&](FEnv& Env)
			{
				const st_id Salesman = Env.Ref("sale.group_sale_salesman").Id();
				const st_id Everyone = Env.Ref("base.group_user").Id();
				const auto Allow = [&](const char* Model, st_id Role)
				{
					Base::Create(Env["ir.model.access"], Env.Vals({{"name", Model}, {"model_id", FValue::Ref(Env.Ref(Model).Id())}, {"group_id", FValue::Ref(Role)}, {"perm_read", true}, {"perm_write", true}, {"perm_create", true}, {"perm_unlink", true}}));
				};
				Allow("tbond.model_t_bond_box", Everyone);
				Allow("tbond.model_t_bond_thing", Salesman);
				Allow("tbond.model_t_bond_line", Salesman);
				Allow("tbond.model_t_bond_tag", Salesman);
				Clerk = Base::Create(Env["res.users"], Env.Vals({{"name", "clerk"}, {"login", "clerk"}, {"group_ids", FValue::Ids({Everyone})}})).Id();
				const FValue South = FValue::Ref(Base::Create(Env["res.company"], Env.Vals({{"name", "South"}, {"currency_id", FValue::Ref(Env.Ref("base.USD").Id())}})).Id());
				const FValue OfSam = FValue::Ref(Sam);
				const auto Thing = [&](const char* Name, FValue User, FValue In, bool bActive)
				{
					return Base::Create(Env["t.bond.thing"], Env.Vals({{"name", Name}, {"user_id", User}, {"company_id", In}, {"active", bActive}})).Id();
				};
				Mine = Thing("mine", FValue::Ref(Sal), FValue(), true);
				Shared = Thing("shared", FValue(), FValue(), true);
				Put = Thing("put away", FValue::Ref(Sal), FValue(), false);
				Theirs = Thing("theirs", OfSam, FValue(), true);
				Elsewhere = Thing("elsewhere", FValue(), South, true);
				TheirPut = Thing("theirs, put away", OfSam, FValue(), false);
				Red = Base::Create(Env["t.bond.tag"], Env.Vals({{"name", "red"}})).Id();
				Blue = Base::Create(Env["t.bond.tag"], Env.Vals({{"name", "blue"}})).Id();
				Box = Base::Create(Env["t.bond.box"], Env.Vals({{"name", "box"}, {"thing_ids", FValue::Ids(AllThings())}, {"tag_ids", FValue::Ids({Red})}})).Id();
				HiddenBox = Base::Create(Env["t.bond.box"], Env.Vals({{"name", "sam's box"}, {"user_id", OfSam}, {"thing_ids", FValue::Ids({Mine})}})).Id();
				const auto NewLine = [&](const char* Name, FValue User, bool bFixed)
				{
					return Base::Create(Env["t.bond.line"], Env.Vals({{"name", Name}, {"box_id", FValue::Ref(Box)}, {"user_id", User}, {"fixed", bFixed}})).Id();
				};
				Line = NewLine("line", FValue(), false);
				FixedLine = NewLine("fixed", FValue(), true);
				HiddenLine = NewLine("hidden", OfSam, false);
				Env.Commit();
			});
			AsSal = LogIn("sal", SalPw);
		}
		FBondWorld(const FBondWorld&) = delete;
		FBondWorld& operator=(const FBondWorld&) = delete;
		FBondWorld(FBondWorld&&) = delete;
		FBondWorld& operator=(FBondWorld&&) = delete;
		~FBondWorld() = default;
		[[nodiscard]] std::vector<st_id> AllThings() const
		{
			return {Mine, Shared, Put, Theirs, Elsewhere, TheirPut};
		}

		// Everything a list holds, whoever may see it.
		static std::set<st_id> Held(const char* Model, st_id Id, const char* List)
		{
			std::set<st_id> Out;
			AsSystem([&](FEnv& Env)
			{
				const FContextScope All = Env.WithContext({{"active_test", false}});
				const std::vector<st_id> Ids = Env[Model].Browse({Id}).Related(List).Ids();
				Out.insert(Ids.begin(), Ids.end());
			});
			return Out;
		}
		[[nodiscard]] std::set<st_id> Things() const
		{
			return Held("t.bond.box", Box, "thing_ids");
		}
		[[nodiscard]] std::set<st_id> Tags() const
		{
			return Held("t.bond.box", Box, "tag_ids");
		}
		[[nodiscard]] std::set<st_id> Lines() const
		{
			return Held("t.bond.box", Box, "line_ids");
		}
		// Puts every thing and line back.
		void Refill() const
		{
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["t.bond.box"].Browse({Box}), Env.Vals({{"thing_ids", FValue::Ids(AllThings())}}));
				Base::Write(Env["t.bond.line"].Browse({Line, FixedLine, HiddenLine}), Env.Vals({{"box_id", FValue::Ref(Box)}}));
				Env.Commit();
			});
		}
		FRemote Write(const char* List, const FJsonDoc& Value) const
		{
			return On(AsSal, "t.bond.box", "write", {{"ids", {Box}}, {"values", {{List, Value}}}});
		}
		// Writes what `Values` gives to the box, in code that works for `User`, under sudo when asked.
		using FMakeValues = std::function<FVals(FEnv&)>;
		void WriteAs(st_id User, const FMakeValues& Values, bool bSudo = false) const
		{
			const Host::FEnvPtr Handle = Host::NewEnvAs(User);
			FEnv Env(Handle.get());
			const FRecordset One = Env["t.bond.box"].Browse({Box});
			Base::Write(bSudo ? One.Sudo() : One, Values(Env));
			Env.Commit();
		}

		// What sal's write is answered with when somebody else has written the same box, `Earlier`, and saves it only once sal
		// waits for them. PostgreSQL only.
		FRemote WriteAfter(const FMakeValues& Earlier, const char* List, const FJsonDoc& Value) const
		{
			const Host::FEnvPtr Handle = Host::NewEnv();
			FEnv Env(Handle.get());
			Base::Write(Env["t.bond.box"].Browse({Box}), Earlier(Env));
			FRemote Got{};
			std::thread Writes([&]
			{ Got = Guarded([&]
			  { return Write(List, Value); }); });
			const bool bWaited = Becomes([&]
			{ return SomeoneWaitsForALock(Program().Opened); });
			Env.Commit();
			Writes.join();
			CHECK(bWaited);
			return Got;
		}
		// What `Asks` was answered with, in a thread of its own; status 0 when it threw, which would end the program there.
		static FRemote Guarded(const std::function<FRemote()>& Asks)
		{
			try
			{
				return Asks();
			}
			catch (const std::exception& Exception)
			{
				return {.Status = 0, .Body = Exception.what()};
			}
		}
	};

	// The ways to name one record to take out of a list.
	std::vector<FJsonDoc> WaysOut(st_id Id)
	{
		return {FJsonDoc::object({{"remove", FJsonDoc::array({Id})}}), FJsonDoc::array({FJsonDoc::array({3, Id})}), FJsonDoc::array({FJsonDoc::array({3, Id, 0})})};
	}
	std::string Answer(const FRemote& Got)
	{
		return std::to_string(Got.Status) + " " + Got.Body.dump();
	}

	void ManyToManyTests()
	{
		Run("links: a user takes out of a list only what they may see; the rest stays, and is answered for as if it were not there", []
		{
			const FBondWorld World;
			const std::vector<st_id> Every = World.AllThings();
			const std::set<st_id> All(Every.begin(), Every.end());
			for (size_t Way = 0; Way < WaysOut(Nothing).size(); ++Way)
			{
				const FRemote None = World.Write("thing_ids", WaysOut(Nothing).at(Way));
				CHECK_EQ(None.Status, 200);
				for (const st_id Kept : {World.Theirs, World.Elsewhere, World.TheirPut})
				{
					CHECK_EQ(Answer(World.Write("thing_ids", WaysOut(Kept).at(Way))), Answer(None));
					CHECK(World.Things() == All);
				}
				for (const st_id Seen : {World.Mine, World.Shared, World.Put}) // the archived one too: it is theirs to see, and was named
				{
					std::set<st_id> Rest = All;
					Rest.erase(Seen);
					CHECK_EQ(Answer(World.Write("thing_ids", WaysOut(Seen).at(Way))), Answer(None));
					CHECK(World.Things() == Rest);
					World.Refill();
				}
			}
			// Named together with what they may see: that goes, and only that.
			CHECK_EQ(World.Write("thing_ids", {{"remove", {World.Theirs, World.Mine, Nothing, World.Elsewhere}}}).Status, 200);
			CHECK(World.Things() == (std::set<st_id>{World.Shared, World.Put, World.Theirs, World.Elsewhere, World.TheirPut}));
			World.Refill();
			// Emptied, or made another list: what they are shown goes. The archived one stays with the hidden ones: it was not named.
			const std::set<st_id> Unshown{World.Put, World.Theirs, World.Elsewhere, World.TheirPut};
			for (const FJsonDoc& Empty : {FJsonDoc(nullptr), FJsonDoc::array(), FJsonDoc::array({FJsonDoc::array({5})}), FJsonDoc::array({FJsonDoc::array({6, 0, FJsonDoc::array()})})})
			{
				CHECK_EQ(World.Write("thing_ids", Empty).Status, 200);
				CHECK(World.Things() == Unshown);
				World.Refill();
			}
			// To delete a record names it as its own delete does: refused, in the words for one that is not there.
			const FRemote NotThere = World.Write("thing_ids", FJsonDoc::array({FJsonDoc::array({2, Nothing})}));
			const FRemote Kept = World.Write("thing_ids", FJsonDoc::array({FJsonDoc::array({2, World.Theirs})}));
			std::string Said = Answer(Kept);
			const std::string Number = std::to_string(World.Theirs);
			Said.replace(Said.find("(" + Number + ")") + 1, Number.size(), std::to_string(Nothing));
			CHECK_EQ(Said, Answer(NotThere));
			CHECK(NotThere.Status == 403 && World.Things() == All);
		});

		Run("links: a new list waits for whoever has written the record, and replaces what the user is shown of what they left", []
		{
			if (!OnPostgres())
			{
				Skip("memory has no lock that tells of who waits for it");
				return;
			}
			const FBondWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["t.bond.box"].Browse({World.Box}), Env.Vals({{"thing_ids", FCommand::List({FCommand::Unlink(World.Shared), FCommand::Unlink(World.Elsewhere)})}}));
				Env.Commit();
			});
			const auto Only = [](st_id Id)
			{ return FJsonDoc::array({FJsonDoc::array({6, 0, FJsonDoc::array({Id})})}); };
			// Somebody has linked a thing the user may see and one they may not.
			const FRemote Things = World.WriteAfter([&](FEnv& Env)
			{ return Env.Vals({{"thing_ids", FCommand::List({FCommand::Link(World.Elsewhere), FCommand::Link(World.Shared)})}}); }, "thing_ids", Only(World.Mine));
			CHECK_EQ(Things.Status, 200);
			CHECK(World.Things() == (std::set<st_id>{World.Mine, World.Put, World.Theirs, World.TheirPut, World.Elsewhere})); // the later list wins over what its writer sees
			// Where nothing can be hidden: two new lists do not end as one of both.
			const FRemote Tags = World.WriteAfter([&](FEnv& Env)
			{ return Env.Vals({{"tag_ids", FValue::Ids({World.Red, World.Blue})}}); }, "tag_ids", Only(World.Red));
			CHECK_EQ(Tags.Status, 200);
			CHECK(World.Tags() == std::set<st_id>{World.Red});
		});

		Run("links: a hidden record that is linked from its own side while a user replaces the list stays linked", []
		{
			if (!OnPostgres())
			{
				Skip("memory has no table lock to stop between two statements");
				return;
			}
			const FBondWorld World;
			AsSystem([&](FEnv& Env)
			{
				Base::Write(Env["t.bond.box"].Browse({World.Box}), Env.Vals({{"thing_ids", FCommand::List({FCommand::Unlink(World.Elsewhere)})}}));
				Env.Commit();
			});
			// Somebody keeps the table of the links from being written, though not from being read: the user has read the list and is
			// about to take out of it when the link comes. Whoever writes links from the other side does not keep the box.
			const char* const Turn = "strata links test";
			auto Holds = Host::NewEnv();
			Core::Owner(Holds.get())->Store().LockKey(Turn);
			std::thread Links([&]
			{
				RunByHand(Program().Opened, "SELECT set_config('application_name', 'strata:' || current_schema(), false); BEGIN; LOCK TABLE t_bond_rel IN SHARE ROW EXCLUSIVE MODE;"
				                            "SELECT pg_advisory_xact_lock(hashtextextended(concat_ws(chr(31), current_schema(), '" +
				                                std::string(Turn) + "'), 0));"
				                                                    "INSERT INTO t_bond_rel (box_id, thing_id) VALUES (" +
				                                std::to_string(World.Box) + ", " + std::to_string(World.Elsewhere) + "); COMMIT");
			});
			const auto Wait = [](int Count)
			{ return Becomes([&]
			  { return HowManyWaitForALock(Program().Opened) >= Count; }); };
			const bool bLocked = Wait(1);
			FRemote Got{};
			std::thread Replaces([&]
			{ Got = FBondWorld::Guarded([&]
			  { return World.Write("thing_ids", FJsonDoc::array({FJsonDoc::array({6, 0, FJsonDoc::array({World.Mine})})})); }); });
			const bool bBothWait = Wait(2);
			Holds.reset();
			Links.join();
			Replaces.join();
			CHECK(bLocked && bBothWait);
			CHECK_EQ(Got.Status, 200);
			CHECK(World.Things() == (std::set<st_id>{World.Mine, World.Put, World.Theirs, World.TheirPut, World.Elsewhere})); // the shared one is gone, so it did take out
		});

		Run("links: whoever changes a list keeps its record first, whichever way it is changed", []
		{
			const FBondWorld World;
			const auto IsKept = [&](const FValue& List)
			{
				const Host::FEnvPtr Writes = Host::NewEnv();
				const Host::FEnvPtr Looks = Host::NewEnv();
				const FEnv Writer(Writes.get());
				const FEnv Other(Looks.get());
				const auto IsFree = [&]
				{ return !Other["t.bond.box"].TakeFree(FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = World.Box}}).IsEmpty(); };
				const bool bBefore = IsFree();
				Other.Rollback();
				Base::Write(Writer["t.bond.box"].Browse({World.Box}), Writer.Vals({{"tag_ids", List}}));
				return bBefore && !IsFree();
			};
			CHECK(IsKept(FValue::Ids(&World.Blue, 1, ST_IDS_ADD)));
			CHECK(IsKept(FValue::Ids(&World.Red, 1, ST_IDS_REMOVE)));
			CHECK(IsKept(FValue::Ids({World.Blue})));
			CHECK(IsKept(FValue()));
			CHECK(World.Tags() == std::set<st_id>{World.Red}); // none of them saved
		});

		Run("links: the lists of a new record are what its commands come to, the later over the earlier", []
		{
			const FBondWorld World;
			const auto Made = [&](const FJsonDoc& Commands)
			{
				const FRemote Got = On(World.AsSal, "t.bond.box", "create", {{"values", {{"name", "new"}, {"thing_ids", Commands}}}});
				CHECK_EQ(Got.Status, 200);
				return FBondWorld::Held("t.bond.box", Got.Body["id"].get<st_id>(), "thing_ids");
			};
			const FJsonDoc Mine = FJsonDoc::array({6, 0, {World.Mine}});
			const FJsonDoc Shared = FJsonDoc::array({4, World.Shared});
			CHECK(Made(FJsonDoc::array({Mine})) == std::set<st_id>{World.Mine});
			CHECK(Made(FJsonDoc::array({Mine, Shared})) == (std::set<st_id>{World.Mine, World.Shared}));
			CHECK(Made(FJsonDoc::array({Shared, Mine})) == std::set<st_id>{World.Mine});
		});

		Run("links: the other side of a list keeps a hidden record's link as well, and both sides say the same after", []
		{
			const FBondWorld World;
			const auto Boxes = [&]
			{ return FBondWorld::Held("t.bond.thing", World.Mine, "box_ids"); };
			for (const FJsonDoc& Way : WaysOut(World.HiddenBox))
			{
				CHECK_EQ(On(World.AsSal, "t.bond.thing", "write", {{"ids", {World.Mine}}, {"values", {{"box_ids", Way}}}}).Status, 200);
				CHECK(Boxes() == (std::set<st_id>{World.Box, World.HiddenBox}));
			}
			const Host::FEnvPtr Handle = Host::NewEnvAs(World.Sal);
			const FEnv Env(Handle.get());
			const FRecordset Mine = Env["t.bond.thing"].Browse({World.Mine});
			const FRecordset Box = Env["t.bond.box"].Browse({World.Box, World.HiddenBox});
			CHECK(Mine.Sudo().Related("box_ids").Num() == 2 && Box.Sudo().Related("thing_ids").Num() == 4); // read before, so that both lists are known
			Base::Write(Mine, Env.Vals({{"box_ids", FValue::Unlink(Box)}}));
			CHECK(Mine.Sudo().Related("box_ids").Ids() == std::vector<st_id>({World.HiddenBox}));
			CHECK_EQ(Box.Browse({World.HiddenBox}).Sudo().Related("thing_ids").Num(), 1U);
			CHECK_EQ(Box.Browse({World.Box}).Sudo().Related("thing_ids").Num(), 3U);
		});

		Run("links: code that works for a user takes out what the user could; under sudo, or as the system, everything", []
		{
			const FBondWorld World;
			const std::vector<st_id> Every = World.AllThings();
			const std::set<st_id> All(Every.begin(), Every.end());
			const std::set<st_id> Hidden{World.Theirs, World.Elsewhere, World.TheirPut};
			const FBondWorld::FMakeValues Remove = [&](FEnv& Env)
			{ return Env.Vals({{"thing_ids", FValue::Ids(Every.data(), NumberAs<uint32_t>(Every.size()), ST_IDS_REMOVE)}}); };
			const FBondWorld::FMakeValues Commands = [&](FEnv& Env)
			{ return Env.Vals({{"thing_ids", FCommand::List({FCommand::Unlink(World.Mine), FCommand::Unlink(World.Shared), FCommand::Unlink(World.Put), FCommand::Unlink(World.Theirs), FCommand::Unlink(World.Elsewhere), FCommand::Unlink(World.TheirPut)})}}); };
			for (const FBondWorld::FMakeValues& Way : {Remove, Commands})
			{
				World.WriteAs(World.Sal, Way);
				CHECK(World.Things() == Hidden);
				World.WriteAs(World.Sal, Way, true);
				CHECK(World.Things().empty());
				World.Refill();
				AsSystem([&](FEnv& Env)
				{
					Base::Write(Env["t.bond.box"].Browse({World.Box}), Way(Env));
					Env.Commit();
				});
				CHECK(World.Things().empty());
				World.Refill();
			}
			// Somebody who may read no thing at all takes out none, by name or by emptying the list; nor any line.
			World.WriteAs(World.Clerk, [](FEnv& Env)
			{ return Env.Vals({{"thing_ids", FValue()}, {"line_ids", FValue()}}); });
			World.WriteAs(World.Clerk, [](FEnv& Env)
			{ return Env.Vals({{"thing_ids", FCommand::List({FCommand::Clear()})}, {"line_ids", FCommand::List({FCommand::Clear()})}}); });
			World.WriteAs(World.Clerk, Remove);
			World.WriteAs(World.Clerk, [&](FEnv& Env)
			{ return Env.Vals({{"line_ids", FValue::Ids(&World.Line, 1, ST_IDS_REMOVE)}}); });
			CHECK(World.Things() == All);
			CHECK_EQ(World.Lines().size(), size_t{3});
			// The same where the model itself hides nothing: that they may read none of it is enough. A new list only adds to it.
			for (const FBondWorld::FMakeValues& Way : std::initializer_list<FBondWorld::FMakeValues>{
					 [](FEnv& Env)
			{ return Env.Vals({{"tag_ids", FValue()}}); },
					 [](FEnv& Env)
			{ return Env.Vals({{"tag_ids", FCommand::List({FCommand::Clear()})}}); },
					 [](FEnv& Env)
			{ return Env.Vals({{"tag_ids", FCommand::List({FCommand::Set({})})}}); },
					 [&](FEnv& Env)
			{ return Env.Vals({{"tag_ids", FValue::Ids(&World.Red, 1, ST_IDS_REMOVE)}}); }})
			{
				World.WriteAs(World.Clerk, Way);
				CHECK(World.Tags() == std::set<st_id>{World.Red});
			}
			World.WriteAs(World.Sal, [&](FEnv& Env)
			{ return Env.Vals({{"tag_ids", FValue::Ids({World.Blue})}}); });
			CHECK(World.Tags() == std::set<st_id>{World.Blue});
		});
	}

	void OneToManyTests()
	{
		Run("links: a line kept from a user stays under its record, and a line they may see goes by its own rules", []
		{
			const FBondWorld World;
			const std::set<st_id> All{World.Line, World.FixedLine, World.HiddenLine};
			for (size_t Way = 0; Way < WaysOut(Nothing).size(); ++Way)
			{
				const FRemote None = World.Write("line_ids", WaysOut(Nothing).at(Way));
				CHECK_EQ(None.Status, 200);
				CHECK_EQ(Answer(World.Write("line_ids", WaysOut(World.HiddenLine).at(Way))), Answer(None));
				CHECK(World.Lines() == All);
				CHECK_EQ(World.Write("line_ids", WaysOut(World.FixedLine).at(Way)).Status, 403); // seen, and not theirs to change
				CHECK(World.Lines() == All);
				CHECK_EQ(World.Write("line_ids", WaysOut(World.Line).at(Way)).Status, 200);
				CHECK(World.Lines() == (std::set<st_id>{World.FixedLine, World.HiddenLine}));
				World.Refill();
			}
			World.WriteAs(World.Sal, [&](FEnv& Env)
			{ return Env.Vals({{"line_ids", FValue::Ids(&World.HiddenLine, 1, ST_IDS_REMOVE)}}); }, true);
			CHECK(World.Lines() == (std::set<st_id>{World.Line, World.FixedLine}));
		});

		Run("links: a form being filled in tells nothing of a hidden record that is taken out of a list", []
		{
			const FBondWorld World;
			const auto Typed = [&](const char* List, const FJsonDoc& Way)
			{ return Answer(On(World.AsSal, "t.bond.box", "onchange", {{"id", World.Box}, {"values", {{List, Way}}}, {"field", List}})); };
			for (size_t Way = 0; Way < WaysOut(Nothing).size(); ++Way)
			{
				const std::string None = Typed("line_ids", WaysOut(Nothing).at(Way));
				CHECK(None.starts_with("200 "));
				CHECK_EQ(Typed("line_ids", WaysOut(World.HiddenLine).at(Way)), None); // all_lines counts it either way
				CHECK(Typed("line_ids", WaysOut(World.Line).at(Way)) != None);
				CHECK_EQ(Typed("thing_ids", WaysOut(World.Theirs).at(Way)), Typed("thing_ids", WaysOut(Nothing).at(Way)));
			}
		});
	}

	void AccessLinkRemovalTestsEach()
	{
		ManyToManyTests();
		OneToManyTests();
	}
} // namespace

extern const FArea AccessLinkRemovalTests;
constinit const FArea AccessLinkRemovalTests("link_removal", {&AppTbond}, AccessLinkRemovalTestsEach);
