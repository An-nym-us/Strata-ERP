// The public demo (`public_demo` in strata.conf, 473): a server whose administrator's login is given to strangers. While it
// runs, nothing that leads out of its one database is there for anybody, the administrator included. What may be asked is
// named; the rest, and what is added later, is refused. Here: which records. Which requests: src/server/PublicDemo.h.
#pragma once

#include <atomic>

namespace Strata::Core
{
	struct FField;
	struct FModelClass;

	// Set once by `strata serve`, before anybody is answered.
	extern std::atomic<bool> GPublicDemo;

	// Whether requests only read the model's records while this is a public demo: what base declares (users, roles, rights,
	// settings, scheduled actions, screens, printers ...) but for the few models named in the .cpp, and what keeps a password or key.
	bool IsClosedInPublicDemo(const FModelClass& Model);

	// What nobody reads while this is a public demo, the administrator included: words the server wrote for whoever runs it,
	// which name folders, addresses and accounts of its computer. A whole model, or one field of a model that is read.
	bool IsKeptFromVisitors(const FModelClass& Model);
	bool IsKeptFromVisitors(const FModelClass& Model, const FField& Field);

} // namespace Strata::Core
