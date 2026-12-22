// Computed fields: which values a change makes stale, working them out again, storing them.
//
// A computed field is worked out by a method of its model. When a field it depends on changes, the records
// affected are found by following the path backwards, and their value is marked out of date. A value that is
// not stored is then worked out when it is next read; a stored one at the latest before a search or a
// commit, a whole batch of records at a time.
#include "records/Environment.h"

#include "access/Access.h"

#include "records/EnvParts.h"

#include <algorithm>
#include <map>
#include <optional>
#include <set>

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
			FTogether Together{{&Records}, {Model->Fields[First->first.second].Column}};
			for (auto Other = std::next(First); Other != All.end() && Other->first.first == First->first.first; ++Other)
			{
				++At;
				const bool bSame = !Sent[At] && Other->second.size() == Records.size() &&
				                   std::equal(Other->second.begin(), Other->second.end(), Records.begin(), [](const auto& Left, const auto& Right)
				{ return Left.first == Right.first; });
				if (bSame)
				{
					Sent[At] = true;
					Together.Values.push_back(&Other->second);
					Together.Columns.push_back(Model->Fields[Other->first.second].Column);
				}
			}
			return Together;
		}

		// Stores them: a row for each record, a column for each field.
		void StoreTogether(FEnv* Env, const FModelClass* Model, const FTogether& Together)
		{
			const size_t Count = Together.Values[0]->size();
			std::vector<st_id> Ids;
			std::vector<std::vector<FVal>> Rows;
			Ids.reserve(Count);
			Rows.reserve(Count);
			std::vector<FWaitingValues::FByRecord::const_iterator> Cursors;
			for (const FWaitingValues::FByRecord* Values : Together.Values)
			{
				Cursors.push_back(Values->begin());
			}
			for (size_t Row = 0; Row < Count; ++Row)
			{
				Ids.push_back(Cursors[0]->first);
				std::vector<FVal> Line;
				Line.reserve(Cursors.size());
				for (auto& Cursor : Cursors)
				{
					Line.push_back(Cursor->second);
					++Cursor;
				}
				Rows.push_back(std::move(Line));
			}
			Env->StoreToChange(Model, Ids).UpdateRows(Model->Table, Together.Columns, Ids, Rows);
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
			if (!Sent[At])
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
	void MarkDependentsOutOfDate(FEnv* Env, FModelClass* Model, const std::vector<uint32_t>& Slots, const std::vector<st_id>& Ids, EWhen When)
	{
		if (!Model->bReacts || Ids.empty())
		{
			return;
		}
		std::vector<const FField::FTrigger*> List;
		auto Add = [&](const FField::FTrigger& Trigger)
		{
			if (When == EWhen::Before && !Trigger.bBoth)
			{
				return;
			}
			for (const FField::FTrigger* Candidate : List)
			{
				if (Candidate->Target == Trigger.Target && Candidate->Slot == Trigger.Slot && Candidate->Path == Trigger.Path)
				{
					return;
				}
			}
			List.push_back(&Trigger);
		};
		for (uint32_t Slot : Slots)
		{
			for (const FField::FTrigger& Trigger : Model->Fields[Slot].Triggers)
			{
				Add(Trigger);
			}
		}
		if (When == EWhen::Gone)
		{
			for (const FField::FTrigger& Trigger : Model->GoneTriggers)
			{
				Add(Trigger);
			}
		}
		for (const FField::FTrigger* Trigger : List)
		{
			if (Trigger->Path.empty())
			{
				MarkOutOfDate(Env, Trigger->Target, Trigger->Slot, Ids);
				continue;
			}
			WriteComputed(Env); // the search below must see what was worked out so far
			st_value Value{};
			Value.type = ST_IDS;
			Value.len = static_cast<uint32_t>(Ids.size());
			Value.u.ids = Ids.data();
			// access: none, the framework finds every record whose stored value depends on the change, also ones the user cannot see
			MarkOutOfDate(Env, Trigger->Target, Trigger->Slot, Env->Store().Search(Trigger->Target->Table, {SearchTerm(Trigger->Target, Trigger->Path, ST_IN, Value)}, {}));
		}
	}

	void MarkOutOfDate(FEnv* Env, FModelClass* ModelClass, uint32_t Slot, const std::vector<st_id>& Ids)
	{
		if (Ids.empty())
		{
			return;
		}
		const FField& Field = ModelClass->Fields[Slot];
		FCache* Cache = Env->Caches.Find(ModelClass);
		Invalidate(Env, Field.Watchers); // a link about to be worked out again: the lists it puts records in are read again, after it
		std::vector<st_id> News;
		const std::set<st_id>* const Given = Env->Given.Find(ModelClass->Abi.index, Slot);
		for (st_id Id : Ids)
		{
			if (Given && Given->count(Id))
			{
				continue;
			}
			if (Cache)
			{
				auto FoundEntry = Cache->RowOf.find(Id);
				if (FoundEntry != Cache->RowOf.end())
				{
					uint8_t& State = Cache->States[Slot][FoundEntry->second];
					if (State == 3)
					{
						continue; // it is being worked out right now
					}
					State = 0;
				}
			}
			News.push_back(Id);
		}
		if (Field.Stored())
		{
			News = Env->Outdated.Add(ModelClass->Abi.index, Slot, News);
		}
		MarkDependentsOutOfDate(Env, ModelClass, {Slot}, News, EWhen::After); // and so is whatever is computed from this field
	}

	// The fields, by the cache they are in, that `Method` of `Model` reads without saying that it depends on them.
	static FRunningMethods::FMarks UndeclaredBy(FEnv* Env, const FModelClass* Model, uint32_t Method)
	{
		FRunningMethods::FMarks Marks;
		for (const auto& [From, Undeclared] : Model->Undeclared.at(Method))
		{
			Marks.emplace_back(Env->Cache(From), Undeclared.data());
		}
		return Marks;
	}

	FWatch::FWatch(FEnv* Env, const FModelClass* Model, uint32_t Method)
		: Running(Env->Running), Before(Running.Refuse(Model ? UndeclaredBy(Env, Model, Method) : FRunningMethods::FMarks()))
	{
	}
	FWatch::~FWatch()
	{
		Running.Refuse(std::move(Before));
	}

	void RequireDeclared(const FEnv* Env, const FCache* Cache, uint32_t Slot)
	{
		if (!Cache->Abi.undeclared || !Cache->Abi.undeclared[Slot])
		{
			return;
		}
		const FRunningMethods::FRun& Running = Env->Running.Innermost();
		const FField& Field = Running.ModelClass->Fields[Running.Slot];
		throw FFault("method '" + Field.ComputeName + "' of '" + Running.ModelClass->NameText + "' reads '" + Cache->ModelClass->NameText + "." + NameToText(Cache->ModelClass->Fields[Slot].Name) + "', which '" + NameToText(Field.Name) +
		             "' does not say it depends on: its value would be wrong once that one changes. Name it in Depends()");
	}

	void RunMethod(FEnv* Env, const FModelClass* Model, uint32_t Method, st_rs Records)
	{
		st_call Call{Env->Raw(), Records, &Model->Chains.Of(Method), 0, Method};
		reinterpret_cast<Detail::TRawFn<void>>(Call.chain->fns[0])(&Call);
		if (Env->Abi.error)
		{
			Env->Rethrow();
		}
	}

	st_value ReadCell(FEnv* Env, FCache* Cache, uint32_t Row, uint32_t Slot)
	{
		st_value Value{};
		if (!CellGet(Env, Cache, Row, Slot, &Value))
		{
			Env->Rethrow(); // untested: the error stays with the environment, and whatever comes next throws it
		}
		return Value;
	}

	void NoteChange(FEnv* Env, const FModelClass* Model, const FField& Field, st_id Id, FVal Before)
	{
		// A record on its way out changes as its parts go before it: that is told to nobody.
		if (!Env->bDraft && !Env->Deleting.count({Model->Abi.index, Id}))
		{
			Env->Changes.Note(Model->Abi.index, Field.Slot, Id, std::move(Before));
		}
	}

	namespace
	{

		// The records of these changes on which one of the fields `Watch` names is no longer what it was, and which the method
		// at `Place` was not told of already, before another one refused (317).
		std::vector<uint32_t> ReallyChanged(FEnv* Env, FCache* Cache, const FModelClass::FCheck& Watch, uint32_t Place, const FFollowedChanges::FBefore& Changes)
		{
			std::set<st_id> Ids;
			const FAsSystem Framework(Env);
			for (const uint32_t Slot : Watch.Slots)
			{
				const auto Found = Changes.find({Cache->ModelClass->Abi.index, Slot});
				if (Found == Changes.end())
				{
					continue;
				}
				for (const auto& [Id, Before] : Found->second)
				{
					if (!Env->Changes.WasTold(Cache->ModelClass->Abi.index, Place, Id) && Compare(FVal::From(ReadCell(Env, Cache, Cache->Row(Id), Slot)), Before) != 0)
					{
						Ids.insert(Id);
					}
				}
			}
			std::vector<uint32_t> Rows;
			for (const st_id Id : Ids)
			{
				Rows.push_back(Cache->Row(Id));
			}
			return Rows;
		}

	} // namespace

	// Tells the methods that follow these changes, then of what the methods changed in turn.
	static void TellMethods(FEnv* Env, const FFollowedChanges::FBefore& Changes)
	{
		const FWatch Everything(Env);
		FFollowedChanges::FTelling Telling(Env->Changes);
		const FModelClass* Last = nullptr;
		for (const auto& [Key, Records] : Changes)
		{
			const FModelClass* Model = Env->ModelRegistry->ModelAt(Key.first);
			if (Model == Last)
			{
				continue; // its fields come one after another: they were all seen to with the first
			}
			Last = Model;
			FCache* Cache = Env->Cache(Env->ModelRegistry->ModelAt(Key.first));
			for (uint32_t Place = 0; Place < Model->AfterChanges.size(); ++Place)
			{
				const FModelClass::FCheck& Watch = Model->AfterChanges[Place];
				const std::vector<uint32_t> Rows = ReallyChanged(Env, Cache, Watch, Place, Changes);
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
				for (const uint32_t Row : Rows)
				{
					Ids.push_back(Cache->Ids[Row]);
				}
				Env->Changes.NoteTold(Model->Abi.index, Place, Ids, true);
				try
				{
					RunMethod(Env, Model, Watch.Method, Env->Rows(Cache, Rows));
				}
				catch (...)
				{ // it refused them: it is told of them again
					Env->Changes.NoteTold(Model->Abi.index, Place, Ids, false);
					throw;
				}
			}
		}
		Flush(Env); // what they changed in turn: told of while this telling still counts as one
	}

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
		const std::string Name = NameToText(Model->Fields[Slot].Name);
		for (const uint32_t Computed : Model->ComputedSlots)
		{
			const std::vector<std::string>& Paths = Model->Fields[Computed].Depends;
			if (std::any_of(Paths.begin(), Paths.end(), [&](const std::string& Path)
			{ return Path.substr(0, Path.find('.')) == Name; }))
			{
				MarkOutOfDate(Env, Model, Computed, {Id});
			}
		}
	}

	// A compute method sets a value.
	void Assign(FEnv* Env, FRunningMethods::FRun& Method, FCache* Cache, uint32_t Row, const FField& Field, const st_value& Raw)
	{
		FModelClass* Model = Cache->ModelClass;
		const st_id Id = Cache->Ids[Row];
		if (IsMany(Field.Type))
		{ // a list of records that the method gives
			if (Raw.type != ST_IDS && Raw.type != ST_NULL)
			{
				throw FError("field '" + Model->NameText + "." + NameToText(Field.Name) + "' expects a list of records");
			}
			SetList(Cache, Row, Field.Slot, Raw.type == ST_IDS ? DistinctIds(Raw) : std::vector<st_id>());
			Method.Assigned[Field.Slot].push_back(Id);
			return;
		}
		FVal Value = Checked(Model, Field, Raw);
		if (Field.Stored())
		{
			RequireValue(Env, Model, Field, Value);
		}
		Cache->Set(Row, Field.Slot, Value);
		if (Field.Stored())
		{
			Env->Computed.Add(Model->Abi.index, Field.Slot, Id, std::move(Value));
			Env->Outdated.Remove(Model->Abi.index, Field.Slot, Id);
		}
		Method.Assigned[Field.Slot].push_back(Id);
	}

	// Before a compute method runs: what the followed ones of the stored fields it sets held until now.
	static void NoteRecomputed(FEnv* Env, const FModelClass* Model, const FField& Computed, const std::vector<st_id>& Ids)
	{
		if (Model->AfterChanges.empty())
		{
			return;
		}
		std::vector<const FField*> Followed;
		std::vector<std::string> Columns;
		for (const FField& Field : Model->Fields)
		{
			// untested (without "Field.Compute == Computed.Compute"): one that does not change is found to be what it was
			if (Field.bFollowed && Field.Compute == Computed.Compute) // untested (without "Field.bFollowed"): noted for nobody, it only takes time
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
		std::vector<std::vector<FVal>> Rows = Env->Store().Read(Model->Table, Ids, Columns);
		for (size_t Index = 0; Index < Ids.size(); ++Index)
		{
			for (size_t Column = 0; Column < Rows[Index].size(); ++Column)
			{
				NoteChange(Env, Model, *Followed[Column], Ids[Index], std::move(Rows[Index][Column]));
			}
		}
	}
	// The parts of working a field out (Recompute). While that goes on a value's state is 3: it reads as empty.
	namespace
	{
		std::vector<uint32_t> BeginRows(FCache* Cache, uint32_t Slot, const std::vector<st_id>& Ids)
		{
			std::vector<uint32_t> Rows;
			for (const st_id Id : Ids)
			{
				const uint32_t Row = Cache->Row(Id);
				if (!Cache->Gone[Row] && Cache->States[Slot][Row] != 3)
				{
					Cache->States[Slot][Row] = 3; // reads as empty until the method sets it
					Rows.push_back(Row);
				}
			}
			return Rows;
		}

		// Related fields: each record's value is the one at the end of the path.
		void ReadAlongPaths(FEnv* Env, FCache* Cache, const FField& Field, const std::vector<uint32_t>& Rows)
		{
			for (const uint32_t Row : Rows)
			{
				FCache* At = Cache;
				uint32_t AtRow = Row;
				st_value Value{};
				for (size_t Index = 0; Index < Field.Related.size(); ++Index)
				{
					const FField& Other = At->ModelClass->Fields[static_cast<size_t>(At->ModelClass->Find(Field.Related[Index]))];
					if (!CellGet(Env, At, AtRow, Other.Slot, &Value))
					{
						Env->Rethrow();
					}
					if (Index + 1 == Field.Related.size() || Value.type == ST_NULL)
					{
						break;
					}
					At = Env->Cache(Env->ModelRegistry->Get(Other.Comodel));
					AtRow = At->Row(Value.u.i);
				}
				Assign(Env, Env->Running.Innermost(), Cache, Row, Field, Value);
			}
		}

		// A total of children (SumOf, CountOf): the database adds up, for all these records in one statement, the children
		// the caller may see, so that nobody learns of one they are not shown.
		void AddUpChildren(FEnv* Env, FCache* Cache, const FField& Field, const std::vector<uint32_t>& Rows)
		{
			const FModelClass* Model = Cache->ModelClass;
			const FField& List = Model->Fields[static_cast<size_t>(Model->Find(Field.SumOf[0]))];
			std::vector<st_id> Ids;
			for (const uint32_t Row : Rows)
			{
				Ids.push_back(Cache->Ids[Row]);
			}
			const std::string Link = NameToText(List.Inverse), Total = Field.SumOf.size() == 2 ? NameToText(Field.SumOf[1]) + ":sum" : "__count";
			std::map<st_id, FValue> Totals;
			const FField* Number = Field.SumOf.size() == 2 ? &List.LinkedModel->Fields[static_cast<size_t>(List.LinkedModel->Find(Field.SumOf[1]))] : nullptr;
			// Children the reader may not read at all, or whose number they are not shown, are not told of: nothing is added.
			if (IsOperationAllowed(Env, List.LinkedModel, ST_PERM_READ) && (!Number || FieldShown(Env, List.LinkedModel, *Number)))
			{
				for (const std::vector<FValue>& Group : ModelOf(Env, List.LinkedModel->Name).ReadGroup(FDomain{{Link, ST_IN, FValue::Ids(Ids)}}, {Link}, {Total}))
				{
					Totals[static_cast<st_id>(Group[0].AsInt())] = Group[1];
				}
			}
			for (const uint32_t Row : Rows)
			{
				const auto Found = Totals.find(Cache->Ids[Row]);
				const bool bNone = Found == Totals.end(); // a sum of nothing but empty numbers is null, read as 0 below
				const FValue Value = Field.Type == ST_F_INT ? FValue(bNone ? int64_t(0) : Found->second.AsInt()) : FValue(bNone ? 0.0 : Found->second.AsFloat());
				Assign(Env, Env->Running.Innermost(), Cache, Row, Field, Value.Raw);
			}
		}

		void RequireAllSet(const FCache* Cache, const FField& Field, const std::vector<uint32_t>& Rows)
		{
			for (const uint32_t Row : Rows)
			{
				if (Cache->States[Field.Slot][Row] == 3)
				{
					throw FError("method '" + Field.ComputeName + "' did not set '" + NameToText(Field.Name) + "' on " + Cache->ModelClass->NameText + "(" +
					             std::to_string(Cache->Ids[Row]) + ")");
				}
			}
		}

		// The method failed: these records are still out of date.
		void LeaveOutOfDate(FEnv* Env, FCache* Cache, const FField& Field, const std::vector<uint32_t>& Rows)
		{
			for (const uint32_t Row : Rows)
			{
				Cache->States[Field.Slot][Row] = 0;
				if (Field.Stored())
				{
					Env->Outdated.Add(Cache->ModelClass->Abi.index, Field.Slot, Cache->Ids[Row]);
				}
			}
		}
	} // namespace

	// The fields the method of `Field` sets beside it, held for their reader: those worked out for another are forgotten,
	// whole columns, before the method runs and sets them for this reader. Marked one cell at a time as it sets them, a
	// column would name one reader while some rows held another's values (395).
	static void ForgetSiblingsOfAnotherReader(FEnv* Env, const FModelClass* ModelClass, FCache* Cache, const FField& Field)
	{
		for (uint32_t Other = 0; Field.Compute && Other < ModelClass->Fields.size(); ++Other)
		{
			if (ModelClass->Fields[Other].Compute == Field.Compute && ModelClass->Fields[Other].HeldForItsReader())
			{
				ForgetValuesOfAnotherReader(Env, Cache, Other);
			}
		}
	}

	// The values of `Rows`, by the path of a related field, by adding up children, or by the field's method.
	static void WorkOut(FEnv* Env, FModelClass* ModelClass, FCache* Cache, const FField& Field, const std::vector<uint32_t>& Rows)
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
			RunMethod(Env, ModelClass, Field.Compute, Env->Rows(Cache, Rows));
		}
		RequireAllSet(Cache, Field, Rows);
	}

	// Works one computed field out for these records, by calling its method once for all of them.
	void Recompute(FEnv* Env, FModelClass* ModelClass, uint32_t Slot, const std::vector<st_id>& Ids)
	{
		const FField& Field = ModelClass->Fields[Slot];
		FCache* Cache = Env->Cache(ModelClass);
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
		Env->Running.Begin(ModelClass, Field.Compute, Slot);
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
		const FRunningMethods::FAssigned Assigned = Env->Running.End();
		if (!Failed.empty())
		{
			LeaveOutOfDate(Env, Cache, Field, Rows);
			Detail::Throw(Kind, Failed);
		}
		WriteComputed(Env);
		for (const auto& [Column, Changed] : Assigned)
		{
			Invalidate(Env, ModelClass->Fields[Column].Watchers); // a link that was worked out: the lists it puts records in
			MarkDependentsOutOfDate(Env, ModelClass, {Column}, Changed, EWhen::After);
		}
	}

} // namespace Strata::Core
