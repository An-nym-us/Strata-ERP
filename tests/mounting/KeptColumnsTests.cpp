// What an upgrade makes of the values of a field that changes its type or takes fewer values, and of a field or a model the new
// version does not have (src/mounting/FieldNotes.h, KeptData.h): carried over only where every value fits, or refused with
// everything as it was; kept until an administrator deletes it or the app is uninstalled, and found again by a version that
// has it again. The versions are tests/fixtures/Keeping.cpp's.
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"
#include "mounting/AppsFolder.h"
#include "mounting/FieldNotes.h"
#include "mounting/KeptWorld.h"
#include "mounting/ServersAtStart.h"
#include "records/Connections.h"
#include "records/Database.h"
#include "records/Environment.h"
#include "storage/Store.h"
#include "worlds/HeardLog.h"
#include "worlds/LoginWorld.h"

#include "mounting/AppsTurn.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;

namespace
{
	// What is kept, and of how many records: "keeping.thing.spare 2, ".
	std::string Kept()
	{
		std::vector<Host::FKeptData> Found;
		std::string Why;
		CHECK(Host::WhatIsKept("keeping", Found, Why));
		FStrings Out;
		for (const Host::FKeptData& One : Found)
		{
			CHECK_EQ(One.App, "keeping");
			Out.push_back(One.Model + (One.Field.empty() ? "" : "." + One.Field) + " " + std::to_string(One.Count) + ", ");
		}
		std::string Joined;
		for (const std::string& One : Sorted(Out))
		{
			Joined += One;
		}
		return Joined;
	}
	std::string Delete(const char* App, const char* Model, const char* Field)
	{
		std::string Why;
		return Host::DeleteKept(App, Model, Field, Why) ? std::string() : Why;
	}
	bool HasColumn(const std::string& Storage, const char* Table, const char* Column)
	{
		const std::map<std::string, std::map<std::string, Core::EColumnSort>> Sorts = Core::MakeStore(Storage)->ColumnSorts();
		const auto Found = Sorts.find(Table);
		return Found != Sorts.end() && Found->second.contains(Column);
	}

	void CarriedOverTests()
	{
		Run("kept columns: a type whose values all fit is changed with them, and what a version has no field for stays", []
		{
			FKeptWorld World;
			CHECK_EQ(Kept(), std::string());
			CHECK(Host::AppsThatKeepData().empty());
			CHECK_EQ(World.To("1.1"), std::string());
			CHECK(FKeptWorld::Held(World.First, "count") == 3.0 && FKeptWorld::Held(World.First, "count").is_number_float());
			CHECK_EQ(FKeptWorld::Held(World.Second, "count"), -7.0);
			CHECK_EQ(FKeptWorld::Held(World.First, "code"), "42");
			CHECK_EQ(FKeptWorld::Held(World.Second, "code"), "0");
			CHECK_EQ(FKeptWorld::Held(World.First, "size"), "small"); // five letters, as many as it takes now
			CHECK_EQ(FKeptWorld::Held(World.First, "colour"), "red");
			CHECK_EQ(FKeptWorld::Held(World.First, "doubled"), "twice"); // worked out again, whatever it held
			CHECK_EQ(Kept(), std::string("keeping.extra 1, keeping.thing.extra_id 1, keeping.thing.partner_id 1, keeping.thing.partner_ids 1, keeping.thing.spare 2, res.partner.keeping_rank 1, "));
			CHECK(Host::AppsThatKeepData() == std::set<std::string>{"keeping"});
			// The new sort of value is kept from now on, and a record is saved without the field that was required.
			FKeptWorld::Write(World.First, FJsonDoc{{"count", 2.5}, {"code", "abc"}});
			CHECK_EQ(FKeptWorld::Held(World.First, "count"), 2.5);
			CHECK_EQ(FKeptWorld::Held(World.First, "code"), "abc");
			FKeptWorld::Made("keeping.thing", FJsonDoc{{"name", "three"}});
			std::string Why;
			CHECK(Host::Upgrade({"keeping"}, Why)); // the same version once more: nothing to do, and nothing asked of the values
			CHECK_EQ(FKeptWorld::Held(World.First, "count"), 2.5);
			if (OnPostgres())
			{
				CHECK_EQ(StoredIndexNames(Program().Opened, "keeping_thing", "code").size(), 1U); // it stood on the column, and was made again
			}
		});

		Run("kept columns: a field that is back finds what it held, and its default goes where a record was saved without it", []
		{
			FKeptWorld World;
			CHECK_EQ(World.To("1.1"), std::string());
			const st_id Third = FKeptWorld::Made("keeping.thing", FJsonDoc{{"name", "three"}, {"colour", "green"}});
			CHECK_EQ(World.To("1.2"), std::string()); // its step makes green red, before it is asked whether every colour is one
			CHECK_EQ(FKeptWorld::Held(World.First, "spare"), "first spare");
			CHECK_EQ(FKeptWorld::Held(World.Second, "spare"), "second spare");
			CHECK_EQ(FKeptWorld::Held(Third, "spare"), "spared");
			CHECK_EQ(FKeptWorld::Held(World.First, "partner_id").at("id"), World.Partner);
			CHECK(FKeptWorld::Held(Third, "partner_id").is_null());
			CHECK_EQ(FKeptWorld::Held(Third, "colour"), "red");
			CHECK_EQ(Kept(), std::string("keeping.extra 1, keeping.thing.extra_id 1, keeping.thing.partner_ids 1, res.partner.keeping_rank 1, "));
		});

		Run("kept columns: a kept link holds nobody back from deleting the record it leads to", []
		{
			FKeptWorld World;
			CHECK_EQ(Post("/api/models/res.partner/unlink", FJsonDoc{{"ids", {World.Partner}}}).Status, 422); // the field says so
			CHECK_EQ(World.To("1.1"), std::string());
			CHECK_EQ(Post("/api/models/res.partner/unlink", FJsonDoc{{"ids", {World.Partner}}}).Status, 200);
			CHECK_EQ(FKeptWorld::Held(World.First, "name"), "one");
			if (OnPostgres())
			{ // the database empties it; memory keeps the number of a record that is gone
				CHECK_EQ(Kept(), std::string("keeping.extra 1, keeping.thing.extra_id 1, keeping.thing.spare 2, "));
			}
		});
	}

	// The upgrade is refused with these words, says no value, and leaves the app and what it holds as they were.
	void RefusedUpgrade(FKeptWorld& World, const char* Version, const FStrings& Says, const std::string& SaysNot)
	{
		const std::string Why = World.To(Version);
		for (const std::string& Part : Says)
		{
			CHECK(Has(Why, Part));
		}
		CHECK(!Has(Why, SaysNot));
		CHECK(FKeptWorld::Held(World.First, "count") == 3 && FKeptWorld::Held(World.First, "count").is_number_integer());
		CHECK_EQ(FKeptWorld::Held(World.First, "spare"), "first spare");
		CHECK_EQ(Kept(), std::string());
		FKeptWorld::Write(World.First, FJsonDoc{{"code", 43}}); // it goes on working
		FKeptWorld::Write(World.First, FJsonDoc{{"code", 42}});
	}

