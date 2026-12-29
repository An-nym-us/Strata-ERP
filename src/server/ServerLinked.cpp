// What a form's smart buttons say: how many records of other models link to the one on screen, all of them in one request.
#include "server/ServerActions.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "server/ServerInput.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "views/LinkedButtons.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

namespace Strata::Server
{

	namespace
	{
		constexpr size_t MostLinks = 100; // more smart buttons than any form has
		// No link is counted further than this: a button says "1,000+", so that a customer with a million orders costs as
		// much as one with a thousand. Every link has an index, so none is counted by reading a table.
		constexpr int64_t MostCounted = 1000;
	} // namespace

	FJson DoLinkedCounts(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"id", "links"}, "linked_counts");
		const bool bShaped = In.contains("id") && In["id"].is_number_integer() && In.contains("links") && In["links"].is_array() && In["links"].size() <= MostLinks;
		if (!bShaped)
		{
			RefuseRequest(400, R"(linked_counts takes the "id" of a record and "links", at most )" + std::to_string(MostLinks) + R"( of them, like {"id": 7, "links": ["sale.order.partner_id"]})");
		}
		const st_id Id = In["id"].get<st_id>();
		if (Base::Search(ClientRequest.All(Model), FDomain{{.Field = "id", .OperatorCode = ST_EQ, .Value = Id}}.WithArchived()).IsEmpty())
		{ // who may not read a record is not told what belongs to it
			throw FAccessError(Core::OutOfReach(Model, ST_PERM_READ, {Id}));
		}
		FJson Counts = FJson::object();
		for (const FJson& Name : In["links"])
		{
			if (!Name.is_string())
			{
				RefuseRequest(400, R"(each of "links" is a text, like "sale.order.partner_id")");
			}
			const Core::FLinkFrom Link = Core::LinkNamed(*ClientRequest.Env()->ModelRegistry, Model, Name.get_ref<const std::string&>());
			if (Link.Owner == nullptr || !Core::IsLinkShown(ClientRequest.Env(), Link))
			{
				continue; // the same silence for one that is not there and one that is not this person's to know of
			}
			// speed: with record rules that let few of very many linked records through, all of them are gone through.
			const int64_t Found = Base::SearchCount(ClientRequest.All(Link.Owner), Core::RecordsBehind(Model, Link, Id).Limit(NumberAs<uint32_t>(MostCounted + 1)));
			FJson Count{{"count", std::min(Found, MostCounted)}, {"more", Found > MostCounted}};
			Counts.emplace(Name.get<std::string>(), std::move(Count));
			ClientRequest.NoteManyRead(Link.Owner); // any of them that is saved may change the number, for a screen that follows
		}
		return FJson{{"counts", std::move(Counts)}};
	}

} // namespace Strata::Server
