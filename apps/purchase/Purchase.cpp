// The purchase app as a library Strata mounts: registers the models its headers declare.
#include "Purchase.h"
#include "PurchaseNeeds.h"
#include "PurchasePrices.h"
#include "PurchaseReminders.h"
#include "Strata/Sdk.h"
#include "purchase/PurchaseStock.h"

using namespace Strata;

STRATA_APP()
{
	App.Register<FPurchaseSettings, FPurchaseSetting, FPurchaseVendorReminder, FPurchaseOrderLine, FPurchaseOrder, FPurchasePartner, FProductSupplierInfo, FPurchaseProduct, FPurchaseMove, FPurchaseMoveLine, FPurchasePicking, FPurchaseReturn, FPurchaseRule, FPurchaseWarehouse, FNeedMove, FBoughtByRule, FBoughtByHand, FBoughtProduct>();
}