	void RefusedTests()
	{
		Run("kept columns: an upgrade is refused when one value does not fit the new type, with how many and the id of one, and all stays", []
		{
			FKeptWorld World;
			FKeptWorld::Write(World.Second, FJsonDoc{{"count", 77123}});
			RefusedUpgrade(World, "1.3", {"app 'keeping'", "the field 'keeping.thing.count' is of the type date and was of the type integer, and 2 records hold", "the one with the id " + std::to_string(World.First) + " among them"}, "77123");
		});
		Run("kept columns: a whole number that a number with decimals would not hold exactly is not carried over", []
		{
			FKeptWorld World;
			FKeptWorld::Write(World.Second, FJsonDoc{{"count", 9007199254740993}}); // 2 to the power of 53, and one
			RefusedUpgrade(World, "1.1", {"'keeping.thing.count' is of the type float and was of the type integer, and 1 record hold", "the id " + std::to_string(World.Second) + " "}, "9007199254740993");
			FKeptWorld::Write(World.Second, FJsonDoc{{"count", -9007199254740993}});
			RefusedUpgrade(World, "1.1", {"'keeping.thing.count'"}, "9007199254740993");
			FKeptWorld::Write(World.Second, FJsonDoc{{"count", -9007199254740992}});
			CHECK_EQ(World.To("1.1"), std::string());
			CHECK_EQ(FKeptWorld::Held(World.Second, "count"), -9007199254740992.0);
		});
		Run("kept columns: a text longer than the field takes now, or a choice that is gone, stops the upgrade", []
		{
			FKeptWorld World;
			FKeptWorld::Write(World.Second, FJsonDoc{{"size", "secret"}}); // six letters
			RefusedUpgrade(World, "1.1", {"'keeping.thing.size' takes fewer values than before (char), and 1 record hold", "the id " + std::to_string(World.Second) + " "}, "secret");
			FKeptWorld::Write(World.Second, FJsonDoc{{"size", "sm\u00e4ll"}, {"colour", "blue"}}); // five letters, one of them of two bytes
			RefusedUpgrade(World, "1.1", {"'keeping.thing.colour' takes fewer values than before (selection), and 1 record hold"}, "blue");
			FKeptWorld::Write(World.Second, FJsonDoc{{"colour", nullptr}, {"mark", "marked"}});
			RefusedUpgrade(World, "1.1", {"'keeping.thing.sign' takes fewer values than before (char), and 1 record hold"}, "marked"); // renamed as well
			FKeptWorld::Write(World.Second, FJsonDoc{{"mark", "mark"}});
			CHECK_EQ(World.To("1.1"), std::string());
			CHECK_EQ(FKeptWorld::Held(World.Second, "sign"), "mark");
			CHECK(!Has(Kept(), "mark")); // it is in use, under another name
		});
		Run("kept columns: a text shown as HTML from now on holds nothing a browser would read as more than text", []
		{
			FKeptWorld World;
			for (const char* Text : {"a <b", "a &amp; b"})
			{
				FKeptWorld::Write(World.First, FJsonDoc{{"note", Text}});
				RefusedUpgrade(World, "1.1h", {"'keeping.thing.note' is of the type html and was of the type text, and 1 record hold"}, Text);
			}
			FKeptWorld::Write(World.First, FJsonDoc{{"note", "a > b"}});
			CHECK_EQ(World.To("1.1h"), std::string());
		});
	}

