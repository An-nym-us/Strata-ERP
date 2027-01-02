// A second app as somebody could build it for this Strata, beside Kept.cpp: the one that brings files. It has a view, one that
// changes it, and a data file in every form README.md documents under "Data files". At a release it is copied as it stands, with the
// headers of that day, to tests/released, where it is never changed again (tests/mounting/ReleasedTests.cpp).
#include "Strata/Base.h"
#include "Strata/Model.h"

#include <Strata/BaseModels.h>

#include <algorithm>
#include <cstdint>
#include <string>

using namespace Strata;

struct FFilesShelf : TModel<FFilesShelf>
{
	STRATA_MODEL_CLASS(FFilesShelf)
	static constexpr auto _name = "files.shelf";
	static constexpr auto _description = "Files Shelf";
	static constexpr auto _order = "id";

	FChar Name = Char("name").Required();
	FInteger Places = Integer("places");
	FFloat Width = Float("width");
	FBoolean Locked = Boolean("locked");
	FDate Made = Date("made");
	FSelection Kind = Selection("kind", {{"oak", "Oak"}, {"steel", "Steel"}}).Default("oak");
	FHtml Notes = Html("notes");
	FMany2one CurrencyId = Many2one("currency_id", "res.currency");
	FMany2one ParentId = Many2one("parent_id", "files.shelf");
	FOne2many ChildIds = One2many("child_ids", "files.shelf", "parent_id");
	FMany2many NearIds = Many2many("near_ids", "files.shelf").Relation("files_shelf_near", "shelf_id", "near_id");

	STRATA_METHOD("count_them", CountThem)
	void CountThem_Implementation()
	{
		const int64_t Before = Base::SearchCount(Env()["files.shelf"], FDomain{});
		Base::Create(Env()["files.shelf"], Env().Vals({{"name", "counted"}, {"places", Before}}));
	}
	STRATA_METHOD("files_story", Story)
	std::string Story_Implementation();
};

namespace
{

	std::string NamesOf(const FRecordset& Shelves)
	{
		std::string Out;
		for (const FRecordset&& Shelf : Shelves)
		{
			Out += (Out.empty() ? "" : ",") + std::string(Shelf.Get("name").AsStr());
		}
		return Out;
	}

} // namespace

// What the files made of it, in one text.
std::string FFilesShelf::Story_Implementation()
{
	const FEnv In = Env();
	std::string Out;
	for (const FRecordset&& Shelf : Base::Search(In["files.shelf"], FDomain{}))
	{
		Out += std::string(Shelf.Get("name").AsStr()) + " " + std::to_string(Shelf.Get("places").AsInt()) + " " + std::to_string(Shelf.Get("width").AsFloat()) + (Shelf.Get("locked").AsBool() ? " locked" : " open") +
		       (Shelf.Get("made").IsNull() ? "" : " made") + " " + std::string(Shelf.Get("kind").AsStr()) + " " + NamesOf(Shelf.Related("currency_id")) + " in " + NamesOf(Shelf.Related("parent_id")) +
		       " with " + NamesOf(Shelf.Related("child_ids")) + " near " + NamesOf(Shelf.Related("near_ids")) + " " + std::string(Shelf.Get("notes").AsStr()) + "; ";
	}
	Out += std::string(Base::GetView(In["files.shelf"], 0, "form").Get("arch").AsStr());
	const FRecordset Action = In.Ref("files.action_shelves");
	const FRecordset Menu = In.Ref("files.menu_shelves");
	Out += "; " + std::string(Action.Get("name").AsStr()) + " of " + std::string(Action.Get("view_mode").AsStr()) + " under " + NamesOf(Menu.Related("parent_id"));
	Out += "; gone " + std::to_string(Base::SearchCount(In["files.shelf"], FDomain{{.Field = "name", .OperatorCode = ST_EQ, .Value = "an older version made it"}}));
	std::erase(Out, '\n');
	return Out;
}

