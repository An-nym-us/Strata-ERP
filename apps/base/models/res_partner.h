// Contacts: people and organisations, and their address written as the post of its country has it
// (apps/base/models/res_partner.cpp).
#pragma once

#include <base/models/res_country.h>

namespace Strata
{

	// class Partner(models.Model):
	//     _name = 'res.partner'
	//
	// A person or an organisation: a customer, a supplier, a company's own
	// address, and (once users exist) everyone who logs in. Apps add to it; the
	// contacts app gives it its screens.
	struct FResPartner : TModel<FResPartner>
	{
		STRATA_MODEL_CLASS(FResPartner)
		static constexpr auto _name = "res.partner";
		static constexpr auto _description = "Contact";

		FChar Name = Char("name").Index().TextIndex();
		FSelection Type = Selection("type", {{"contact", "Contact"}, {"invoice", "Invoice Address"}, {"delivery", "Delivery Address"}, {"other", "Other Address"}})
		                      .String("Address Type")
		                      .Default("contact");
		FChar Email = Char("email").TextIndex();
		FChar Phone = Char("phone");
		FChar Street = Char("street");
		FChar Street2 = Char("street2");
		FChar Zip = Char("zip");
		FChar City = Char("city");
		TMany2one<FResCountryState> StateId = Many2one("state_id", "res.country.state").String("State").OnDelete(Restrict);
		TMany2one<FResCountry> CountryId = Many2one("country_id", "res.country").String("Country").OnDelete(Restrict);
		FChar Vat = Char("vat").String("Tax ID").Help("The number the tax office knows the contact by. Printed documents show it.");
		FMany2one Image1920 = Image("image_1920").String("Image");
		// A language code such as fr_FR. Odoo picks it from the installed languages; Strata has no res.lang yet.
		FChar Lang = Char("lang").String("Language").Help("All the emails and documents sent to this contact will be translated in this language.");
		FBoolean Active = Boolean("active").Default(true);
		// The companies that share the contact; none: every company. It takes the place of Odoo's
		// one company_id (the owner: "never 2 or 3 select companies, lets make that happen"); an
		// imported Odoo database's single company becomes a list of one.
		FMany2many CompanyIds = Many2many("company_ids", "res.company").Relation("res_partner_company_rel", "partner_id", "company_id").String("Companies").Help("The companies that share this contact. None: every company.");
		// Odoo's base.res_partner_rule, for a list of companies.
		// speed: every read of contacts asks this through the link table (two sub-queries); a stored
		// "has no company" flag would make the common case a plain column. Not measured at a million yet.
		FRecordRule CompanyRule = Rule("res_partner_rule", FLocText("Base", "RulePartnerCompany", "Contacts of every company, and of the companies the user works in"),
		                               FDomain{{.Field = "company_ids", .OperatorCode = ST_EQ, .Value = FValue()}} || FDomain{{.Field = "company_ids", .OperatorCode = ST_PARENT_OF, .Value = UserCompanies}})
		                              .Global();
		TMany2one<FResPartner> ParentId = Many2one("parent_id", "res.partner").String("Related Company").Index();
		TOne2many<FResPartner> ChildIds = One2many("child_ids", "res.partner", "parent_id").String("Contact");
		FOne2many UserIds = One2many("user_ids", "res.users", "partner_id").String("Users");

		// Odoo's check_name: a contact has a name; an invoice, delivery or other address may go without.
		FConstraint CheckName = Check("check_name", FDomain{{.Field = "type", .OperatorCode = ST_NE, .Value = "contact"}} || FDomain{{.Field = "name", .OperatorCode = ST_NE, .Value = FValue()}}, "Contacts require a name");
	};

	namespace Base
	{
		// A contact's address, its lines one under the other as its country writes them, the country in the language of the work
		// ("lang" in the context) and left out where it is the one given by its id. Empty for a contact without an address.
		//   Base::AddressOf(Order.Related("partner_id"), CompanyCountry.Id())
		inline constexpr TMethod<std::string_view(int64_t)> AddressOf{"_address_lines"};
	} // namespace Base

} // namespace Strata
