// Studio: what may be arranged on a screen of the ERP beyond moving and calling things (apps/studio, Changes.h and ScreenRules.h): that
// arrangements from before give the layer they always gave, what is shown, asked for or locked only sometimes, the columns of lines, how a
// field looks, what can be done on a screen and the bar over a board; and that all of it stays right while apps come, change and go.
#include "StudioWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Host.h"
#include "Strata/Server.h"

#include <pugixml.hpp>

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StudioTests;

namespace
{
	// The XML of Studio's own view on this screen.
	std::string LayerOn(st_id View)
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{ Out = std::string(Base::Search(Env["ir.ui.view"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "studio.layer"}, {.Field = "inherit_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(View)}}).Get("arch_db").AsStr()); });
		return Out;
	}

	// ---- arrangements from before, each with the layer it had then, letter for letter ----

	struct FStored
	{
		const char* View;
		const char* Changes;
		const char* Layer;
	};
	std::vector<FStored> StoredBefore()
	{
		const std::vector<FStored> Out{
			{.View = "contacts.view_partner_form",
		     .Changes = R"([
				{"do": "move", "what": {"tag": "field", "name": "phone", "nth": 1}, "where": "before", "at": {"tag": "field", "name": "email", "nth": 1}},
				{"do": "add", "new": {"tag": "group", "name": "studio_g"}, "where": "after", "at": {"tag": "group", "name": "contact", "nth": 1}},
				{"do": "set", "what": {"tag": "group", "name": "studio_g"}, "attribute": "string", "value": "Our \"own\" <words> & more"},
				{"do": "add", "new": {"tag": "field", "name": "zip"}, "where": "inside", "at": {"tag": "group", "name": "studio_g", "nth": 1}},
				{"do": "add", "new": {"tag": "notebook", "name": "studio_n"}, "where": "inside", "at": {"tag": "sheet", "nth": 1}},
				{"do": "add", "new": {"tag": "page", "name": "studio_p"}, "where": "inside", "at": {"tag": "notebook", "name": "studio_n", "nth": 1}},
				{"do": "add", "new": {"tag": "separator", "name": "studio_s"}, "where": "inside", "at": {"tag": "page", "name": "studio_p", "nth": 1}},
				{"do": "set", "what": {"tag": "field", "name": "email", "nth": 1}, "attribute": "placeholder", "value": "it's"},
				{"do": "set", "what": {"tag": "field", "name": "street", "nth": 1}, "attribute": "string", "value": ""},
				{"do": "set", "what": {"tag": "field", "name": "phone", "nth": 1}, "attribute": "readonly", "value": "1"},
				{"do": "set", "what": {"tag": "field", "name": "email", "nth": 1}, "attribute": "required", "value": "1"},
				{"do": "set", "what": {"tag": "field", "name": "zip", "nth": 1}, "attribute": "invisible", "value": "1"},
				{"do": "set", "what": {"tag": "group", "nth": 1}, "attribute": "invisible", "value": "0"},
				{"do": "remove", "what": {"tag": "field", "name": "lang", "nth": 1}},
				{"do": "roles", "what": {"tag": "field", "name": "vat", "nth": 1}, "roles": ["base.group_system", "sale.group_sale_manager"]}])",
		     .Layer = R"(<data><xpath expr="(//field[@name='email'])[1]" position="before"><xpath expr="(//field[@name='phone'])[1]" position="move"/></xpath>)"
		              R"(<xpath expr="(//group[@name='contact'])[1]" position="after"><group name="studio_g"/></xpath>)"
		              R"(<xpath expr="(//group[@name='studio_g'])[1]" position="attributes"><attribute name="string">Our &quot;own&quot; &lt;words&gt; &amp; more</attribute></xpath>)"
		              R"(<xpath expr="(//group[@name='studio_g'])[1]" position="inside"><field name="zip"/></xpath>)"
		              R"(<xpath expr="(//sheet)[1]" position="inside"><notebook name="studio_n"/></xpath>)"
		              R"(<xpath expr="(//notebook[@name='studio_n'])[1]" position="inside"><page name="studio_p"/></xpath>)"
		              R"(<xpath expr="(//page[@name='studio_p'])[1]" position="inside"><separator name="studio_s"/></xpath>)"
		              R"(<xpath expr="(//field[@name='email'])[1]" position="attributes"><attribute name="placeholder">it&#39;s</attribute></xpath>)"
		              R"(<xpath expr="(//field[@name='street'])[1]" position="attributes"><attribute name="string"></attribute></xpath>)"
		              R"(<xpath expr="(//field[@name='phone'])[1]" position="attributes"><attribute name="readonly">1</attribute></xpath>)"
		              R"(<xpath expr="(//field[@name='email'])[1]" position="attributes"><attribute name="required">1</attribute></xpath>)"
		              R"(<xpath expr="(//field[@name='zip'])[1]" position="attributes"><attribute name="invisible">1</attribute></xpath>)"
		              R"(<xpath expr="(//group)[1]" position="attributes"><attribute name="invisible">0</attribute></xpath>)"
		              R"(<xpath expr="(//field[@name='lang'])[1]" position="replace"/>)"
		              R"(<xpath expr="(//field[@name='vat'])[1]" position="attributes"><attribute name="and_groups">base.group_system,sale.group_sale_manager</attribute></xpath></data>)"},
			// The columns of an order's lines, by the number they have among all that are called so.
			{.View = "sale.view_order_form",
		     .Changes = R"([
				{"do": "move", "what": {"tag": "field", "name": "price", "nth": 1}, "where": "before", "at": {"tag": "field", "name": "product_uom_qty", "nth": 1}},
				{"do": "set", "what": {"tag": "field", "name": "name", "nth": 2}, "attribute": "string", "value": "What"},
				{"do": "set", "what": {"tag": "field", "name": "customer_lead", "nth": 1}, "attribute": "invisible", "value": "1"}])",
		     .Layer = R"(<data><xpath expr="(//field[@name='product_uom_qty'])[1]" position="before"><xpath expr="(//field[@name='price'])[1]" position="move"/></xpath>)"
		              R"(<xpath expr="(//field[@name='name'])[2]" position="attributes"><attribute name="string">What</attribute></xpath>)"
		              R"(<xpath expr="(//field[@name='customer_lead'])[1]" position="attributes"><attribute name="invisible">1</attribute></xpath></data>)"},
			{.View = "contacts.view_partner_list",
		     .Changes = R"([
				{"do": "add", "new": {"tag": "field", "name": "city"}, "where": "inside", "at": {"tag": "list", "nth": 1}},
				{"do": "move", "what": {"tag": "field", "name": "phone", "nth": 1}, "where": "after", "at": {"tag": "field", "name": "kind", "nth": 1}},
				{"do": "set", "what": {"tag": "field", "name": "email", "nth": 1}, "attribute": "string", "value": "Mail"},
				{"do": "set", "what": {"tag": "field", "name": "tag_ids", "nth": 1}, "attribute": "invisible", "value": "1"}])",
		     .Layer = R"(<data><xpath expr="(//list)[1]" position="inside"><field name="city"/></xpath>)"
		              R"(<xpath expr="(//field[@name='kind'])[1]" position="after"><xpath expr="(//field[@name='phone'])[1]" position="move"/></xpath>)"
		              R"(<xpath expr="(//field[@name='email'])[1]" position="attributes"><attribute name="string">Mail</attribute></xpath>)"
		              R"(<xpath expr="(//field[@name='tag_ids'])[1]" position="attributes"><attribute name="invisible">1</attribute></xpath></data>)"},
			{.View = "contacts.view_partner_search",
		     .Changes = R"([
				{"do": "remove", "what": {"tag": "filter", "name": "people", "nth": 1}},
				{"do": "add", "new": {"tag": "filter", "name": "studio_f", "conditions": ["|", ["email", "ilike", "it's"], ["kind", "in", ["company"]]]}, "where": "inside", "at": {"tag": "search", "nth": 1}},
				{"do": "set", "what": {"tag": "filter", "name": "studio_f"}, "attribute": "string", "value": "Ours"},
				{"do": "add", "new": {"tag": "filter", "name": "studio_m", "group_by": "create_date:month"}, "where": "after", "at": {"tag": "filter", "name": "group_kind", "nth": 1}}])",
		     .Layer = R"(<data><xpath expr="(//filter[@name='people'])[1]" position="replace"/>)"
		              R"(<xpath expr="(//search)[1]" position="inside"><filter name="studio_f" domain="[&#39;|&#39;, (&#39;email&#39;, &#39;ilike&#39;, &#39;it\&#39;s&#39;), (&#39;kind&#39;, &#39;in&#39;, [&#39;company&#39;])]"/></xpath>)"
		              R"(<xpath expr="(//filter[@name='studio_f'])[1]" position="attributes"><attribute name="string">Ours</attribute></xpath>)"
		              R"(<xpath expr="(//filter[@name='group_kind'])[1]" position="after"><filter name="studio_m" context="{&#39;group_by&#39;: &#39;create_date:month&#39;}"/></xpath></data>)"},
			{.View = "sale.document_order",
		     .Changes = R"([
				{"do": "set", "what": {"tag": "title", "nth": 1}, "attribute": "string", "value": "Offer"},
				{"do": "when", "what": {"tag": "field", "name": "note", "nth": 1}, "rules": [["state", "=", "sale"], ["amount", ">", 5]]},
				{"do": "set", "what": {"tag": "field", "name": "price", "nth": 1}, "attribute": "string", "value": "Each"},
				{"do": "move", "what": {"tag": "field", "name": "price", "nth": 1}, "where": "after", "at": {"tag": "field", "name": "product_uom_qty", "nth": 1}},
				{"do": "remove", "what": {"tag": "field", "name": "discount", "nth": 1}},
				{"do": "add", "new": {"tag": "p", "name": "studio_w", "text": "Thank you."}, "where": "inside", "at": {"tag": "document", "nth": 1}},
				{"do": "roles", "what": {"tag": "p", "name": "studio_w"}, "roles": ["base.group_system"]}])",
		     .Layer = R"(<data><xpath expr="(//title)[1]" position="attributes"><attribute name="string">Offer</attribute></xpath>)"
		              R"(<xpath expr="(//field[@name='note'])[1]" position="attributes"><attribute name="domain">[(&#39;state&#39;, &#39;=&#39;, &#39;sale&#39;), (&#39;amount&#39;, &#39;&gt;&#39;, 5)]</attribute></xpath>)"
		              R"(<xpath expr="(//field[@name='price'])[1]" position="attributes"><attribute name="string">Each</attribute></xpath>)"
		              R"(<xpath expr="(//field[@name='product_uom_qty'])[1]" position="after"><xpath expr="(//field[@name='price'])[1]" position="move"/></xpath>)"
		              R"(<xpath expr="(//field[@name='discount'])[1]" position="replace"/>)"
		              R"(<xpath expr="(//document)[1]" position="inside"><p name="studio_w">Thank you.</p></xpath>)"
		              R"(<xpath expr="(//p[@name='studio_w'])[1]" position="attributes"><attribute name="and_groups">base.group_system</attribute></xpath></data>)"},
		};
		return Out;
	}

	void BeforeTests()
	{
		Run("studio arranging: an arrangement from before gives the same layer, letter for letter, also when it is read anew", []
		{
			const FStudioWorld World;
			for (const FStored& One : StoredBefore())
			{
				const st_id View = FStudioWorld::ViewCalled(One.View);
				CHECK_EQ(World.Publish(World.Admin, FJsonDoc::parse(One.Changes), 0, "", View), 1);
				CHECK_EQ(std::string(One.View) + " " + LayerOn(View), std::string(One.View) + " " + One.Layer);
			}
			// An app of theirs comes and goes: every layer is worked out again.
			const st_id Theirs = FStudioWorld::AddView(World.Form, CallingIt("//field[@name='city']", "Town"));
			FStudioWorld::TakeAway("ir.ui.view", Theirs);
			for (const FStored& One : StoredBefore())
			{
				CHECK_EQ(std::string(One.View) + " " + LayerOn(FStudioWorld::ViewCalled(One.View)), std::string(One.View) + " " + One.Layer);
			}
		});
	}

	// ---- a screen that is tried with changes, and asked by paths ----

	FRemote Tried(const FStudioWorld& World, st_id View, const FJsonDoc& Changes)
	{
		return FStudioWorld::Ask(World.Admin, "look", FJsonDoc::array({View, Changes.dump()}));
	}
	std::string Drawn(const FStudioWorld& World, st_id View, const FJsonDoc& Changes)
	{
		const FRemote Got = Tried(World, View, Changes);
		CHECK_EQ(Got.Error(), std::string());
		return Got.Status == 200 ? Got.Body["result"].get<std::string>() : std::string("<none/>");
	}
	// Why one change is refused on this screen; empty where it is taken.
	std::string Refusal(const FStudioWorld& World, st_id View, const FJsonDoc& Change)
	{
		return Tried(World, View, FJsonDoc::array({Change})).Error();
	}
	// A screen of its own that an app has for this model.
	st_id MadeOf(const char* Model, const char* Type, const std::string& Arch)
	{
		st_id Out = 0;
		AsSystem([&](FEnv& Env)
		{
			Out = FStudioWorld::MakeView(Env, 0, Arch, Type, 1, "primary", Model);
			Env.Commit();
		});
		return Out;
	}
	// An attribute of the first element at this path, "nowhere" without such an element.
	std::string AtPath(const std::string& Arch, const std::string& Path, const char* Attribute)
	{
		pugi::xml_document Read;
		CHECK(Read.load_buffer(Arch.data(), Arch.size()));
		const pugi::xml_node Node = Read.select_node(Path.c_str()).node();
		return Node ? Node.attribute(Attribute).value() : "nowhere";
	}
	// The columns of the first table of this field, in order.
	std::string ColumnsOf(const std::string& Arch, const std::string& Lines)
	{
		pugi::xml_document Read;
		CHECK(Read.load_buffer(Arch.data(), Arch.size()));
		std::string Out;
		for (const pugi::xml_node& Column : Read.select_node(("//field[@name='" + Lines + "']/list").c_str()).node().children("field"))
		{
			Out += (Out.empty() ? "" : " ") + std::string(Column.attribute("name").value());
		}
		return Out;
	}

	constexpr const char* OrderLines = "//field[@name='line_ids']/list";
	std::string OrderColumn(const char* Name)
	{
		return std::string(OrderLines) + "/field[@name='" + Name + "']";
	}
	const char* const NoChange = "This is no change Studio can make.";

	// A second table an app puts on an order, with a column that is called as one of the first.
	std::string DeliveriesAt(const char* Path, const char* Where)
	{
		return "<xpath expr=\"" + std::string(Path) + "\" position=\"" + Where + R"("><field name="picking_ids"><list><field name="name"/><field name="state"/></list></field></xpath>)";
	}

	// ---- the columns of lines ----

	void ColumnTests()
	{
		Run("studio arranging: a column and a field of the form with its name are each changed by their own, and stay so while tables come and go", []
		{
			const FStudioWorld World;
			const FJsonDoc Changes = FJsonDoc::array({SetAttribute(ColumnAt("line_ids", "name"), "string", "What"), SetAttribute(FieldAt("name"), "string", "Number"), SetAttribute(ColumnAt("line_ids", "customer_lead"), "invisible", "1"),
			                                          SetAttribute(ListAt("line_ids"), "editable", "top"), SetAttribute(ListAt("line_ids"), "delete", "0"), OnlyWhen(ColumnAt("line_ids", "price"), "readonly", R"([["product_updatable", "=", false]])")});
			CHECK_EQ(World.Publish(World.Admin, Changes, 0, "", World.OrderForm), 1);
			const std::string Layer = LayerOn(World.OrderForm);
			CHECK(Has(Layer, "(//field[@name='line_ids']/list/field[@name='name'])[1]") && Has(Layer, "(//field[@name='line_ids']/list)[1]"));
			const auto Said = [](const std::string& Arch)
			{
				return AtPath(Arch, OrderColumn("name"), "string") + " " + AtPath(Arch, "//h1/field[@name='name']", "string") + " " + AtPath(Arch, OrderColumn("customer_lead"), "invisible") + " " + AtPath(Arch, OrderLines, "editable") + AtPath(Arch, OrderLines, "delete") + " " +
				       AtPath(Arch, OrderColumn("price"), "readonly");
			};
			const auto Now = [&]
			{ return FStudioWorld::ScreenOf(World.Admin, "sale.order"); };
			const std::string Wanted = "What Number 1 top0 ((not product_updatable))";
			CHECK_EQ(Said(Now()), Wanted);
			const st_id Before = FStudioWorld::AddView(World.OrderForm, DeliveriesAt("//notebook", "before"), "extension", "sale.order");
			CHECK_EQ(Said(Now()), Wanted);
			CHECK_EQ(AtPath(Now(), "//field[@name='picking_ids']/list/field[@name='name']", "string") + AtPath(Now(), "//field[@name='picking_ids']/list", "delete"), "");
			FStudioWorld::TakeAway("ir.ui.view", Before);
			// The app takes one of the columns away, and then the whole table: only what was said of those goes.
			const st_id Column = FStudioWorld::AddView(World.OrderForm, "<xpath expr=\"" + OrderColumn("customer_lead") + R"(" position="replace"/>)", "extension", "sale.order");
			CHECK_EQ(Said(Now()), "What Number nowhere top0 ((not product_updatable))");
			const st_id Table = FStudioWorld::AddView(World.OrderForm, R"(<xpath expr="//field[@name='line_ids']" position="replace"/>)", "extension", "sale.order", 100);
			CHECK_EQ(Said(Now()), "nowhere Number nowhere nowherenowhere nowhere");
			FStudioWorld::TakeAway("ir.ui.view", Table);
			FStudioWorld::TakeAway("ir.ui.view", Column);
			CHECK_EQ(Said(Now()), Wanted);
		});

		Run("studio arranging: a column that is gone is told of by its own words, not by those of the form's field of that name", []
		{
			const FStudioWorld World;
			const FJsonDoc Changes = FJsonDoc::array({SetAttribute(FieldAt("name"), "string", "Our number"), SetAttribute(ColumnAt("line_ids", "name"), "readonly", "1"), SetAttribute(ColumnAt("line_ids", "customer_lead"), "string", "Our days"), SetAttribute(ColumnAt("line_ids", "customer_lead"), "invisible", "1")});
			CHECK_EQ(World.Publish(World.Admin, Changes, 0, "", World.OrderForm), 1);
			const auto TakingOut = [](const char* Name)
			{ return "<xpath expr=\"" + OrderColumn(Name) + R"(" position="replace"/>)"; };
			const st_id Theirs = FStudioWorld::AddView(World.OrderForm, "<data>" + TakingOut("name") + TakingOut("customer_lead") + "</data>", "extension", "sale.order");
			CHECK_EQ(LostIn(Notices()), "Name, Our days");
			FStudioWorld::TakeAway("ir.ui.view", Theirs);
			CHECK_EQ(Notices(), std::string());
		});

		Run("studio arranging: where a table stands twice, each of its two columns is reached", []
		{
			const FStudioWorld World;
			const st_id Theirs = FStudioWorld::AddView(World.OrderForm, R"(<xpath expr="//sheet" position="inside"><group name="again"><field name="line_ids"><list><field name="name"/></list></field></group></xpath>)", "extension", "sale.order");
			const std::string Again = "//group[@name='again']/field/list";
			FJsonDoc Second = ColumnAt("line_ids", "name");
			Second["nth"] = 2;
			FJsonDoc SecondList = ListAt("line_ids");
			SecondList["nth"] = 2;
			const std::string Arch = Drawn(World, World.OrderForm, FJsonDoc::array({SetAttribute(Second, "string", "Other"), SetAttribute(SecondList, "delete", "0")}));
			CHECK_EQ(AtPath(Arch, Again + "/field[@name='name']", "string") + AtPath(Arch, Again, "delete"), "Other0");
			CHECK_EQ(AtPath(Arch, "//page//field[@name='line_ids']/list/field[@name='name']", "string") + AtPath(Arch, "//page//field[@name='line_ids']/list", "delete"), "");
			FStudioWorld::TakeAway("ir.ui.view", Theirs);
			CHECK(!Refusal(World, World.OrderForm, SetAttribute(Second, "string", "Other")).empty());
		});

		Run("studio arranging: columns are added, moved and taken away within their table", []
		{
			const FStudioWorld World;
			const std::string Before = ColumnsOf(Drawn(World, World.OrderForm, FJsonDoc::array()), "line_ids");
			CHECK(Before.starts_with("product_id product_updatable name product_uom_qty product_uom_category_id "));
			const std::string After = ColumnsOf(Drawn(World, World.OrderForm, FJsonDoc::array({
																				  AddTo("field", "currency_id", "inside", ListAt("line_ids")),
																				  AddTo("field", "order_id", "after", ColumnAt("line_ids", "name")),
																				  MoveTo(ColumnAt("line_ids", "price"), "before", ColumnAt("line_ids", "product_uom_qty")),
																				  FJsonDoc{{"do", "remove"}, {"what", ColumnAt("line_ids", "product_uom_category_id")}},
																			  })),
			                                    "line_ids");
			CHECK(After.starts_with("product_id product_updatable name order_id price product_uom_qty product_uom_id ") && After.ends_with(" currency_id"));
			CHECK(!Refusal(World, World.OrderForm, AddTo("field", "note", "inside", ListAt("line_ids"))).empty()); // a field of the order, not of its lines
		});

		Run("studio arranging: a column stays in its table, and a place in lines is written in no other way", []
		{
			const FStudioWorld World;
			const st_id Theirs = FStudioWorld::AddView(World.OrderForm, DeliveriesAt("//sheet/*[1]", "before"), "extension", "sale.order");
			const FJsonDoc Name = ColumnAt("line_ids", "name");
			FJsonDoc Named = ListAt("line_ids");
			Named["name"] = "name";
			FJsonDoc Nameless = ListAt("line_ids");
			Nameless["tag"] = "field";
			FJsonDoc Group = ListAt("line_ids");
			Group["tag"] = "group";
			FJsonDoc Zeroth = Name;
			Zeroth["nth"] = 0;
			std::vector<FJsonDoc> Wrong{
				MoveTo(Name, "after", FieldAt("client_order_ref")),
				MoveTo(FieldAt("client_order_ref"), "after", Name),
				MoveTo(FieldAt("client_order_ref"), "inside", ListAt("line_ids")),
				MoveTo(Name, "inside", ListAt("picking_ids")),
				MoveTo(Name, "after", ColumnAt("picking_ids", "state")),
				AddTo("group", "studio_g", "inside", ListAt("line_ids")),
				AddTo("separator", "studio_s", "after", Name),
				SetAttribute(FieldAt("client_order_ref"), "column_invisible", "0"),
			};
			for (const FJsonDoc& Place : {Named, Nameless, Group, Zeroth, ColumnAt("partner_id.line_ids", "name"), ColumnAt("", "name"), ColumnAt("line_ids'", "name"), ColumnAt("line_ids", "x']")})
			{
				Wrong.push_back(SetAttribute(Place, "string", "x"));
			}
			for (const FJsonDoc& Change : Wrong)
			{
				CHECK_EQ(Change.dump() + " " + Refusal(World, World.OrderForm, Change), Change.dump() + " " + NoChange);
			}
			CHECK_EQ(Refusal(World, World.OrderForm, MoveTo(Name, "inside", ListAt("line_ids"))), "");
			FStudioWorld::TakeAway("ir.ui.view", Theirs);
			const st_id Paper = FStudioWorld::ViewCalled("sale.document_order");
			CHECK_EQ(Refusal(World, Paper, SetAttribute(ColumnAt("line_ids", "price"), "string", "Each")), NoChange);
			CHECK_EQ(Refusal(World, Paper, MoveTo(FieldAt("price"), "after", ColumnAt("line_ids", "product_uom_qty"))), NoChange);
		});

		Run("studio arranging: a field that is kept to a role keeps it, and a column with its name gets none, also when what held the field is gone", []
		{
			const FStudioWorld World;
			const auto Group = [&]
			{ return FStudioWorld::AddView(World.OrderForm, R"(<xpath expr="//sheet" position="inside"><group name="t_theirs"><field name="note"/></group></xpath>)", "extension", "sale.order"); };
			const st_id Theirs = Group();
			const FJsonDoc Changes = FJsonDoc::array({MoveTo(FieldAt("name"), "inside", ElementAt("group", "t_theirs")), KeepTo(ElementAt("group", "t_theirs"), {"base.group_system"}),
			                                          MoveTo(ColumnAt("line_ids", "name"), "before", ColumnAt("line_ids", "product_id")), AddTo("field", "order_id", "after", ColumnAt("line_ids", "name"))});
			CHECK_EQ(World.Publish(World.Admin, Changes, 0, "", World.OrderForm), 1);
			const auto Seen = [&]
			{
				const std::string Arch = FStudioWorld::ScreenOf(World.Seller, "sale.order");
				return std::string(FReadScreen(Arch).Shows("name") ? "1 " : "0 ") + ColumnsOf(Arch, "line_ids").substr(0, 25);
			};
			CHECK_EQ(Seen(), "0 name order_id product_id ");
			FStudioWorld::TakeAway("ir.ui.view", Theirs);
			CHECK_EQ(Seen(), "0 name order_id product_id ");
			CHECK(FReadScreen(FStudioWorld::ScreenOf(World.Admin, "sale.order")).Shows("name"));
		});

		Run("studio arranging: a role that is gone counts for the field it was published for, and not for a column of that name", []
		{
			const FStudioWorld World;
			const st_id Role = MakeNight();
			const FJsonDoc OfForm = KeepTo(FieldAt("name"), NightRole());
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({OfForm}), 0, "", World.OrderForm), 1);
			FStudioWorld::TakeAway("res.groups", Role);
			CHECK_EQ(World.Keep(World.Ada, FJsonDoc::array({OfForm}).dump(), 1, World.OrderForm).Error(), std::string());
			CHECK_EQ(World.Keep(World.Ada, FJsonDoc::array({OfForm, KeepTo(ColumnAt("line_ids", "name"), NightRole())}).dump(), 1, World.OrderForm).Error(), "There is no role 'own.night'.");
		});

		Run("studio arranging: a column that was kept to a role by its number stays kept when its place says its table and the role is gone", []
		{
			const FStudioWorld World;
			const st_id Role = MakeNight();
			const FJsonDoc ByNumber = KeepTo(ElementAt("field", "name", 2), NightRole()); // the first is the number of the order
			const FJsonDoc InTable = KeepTo(ColumnAt("line_ids", "name"), NightRole());
			const FJsonDoc Words = SetAttribute(FieldAt("client_order_ref"), "string", "Theirs");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({ByNumber}), 0, "", World.OrderForm), 1);
			FStudioWorld::TakeAway("res.groups", Role);
			CHECK_EQ(World.Keep(World.Ada, FJsonDoc::array({KeepTo(FieldAt("name"), NightRole())}).dump(), 1, World.OrderForm).Error(), "There is no role 'own.night'."); // the form's own was not kept
			// A version whose changes have no place any more says no longer which of the two it meant, and stops nobody.
			const st_id Theirs = FStudioWorld::AddView(World.OrderForm, R"(<xpath expr="//sheet" position="inside"><group name="t_theirs"/></xpath>)", "extension", "sale.order");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({MoveTo(FieldAt("note"), "inside", ElementAt("group", "t_theirs")), ByNumber}), 1, "", World.OrderForm), 2);
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({ByNumber}), 2, "", World.OrderForm), 3);
			FStudioWorld::TakeAway("ir.ui.view", Theirs);
			const auto Kept = [&](const FJsonDoc& Changes)
			{ return World.Keep(World.Ada, Changes.dump(), 3, World.OrderForm).Error(); };
			const auto Fitting = [&](const FJsonDoc& Changes)
			{ return FJsonDoc::parse(FStudioWorld::Ask(World.Ada, "fitting", FJsonDoc::array({World.OrderForm, Changes.dump()})).Body.at("result").get<std::string>()); };
			CHECK_EQ(Kept(FJsonDoc::array({ByNumber})), "");
			CHECK_EQ(Kept(FJsonDoc::array({InTable, Words})), "");
			CHECK_EQ(Fitting(FJsonDoc::array({InTable, Words})), FJsonDoc::array({InTable, Words}));
			// Kept to another role that is not there, it goes back to what it is kept to.
			const FJsonDoc Other = FJsonDoc::array({KeepTo(ColumnAt("line_ids", "name"), {"own.never"})});
			CHECK_EQ(Kept(Other), "There is no role 'own.never'.");
			CHECK_EQ(Fitting(Other), FJsonDoc::array({InTable}));
			CHECK_EQ(World.PublishDraft(World.Ada, 3, "", World.OrderForm).Error(), "");
			const auto Columns = [&](const Server::FHeaders& Who)
			{ return " " + ColumnsOf(FStudioWorld::ScreenOf(Who, "sale.order"), "line_ids") + " "; };
			CHECK(!Has(Columns(World.Seller), " name ") && Has(Columns(World.Seller), " product_id "));
			// The other way round: a draft from before beside a version that says the table.
			CHECK_EQ(World.Keep(World.Ada, FJsonDoc::array({MoveTo(FieldAt("note"), "before", FieldAt("client_order_ref")), ByNumber}).dump(), 4, World.OrderForm).Error(), "");
		});

		Run("studio arranging: a column Studio keeps by itself while apps change the screen is named by its table", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({KeepTo(ElementAt("field", "name", 2), {"base.group_system"})}), 0, "", World.OrderForm), 1);
			const st_id Theirs = FStudioWorld::AddView(World.OrderForm, DeliveriesAt("//sheet/*[1]", "before"), "extension", "sale.order");
			CHECK_EQ(World.WorkOf(World.Admin, World.OrderForm).at("content"), FJsonDoc::array({KeepTo(ColumnAt("line_ids", "name"), {"base.group_system"})}));
			const auto Seen = [&]
			{
				const std::string OfSeller = " " + ColumnsOf(FStudioWorld::ScreenOf(World.Seller, "sale.order"), "line_ids") + " ";
				return ColumnsOf(FStudioWorld::ScreenOf(World.Admin, "sale.order"), "picking_ids") + (Has(OfSeller, " name ") ? " shown" : " hidden");
			};
			CHECK_EQ(Seen(), "name state hidden");
			FStudioWorld::TakeAway("ir.ui.view", Theirs);
			CHECK_EQ(Seen(), " hidden");
			// Where the table stands twice, each column by its number in both.
			const st_id Again = FStudioWorld::AddView(World.OrderForm, R"(<xpath expr="//sheet/*[1]" position="before"><field name="line_ids"><list><field name="name" string="Other"/></list></field></xpath>)", "extension", "sale.order");
			CHECK(!Has(" " + ColumnsOf(FStudioWorld::ScreenOf(World.Seller, "sale.order"), "line_ids") + " ", " name "));
			FStudioWorld::TakeAway("ir.ui.view", Again);
		});
	}

	// ---- what is so only at times ----

	using FPairs = std::vector<std::pair<const char*, const char*>>;

	// Rules about an order, each with what is written of it. studio-editor.test.mjs reads this list too, and has the client work out every
	// one: a pair stands on a line of its own.
	FPairs RulesWritten()
	{
		return FPairs{
			{R"(["state", "in", ["draft"]])", R"(((state == 'draft')))"},
			{R"(["state", "in", ["draft", "sent"]])", R"(((state == 'draft')or(state == 'sent')))"},
			{R"(["state", "not in", ["draft", "sent"]])", R"(((state != 'draft')and(state != 'sent')))"},
			{R"(["state", "!=", false])", R"((state))"},
			{R"(["partner_id", "in", [5, 7]])", R"(((partner_id == 5)or(partner_id == 7)))"},
			{R"(["partner_id", "not in", [5]])", R"(((partner_id != 5)))"},
			{R"(["partner_id", "=", false])", R"((not partner_id))"},
			{R"(["locked", "=", true])", R"((locked))"},
			{R"(["locked", "=", false])", R"((not locked))"},
			{R"(["client_order_ref", "=", "PO 7"])", R"((client_order_ref == 'PO 7'))"},
			{R"(["client_order_ref", "!=", "PO 7"])", R"((client_order_ref != 'PO 7'))"},
			{R"(["client_order_ref", "=", "it's"])", R"((client_order_ref == "it's"))"},
			{R"(["client_order_ref", "=", "say \"so\""])", R"((client_order_ref == 'say "so"'))"},
			{R"(["client_order_ref", "=", "a\\b"])", R"((client_order_ref == 'a\\b'))"},
			{R"(["client_order_ref", "=", "this or that"])", R"((client_order_ref == 'this \or that'))"},
			{R"(["client_order_ref", "!=", " or so"])", R"((client_order_ref != ' \or so'))"},
			{R"(["client_order_ref", "!=", false])", R"((client_order_ref))"},
			{R"(["amount", "=", 5])", R"((amount == 5))"},
			{R"(["amount", "!=", -5])", R"((amount != -5))"},
			{R"(["amount", ">", 2.5])", R"((amount > 2.500000))"},
			{R"(["amount", ">=", 5])", R"((amount >= 5))"},
			{R"(["amount", "<", 5])", R"((amount < 5))"},
			{R"(["delivery_count", "<=", 5])", R"((delivery_count <= 5))"},
			{R"(["validity_date", "=", "2026-01-01"])", R"((validity_date == '2026-01-01'))"},
			{R"(["validity_date", ">=", "2026-01-01"])", R"((validity_date >= '2026-01-01'))"},
			{R"(["validity_date", "=", false])", R"((not validity_date))"},
			{R"(["date_order", "<", "2026-01-01 14:00:00"])", R"((date_order < '2026-01-01 14:00:00'))"},
			{R"(["date_order", "!=", false])", R"((date_order))"},
			{R"(["note", "!=", false])", R"((note))"},
			{R"(["line_ids", "=", false])", R"((not line_ids))"},
		};
	}

	// What an app says hides a thing, and what stands there with ours beside it: shown only when the order is cancelled. Read by
	// studio-editor.test.mjs as well.
	FPairs BesideTheirs()
	{
		return FPairs{
			{R"a(a or b)a", R"a(a or b or not(((state == 'cancel'))))a"},
			{R"a(a and b)a", R"a(a and b or not(((state == 'cancel'))))a"},
			{R"a(a or a)a", R"a(a or a or not(((state == 'cancel'))))a"},
			{R"a()a", R"a(not(((state == 'cancel'))))a"},
			{R"a(not(((state == 'cancel'))))a", R"a(not(((state == 'cancel'))))a"},
			{R"a(a or not(((state == 'cancel'))))a", R"a(a or not(((state == 'cancel'))))a"},
		};
	}
	constexpr const char* WhenCancelled = R"([["state", "in", ["cancel"]]])";

	FJsonDoc WithMember(FJsonDoc Change, const char* Member, const FJsonDoc& Value)
	{
		Change[Member] = Value;
		return Change;
	}
	FJsonDoc InPlaceOfTheirs(const FJsonDoc& Change)
	{
		return WithMember(Change, "beside", false);
	}

	void WhenTests()
	{
		Run("studio arranging: each kind of rule is written as the client reads it", []
		{
			const FStudioWorld World;
			for (const auto& [Rule, Text] : RulesWritten())
			{
				const std::string Arch = Drawn(World, World.OrderForm, FJsonDoc::array({InPlaceOfTheirs(OnlyWhen(FieldAt("client_order_ref"), "required", "[" + std::string(Rule) + "]"))}));
				CHECK_EQ(std::string(Rule) + AtPath(Arch, "//field[@name='client_order_ref']", "required"), std::string(Rule) + "(" + Text + ")");
			}
			const std::string Umlaut = Drawn(World, World.OrderForm, FJsonDoc::array({OnlyWhen(FieldAt("client_order_ref"), "readonly", "[[\"client_order_ref\", \"=\", \"\xC3\xBC\"]]")}));
			CHECK_EQ(AtPath(Umlaut, "//field[@name='client_order_ref']", "readonly"), "((client_order_ref == '\xC3\xBC'))");
		});

		Run("studio arranging: all rules hold or one of them, and what is shown only then is hidden else", []
		{
			const FStudioWorld World;
			const char* const Two = R"([["locked", "=", true], ["amount", ">", 5]])";
			FJsonDoc One = OnlyWhen(FieldAt("client_order_ref"), "invisible", Two);
			One["any"] = true;
			const std::string Arch = Drawn(World, World.OrderForm, FJsonDoc::array({One, OnlyWhen(FieldAt("client_order_ref"), "readonly", Two)}));
			CHECK_EQ(AtPath(Arch, "//field[@name='client_order_ref']", "invisible"), "not((locked)or(amount > 5))");
			CHECK_EQ(AtPath(Arch, "//field[@name='client_order_ref']", "readonly"), "((locked)and(amount > 5))");
			for (const FJsonDoc& What : {ElementAt("group", "dates"), ElementAt("page", "lines"), ElementAt("notebook"), ElementAt("button", "confirm"), ColumnAt("line_ids", "price")})
			{
				const char* const Rules = What.contains("lines") ? R"([["price", ">", 5]])" : Two;
				CHECK_EQ(What.dump() + Refusal(World, World.OrderForm, OnlyWhen(What, "invisible", Rules)), What.dump());
			}
			const FJsonDoc Line = AddTo("separator", "studio_s", "after", FieldAt("client_order_ref"));
			CHECK_EQ(Tried(World, World.OrderForm, FJsonDoc::array({Line, OnlyWhen(ElementAt("separator", "studio_s"), "invisible", Two)})).Error(), std::string());
		});

		Run("studio arranging: what the app says stays beside ours, unless ours is to stand alone", []
		{
			const FStudioWorld World;
			const FJsonDoc Ours = OnlyWhen(FieldAt("client_order_ref"), "invisible", WhenCancelled);
			for (const auto& [Theirs, Both] : BesideTheirs())
			{
				const st_id View = FStudioWorld::AddView(World.OrderForm, R"(<xpath expr="//field[@name='client_order_ref']" position="attributes"><attribute name="invisible">)" + std::string(Theirs) + "</attribute></xpath>", "extension", "sale.order");
				const std::string Beside = Drawn(World, World.OrderForm, FJsonDoc::array({Ours}));
				CHECK_EQ(AtPath(Beside, "//field[@name='client_order_ref']", "invisible"), std::string(Both));
				const std::string Alone = Drawn(World, World.OrderForm, FJsonDoc::array({InPlaceOfTheirs(Ours)}));
				CHECK_EQ(AtPath(Alone, "//field[@name='client_order_ref']", "invisible"), "not(((state == 'cancel')))");
				FStudioWorld::TakeAway("ir.ui.view", View);
			}
		});
	}

	// `Count` times this, as a list.
	FJsonDoc Repeated(size_t Count, const FJsonDoc& What)
	{
		FJsonDoc Out = FJsonDoc::array();
		for (size_t At = 0; At < Count; ++At)
		{
			Out.push_back(What);
		}
		return Out;
	}
	std::string Letters(size_t Count)
	{
		std::string Out;
		for (size_t At = 0; At < Count; ++At)
		{
			Out += "\xC3\xBC";
		}
		return Out;
	}
	FJsonDoc RefIs(const std::string& Text)
	{
		return FJsonDoc::array({"client_order_ref", "=", Text});
	}

	void WrongRuleTests()
	{
		Run("studio arranging: a rule that is none, or says too much, is refused, and the longest one is not", []
		{
			const FStudioWorld World;
			const FJsonDoc Locked = FJsonDoc::parse(R"(["locked", "=", true])");
			const auto Among = [](size_t Count)
			{
				FJsonDoc Out = FJsonDoc::parse(R"(["state", "in", []])");
				Out[2] = Repeated(Count, "sale");
				return Out;
			};
			const auto Refused = [&](const FJsonDoc& Rules)
			{ return Refusal(World, World.OrderForm, OnlyWhen(FieldAt("client_order_ref"), "required", Rules.dump())); };
			CHECK_EQ(Refused(Repeated(5, Locked)) + Refused(Repeated(1, Among(20))) + Refused(Repeated(1, RefIs(Letters(200)))) + Refused(FJsonDoc::parse(R"([["amount", "<", 1e15], ["amount", ">", -1000000000000000]])")), std::string());
			std::vector<FJsonDoc> Wrong{Repeated(0, Locked), Repeated(6, Locked), Repeated(1, Among(0)), Repeated(1, Among(21)), Repeated(1, RefIs(Letters(201))), Repeated(1, RefIs(""))};
			for (const char* const Rule : {
					 R"("locked")", R"(["locked", "="])", R"(["locked", "=", true, true])", R"({"a": "locked", "b": "=", "c": true})", R"(["locked", 5, true])", R"([5, "=", true])", R"(["", "=", true])",
					 R"(["partner_id.name", "=", "x"])", R"(["parent.state", "=", "x"])", R"(["locked)", R"(["locked') or (x", "=", true])", R"(["client_order_ref", "like", "x"])",
					 R"(["client_order_ref", "==", "x"])", R"(["client_order_ref", "=", null])", R"(["client_order_ref", "=", ["x"]])", R"(["client_order_ref", "=", "it's \"x\""])",
					 R"(["client_order_ref", "=", "a\nb"])", R"(["state", "in", "sale"])", R"(["state", "in", ["sale", 5]])", R"(["state", "in", [true]])", R"(["partner_id", "in", [5, "sale"]])",
					 R"(["partner_id", "in", [0]])", R"(["partner_id", "in", [-1]])", R"(["partner_id", "in", [1.5]])", R"(["amount", ">", 2e15])", R"(["amount", ">", -2e15])",
					 R"(["locked", "!=", true])", R"(["locked", ">", false])"})
			{
				const FJsonDoc Read = FJsonDoc::parse(Rule, nullptr, false);
				Wrong.push_back(FJsonDoc::array({Read.is_discarded() ? FJsonDoc() : Read}));
			}
			for (const FJsonDoc& Rules : Wrong)
			{
				CHECK_EQ(Rules.dump() + " " + Refused(Rules), Rules.dump() + " " + NoChange);
			}
		});

		Run("studio arranging: only what a thing can be at times is taken, on a screen and not on paper", []
		{
			const FStudioWorld World;
			const char* const Rules = R"([["locked", "=", true]])";
			const FJsonDoc Good = OnlyWhen(FieldAt("client_order_ref"), "invisible", Rules);
			std::vector<FJsonDoc> Wrong{OnlyWhen(ElementAt("group", "dates"), "required", Rules), OnlyWhen(ElementAt("page", "lines"), "readonly", Rules), OnlyWhen(FieldAt("client_order_ref"), "string", Rules), OnlyWhen(FieldAt("client_order_ref"), "column_invisible", Rules)};
			for (const char* const Tag : {"form", "sheet", "header", "list"})
			{
				Wrong.push_back(OnlyWhen(ElementAt(Tag), "invisible", Rules));
			}
			for (const char* const Member : {"any", "beside", "value"})
			{
				Wrong.push_back(WithMember(Good, Member, 5));
			}
			for (const char* const Member : {"attribute", "rules", "what"})
			{
				FJsonDoc Other = Good;
				Other.erase(Member);
				Wrong.push_back(Other);
			}
			for (const FJsonDoc& Change : Wrong)
			{
				CHECK_EQ(Change.dump() + " " + Refusal(World, World.OrderForm, Change), Change.dump() + " " + NoChange);
			}
			CHECK(!Refusal(World, World.OrderForm, WithMember(Good, "attribute", 5)).empty() && !Refusal(World, World.OrderForm, WithMember(Good, "rules", 5)).empty());
			CHECK_EQ(Refusal(World, World.OrderForm, Good), std::string());
			FJsonDoc Printed = Good;
			Printed["what"] = FieldAt("note");
			Printed["rules"] = FJsonDoc::parse(R"([["state", "=", "sale"]])");
			const st_id Paper = FStudioWorld::ViewCalled("sale.document_order");
			CHECK_EQ(Refusal(World, Paper, Printed), NoChange);
			Printed.erase("attribute");
			CHECK_EQ(Refusal(World, Paper, Printed), std::string());
		});

		Run("studio arranging: a rule asks a field what its kind can be asked, and a column asks its line", []
		{
			const FStudioWorld World;
			const auto Refused = [&](st_id View, const FJsonDoc& What, const char* Rule)
			{ return Refusal(World, View, OnlyWhen(What, "invisible", "[" + std::string(Rule) + "]")); };
			const auto CannotAsk = [](const char* Field)
			{ return "Nothing on this screen can depend on '" + std::string(Field) + "' in that way."; };
			const std::vector<std::pair<const char*, const char*>> Wrong{
				{"nowhere", R"(["nowhere", "=", true])"},
				{"state", R"(["state", "=", "sale"])"},
				{"state", R"(["state", "in", [5]])"},
				{"partner_id", R"(["partner_id", "in", ["sale"]])"},
				{"partner_id", R"(["partner_id", "=", 5])"},
				{"locked", R"(["locked", "!=", false])"},
				{"locked", R"(["locked", "=", 1])"},
				{"client_order_ref", R"(["client_order_ref", ">", "x"])"},
				{"client_order_ref", R"(["client_order_ref", "in", ["x"]])"},
				{"client_order_ref", R"(["client_order_ref", "=", true])"},
				{"amount", R"(["amount", "!=", false])"},
				{"amount", R"(["amount", ">", "5"])"},
				{"delivery_count", R"(["delivery_count", "in", [5]])"},
				{"validity_date", R"(["validity_date", ">", "2026-1-1"])"},
				{"validity_date", R"(["validity_date", ">", "2026-01-01 14:00:00"])"},
				{"validity_date", R"(["validity_date", ">", 5])"},
				{"date_order", R"(["date_order", ">", "2026-01-01"])"},
				{"note", R"(["note", "=", "x"])"},
				{"line_ids", R"(["line_ids", "in", [5]])"},
			};
			for (const auto& [Field, Rule] : Wrong)
			{
				CHECK_EQ(Rule + Refused(World.OrderForm, FieldAt("name"), Rule), Rule + CannotAsk(Field));
			}
			CHECK_EQ(Refused(World.Form, FieldAt("name"), R"(["image_1920", "!=", false])"), CannotAsk("image_1920"));
			CHECK_EQ(Refused(FStudioWorld::ViewCalled("base.view_users_form"), FieldAt("login"), R"(["password", "!=", false])"), CannotAsk("password"));
			CHECK_EQ(Refused(World.OrderForm, FieldAt("name"), R"(["attachment_ids", "!=", false])"), CannotAsk("attachment_ids"));
			// The line has no state, and the order no product.
			const FJsonDoc Price = ColumnAt("line_ids", "price");
			CHECK_EQ(Refused(World.OrderForm, Price, R"(["state", "in", ["sale"]])"), CannotAsk("state"));
			CHECK_EQ(Refused(World.OrderForm, Price, R"(["product_id", "!=", false])"), std::string());
			CHECK_EQ(Refused(World.OrderForm, FieldAt("name"), R"(["product_id", "!=", false])"), CannotAsk("product_id"));
			const st_id Tagged = FStudioWorld::AddOf("form", 0, R"(<form><field name="tag_ids"><list><field name="name"/></list></field></form>)");
			CHECK_EQ(Refused(Tagged, ColumnAt("tag_ids", "name"), R"(["name", "!=", false])"), std::string());
			CHECK_EQ(Refused(Tagged, ColumnAt("tag_ids", "name"), R"(["email", "!=", false])"), CannotAsk("email"));
			for (const char* const Lines : {"state", "nowhere"})
			{
				CHECK_EQ(Refused(World.OrderForm, ColumnAt(Lines, "name"), R"(["name", "!=", false])"), "'" + std::string(Lines) + "' has no lines.");
			}
		});
	}

	void AppUpdateTests()
	{
		Run("studio arranging: a group without a name is shown at the same times while an app puts one before it, and no other is when it goes", []
		{
			const FStudioWorld World;
			const st_id Card = FStudioWorld::AddOf("form", 0, R"(<form><sheet><group name="top"><field name="name"/><field name="kind"/></group><group string="Private"><field name="email"/><field name="phone"/></group><field name="vat"/></sheet></form>)");
			const FJsonDoc Changes = FJsonDoc::array({OnlyWhen(ElementAt("group", "", 2), "invisible", R"([["vat", "!=", false]])"), SetAttribute(FieldAt("vat"), "string", "Tax")});
			CHECK_EQ(World.Publish(World.Admin, Changes, 0, "", Card), 1);
			const auto Said = [&]
			{
				const std::string Arch = FStudioWorld::ScreenOf(World.Admin);
				std::string Out;
				for (const char* const Group : {"@name='top'", "@string='Private'", "@string='New'"})
				{
					Out += AtPath(Arch, "//group[" + std::string(Group) + "]", "invisible") + " / ";
				}
				return Out + AtPath(Arch, "//field[@name='vat']", "string");
			};
			CHECK_EQ(Said(), " / not((vat)) / nowhere / Tax");
			const st_id Before = FStudioWorld::AddView(Card, R"(<xpath expr="//sheet/group" position="before"><group string="New"><field name="active"/></group></xpath>)");
			CHECK_EQ(Said(), " / not((vat)) /  / Tax");
			const st_id Without = FStudioWorld::AddView(Card, R"(<xpath expr="//group[@string='Private']" position="replace"/>)");
			CHECK_EQ(Said(), " / nowhere /  / Tax");
			CHECK(Has(World.WorkOf(World.Ada, Card)["unsure"].get<std::string>(), "has no place on it any more")); // and it is said
			FStudioWorld::TakeAway("ir.ui.view", Without);
			FStudioWorld::TakeAway("ir.ui.view", Before);
			CHECK_EQ(Said(), " / not((vat)) / nowhere / Tax");
		});

		Run("studio arranging: a group without a name that holds other groups keeps its rule, and none in it or round it gets that", []
		{
			const FStudioWorld World;
			const st_id Card = FStudioWorld::AddOf("form", 0, R"(<form><sheet><group string="Outer"><group string="Inner"><field name="email"/></group><group string="Beside"><field name="phone"/></group></group><field name="vat"/></sheet></form>)");
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({OnlyWhen(ElementAt("group", "", 1), "invisible", R"([["vat", "!=", false]])")}), 0, "", Card), 1);
			const auto Said = [&]
			{
				const std::string Arch = FStudioWorld::ScreenOf(World.Admin);
				std::string Out;
				for (const char* const Group : {"New", "Round", "Outer", "Inner"})
				{
					Out += AtPath(Arch, "//group[@string='" + std::string(Group) + "']", "invisible") + " / ";
				}
				return Out;
			};
			CHECK_EQ(Said(), "nowhere / nowhere / not((vat)) /  / ");
			const st_id Before = FStudioWorld::AddView(Card, R"(<xpath expr="//sheet/group" position="before"><group string="New"><field name="active"/></group></xpath>)");
			CHECK_EQ(Said(), " / nowhere / not((vat)) /  / ");
			FStudioWorld::TakeAway("ir.ui.view", Before);
			// A frame round it begins with the same field, and takes its number.
			const st_id Round = FStudioWorld::AddView(Card, R"(<xpath expr="//sheet/group" position="before"><group string="Round"/></xpath><xpath expr="//group[@string='Round']" position="inside"><xpath expr="//group[@string='Outer']" position="move"/></xpath>)");
			CHECK_EQ(Said(), "nowhere /  / not((vat)) /  / ");
			FStudioWorld::TakeAway("ir.ui.view", Round);
			CHECK_EQ(Said(), "nowhere / nowhere / not((vat)) /  / ");
		});

		Run("studio arranging: when the field of a rule goes with its app the thing is as the app has it, and the rest stays", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({OnlyWhen(FieldAt("email"), "invisible", R"([["credit_limit", ">", 5]])"), OnlyWhen(FieldAt("vat"), "required", R"([["email", "!=", false]])"), SetAttribute(FieldAt("phone"), "string", "Rings")}), 0), 1);
			CHECK_EQ(FReadScreen(FStudioWorld::ScreenOf(World.Admin)).AttributeOf("email", "invisible"), "not((credit_limit > 5))");
			std::string Why;
			CHECK(Host::Uninstall("sale", Why));
			CHECK_EQ(Why, std::string());
			const FReadScreen Left(FStudioWorld::ScreenOf(World.Admin));
			CHECK_EQ(Left.AttributeOf("email", "invisible") + Left.AttributeOf("vat", "required") + Left.AttributeOf("phone", "string"), "((email))Rings");
		});

		Run("studio arranging: a field somebody may not see is not named to them by a rule, also beside a text with quotes", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({OnlyWhen(FieldAt("phone"), "readonly", R"([["email", "=", "it's or not"], ["credit_limit", ">", 5], ["vat", "=", "say \"so\""]])")}), 0), 1);
			CHECK(Has(FReadScreen(FStudioWorld::ScreenOf(World.Admin)).AttributeOf("phone", "readonly"), "credit_limit"));
			const std::string Sent = FReadScreen(FStudioWorld::ScreenOf(World.Seller)).AttributeOf("phone", "readonly");
			CHECK_EQ(Sent, R"(((email == "it's \or not")and(None > 5)and(vat == 'say "so"')))");
		});
	}

	// ---- how a field looks, and what can be done on a screen ----

	struct FSet
	{
		st_id View;
		FJsonDoc What;
		const char* Attribute;
		FStrings Taken, Refused;
	};

	void SettingTests()
	{
		Run("studio arranging: each thing that can be set is taken where it belongs, with the values it has, and no others", []
		{
			const FStudioWorld World;
			const st_id List = FStudioWorld::ViewCalled("contacts.view_partner_list"), Board = FStudioWorld::ViewCalled("contacts.view_partner_kanban"), Calendar = MadeOf("sale.order", "calendar", R"(<calendar date_start="date_order"><field name="partner_id"/></calendar>)");
			const std::vector<FSet> Sets{
				{.View = World.OrderForm, .What = ListAt("line_ids"), .Attribute = "editable", .Taken = {"bottom", "top", ""}, .Refused = {"1", "bottom top", "side", "bot"}},
				{.View = List, .What = ElementAt("list"), .Attribute = "editable", .Taken = {"top"}, .Refused = {"0"}},
				{.View = World.Form, .What = ElementAt("form"), .Attribute = "create", .Taken = {"0", ""}, .Refused = {"1", "false"}},
				{.View = World.Form, .What = ElementAt("form"), .Attribute = "edit", .Taken = {"0"}, .Refused = {"1"}},
				{.View = List, .What = ElementAt("list"), .Attribute = "delete", .Taken = {"0"}, .Refused = {"no"}},
				{.View = Board, .What = ElementAt("kanban"), .Attribute = "quick_create", .Taken = {"0"}, .Refused = {"1"}},
				{.View = List, .What = ElementAt("list"), .Attribute = "quick_create", .Taken = {}, .Refused = {"0", ""}},
				{.View = World.Form, .What = FieldAt("email"), .Attribute = "create", .Taken = {}, .Refused = {"0"}},
				{.View = Calendar, .What = ElementAt("calendar"), .Attribute = "quick_create", .Taken = {"0"}, .Refused = {"1"}},
				{.View = Calendar, .What = ElementAt("calendar"), .Attribute = "all_day", .Taken = {"locked"}, .Refused = {"locked'", "a b"}},
				{.View = Calendar, .What = ElementAt("calendar"), .Attribute = "date_delay", .Taken = {"amount"}, .Refused = {"5 5"}},
				{.View = Calendar, .What = ElementAt("calendar"), .Attribute = "progress", .Taken = {}, .Refused = {"amount"}},
				{.View = List, .What = FieldAt("email"), .Attribute = "optional", .Taken = {"show", "hide", ""}, .Refused = {"1"}},
				{.View = World.OrderForm, .What = ColumnAt("line_ids", "price"), .Attribute = "optional", .Taken = {"hide"}, .Refused = {"show hide"}},
				{.View = World.OrderForm, .What = ColumnAt("line_ids", "product_updatable"), .Attribute = "column_invisible", .Taken = {"0", ""}, .Refused = {"1", "state"}},
				{.View = World.Form, .What = FieldAt("kind"), .Attribute = "widget", .Taken = {"radio", "badge", ""}, .Refused = {"html", "many2many_tags", "Radio"}},
				{.View = World.Form, .What = ElementAt("group", "main"), .Attribute = "widget", .Taken = {}, .Refused = {"radio", ""}},
				{.View = World.OrderForm, .What = FieldAt("date_order"), .Attribute = "precision", .Taken = {"minute", "hour", "day", ""}, .Refused = {"second"}},
			};
			for (const FSet& One : Sets)
			{
				const std::string Name = One.Attribute;
				for (const std::string& Value : One.Taken)
				{
					const std::string Arch = Drawn(World, One.View, FJsonDoc::array({SetAttribute(One.What, One.Attribute, Value)}));
					CHECK_EQ(Name + "=" + Value + " " + (Has(Arch, " " + Name + "=\"" + Value + "\"") ? "1" : "0"), Name + "=" + Value + " " + (Value.empty() ? "0" : "1"));
				}
				for (const std::string& Value : One.Refused)
				{
					CHECK_EQ(Name + "=" + Value + " " + Refusal(World, One.View, SetAttribute(One.What, One.Attribute, Value)), Name + "=" + Value + " " + NoChange);
				}
			}
			// The engine says whether a field fits.
			CHECK(!Refusal(World, World.Form, SetAttribute(FieldAt("email"), "widget", "priority")).empty());
			CHECK(!Refusal(World, Calendar, SetAttribute(ElementAt("calendar"), "all_day", "amount")).empty());
		});
	}

	// ---- the bar over a board ----

	FJsonDoc BarOver(const char* Field, const FJsonDoc& Tones)
	{
		return FJsonDoc{{"do", "bar"}, {"what", ElementAt("kanban")}, {"field", Field}, {"tones", Tones}};
	}
	// A key for each of so many choices, with a colour.
	FJsonDoc ManyTones(int Count)
	{
		FJsonDoc Out = FJsonDoc::object();
		for (int At = 0; At < Count; ++At)
		{
			Out.emplace("choice" + std::to_string(At), "info");
		}
		return Out;
	}

	// A board of orders, with a bar of its app's where `bBar`.
	st_id BoardOfOrders(bool bBar)
	{
		const std::string Bar = bBar ? R"(<progressbar field="picking_policy" colors="{'one': 'info'}"/>)" : "";
		return MadeOf("sale.order", "kanban", "<kanban>" + Bar + R"(<card><field name="name"/></card></kanban>)");
	}

	void BarTests()
	{
		Run("studio arranging: a board gets a bar over its columns, before the app's, and loses the app's", []
		{
			const FStudioWorld World;
			const st_id Board = BoardOfOrders(true), Bare = BoardOfOrders(false);
			const FJsonDoc Ours = WithMember(BarOver("state", FJsonDoc::parse(R"({"cancel": "danger", "sale": "success"})")), "sum", "amount");
			for (const st_id View : {Board, Bare})
			{
				const std::string Arch = Drawn(World, View, FJsonDoc::array({Ours}));
				CHECK_EQ(AtPath(Arch, "/kanban/*[1]", "field") + " " + AtPath(Arch, "/kanban/*[1]", "colors") + " " + AtPath(Arch, "/kanban/*[1]", "sum_field"), "state {'cancel': 'danger', 'sale': 'success'} amount");
				CHECK_EQ(AtPath(Arch, "/kanban/progressbar[2]", "field"), View == Board ? "picking_policy" : "nowhere");
			}
			const std::string Plain = Drawn(World, Board, FJsonDoc::array({BarOver("state", FJsonDoc::object())}));
			CHECK(Has(Plain, R"(<progressbar field="state" colors="{}")") && !Has(Plain, "sum_field"));
			const FJsonDoc Off{{"do", "bar"}, {"what", ElementAt("kanban")}, {"field", ""}};
			CHECK(!Has(Drawn(World, Board, FJsonDoc::array({Off})), "progressbar"));
			CHECK(!Refusal(World, Bare, Off).empty() && Refusal(World, Bare, Off) != NoChange); // there is none to take away
			CHECK_EQ(Tried(World, Board, FJsonDoc::array({Ours, Off})).Error(), NoChange);
		});

		Run("studio arranging: a bar of anything but a kept choice and a kept number, or with other colours, is refused", []
		{
			const FStudioWorld World;
			const st_id Board = BoardOfOrders(false);
			const FJsonDoc Good = BarOver("state", ManyTones(20));
			CHECK_EQ(Refusal(World, Board, Good), std::string());
			FJsonDoc Toneless = Good, Fieldless = Good, Second = Good;
			Toneless.erase("tones");
			Fieldless.erase("field");
			Second["what"]["nth"] = 2;
			std::vector<FJsonDoc> Wrong{Toneless, Fieldless, Second, BarOver("state", ManyTones(21)), BarOver("state", FJsonDoc::array()), BarOver("", FJsonDoc::object()), BarOver("partner_id.state", FJsonDoc::object()), WithMember(Good, "sum", 5), WithMember(Good, "sum", ""), WithMember(Good, "more", "x"),
			                            WithMember(Good, "what", ElementAt("list")), WithMember(Good, "what", ElementAt("kanban", "x"))};
			for (const char* const Tones : {R"({"sale": "blue"})", R"({"sale": 5})", R"({"": "info"})", R"({"it's": "info"})", R"({"a\"b": "info"})", R"({"a\\b": "info"})", R"({"a\nb": "info"})"})
			{
				Wrong.push_back(BarOver("state", FJsonDoc::parse(Tones)));
			}
			for (const FJsonDoc& Change : Wrong)
			{
				CHECK_EQ(Change.dump() + " " + Refusal(World, Board, Change), Change.dump() + " " + NoChange);
			}
			const auto CannotShow = [](const char* Field)
			{ return "'" + std::string(Field) + "' cannot be shown in a bar over the columns: that takes a choice, and a number to add up."; };
			for (const char* const Field : {"name", "nowhere"})
			{
				CHECK_EQ(Refusal(World, Board, BarOver(Field, FJsonDoc::object())), CannotShow(Field));
			}
			for (const char* const Sum : {"state", "nowhere", "amount_total"}) // the last is worked out each time, and kept nowhere
			{
				CHECK_EQ(Refusal(World, Board, WithMember(Good, "sum", Sum)), CannotShow(Sum));
			}
			CHECK_EQ(Refusal(World, World.OrderForm, WithMember(Good, "what", ElementAt("form"))), NoChange);
			// Whole numbers and amounts of money can be added up as well.
			const char* const Named = R"(<kanban><card><field name="name"/></card></kanban>)";
			CHECK_EQ(Refusal(World, MadeOf("stock.picking.type", "kanban", Named), WithMember(BarOver("code", FJsonDoc::object()), "sum", "sequence")), std::string());
			CHECK_EQ(Refusal(World, MadeOf("product.product", "kanban", Named), WithMember(BarOver("type", FJsonDoc::object()), "sum", "list_price")), std::string());
		});
	}

	void AppsStudioArrangeTestsEach()
	{
		BeforeTests();
		ColumnTests();
		WhenTests();
		WrongRuleTests();
		AppUpdateTests();
		SettingTests();
		BarTests();
	}
} // namespace

extern const FArea AppsStudioArrangeTests;
constinit const FArea AppsStudioArrangeTests("studio arranging", {}, AppsStudioArrangeTestsEach);
