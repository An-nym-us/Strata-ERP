// The tables that hold many2many links: their column names, and one kept from an app that left.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "storage/Store.h"

#include <memory>
#include <string>

using namespace Strata;

// Relation tables with the columns named, as Odoo's res_groups_users_rel (gid, uid): both
// sides of one table, and a model linked to itself.
STRATA_STATIC_APP(AppTcols, "tcols", "1.0", "")
{
	App.Model("t.club")
		.Field("name", Char())
		.Field("member_ids", Many2many("t.person").Relation("t_club_person_rel", "cid", "pid"));
	App.Model("t.person")
		.Field("name", Char())
		.Field("club_ids", Many2many("t.club").Relation("t_club_person_rel", "pid", "cid"))
		.Field("mentor_ids", Many2many("t.person").Relation("t_person_mentor_rel", "pupil", "mentor"))
		.Field("pupil_ids", Many2many("t.person").Relation("t_person_mentor_rel", "mentor", "pupil"));
}
STRATA_STATIC_APP(AppTcolsbad1, "tcolsbad1", "1.0", "")
{
	App.Model("t.club").Field("member_ids", Many2many("t.club").Relation("t_club_self_rel", "cid", "cid"));
}
STRATA_STATIC_APP(AppTcolsbad2, "tcolsbad2", "1.0", "")
{
	App.Model("t.club").Field("member_ids", Many2many("t.club").Relation("t_club_self_rel").Attr("column1", FValue("cid"))); // one column only
}
STRATA_STATIC_APP(AppTcolsbad3, "tcolsbad3", "1.0", "")
{ // the second field names the same table, but the wrong way round for its own model
	App.Model("t.club").Field("name", Char()).Field("member_ids", Many2many("t.person").Relation("t_club_person_rel", "cid", "pid"));
	App.Model("t.person").Field("name", Char()).Field("club_ids", Many2many("t.club").Relation("t_club_person_rel", "cid", "pid2"));
}
STRATA_STATIC_APP(AppTcolsbad4, "tcolsbad4", "1.0", "")
{ // the columns are mirrored, but the second field is on another model and links to the wrong one
	App.Model("t.club").Field("name", Char()).Field("member_ids", Many2many("t.person").Relation("t_club_person_rel", "cid", "pid"));
	App.Model("t.person").Field("name", Char());
	App.Model("t.tag").Field("name", Char()).Field("club_ids", Many2many("t.club").Relation("t_club_person_rel", "pid", "cid"));
}
STRATA_STATIC_APP(AppTcolsbad5, "tcolsbad5", "1.0", "")
{
	App.Model("t.club").Field("member_ids", Many2many("t.club").Attr("column1", FValue("cid")).Attr("column2", FValue("pid"))); // both columns, no table
}
STRATA_STATIC_APP(AppTcolsbad6, "tcolsbad6", "1.0", "")
{
	App.Model("t.club").Field("owner_id", Many2one("t.club").Relation("t_club_owner_rel", "cid", "pid")); // a table and both columns, on a many2one
}
// Two apps that, one after the other, give the same relation table different columns.
STRATA_STATIC_APP(AppTrelx, "trelx", "1.0", "")
{
	App.Model("t.ra").Field("name", Char()).Field("rb_ids", Many2many("t.rb").Relation("t_any_rel", "x1", "x2"));
	App.Model("t.rb").Field("name", Char());
}
STRATA_STATIC_APP(AppTrely, "trely", "1.0", "")
{
	App.Model("t.rc").Field("name", Char()).Field("rd_ids", Many2many("t.rd").Relation("t_any_rel", "y1", "y2"));
	App.Model("t.rd").Field("name", Char());
}

