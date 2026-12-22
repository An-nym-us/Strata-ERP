// The actions every model has for the remote interface (ServerActions.h): search, read, create, write, unlink and the rest.
#include "server/ServerActions.h"
#include "access/Access.h"
#include "models/Registry.h"
#include "server/ServerInput.h"
#include "server/ServerOutput.h"

#include <algorithm>
#include <map>

namespace Strata::Server
{

	namespace
	{

		// {"id": 7, "values": {...}}: a record and what changes on it. With "was", what the screen showed of those fields.
		bool IsChange(const FJson& One)
		{
			return One.contains("id") && One["id"].is_number_integer() && One.contains("values"); // untested (without "One.contains("id")"): a name that is not there would be read
		}

		// The same as a write of that one record: {"ids": [7], "values": {...}}.
		FJson WriteOfOne(const FJson& Change)
		{
			FJson Single = Change;
			Single["ids"] = FJson::array({Change["id"]});
			Single.erase("id");
			return Single;
		}

		// Whether a field holds what a screen showed of it, by the kind of field. A link is the record it points at, whatever
		// that one is called by now: for a reference, of which model too. Anything else is its whole value.
		bool IsAsShown(const Core::FField& Field, const FJson& Now, const FJson& OnScreen)
		{
			const bool bReference = Field.Type == ST_F_REFERENCE;
			if (Field.Type != ST_F_MANY2ONE && !bReference)
			{
				return Now == OnScreen;
			}
			const auto Linked = [bReference](const FJson& Value) -> FJson
			{
				if (!Value.contains("id")) // none, or the bare number of a client of its own
				{
					return Value;
				}
				return bReference ? FJson::array({Value.value("model", FJson()), Value["id"]}) : Value["id"];
			};
			return Linked(Now) == Linked(OnScreen);
		}

		// A save from a screen says what the screen showed of the fields it changes ("was"): the screen may be hours old, or
		// have missed what others saved. What is read here is the version the change is checked against when it is written: a
		// save by somebody else in between is a clash, and the request is done again, which then finds what they saved.
		// Where one of those fields holds something else by now, the save is refused, and the answer says what each such field
		// holds and who saved last, for the person to choose. What others changed in fields this save leaves alone is no
		// clash: both changes stay.
		void RefuseChangedMeanwhile(FRequest& ClientRequest, FModelClass* Model, const FRecordset& Records, const FJson& Was)
		{
			if (!Was.is_object() || Records.Num() != 1)
			{
				RefuseRequest(400, "\"was\" goes with one record: what the screen showed of the fields that change, like {\"name\": \"Ada\"}");
			}
			FJson Names = FJson::array();
			for (const auto& [Name, OnScreen] : Was.items())
			{
				Names.push_back(Name);
			}
			const Core::FField* const Writer = Model->FieldNamed(FindPermanentName("write_uid"));
			if (Writer && IsVisibleToUser(Model, *Writer) && !Was.contains("write_uid")) // untested: every model has write_uid, none of the tests' hides it, and one asked twice is answered once
			{
				Names.push_back("write_uid");
			}
			const FJson Now = RecordsJson(ClientRequest, Records.Raw(), SlotsFrom(Model, &Names)).at(0);
			FJson Theirs = FJson::object();
			for (const auto& [Name, OnScreen] : Was.items())
			{
				if (!IsAsShown(*Model->FieldNamed(FindPermanentName(Name)), Now.at(Name), OnScreen)) // there: it was read just now
				{
					Theirs[Name] = Now.at(Name);
				}
			}
			if (!Theirs.empty())
			{
				const FJson Details{{"theirs", std::move(Theirs)}, {"by", Now.contains("write_uid") ? Now["write_uid"] : FJson()}};
				throw FProblem{409, NSLOCTEXT("Server", "ChangedMeanwhile", "Somebody else saved this record since it was shown here.").ToString(), "ChangedMeanwhile", Details};
			}
		}

