// The purchase agreements as a library Strata mounts: registers the models PurchaseAgreement.h declares.
#include "PurchaseAgreement.h"
#include "Strata/Sdk.h"

using namespace Strata;

STRATA_APP()
{
	App.Register<FAgreementLine, FAgreement, FAgreementPrice, FAgreementOrder>();
}
