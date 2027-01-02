// Where a field of a data file takes its value from when it is not written there: a record searched for (search="..."), and a
// file packed into the app (file="...").
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Model.h"
#include "Strata/Sdk.h"
#include "basics/KeptToTheEnd.h"
#include "mounting/Apps.h"
#include "mounting/AppsFolder.h"
#include "mounting/DataLoad.h"
#include "records/Environment.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;

struct FTOwner : TModel<FTOwner>
{
	STRATA_MODEL_CLASS(FTOwner)
	static constexpr auto _name = "t.source.owner";

	FChar Name = Char("name").Required();
};

struct FTPlace : TModel<FTPlace>
{
	STRATA_MODEL_CLASS(FTPlace)
	static constexpr auto _name = "t.source.place";
	static constexpr auto _order = "id";

	FChar Name = Char("name").Required();
	FInteger Size = Integer("size");
	FFloat Rate = Float("rate");
	FSelection Kind = Selection("kind", {{"city", "City"}, {"farm", "Farm"}});
	FBoolean Active = Boolean("active").Default(true);
	FMany2one ParentId = Many2one("parent_id", "t.source.place");
	FMany2one OwnerId = Many2one("owner_id", "t.source.owner");
	FOne2many ChildIds = One2many("child_ids", "t.source.place", "parent_id");
};

struct FTThing : TModel<FTThing>
{
	STRATA_MODEL_CLASS(FTThing)
	static constexpr auto _name = "t.source.thing";

	FChar Name = Char("name");
	FInteger Number = Integer("number");
	FText Note = Text("note");
	FHtml Body = Html("body");
	FBinary Image = Binary("image");
	FMany2one PlaceId = Many2one("place_id", "t.source.place");
	FMany2many PlaceIds = Many2many("place_ids", "t.source.place");
	FMany2one OwnerId = Many2one("owner_id", "t.source.owner");
	FMany2many OwnerIds = Many2many("owner_ids", "t.source.owner");
	FReference About = Reference("about", {{"t.source.place", "Place"}, {"t.source.owner", "Owner"}});
};

// A picture of three bytes, one of them zero; and one a byte larger than a data file takes.
static constexpr std::string_view SmallPicture("\x89\0P", 3);

namespace
{
	std::string_view FileOfBytes(size_t Count)
	{
		static Core::TKeptToTheEnd<std::string> const Bytes(Core::LargestPackedFile + 1, 'x');
		return std::string_view(*Bytes).substr(0, Count);
	}
} // namespace

STRATA_STATIC_APP(AppTsource, "tsource", "1.0", "")
{
	App.Register<FTOwner, FTPlace, FTThing>();
	App.Data("data/places.xml", R"xml(<odoo>
	<record id="ada" model="t.source.owner"><field name="name">Ada</field></record>
	<record id="bob" model="t.source.owner"><field name="name">Bob</field></record>
	<record id="land" model="t.source.place"><field name="name">Land</field><field name="size">9</field></record>
	<record id="york" model="t.source.place"><field name="name">York</field><field name="size">3</field><field name="rate">1.5</field><field name="kind">city</field><field name="owner_id" ref="ada"/><field name="parent_id" ref="land"/></record>
	<record id="moor" model="t.source.place"><field name="name">Moor</field><field name="size">3</field><field name="kind">farm</field><field name="owner_id" ref="bob"/><field name="parent_id" ref="land"/></record>
	<record id="gone" model="t.source.place"><field name="name">Gone</field><field name="active" eval="False"/></record>
</odoo>)xml");
	App.Data("static/small.png", SmallPicture);
	App.Data("static/most.txt", FileOfBytes(Core::LargestPackedFile)).Data("static/over.txt", FileOfBytes(Core::LargestPackedFile + 1));
	App.Data("static/note.html", "<p>Written <b>apart</b></p>\n").Data("static/number.txt", " 42\n");
	App.Data("static/action.xml", "<?xml version=\"1.0\"?>\n<!-- not kept -->\n<form><button name=\"%(york)d\"/></form>\n");
	App.Data("static/torn.xml", "<form>\n<group>\n</form>").Data("static/twice.xml", R"(<form a="1" a="2"/>)");
	App.Data("static/empty.txt", "");
}
STRATA_STATIC_APP(AppTsourcemore, "tsourcemore", "1.0", "tsource")
{
	App.Data("static/theirs.txt", "of another app");
}

namespace
{
	// The sample places, and one thing after another made from a data file.
	struct FSources
	{
		Host::FEnvPtr Handle;
		FEnv Env;