	void DeletingTests()
	{
		Run("kept columns: what is left is deleted when it is asked for by name, and nothing an app has now", []
		{
			FKeptWorld World;
			CHECK(Has(Delete("keeping", "keeping.thing", "spare"), "no earlier version of 'keeping' left anything of 'keeping.thing.spare'"));
			CHECK_EQ(World.To("1.1"), std::string());
			CHECK(Has(Delete("base", "keeping.thing", "spare"), "no earlier version of 'base' left anything"));
			CHECK(Has(Delete("keeping", "keeping.thing", "name"), "left anything of 'keeping.thing.name'"));
			CHECK(Has(Delete("keeping", "keeping.thing", ""), "left anything of 'keeping.thing'"));
			const Core::FCounter Counted{.Table = "keeping_thing", .Column = "spare", .Id = World.First};
			Core::FConnections* Connections = nullptr;
			AsSystem([&](FEnv& Env)
			{
				Core::FEnv& Within = *Core::Owner(Env.Raw());
				Within.Store().TakeFromCounter(Counted);
				Env.Commit();
				Connections = &Within.OwningDatabase->Connections;
			});
			CHECK(RequirePointed(Connections).WaitingNow() > 0);
			CHECK_EQ(Delete("keeping", "keeping.thing", "spare"), std::string());
			CHECK_EQ(RequirePointed(Connections).WaitingNow(), 0U); // each knew the column
			AsSystem([&](FEnv& Env)
			{ CHECK_EQ(Core::Owner(Env.Raw())->Store().CounterTaken(Counted), 0); });
			CHECK(!HasColumn(Program().Opened, "keeping_thing", "spare") || !OnPostgres());
			CHECK_EQ(Kept(), std::string("keeping.extra 1, keeping.thing.extra_id 1, keeping.thing.partner_id 1, keeping.thing.partner_ids 1, res.partner.keeping_rank 1, "));
			CHECK_EQ(Delete("keeping", "keeping.extra", ""), std::string()); // with the links to its records
			CHECK_EQ(Delete("keeping", "keeping.thing", "partner_ids"), std::string());
			CHECK_EQ(Kept(), std::string("keeping.thing.partner_id 1, res.partner.keeping_rank 1, "));
			CHECK_EQ(FKeptWorld::Held(World.First, "count"), 3.0);
			CHECK_EQ(World.To("1.2"), std::string());
			CHECK_EQ(FKeptWorld::Held(World.First, "spare"), "spared"); // it is back, and holds nothing of before
		});

		Run("kept columns: nothing is deleted by a server that has not taken up yet what another one changed", []
		{
			if (!OnPostgres())
			{
				Skip("servers share a database only on PostgreSQL");
				return;
			}
			FKeptWorld World;
			CHECK_EQ(World.To("1.1"), std::string());
			const std::vector<std::string> Installed = Host::Installed();
			const std::set<std::string> Here(Installed.begin(), Installed.end());
			const auto OtherServerHas = [](const std::set<std::string>& Apps)
			{ Core::MakeStore(Program().Opened)->SaveApps(Apps); };
			std::set<std::string> More = Here;
			More.insert("sale");
			OtherServerHas(More);
			CHECK(Has(Delete("keeping", "keeping.thing", "spare"), "another server of this database changed its apps a moment ago"));
			OtherServerHas(Here);
			CHECK(Has(Kept(), "keeping.thing.spare 2, "));
			CHECK_EQ(Delete("keeping", "keeping.thing", "spare"), std::string());
		});

		Run("kept columns: uninstalling an app names and deletes what its earlier versions left in the tables of others too", []
		{
			FKeptWorld World;
			CHECK_EQ(World.To("1.1"), std::string());
			std::vector<Host::FDeletedRecords> Goes;
			std::string Why;
			CHECK(Host::WhatUninstallDeletes("keeping", Goes, Why));
			CHECK(std::ranges::any_of(Goes, [](const Host::FDeletedRecords& One) noexcept
			{ return One.Model == "res.partner.keeping_rank" && One.Count == 1; }));
			CHECK(std::ranges::any_of(Goes, [](const Host::FDeletedRecords& One) noexcept
			{ return One.Model == "keeping.extra" && One.Description == "Kept extra" && One.Count == 1; }));
			CHECK(Host::Uninstall("keeping", Why));
			CHECK(Host::AppsThatKeepData().empty());
			if (OnPostgres())
			{
				CHECK(!HasColumn(Program().Opened, "res_partner", "keeping_rank") && HasColumn(Program().Opened, "res_partner", "name"));
				CHECK(StoredColumns(Program().Opened, "keeping_extra").empty() && StoredColumns(Program().Opened, "keeping_thing").empty());
			}
			CHECK(Install({"keeping"}, &Why)); // the version of now, on nothing of before
			CHECK_EQ(Post("/api/models/keeping.thing/search").Body.at("ids").size(), 0U);
			CHECK_EQ(Kept(), std::string());
		});

		Run("kept columns: only administrators are told of what is kept, and it goes when its name is given", []
		{
			const FFolder Folder;
			Folder.Put("keeping-1.0");
			FKeptWorld::Look();
			const FLoginWorld Logins(true, {"sale", "keeping"});
			const Server::FHeaders Root = LogIn("admin", AdminPw);
			const Server::FHeaders Sal = LogIn("sal", SalPw);
			AsSystem([](FEnv& Env)
			{
				Base::Create(Env["keeping.thing"], Env.Vals({{"name", "one"}, {"spare", "a"}}));
				Base::Create(Env["keeping.extra"], Env.Vals({{"name", "beside"}}));
				Env.Commit();
			});
			const auto Keeps = [&]
			{
				const FJsonDoc Apps = AskAs(Root, "GET", "/api/apps").Body;
				const auto Found = std::ranges::find_if(Apps, [](const FJsonDoc& App)
				{ return App.at("name") == "keeping"; });
				return Found != Apps.end() && Found->at("keeps") == true;
			};
			CHECK(!Keeps());
			std::string Why;
			Folder.Put("keeping-1.1");
			FKeptWorld::Look();
			CHECK(Host::Upgrade({"keeping"}, Why));
			CHECK(Keeps());
			const FJsonDoc Spare = {{"model", "keeping.thing"}, {"field", "spare"}, {"confirm", "spare"}};
			for (const char* Path : {"/api/apps/keeping/kept", "/api/apps/keeping/delete_kept"})
			{
				CHECK_EQ(AskAs(Sal, "POST", Path, Spare).Status, 404);
				CHECK_EQ(AskAs({}, "POST", Path, Spare).Status, 401);
			}
			const FJsonDoc Listed = AskAs(Root, "POST", "/api/apps/keeping/kept", FJsonDoc::object()).Body.at("kept");
			CHECK_EQ(Listed.size(), 2U);
			CHECK(std::ranges::find(Listed, FJsonDoc{{"model", "keeping.thing"}, {"field", "spare"}, {"description", "Spare"}, {"count", 1}}) != Listed.end());
			const auto Refuses = [&](const FJsonDoc& Body, const char* Says)
			{
				const FRemote Got = AskAs(Root, "POST", "/api/apps/keeping/delete_kept", Body);
				CHECK_EQ(Got.Status, 422);
				CHECK(Has(Got.Error(), Says));
			};
			CHECK_EQ(AskAs(Root, "POST", "/api/apps/kept", Spare).Status, 404); // of which app?
			CHECK_EQ(AskAs(Root, "POST", "/api/apps/delete_kept", Spare).Status, 404);
			CHECK_EQ(AskAs(Root, "POST", "/api/apps/delete_kept", FJsonDoc::object()).Status, 404);
			Refuses({{"model", "keeping.thing"}, {"field", "spare"}}, "confirm it with its name");
			Refuses({{"model", "keeping.thing"}, {"field", "spare"}, {"confirm", "keeping"}}, "confirm it with its name");
			Refuses({{"model", "keeping.thing"}, {"confirm", "spare"}}, "\"field\" has to be a text");
			Refuses({{"model", 5}, {"field", ""}, {"confirm", "keeping.extra"}}, "\"model\" has to be a text");
			Refuses({{"model", "keeping.thing"}, {"field", "name"}, {"confirm", "name"}}, "no earlier version of 'keeping' left anything of 'keeping.thing.name'");
			{
				const FHeardLog Log;
				CHECK_EQ(AskAs(Root, "POST", "/api/apps/keeping/delete_kept", Spare).Status, 200);
				CHECK(Has(Log.Text(), "apps, delete_kept keeping, keeping.thing.spare")); // who deleted what stands in the server's log
			}
			CHECK(Keeps());
			CHECK_EQ(AskAs(Root, "POST", "/api/apps/keeping/delete_kept", {{"model", "keeping.extra"}, {"field", ""}, {"confirm", "keeping.extra"}}).Status, 200);
			CHECK_EQ(AskAs(Root, "POST", "/api/apps/keeping/kept", FJsonDoc::object()).Body.at("kept").size(), 0U);
		});
	}

	// Notes something as gone from there, as if an earlier version had left it.
	void NoteAsGone(const std::vector<Core::FFieldNote>& Gone)
	{
		AsSystem([&](FEnv& Env)
		{
			Core::IStore& Store = Core::Owner(Env.Raw())->Store();
			std::vector<Core::FFieldNote> Notes = Store.LoadFieldNotes();
			for (Core::FFieldNote Note : Gone)
			{
				std::erase_if(Notes, [&](const Core::FFieldNote& Have)
				{ return Have.Table == Note.Table && Have.Column == Note.Column; }); // there is one of a place
				Note.bGone = true;
				Notes.push_back(std::move(Note));
			}
			Store.KeepFieldNotes(Notes);
			Env.Commit();
		});
	}
	st_id FileOf(const char* Field, st_id Record, const char* Model = "keeping.sum")
	{
		st_id Id = 0;
		AsSystem([&](FEnv& Env)
		{
			Id = Base::Create(Env["ir.attachment"], Env.Vals({{"name", "beside"}, {"res_model", Model}, {"res_field", Field}, {"res_id", Record}})).Id();
			Env.Commit();
		});
		return Id;
	}
	size_t FilesOf(const char* Field, const char* Model = "keeping.sum")
	{
		size_t Count = 0;
		AsSystem([&](FEnv& Env)
		{ Count = Base::Search(Env["ir.attachment"], FDomain{{.Field = "res_model", .OperatorCode = ST_EQ, .Value = Model}, {.Field = "res_field", .OperatorCode = ST_EQ, .Value = Field}}.WithArchived()).Ids().size(); });
		return Count;
	}
	void WriteSum(st_id Id, const FJsonDoc& Values)
	{
		CHECK_EQ(Post("/api/models/keeping.sum/write", FJsonDoc{{"ids", {Id}}, {"values", Values}}).Status, 200);
	}
	FJsonDoc SumOf(st_id Id, const char* Field)
	{
		return Post("/api/models/keeping.sum/read", FJsonDoc{{"ids", {Id}}, {"fields", {Field}}}).Body.at("records").at(0).at(Field);
	}

