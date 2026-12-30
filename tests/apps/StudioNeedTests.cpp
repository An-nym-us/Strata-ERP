// Studio: who needs what somebody hides, takes off, keeps to a role or calls otherwise, and that nothing is published with which
// nothing new could be saved any more.
#include "StudioWorld.h"
#include "Harness.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "Strata/Server.h"
#include "worlds/LoginWorld.h"
#include "worlds/OfTest.h"

#include <studio/Needs.h>

#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <map>
#include <string>
#include <string_view>

using namespace Strata;
using namespace StudioTests;

namespace
{
	// What an app that builds on screens was asked about these, and what it answers: a line added to the others', or, where it is
	// no line, all there is.
	constinit TOfTest<std::string> GAsked;
	constinit TOfTest<FJsonDoc> GSaid;
} // namespace

struct FTNeedSaid : TExtend<FTNeedSaid, FStudioNeed>
{
	STRATA_MODEL_CLASS(FTNeedSaid)
	STRATA_METHOD("_needed_by", OnNeededBy)
	std::string OnNeededBy_Implementation(FSuper Super, std::string_view Asked)
	{
		*GAsked = Asked;
		FJsonDoc Lines = FJsonDoc::parse(std::string(Super(Asked)));
		if (GSaid->is_object())
		{
			Lines.push_back(*GSaid);
		}
		return GSaid->is_string() ? GSaid->dump() : Lines.dump();
	}
};

// Something with a field for each way in which one that has to be filled in fills itself in.
struct FTWish : TModel<FTWish>
{
	STRATA_MODEL_CLASS(FTWish)
	static constexpr auto _name = "t.wish";
	static constexpr auto _description = "Wish";

	FChar Name = Char("name").Required();
	FChar Kind = Char("kind").Default("usual");
	FChar More = Char("more");
	FChar Place = Char("place").Required(); // taken from the kind as the form opens
	FChar Motto = Char("motto").Required().Compute("_compute_motto").Depends({"name"}).Store().Readonly(false);
	FMany2one PartnerId = Many2one("partner_id", "res.partner").Required();
	FChar PartnerName = Char("partner_name").Required().Related("partner_id.name").Store().Readonly(false);

	STRATA_METHOD("_compute_motto", ComputeMotto)
	void ComputeMotto_Implementation()
	{
		for (const FTWish& Wish : *this)
		{
			Wish.Set("motto", Wish.Get("name"));
		}
	}
	STRATA_ONCHANGE("_onchange_kind", OnchangeKind, "kind")
	void OnchangeKind_Implementation()
	{
		Set("place", Get("kind"));
	}
};

STRATA_STATIC_APP(AppTneeds, "tneeds", "1.0", "sale,studio")
{
	App.Register<FTNeedSaid, FTWish>();
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\nwish,Wish,model_t_wish,base.group_user,1,1,1,1\n");
	App.Data("views/wishes.xml", R"(<odoo>
	<record id="view_wish_form" model="ir.ui.view">
		<field name="name">t.wish.form</field><field name="model">t.wish</field>
		<field name="arch" type="xml"><form string="Wish"><field name="name" string="Buyer"/><field name="kind"/><field name="more"/><field name="place"/><field name="motto"/><field name="partner_id"/><field name="partner_name"/></form></field>
	</record>
</odoo>)");
	App.Texts("nl", "msgctxt \"t.wish,view.Buyer\"\nmsgid \"Buyer\"\nmsgstr \"Koper\"\n");
}

namespace
{
	FStrings WithNeeds()
	{
		return {"sale", "studio", "tneeds"};
	}

	FJsonDoc Hidden(const FJsonDoc& What)
	{
		return SetAttribute(What, "invisible", "1");
	}
	FJsonDoc List(std::initializer_list<FJsonDoc> Changes)
	{
		return FJsonDoc::array_t(Changes);
	}

