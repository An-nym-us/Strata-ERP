// What an upgrade finds by the notes of the fields that keep values (src/mounting/FieldNotes.h), one sort of change after another:
// the notes and the values are put into the database by hand, and held against the classes of tests/fixtures/Keeping.cpp's app.
#include "Harness.h"
#include "Strata/Base.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "mounting/FieldNotes.h"
#include "mounting/KeptData.h"
#include "mounting/KeptWorld.h"
#include "records/Database.h"
#include "records/Environment.h"
#include "storage/Store.h"
#include "worlds/LoginWorld.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace Strata::Core;

namespace
{
	using FNotes = std::vector<FFieldNote>;

	// Works with the store and the classes of now; nothing of it stays unless the work commits.
	void Within(const std::function<void(Core::FEnv&)>& Work)
	{
		AsSystem([&](Strata::FEnv& Env)
		{ Work(*Core::Owner(Env.Raw())); });
	}
	FFieldNote& NoteAt(FNotes& Notes, const std::string& Table, const std::string& Column)
	{
		const auto Found = std::ranges::find_if(Notes, [&](const FFieldNote& Note)
		{ return Note.Table == Table && Note.Column == Column; });
		if (Found == Notes.end())
		{
			throw FError("nothing is noted of " + Table + "." + Column);
		}
		return *Found;
	}
	bool HasNote(const FNotes& Notes, const std::string& Table, const std::string& Column)
	{
		return std::ranges::any_of(Notes, [&](const FFieldNote& Note)
		{ return Note.Table == Table && Note.Column == Column; });
	}
	FVal Decimals(double Number) noexcept
	{
		FVal Out;
		Out.Type = ST_FLOAT;
		Out.FloatValue = Number;
		return Out;
	}
	// What `Work` is refused with, or "".
	std::string RefusalOf(const std::function<void()>& Work)
	{
		try
		{
			Work();
		}
		catch (const FError& Problem)
		{
			return Problem.what();
		}
		return "";
	}

	// A value in a column, and what the field was when that was last noted.
	struct FHeldAs
	{
		const char* Table;
		const char* Column;
		st_id Record;
		FVal Value;
		const char* Kind;
		const char* Detail;
	};
	// What an upgrade to the version there is says of it.
	std::string Refusal(const FHeldAs& Held, const std::vector<FMovedColumn>& Moved = {}, const std::set<std::string>& Off = {})
	{
		std::string Said;
		Within([&](Core::FEnv& Env)
		{
			FNotes Notes = Env.Store().LoadFieldNotes();
			FFieldNote& Note = NoteAt(Notes, Held.Table, Held.Column);
			Note.Kind = Held.Kind;
			Note.Detail = Held.Detail;
			Env.Store().KeepFieldNotes(Notes);
			Env.Store().Update(Held.Table, {Held.Record}, {{Held.Column, Held.Value}});
			Said = RefusalOf([&]
			{ RequireValuesFit(Env.Store(), *Env.ModelRegistry, Moved, Off); });
		});
		return Said;
	}