		FSources() noexcept(false)
			: Handle((Begin({"tsource", "tsourcemore"}), Host::NewEnv())), Env(Handle.get())
		{
		}
		FSources(const FSources&) = delete;
		FSources& operator=(const FSources&) = delete;
		FSources(FSources&&) = delete;
		FSources& operator=(FSources&&) = delete;
		~FSources() = default;

		// The record a file gives with this <field>, made anew or updated.
		[[nodiscard]] FRecordset Loaded(const std::string& Field) const
		{
			Env.Atomic([&]
			{ Core::LoadDataFile(*Core::Owner(Handle.get()), "tsource", "data/thing.xml", R"(<odoo><record id="thing" model="t.source.thing">)" + Field + "</record></odoo>"); });
			return Env.Ref("tsource.thing");
		}
		// The names of the places some conditions find.
		[[nodiscard]] FStrings Found(const std::string& Conditions) const
		{
			return NamesOf(Loaded(R"(<field name="place_ids" search=")" + Conditions + "\"/>").Related("place_ids"));
		}
	};

	void SearchTests()
	{
		Run("a data file: search= links the record that meets the conditions, none where none does, and refuses to pick among several", [&]
		{
			const FSources World;
			const FRecordset York = World.Loaded(R"(<field name="place_id" search="[('name', '=', 'York')]"/>)");
			CHECK_EQ(York.Get("place_id").AsInt(), World.Env.Ref("tsource.york").Id());
			CHECK(World.Loaded(R"(<field name="place_id" search="[('name', '=', 'Nowhere')]"/>)").Get("place_id").IsNull()); // and what it held is gone
			CHECK_ERROR("app 'tsource', data/thing.xml, search= of field 'place_id' of t.source.thing: several records of t.source.place meet the conditions", World.Loaded(R"(<field name="place_id" search="[('size', '=', 3)]"/>)"));
			// A value is compared as it is written: nothing in it is run or read as a part of the statement.
			CHECK(World.Loaded(R"(<field name="place_id" search="[('name', '=', 'York\' or 1=1 --')]"/>)").Get("place_id").IsNull());
		});

		Run("a data file: search= in a field that lists records gives it all that are found, and none when none is", [&]
		{
			const FSources World;
			CHECK_EQ(World.Found("[('size', '=', 3)]"), (FStrings{"York", "Moor"}));
			CHECK_EQ(World.Found("[]"), (FStrings{"Land", "York", "Moor"})); // not the archived one
			CHECK_EQ(World.Found("[('name', '=', 'Nowhere')]"), FStrings{});
			const FContextScope Archived = World.Env.WithContext({{"active_test", false}}); // a list read as usual leaves them out as well
			CHECK_EQ(World.Found("[('active', '=', False)]"), (FStrings{"Gone"}));
		});

		Run("a data file: search= takes the conditions Odoo writes, with every kind of value", [&]
		{
			const FSources World;
			const std::vector<std::pair<std::string, FStrings>> Cases{
				{"['|', ('name', '=', 'York'), ('size', '&gt;', 5)]", {"Land", "York"}},
				{"['&amp;', ('size', '=', 3), '!', ('name', '=', 'York')]", {"Moor"}},
				{"[('size', '=', 3), ('kind', '=', 'city')]", {"York"}},
				{"['!', '|', ('name', '=', 'York'), ('name', '=', 'Moor'), ('size', '=', 9)]", {"Land"}},
				{"[('name', 'in', ['York', 'Land'])]", {"Land", "York"}},
				{"[('name', 'not in', ['York', 'Land'])]", {"Moor"}},
				{"[('name', 'not in', ['York', 'Land']), ('size', '=', 3)]", {"Moor"}},
				{"[('size', 'in', [9, 4])]", {"Land"}},
				{"[('size', 'not in', [9, 4])]", {"York", "Moor"}},
				{"[('name', 'in', [])]", {}},
				{"[('kind', 'in', ['farm', False])]", {"Land", "Moor"}},
				{"[('rate', '=', 1.5)]", {"York"}},
				{"[('kind', '=', None)]", {"Land"}},
				{"[('id', '=', ref('york'))]", {"York"}},
				{"[('id', 'child_of', ref('land'))]", {"Land", "York", "Moor"}},
				{"[('parent_id', 'in', ref('land'))]", {"York", "Moor"}},
				{"[('parent_id', 'child_of', [ref('land')])]", {"York", "Moor"}},
				{"[('id', 'parent_of', [ref('york')])]", {"Land", "York"}},
				{"[('owner_id.name', '=ilike', 'a%')]", {"York"}},
				{"[('child_ids', 'any', [('name', '=', 'Moor')])]", {"Land"}},
				{"[('child_ids', 'not any', [('name', '=', 'Moor')]), ('size', '=', 3)]", {"York", "Moor"}},
			};
			for (const auto& [Conditions, Names] : Cases)
			{
				CHECK_EQ(World.Found(Conditions), Names);
			}
		});

		Run("a data file: what is no search condition is refused, with where it stands", [&]
		{
			const FSources World;
			const std::vector<std::pair<std::string, const char*>> Cases{
				{"", "search=\"\": it ends too soon"},
				{"'York'", "search conditions are a list"},
				{"[uid]", "'uid' is not known"},
				{"[('name', '=', 'York'), '|']", "the search conditions are incomplete"},
				{"['|', ('name', '=', 'York')]", "the search conditions are incomplete"},
				{"['!']", "the search conditions are incomplete"},
				{"[('child_ids', 'any', ['|', ('size', '=', 1)]), ('size', '=', 3)]", "the search conditions are incomplete"},
				{"['or', ('name', '=', 'York')]", "between search conditions only"},
				{"[('name', '=')]", "a search condition is (field, operator, value)"},
				{"[('name', '=', 'York', 1)]", "a search condition is (field, operator, value)"},
				{"[(1, '=', 1)]", "a search condition is (field, operator, value)"},
				{"[('name', 1, 1)]", "a search condition is (field, operator, value)"},
				{"[3]", "a search condition is (field, operator, value)"},
				{"[{'name': 1, 'b': 2}]", "a search condition is (field, operator, value)"},
				{"[('name', '~', 'York')]", "'~' is not a search operator; use ="},
				{"[('name', '=', ['York'])]", "what 'name' is compared with is no single value"},
				{"[('id', '=', [1, 2])]", "what 'id' is compared with is no single value"},
				{"[('name', '=', {})]", "what 'name' is compared with is no single value"},
				{"[('name', 'in', [['York']])]", "what 'name' is compared with is no single value"},
				{"[('id', 'child_of', ['York'])]", "what 'id' is compared with is no single value"},
				{"[('child_ids', 'any', 'York')]", "search conditions are a list"},
				{"[('colour', '=', 'red')]", "colour"},
				{"[('id', '=', ref('nowhere'))]", "there is no record with the external id 'tsource.nowhere'"},
			};
			for (const auto& [Conditions, Why] : Cases)
			{
				CHECK_ERROR(Why, World.Found(Conditions));
				CHECK_ERROR("app 'tsource', data/thing.xml, search= of field 'place_ids' of t.source.thing: ", World.Found(Conditions));
			}
		});

		Run("a data file: search= with model= and use= gives another field of what is found, where it fits", [&]
		{
			const FSources World;
			const st_id Ada = World.Env.Ref("tsource.ada").Id();
			CHECK_EQ(World.Loaded(R"(<field name="owner_id" model="t.source.place" use="owner_id" search="[('name', '=', 'York')]"/>)").Get("owner_id").AsInt(), Ada);
			CHECK_EQ(NamesOf(World.Loaded(R"(<field name="owner_ids" model="t.source.place" use="owner_id" search="[]"/>)").Related("owner_ids")), (FStrings{"Ada", "Bob"})); // one has none
			CHECK_EQ(World.Loaded(R"(<field name="name" model="t.source.place" use="name" search="[('size', '=', 9)]"/>)").Get("name").AsStr(), "Land");
			CHECK_EQ(World.Loaded(R"(<field name="number" model="t.source.owner" use="id" search="[('name', '=', 'Ada')]"/>)").Get("number").AsInt(), Ada);
			CHECK_EQ(World.Loaded(R"(<field name="name" model="t.source.place" use="name" search="[('size', '=', -1)]"/>)").Get("name").AsStr(), ""); // none is found
			CHECK(World.Loaded(R"(<field name="owner_id" model="t.source.place" use="owner_id" search="[('size', '=', -1)]"/>)").Get("owner_id").IsNull());
			CHECK(World.Loaded(R"(<field name="about" model="t.source.owner" search="[('name', '=', 'Nobody')]"/>)").Get("about").IsNull());
			CHECK_EQ(World.Loaded(R"(<field name="about" model="t.source.owner" search="[('name', '=', 'Ada')]"/>)").Get("about").AsStr(), "t.source.owner," + std::to_string(Ada));
			const std::vector<std::pair<const char*, const char*>> Refused{
				{R"(<field name="owner_id" model="t.source.place" search="[('name', '=', 'York')]"/>)", "what is found is not what the field takes: records of t.source.place"},
				{R"(<field name="owner_ids" model="t.source.place" search="[]"/>)", "what is found is not what the field takes"},
				{R"(<field name="owner_id" model="t.source.place" use="parent_id" search="[]"/>)", "what is found is not what the field takes: 'parent_id' of t.source.place"},
				{R"(<field name="owner_id" model="t.source.place" use="size" search="[]"/>)", "what is found is not what the field takes"},
				{R"(<field name="number" model="t.source.place" use="owner_id" search="[]"/>)", "what is found is not what the field takes"},
				{R"(<field name="name" model="t.source.place" use="child_ids" search="[]"/>)", "what is found is not what the field takes"},
				{R"(<field name="name" model="t.source.place" use="colour" search="[]"/>)", "model 't.source.place' has no field 'colour' to use"},
				{R"(<field name="name" search="[]"/>)", "say whose are looked for with model="},
				{R"(<field name="name" model="t.nothing" search="[]"/>)", "there is no model 't.nothing'"}};
			for (const auto& [Field, Why] : Refused)
			{
				CHECK_ERROR(Why, World.Loaded(Field));
			}
		});
	}

	void FormerlyTests()
	{
		Run("a data file: formerly= takes over the record another app gave, once, and refuses what is no such record", [&]
		{
			const FSources World;
			const auto Load = [&](const std::string& App, const std::string& Text)
			{ World.Env.Atomic([&]
			  { Core::LoadDataFile(*Core::Owner(World.Handle.get()), App, "data/moved.xml", "<odoo>" + Text + "</odoo>"); }); };
			const st_id York = World.Env.Ref("tsource.york").Id();
			const auto Town = [](const std::string& Id, const std::string& Formerly)
			{ return "<record id=\"" + Id + "\" formerly=\"" + Formerly + R"(" model="t.source.place"><field name="name">Town</field></record>)"; };
			Load("tsourcemore", Town("town", "tsource.york"));
			CHECK_EQ(World.Env.Ref("tsourcemore.town").Id(), York);
			CHECK_EQ(World.Env.Ref("tsourcemore.town").Get("name").AsStr(), "Town");
			CHECK_EQ(World.Env.Ref("tsourcemore.town").Get("size").AsInt(), int64_t{3}); // what the file does not say stays
			CHECK(World.Env.Ref("tsource.york", false).IsEmpty());
			// Read again it is only updated; where the new id has its record, one that has the old id keeps it.
			Load("tsourcemore", Town("town", "tsource.york"));
			CHECK_EQ(World.Env.Ref("tsourcemore.town").Id(), York);
			Load("tsourcemore", Town("town", "tsource.moor"));
			CHECK_EQ(World.Env.Ref("tsourcemore.town").Id(), York);
			CHECK(!World.Env.Ref("tsource.moor", false).IsEmpty());
			// Under another name in its own app, and one that never was.
			Load("tsource", Town("heath", "tsource.moor"));
			CHECK(World.Env.Ref("tsource.moor", false).IsEmpty() && World.Env.Ref("tsource.heath").Get("size").AsInt() == 3);
			Load("tsource", Town("fresh", "tsource.never"));
			CHECK(World.Env.Ref("tsource.fresh").Get("size").IsNull());
			CHECK_ERROR("app 'tsource', data/moved.xml: formerly=\"tsource.ada\" is a record of t.source.owner, not of t.source.place", Load("tsource", Town("ada2", "tsource.ada")));
			for (const char* Wrong : {"york", ".york", "", "tsource.same"})
			{
				CHECK_ERROR("names the external id the record had in another app", Load("tsource", Town("same", Wrong)));
			}
			// A menu's entry moves too.
			Load("tsource", R"(<menuitem id="menu_old" name="Old"/>)");
			const st_id Menu = World.Env.Ref("tsource.menu_old").Id();
			Load("tsourcemore", R"(<menuitem id="menu_new" formerly="tsource.menu_old" name="New"/>)");
			CHECK_EQ(World.Env.Ref("tsourcemore.menu_new").Id(), Menu);
		});
	}

	void PackedFileTests()
	{
		Run("a data file: file= puts what a file of the app holds into the record: bytes, HTML, text, XML with its external ids", [&]
		{
			const FSources World;
			CHECK_EQ(World.Loaded(R"(<field name="image" type="base64" file="tsource/static/small.png"/>)").Get("image").AsStr(), SmallPicture);
			CHECK_EQ(World.Loaded(R"(<field name="image" file="tsource/static/small.png"/>)").Get("image").AsStr(), SmallPicture);
			CHECK_EQ(World.Loaded(R"(<field name="note" type="text" file="tsource/static/note.html"/>)").Get("note").AsStr(), "<p>Written <b>apart</b></p>\n");
			CHECK_EQ(World.Loaded(R"(<field name="body" type="html" file="tsource/static/note.html"/>)").Get("body").AsStr(), "<p>Written <b>apart</b></p>\n");
			CHECK_EQ(World.Loaded(R"(<field name="number" file="tsource/static/number.txt"/>)").Get("number").AsInt(), int64_t{42});
			CHECK_EQ(World.Loaded(R"(<field name="note" type="xml" file="tsource/static/action.xml"/>)").Get("note").AsStr(), "<form><button name=\"" + std::to_string(World.Env.Ref("tsource.york").Id()) + "\"/></form>");
			CHECK_EQ(World.Loaded(R"(<field name="note" type="text" file="tsource/static/most.txt"/>)").Get("note").AsStr().size(), size_t{1024} * 1024);
			CHECK_EQ(World.Loaded(R"(<field name="note" type="char" file="tsource/static/empty.txt"/>)").Get("note").AsStr(), "");
			// The bytes themselves, as Odoo writes them in the file.
			CHECK_EQ(World.Loaded("<field name=\"image\" type=\"base64\">\n\t\tiQ\n\t\tBR </field>").Get("image").AsStr(), std::string_view("\x89\0Q", 3));
		});

		Run("a data file: file= reads a file packed into its own app, and no other", [&]
		{
			const FSources World;
			for (const char* Path : {"", "static/small.png", "tsource/static/none.png", "tsource/data/places.xml", "tsource/static/../static/small.png", "/tsource/static/small.png", "tsource/static/small.png/",
			                         "tsource\\static\\small.png", "tsourcemore/static/theirs.txt", "base/static/icon.svg", "../strata.conf", "C:/Windows/win.ini", "/etc/passwd", "tsource/static"})
			{
				CHECK_ERROR(std::string("app 'tsource', data/thing.xml, file= of field 'note' of t.source.thing: there is no file '") + Path + "' in the app", World.Loaded(std::string(R"(<field name="note" type="text" file=")") + Path + "\"/>"));
			}
			const std::vector<std::pair<const char*, const char*>> Refused{
				{R"(<field name="note" type="text" file="tsource/static/over.txt"/>)", "has 1048577 bytes; a data file takes one of 1048576 at the most"},
				{R"(<field name="note" type="text" file="tsource/static/small.png"/>)", "the file is not UTF-8 text"},
				{R"(<field name="note" type="xml" file="tsource/static/torn.xml"/>)", "it is not well-formed XML"},
				{R"(<field name="note" type="xml" file="tsource/static/torn.xml"/>)", "(line 3)"},
				{R"(<field name="note" type="xml" file="tsource/static/twice.xml"/>)", "has the attribute 'a' twice"},
				{R"(<field name="note" type="list" file="tsource/static/note.html"/>)", "type=\"list\" takes no file="},
				{R"(<field name="number" file="tsource/static/note.html"/>)", "is not a whole number"},
				{R"(<field name="note" type="base64" file="tsource/static/small.png"/>)", "field 't.source.thing.note' expects text"},
				{R"(<field name="image" file="tsource/static/small.png"/><field name="note" type="text" file="tsource/static/none.png"/>)", "data/thing.xml, file= of field 'note' of t.source.thing: there is no file"},
				{R"(<field name="image" type="base64">no base64!</field>)", "the text is not base64"}};
			for (const auto& [Field, Why] : Refused)
			{
				CHECK_ERROR(Why, World.Loaded(Field));
			}
			CHECK(World.Env.Ref("tsource.thing", false).IsEmpty());
		});

		Run("a data file: the build packs what app.json lists under \"files\", in a folder of static/ and larger than a menu's picture too", [&]
		{
			Begin({});
			const FFolder Folder;
			Folder.Put("packing");
			FStrings Errors;
			CHECK_EQ(Host::LookAgain(Errors), (FStrings{"packing"}));
			CHECK_EQ(Errors, FStrings{});
			CHECK(Install({"packing"}));
			const Host::FEnvPtr Handle = Host::NewEnv();
			const FEnv Env(Handle.get());
			CHECK_EQ(Env.Ref("packing.apart").Get("value").AsStr(), "Kept in a folder of its own.");
			CHECK_EQ(Env.Ref("packing.large").Get("value").AsStr().size(), size_t{70000});
		});
	}

	void MountingFieldSourceTestsEach()
	{
		SearchTests();
		FormerlyTests();
		PackedFileTests();
	}
} // namespace

extern const FArea MountingFieldSourceTests;
constinit const FArea MountingFieldSourceTests("field sources", {&AppTsource, &AppTsourcemore}, MountingFieldSourceTestsEach);