	void ValueTests()
	{
		Run("kept columns: a worked out value that a person may set is carried over and found again, one nobody may set is worked out anew", []
		{
			FKeptWorld World;
			const st_id Sum = FKeptWorld::Made("keeping.sum", FJsonDoc{{"name", "one"}});
			CHECK_EQ(SumOf(Sum, "counted"), 1);
			CHECK_EQ(SumOf(Sum, "reckoned"), 1);
			CHECK_EQ(SumOf(Sum, "mood"), "calm");
			WriteSum(Sum, {{"given", 9}, {"guessed", 7}, {"mood", nullptr}});
			CHECK_EQ(World.To("1.1"), std::string());
			CHECK_EQ(SumOf(Sum, "given"), 9.0);
			CHECK_EQ(SumOf(Sum, "reckoned"), 3); // it was there all the time, and is worked out another way now
			WriteSum(Sum, {{"whose", World.Partner}});
			CHECK_EQ(World.To("1.2"), std::string());
			CHECK(SumOf(Sum, "mood").is_null()); // left empty by somebody: only a field that needs a value gets its default
			CHECK_EQ(SumOf(Sum, "guessed"), 7);
			CHECK_EQ(SumOf(Sum, "counted"), 3); // as this version works it out
		});

		Run("kept columns: more records than are looked at in one go get the default of a field that is back, and lose what named a model that goes", []
		{
			FKeptWorld World;
			CHECK_EQ(World.To("1.1"), std::string());
			constexpr size_t Many = Core::RecordsAtOnce + 1;
			const auto CountOf = [](const char* Table, const char* Column, const char* Value)
			{
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{
					Core::FStoreTerm Is;
					Is.Column = Column;
					Is.OperatorCode = ST_EQ;
					Is.Value = Value != nullptr ? Core::FVal::OfStr(Value) : Core::FVal{};
					Count = Core::Owner(Env.Raw())->Store().Count(Table, {Is});
				});
				return Count;
			};
			AsSystem([](FEnv& Env)
			{
				Core::IStore& Store = Core::Owner(Env.Raw())->Store();
				Store.BeginBatch();
				for (size_t Made = 0; Made < Many; ++Made)
				{
					Store.Insert("keeping_thing", {{"name", Core::FVal::OfStr("many")}});
					Store.Insert("keeping_sum", {{"about", Core::FVal::OfStr("keeping.extra,1")}});
				}
				Store.Insert("keeping_sum", {{"about", Core::FVal::OfStr("res.partner,1")}});
				Store.EndBatch(true);
				Env.Commit();
			});
			CHECK_EQ(Delete("keeping", "keeping.extra", ""), std::string());
			CHECK_EQ(CountOf("keeping_sum", "about", nullptr), static_cast<int64_t>(Many));
			CHECK_EQ(CountOf("keeping_sum", "about", "res.partner,1"), 1);
			CHECK_EQ(World.To("1.2"), std::string());
			CHECK_EQ(CountOf("keeping_thing", "spare", nullptr), 0);
			CHECK_EQ(CountOf("keeping_thing", "spare", "spared"), static_cast<int64_t>(Many));
			CHECK_EQ(FKeptWorld::Held(World.First, "spare"), "first spare");
		});

		Run("kept columns: the files of a field that is deleted go with it, and never those of a field there is", []
		{
			FKeptWorld World;
			const st_id Sum = FKeptWorld::Made("keeping.sum", FJsonDoc{{"name", "one"}});
			WriteSum(Sum, {{"photo", "cGljdHVyZQ=="}});
			CHECK(FileOf("photo", Sum) != 0);
			CHECK_EQ(World.To("1.1"), std::string());
			CHECK(FileOf("given", Sum) != 0);
			CHECK_EQ(FilesOf("photo"), 1U); // kept as well
			CHECK(Has(Kept(), "keeping.sum.photo 1, "));
			// The same field in a table the model had before: what is there goes, and the files are those of the field of now.
			AsSystem([](FEnv& Env)
			{
				Core::Owner(Env.Raw())->Store().EnsureTable("keeping_sum_before", {Core::FColumnSpec{.Name = "given", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}});
				Env.Commit();
			});
			NoteAsGone({NoteOf("keeping", "keeping.sum", "given", "keeping_sum_before", "given")});
			CHECK_EQ(Delete("keeping", "keeping.sum", "given"), std::string());
			CHECK_EQ(FilesOf("given"), 1U);
			CHECK_EQ(Delete("keeping", "keeping.sum", "photo"), std::string());
			CHECK_EQ(FilesOf("photo"), 0U);
			CHECK_EQ(FilesOf("given"), 1U);
		});

		Run("kept columns: with a model that is gone goes all that is about it, with one that is there only the table it had before", []
		{
			FKeptWorld World;
			const st_id Sum = FKeptWorld::Made("keeping.sum", FJsonDoc{{"name", "one"}});
			WriteSum(Sum, {{"photo", "cGljdHVyZQ=="}});
			const st_id Extra = FKeptWorld::Made("keeping.extra", FJsonDoc{{"name", "befriended"}, {"friend_ids", {{6, 0, {World.Partner}}}}});
			CHECK(FileOf("scan", Extra, "keeping.extra") != 0 && FileOf("given", Sum) != 0);
			CHECK_EQ(World.To("1.1"), std::string());
			CHECK(Has(Kept(), "keeping.extra 2, keeping.extra.friend_ids 1, ")); // the links are in a table of their own
			CHECK_EQ(Delete("keeping", "keeping.extra", "name"), std::string());
			CHECK_EQ(FilesOf("scan", "keeping.extra"), 1U); // the records are still there
			CHECK_EQ(Delete("keeping", "keeping.extra", ""), std::string());
			CHECK_EQ(FilesOf("scan", "keeping.extra"), 0U);
			CHECK(!Has(Kept(), "keeping.extra"));
			CHECK(StoredColumns(Program().Opened, "keeping_friends").empty());

			AsSystem([](FEnv& Env)
			{
				Core::IStore& Store = Core::Owner(Env.Raw())->Store();
				Store.EnsureTable("keeping_sum_before", {Core::FColumnSpec{.Name = "name", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}});
				Store.Insert("keeping_sum_before", {{"name", Core::FVal::OfStr("before")}});
				Env.Commit();
			});
			NoteAsGone({NoteOf("keeping", "keeping.sum", "", "keeping_sum_before", "id"), NoteOf("keeping", "keeping.sum", "name", "keeping_sum_before", "name")});
			CHECK_EQ(Kept(), std::string("keeping.sum 1, keeping.sum.counted 1, keeping.sum.guessed 1, keeping.sum.mood 1, keeping.sum.photo 1, keeping.thing.partner_id 1, keeping.thing.partner_ids 1, keeping.thing.spare 2, res.partner.keeping_rank 1, "));
			CHECK_EQ(Delete("keeping", "keeping.sum", ""), std::string());
			CHECK(Has(Kept(), "keeping.sum.photo 1, ") && !Has(Kept(), "keeping.sum 1, "));
			CHECK_EQ(FilesOf("given"), 1U);
			CHECK_EQ(SumOf(Sum, "name"), "one");
			NoteAsGone({NoteOf("keeping", "keeping.sum", "", "keeping_sum", "id")}); // not left at all: what is left in it is told by itself
			CHECK(Has(Kept(), "keeping.sum.photo 1, ") && !Has(Kept(), "keeping.sum 1, "));
		});

