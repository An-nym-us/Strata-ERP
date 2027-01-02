// Computed fields: which values a change makes stale, working them out again, storing them.
//
// A computed field is worked out by a method of its model. When a field it depends on changes, the records
// affected are found by following the path backwards, and their value is marked out of date. A value that is
// not stored is then worked out when it is next read; a stored one at the latest before a search or a
// commit, a whole batch of records at a time.
#include "records/Environment.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "basics/WorkMeasure.h"
#include "models/Field.h"
#include "records/OutdatedValues.h"
#include "records/ReachedRecords.h"
#include "records/RunningMethods.h"
#include "records/WaitingValues.h"
#include "storage/Store.h"

#include "access/Access.h"

#include "records/EnvParts.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// Fields of one model that were set for the same records: they travel together, in one statement.
		struct FTogether
		{
			std::vector<const FWaitingValues::FByRecord*> Values; // by field
			std::vector<std::string> Columns;
		};

		// The field at `First`, with those after it that were set for the same records. `Sent` says by place which fields went
		// with an earlier one, and gets those that go with this one; `At` is the place of `First`.
		FTogether TakeTogether(const FWaitingValues::FByField& All, FWaitingValues::FByField::const_iterator First, size_t At, const FModelClass* Model, std::vector<bool>& Sent)
		{
			const FWaitingValues::FByRecord& Records = First->second;
			FTogether Together{.Values = {&Records}, .Columns = {Model->Fields.at(First->first.second).Column}};
			for (auto Other = std::next(First); Other != All.end() && Other->first.first == First->first.first; ++Other)
			{
				++At;
				const bool bSame = !Sent.at(At) && Other->second.size() == Records.size() &&
				                   std::equal(Other->second.begin(), Other->second.end(), Records.begin(), [](const auto& Left, const auto& Right)
				{ return Left.first == Right.first; });
				if (bSame)
				{
					Sent.at(At) = true;
					Together.Values.push_back(&Other->second);
					Together.Columns.push_back(Model->Fields.at(Other->first.second).Column);
				}
			}
			return Together;
		}

		// Stores them: a row for each record, a column for each field.
		void StoreTogether(FEnv* Env, const FModelClass* Model, const FTogether& Together)
		{
			const size_t Count = Together.Values.at(0)->size();
			std::vector<st_id> Ids;
			std::vector<std::vector<FVal>> Rows;
			Ids.reserve(Count);
			Rows.reserve(Count);
			std::vector<FWaitingValues::FByRecord::const_iterator> Cursors;
			Cursors.reserve(Together.Values.size());
			for (const FWaitingValues::FByRecord* Values : Together.Values)
			{
				Cursors.push_back(RequirePointed(Values).begin());
			}
			for (size_t Row = 0; Row < Count; ++Row)
			{
				Ids.push_back(Cursors.at(0)->first);
				std::vector<FVal> Line;
				Line.reserve(Cursors.size());
				size_t Texts = 0;
				for (auto& Cursor : Cursors)
				{
					Line.push_back(Cursor->second);
					Texts += Line.back().StringValue.size();
					++Cursor;
				}
				FWorkMeasure::CountWritten(1, Texts);
				Rows.push_back(std::move(Line));
			}
			if (!RequirePointed(Env).bDraft)
			{
				RequirePointed(Env).StoreToChange(Model, Ids).UpdateRows(Model->Table, Together.Columns, Ids, Rows);
				NoteKept(RequirePointed(Env), Model, Ids);
				return;
			}
			for (size_t Row = 0; Row < Count; ++Row)
			{ // a rule may refuse one of them and not the others
				FRow Values;
				for (size_t Column = 0; Column < Together.Columns.size(); ++Column)
				{
					Values.emplace_back(Together.Columns.at(Column), Rows.at(Row).at(Column));
				}
				ChangeRows(Env, Model, {Ids.at(Row)}, Values);
			}
		}

	} // namespace

	// Computed values wait on their way to storage, so a batch goes out as one statement.
	void WriteComputed(FEnv* Env)
	{
		if (Env->Computed.IsEmpty())
		{
			return;
		}
		const FWaitingValues::FByField All = Env->Computed.Take();
		std::vector<bool> Sent(All.size(), false);
		size_t At = 0;
		for (auto Field = All.begin(); Field != All.end(); ++Field, ++At)
		{
			if (!Sent.at(At))
			{
				const FModelClass* Model = Env->ModelRegistry->ModelAt(Field->first.first);
				try
				{
					StoreTogether(Env, Model, TakeTogether(All, Field, At, Model, Sent));
				}
				catch (const std::exception& Problem)
				{
					ExplainRefusal(Model, Problem); // in the words of the rule the model declared
				}
			}
		}
	}

	// Fields of some records of `Model` change: marks every computed value that depends on them as out of date.
	namespace
	{
		// What the change of these fields has to be told to, each once.
		std::vector<const FField::FTrigger*> TriggersOf(const FModelClass& Model, const std::vector<uint32_t>& Slots, EWhen When)
		{
			std::vector<const FField::FTrigger*> List;
			const auto Add = [&](const FField::FTrigger& Trigger)
			{
				const bool bLater = When == EWhen::Before && !Trigger.bBoth;
				if (!bLater && std::ranges::none_of(List, [&](const FField::FTrigger* Candidate)
				{ return Candidate->Target == Trigger.Target && Candidate->Slot == Trigger.Slot && Candidate->Path == Trigger.Path; }))
				{
					List.push_back(&Trigger);
				}
			};
			for (const uint32_t Slot : Slots)
			{
				std::ranges::for_each(Model.Fields.at(Slot).Triggers, Add);
			}
			if (When == EWhen::Gone)
			{
				std::ranges::for_each(Model.GoneTriggers, Add);
			}
			return List;
		}
	} // namespace

	void MarkDependentsOutOfDate(FEnv* Env, const FModelClass* InModel, const std::vector<uint32_t>& Slots, const std::vector<st_id>& Ids, EWhen When)
	{
		const FModelClass& Model = RequirePointed(InModel);
		if (When != EWhen::Before && !Ids.empty())
		{
			Invalidate(Env, Model.AddedUpBy);
		}
		if (!Model.bReacts || Ids.empty())
		{
			return;
		}
		Env->InputsRead.Drop(Model.Abi.index, Slots, Ids);
		std::map<std::pair<const FModelClass*, std::string_view>, std::vector<st_id>> Reached; // several fields of a model are often worked out along one path
		for (const FField::FTrigger* Trigger : TriggersOf(Model, Slots, When))
		{
			if (Trigger->Path.empty())
			{
				MarkOutOfDate(Env, Trigger->Target, Trigger->Slot, Ids);
				continue;
			}
			if (!IsFelt(RequirePointed(Env), Trigger->Target, Trigger->Slot))
			{
				continue;
			}
			if (FEnv& Its = RequirePointed(Env); Its.Filling != nullptr && Its.Filling->PutOff(*Its.ModelRegistry, {Trigger->Target->Abi.index, Trigger->Slot}))
			{
				continue;
			}
			const auto [Found, bNew] = Reached.try_emplace({Trigger->Target, Trigger->Path});
			if (bNew)
			{
				Found->second = RecordsReaching(Env, Trigger->Target, Trigger->Path, Ids, When != EWhen::Gone && !RequirePointed(Env).bDraft);
			}
			MarkOutOfDate(Env, Trigger->Target, Trigger->Slot, Found->second);
		}
	}

	void MarkOutOfDate(FEnv* InEnv, FModelClass* ModelClass, uint32_t Slot, const std::vector<st_id>& Ids)
	{
		if (Ids.empty())
		{
			return;
		}
		FEnv& Env = RequirePointed(InEnv);
		const FField& Field = ModelClass->Fields.at(Slot);
		FCache* Cache = Env.Caches.Find(ModelClass);
		Invalidate(&Env, Field.Watchers); // a link about to be worked out again: the lists it puts records in are read again, after it
		std::vector<st_id> News;
		const std::set<st_id>* const Given = Env.Given.Find(ModelClass->Abi.index, Slot);
		for (const st_id Id : Ids)
		{
			if ((Given != nullptr) && (Given->contains(Id)))
			{
				continue;
			}
			if (Cache != nullptr)
			{
				const auto FoundEntry = Cache->RowOf.find(Id);
				if (FoundEntry != Cache->RowOf.end())
				{
					const bool bBeingWorkedOut = Cache->States.at(Slot).at(FoundEntry->second) == 3;
					Cache->ForgetCell(FoundEntry->second, Slot);
					if (bBeingWorkedOut)
					{
						Cache->States.at(Slot).at(FoundEntry->second) = 3; // the method that is at it right now sets it
						continue;
					}
				}
			}
			News.push_back(Id);
		}
		if (Field.Stored())
		{
			Env.CheckMemory(News.size() * FOutdatedValues::BytesOfOne);
			News = Env.Outdated.Add(ModelClass->Abi.index, Slot, News);
		}
		MarkDependentsOutOfDate(&Env, ModelClass, {Slot}, News, EWhen::After); // and so is whatever is computed from this field
	}

	namespace
	{
		// The fields, by the cache they are in, that `Method` of `Model` reads without saying that it depends on them.
		FRunningMethods::FMarks UndeclaredBy(FEnv* Env, const FModelClass* Model, uint32_t Method)
		{
			FRunningMethods::FMarks Marks;
			for (const auto& [From, Undeclared] : Model->Undeclared.at(Method))
			{
				Marks.emplace_back(RequirePointed(Env).Cache(From), Undeclared.data());
			}
			return Marks;
		}
	} // namespace

	FWatch::FWatch(FEnv* Env, const FModelClass* Model, uint32_t Method)
		: Running(Env->Running), Before(Running.Refuse((Model != nullptr) ? UndeclaredBy(Env, Model, Method) : FRunningMethods::FMarks()))
	{
	}
	FWatch::~FWatch()
	{
		Running.Refuse(std::move(Before));
	}

	void RequireDeclared(const FEnv* Env, const FCache* Cache, uint32_t Slot)
	{
		if ((Cache->Abi.undeclared == nullptr) || (Detail::ListOf(Cache->Abi.undeclared, Cache->ModelClass->Fields.size()).at(Slot) == 0U))
		{
			return;
		}
		const FRunningMethods::FRun& Running = Env->Running.Innermost();
		const FField& Field = Running.ModelClass->Fields.at(Running.Slot);
		throw FFault("method '" + Field.ComputeName + "' of '" + Running.ModelClass->NameText + "' reads '" + Cache->ModelClass->NameText + "." + NameToText(Cache->ModelClass->Fields.at(Slot).Name) + "', which '" + NameToText(Field.Name) +
		             "' does not say it depends on: its value would be wrong once that one changes. Name it in Depends()");
	}

	void RunMethod(FEnv* Env, const FModelClass* Model, uint32_t Method, st_rs Records)
	{
		st_call Call{.env = RequirePointed(Env).Raw(), .self = Records, .chain = &Model->Chains.Of(Method), .pos = 0, .method = Method};
		Detail::FunctionAt<Detail::TRawFn<void>>(Detail::ListOf(Call.chain->fns, Call.chain->len).at(0))(&Call);
		if (RequirePointed(Env).Abi.error != 0U)
		{
			RequirePointed(Env).Rethrow();
		}
	}

	st_value ReadCell(FEnv* Env, FCache* Cache, uint32_t Row, uint32_t Slot)
	{
		st_value Value = Detail::NoValue();
		if (!CellGet(Env, Cache, Row, Slot, &Value))
		{
			RequirePointed(Env).Rethrow(); // untested: the error stays with the environment, and whatever comes next throws it
		}
		return Value;
	}

	void NoteChange(FEnv* Env, const FModelClass* Model, const FField& Field, st_id Id, FVal Before)
	{
		// A record on its way out changes as its parts go before it: that is told to nobody.
		if (Env->bDraft || Env->Deleting.contains({Model->Abi.index, Id}))
		{
			return;
		}
		NoteNamedChange(Env, Model, Field, Id, Before);
		if (Field.bFollowed) // untested: noted for nobody, it only takes time
		{
			Env->Changes.Note(Model->Abi.index, Field.Slot, Id, std::move(Before));
		}
	}

	namespace
	{
		// Whether a record's value is another one than it was: one worked out again may be the same. Read as the framework.
		bool IsOther(FEnv* Env, FCache& Cache, uint32_t Slot, st_id Id, const FVal& Before)
		{
			return Compare(FVal::From(ReadCell(Env, &Cache, Cache.Row(Id), Slot)), Before) != 0;
		}

		// The records of these changes on which one of the fields `Watch` names is no longer what it was, and which the method
		// at `Place` was not told of already, before another one refused (317).
		std::vector<uint32_t> ReallyChanged(FEnv* Env, FCache* InCache, const FModelClass::FCheck& Watch, uint32_t Place, const FFollowedChanges::FBefore& Changes)
		{
			FCache& Cache = RequirePointed(InCache);
			std::set<st_id> Ids;
			const FAsSystem Framework(Env);
			for (const uint32_t Slot : Watch.Slots)
			{
				const auto Found = Changes.find({Cache.ModelClass->Abi.index, Slot});
				if (Found == Changes.end())
				{
					continue;
				}
				for (const auto& [Id, Before] : Found->second)
				{
					if (!Env->Changes.WasTold(Cache.ModelClass->Abi.index, Place, Id) && IsOther(Env, Cache, Slot, Id, Before))
					{
						Ids.insert(Id);
					}
				}
			}
			std::vector<uint32_t> Rows;
			Rows.reserve(Ids.size());
			for (const st_id Id : Ids)
			{
				Rows.push_back(Cache.Row(Id));
			}
			return Rows;
		}

	} // namespace

	namespace
	{
		// Whether all that changed of what `Watch` follows was filled in by an upgrade.
		bool IsOnlyFilledAnew(FEnv& Env, FCache& Cache, const FModelClass::FCheck& Watch, const FFollowedChanges::FBefore& Changes)
		{
			if (Env.FilledAnew.empty())
			{
				return false;
			}
			const FAsSystem Framework(&Env);
			const uint32_t Model = Cache.ModelClass->Abi.index;
			return std::ranges::all_of(Watch.Slots, [&](uint32_t Slot)
			{
				const auto Found = Changes.find({Model, Slot});
				return Found == Changes.end() || Env.FilledAnew.contains({Model, Slot}) || std::ranges::none_of(Found->second, [&](const auto& One)
				{ return IsOther(&Env, Cache, Slot, One.first, One.second); });
			});
		}

		// Tells the methods that follow these changes, then of what the methods changed in turn.
		void TellMethods(FEnv* InEnv, const FFollowedChanges::FBefore& Changes)
		{
			FEnv& Env = RequirePointed(InEnv);
			const FWatch Everything(&Env);
			FFollowedChanges::FTelling Telling(Env.Changes);
			const FModelClass* Last = nullptr;
			for (const auto& [Key, Records] : Changes)
			{
				const FModelClass* Model = Env.ModelRegistry->ModelAt(Key.first);
				if (Model == Last)
				{
					continue; // its fields come one after another: they were all seen to with the first
				}
				Last = Model;
				FCache* Cache = Env.Cache(Env.ModelRegistry->ModelAt(Key.first));
				for (uint32_t Place = 0; Place < Model->AfterChanges.size(); ++Place)
				{
					const FModelClass::FCheck& Watch = Model->AfterChanges.at(Place);
					const std::vector<uint32_t> Rows = ReallyChanged(&Env, Cache, Watch, Place, Changes);
					if (Rows.empty())
					{
						continue;
					}
					if (Telling.IsEndless())
					{
						throw FFault("method '" + NameToText(MethodName(Watch.Method)) + "' of '" + Model->NameText + "' keeps changing what it is told of");
					}
					Telling.Tell(Changes);
					// Marked told before it runs: what it changes on them meanwhile is noted after, and so is told of again.
					std::vector<st_id> Ids;
					Ids.reserve(Rows.size());
					for (const uint32_t Row : Rows)
					{
						Ids.push_back(Cache->Ids.at(Row));
					}
					Env.Changes.NoteTold(Model->Abi.index, Place, Ids, true);
					try
					{
						const Strata::FEnv Work(Env.Raw());
						const bool bQuiet = Work.Context("tracking_disable").AsBool() || IsOnlyFilledAnew(Env, RequirePointed(Cache), Watch, Changes);
						const FContextScope Told = Work.WithContext({{"tracking_disable", bQuiet}});
						RunMethod(&Env, Model, Watch.Method, Env.Rows(Cache, Rows));
					}
					catch (...)
					{ // it refused them: it is told of them again
						Env.Changes.NoteTold(Model->Abi.index, Place, Ids, false);
						throw;
					}
				}
			}
			Flush(&Env); // what they changed in turn: told of while this telling still counts as one
		}
	} // namespace

	void TellOfChanges(FEnv* Env)
	{
		const FFollowedChanges::FBefore Changes = Env->Changes.Take();
		try
		{
			TellMethods(Env, Changes);
		}
		catch (...)
		{ // a method refused: the changes are not agreed to, and whatever sends them next is refused the same, the commit too;
			// those already told of them are not told again
			Env->Changes.PutBack(Changes);
			throw;
		}
		if (!Env->Changes.IsTelling())
		{
			Env->Changes.ForgetTold(); // untested (always so): only memory is freed, see ForgetTold
		}
	}

	void MarkWorkedOutFrom(FEnv* Env, FModelClass* Model, uint32_t Slot, st_id Id)
	{
		const std::string Name = NameToText(Model->Fields.at(Slot).Name);
		for (const uint32_t Computed : Model->ComputedSlots)
		{
			const std::vector<std::string>& Paths = Model->Fields.at(Computed).Depends;
			if (std::ranges::any_of(Paths, [&](const std::string& Path)
			{ return Path.substr(0, Path.find('.')) == Name; }))
			{
				MarkOutOfDate(Env, Model, Computed, {Id});
			}
		}
	}

	// A compute method sets a value.
	void Assign(FEnv* Env, FRunningMethods::FRun& Method, FCache* Cache, uint32_t Row, const FField& Field, const st_value& Raw)
	{
		const FModelClass* const Model = RequirePointed(Cache).ModelClass;
		const st_id Id = RequirePointed(Cache).Ids.at(Row);
		if (IsMany(Field.Type))
		{ // a list of records that the method gives
			if (Raw.type != ST_IDS && Raw.type != ST_NULL)
			{
				throw FError("field '" + Model->NameText + "." + NameToText(Field.Name) + "' expects a list of records");
			}
			SetList(Cache, Row, Field.Slot, Raw.type == ST_IDS ? DistinctIds(Raw) : std::vector<st_id>());
			RequirePointed(Cache).HandToWhoAsked(Row, Field.Slot, Method.AsideBefore);
			Method.Assigned[Field.Slot].push_back(Id);
			return;
		}
		FVal Value = Checked(Model, Field, Raw);
		if (Field.Stored())
		{
			RequireValue(Env, Model, Field, Value);
		}
		RequirePointed(Cache).Set(Row, Field.Slot, Value);
		RequirePointed(Cache).HandToWhoAsked(Row, Field.Slot, Method.AsideBefore);
		if (Field.Stored())
		{
			Env->Computed.Add(Model->Abi.index, Field.Slot, Id, std::move(Value));
			Env->Outdated.Remove(Model->Abi.index, Field.Slot, Id);
		}
		Method.Assigned[Field.Slot].push_back(Id);
	}

	namespace
	{
		// Before a compute method runs: what the followed ones of the stored fields it sets held until now.
		void NoteRecomputed(FEnv* Env, const FModelClass* Model, const FField& Computed, const std::vector<st_id>& Ids)
		{
			if (Model->AfterChanges.empty() && !IsFollowedByName(Env, Model)) // untested: the loop finds none, only later
			{
				return;
			}
			std::vector<const FField*> Followed;
			std::vector<std::string> Columns;
			for (const FField& Field : Model->Fields)
			{
				// untested (without "Field.Compute == Computed.Compute"): one that does not change is found to be what it was
				if (Field.Compute == Computed.Compute && IsFollowed(Env, Model, Field)) // untested (without "IsFollowed"): noted for nobody, it only takes time
				{
					Followed.push_back(&Field);
					Columns.push_back(Field.Column);
				}
			}
			if (Followed.empty())
			{
				return;
			}
			// access: none, what is read is compared with what the records hold next and only shown to who may read them
			std::vector<std::vector<FVal>> Rows = RequirePointed(Env).Store().Read(Model->Table, Ids, Columns);
			for (size_t Index = 0; Index < Ids.size(); ++Index)
			{
				for (size_t Column = 0; Column < Rows.at(Index).size(); ++Column)
				{
					NoteChange(Env, Model, *Followed.at(Column), Ids.at(Index), std::move(Rows.at(Index).at(Column)));
				}
			}
		}
	} // namespace
	// The parts of working a field out (Recompute). While that goes on a value's state is 3: it reads as empty.
	namespace
	{
		std::vector<uint32_t> BeginRows(FCache* InCache, uint32_t Slot, const std::vector<st_id>& Ids)
		{
			FCache& Cache = RequirePointed(InCache);
			std::vector<uint32_t> Rows;
			for (const st_id Id : Ids)
			{
				const uint32_t Row = Cache.Row(Id);
				if ((Cache.Gone.at(Row) == 0U) && Cache.States.at(Slot).at(Row) != 3)
				{
					Cache.States.at(Slot).at(Row) = 3; // reads as empty until the method sets it
					Rows.push_back(Row);
				}
			}
			return Rows;
		}

		// Related fields: each record's value is the one at the end of the path. Where it is worked out as its reader, nothing
		// beyond a record or a field that is kept from them.
		void ReadAlongPaths(FEnv* InEnv, FCache* Cache, const FField& Field, const std::vector<uint32_t>& Rows)
		{
			FEnv& Env = RequirePointed(InEnv);
			for (const uint32_t Row : Rows)
			{
				FCache* At = Cache;
				uint32_t AtRow = Row;
				st_value Value = Detail::NoValue();
				for (size_t Index = 0; Index < Field.Related.size(); ++Index)
				{
					const FField& Other = RequirePointed(At).ModelClass->RequireField(Field.Related.at(Index));
					if (!Env.bAsSystem && ((Index != 0 && !IsReadableBy(&Env, At, AtRow)) || !FieldShown(&Env, RequirePointed(At).ModelClass, Other)))
					{
						Value = Detail::NoValue();
						break;
					}
					if (!CellGet(&Env, At, AtRow, Other.Slot, &Value))
					{
						Env.Rethrow();
					}
					if (Index + 1 == Field.Related.size() || Value.type == ST_NULL)
					{
						break;
					}
					At = Env.Cache(Env.ModelRegistry->Get(Other.Comodel));
					AtRow = RequirePointed(At).Row(Detail::WholeIn(Value));
				}
				Assign(&Env, Env.Running.Innermost(), Cache, Row, Field, Value);
			}
		}

		// A total of children (SumOf, CountOf): the database adds up, for all these records in one statement, the children
		// the caller may see, so that nobody learns of one they are not shown.
		void AddUpChildren(FEnv* Env, FCache* Cache, const FField& Field, const std::vector<uint32_t>& Rows)
		{
			const FModelClass* Model = Cache->ModelClass;
			const FField& List = RequirePointed(Model).RequireField(Field.SumOf.at(0));
			std::vector<st_id> Ids;
			Ids.reserve(Rows.size());
			for (const uint32_t Row : Rows)
			{
				Ids.push_back(Cache->Ids.at(Row));
			}
			const std::string Link = NameToText(List.Inverse);
			const std::string Total = Field.SumOf.size() == 2 ? NameToText(Field.SumOf.at(1)) + ":sum" : "__count";
			std::map<st_id, FValue> Totals;
			const FField* Number = Field.SumOf.size() == 2 ? &List.LinkedModel->RequireField(Field.SumOf.at(1)) : nullptr;
			// Children the reader may not read at all, or whose number they are not shown, are not told of: nothing is added.
			if (IsOperationAllowed(Env, List.LinkedModel, ST_PERM_READ) && ((Number == nullptr) || FieldShown(Env, List.LinkedModel, *Number)))
			{
				for (const std::vector<FValue>& Group : ModelOf(Env, List.LinkedModel->Name).ReadGroup(FDomain{{.Field = Link, .OperatorCode = ST_IN, .Value = FValue::Ids(Ids)}}, {Link}, {Total}))
				{
					Totals[Group.at(0).AsInt()] = Group.at(1);
				}
			}
			for (const uint32_t Row : Rows)
			{
				const auto Found = Totals.find(Cache->Ids.at(Row));
				const bool bNone = Found == Totals.end(); // a sum of nothing but empty numbers is null, read as 0 below
				const FValue Value = Field.Type == ST_F_INT ? FValue(bNone ? int64_t{0} : Found->second.AsInt()) : FValue(bNone ? 0.0 : Found->second.AsFloat());
				Assign(Env, Env->Running.Innermost(), Cache, Row, Field, Value.Raw);
			}
		}

		void RequireAllSet(const FCache* Cache, const FField& Field, const std::vector<uint32_t>& Rows)
		{
			for (const uint32_t Row : Rows)
			{
				if (Cache->States.at(Field.Slot).at(Row) == 3)
				{
					throw FError("method '" + Field.ComputeName + "' did not set '" + NameToText(Field.Name) + "' on " + Cache->ModelClass->NameText + "(" +
					             std::to_string(Cache->Ids.at(Row)) + ")");
				}
			}
		}

		// The method failed: these records are still out of date.
		void LeaveOutOfDate(FEnv* Env, FCache* Cache, const FField& Field, const std::vector<uint32_t>& Rows)
		{
			for (const uint32_t Row : Rows)
			{
				Cache->States.at(Field.Slot).at(Row) = 0;
				if (Field.Stored())
				{
					Env->Outdated.Add(Cache->ModelClass->Abi.index, Field.Slot, Cache->Ids.at(Row));
				}
			}
		}
	} // namespace

	void NoteNewLinks(FEnv* Env, const FModelClass* Model, uint32_t Slot, const std::vector<st_id>& Ids)
	{
		if (Model->bLinksRead && Model->Fields.at(Slot).LinkedModel != nullptr && !RequirePointed(Env).bDraft) // untested (without "!RequirePointed(Env).bDraft"): a form's records are never saved, so nothing is asked of what was noted
		{
			Env->InputsRead.NoteLinksChanged(Model->Abi.index, Ids);
		}
	}

	namespace
	{
		// The fields the method of `Field` sets beside it, held for their reader: those worked out for another are forgotten,
		// whole columns, before the method runs and sets them for this reader. Marked one cell at a time as it sets them, a
		// column would name one reader while some rows held another's values (395).
		void ForgetSiblingsOfAnotherReader(const FEnv* Env, const FModelClass* ModelClass, FCache* Cache, const FField& Field)
		{
			for (uint32_t Other = 0; (Field.Compute != 0U) && Other < ModelClass->Fields.size(); ++Other)
			{
				if (ModelClass->Fields.at(Other).Compute == Field.Compute && ModelClass->Fields.at(Other).HeldForItsReader())
				{
					ForgetValuesOfAnotherReader(Env, Cache, Other);
				}
			}
		}

		// The values of `Rows`, by the path of a related field, by adding up children, or by the field's method.
		void WorkOut(FEnv* Env, const FModelClass* ModelClass, FCache* Cache, const FField& Field, const std::vector<uint32_t>& Rows)
		{
			if (!Field.Related.empty())
			{ // a related field: read the value at the end of the path
				ReadAlongPaths(Env, Cache, Field, Rows);
			}
			else if (!Field.SumOf.empty())
			{
				AddUpChildren(Env, Cache, Field, Rows);
			}
			else
			{
				const FWatch Declared(Env, ModelClass, Field.Compute);
				RunMethod(Env, ModelClass, Field.Compute, RequirePointed(Env).Rows(Cache, Rows));
			}
			RequireAllSet(Cache, Field, Rows);
		}
	} // namespace

	// Works one computed field out for these records, by calling its method once for all of them.
	void Recompute(FEnv* Env, FModelClass* ModelClass, uint32_t Slot, const std::vector<st_id>& Ids)
	{
		const FField& Field = ModelClass->Fields.at(Slot);
		FCache* Cache = RequirePointed(Env).Cache(ModelClass);
		KeepWithInputs(Env, ModelClass, Field, Ids);
		const std::vector<uint32_t> Rows = BeginRows(Cache, Slot, Ids);
		if (Rows.empty())
		{
			return;
		}

		// A stored value is the same for everyone, so it is worked out with everything in reach
		// (Odoo's compute_sudo), and so is a related one (related_sudo). Others run as the caller.
		std::optional<FAsSystem> Framework;
		if (!Field.WorkedOutAsReader())
		{
			Framework.emplace(Env);
		}
		ForgetSiblingsOfAnotherReader(Env, ModelClass, Cache, Field); // as whom the method runs, the system's or the caller's
		NoteRecomputed(Env, ModelClass, Field, Ids);
		RequirePointed(Env).Running.Begin(ModelClass, Field.Compute, Slot, RequirePointed(Cache).HowManyAside());
		std::string Failed;
		uint32_t Kind = ST_ERROR_REFUSAL; // what the method failed with: a refusal, an access refusal, or a bug
		try
		{
			WorkOut(Env, ModelClass, Cache, Field, Rows);
		}
		catch (const std::exception& Exception)
		{
			Failed = Exception.what();
			if (Failed.empty())
			{
				Failed = "a compute method failed";
			}
			Kind = Detail::KindOf(&Exception);
		}
		const FRunningMethods::FAssigned Assigned = RequirePointed(Env).Running.End();
		if (!Failed.empty())
		{
			LeaveOutOfDate(Env, Cache, Field, Rows);
			Detail::Throw(Kind, Failed);
		}
		WriteComputed(Env);
		NoteInputs(Env, ModelClass, Field, Ids);
		for (const auto& [Column, Changed] : Assigned)
		{
			Invalidate(Env, ModelClass->Fields.at(Column).Watchers); // a link that was worked out: the lists it puts records in
			// A value that is not stored changes nothing by being worked out: what depends on it was put out of date with it. Done
			// again here, whoever reads one would look for all the records that depend on it, and keep them from everybody else.
			if (ModelClass->Fields.at(Column).Stored())
			{
				NoteNewLinks(Env, ModelClass, Column, Changed);
				MarkDependentsOutOfDate(Env, ModelClass, {Column}, Changed, EWhen::After);
			}
		}
	}

} // namespace Strata::Core