	void FewerValuesTests()
	{
		Run("kept columns: values are held against a field only where it took more before, of each kind of field", []
		{
			FKeptWorld World;
			const st_id Sum = FKeptWorld::Made("keeping.sum", FJsonDoc{{"name", "one"}});
			CHECK_EQ(World.To("1.1"), std::string());
			const FVal Long = FVal::OfStr("toolong"); // the size takes five letters
			const auto Size = [&](const char* Kind, const char* Detail)
			{ return FHeldAs{.Table = "keeping_thing", .Column = "size", .Record = World.First, .Value = Long, .Kind = Kind, .Detail = Detail}; };
			CHECK_EQ(Refusal(Size("char", "5")), std::string()); // it took no more before: what does not fit came some other way, and stops nobody
			CHECK_EQ(Refusal(Size("char", "3")), std::string());
			CHECK(Has(Refusal(Size("char", "6")), "'keeping.thing.size' takes fewer values than before (char), and 1 record holds"));
			CHECK(Has(Refusal(Size("char", "")), "'keeping.thing.size'"));
			CHECK(Has(Refusal(Size("selection", "toolong\n")), "'keeping.thing.size' is of the type char and was of the type selection"));
			CHECK_EQ(Refusal(Size("char", ""), {}, {"away"}), std::string()); // asked once every app is back
			CHECK_EQ(Refusal(Size("char", "5"), {FMovedColumn{.Table = "keeping_thing", .From = "nowhere", .To = "size"}}), std::string());

			const auto Weight = [&](double Number, const char* Detail) noexcept
			{ return FHeldAs{.Table = "keeping_sum", .Column = "weight", .Record = Sum, .Value = Decimals(Number), .Kind = "float", .Detail = Detail}; };
			CHECK(Has(Refusal(Weight(1.234, "3")), "'keeping.sum.weight' takes fewer values"));
			CHECK_EQ(Refusal(Weight(1.25, "3")), std::string());
			CHECK_EQ(Refusal(Weight(1.234, "2")), std::string());

			const auto Colour = [&](const char* Kind, const char* Detail)
			{ return FHeldAs{.Table = "keeping_thing", .Column = "colour", .Record = World.First, .Value = FVal::OfStr("blue"), .Kind = Kind, .Detail = Detail}; };
			CHECK_EQ(Refusal(Colour("selection", "red\n")), std::string());
			CHECK_EQ(Refusal(Colour("selection", "green\nred\n")), std::string()); // the same ones in another order
			CHECK(Has(Refusal(Colour("selection", "red\nblue\n")), "'keeping.thing.colour' takes fewer values"));
			CHECK(Has(Refusal(Colour("selection", "een\n")), "'keeping.thing.colour'")); // the end of one is none of them
			CHECK(Has(Refusal(Colour("char", "")), "'keeping.thing.colour' is of the type selection and was of the type char"));

			const auto About = [&](const char* Detail)
			{ return FHeldAs{.Table = "keeping_sum", .Column = "about", .Record = Sum, .Value = FVal::OfStr("res.users,1"), .Kind = "reference", .Detail = Detail}; };
			CHECK(Has(Refusal(About("res.partner\nres.users\n")), "'keeping.sum.about' takes fewer values"));
			CHECK_EQ(Refusal(About("res.partner\n")), std::string());

			const auto Maker = [&](const char* Detail) noexcept
			{ return FHeldAs{.Table = "keeping_thing", .Column = "create_uid", .Record = World.First, .Value = FVal::OfInt(1), .Kind = "many2one", .Detail = Detail}; };
			CHECK(Has(Refusal(Maker("res_partner")), "'keeping.thing.create_uid' takes fewer values"));
			CHECK_EQ(Refusal(Maker("res_users")), std::string());

			CHECK_EQ(Refusal({.Table = "keeping_thing", .Column = "doubled", .Record = World.First, .Value = Long, .Kind = "char", .Detail = ""}), std::string()); // it is worked out again
		});
	}

	// Makes a column hold this value and noted as of this kind, as an earlier version would have it, asks `Look`, and makes it
	// what it was.
	void Turned(const FHeldAs& Held, uint32_t Type, uint32_t TypeNow, const std::function<void(Core::FEnv&)>& Look)
	{
		Within([&](Core::FEnv& Env)
		{
			const auto Change = [&](uint32_t To, const FVal& Value, const FNotes& Notes)
			{
				IStore& Store = Env.Store(); // another one after each commit
				Store.ChangeColumn({.Table = Held.Table, .Column = Held.Column, .Type = To, .Digits = -1, .bEmptied = true}, [] {});
				Store.Update(Held.Table, {Held.Record}, {{Held.Column, Value}});
				Store.KeepFieldNotes(Notes);
				Env.Commit();
				Env.OwningDatabase->Connections.NoteTablesGone();
			};
			const FNotes Before = Env.Store().LoadFieldNotes();
			FNotes Notes = Before;
			NoteAt(Notes, Held.Table, Held.Column).Kind = Held.Kind;
			Change(Type, Held.Value, Notes);
			Look(Env);
			Change(TypeNow, FVal{}, Before);
		});
	}
	std::string TurnRefused(const FHeldAs& Held, uint32_t Type, uint32_t TypeNow)
	{
		std::string Said;
		Turned(Held, Type, TypeNow, [&](Core::FEnv& Env)
		{ Said = RefusalOf([&]
		  { CHECK(WorkOutColumnChanges(Env.Store(), *Env.ModelRegistry).empty()); }); });
		return Said;
	}
	bool IsCarried(const FHeldAs& Held, uint32_t Type, uint32_t TypeNow)
	{
		std::vector<FColumnChange> Found;
		Turned(Held, Type, TypeNow, [&](Core::FEnv& Env)
		{ Found = WorkOutColumnChanges(Env.Store(), *Env.ModelRegistry); });
		return Found.size() == 1 && Found.front().Column == Held.Column && !Found.front().bEmptied;
	}