STRATA_APP()
{
	App.Register<FFilesShelf>();
}

void StrataAppFiles(FApp& App) noexcept(false)
{
	App.Data("security/ir.model.access.csv", "id,name,model_id:id,group_id:id,perm_read,perm_write,perm_create,perm_unlink\naccess_shelf,shelf,model_files_shelf,base.group_user,1,1,1,1\n");
	App.Data("data/shelves.xml", R"(<?xml version="1.0" encoding="utf-8"?>
<odoo>
    <record id="shelf_old" model="files.shelf"><field name="name">an older version made it</field></record>
    <data>
        <record id="shelf_main" model="files.shelf">
            <field name="name">main</field>
            <field name="places">12</field>
            <field name="width">1.5</field>
            <field name="locked">True</field>
            <field name="made">2026-01-31</field>
            <field name="kind">steel</field>
            <field name="notes" type="html"><p>By the <b>door</b></p></field>
            <field name="currency_id" ref="base.EUR"/>
        </record>
    </data>
    <record id="shelf_side" model="files.shelf">
        <field name="name" eval="'side'"/>
        <field name="places" eval="7"/>
        <field name="width" eval="2.25"/>
        <field name="locked" eval="False"/>
        <field name="made" eval="None"/>
        <field name="parent_id" ref="files.shelf_main"/>
        <field name="near_ids" eval="[(6, 0, [ref('shelf_main'), ref('files.shelf_old')])]"/>
    </record>
    <record id="shelf_top" model="files.shelf">
        <field name="name">top</field>
        <field name="child_ids" eval="[(0, 0, {'name': 'left', 'places': 1}), Command.create({'name': 'right', 'places': 2})]"/>
        <field name="near_ids" eval="[(4, ref('shelf_main')), Command.link(ref('shelf_side'))]"/>
    </record>
    <delete id="files.shelf_old"/>
    <function model="files.shelf" name="count_them"/>
</odoo>
)");
	App.Data("data/files.shelf.csv", "id,name,places,parent_id/id\nshelf_low,low,3,shelf_main\nshelf_high,\"high, and far\",4,files.shelf_top\n");
	App.Data("views/shelf_views.xml", R"(<?xml version="1.0" encoding="utf-8"?>
<odoo>
    <record id="action_shelves" model="ir.actions.act_window">
        <field name="name">Shelves</field>
        <field name="res_model">files.shelf</field>
        <field name="view_mode">list,form</field>
    </record>
    <record id="view_shelf_form" model="ir.ui.view">
        <field name="name">files.shelf.form</field>
        <field name="model">files.shelf</field>
        <field name="arch" type="xml">
            <form string="Shelf">
                <header><button name="count_them" string="Count" type="object"/></header>
                <sheet>
                    <group name="main"><field name="name" placeholder="Where it stands"/><field name="places"/><field name="kind"/></group>
                    <group name="gone"><field name="notes"/></group>
                </sheet>
            </form>
        </field>
    </record>
    <record id="view_shelf_form_more" model="ir.ui.view">
        <field name="name">files.shelf.form.more</field>
        <field name="model">files.shelf</field>
        <field name="inherit_id" ref="view_shelf_form"/>
        <field name="arch" type="xml">
            <data>
                <xpath expr="//group[@name='main']" position="inside"><field name="width"/></xpath>
                <field name="places" position="before"><field name="made"/></field>
                <field name="places" position="after"><field name="locked"/></field>
                <xpath expr="//group[@name='gone']" position="replace"><field name="child_ids"/></xpath>
                <field name="name" position="attributes"><attribute name="placeholder">Name of the shelf</attribute></field>
            </data>
        </field>
    </record>
    <menuitem id="menu_files" name="Files" sequence="50">
        <menuitem id="menu_shelves" action="action_shelves" sequence="1"/>
    </menuitem>
</odoo>
)");
}