	// The needs of one kind, of those that were told.
	FJsonDoc Only(const FJsonDoc& Needs, const char* Why)
	{
		FJsonDoc Out = FJsonDoc::array();
		std::ranges::copy_if(Needs, std::back_inserter(Out), [&](const FJsonDoc& Need)
		{ return Need["why"] == Why; });
		return Out;
	}

	// What has to be filled in, "partner_id" where nobody can any more and "partner_id for A, B" where only these roles can.
	std::string Missing(const FJsonDoc& Needs)
	{
		std::string Out;
		for (const FJsonDoc& Need : Only(Needs, "required"))
		{
			Out += (Out.empty() ? "" : "; ") + Need["field"].get<std::string>() + (Need["stops"] == true ? "" : " for " + Need["roles"].dump());
		}
		return Out;
	}

	// The full name of a role, as people read it.
	std::string RoleCalled(const char* Key)
	{
		std::string Out;
		AsSystem([&](FEnv& Env)
		{ Out = std::string(Env.Ref(Key).Get("full_name").AsStr()); });
		return Out;
	}

	void RequiredTests()
	{
		Run("studio: what has to be filled in cannot be taken from everybody", []
		{
			const FStudioWorld World;
			const FJsonDoc Customer = FieldAt("partner_id");
			for (const FJsonDoc& Changes : {List({Hidden(Customer)}), List({SetAttribute(Customer, "readonly", "1")}), List({Without("partner_id")}), List({Hidden(ElementAt("group", "customer"))}), List({MoveTo(Customer, "inside", ElementAt("group", "dates")), Hidden(ElementAt("group", "dates"))})})
			{
				const FJsonDoc Needs = World.Told("needed_by", Changes, World.OrderForm);
				CHECK_EQ(Changes.dump() + Missing(Needs), Changes.dump() + "partner_id");
				CHECK_EQ(Only(Needs, "required")[0]["app"], "sale");
				// The draft is kept and shown; only publishing it is refused, and then nothing has changed.
				CHECK_EQ(World.Keep(World.Admin, Changes.dump(), 0, World.OrderForm).Error(), std::string());
				const FRemote Refused = World.PublishDraft(World.Admin, 0, "", World.OrderForm);
				CHECK_EQ(Refused.Status, 422);
				CHECK_EQ(Refused.Error(), std::string("Nothing new can be saved on this screen without 'Partner', so it has to stay where people can fill it in."));
				CHECK_EQ(World.LayerCount(), 0);
			}
			CHECK_EQ(World.WorkOf(World.Admin, World.OrderForm)["published"], 0);
		});

		Run("studio: a screen's own words for a field are the ones a refusal uses", []
		{
			const FStudioWorld World;
			FStudioWorld::AddView(World.OrderForm, CallingIt("//field[@name='partner_id']", "Buyer"), "extension", "sale.order");
			CHECK_EQ(World.Keep(World.Admin, List({Hidden(FieldAt("partner_id"))}).dump(), 0, World.OrderForm).Error(), std::string());
			CHECK(Has(World.PublishDraft(World.Admin, 0, "", World.OrderForm).Error(), "without 'Buyer'"));
		});

		Run("studio: what can still be filled in, or fills itself in, is not missed", []
		{
			const FStudioWorld World;
			const FJsonDoc Customer = FieldAt("partner_id");
			// A field of no order's need, one that starts with a value, one that is only read, and one that
			// stands somewhere else as well.
			for (const FJsonDoc& Changes : {List({Hidden(FieldAt("note"))}), List({Hidden(FieldAt("date_order"))}), List({Hidden(FieldAt("amount_total"))}), List({Hidden(Customer), AddTo("field", "partner_id", "after", FieldAt("date_order"))}), List({MoveTo(Customer, "after", FieldAt("date_order"))}), FJsonDoc(FJsonDoc::array())})
			{
				CHECK_EQ(Changes.dump() + Missing(World.Told("needed_by", Changes, World.OrderForm)), Changes.dump());
			}
			CHECK_EQ(World.Publish(World.Admin, List({Hidden(FieldAt("note")), Hidden(FieldAt("date_order"))}), 0, "", World.OrderForm), 1);
		});

		Run("studio: where nothing new is made, nothing is missed", []
		{
			const FStudioWorld World;
			const FJsonDoc Changes = List({Hidden(FieldAt("partner_id"))});
			FStudioWorld::AddView(World.OrderForm, R"(<xpath expr="//form" position="attributes"><attribute name="create">0</attribute></xpath>)", "extension", "sale.order");
			CHECK_EQ(Missing(World.Told("needed_by", Changes, World.OrderForm)), std::string());
			CHECK_EQ(World.Publish(World.Admin, Changes, 0, "", World.OrderForm), 1);
		});

		Run("studio: kept to a role, a field that has to be filled in is a warning with the role's name", []
		{
			const FStudioWorld World;
			const FJsonDoc Changes = List({KeepTo(FieldAt("partner_id"), {"base.group_system"})});
			CHECK_EQ(Missing(World.Told("needed_by", Changes, World.OrderForm)), "partner_id for " + FJsonDoc::array({RoleCalled("base.group_system")}).dump());
			// The same roles asked for round it, and one more place that asks for none.
			CHECK_EQ(Missing(World.Told("needed_by", List({KeepTo(ElementAt("group", "customer"), {"base.group_system"})}), World.OrderForm)), "partner_id for " + FJsonDoc::array({RoleCalled("base.group_system")}).dump());
			CHECK_EQ(Missing(World.Told("needed_by", List({AddTo("field", "partner_id", "after", FieldAt("amount")), Changes[0]}), World.OrderForm)), std::string());
			CHECK_EQ(World.Publish(World.Admin, Changes, 0, "", World.OrderForm), 1);
		});

		Run("studio: what an app shows to some roles alone the others save without, so it may go", []
		{
			const FStudioWorld World;
			FStudioWorld::AddView(World.OrderForm, R"(<field name="partner_id" position="attributes"><attribute name="groups">base.group_erp_manager</attribute></field>)", "extension", "sale.order");
			const FJsonDoc Hide = Hidden(FieldAt("partner_id"));
			CHECK_EQ(Missing(World.Told("needed_by", List({Hide}), World.OrderForm)), std::string());
			CHECK_EQ(Missing(World.Told("needed_by", List({KeepTo(FieldAt("partner_id"), {"base.group_system"})}), World.OrderForm)), std::string());
			CHECK_EQ(World.Publish(World.Admin, List({Hide}), 0, "", World.OrderForm), 1);
			// Everybody has it at one more place: there it is missed.
			FStudioWorld::AddView(World.OrderForm, R"(<field name="date_order" position="after"><field name="partner_id"/></field>)", "extension", "sale.order");
			CHECK_EQ(Missing(World.Told("needed_by", List({Hide, Hidden(ElementAt("field", "partner_id", 2))}), World.OrderForm)), std::string("partner_id"));
		});

		Run("studio: what the model fills in as a form opens, works out or reads through a link that is chosen is not missed", []
		{
			const FStudioWorld World(WithNeeds());
			const st_id Wishes = FStudioWorld::ViewCalled("tneeds.view_wish_form");
			const auto MissedWith = [&](const FJsonDoc& Changes)
			{ return Missing(World.Told("needed_by", Changes, Wishes)); };
			const FJsonDoc Place = FieldAt("place");
			const FJsonDoc Partner = Hidden(FieldAt("partner_id"));
			const FJsonDoc PartnerName = Hidden(FieldAt("partner_name"));
			CHECK_EQ(MissedWith(List({Hidden(Place), Hidden(FieldAt("motto")), PartnerName})), std::string());
			// What the form proposes is only kept where the field is on it.
			CHECK_EQ(MissedWith(List({Without("place")})), std::string("place"));
			CHECK_EQ(MissedWith(List({KeepTo(Place, {"base.group_system"})})), "place for " + FJsonDoc::array({RoleCalled("base.group_system")}).dump());
			CHECK_EQ(MissedWith(List({Hidden(FieldAt("name"))})), std::string("name"));
			// With neither the link nor what is read through it, nothing says whom it is about.
			CHECK_EQ(MissedWith(List({Partner, PartnerName})), std::string("partner_id; partner_name"));
		});

		Run("studio: what only the screen asks for, always or for some records, is a warning, as the app may refuse without it", []
		{
			const FStudioWorld World(WithNeeds());
			const st_id Wishes = FStudioWorld::ViewCalled("tneeds.view_wish_form");
			const auto Asked = [&](const FJsonDoc& Changes, st_id View)
			{ return Only(World.Told("needed_by", Changes, View), "asked_for"); };
			// A contact's name: its screen asks for it of a contact, and the app refuses one without it.
			const FJsonDoc Needs = Asked(List({Hidden(FieldAt("name"))}), World.Form);
			CHECK_EQ(Needs, List({FJsonDoc{{"why", "asked_for"}, {"field", "name"}, {"label", ""}, {"app", "contacts"}, {"roles", FJsonDoc::array()}, {"stops", false}}}));
			CHECK_EQ(Asked(List({KeepTo(FieldAt("name"), {"base.group_system"})}), World.Form)[0]["roles"], FJsonDoc::array({RoleCalled("base.group_system")}));
			CHECK_EQ(Asked(List({Hidden(FieldAt("email"))}), World.Form), FJsonDoc::array()); // nobody asks for it
			CHECK_EQ(World.Publish(World.Admin, List({Hidden(FieldAt("name"))}), 0), 1);

			// One the model asks for itself is told once, as what stops; one that starts with a value, or is not asked for, is not told.
			const FJsonDoc Both = List({Hidden(FieldAt("name")), Hidden(FieldAt("kind"))});
			const auto Asking = [&](const char* Value)
			{ FStudioWorld::AddView(Wishes, std::string(R"(<data><field name="name" position="attributes"><attribute name="required">1</attribute></field><field name="kind" position="attributes"><attribute name="required">1</attribute></field><field name="more" position="attributes"><attribute name="required">)") + Value + "</attribute></field></data>", "extension", "t.wish"); };
			Asking("False");
			CHECK_EQ(Asked(List({Hidden(FieldAt("more"))}), Wishes), FJsonDoc::array());
			Asking("kind == 'usual'");
			CHECK_EQ(Asked(Both, Wishes), FJsonDoc::array());
			CHECK_EQ(Missing(World.Told("needed_by", Both, Wishes)), std::string("name"));
			CHECK_EQ(Asked(List({Hidden(FieldAt("more"))}), Wishes).size(), size_t{1});
			// Where nobody could type it in before, nothing is lost.
			FStudioWorld::AddView(Wishes, R"(<field name="more" position="attributes"><attribute name="readonly">1</attribute></field>)", "extension", "t.wish");
			CHECK_EQ(Asked(List({Hidden(FieldAt("more"))}), Wishes), FJsonDoc::array());
		});

		Run("studio: a company's name cannot be taken off its form, as its contact is made from it", []
		{
			const FStudioWorld World;
			const st_id Companies = FStudioWorld::ViewCalled("base.view_company_form");
			const FJsonDoc Changes = List({Hidden(FieldAt("name"))});
			CHECK_EQ(Missing(World.Told("needed_by", Changes, Companies)), std::string("name"));
			CHECK_EQ(World.Keep(World.Admin, Changes.dump(), 0, Companies).Error(), std::string());
			CHECK_EQ(World.PublishDraft(World.Admin, 0, "", Companies).Status, 422);
			CHECK_EQ(Missing(World.Told("needed_by", List({Hidden(FieldAt("street"))}), Companies)), std::string()); // read through the same link, and nobody has to say it
		});

		Run("studio: a field is called as whoever asks reads it on the screen", []
		{
			const FStudioWorld World(WithNeeds());
			const st_id Wishes = FStudioWorld::ViewCalled("tneeds.view_wish_form");
			const FJsonDoc Changes = List({Hidden(FieldAt("name"))});
			const auto Asked = [&](const char* Method, const FJsonDoc& Arguments, const char* Lang)
			{ return On(World.Admin, "studio.screen", std::string("call/") + Method, FJsonDoc{{"args", Arguments}, {"context", {{"lang", Lang}}}}); };
			CHECK_EQ(World.Keep(World.Admin, Changes.dump(), 0, Wishes).Error(), std::string());
			for (const auto& [Lang, Label] : std::map<std::string, std::string>{{"en", "Buyer"}, {"nl", "Koper"}})
			{
				const FRemote Needs = Asked("needed_by", FJsonDoc::array({Wishes, Changes.dump()}), Lang.c_str());
				CHECK_EQ(Needs.Error(), std::string());
				const FJsonDoc Required = Only(FJsonDoc::parse(Needs.Body["result"].get<std::string>()), "required");
				CHECK_EQ(Required[0]["label"], Label);
				CHECK(Has(Asked("publish", FJsonDoc::array({Wishes, "", 0}), Lang.c_str()).Error(), "without '" + Label + "'"));
			}
		});

		Run("studio: what a line has to have counts while lines can be written", []
		{
			const FStudioWorld World;
			const FJsonDoc LineName = ElementAt("field", "name", 2); // the first is the order's own
			CHECK_EQ(Missing(World.Told("needed_by", List({Hidden(LineName)}), World.OrderForm)), std::string("line_ids/name"));
			CHECK_EQ(Missing(World.Told("needed_by", List({Hidden(FieldAt("line_ids"))}), World.OrderForm)), std::string());
			// An app that never shows the column has another way to fill it.
			FStudioWorld::AddView(World.OrderForm, R"(<xpath expr="//field[@name='line_ids']/list/field[@name='name']" position="attributes"><attribute name="column_invisible">1</attribute></xpath>)", "extension", "sale.order");
			CHECK_EQ(Missing(World.Told("needed_by", List({Hidden(LineName)}), World.OrderForm)), std::string());
		});

		Run("studio: a field an app shows for some records alone is missed as any other, and one it keeps from everybody is not", []
		{
			const FStudioWorld World;
			const auto OfAnApp = [&](const char* Value)
			{ return FStudioWorld::AddView(World.OrderForm, std::string(R"(<field name="partner_id" position="attributes"><attribute name="invisible">)") + Value + "</attribute></field>", "extension", "sale.order"); };
			const FJsonDoc Changes = List({Hidden(FieldAt("partner_id"))});
			OfAnApp("state != 'draft'");
			CHECK_EQ(Missing(World.Told("needed_by", Changes, World.OrderForm)), std::string("partner_id"));
			OfAnApp("True");
			CHECK_EQ(Missing(World.Told("needed_by", Changes, World.OrderForm)), std::string());
		});

		Run("studio: a list is asked about only where its rows are written in it", []
		{
			const FStudioWorld World;
			const st_id Tags = FStudioWorld::ViewCalled("contacts.view_partner_tag_list");
			const st_id Orders = FStudioWorld::ViewCalled("sale.view_order_list");
			CHECK_EQ(Missing(World.Told("needed_by", List({Hidden(FieldAt("name"))}), Tags)), std::string("name"));
			CHECK_EQ(Missing(World.Told("needed_by", List({Hidden(FieldAt("partner_id"))}), Orders)), std::string());
		});
	}

	void SaidTests()
	{
		Run("studio: an app that builds on screens is told what became of the fields, and its line comes after the others", []
		{
			const FStudioWorld World(WithNeeds());
			*GSaid = FJsonDoc();
			const FJsonDoc Changes = List({Hidden(FieldAt("email")), Without("zip"), SetAttribute(FieldAt("vat"), "string", "Tax number"), KeepTo(FieldAt("phone"), {"base.group_system"})});
			CHECK_EQ(Only(World.Told("needed_by", Changes), "said"), FJsonDoc::array());
			CHECK_EQ(FJsonDoc::parse(*GAsked), (FJsonDoc{{"view", World.Form}, {"model", "res.partner"}, {"gone", FJsonDoc::array({"email", "zip"})}, {"kept", FJsonDoc::array({"phone"})}, {"renamed", FJsonDoc::array({"vat"})}}));
			*GSaid = FJsonDoc{{"app", "tneeds"}, {"what", "The page Shop shows it."}, {"more", "nothing a line may hold"}};
			const FJsonDoc Needs = World.Told("needed_by", List({Hidden(FieldAt("partner_id"))}), World.OrderForm);
			CHECK_EQ(Needs.size(), 2);
			CHECK_EQ(Needs[0]["why"], "required");
			CHECK_EQ(Needs[1], (FJsonDoc{{"why", "said"}, {"app", "tneeds"}, {"what", "The page Shop shows it."}, {"stops", false}}));
			CHECK_EQ(World.Publish(World.Admin, List({Hidden(FieldAt("email"))}), 0), 1); // it is a warning
		});

		Run("studio: an app that cannot do without a field stops publishing, in its own words", []
		{
			const FStudioWorld World(WithNeeds());
			*GSaid = FJsonDoc{{"app", "tneeds"}, {"what", "Nobody could order any more."}, {"stops", true}};
			const FJsonDoc Changes = List({Hidden(FieldAt("email"))});
			CHECK_EQ(Only(World.Told("needed_by", Changes), "said")[0]["stops"], true);
			CHECK_EQ(World.Keep(World.Admin, Changes.dump()).Error(), std::string());
			const FRemote Refused = World.PublishDraft(World.Admin, 0);
			CHECK_EQ(Refused.Status, 422);
			CHECK_EQ(Refused.Error(), std::string("Nobody could order any more."));
			CHECK_EQ(World.LayerCount(), 0);
			*GSaid = "no list";
			const FRemote Unread = FStudioWorld::Ask(World.Admin, "needed_by", FJsonDoc::array({World.Form, Changes.dump()}));
			CHECK_EQ(Unread.Status, 422);
			CHECK_EQ(Unread.Error(), std::string("This arrangement cannot be read."));
		});
	}

	void OtherScreenTests()
	{
		Run("studio: a view that comes later and would lose its place is named, with what it puts there", []
		{
			const FStudioWorld World;
			FStudioWorld::AddLayer(World.Form, R"(<data><field name="phone" position="attributes"><attribute name="string">Rings</attribute></field><field name="email" position="after"><field name="city"/><group><field name="zip"/></group></field></data>)");
			FStudioWorld::AddLayer(World.Form, R"(<field name="vat" position="attributes"><attribute name="string">Tax</attribute></field>)", "tax");
			FStudioWorld::AddLayer(World.Form, CallingIt("//field[@string='nowhere']", "x"), "lost before");
			CHECK_EQ(World.Told("needed_by", PhoneFirst()), FJsonDoc::array());
			const FJsonDoc Lost = Only(World.Told("needed_by", List({Without("email"), Without("vat")})), "hangs_on");
			CHECK_EQ(Lost, List({FJsonDoc{{"why", "hangs_on"}, {"app", ""}, {"what", "afterwards"}, {"fields", FJsonDoc::array({"city", "zip"})}, {"stops", false}}, FJsonDoc{{"why", "hangs_on"}, {"app", ""}, {"what", "tax"}, {"fields", FJsonDoc::array({"vat"})}, {"stops", false}}}));
			CHECK_EQ(World.Publish(World.Admin, List({Without("email")}), 0), 1); // it is a warning
			// Of what is published already the same is told again: the screen is compared with the one the apps ship.
			CHECK_EQ(Only(World.Told("needed_by", List({Without("email")})), "hangs_on").size(), 1);
		});

		Run("studio: a later view that loses its place with several changes is one line, with each field once", []
		{
			const FStudioWorld World;
			const auto Setting = [](const std::string& Field, const std::string& Attribute)
			{ return "<field name=\"" + Field + R"(" position="attributes"><attribute name=")" + Attribute + "\">Theirs</attribute></field>"; };
			FStudioWorld::AddLayer(World.Form, "<data>" + Setting("email", "string") + Setting("email", "placeholder") + Setting("vat", "string") + "</data>");
			const FJsonDoc Lost = Only(World.Told("needed_by", List({Without("email"), Without("vat")})), "hangs_on");
			CHECK_EQ(Lost.size(), 1);
			CHECK_EQ(Lost[0]["fields"], FJsonDoc::array({"email", "vat"}));
		});

		Run("studio: a screen made out of this one is named where something there would lose its place", []
		{
			const FStudioWorld World;
			const st_id Small = FStudioWorld::AddView(World.Form, R"(<field name="vat" position="attributes"><attribute name="string">Tax</attribute></field>)", "primary");
			CHECK_EQ(Only(World.Told("needed_by", List({Without("email")})), "made_of"), FJsonDoc::array());
			FStudioWorld::AddLayer(Small, R"(<field name="email" position="attributes"><attribute name="string">Mail</attribute></field>)", "small");
			const FJsonDoc Needs = World.Told("needed_by", List({Without("email")}));
			CHECK_EQ(Only(Needs, "made_of"), List({FJsonDoc{{"why", "made_of"}, {"screen", {{"kind", "form"}, {"title", "Contact"}, {"view", "an app's"}}}, {"app", ""}, {"what", "small"}, {"fields", FJsonDoc::array({"email"})}, {"stops", false}}}));
			CHECK_EQ(Only(Needs, "hangs_on"), FJsonDoc::array());
			// What was arranged on that screen counts as well, and is Studio's.
			CHECK_EQ(World.Publish(World.Admin, FJsonDoc::array({SetAttribute(FieldAt("phone"), "string", "Rings")}), 0, "", Small), 1);
			CHECK_EQ(Only(World.Told("needed_by", List({Without("phone")})), "made_of")[0]["app"], "studio");
		});

		Run("studio: other screens that still use a field's old name are told, and those made out of this one are not", []
		{
			const FStudioWorld World;
			FStudioWorld::AddView(World.Form, R"(<field name="vat" position="attributes"><attribute name="string">Tax</attribute></field>)", "primary");
			const auto Kinds = [&](const FJsonDoc& Changes)
			{
				std::map<std::string, std::string> Out;
				for (const FJsonDoc& Need : Only(World.Told("needed_by", Changes), "called"))
				{
					CHECK(Need["field"] == "email" && Need["stops"] == false);
					const FJsonDoc& Screen = Need["screen"];
					Out[Screen["view"].get<std::string>()] = Screen["kind"].get<std::string>() + " '" + Screen["title"].get<std::string>() + "' " + Need["label"].get<std::string>();
				}
				return Out;
			};
			const std::map<std::string, std::string> Told = Kinds(EmailCalled("Write to"));
			CHECK_EQ(Told.count("an app's"), 0);
			CHECK_EQ(Told.count("res.partner.form"), 0);
			CHECK_EQ(Told.at("res.partner.kanban"), std::string("kanban '' "));
			CHECK_EQ(Told.at("res.partner.document"), std::string("document 'Contact Card' "));
			CHECK(Kinds(PhoneFirst()).empty());
			// Called so there as well by now, it is not among them.
			const st_id Cards = FStudioWorld::ViewCalled("contacts.view_partner_kanban");
			CHECK_EQ(World.Publish(World.Admin, EmailCalled("Write to"), 0, "", Cards), 1);
			CHECK_EQ(Kinds(EmailCalled("Write to")).count("res.partner.kanban"), 0);
			CHECK_EQ(Kinds(EmailCalled("Mail")).at("res.partner.kanban"), std::string("kanban '' Write to"));
			// A screen without a title goes by the name of a window that opens it.
			AsSystem([&](FEnv& Env)
			{
				Base::Create(Env["ir.actions.act_window"], Env.Vals({{"name", "People"}, {"res_model", "res.partner"}, {"view_id", FValue::Ref(Cards)}}));
				Env.Commit();
			});
			CHECK_EQ(Kinds(EmailCalled("Mail")).at("res.partner.kanban"), std::string("kanban 'People' Write to"));
		});

		Run("studio: a screen without a title goes by the name of a window that is there for whoever asks", []
		{
			const FStudioWorld World;
			const st_id Cards = FStudioWorld::ViewCalled("contacts.view_partner_kanban");
			const auto Open = [&](const char* Name, const char* Model, const char* Domain = "")
			{
				AsSystem([&](FEnv& Env)
				{
					Base::Create(Env["ir.actions.act_window"], Env.Vals({{"name", Name}, {"res_model", Model}, {"domain", Domain}, {"view_id", FValue::Ref(Cards)}}));
					Env.Commit();
				});
			};
			const auto TitleFor = [&](const Server::FHeaders& Who)
			{
				const FRemote Got = FStudioWorld::Ask(Who, "needed_by", FJsonDoc::array({World.Form, EmailCalled("Write to").dump()}));
				CHECK_EQ(Got.Error(), std::string());
				CHECK(&Who == &World.Admin || !Has(Got.Body.dump(), "Best buyers"));
				for (const FJsonDoc& Need : Only(FJsonDoc::parse(Got.Body["result"].get<std::string>()), "called"))
				{
					if (Need["screen"]["view"] == "res.partner.kanban")
					{
						return Need["screen"]["title"].get<std::string>();
					}
				}
				return std::string("not told");
			};
			// Ada looks after the settings and may not read orders, nor how many somebody has: neither window is there for her.
			Open("Best buyers", "sale.order");
			Open("Best buyers", "res.partner", OfBuyers);
			CHECK_EQ(TitleFor(World.Admin) + "/" + TitleFor(World.Ada), std::string("Best buyers/"));
			Open("People", "res.partner");
			CHECK_EQ(TitleFor(World.Admin) + "/" + TitleFor(World.Ada), std::string("Best buyers/People"));
		});

		Run("studio: asking who needs something changes nothing", []
		{
			const FStudioWorld World;
			CHECK_EQ(World.Publish(World.Ada, PhoneFirst(), 0), 1);
			FStudioWorld::AddLayer(World.Form, R"(<field name="email" position="after"><field name="city"/></field>)");
			const std::string Shown = FStudioWorld::ScreenOf(World.Seller);
			const std::map<std::string, std::string> Views = FStudioWorld::ShippedViews();
			const auto Layer = FStudioWorld::OnlyLayer();
			CHECK(!World.Told("needed_by", List({Without("email")})).empty());
			CHECK_EQ(World.ScreenOf(World.Seller), Shown);
			CHECK(World.ShippedViews() == Views);
			CHECK(World.OnlyLayer().Id == Layer.Id && World.OnlyLayer().Written == Layer.Written);
			CHECK_EQ(World.Ask(World.Admin, "needed_by", FJsonDoc::array({World.Form, R"([{"do": "nothing"}])"})).Status, 422);
		});
	}

	void AppsStudioNeedTestsEach()
	{
		RequiredTests();
		SaidTests();
		OtherScreenTests();
	}
} // namespace

extern const FArea AppsStudioNeedTests;
constinit const FArea AppsStudioNeedTests("studio needs", {&AppTneeds}, AppsStudioNeedTestsEach);