	void ColumnChangeTests()
	{
		Run("kept columns: only a whole number that counts something is carried over, and only into numbers with decimals and plain texts", []
		{
			FKeptWorld World;
			CHECK_EQ(World.To("1.1"), std::string());
			FVal Yes = FVal::OfInt(1);
			Yes.Type = ST_BOOL;
			const auto Held = [&](const char* Column, const FVal& Value, const char* Kind)
			{ return FHeldAs{.Table = "keeping_thing", .Column = Column, .Record = World.First, .Value = Value, .Kind = Kind, .Detail = ""}; };
			CHECK(IsCarried(Held("size", FVal::OfInt(12345), "integer"), ST_F_INT, ST_F_CHAR));
			CHECK(IsCarried(Held("note", FVal::OfInt(5), "integer"), ST_F_INT, ST_F_TEXT));
			CHECK(IsCarried(Held("count", FVal::OfInt(5), "integer"), ST_F_INT, ST_F_FLOAT));
			CHECK(Has(TurnRefused(Held("size", FVal::OfInt(123456), "integer"), ST_F_INT, ST_F_CHAR), "'keeping.thing.size' is of the type char and was of the type integer, and 1 record holds")); // six digits
			CHECK(Has(TurnRefused(Held("size", FVal::OfInt(5), "many2one"), ST_F_INT, ST_F_CHAR), "was of the type many2one"));
			CHECK(Has(TurnRefused(Held("size", Yes, "boolean"), ST_F_BOOL, ST_F_CHAR), "was of the type boolean"));
			CHECK(Has(TurnRefused(Held("count", Yes, "boolean"), ST_F_BOOL, ST_F_FLOAT), "'keeping.thing.count' is of the type float and was of the type boolean"));
			CHECK_EQ(TurnRefused(Held("size", FVal::OfInt(123456), "char"), ST_F_INT, ST_F_CHAR), std::string()); // it was so when the app was set up
		});
		Run("kept columns: a whole number is not carried over into HTML", []
		{
			FKeptWorld World;
			CHECK_EQ(World.To("1.1h"), std::string());
			CHECK(Has(TurnRefused({.Table = "keeping_thing", .Column = "note", .Record = World.First, .Value = FVal::OfInt(5), .Kind = "integer", .Detail = ""}, ST_F_INT, ST_F_HTML), "'keeping.thing.note' is of the type html and was of the type integer"));
		});
		Run("kept columns: the values are looked at once more when their column is changed", []
		{
			FKeptWorld World;
			CHECK_EQ(World.To("1.1"), std::string());
			const FHeldAs Written{.Table = "keeping_thing", .Column = "size", .Record = World.First, .Value = FVal::OfInt(123456), .Kind = "integer", .Detail = ""}; // since the first look
			Turned(Written, ST_F_INT, ST_F_CHAR, [](Core::FEnv& Env)
			{ CHECK(Has(RefusalOf([&]
			  { MakeColumnChanges(Env.Store(), *Env.ModelRegistry, {{.Table = "keeping_thing", .Column = "size", .Type = ST_F_CHAR, .Digits = -1, .bEmptied = false}}); }),
				        "'keeping.thing.size' is of the type char and was of the type integer")); });
		});
	}

	// The notes after they were renewed, when `Edit` had changed those there were.
	FNotes Renewed(const std::function<void(FNotes&)>& Edit, const std::vector<FMovedColumn>& Moved = {}, const std::set<std::string>& Off = {})
	{
		FNotes Out;
		Within([&](Core::FEnv& Env)
		{
			FNotes Notes = Env.Store().LoadFieldNotes();
			Edit(Notes);
			Env.Store().KeepFieldNotes(Notes);
			RenewFieldNotes(Env.Store(), *Env.ModelRegistry, Moved, Off);
			Out = Env.Store().LoadFieldNotes();
		});
		return Out;
	}