		// The number one before (-1) or after (1) this one in an order.
		int64_t NeighbourNumber(int64_t Number, int64_t Step)
		{
			if (Number == (Step < 0 ? INT64_MIN : INT64_MAX))
			{
				throw FError("there is no number left to put a record there: give the records near it smaller numbers");
			}
			return Number + Step;
		}

		// Values a method gave for a record of `Model` (defaults, what an onchange sets), without the
		// fields that are not there for the person asking.
		FJson ValsJson(FRequest& ClientRequest, const FModelClass* Model, const FVals& Vals)
		{
			FJson Out = FJson::object();
			if (Vals.Raw()) // untested (always so): only an app's own default_get or onchange that answers nothing at all, not even what it was given
			{
				for (const auto& [Key, Value] : reinterpret_cast<const FValsObj*>(Vals.Raw())->Items)
				{
					const int FieldPosition = Model->Find(Key);
					if (FieldPosition < 0 || !IsVisibleToUser(Model, Model->Fields[static_cast<size_t>(FieldPosition)])) // untested (without "FieldPosition < 0"): the values of a record are its fields'
					{
						continue;
					}
					const FField& Field = Model->Fields[static_cast<size_t>(FieldPosition)];
					Out[NameToText(Key)] = Field.Type == ST_F_REFERENCE ? ReferredJson(ClientRequest, Value) : Value.type == ST_IDS ? IdArray(Value.u.ids, Value.len)
					                                                                                                                : ValueToJson(Value);
				}
			}
			return Out;
		}

		FVals ValsOrNone(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
		{
			return In.contains("values") ? ValsFrom(ClientRequest, Model, In["values"], "\"values\"") : FVals(GApi->vals_new(ClientRequest.Env()->Raw()));
		}

		// The values of a form that is still being filled in: a read-only field among them is no harm, as nothing is saved.
		FVals FormVals(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
		{
			const FRequest::FFillingIn Filling(ClientRequest);
			return ValsOrNone(ClientRequest, Model, In);
		}

	} // namespace

	FJson DoSearch(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"domain", "limit", "offset", "order", "fields", "active_test", "from", "until", "last"}, "search");
		const uint32_t Limit = static_cast<uint32_t>(NumberUnder(In, "limit", 1000000000, "\"limit\" is a whole number; 0 means no limit").value_or(DefaultLimit));
		// One record more than asked for is fetched, to tell whether there are more.
		FDomain& Domain = DomainUnder(ClientRequest, Model, In, Limit ? Limit + 1 : 0);
		if (const std::optional<int64_t> Offset = NumberUnder(In, "offset", 4000000000, "\"offset\" is a whole number: how many records to skip"))
		{
			Domain.Offset(static_cast<uint32_t>(*Offset));
		}
		OrderFrom(Domain, In);
		// A page from a record on, or up to it, wherever it stands in the order, without the rows before it being counted (243).
		for (const char* Key : {"from", "until"})
		{
			if (const std::optional<int64_t> At = NumberUnder(In, Key, INT64_MAX, "\"from\" and \"until\" are the id of a record the search finds"))
			{
				if (In.contains("offset") || (In.contains("from") && In.contains("until")))
				{
					RefuseRequest(400, "a page starts at a record or after skipping some, and either from it or up to it");
				}
				ClientRequest.Env()->SearchStart = {Model, *At, Key[0] == 'u'};
			}
		}
		// The last page, however long the list: read from its end, without the rows before it being counted.
		const bool bLast = In.contains("last");
		if (bLast)
		{
			if (In["last"] != true || In.contains("offset") || In.contains("from") || In.contains("until"))
			{
				RefuseRequest(400, "\"last\" is true, alone: the page that ends where the records do");
			}
			ClientRequest.Env()->SearchStart = {Model, 0, true};
		}
		st_rs Found = Base::Search(ClientRequest.All(Model), Domain).Raw();
		const bool bMore = Limit && Found.n > Limit;
		if (bMore)
		{
			Found.rows += In.contains("until") || bLast ? Found.n - Limit : 0; // up to a record or the end: the one more lies farthest from it
			Found.n = Limit;
		}
		FJson Out = FJson::object();
		FJson Ids = FJson::array();
		for (uint32_t Index = 0; Index < Found.n; ++Index)
		{
			Ids.push_back(Found.cache->ids[Found.rows[Index]]);
		}
		Out["ids"] = std::move(Ids);
		Out["more"] = bMore; // the next page: the same search with "offset" raised, or with ["id", ">", <last id>] when in id order
		if (In.contains("fields"))
		{
			Out["records"] = RecordsJson(ClientRequest, Found, SlotsFrom(Model, &In["fields"]));
		}
		return Out;
	}