namespace
{
	void RelationColumnTests()
	{
		Run("a many2many names its relation table's columns as Odoo's column1 and column2 do", [&]
		{
			const std::string Storage = Program().Postgres.empty() ? std::string("memory") : FreshSchema("columns");
			CHECK(Start(Storage));
			CHECK(Install({"tcols"}));
			const Host::FFieldInfo Members = Host::Field("t.club", "member_ids");
			const Host::FFieldInfo Clubs = Host::Field("t.person", "club_ids");
			CHECK(Members.Relation == "t_club_person_rel" && Members.Column1 == "cid" && Members.Column2 == "pid");
			CHECK(Clubs.Relation == "t_club_person_rel" && Clubs.Column1 == "pid" && Clubs.Column2 == "cid"); // the same table, seen from the other side
			CHECK(Host::Field("t.person", "mentor_ids").Column1 == "pupil" && Host::Field("t.person", "mentor_ids").Column2 == "mentor");
			if (!Program().Postgres.empty())
			{ // what PostgreSQL holds: only the columns named, never the made-up ones
				CHECK_EQ(StoredColumns(Storage, "t_club_person_rel"), (FStrings{"cid", "pid"}));
				CHECK_EQ(StoredColumns(Storage, "t_person_mentor_rel"), (FStrings{"mentor", "pupil"}));
			}
			st_id AdaId = 0;
			st_id BobId = 0;
			st_id ChessId = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FRecordset People = Env["t.person"];
				const FRecordset Groups = Env["t.club"];
				const FRecordset Ada = Base::Create(People, Env.Vals({{"name", "Ada"}}));
				const FRecordset Bob = Base::Create(People, Env.Vals({{"name", "Bob"}}));
				const FRecordset Chess = Base::Create(Groups, Env.Vals({{"name", "Chess"}, {"member_ids", FValue::Ids({Ada.Id(), Bob.Id()})}}));
				const FRecordset Go = Base::Create(Groups, Env.Vals({{"name", "Go"}}));
				Base::Write(Bob, Env.Vals({{"club_ids", FValue::Link(Go)}, {"mentor_ids", FValue::Link(Ada)}}));
				AdaId = Ada.Id();
				BobId = Bob.Id();
				ChessId = Chess.Id();
				Env.Commit();
			}
			{
				auto Handle = Host::NewEnv(); // a new cache: what follows is read from storage
				const FEnv Env(Handle.get());
				const FRecordset People = Env["t.person"];
				const FRecordset Groups = Env["t.club"];
				const FRecordset Ada = People.Browse({AdaId});
				const FRecordset Bob = People.Browse({BobId});
				CHECK_EQ(NamesOf(Ada.Related("club_ids")), (FStrings{"Chess"}));
				CHECK_EQ(NamesOf(Bob.Related("club_ids").Sorted("name")), (FStrings{"Chess", "Go"}));
				CHECK_EQ(NamesOf(Groups.Browse({ChessId}).Related("member_ids").Sorted("name")), (FStrings{"Ada", "Bob"}));
				CHECK_EQ(NamesOf(Bob.Related("mentor_ids")), (FStrings{"Ada"}));
				CHECK_EQ(NamesOf(Ada.Related("pupil_ids")), (FStrings{"Bob"}));
				CHECK(Ada.Related("mentor_ids").IsEmpty() && Bob.Related("pupil_ids").IsEmpty()); // a link to itself keeps its direction
				CHECK_EQ(NamesOf(Base::Search(People, FDomain{{"club_ids.name", ST_EQ, "Go"}})), (FStrings{"Bob"}));
				CHECK_EQ(NamesOf(Base::Search(Groups, FDomain{{"member_ids.name", ST_EQ, "Ada"}})), (FStrings{"Chess"}));
				CHECK_EQ(NamesOf(Base::Search(People, FDomain{{"mentor_ids.name", ST_EQ, "Ada"}})), (FStrings{"Bob"}));
				CHECK_EQ(NamesOf(Base::Search(People, FDomain{{"pupil_ids.name", ST_EQ, "Ada"}})), (FStrings{}));
				CHECK(Base::Unlink(Groups.Browse({ChessId}))); // its rows in the relation table go with it
				Env.Commit();
			}
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK(Env["t.person"].Browse({AdaId}).Related("club_ids").IsEmpty());
				CHECK_EQ(NamesOf(Env["t.person"].Browse({BobId}).Related("club_ids")), (FStrings{"Go"}));
			}

			std::string Why;
			CHECK(Start("memory"));
			CHECK(!Install({"tcolsbad1"}, &Why) && Has(Why, "two different ones"));
			CHECK(!Install({"tcolsbad2"}, &Why) && Has(Why, "both of its columns"));
			CHECK(!Install({"tcolsbad3"}, &Why) && Has(Why, "but not as its two sides"));
			CHECK(!Install({"tcolsbad4"}, &Why) && Has(Why, "but not as its two sides") && Has(Why, "from 't.tag' to 't.club'")); // mirrored columns, wrong models
			CHECK(!Install({"tcolsbad5"}, &Why) && Has(Why, "but not the table"));
			CHECK(!Install({"tcolsbad6"}, &Why) && Has(Why, "which only a many2many has"));
			CHECK_EQ(Host::Installed(), (FStrings{"base"}));
		});

		Run("a relation table goes with the app that made it, and another app may then use its name", [&]
		{
			const std::string Storage = Program().Postgres.empty() ? std::string("memory") : FreshSchema("relreuse");
			CHECK(Start(Storage));
			CHECK(Install({"trelx"}));
			st_id AId = 0;
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				const FRecordset B = Base::Create(Env["t.rb"], Env.Vals({{"name", "B"}}));
				AId = Base::Create(Env["t.ra"], Env.Vals({{"name", "A"}, {"rb_ids", FValue::Link(B)}})).Id();
				Env.Commit();
			}
			std::string Why;
			CHECK(Host::Uninstall("trelx", Why)); // its tables go, t_any_rel among them
			CHECK(Install({"trely"}, &Why));      // it keeps the same name under columns of its own
			CHECK(Host::Uninstall("trely", Why));
			CHECK(Install({"trelx"}));
			{
				auto Handle = Host::NewEnv();
				const FEnv Env(Handle.get());
				CHECK(Env["t.ra"].Browse({AId}).Exists().IsEmpty()); // it starts afresh
			}
			// A table that something else made under other columns is refused, never read as the other side.
			Host::Close(Why);
			const std::unique_ptr<Core::IStore> Store = Core::MakeStore(Program().Postgres.empty() ? std::string("memory") : FreshSchema("relother"));
			Store->EnsureRelation({.Table = "t_any_rel", .HolderColumn = "x1", .LinkedColumn = "x2"});
			CHECK_ERROR("(x1, x2)", Store->EnsureRelation({"t_any_rel", "y1", "y2"}));
		});
	}

	void StorageRelationTableTestsEach()
	{
		RelationColumnTests();
	}
} // namespace

extern const FArea StorageRelationTableTests;
constinit const FArea StorageRelationTableTests("relation tables", {&AppTcols, &AppTcolsbad1, &AppTcolsbad2, &AppTcolsbad3, &AppTcolsbad4, &AppTcolsbad5, &AppTcolsbad6, &AppTrelx, &AppTrely}, StorageRelationTableTestsEach);
