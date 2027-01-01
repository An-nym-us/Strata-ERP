// The actions every model has for the remote interface (ServerActions.h): search, read, create, write, unlink and the rest.
#include "server/ServerActions.h"
#include "Strata/Base.h"
#include "Strata/Server.h"
#include "access/Access.h"
#include "basics/AppHandles.h"
#include "basics/OutsideJson.h"
#include "basics/Secrets.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "records/CommonMethods.h"
#include "records/Environment.h"
#include "server/LongAnswer.h"
#include "server/ServerInput.h"
#include "server/ServerOutput.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace Strata::Server
{

	namespace
	{

		// {"id": 7, "values": {...}}: a record and what changes on it. With "was", what the screen showed of those fields.
		bool IsChange(const FJson& One)
		{
			return One.contains("id") && Core::WholeNumberIn(One["id"]) && One.contains("values");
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
		// that one is called by now: for a reference, of which model too. A list is the records in it, in whatever order they
		// come by now. Anything else is its whole value.
		bool IsAsShown(const Core::FField& Field, const FJson& Now, const FJson& OnScreen)
		{
			if (Core::IsMany(Field.Type) && OnScreen.is_array())
			{
				const std::multiset<FJson> LinkedNow(Now.begin(), Now.end());
				const std::multiset<FJson> LinkedOnScreen(OnScreen.begin(), OnScreen.end());
				return LinkedNow == LinkedOnScreen;
			}
			const bool bReference = Field.Type == ST_F_REFERENCE;
			if (Field.Type != ST_F_MANY2ONE && !bReference)
			{
				return Now == OnScreen;
			}
			const auto Linked = [bReference](const FJson& Value) -> FJson
			{
				if (Core::FReferred To; Value.is_string() && Core::FReferred::Parse(Value.get_ref<const std::string&>(), To)) // as a save gives it
				{
					return FJson::array({To.Model, To.Id});
				}
				if (!Value.contains("id")) // none, or the bare number of a client of its own
				{
					return Value;
				}
				return bReference ? FJson::array({Value.value("model", FJson()), Value["id"]}) : Value["id"];
			};
			return Linked(Now) == Linked(OnScreen);
		}

		// A value as it is kept once it is given: a number with no more decimals than its field has.
		// review: what is kept otherwise than given (an amount rounded to its currency, a text an app's own write changes) is told as a clash when the save is asked again
		FJson AsKept(const FField& Field, const FJson& Given)
		{
			return Given.is_number_float() ? FJson(RoundDigits(Given.get<double>(), Field.Digits)) : Given;
		}

		// A save from a screen says what the screen showed of the fields it changes ("was"): the screen may be hours old, or
		// have missed what others saved. What is read here is the version the change is checked against when it is written: a
		// save by somebody else in between is a clash, and the request is done again, which then finds what they saved.
		// Where one of those fields holds something else by now, the save is refused, and the answer says what each such field
		// holds and who saved last, for the person to choose. What others changed in fields this save leaves alone is no
		// clash: both changes stay. `Given`: the values of a save that is asked again, else nothing. A field that holds just
		// what it is given is no clash then: the save was kept the first time.
		void RefuseChangedMeanwhile(FRequest& ClientRequest, const FModelClass& Model, const FRecordset& Records, const FJson& Was, const FJson& Given)
		{
			if (!Was.is_object() || Records.Num() != 1)
			{
				RefuseRequest(400, R"("was" goes with one record: what the screen showed of the fields that change, like {"name": "Ada"})");
			}
			FJson Names = FJson::array();
			for (const auto& [Name, OnScreen] : Was.items())
			{
				Names.push_back(Name);
			}
			const Core::FField* const Writer = Model.FieldNamed(FindPermanentName("write_uid"));
			if ((Writer != nullptr) && IsVisibleToUser(&Model, *Writer) && !Was.contains("write_uid")) // untested: every model has write_uid, none of the tests' hides it, and one asked twice is answered once
			{
				Names.push_back("write_uid");
			}
			FJson Now;
			WriteRecords(ClientRequest, Records.Raw(), SlotsFrom(&Model, &Names), [&](FJson One) noexcept
			{
				Now = std::move(One);
				return true;
			});
			FJson Theirs = FJson::object();
			for (const auto& [Name, OnScreen] : Was.items())
			{
				// review: how each kind is compared: rounded numbers, times, another language, fields worked out anew. Too loose loses another's save
				const FField& Field = RequirePointed(Model.FieldNamed(FindPermanentName(Name))); // there: it was read just now
				if (!IsAsShown(Field, Now.at(Name), OnScreen) && !(Given.contains(Name) && IsAsShown(Field, Now.at(Name), AsKept(Field, Given.at(Name)))))
				{
					Theirs[std::string_view(Name)] = Now.at(Name);
				}
			}
			if (!Theirs.empty())
			{
				const FJson Details{{"theirs", std::move(Theirs)}, {"by", Now.contains("write_uid") ? Now["write_uid"] : FJson()}};
				throw FProblem(409, NSLOCTEXT("Server", "ChangedMeanwhile", "Somebody else saved this record since it was shown here.").ToString(), "ChangedMeanwhile", Details);
			}
		}

		// Refuses a field the records of `Model` cannot be put in order by.
		void RequireOrderField(const FModelClass* Model, const std::string& Name)
		{
			const Core::FField* const Field = RequirePointed(Model).FieldNamed(FindPermanentName(Name));
			if ((Field == nullptr) || Field->Type != ST_F_INT || !IsVisibleToUser(Model, *Field))
			{
				RefuseRequest(400, "model '" + RequirePointed(Model).NameText + "' keeps no order in a whole number field '" + NameForMessage(Name) + "'");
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

		// One value of those.
		FJson GivenJson(FRequest& ClientRequest, const FField& Field, const st_value& Value)
		{
			if (Field.Type == ST_F_REFERENCE)
			{
				return ReferredJson(ClientRequest, Value);
			}
			return Value.type == ST_IDS ? IdArray(Detail::IdsIn(Value)) : ValueToJson(Value);
		}

		// Values a method gave for a record of `Model` (defaults, what an onchange sets), without the
		// fields that are not there for the person asking.
		FJson ValsJson(FRequest& ClientRequest, const FModelClass& Model, const FVals& Vals)
		{
			FJson Out = FJson::object();
			if (Vals.Raw() != nullptr) // untested (always so): only an app's own default_get or onchange that answers nothing at all, not even what it was given
			{
				for (const auto& [Key, Value] : Core::HostSide(Vals.Raw())->Items)
				{
					const FField* const Field = Model.FieldNamed(Key);
					if ((Field == nullptr) || !IsVisibleToUser(&Model, *Field)) // untested (without "!Field"): the values of a record are its fields'
					{
						continue;
					}
					Out[std::string_view(NameToText(Key))] = GivenJson(ClientRequest, *Field, Value);
				}
			}
			return Out;
		}

		FVals ValsOrNone(FRequest& ClientRequest, const FModelClass* Model, const FJson& In)
		{
			return In.contains("values") ? ValsFrom(ClientRequest, Model, In["values"], "\"values\"") : FVals(GApi->vals_new(ClientRequest.Env()->Raw()));
		}

		// The values of a form that is still being filled in: a read-only field among them is no harm, as nothing is saved.
		FVals FormVals(FRequest& ClientRequest, const FModelClass* Model, const FJson& In)
		{
			const FRequest::FFillingIn Filling(ClientRequest);
			return ValsOrNone(ClientRequest, Model, In);
		}

		// Where the search a request asks for starts, when it says so. True: its page ends there, or where the records do, and so
		// is read from its end.
		bool StartFrom(const FRequest& ClientRequest, const FModelClass* Model, const FJson& In)
		{
			// A page from a record on, or up to it, wherever it stands in the order, without the rows before it being counted (243).
			for (const char* Key : {"from", "until"})
			{
				if (const std::optional<int64_t> At = NumberUnder(In, Key, INT64_MAX, R"("from" and "until" are the id of a record the search finds)"))
				{
					if (In.contains("offset") || (In.contains("from") && In.contains("until")))
					{
						RefuseRequest(400, "a page starts at a record or after skipping some, and either from it or up to it");
					}
					ClientRequest.Env()->SearchStart = {.Model = Model, .Id = *At, .bBefore = std::string_view(Key) == "until"};
				}
			}
			// The last page, however long the list: read from its end, without the rows before it being counted.
			if (In.contains("last"))
			{
				if (In["last"] != true || In.contains("offset") || In.contains("from") || In.contains("until"))
				{
					RefuseRequest(400, "\"last\" is true, alone: the page that ends where the records do");
				}
				ClientRequest.Env()->SearchStart = {.Model = Model, .Id = 0, .bBefore = true};
			}
			return In.contains("until") || In.contains("last");
		}

		// Whether apps have a say in a method: then it is theirs that is called, and what it gives is taken as it is.
		template <class FMethod>
		bool IsOverridden(const FModelClass* Model, const FMethod& Method)
		{
			return Model->Chains.Of(Method.Numbers().Method).len > 1;
		}

		Core::FFoundIds FindIds(const FRequest& ClientRequest, FModelClass* Model, const FDomain& Domain)
		{
			if (IsOverridden(Model, Base::Search))
			{
				return {.Ids = Base::Search(ClientRequest.All(Model), Domain).Ids(), .AskedIn = std::nullopt};
			}
			return Core::SearchIds(ClientRequest.Env(), Model, Domain.Raw());
		}

		// The records of a piece of what was found, in the order they were found in. When that is all of it, they are the ones
		// just found; of a longer list, those that are still there for the person by the time their turn comes.
		st_rs RecordsOfPiece(const FRequest& ClientRequest, FModelClass* Model, const Core::FFoundIds& Found, size_t At, size_t Many)
		{
			if (Many == Found.Ids.size())
			{
				// review: taken as readable without asking again: searches an app overrides, which may find as the system, and rights changed in between
				return Core::RecordsFound(ClientRequest.Env(), Model, Found);
			}
			const TListView<const st_id> Here = TListView<const st_id>(Found.Ids).subspan(At).first(Many);
			std::vector<st_id> Piece(Here.begin(), Here.end());
			const std::vector<st_id> There = Base::Search(ClientRequest.All(Model), FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Piece)}}.OrderBy("id").WithArchived()).Ids();
			std::erase_if(Piece, [Still = std::set<st_id>(There.begin(), There.end())](st_id Id)
			{ return !Still.contains(Id); });
			return Browse(ClientRequest.Env(), ClientRequest.Env()->Cache(Model), Piece.data(), NumberAs<uint32_t>(Piece.size()));
		}

		// The place after this record, which stands at `From` or later: those between, not sent, are gone.
		size_t PlaceAfter(const std::vector<st_id>& Ids, size_t From, st_id Id)
		{
			return NumberAs<size_t>(std::find(Ids.begin() + NumberAs<std::ptrdiff_t>(From), Ids.end(), Id) - Ids.begin()) + 1;
		}

		// Record ids as a list of the answer.
		FJson IdsInPieces(const std::vector<st_id>& Ids)
		{
			return ListInPieces(nullptr, Ids.size(), RecordsPerPiece, [&](size_t At, size_t Many, const FTakeOne& Take)
			{
				const size_t End = At + Many;
				for (; At < End; ++At)
				{
					Take(Ids.at(At)); // a thousand of them are no long text
				}
				return End;
			});
		}

		// How many records of a model are held at once to write these fields of them: few where one of them is a picture or a file.
		size_t PerPiece(const FModelClass* Model, const std::vector<uint32_t>& Slots)
		{
			const bool bLarge = std::ranges::any_of(Slots, [&](uint32_t Slot)
			{ return Model->Fields.at(Slot).Type == ST_F_BINARY; });
			return bLarge ? RecordsPerPiece / 20 : RecordsPerPiece; // untested (always so; never so): only how much memory it takes
		}

		// Does what changes these records. An app's own version of it may look at them as the system first, and then says of
		// one that is not there what it would not say of a hidden one (491): both get the answer to a user who lacks the right
		// `Perm` to them, or anyone could ask which numbers exist.
		bool ChangeRecords(const FRequest& ClientRequest, FModelClass* Model, const FRecordset& Records, uint32_t Perm, const std::function<bool()>& Change)
		{
			try
			{
				return Change();
			}
			catch (const FMissingError&)
			{
				Core::RequireRight(ClientRequest.Env(), Model, Perm);
				Core::RequireRows(ClientRequest.Env(), Model, Perm, Records.Ids());
				throw;
			}
		}

		// What the id for a save is sealed for: this person and this model alone.
		std::string SaveIdPurpose(const FRequest& ClientRequest, const FModelClass& Model)
		{
			return "a save of " + Model.NameText + " by user " + std::to_string(ClientRequest.Env()->Who.Uid);
		}

		// The id new_id sealed for this person and this model.
		st_id OpenedSaveId(const FRequest& ClientRequest, const FModelClass& Model, const FJson& Sealed)
		{
			try
			{
				return Core::WholeNumber(Core::OpenSecret(SaveIdPurpose(ClientRequest, Model), Sealed.is_string() ? Sealed.get<std::string>() : "")).value_or(0);
			}
			catch (const FError&)
			{
				RefuseRequest(400, "\"save_id\" is what new_id answered to this person, for this model");
			}
		}

		// A save that may be asked twice, as the page cannot know whether the save was lost or only its answer. While this lives,
		// the first record that is made of each model named gets the id given for it. `Named`: [{"model", "id": as new_id answered it}],
		// those of this save and of earlier ones that may have been kept: where one of them is there, one of those saves was.
		// review: the first record of the model has the id. Where an app's own create makes another one before, that is not the one
		// that was answered: asked again, the save is kept once all the same, but the answer names the other one
		class FSaveOnce
		{
		public:
			FSaveOnce(const FRequest& ClientRequest, const FJson& Named)
				: Env(RequirePointed(ClientRequest.Env()))
			{
				if (!Named.is_array())
				{
					RefuseRequest(400, R"("save_id" is a list of models, each with what new_id answered for it: [{"model": ..., "id": ...}])");
				}
				std::vector<Core::FSaveId> Ids;
				for (const FJson& One : Named)
				{
					const FModelClass& Model = *FindModel(ClientRequest, One.at("model").get<std::string>());
					if (std::ranges::find(Ids, &Model, &Core::FSaveId::Model) != Ids.end())
					{
						RefuseRequest(400, "\"save_id\" names each model once");
					}
					Ids.push_back({.Model = &Model, .Id = OpenedSaveId(ClientRequest, Model, One.at("id")), .UsedAfter = 0, .bUsed = false});
				}
				// The same save under way elsewhere is waited for: what it changed would else look like somebody else's change. All
				// wait in one order, so that no two wait for each other, and nothing is looked for before all of them are held.
				std::ranges::stable_sort(Ids, {}, [](const Core::FSaveId& One)
				{ return std::tie(One.Model->Table, One.Id); });
				for (const Core::FSaveId& One : Ids)
				{
					Env.Store().LockKey("save " + One.Model->Table + " " + std::to_string(One.Id)); // access: a name, and no record
				}
				for (const Core::FSaveId& One : Ids)
				{
					if (IsThere(One))
					{
						KeptModels.push_back(One.Model->NameText);
					}
				}
				Env.SaveIds = std::move(Ids);
			}
			~FSaveOnce()
			{
				Env.SaveIds.clear(); // a batch goes on with the same environment
			}
			FSaveOnce(const FSaveOnce&) = delete;
			FSaveOnce& operator=(const FSaveOnce&) = delete;
			FSaveOnce(FSaveOnce&&) = delete;
			FSaveOnce& operator=(FSaveOnce&&) = delete;

			// All of it, or of an earlier one, was kept when it was asked before: nothing is done now.
			[[nodiscard]] bool WasKept() const noexcept
			{
				return !KeptModels.empty();
			}
			// The models whose ids are there.
			[[nodiscard]] const FJson& ModelsKept() const noexcept
			{
				return KeptModels;
			}

		private:
			[[nodiscard]] bool IsThere(const Core::FSaveId& One) const
			{
				std::vector<FStoreTerm> Own{{.Column = "id", .OperatorCode = ST_EQ, .Value = Core::FVal::OfInt(One.Id)}};
				if (One.Model->CreateUidSlot >= 0) // a model may keep no note of who made a record
				{
					Own.push_back({.Column = "create_uid", .OperatorCode = ST_EQ, .Value = Core::FVal::OfInt(Env.Who.Uid)});
				}
				// access: the seal says that the id was given to this person, and the record is one they made
				return !Env.Store().Search(One.Model->Table, Own, FStorePage{}).empty();
			}
			Core::FEnv& Env;
			FJson KeptModels = FJson::array();
		};

		// The values of a save that is asked again, without the commands to delete lines that are gone: they went the first time.
		FJson WithoutGoneLines(const FRequest& ClientRequest, const FModelClass* Model, const FJson& Values)
		{
			const auto DeletedBy = [](const FJson& Command)
			{ return Command.is_array() && Command.size() == 2 && Command[0] == ST_CMD_DELETE ? Core::WholeNumberIn(Command[1]) : std::nullopt; };
			FJson Out = Values;
			for (const auto& [Name, Given] : Values.items())
			{
				const FField& Field = FieldOf(Model, Name);
				std::vector<st_id> Deleted;
				for (const FJson& Command : Core::IsMany(Field.Type) && Given.is_array() ? Given : FJson::array())
				{
					if (const std::optional<int64_t> Id = DeletedBy(Command))
					{
						Deleted.push_back(*Id);
					}
				}
				FModelClass* const Lines = Deleted.empty() ? nullptr : TargetOf(ClientRequest, Field);
				if (Lines == nullptr)
				{
					continue;
				}
				const FRecordset There = ClientRequest.All(Lines).Browse(Deleted).Exists();
				FJson Left = FJson::array();
				std::ranges::copy_if(Given, std::back_inserter(Left), [&](const FJson& Command)
				{
					const std::optional<int64_t> Id = DeletedBy(Command);
					return !Id || There.Contains(*Id);
				});
				if (Left.empty()) // an empty list would take every line out
				{
					Out.erase(Name);
				}
				else
				{
					Out.at(Name) = std::move(Left);
				}
			}
			return Out;
		}

	} // namespace

	FJson DoSearch(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"domain", "limit", "offset", "order", "fields", "active_test", "from", "until", "last"}, "search");
		const auto Limit = NumberAs<uint32_t>(NumberUnder(In, "limit", 1000000000, "\"limit\" is a whole number; 0 means no limit").value_or(DefaultLimit));
		// One record more than asked for is fetched, to tell whether there are more.
		FDomain& Domain = DomainUnder(ClientRequest, Model, In, (Limit != 0U) ? Limit + 1 : 0);
		if (const std::optional<int64_t> Offset = NumberUnder(In, "offset", 4000000000, "\"offset\" is a whole number: how many records to skip"))
		{
			Domain.Offset(NumberAs<uint32_t>(*Offset));
		}
		OrderFrom(Domain, In);
		const bool bFromEnd = StartFrom(ClientRequest, Model, In);
		Core::FFoundIds Found = FindIds(ClientRequest, Model, Domain);
		std::vector<st_id>& Ids = Found.Ids;
		const bool bMore = (Limit != 0U) && Ids.size() > Limit;
		if (bMore)
		{
			Ids.erase(bFromEnd ? Ids.begin() : Ids.begin() + Limit, bFromEnd ? Ids.end() - Limit : Ids.end()); // up to a record or the end: the one more lies farthest from it
		}
		FJson Records;
		if (In.contains("fields"))
		{
			const std::vector<uint32_t> Slots = SlotsFrom(Model, &In["fields"]);
			std::vector<st_id> Sent; // the ids and the records of an answer are of the same ones
			Records = ListInPieces(&ClientRequest, Ids.size(), PerPiece(Model, Slots), [&](size_t At, size_t Many, const FTakeOne& Take)
			{
				const st_rs Piece = RecordsOfPiece(ClientRequest, Model, Found, At, Many);
				const uint32_t Taken = WriteRecords(ClientRequest, Piece, Slots, Take);
				for (uint32_t Index = 0; Index < Taken; ++Index)
				{
					Sent.push_back(Detail::IdAt(Piece, Index));
				}
				return Taken == Piece.n ? At + Many : PlaceAfter(Ids, At, Sent.back());
			});
			Ids = std::move(Sent);
		}
		else if (Ids.size() > RecordsPerPiece)
		{
			ClientRequest.NoteManyRead(Model);
		}
		else
		{ // a screen that follows the answer hears of a change to any of them
			Core::RecordsFound(ClientRequest.Env(), Model, Found);
		}
		FJson Out = FJson::object();
		Out["ids"] = IdsInPieces(Ids);
		Out["more"] = bMore; // the next page: the same search with "offset" raised, or with ["id", ">", <last id>] when in id order
		if (In.contains("fields"))
		{
			Out["records"] = std::move(Records);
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
		const std::vector<st_id> Ids = IdsFrom(In, true); // each once, or one long text named a million times is a million texts
		const std::vector<uint32_t> Slots = SlotsFrom(Model, In.contains("fields") ? &In["fields"] : nullptr);
		FJson Out = FJson::object();
		Out["records"] = ListInPieces(&ClientRequest, Ids.size(), PerPiece(Model, Slots), [&](size_t At, size_t Many, const FTakeOne& Take)
		{
			const st_rs Piece = Browse(ClientRequest.Env(), ClientRequest.Env()->Cache(Model), TListView<const st_id>(Ids).subspan(At).data(), NumberAs<uint32_t>(Many));
			const uint32_t Taken = WriteRecords(ClientRequest, Piece, Slots, Take);
			return At + (Taken == Piece.n ? Many : Taken); // a model without a table has none of them
		});
		return Out;
	}

	FJson DoNewId(const FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {}, "new_id");
		Core::RequireRight(ClientRequest.Env(), Model, ST_PERM_CREATE);
		return FJson{{"id", Core::SealSecret(SaveIdPurpose(ClientRequest, RequirePointed(Model)), std::to_string(ClientRequest.Env()->Store().NewId(Model->Table)))}};
	}

	FJson DoCreate(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"values", "save_id"}, "create");
		if (!In.contains("values"))
		{
			RefuseRequest(400, "\"values\" is missing: the field values of the new record");
		}
		FJson Out = FJson::object();
		if (In["values"].is_array())
		{ // a list of records: they are made together
			if (In.contains("save_id"))
			{
				RefuseRequest(400, "\"save_id\" goes with one record");
			}
			std::vector<st_vals*> Raw;
			for (const FJson& One : In["values"])
			{
				Raw.push_back(ValsFrom(ClientRequest, Model, One, "each of \"values\"").Raw());
			}
			const st_rs Several = GApi->create_many(ClientRequest.Env()->Raw(), ClientRequest.All(Model).Raw(), Raw.data(), NumberAs<uint32_t>(Raw.size()));
			if (ClientRequest.Env()->Abi.error != 0U)
			{
				ClientRequest.ThrowPendingError();
			}
			FJson Ids = FJson::array();
			for (uint32_t Index = 0; Index < Several.n; ++Index)
			{
				Ids.push_back(Detail::IdAt(Several, Index));
			}
			Out["ids"] = std::move(Ids);
			return Out;
		}
		FJson Named = FJson::array();
		if (const FJson Sealed = In.value("save_id", FJson()); !Sealed.is_null())
		{
			Named.push_back({{"model", RequirePointed(Model).NameText}, {"id", Sealed}});
		}
		const FSaveOnce Once(ClientRequest, Named);
		if (Once.WasKept())
		{
			Out["id"] = ClientRequest.Env()->SaveIds.front().Id;
			Out["kept_before"] = true;
			return Out;
		}
		Out["id"] = Base::Create(ClientRequest.All(Model), ValsFrom(ClientRequest, Model, In["values"], "\"values\"")).Id();
		return Out;
	}

	FJson DoWrite(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		FJson Out = FJson::object();
		if (In.contains("each"))
		{
			RefuseUnknownKeys(In, {"each"}, "write");
			if (!In["each"].is_array())
			{
				RefuseRequest(400, R"("each" is a list of records and what changes on them, like [{"id": 7, "values": {"name": "Ada"}}])");
			}
			bool bAll = true;
			for (const FJson& One : In["each"])
			{
				if (One.size() != (One.contains("was") ? 3U : 2U) || !IsChange(One))
				{
					RefuseRequest(400, R"(each of "each" is a record and what changes on it, like {"id": 7, "values": {"name": "Ada"}})");
				}
				bAll = DoWrite(ClientRequest, Model, WriteOfOne(One))["ok"].get<bool>() && bAll; // untested: only an app whose write answers false
			}
			Out["ok"] = bAll;
			return Out;
		}
		RefuseUnknownKeys(In, {"ids", "values", "was", "save_id", "again"}, "write");
		if (!In.contains("values"))
		{
			RefuseRequest(400, "\"values\" is missing: the field values to change");
		}
		const FSaveOnce Once(ClientRequest, In.value("save_id", FJson::array()));
		if (Once.WasKept())
		{
			Out["ok"] = true;
			Out["kept_before"] = true;
			Out["kept_models"] = Once.ModelsKept();
			return Out;
		}
		const bool bAgain = In.value("again", false);
		const FJson Values = bAgain && In["values"].is_object() ? WithoutGoneLines(ClientRequest, Model, In["values"]) : In["values"];
		const FRecordset Records = RecordsFrom(ClientRequest, Model, In, true);
		const FRequest::FReadingFor Each(ClientRequest, std::max(Records.Num(), 1U));
		if (In.contains("was"))
		{
			RefuseChangedMeanwhile(ClientRequest, RequirePointed(Model), Records, In["was"], bAgain ? Values : FJson());
		}
		Out["ok"] = ChangeRecords(ClientRequest, Model, Records, ST_PERM_WRITE, [&]
		{ return Base::Write(Records, ValsFrom(ClientRequest, Model, Values, "\"values\"")); });
		return Out;
	}

	namespace
	{
		// Writes what changes on the record that was dragged, and says which it is; 0 where none was.
		st_id WriteDragged(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
		{
			if (!In.contains("moved"))
			{
				return 0;
			}
			const FJson& Moved = In["moved"];
			if (!IsChange(Moved))
			{
				RefuseRequest(400, R"("moved" is the record dragged and what changes on it, like {"id": 7, "values": {"stage_id": 3}})");
			}
			if (!Moved["values"].empty()) // untested (always so): no values change nothing
			{
				DoWrite(ClientRequest, Model, WriteOfOne(Moved));
			}
			return Moved["id"].get<st_id>();
		}
	} // namespace

	FJson DoResequence(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"ids", "field", "moved"}, "resequence");
		const st_id Dragged = WriteDragged(ClientRequest, Model, In);
		const std::string Name = In.contains("field") && In["field"].is_string() ? In["field"].get<std::string>() : "sequence";
		const FRecordset Records = RecordsFrom(ClientRequest, Model, In, false);
		RequireOrderField(Model, Name);
		const std::vector<st_id> Ids = Records.Ids();
		const FContextScope Archived = Records.Env().WithContext({{"active_test", false}});
		std::map<st_id, size_t> Place; // where each stands now
		for (const st_id Id : Base::Search(Records, FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Records)}}).Ids())
		{
			Place.emplace(Id, Place.size());
		}
		int64_t Below = 0;
		int64_t BelowWas = 0; // the number the next one down has now, and had
		for (uint32_t Index = Records.Num(); Index-- > 0;)
		{
			const int64_t Was = Records[Index].Get(Name).AsInt();
			int64_t Number = Was;
			if (Index + 1 == Records.Num())
			{
				if (Index > 0 && Ids.at(Index) == Dragged)
				{ // dragged to the very end: after the one that was last
					Number = std::max(Was, NeighbourNumber(Records[Index - 1].Get(Name).AsInt(), 1));
				}
			}
			else
			{
				const bool bInOrder = Place[Ids.at(Index)] < Place[Ids.at(NumberAs<size_t>(Index) + 1)];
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

	FJson DoUnlink(const FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"ids"}, "unlink");
		const FRecordset Records = RecordsFrom(ClientRequest, Model, In, true);
		FJson Out = FJson::object();
		Out["ok"] = ChangeRecords(ClientRequest, Model, Records, ST_PERM_UNLINK, [&]
		{ return Base::Unlink(Records); });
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
		const FRequest::FReadingFor Each(ClientRequest, std::max(Records.Num(), 1U));
		FJson Out = FJson::object();
		Out["ids"] = IdsJson(Base::Copy(Records, ValsOrNone(ClientRequest, Model, In)));
		return Out;
	}

	FJson DoDefaultGet(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {}, "default_get");
		FJson Out = FJson::object();
		Out["values"] = ValsJson(ClientRequest, RequirePointed(Model), Base::DefaultGet(ClientRequest.All(Model)));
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
		const Core::FFoundIds Found = IsOverridden(Model, Base::NameSearch) ? Core::FFoundIds{.Ids = Base::NameSearch(ClientRequest.All(Model), Name, Conditions, Limit).Ids(), .AskedIn = std::nullopt}
		                                                                    : FindIds(ClientRequest, Model, Core::SearchOfName(Model, Name, Conditions, Limit));
		FJson Out = FJson::object();
		Out["result"] = ListInPieces(&ClientRequest, Found.Ids.size(), RecordsPerPiece, [&](size_t At, size_t Many, const FTakeOne& Take)
		{
			const FRecordset Records(ClientRequest.Env()->Raw(), RecordsOfPiece(ClientRequest, Model, Found, At, Many));
			for (uint32_t Index = 0; Index < Records.Num(); ++Index)
			{
				if (!Take(FJson::array({Records.Id(Index), std::string(Base::DisplayName(Records[Index]))})))
				{
					return PlaceAfter(Found.Ids, At, Records.Id(Index));
				}
			}
			return At + Many;
		});
		return Out;
	}

	FJson DoOnchange(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"id", "values", "field"}, "onchange");
		FRecordset Record = ClientRequest.All(Model);
		if (In.contains("id") && !In["id"].is_null())
		{
			const std::optional<int64_t> Id = Core::WholeNumberIn(In["id"]);
			if (!Id)
			{
				RefuseRequest(400, "\"id\" is the id of the record being edited; leave it out for a new record");
			}
			Record = FRecordset(ClientRequest.Env()->Raw(), Browse(ClientRequest.Env(), ClientRequest.Env()->Cache(Model), &*Id, 1));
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
		Out["value"] = ValsJson(ClientRequest, RequirePointed(Model), Answered);
		if (Warning)
		{
			Out["warning"] = FJson{{"title", Warning->Title}, {"message", Warning->Message}, {"type", Warning->bDialog ? "dialog" : "notification"}};
		}
		return Out;
	}

	namespace
	{
		// Tries to save it: a form that cannot be saved yet says why when it is saved.
		bool CanBeSaved(FRequest& ClientRequest, FModelClass* Model, const FJson& In, const FJson& Values)
		{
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
				return true;
			}
			catch (const FError&)
			{
				return false;
			}
			catch (const FProblem&)
			{                 // untested: as above, for values the server could not take at all
				return false; // untested: as above
			}
		}
	} // namespace

	FJson DoCheckSave(FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"id", "values"}, "check_save");
		FJson Out = FJson{{"warning", ""}};
		Core::FEnv& Env = RequirePointed(ClientRequest.Env());
		const uint8_t Before = Model->bAccessTable ? RightsOverAccess(&Env) : uint8_t{0};
		if (Before == 0U)
		{
			return Out; // nothing it could take
		}
		const FJson Values = In.contains("values") ? In["values"] : FJson::object();
		const uint32_t Mark = Env.Savepoint();
		try
		{
			if (CanBeSaved(ClientRequest, Model, In, Values) && (RightsOverAccess(&Env) & Before) != Before)
			{
				Out["warning"] = FRequest::LosingOwnAccess();
			}
		}
		catch (...)
		{
			Env.SavepointGiveUp(Mark); // untested: only a bug of the server's own comes here
			throw;                     // untested: as above
		}
		// review: what an app does in a save tried here that no savepoint takes back: files, jobs woken, other connections, memory
		Env.SavepointEnd(Mark, false);
		Env.Access.Forget(); // what was worked out from the change taken back
		Env.Access.AskAgain();
		return Out;
	}

	FJson DoExists(const FRequest& ClientRequest, FModelClass* Model, const FJson& In)
	{
		RefuseUnknownKeys(In, {"ids"}, "exists");
		FJson Out = FJson::object();
		Out["ids"] = IdsJson(RecordsFrom(ClientRequest, Model, In, true).Exists());
		return Out;
	}

} // namespace Strata::Server
