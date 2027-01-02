// A request that says which version of its records it is about (AsRead.h).
#include "server/AsRead.h"
#include "Strata/Sdk.h"
#include "basics/OutsideJson.h"
#include "basics/Values.h"
#include "live/ChangeLog.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "records/Environment.h"
#include "server/ServerInput.h"
#include "server/ServerOutput.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Server
{
	std::vector<int64_t> StampsOf(const FRequest& ClientRequest, const FModelClass& Model, const std::vector<st_id>& Ids)
	{
		std::vector<int64_t> Out;
		// access: a stamp says nothing of a record but that it changed, and is given beside values the person may read
		for (const std::vector<Core::FVal>& Row : RequirePointed(ClientRequest.Env()).Store().Read(Model.Table, Ids, {std::string(RowStampColumn)}))
		{
			Out.push_back(Row.empty() ? 0 : Row.front().IntValue);
		}
		return Out;
	}

	namespace
	{
		// What is told of records that are not as they were read, those of them the person may still read: each one's stamp now, and
		// who wrote it last and when.
		FJson AsTheyAreNow(FRequest& ClientRequest, FModelClass& Model, const std::vector<st_id>& Ids)
		{
			FJson Out = FJson::array();
			try
			{
				const FDomain Those = FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Ids)}}.WithArchived();
				const Core::FFoundIds Found = Core::SearchIds(ClientRequest.Env(), &Model, Those.Raw());
				FJson Names = FJson::array();
				for (const char* Name : {"write_uid", "write_date"})
				{
					const FField* const Field = Model.FieldNamed(FindPermanentName(Name));
					if ((Field != nullptr) && IsVisibleToUser(&Model, *Field))
					{
						Names.push_back(Name);
					}
				}
				const std::vector<int64_t> Stamps = StampsOf(ClientRequest, Model, Found.Ids); // before the rest: never newer than what is told with it
				WriteRecords(ClientRequest, Core::RecordsFound(ClientRequest.Env(), &Model, Found), SlotsFrom(&Model, &Names), [&](FJson One)
				{
					One["stamp"] = Stamps.at(Out.size());
					Out.push_back(std::move(One));
					return true;
				});
			}
			catch (const FAccessError&)
			{ // a person who may read none of them is told of none
				Out.clear();
			}
			return Out;
		}

		bool MayReadAll(const FRequest& ClientRequest, FModelClass* Model, const std::vector<st_id>& Ids)
		{
			try
			{
				const FDomain Those = FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Ids)}}.WithArchived();
				return Core::SearchIds(ClientRequest.Env(), Model, Those.Raw()).Ids.size() == Ids.size();
			}
			catch (const FAccessError&)
			{
				return false;
			}
		}
	} // namespace

	void RequireAsRead(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		const std::vector<st_id> Ids = IdsFrom(In, true);
		std::vector<int64_t> Stamps;
		for (const FJson& Given : In["stamps"])
		{
			Stamps.push_back(Core::WholeNumberIn(Given).value_or(0));
		}
		if (!In["stamps"].is_array() || Ids.size() != In["ids"].size() || Stamps.size() != Ids.size() || std::ranges::any_of(Stamps, [](int64_t Stamp) noexcept
		{ return Stamp <= 0; }))
		{
			RefuseRequest(400, "\"stamps\" are those a read gave, one for each of \"ids\"");
		}
		Core::FEnv& Env = RequirePointed(ClientRequest.Env());
		// access: rows are kept as they are; whoever may not read one is told the same as of one that is gone
		const std::vector<st_id> Others = Env.Store().LockUnchanged(RequirePointed(Model).Table, Ids, Stamps);
		if (!Others.empty() || !MayReadAll(ClientRequest, Model, Ids))
		{
			Live::Changes().NoteSaver(Env.Who.Uid); // it may be their own save, whose answer was lost: what they read next is to have it
			throw FProblem(409, NSLOCTEXT("Server", "OutOfDate", "This record was changed since it was read. Nothing was done.").ToString(), "OutOfDate", {{"records", AsTheyAreNow(ClientRequest, RequirePointed(Model), Others)}});
		}
		const auto Values = In.find("values");
		Env.AskedOn.push_back({.Model = Model, .Ids = Ids, .Stamps = std::move(Stamps), .bSettles = Values != In.end() && Values->empty()});
	}
} // namespace Strata::Server
