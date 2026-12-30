// The contacts app as a library Strata mounts: registers the models declared in Contacts.h.
#include "Contacts.h"
#include "Strata/Sdk.h"

using namespace Strata;

STRATA_APP()
{
	App.Register<FResPartnerTag, FContactsPartner, FContactsThread>();
}