	void NotesTests()
	{
		Run("kept columns: a note is made of each field that keeps values of its own, and of no other", []
		{
			FKeptWorld World;
			CHECK_EQ(World.To("1.1"), std::string());
			Within([](Core::FEnv& Env)
			{
				size_t Fields = 0;
				for (const FFieldNote& Note : Env.Store().LoadFieldNotes())
				{
					const FModelClass* const Model = Env.ModelRegistry->Get(FindPermanentName(Note.Model));
					if (Note.bGone || Model == nullptr || Note.Field.empty())
					{
						continue;
					}
					const FField* const Field = Model->FieldNamed(FindPermanentName(Note.Field));
					CHECK(Field != nullptr && !Model->bAbstract && !Field->bInherited && !Note.Table.empty());
					CHECK(Field == nullptr || (Field->Type == ST_F_MANY2MANY ? !Field->Computed() && Note.Column.empty() : Field->Stored() && !IsMany(Field->Type)));
					++Fields;
				}
				CHECK(Fields > 100);
				const auto Places = PlacesKept(Env.Store());
				CHECK(Places.contains({"keeping_thing", "spare"}) && !Places.contains({"keeping_thing", "name"}));
			});
			for (const FFieldNote& Note : Renewed([](FNotes&) {}))
			{ // the host's own tables and those of links have no records of a model
				CHECK(!Note.Table.starts_with("strata_") && (Note.Table != "keeping_links" || Note.Column.empty()));
			}
		});

		Run("kept columns: a note stays, goes or is made as its app is there, switched off or without the field", []
		{
			FKeptWorld World;
			CHECK_EQ(World.To("1.1"), std::string());
			const std::set<std::string> Away{"away"};
			const auto WithoutSpare = [](FNotes& Notes)
			{ std::erase_if(Notes, [](const FFieldNote& Note)
			  { return Note.Column == "spare"; }); };
			CHECK(HasNote(Renewed(WithoutSpare), "keeping_thing", "spare"));
			CHECK(!HasNote(Renewed(WithoutSpare, {}, Away), "keeping_thing", "spare")); // it may be of the app that is away
			CHECK(!HasNote(Renewed([](FNotes&) {}, {{.Table = "keeping_thing", .From = "spare", .To = "name"}}), "keeping_thing", "spare"));
			CHECK(HasNote(Renewed([](FNotes&) {}, {{.Table = "res_partner", .From = "spare", .To = "name"}}), "keeping_thing", "spare"));

			const auto SizeWas = [](const char* Detail)
			{ return [Detail](FNotes& Notes)
			  { NoteAt(Notes, "keeping_thing", "size").Detail = Detail; }; };
			const auto SizeIs = [](FNotes Notes)
			{ return NoteAt(Notes, "keeping_thing", "size").Detail; };
			CHECK_EQ(SizeIs(Renewed(SizeWas(""), {}, Away)), std::string()); // its values are still to be looked at
			CHECK_EQ(SizeIs(Renewed(SizeWas(""))), std::string("5"));
			CHECK_EQ(SizeIs(Renewed(SizeWas("3"), {}, Away)), std::string("5"));
			const auto Kind = [](FNotes Notes)
			{ return NoteAt(Notes, "keeping_thing", "size").Kind; };
			CHECK_EQ(Kind(Renewed([](FNotes& Notes)
			{ NoteAt(Notes, "keeping_thing", "size").Kind = "text"; },
			                      {}, Away)),
			         std::string("text"));

			const auto OfAway = [](FNotes& Notes)
			{ Notes.push_back(NoteOf("away", "away.thing", "x", "away_thing", "x")); };
			FNotes Left = Renewed(OfAway, {}, Away);
			CHECK(!NoteAt(Left, "away_thing", "x").bGone);
			Left = Renewed(OfAway);
			CHECK(NoteAt(Left, "away_thing", "x").bGone);
			Left = Renewed([](FNotes& Notes) { // a link to records of a model that is gone too
				FFieldNote& Spare = NoteAt(Notes, "keeping_thing", "spare");
				Spare.bGone = false;
				Spare.Kind = "many2one";
				Spare.Detail = "not_there";
			});
			CHECK(NoteAt(Left, "keeping_thing", "spare").bGone);
		});
	}

