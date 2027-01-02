// The contacts app's models. Other apps include this to use them and to add to them.
// res.partner itself belongs to the base app (apps/base/models/res_partner.h), as in Odoo; this
// app gives it a kind, tags and a greeting, and the screens to work with it.
#pragma once
#include <Strata/BaseModels.h>

namespace Contacts
{
	inline constexpr Strata::TField<std::string_view> Name{"name"};
	inline constexpr Strata::TField<std::string_view> Email{"email"};
	inline constexpr Strata::TField<std::string_view> Kind{"kind"};
	inline constexpr Strata::TField<Strata::FRecordset> TagIds{"tag_ids"};         // on res.partner
	inline constexpr Strata::TField<Strata::FRecordset> PartnerIds{"partner_ids"}; // on res.partner.tag
	inline constexpr Strata::TMethod<std::string_view()> Greeting{"greeting"};
} // namespace Contacts

// class ResPartnerTag(models.Model):
//     _name = 'res.partner.tag'
struct FResPartnerTag : Strata::TModel<FResPartnerTag>
{
	STRATA_MODEL_CLASS(FResPartnerTag)
	static constexpr auto _name = "res.partner.tag";
	static constexpr auto _description = "Contact tag";

	Strata::FChar Name = Char("name").Required();
	// Tags and contacts are linked many-to-many; each side lists the other.
	Strata::FMany2many PartnerIds = Many2many("partner_ids", "res.partner").String("Partners");
};

// class ResPartner(models.Model):
//     _inherit = 'res.partner'
//
// Adds to the base app's contact. Built on its class, so Name, Email and the rest
// are members here as well.
struct FContactsPartner : Strata::TExtend<FContactsPartner, Strata::FResPartner>
{
	STRATA_MODEL_CLASS(FContactsPartner)
	Strata::FSelection Kind = Selection("kind", {{"person", "Person"}, {"company", "Company"}}).Default("person");
	Strata::TMany2many<FResPartnerTag> TagIds = Many2many("tag_ids", "res.partner.tag").String("Tags");

	STRATA_METHOD("greeting", Greeting)
	std::string Greeting_Implementation()
	{
		return "Hello " + Name;
	}
};

// class ResPartner(models.Model):
//     _name = 'res.partner'
//     _inherit = ['res.partner', 'mail.thread', 'mail.activity.mixin']
//
// A contact has a chatter.
struct FContactsThread : Strata::TModel<FContactsThread>
{
	STRATA_MODEL_CLASS(FContactsThread)
	static constexpr auto _name = "res.partner";
	static constexpr auto _inherit = "res.partner, mail.thread, mail.activity.mixin";

	Strata::FChar Email = Char("email").Tracking();
	Strata::FChar Phone = Char("phone").Tracking();
	Strata::FBoolean Active = Boolean("active").Tracking();
};