		Run("kept columns: with a table a model had before go neither links nor files that are kept elsewhere of that model", []
		{
			FKeptWorld World;
			const st_id Sum = FKeptWorld::Made("keeping.sum", FJsonDoc{{"name", "one"}});
			WriteSum(Sum, {{"photo", "cGljdHVyZQ=="}});
			CHECK(FileOf("photo", Sum) != 0 && FileOf("shown", Sum) != 0 && FileOf("others", Sum) != 0);
			CHECK_EQ(World.To("1.1"), std::string());
			const auto Linked = []
			{
				int64_t Count = 0;
				AsSystem([&](FEnv& Env)
				{ Count = Core::Owner(Env.Raw())->Store().CountLinks("keeping_links"); });
				return Count;
			};
			AsSystem([](FEnv& Env)
			{
				Core::IStore& Store = Core::Owner(Env.Raw())->Store();
				for (const auto& [Table, Columns] : std::map<std::string, FStrings>{{"keeping_thing_before", {"name"}}, {"keeping_sum_before", {"photo", "shown", "others"}}})
				{
					std::vector<Core::FColumnSpec> Specs;
					Core::FRow Row;
					for (const std::string& Column : Columns)
					{
						Specs.push_back({.Name = Column, .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}});
						Row.emplace_back(Column, Core::FVal::OfStr("before"));
					}
					Store.EnsureTable(Table, Specs);
					Store.Insert(Table, Row);
				}
				Env.Commit();
			});
			NoteAsGone({NoteOf("keeping", "keeping.thing", "", "keeping_thing_before", "id"), NoteOf("keeping", "keeping.thing", "name", "keeping_thing_before", "name")});
			CHECK(Has(Kept(), "keeping.thing 1, ") && Has(Kept(), "keeping.thing.partner_ids 1, ") && Has(Kept(), "keeping.thing.spare 2, "));
			CHECK_EQ(Delete("keeping", "keeping.thing", ""), std::string());
			CHECK(!Has(Kept(), "keeping.thing 1, ") && Has(Kept(), "keeping.thing.partner_ids 1, ") && Has(Kept(), "keeping.thing.spare 2, "));
			CHECK_EQ(Linked(), 1);

			NoteAsGone({NoteOf("keeping", "keeping.sum", "", "keeping_sum_before", "id"), NoteOf("keeping", "keeping.sum", "photo", "keeping_sum_before", "photo"), NoteOf("keeping", "keeping.sum", "shown", "keeping_sum_before", "shown"), NoteOf("keeping", "keeping.sum", "others", "keeping_sum_before", "others"), NoteOf("keeping", "keeping.thing", "shown", "keeping_thing", "spare")}); // the last of the same name, and of another model
			CHECK_EQ(Delete("keeping", "keeping.sum", ""), std::string());
			CHECK_EQ(FilesOf("shown"), 0U);  // of a field that was in that table alone
			CHECK_EQ(FilesOf("photo"), 1U);  // the field is kept in the table of now as well
			CHECK_EQ(FilesOf("others"), 1U); // there is a field of that name, which has no place of its own and is noted nowhere
			CHECK(Has(Kept(), "keeping.sum.photo 1, "));
			CHECK_EQ(Delete("keeping", "keeping.sum", "photo"), std::string());
			CHECK_EQ(FilesOf("photo"), 0U);
		});

		Run("kept columns: an app that gave a field of another one a type of its own gives it back when it goes, once no value stands against it", []
		{
			const FKeptWorld World;
			World.Folder.Put("widening");
			FKeptWorld::Look();
			// On three connections, that all wait to be used again afterwards: each knows the kinds of the columns it wrote to. A
			// change of apps uses two itself, one for its turn and one for the work; the third is one of somebody else.
			const auto AllWrite = [](const Core::FVal& Value)
			{
				std::vector<Host::FEnvPtr> Open;
				for (int Connection = 0; Connection < 3; ++Connection)
				{
					Open.push_back(Host::NewEnv());
					Core::IStore& Store = Core::Owner(Open.back().get())->Store();
					Store.BeginBatch();
					const st_id Id = Store.Insert("keeping_thing", {{"name", Core::FVal::OfStr("tried")}, {"count", Value}});
					Store.EndBatch(true);
					CHECK_EQ(Store.Read("keeping_thing", {Id}, {"count"}).at(0).at(0).Num(), Value.Num());
				}
			};
			const auto KindNoted = []
			{
				std::string Kind;
				AsSystem([&](FEnv& Env)
				{
					for (const Core::FFieldNote& Note : Core::Owner(Env.Raw())->Store().LoadFieldNotes())
					{
						Kind = Note.Table == "keeping_thing" && Note.Column == "count" ? Note.Kind : Kind;
					}
				});
				return Kind;
			};
			AllWrite(Core::FVal::OfInt(3));
			std::string Why;
			CHECK(Install({"widening"}, &Why));
			AllWrite(Core::FVal::From(FValue(2.5).Raw)); // none goes on with what it knew of the column
			CHECK_EQ(KindNoted(), "float");
			CHECK(!Host::Uninstall("widening", Why));
			CHECK(Has(Why, "'keeping.thing.count' is of the type integer and was of the type float"));
			AllWrite(Core::FVal::From(FValue(2.5).Raw));
			AsSystem([&](FEnv& Env)
			{
				Core::Owner(Env.Raw())->Store().Update("keeping_thing", {World.First, World.Second}, {{"count", Core::FVal{}}});
				Env.Commit();
			});
			CHECK(Host::Uninstall("widening", Why));
			CHECK_EQ(KindNoted(), "integer");
			if (OnPostgres()) // memory tells the sort of a column by its values
			{
				CHECK(Core::MakeStore(Program().Opened)->ColumnSorts().at("keeping_thing").at("count") == Core::EColumnSort::Whole);
			}
		});

		Run("kept columns: the database lets go of a link itself, also one in a column that was made into a link", []
		{
			if (!OnPostgres())
			{
				Skip("memory keeps no links between tables");
				return;
			}
			FKeptWorld World;
			const st_id Sum = FKeptWorld::Made("keeping.sum", FJsonDoc{{"name", "one"}});
			CHECK_EQ(World.To("1.1"), std::string());
			WriteSum(Sum, {{"whose", World.Partner}});
			RunByHand(Program().Opened, "DELETE FROM res_partner WHERE id = " + std::to_string(World.Partner));
			CHECK(Core::MakeStore(Program().Opened)->Read("keeping_sum", {Sum}, {"whose"}).at(0).at(0).IsNull());
		});

		Run("kept columns: what is kept is neither told nor deleted when no database is open, and why is said", []
		{
			Begin({});
			std::string Why;
			CHECK(Host::Close(Why));
			std::vector<Host::FKeptData> Found;
			Why.clear();
			CHECK(!Host::WhatIsKept("keeping", Found, Why));
			CHECK(!Why.empty());
			Why.clear();
			CHECK(!Host::DeleteKept("keeping", "keeping.thing", "spare", Why));
			CHECK(!Why.empty());
			CHECK(Host::AppsThatKeepData().empty());
		});
	}

	void InUseTests()
	{
		Run("kept columns: a table of links is never taken for the records of a model, nor one of records for links", []
		{
			FKeptWorld World;
			CHECK(Has(World.To("1.4"), "the table 'keeping_links' holds the links of a many2many"));
			CHECK_EQ(FKeptWorld::Held(World.First, "partner_ids").size(), 1U);
			CHECK(Has(World.To("1.5"), "the relation table 'keeping_extra' is already there with the columns ("));
			CHECK_EQ(FKeptWorld::Held(World.Second, "extra_id").at("name"), "beside");
			CHECK_EQ(FKeptWorld::Held(World.First, "partner_ids").size(), 1U);
			CHECK_EQ(Kept(), std::string());
		});
		Run("kept columns: once what is kept in a table is deleted, its name is free for the other use", []
		{
			FKeptWorld World;
			CHECK_EQ(World.To("1.1"), std::string());
			CHECK_EQ(Delete("keeping", "keeping.thing", "partner_ids"), std::string());
			CHECK_EQ(Delete("keeping", "keeping.extra", ""), std::string());
			CHECK_EQ(World.To("1.4"), std::string());
			FKeptWorld::Made("keeping.pair", FJsonDoc{{"name", "in its own right"}});
			CHECK_EQ(World.To("1.5"), std::string());
			FKeptWorld::Write(World.First, FJsonDoc{{"beside_ids", {{6, 0, {World.Partner}}}}});
			CHECK_EQ(FKeptWorld::Held(World.First, "beside_ids").size(), 1U);
		});

		Run("kept columns: a table or a column that is in use is not told of as kept, and never deleted, whatever is noted of it", []
		{
			FKeptWorld World;
			CHECK_EQ(World.To("1.1"), std::string());
			const std::string Before = Kept();
			NoteAsGone({NoteOf("keeping", "keeping.thing", "links", "keeping_thing", ""),          // links where a model has its records now
			            NoteOf("keeping", "keeping.member", "", "res_groups_users_rel", "id"),     // records where a list has its links now
			            NoteOf("keeping", "keeping.member", "uid", "res_groups_users_rel", "uid"), // a column of the links of that list
			            NoteOf("keeping", "keeping.partner", "links", "res_partner", ""),          // of another app
			            NoteOf("keeping", "keeping.company", "", "res_company", "id")});           // the same kind, under another model
			CHECK_EQ(Kept(), Before);
			const char* const InUse = "its place in the database is in use by the apps that are installed";
			CHECK(Has(Delete("keeping", "keeping.thing", "links"), InUse));
			CHECK(Has(Delete("keeping", "keeping.member", ""), InUse));
			CHECK(Has(Delete("keeping", "keeping.member", "uid"), InUse));
			CHECK(Has(Delete("keeping", "keeping.partner", "links"), InUse));
			CHECK(Has(Delete("keeping", "keeping.company", ""), InUse));
			CHECK_EQ(FKeptWorld::Held(World.First, "name"), "one");
			std::string Why;
			CHECK(Host::Uninstall("keeping", Why)); // what is noted of its own table goes, and the others' tables stay
			CHECK_EQ(Post("/api/models/res.partner/read", FJsonDoc{{"ids", {World.Partner}}, {"fields", {"name"}}}).Body.at("records").at(0).at("name"), "Linked");
			AsSystem([](FEnv& Env)
			{
				CHECK(!Base::Search(Env["res.company"], FDomain()).IsEmpty());
				Core::IStore& Store = Core::Owner(Env.Raw())->Store();
				CHECK(Store.CountLinks("res_groups_users_rel") > 0);
				const std::vector<Core::FFieldNote> Notes = Store.LoadFieldNotes();
				for (const char* Table : {"res_groups_users_rel", "res_partner"})
				{ // left out, and noted as before
					CHECK(std::ranges::any_of(Notes, [&](const Core::FFieldNote& Note)
					{ return Note.App == "keeping" && Note.Table == Table && Note.bGone; }));
				}
			});
			CHECK(Host::AppsThatKeepData().empty());
		});

		Run("kept columns: a column that is in use is not deleted by a note under another field", []
		{
			const FKeptWorld World;
			AsSystem([](FEnv& Env) { // the note of the column itself, as that of something gone
				Core::IStore& Store = Core::Owner(Env.Raw())->Store();
				std::vector<Core::FFieldNote> Notes = Store.LoadFieldNotes();
				const auto Name = std::ranges::find_if(Notes, [](const Core::FFieldNote& Note) noexcept
				{ return Note.Table == "keeping_thing" && Note.Column == "name"; });
				CHECK(Name != Notes.end());
				Name->Field = "title";
				Name->bGone = true;
				Store.KeepFieldNotes(Notes);
				Env.Commit();
			});
			CHECK_EQ(Kept(), std::string());
			CHECK(Has(Delete("keeping", "keeping.thing", "title"), "in use by the apps that are installed"));
			CHECK_EQ(FKeptWorld::Held(World.First, "name"), "one");
		});
	}

	// Opens the database with the app switched off or on.
	void Turned(const std::string& Storage, const char* Choice)
	{
		std::string Why;
		CHECK(Host::Close(Why));
		FStrings Changed;
		CHECK(Host::ChooseForApp(Storage, "keeping", Choice, Changed, Why));
		CHECK_EQ(Reopen(Storage), std::string());
	}

	void SwitchedOffTests()
	{
		Run("kept columns: nothing of an app that is switched off is deleted by what is noted of another", []
		{
			const FFolder Folder;
			Folder.Put("keeping-1.0");
			FKeptWorld::Look();
			const std::string Storage = Reopenable("keptoff");
			CHECK_EQ(Reopen(Storage), std::string());
			std::string Why;
			CHECK(Install({"keeping", "sale"}, &Why));
			AsSystem([](FEnv& Env)
			{
				Base::Create(Env["keeping.thing"], Env.Vals({{"name", "one"}, {"spare", "a"}}));
				Env.Commit();
			});
			Turned(Storage, "off");
			CHECK(!Has(Kept(), "keeping"));
			Core::FFieldNote Link = NoteOf("keeping", "keeping.thing", "left_id", "keeping_thing", "extra_id");
			Link.Kind = "many2one";
			Link.Detail = "sale_order";
			NoteAsGone({NoteOf("sale", "sale.thing", "", "keeping_thing", "id"), NoteOf("sale", "sale.pair", "", "keeping_links", "id"), NoteOf("sale", "sale.thing", "linked", "keeping_links", "res_partner_id"), Link});
			const char* const InUse = "in use by the app 'keeping', which is switched off: switch it on first";
			CHECK(Has(Delete("sale", "sale.thing", ""), InUse));
			CHECK(Has(Delete("sale", "sale.pair", ""), InUse));
			CHECK(Has(Delete("sale", "sale.thing", "linked"), InUse));
			CHECK(!Host::Uninstall("sale", Why));
			CHECK(Has(Why, "what is kept in 'keeping.thing.left_id' leads to records that would be deleted, and is in use by the app 'keeping'"));
			CHECK(!Host::AppsThatKeepData().contains("sale"));
			// What an uninstall would take of its own accord is held against the switched-off app as well.
			for (const bool bTable : {true, false})
			{
				std::vector<Core::FFieldNote> Before;
				AsSystem([&](FEnv& Env)
				{
					Core::IStore& Store = Core::Owner(Env.Raw())->Store();
					Before = Store.LoadFieldNotes();
					std::vector<Core::FFieldNote> Notes = Before;
					std::erase_if(Notes, [](const Core::FFieldNote& Note)
					{ return Note.Field == "left_id"; });
					const auto Shared = std::ranges::find_if(Notes, [&](const Core::FFieldNote& Note)
					{ return Note.App == "sale" && !Note.bGone && !Note.Column.empty() && (bTable ? Note.Table == "sale_order" && Note.Field.empty() : !Note.Table.starts_with("sale_")); });
					CHECK(Shared != Notes.end());
					Shared->App = "keeping";
					Store.KeepFieldNotes(Notes);
					Env.Commit();
				});
				CHECK(!Host::Uninstall("sale", Why));
				CHECK(Has(Why, "in the database would be deleted, and is in use by the app 'keeping', which is switched off"));
				AsSystem([&](FEnv& Env)
				{
					Core::Owner(Env.Raw())->Store().KeepFieldNotes(Before);
					Env.Commit();
				});
			}
			Turned(Storage, "on");
			AsSystem([](FEnv& Env)
			{ CHECK_EQ(Base::Search(Env["keeping.thing"], FDomain{{.Field = "spare", .OperatorCode = ST_EQ, .Value = "a"}}).Ids().size(), 1U); });
		});

		Run("kept columns: nothing that is kept is deleted while an app is switched off of which nothing was noted", []
		{
			const FFolder Folder;
			Folder.Put("keeping-1.0");
			FKeptWorld::Look();
			const std::string Storage = Reopenable("keptunknown");
			CHECK_EQ(Reopen(Storage), std::string());
			std::string Why;
			CHECK(Install({"keeping", "sale"}, &Why));
			Turned(Storage, "off");
			AsSystem([](FEnv& Env)
			{
				Core::IStore& Store = Core::Owner(Env.Raw())->Store();
				Store.EnsureTable("sale_left", {Core::FColumnSpec{.Name = "name", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}});
				Store.Insert("sale_left", {{"name", Core::FVal::OfStr("left")}});
				std::vector<Core::FFieldNote> Notes = Store.LoadFieldNotes();
				std::erase_if(Notes, [](const Core::FFieldNote& Note) noexcept
				{ return Note.App == "keeping"; });
				Store.KeepFieldNotes(Notes);
				Env.Commit();
			});
			NoteAsGone({NoteOf("sale", "sale.left", "", "sale_left", "id")});
			CHECK(!Host::AppsThatKeepData().contains("sale"));
			CHECK(Has(Delete("sale", "sale.left", ""), "in use by the app 'keeping' perhaps, of which nothing is known while it is switched off"));
			Turned(Storage, "on");
			CHECK(Host::AppsThatKeepData().contains("sale"));
			CHECK_EQ(Delete("sale", "sale.left", ""), std::string());
			CHECK(!Host::AppsThatKeepData().contains("sale"));
		});
	}

	void ChangeNotes(const std::function<void(std::vector<Core::FFieldNote>&)>& Change)
	{
		AsSystem([&](FEnv& Env)
		{
			Core::IStore& Store = Core::Owner(Env.Raw())->Store();
			std::vector<Core::FFieldNote> Notes = Store.LoadFieldNotes();
			Change(Notes);
			Store.KeepFieldNotes(Notes);
			Env.Commit();
		});
	}

	// What a database's notes say of its fields when a newer version starts: all of them; nothing, as before there were notes; or
	// where columns are alone since a start that failed, after which the version before has made more tables.
	enum class EBefore : uint8_t
	{
		Noted,
		Unnoted,
		AddedSinceAFailure
	};

	// A server starts with a newer version of the app, in a database where nobody has a value in two fields that have one by default.
	void StartWithEmptyFields(EBefore Before)
	{
		const FFolder Folder;
		Folder.Put("keeping-1.0");
		FKeptWorld::Look();
		const std::string Storage = Reopenable("leftempty");
		std::string Why;
		CHECK_EQ(Reopen(Storage), std::string());
		CHECK(Install({"keeping"}, &Why));
		const auto Version = []
		{
			std::string Out;
			AsSystem([&](FEnv& Env)
			{ Out = Base::Search(Env["ir.module.module"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "keeping"}}).Get("latest_version").AsStr(); });
			return Out;
		};
		CHECK_EQ(Version(), "1.0");
		const st_id Sum = FKeptWorld::Made("keeping.sum", FJsonDoc{{"name", "one"}});
		const st_id Thing = FKeptWorld::Made("keeping.thing", FJsonDoc{{"name", "one"}, {"spare", "kept"}});
		WriteSum(Sum, {{"mood", nullptr}, {"given", nullptr}});
		if (Before != EBefore::Noted)
		{
			ChangeNotes([&](std::vector<Core::FFieldNote>& Notes)
			{
				std::erase_if(Notes, [&](const Core::FFieldNote& Note)
				{ return Before == EBefore::Unnoted || Note.Table == "keeping_sum"; });
				for (Core::FFieldNote& Note : Notes)
				{
					Note = {.Table = Note.Table, .Column = Note.Column, .App = "", .Model = "", .Field = Note.Column, .Label = Note.Column, .Kind = Note.Kind, .Detail = ""};
				}
			});
		}
		CHECK(Host::Close(Why));
		Folder.Put("keeping-1.2");
		FKeptWorld::Look();
		CHECK_EQ(Reopen(Storage), std::string());
		CHECK_EQ(Version(), "1.2");
		CHECK(SumOf(Sum, "mood").is_null());
		CHECK(SumOf(Sum, "given").is_null()); // worked out, but anybody may say otherwise
		CHECK_EQ(FKeptWorld::Held(Thing, "spare"), "kept");
	}

	void AtStartTests()
	{
		Run("kept columns: a column from before the database noted its fields is told of once a server starts", []
		{
			const FFolder Folder;
			Folder.Put("keeping-1.0");
			FKeptWorld::Look();
			const std::string Storage = Reopenable("unnoted");
			std::string Why;
			CHECK_EQ(Reopen(Storage), std::string());
			CHECK(Install({"keeping"}, &Why));
			AsSystem([](FEnv& Env)
			{
				Core::IStore& Store = Core::Owner(Env.Raw())->Store();
				Store.EnsureTable("keeping_thing", {Core::FColumnSpec{.Name = "older", .Type = ST_F_CHAR, .bRequired = false, .Digits = -1, .Formerly = {}}});
				Store.Insert("keeping_thing", {{"older", Core::FVal::OfStr("left")}});
				std::vector<Core::FFieldNote> Notes = Store.LoadFieldNotes();
				std::erase_if(Notes, [](const Core::FFieldNote& Note) noexcept
				{ return OnPostgres() || Note.App == "keeping"; }); // memory tells the sort of a value by the value, of what the notes say no more
				Store.KeepFieldNotes(Notes);
				Env.Commit();
			});
			CHECK_EQ(Reopen(Storage), std::string());
			CHECK_EQ(Kept(), std::string("keeping.thing.older 1, "));
			CHECK(Host::AppsThatKeepData() == std::set<std::string>{"keeping"}); // every other column is one of a field there is, or the host's
			CHECK_EQ(Delete("keeping", "keeping.thing", "older"), std::string());
			CHECK_EQ(Reopen(Storage), std::string());
			CHECK_EQ(Kept(), std::string());
		});

		Run("kept columns: a field that every record leaves empty is no new one when a server starts with a new version (1124)", []
		{ StartWithEmptyFields(EBefore::Noted); });
		for (const EBefore Before : {EBefore::Unnoted, EBefore::AddedSinceAFailure})
		{
			Run(Before == EBefore::Unnoted ? "kept columns: nor in a database from before the fields were noted (1124)" : "kept columns: nor where the version before went on after a start that failed", [Before]
			{
				if (!OnPostgres())
				{
					Skip("memory has no column nobody has a value in");
					return;
				}
				StartWithEmptyFields(Before);
			});
		}

		Run("kept columns: a column that an upgrade which failed has left empty is that of a new field when it is tried again", []
		{
			FKeptWorld World;
			const st_id Sum = FKeptWorld::Made("keeping.sum", FJsonDoc{{"name", "one"}});
			WriteSum(Sum, {{"mood", nullptr}});
			ChangeNotes([](std::vector<Core::FFieldNote>& Notes) // as if the version before had no mood
			{ std::erase_if(Notes, [](const Core::FFieldNote& Note)
			  { return Note.Table == "keeping_sum" && Note.Column == "mood"; }); });
			CHECK_EQ(World.To("1.1"), std::string()); // which has none either
			CHECK_EQ(World.To("1.2"), std::string());
			CHECK_EQ(SumOf(Sum, "mood"), "calm");
		});

		Run("kept columns: a value that a person gave stays when a server starts with a new version", []
		{
			const FFolder Folder;
			Folder.Put("keeping-1.0");
			FKeptWorld::Look();
			const std::string Storage = Reopenable("keptgiven");
			std::string Why;
			CHECK_EQ(Reopen(Storage), std::string());
			CHECK(Install({"keeping"}, &Why));
			const st_id Sum = FKeptWorld::Made("keeping.sum", FJsonDoc{{"name", "one"}});
			WriteSum(Sum, {{"given", 9}});
			CHECK(Host::Close(Why));
			Folder.Put("keeping-1.1");
			FKeptWorld::Look();
			CHECK_EQ(Reopen(Storage), std::string());
			CHECK_EQ(SumOf(Sum, "given"), 9.0);
		});

		Run("kept columns: servers that start with a new version change a column once, and one ended halfway leaves it as it was", []
		{
			if (!OnPostgres())
			{
				Skip("servers share a database only on PostgreSQL");
				return;
			}
			const std::string Storage = FreshSchema("keptreal");
			const FServerApps Apps;
			Apps.Put("keeping-1.0", "keeping");
			CHECK_EQ(Apps.Start(Storage, {"-i", "keeping"}).Code, 0);
			const auto SortOf = [&](const char* Column)
			{ return Core::MakeStore(Storage)->ColumnSorts().at("keeping_thing").at(Column); };
			const auto CountOf = [&]
			{ return Core::MakeStore(Storage)->Read("keeping_thing", {1}, {"count"}).at(0).at(0).Text(); };
			{
				const std::unique_ptr<Core::IStore> Store = Core::MakeStore(Storage);
				Store->Begin();
				CHECK_EQ(Store->Insert("keeping_thing", {{"count", Core::FVal::OfInt(12)}, {"spare", Core::FVal::OfStr("kept")}}), st_id{1});
				Store->Commit();
			}
			const std::vector<Core::FFieldNote> Before = Core::MakeStore(Storage)->LoadFieldNotes();
			Apps.Put("keeping-1.1p", "keeping");
			{
				FRunningServer Ended(Apps, Storage);
				CHECK(Ended.Says("keeping: the upgrade waits here"));
				CHECK(Has(Ended.Said(), "app 'keeping': the values of 'keeping.thing.count' are stored as float from now on; the whole table is written anew (1 in all)"));
				Ended.Kill();
			}
			CHECK(Core::MakeStore(Storage)->LoadFieldNotes() == Before);
			CHECK(SortOf("count") == Core::EColumnSort::Whole && SortOf("code") == Core::EColumnSort::Whole && CountOf() == "12");
			Apps.Put("keeping-1.0", "keeping");
			CHECK_EQ(Apps.Start(Storage).Code, 0); // the version it was goes on
			Apps.Put("keeping-1.1", "keeping");
			std::string BothSaid;
			{
				Core::FConnections Pool(Core::MakeStore(Storage));
				std::optional<Core::FAppsTurn> Held(std::in_place, Pool); // so that both wait, and start at once
				FRunningServer const One(Apps, Storage);
				FRunningServer const Two(Apps, Storage);
				CHECK(One.Says("for the turn to change the apps") && Two.Says("for the turn to change the apps"));
				Held.reset();
				CHECK(One.Ended() == 0 && Two.Ended() == 0);
				BothSaid = One.Said() + Two.Said();
			}
			const size_t Told = BothSaid.find("'keeping.thing.count' are stored as");
			CHECK(Told != std::string::npos && BothSaid.find("'keeping.thing.count' are stored as", Told + 1) == std::string::npos);
			CHECK(SortOf("count") == Core::EColumnSort::Decimal && SortOf("code") == Core::EColumnSort::Text && CountOf() == "12");
			CHECK_EQ(Core::MakeStore(Storage)->Read("keeping_thing", {1}, {"spare"}).at(0).at(0).Text(), std::string("kept"));
			CHECK_EQ(Core::PlacesKept(*Core::MakeStore(Storage)).count({"keeping_thing", "spare"}), 1U);
		});
	}
} // namespace

namespace
{
	void MountingKeptColumnsTestsEach()
	{
		CarriedOverTests();
		RefusedTests();
		DeletingTests();
		ValueTests();
		InUseTests();
		SwitchedOffTests();
		AtStartTests();
	}
} // namespace

extern const FArea MountingKeptColumnsTests;
constinit const FArea MountingKeptColumnsTests("kept columns", {}, MountingKeptColumnsTestsEach);