	void PlaceTests()
	{
		Run("kept columns: what a class of now or an app that is switched off keeps something in is in use, and nothing else is", []
		{
			const FKeptWorld World;
			Within([](Core::FEnv& Env)
			{
				const FRegistry& Today = *Env.ModelRegistry;
				FNotes Notes{NoteOf("away", "away.thing", "x", "away_thing", "x"), NoteOf("away", "away.thing", "links", "away_links", ""), NoteOf("away", "away.thing", "old", "away_thing", "old")};
				Notes.back().bGone = true;
				const FPlacesInUse InUse(Today, Notes, {"away"}, {});
				const FField& Links = *Today.Get(FindPermanentName("keeping.thing"))->FieldNamed(FindPermanentName("partner_ids"));
				const std::vector<std::pair<std::string, std::string>> Used{{"keeping_thing", ""}, {"keeping_thing", "id"}, {"keeping_thing", "name"}, {"keeping_links", ""}, {"keeping_links", "id"}, {"keeping_links", Links.RelationColumn1}, {"keeping_links", Links.RelationColumn2}, {"away_thing", "x"}, {"away_thing", ""}, {"away_thing", "old"}, {"away_links", "whichever"}};
				for (const auto& [Table, Column] : Used)
				{
					CHECK(!InUse.UsedBy(Table, Column).empty());
				}
				const std::vector<std::pair<std::string, std::string>> Free{{"keeping_thing", "spare_before"}, {"keeping_links", "other"}, {"nothing", ""}, {"nothing", "id"}, {"nothing", "name"}, {"away_thing", "y"}};
				for (const auto& [Table, Column] : Free)
				{
					CHECK_EQ(InUse.UsedBy(Table, Column), std::string());
				}
				const auto Abstract = std::ranges::find_if(Today.AllModels(), [](const auto& Model) noexcept
				{ return Model->bAbstract; });
				CHECK(Abstract != Today.AllModels().end() && InUse.UsedBy((*Abstract)->Table, "").empty()); // it keeps no records
				CHECK(InUse.HasField("keeping.thing", "name") && InUse.HasField("keeping.thing", "") && InUse.HasField("away.thing", "x"));
				CHECK(!InUse.HasField("keeping.thing", "x") && !InUse.HasField("keeping.nothing", "") && !InUse.HasField("away.thing", "old") && !InUse.HasField("away.thing", "name") && !InUse.HasField("away.other", "x"));
			});
		});

		Run("kept columns: with an app go what its versions left and the links into its tables, and nothing that is in use", []
		{
			FFieldNote Left = NoteOf("one", "one.thing", "left", "one_thing", "left");
			FFieldNote Into = NoteOf("two", "two.thing", "one_id", "two_thing", "one_id");
			FFieldNote Other = NoteOf("two", "two.thing", "other", "two_thing", "other");
			Left.bGone = Into.bGone = Other.bGone = true;
			Into.Kind = "many2one";
			Into.Detail = "one_thing";
			FFieldNote Living = Into;
			Living.Column = "still_id";
			Living.bGone = false;
			const FNotes Going{Left, Into};
			CHECK(KeptThatGo({NoteOf("one", "one.thing", "name", "one_thing", "name"), Left, Into, Other, Living}, "one", {"one_thing"}) == Going);

			// A model of which nobody has a class goes by its note alone, and what is left of links into its table with it.
			FFieldNote Whole = NoteOf("one", "one.thing", "", "one_thing", RecordsColumn);
			Whole.bGone = true;
			const FNotes All{Whole, Into, Other, Living};
			CHECK((KeptThatGo(All, "one", {}) == FNotes{Whole, Into}));
			CHECK_EQ(KeptThatGo(All, "two", {}).size(), size_t{2});
			const std::shared_ptr<FRegistry> Today = MakeRegistry({"base"});
			CHECK((ModelsKept(*Today, All) == FStrings{"one.thing"}));
			Whole.Model = "res.partner"; // a table it had before
			CHECK(ModelsKept(*Today, {Whole}).empty());
		});
	}

	void MountingFieldNotesTestsEach()
	{
		FewerValuesTests();
		ColumnChangeTests();
		NotesTests();
		PlaceTests();
	}
} // namespace

extern const FArea MountingFieldNotesTests;
constinit const FArea MountingFieldNotesTests("field notes", {}, MountingFieldNotesTestsEach);
