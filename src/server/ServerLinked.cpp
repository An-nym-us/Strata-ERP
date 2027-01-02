// What a form's smart buttons say: how many records of other models link to the one on screen, and how many a kept window
// shows for it, all of them in one request.
#include "server/ServerActions.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "models/ModelClass.h"
#include "server/ServerInput.h"
#include "server/ServerMenuLooks.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "views/LinkedButtons.h"
#include "views/ViewForUser.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace Strata::Server
{

	namespace
	{
		constexpr size_t MostLinks = 100; // more smart buttons than any form has, links and windows together
		// No link is counted further than this: a button says "1,000+", so that a customer with a million orders costs as
		// much as one with a thousand. Every link has an index, so none is counted by reading a table.
		constexpr int64_t MostCounted = 1000;
		// The same for a window a view says to count (counts="1").
		constexpr int64_t MostInWindow = 10000;

		// How many of these there are, and whether there are others past the `Most` that are counted.
		FJson CountUpTo(const FRecordset& All, FDomain& Domain, int64_t Most)
		{
			const int64_t Found = Base::SearchCount(All, Domain.Limit(NumberAs<uint32_t>(Most + 1)));
			return FJson{{"count", std::min(Found, Most)}, {"more", Found > Most}};
		}

		// A window's condition with the numbers in it that opening it from the record `Id` puts there: active_id, active_ids and uid.
		// What stands between quotes is a value and stays. Any other name stays too, and is then no plain value: nothing is counted.
		std::string WithNumbers(std::string_view Written, st_id Id, st_id Uid)
		{
			const auto IsOfWord = [](char Letter) noexcept
			{ return Ascii::IsLetterOrDigit(Letter) || Letter == '_' || Letter == '.'; };
			std::string Out;
			for (size_t At = 0; At < Written.size();)
			{
				const char Letter = Written.at(At);
				size_t End = At + 1;
				if (Letter == '\'' || Letter == '"')
				{
					while (End < Written.size() && Written.at(End) != Letter)
					{
						End += Written.at(End) == '\\' ? size_t{2} : size_t{1};
					}
					End = std::min(End + 1, Written.size());
				}
				else if (IsOfWord(Letter))
				{
					const std::string_view Rest = Written.substr(At);
					End = At + NumberAs<size_t>(std::ranges::distance(Rest.begin(), std::ranges::find_if_not(Rest, IsOfWord)));
				}
				const std::string_view Part = Written.substr(At, End - At);
				if (Part == "active_id")
				{
					Out += std::to_string(Id);
				}
				else if (Part == "active_ids")
				{
					Out += "[" + std::to_string(Id) + "]";
				}
				else if (Part == "uid")
				{
					Out += std::to_string(Uid);
				}
				else
				{
					Out += Part;
				}
				At = End;
			}
			return Out;
		}

		// How many records the window `Window` shows for the record `Id`, by the condition kept with it and not by the filters it
		// starts with; null where the window or its model is not there for the person, or its condition is more than plain values.
		// review: what a count may tell. ModelOfWindow asks what opening the window asks, the condition is read from what is kept, and
		// the count itself is a search of the person's own, so that no number speaks of records they could not list.
		FJson CountInWindow(FRequest& ClientRequest, st_id Window, st_id Id)
		{
			Core::FEnv& Env = RequirePointed(ClientRequest.Env());
			const Core::FModelClass* const Opened = Core::ModelOfWindow(&Env, Window);
			Core::FModelClass* const Model = Opened != nullptr ? Env.ModelRegistry->Get(Opened->Name) : nullptr;
			if (Model == nullptr)
			{
				return nullptr;
			}
			const FRecordset Action = Strata::FEnv(Env.Raw()).Sudo()["ir.actions.act_window"].Browse({Window}); // access: ModelOfWindow: it is there for them, and so is every field its condition names
			const FJson Conditions = WrittenJson(WithNumbers(TextOf(Action, "domain"), Id, Env.Who.Uid), FJson::array());
			if (!Conditions.is_array())
			{
				return nullptr;
			}
			FJson Count = CountUpTo(ClientRequest.All(Model), DomainFrom(ClientRequest, Model, Conditions, 0), MostInWindow);
			ClientRequest.NoteManyRead(Model); // as for a link
			return Count;
		}

		// The same, where a condition that cannot be asked gives no number either, and holds up none of the others.
		FJson TriedInWindow(FRequest& ClientRequest, st_id Window, st_id Id)
		{
			Core::FEnv& Env = RequirePointed(ClientRequest.Env());
			const uint32_t Mark = Env.Savepoint();
			FJson Count;
			try
			{
				Count = CountInWindow(ClientRequest, Window, Id);
			}
			catch (const FError&)
			{
				Count = nullptr;
			}
			catch (const FProblem&)
			{
				Count = nullptr;
			}
			catch (...)
			{
				Env.SavepointGiveUp(Mark); // untested: only a bug of the server's own comes here
				throw;                     // untested: as above
			}
			Env.SavepointEnd(Mark, false);
			return Count;
		}

		// Refuses what does not say which record, and of it at most a hundred links and windows.
		void RequireAskedCounts(const FJson& In)
		{
			RefuseUnknownKeys(In, {"id", "links", "windows"}, "linked_counts");
			const bool bWindows = In.contains("windows");
			const bool bShaped = In.contains("id") && In["id"].is_number_integer() && In.contains("links") && In["links"].is_array() && (!bWindows || In["windows"].is_array());
			if (!bShaped || In["links"].size() + (bWindows ? In["windows"].size() : 0) > MostLinks)
			{
				RefuseRequest(400, R"(linked_counts takes the "id" of a record and "links", and "windows" beside them, at most )" + std::to_string(MostLinks) + R"( in all, like {"id": 7, "links": ["sale.order.partner_id"], "windows": [12]})");
			}
		}

		FJson WindowCounts(FRequest& ClientRequest, const FJson& Windows, st_id Id)
		{
			FJson Counts = FJson::object();
			for (const FJson& Window : Windows)
			{
				const std::optional<int64_t> Number = WholeNumberIn(Window);
				if (!Number)
				{
					RefuseRequest(400, R"(each of "windows" is the number of a window action, like 12)");
				}
				FJson Count = TriedInWindow(ClientRequest, *Number, Id);
				if (!Count.is_null())
				{
					Counts.emplace(std::to_string(*Number), std::move(Count));
				}
			}
			return Counts;
		}
	} // namespace

	FJson DoLinkedCounts(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RequireAskedCounts(In);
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
			FDomain Behind = Core::RecordsBehind(Model, Link, Id);
			FJson Count = CountUpTo(ClientRequest.All(Link.Owner), Behind, MostCounted);
			Counts.emplace(Name.get<std::string>(), std::move(Count));
			ClientRequest.NoteManyRead(Link.Owner); // any of them that is saved may change the number, for a screen that follows
		}
		FJson Out{{"counts", std::move(Counts)}};
		if (In.contains("windows"))
		{
			FJson InWindows = WindowCounts(ClientRequest, In["windows"], Id);
			Out.emplace("windows", std::move(InWindows));
		}
		return Out;
	}

} // namespace Strata::Server
