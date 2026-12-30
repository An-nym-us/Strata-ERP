// The loyalty app, whole in one file: a card model of its own, and a greeting that builds on
// what contacts and sale already made of it. Shows an app adding to two others.
#include "Strata/Model.h"
#include "base/models/res_partner.h"

#include <contacts/Contacts.h>

#include <string>
#include <utility>

using namespace Strata;

// class ResPartner(models.Model):
//     _inherit = 'res.partner'
struct FLoyaltyPartner : TExtend<FLoyaltyPartner, FContactsPartner>
{
	STRATA_MODEL_CLASS(FLoyaltyPartner)
	STRATA_METHOD("greeting", Greeting)
	std::string Greeting_Implementation(FSuper Super)
	{
		return Super() + " *member*";
	}
};

// class LoyaltyCard(models.Model):
//     _name = 'loyalty.card'
//     _inherits = {'res.partner': 'partner_id'}
//
// A card stores its contact details on a linked contact record.
struct FLoyaltyCard : TModel<FLoyaltyCard>
{
	STRATA_MODEL_CLASS(FLoyaltyCard)
	static constexpr auto _name = "loyalty.card";
	static constexpr auto _description = "Loyalty card";
	static constexpr std::pair _inherits{"res.partner", "partner_id"};

	TMany2one<FResPartner> PartnerId = Many2one("partner_id", "res.partner");
	FInteger Points = Integer("points").Default(0);
	// "name" is kept on the linked contact; the label follows it there as well.
	FChar Label = Char("label").Compute("loyalty_compute_label").Depends({"name", "points"}).Store();

	// The ir.rule rows of loyalty.card: who handed a card out sees it, a loyalty administrator sees all.
	FRecordRule OwnRule = Rule("loyalty_card_own_rule", NSLOCTEXT("Loyalty", "RuleOwn", "Cards the user handed out"), FDomain{{.Field = "create_uid", .OperatorCode = ST_EQ, .Value = Strata::UserId}})
	                          .OnFor({"loyalty.group_loyalty_user"});
	FRecordRule AllRule = Rule("loyalty_card_all_rule", NSLOCTEXT("Loyalty", "RuleAll", "Every card"), FDomain()).OnFor({"loyalty.group_loyalty_manager"});

	STRATA_METHOD("loyalty_compute_label", ComputeLabel)
	void ComputeLabel_Implementation()
	{
		for (const FLoyaltyCard& Card : *this)
		{
			Card.Label = Card.PartnerId->Name + " (" + std::to_string(Card.Points) + ")";
		}
	}
};

STRATA_APP()
{
	App.Register<FLoyaltyPartner, FLoyaltyCard>();
}