	FJson DoCount(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"domain", "active_test", "limit"}, "count");
		FDomain& Domain = DomainUnder(ClientRequest, Model, In, 0);
		if (In.contains("limit"))
		{ // no further than this: a list says "10,000+" without counting millions
			if (!In["limit"].is_number_unsigned() || In["limit"].get<uint64_t>() == 0 || In["limit"].get<uint64_t>() > UINT32_MAX)
			{
				RefuseRequest(400, "\"limit\" is the number to stop counting at, 1 or more");
			}
			Domain.Limit(In["limit"].get<uint32_t>());
		}
		FJson Out = FJson::object();
		Out["count"] = Base::SearchCount(ClientRequest.All(Model), Domain);
		return Out;
	}

	FJson DoRead(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"ids", "fields"}, "read");
		const FRecordset Records = RecordsFrom(ClientRequest, Model, In, true);
		FJson Out = FJson::object();
		Out["records"] = RecordsJson(ClientRequest, Records.Raw(), SlotsFrom(Model, In.contains("fields") ? &In["fields"] : nullptr));
		return Out;
	}

	FJson DoCreate(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"values"}, "create");
		if (!In.contains("values"))
		{
			RefuseRequest(400, "\"values\" is missing: the field values of the new record");
		}
		if (In["values"].is_array())
		{ // a list of records: they are made together
			std::vector<st_vals*> Raw;
			for (const FJson& One : In["values"])
			{
				Raw.push_back(ValsFrom(ClientRequest, Model, One, "each of \"values\"").Raw());
			}
			const st_rs Several = GApi->create_many(ClientRequest.Env()->Raw(), ClientRequest.All(Model).Raw(), Raw.data(), static_cast<uint32_t>(Raw.size()));
			if (ClientRequest.Env()->Abi.error)
			{
				ClientRequest.ThrowPendingError();
			}
			FJson Ids = FJson::array();
			for (uint32_t Index = 0; Index < Several.n; ++Index)
			{
				Ids.push_back(Several.cache->ids[Several.rows[Index]]);
			}
			FJson Out = FJson::object();
			Out["ids"] = std::move(Ids);
			return Out;
		}
		FJson Out = FJson::object();
		Out["id"] = Base::Create(ClientRequest.All(Model), ValsFrom(ClientRequest, Model, In["values"], "\"values\"")).Id();
		return Out;
	}

	FJson DoWrite(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		if (In.contains("each"))
		{
			RefuseUnknownKeys(In, {"each"}, "write");
			if (!In["each"].is_array())
			{
				RefuseRequest(400, "\"each\" is a list of records and what changes on them, like [{\"id\": 7, \"values\": {\"name\": \"Ada\"}}]");
			}
			bool bAll = true;
			for (const FJson& One : In["each"])
			{
				if (One.size() != (One.contains("was") ? 3U : 2U) || !IsChange(One))
				{
					RefuseRequest(400, "each of \"each\" is a record and what changes on it, like {\"id\": 7, \"values\": {\"name\": \"Ada\"}}");
				}
				bAll = DoWrite(ClientRequest, Model, WriteOfOne(One))["ok"].get<bool>() && bAll; // untested: only an app whose write answers false
			}
			return FJson{{"ok", bAll}};
		}
		RefuseUnknownKeys(In, {"ids", "values", "was"}, "write");
		if (!In.contains("values"))
		{
			RefuseRequest(400, "\"values\" is missing: the field values to change");
		}
		const FRecordset Records = RecordsFrom(ClientRequest, Model, In, true);
		if (In.contains("was"))
		{
			RefuseChangedMeanwhile(ClientRequest, Model, Records, In["was"]);
		}
		FJson Out = FJson::object();
		Out["ok"] = static_cast<bool>(Base::Write(Records, ValsFrom(ClientRequest, Model, In["values"], "\"values\"")));
		return Out;
	}

	FJson DoResequence(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"ids", "field", "moved"}, "resequence");
		st_id Dragged = 0;
		if (In.contains("moved"))
		{
			const FJson& Moved = In["moved"];
			if (!IsChange(Moved))
			{
				RefuseRequest(400, "\"moved\" is the record dragged and what changes on it, like {\"id\": 7, \"values\": {\"stage_id\": 3}}");
			}
			Dragged = Moved["id"].get<st_id>();
			if (!Moved["values"].empty()) // untested (always so): no values change nothing
			{
				DoWrite(ClientRequest, Model, WriteOfOne(Moved));
			}
		}
		const std::string Name = In.contains("field") && In["field"].is_string() ? In["field"].get<std::string>() : "sequence";
		const FRecordset Records = RecordsFrom(ClientRequest, Model, In, false);
		const Core::FField* const Field = Model->FieldNamed(FindPermanentName(Name));
		if (!Field || Field->Type != ST_F_INT || !IsVisibleToUser(Model, *Field))
		{
			RefuseRequest(400, "model '" + Model->NameText + "' keeps no order in a whole number field '" + NameForMessage(Name) + "'");
		}
		const std::vector<st_id> Ids = Records.Ids();
		const FContextScope Archived = Records.Env().WithContext({{"active_test", false}});
		std::map<st_id, size_t> Place; // where each stands now
		for (const st_id Id : Base::Search(Records, FDomain{{"id", ST_IN, FValue::Ids(Records)}}).Ids())
		{
			Place.emplace(Id, Place.size());
		}
		int64_t Below = 0, BelowWas = 0; // the number the next one down has now, and had
		for (uint32_t Index = Records.Num(); Index-- > 0;)
		{
			const int64_t Was = Records[Index].Get(Name).AsInt();
			int64_t Number = Was;
			if (Index + 1 == Records.Num())
			{
				if (Index > 0 && Ids[Index] == Dragged)
				{ // dragged to the very end: after the one that was last
					Number = std::max(Was, NeighbourNumber(Records[Index - 1].Get(Name).AsInt(), 1));
				}
			}
			else
			{
				const bool bInOrder = Place[Ids[Index]] < Place[Ids[Index + 1]];
				if (Was > Below || (Was == Below && !bInOrder))
				{
					Number = Was == BelowWas && bInOrder ? Below : NeighbourNumber(Below, -1);
				}
			}
			if (Number != Was)
			{
				Base::Write(Records[Index], Records.Env().Vals({{Name, FValue(Number)}}));
			}
			Below = Number;
			BelowWas = Was;
		}
		return FJson{{"ok", true}};
	}

	FJson DoUnlink(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"ids"}, "unlink");
		const FRecordset Records = RecordsFrom(ClientRequest, Model, In, true);
		FJson Out = FJson::object();
		Out["ok"] = static_cast<bool>(Base::Unlink(Records));
		if (const st_id Job = ClientRequest.Env()->DeletionJob)
		{ // too many to delete in one go: they are gone, and this job removes them in the background
			Out["job"] = Job;
		}
		return Out;
	}

	FJson DoCopy(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"ids", "values"}, "copy");
		const FRecordset Records = RecordsFrom(ClientRequest, Model, In, true);
		FJson Out = FJson::object();
		Out["ids"] = IdsJson(Base::Copy(Records, ValsOrNone(ClientRequest, Model, In)));
		return Out;
	}

	FJson DoDefaultGet(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {}, "default_get");
		FJson Out = FJson::object();
		Out["values"] = ValsJson(ClientRequest, Model, Base::DefaultGet(ClientRequest.All(Model)));
		return Out;
	}

	FJson DoNameSearch(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"name", "domain", "limit"}, "name_search");
		std::string Name;
		if (In.contains("name"))
		{
			if (!In["name"].is_string())
			{
				RefuseRequest(400, "\"name\" is the text to look for");
			}
			Name = In["name"].get<std::string>();
		}
		const int64_t Limit = NumberUnder(In, "limit", 1000000000, "\"limit\" is a whole number; 0 means no limit").value_or(100);
		const FDomain& Conditions = DomainUnder(ClientRequest, Model, In, 0);
		const FRecordset Found = Base::NameSearch(ClientRequest.All(Model), Name, Conditions, Limit);
		FJson Out = FJson::object();
		FJson Pairs = FJson::array();
		for (uint32_t Index = 0; Index < Found.Num(); ++Index)
		{
			Pairs.push_back(FJson::array({Found.Id(Index), std::string(Base::DisplayName(Found[Index]))}));
		}
		Out["result"] = std::move(Pairs);
		return Out;
	}

	FJson DoOnchange(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"id", "values", "field"}, "onchange");
		FRecordset Record = ClientRequest.All(Model);
		if (In.contains("id") && !In["id"].is_null())
		{
			if (!In["id"].is_number_integer())
			{
				RefuseRequest(400, "\"id\" is the id of the record being edited; leave it out for a new record");
			}
			const st_id Id = In["id"].get<int64_t>();
			Record = FRecordset(ClientRequest.Env()->Raw(), Browse(ClientRequest.Env(), ClientRequest.Env()->Cache(Model), &Id, 1));
		}
		std::string Field;
		if (In.contains("field"))
		{
			if (!In["field"].is_string())
			{
				RefuseRequest(400, "\"field\" is the name of the field that was changed");
			}
			Field = In["field"].get<std::string>();
			FieldOf(Model, Field); // a name the model does not have, or not for this user, is refused here
		}
		const FVals Held = FormVals(ClientRequest, Model, In);
		const FVals Answered = Base::Onchange(Record, Held, Field);
		const std::optional<FOnchangeWarning> Warning = ClientRequest.Env()->TakeOnchangeWarning();
		FJson Out = FJson::object();
		Out["value"] = ValsJson(ClientRequest, Model, Answered);
		if (Warning)
		{
			Out["warning"] = FJson{{"title", Warning->Title}, {"message", Warning->Message}, {"type", Warning->bDialog ? "dialog" : "notification"}};
		}
		return Out;
	}

	FJson DoCheckSave(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"id", "values"}, "check_save");
		FJson Out = FJson{{"warning", ""}};
		Core::FEnv* Env = ClientRequest.Env();
		const uint8_t Before = Model->bAccessTable ? RightsOverAccess(Env) : uint8_t(0);
		if (!Before)
		{
			return Out; // nothing it could take
		}
		const FJson Values = In.contains("values") ? In["values"] : FJson::object();
		const uint32_t Mark = Env->Savepoint();
		try
		{
			if (In.contains("id") && !In["id"].is_null())
			{
				DoWrite(ClientRequest, Model, FJson{{"ids", FJson::array({In["id"]})}, {"values", Values}});
			}
			else
			{
				DoCreate(ClientRequest, Model, FJson{{"values", Values}});
			}
			if ((RightsOverAccess(Env) & Before) != Before)
			{
				Out["warning"] = FRequest::LosingOwnAccess();
			}
		}
		catch (const FError&)
		{ // a form that cannot be saved yet says why when it is saved
		}
		catch (const FProblem&)
		{ // untested: as above, for values the server could not take at all
		}
		catch (...)
		{
			Env->SavepointEnd(Mark, false); // untested: only a bug of the server's own comes here
			throw;                          // untested: as above
		}
		Env->SavepointEnd(Mark, false);
		Env->Access.Forget(); // what was worked out from the change taken back
		Env->Access.AskAgain();
		return Out;
	}

	FJson DoExists(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"ids"}, "exists");
		FJson Out = FJson::object();
		Out["ids"] = IdsJson(RecordsFrom(ClientRequest, Model, In, true).Exists());
		return Out;
	}

} // namespace Strata::Server
