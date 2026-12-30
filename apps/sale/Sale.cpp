// The sale app as a library Strata mounts: registers the models declared in its headers.
#include "Sale.h"
#include "SaleCredit.h"
#include "SaleDelivery.h"
#include "SaleDiscount.h"
#include "SalePrices.h"
#include "Strata/Sdk.h"

#include <cstdint>

using namespace Strata;

STRATA_APP()
{
	App.Register<FSaleSettings, FSaleSetting, FSaleDiscount, FPricelist, FPricelistItem, FSaleCustomerPricelist, FSaleCustomerCredit, FSaleOrderLine, FSalePartner, FSaleOrder, FSaleMove, FSaleReturn, FSaleWarehouse, FSaleRoute, FSalePicking>();
	App.Migrate("1.1", [](FEnv Env)
	{ Sale::CompleteOldOrders(Env); });

	App.Service<Sale::FCounter>("sale.counter");
	App.Subscribe("partner.changed", [](FEnv Env, const FValue*, uint32_t)
	{
		Env.Service<Sale::FCounter>("sale.counter").Changes++;
	});
}
