// The sale app as a library Strata mounts: registers the models declared in Sale.h and SaleDelivery.h.
#include "Sale.h"
#include "SaleCredit.h"
#include "SaleDelivery.h"
#include "Strata/Sdk.h"

#include <cstdint>

using namespace Strata;

STRATA_APP()
{
	App.Register<FSaleSettings, FSaleOrderLine, FSalePartner, FSaleCustomerCredit, FSaleOrder, FSaleMove, FSaleReturn, FSaleWarehouse, FSalePicking>();
	App.Migrate("1.1", [](FEnv Env)
	{ Sale::CompleteOldOrders(Env); });

	App.Service<Sale::FCounter>("sale.counter");
	App.Subscribe("partner.changed", [](FEnv Env, const FValue*, uint32_t)
	{
		Env.Service<Sale::FCounter>("sale.counter").Changes++;
	});
}
