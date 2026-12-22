// The methods a model's fields name (what works them out, gives their default, words a search on them), and
// what each computed field is worked out from: which changes anywhere mean it has to be worked out again.
#include "basics/Text.h"
#include "models/RegistryParts.h"

#include <functional>

namespace Strata::Core
{

	uint32_t MethodFor(const FModelClass& Model, const std::string& Named, std::initializer_list<uint64_t> Signatures, const std::string& Where, const char* Shape)
	{
		const uint32_t Id = MethodFind(MakePermanentName(Named));
		if (!Model.Chains.Has(Id)) // a name that is no method has the number 0, whose chain is empty
		{
			throw FError(Where + " method '" + Named + "', which model '" + Model.NameText + "' does not have");
		}
		if (std::find(Signatures.begin(), Signatures.end(), MethodSig(Id)) == Signatures.end())
		{
			throw FError(Where + " method '" + Named + "', which has to " + Shape);
		}
		return Id;
	}

	namespace
	{

		// The names a field had before are no field's any more.
		void CheckFormerNames(const FModelClass& Model, const FField& Field)
		{
			for (const std::string& Former : Field.Formerly)
			{
				if (Model.Find(MakePermanentName(Former)) >= 0 || !Field.Stored())
				{
					throw FError(WhereOf(Model, Field) + " says it was called '" + Former + "': that has to be a name no field has any more, and this a field with one value that is stored");
				}
			}
		}

		// The method that gives a field its default takes nothing; what it gives is checked when it is called.
		void FindDefaultMethod(const FModelClass& Model, FField& Field)
		{
			const std::string Where = WhereOf(Model, Field);
			Field.DefaultMethodId = MethodFind(MakePermanentName(Field.DefaultMethod));
			if (!Model.Chains.Has(Field.DefaultMethodId))
			{
				throw FError(Where + " takes its default from method '" + Field.DefaultMethod + "', which model '" + Model.NameText + "' does not have");
			}
			if (MethodSig(Field.DefaultMethodId) >> 4 != 0)
			{
				throw FError(Where + " takes its default from method '" + Field.DefaultMethod + "', which has to take no arguments");
			}
			if (Field.Computed() || IsMany(Field.Type))
			{
				throw FError(Where + " cannot have a default: it is computed or lists records");
			}
		}

		// The numbers of the methods a field of this model names, each with the shape its work asks for.
		void FindMethods(const FModelClass& Model, FField& Field)
		{
			const std::string Where = WhereOf(Model, Field);
			if (!Field.SearchMethod.empty())
			{
				if (!Field.Computed() || Field.Stored())
				{
					throw FError(Where + " is searched by method '" + Field.SearchMethod + "': only a computed field that is not stored is");
				}
				Field.SearchMethodId = MethodFor(Model, Field.SearchMethod, {Detail::Signature<FValue, int64_t, FValue>()}, Where + " is searched by", "take a comparison and a value (int64_t, FValue) and give conditions as an FValue");
			}
			if (!Field.GroupExpand.empty())
			{
				if (Field.Type != ST_F_MANY2ONE)
				{
					throw FError(Where + " takes a board's columns from method '" + Field.GroupExpand + "': only a link to one record does");
				}
				Field.GroupExpandId = MethodFor(Model, Field.GroupExpand, {Detail::Signature<FRecordset, FDomain>()}, Where + " takes a board's columns from", "take conditions and give records");
			}
			if (!Field.DefaultMethod.empty())
			{
				FindDefaultMethod(Model, Field);
			}
			if (!Field.ComputeName.empty())
			{
				Field.Compute = MethodFor(Model, Field.ComputeName, {Detail::Signature<void>()}, Where + " is computed by", "be declared as TMethod<void()>");
			}
			if (!Field.InverseName.empty())
			{
				Field.InverseId = MethodFor(Model, Field.InverseName, {Detail::Signature<void>()}, Where + " is set through", "take and return nothing");
			}
		}

		using FFieldAt = std::pair<FModelClass*, uint32_t>; // a field: its model and its place there

		// What a developer is told to write instead of a stored compute over others' records.
		std::string TotalInstead(const std::string& Path)
		{
			const size_t DotAt = Path.find('.');
			if (DotAt == std::string::npos)
			{
				return "CountOf(\"" + Path + "\")";
			}
			return Path.find('.', DotAt + 1) == std::string::npos ? "SumOf(\"" + Path.substr(0, DotAt) + "\", \"" + Path.substr(DotAt + 1) + "\")" : "SumOf() or CountOf() on a list of this model";
		}

		// A stored value worked out from records other people change at the same time (a customer's orders) makes every
		// change to one of them rewrite this record, and whoever changes another waits for it: on a busy database, all
		// of them in a line. So a stored compute reads through lists only to the record's own parts, children deleted
		// with it (an order's lines). A total of others is SumOf() or CountOf(), worked out when read. Gives what is wrong
		// with such a field, "" when nothing is.
		std::string StoredOverOthers(const FModelClass& Model, const FField& Field, const std::string& Path, const std::vector<FFieldAt>& Steps)
		{
			if (!Field.Stored())
			{
				return "";
			}
			for (const auto& [Through, Slot] : Steps)
			{
				const FField& Step = Through->Fields[Slot];
				// A many2many the path ends on is the record's own links (Odoo's sale line over its taxes); through one, each
				// record linked from many would be rewritten with every change.
				const bool bOwnLinks = Step.Type == ST_F_MANY2MANY && &Through->Fields[Slot] == &Steps.back().first->Fields[Steps.back().second];
				if (!IsMany(Step.Type) || bOwnLinks)
				{
					continue;
				}
				const bool bParts = Step.Type == ST_F_ONE2MANY && Step.LinkedModel->Fields[static_cast<size_t>(Step.LinkedModel->Find(Step.Inverse))].Ondelete == ST_OD_CASCADE;
				if (!bParts)
				{
					return WhereOf(Model, Field) + " is stored and worked out from '" + Path + "', but " + NameToText(Step.Comodel) + " records are not parts of " + Through->NameText +
					       " (deleting it does not delete them): every change to one of them would rewrite it, and whoever changes another would wait. Declare a total that is worked out when read, " +
					       TotalInstead(Path) + ", or leave out Store().";
				}
			}
			return "";
		}

		// Interface 17 was the first to refuse such a field. An app built before it, as Strata's own example was, runs as
		// it did (docs/WRITING-APPS.md, "What stays as it is"), and the administrator is warned. Gives the first such app that
		// declares the field; null when all of them could know better.
		// review: one older app among those declaring the field is enough, also where a newer one changed it
		const FAppDef* BuiltBeforeRefusal(const FRegistry& Registry, const FField& Field)
		{
			constexpr uint32_t FirstToRefuse = 17;
			const std::vector<const FAppDef*>& Apps = Registry.AllApps();
			const auto Found = std::find_if(Apps.begin(), Apps.end(), [&](const FAppDef* App)
			{ return App->BuiltFor < FirstToRefuse && std::find(Field.Apps.begin(), Field.Apps.end(), App->Name) != Field.Apps.end(); });
			return Found == Apps.end() ? nullptr : *Found;
		}

		// A total of children (SumOf, CountOf) reads a list made by the children's link back, and adds up a number kept in the
		// database: the database adds it up.
		void CheckTotal(const FModelClass& Model, const FField& Field, const std::vector<FFieldAt>& Steps)
		{
			const FField& List = Steps.front().first->Fields[Steps.front().second];
			if (List.Type != ST_F_ONE2MANY)
			{
				throw FError(WhereOf(Model, Field) + " adds up '" + NameToText(List.Name) + "', which is not a list of children (One2many)");
			}
			const FField& Number = Steps.back().first->Fields[Steps.back().second];
			const bool bNumber = Number.Type == ST_F_FLOAT || Number.Type == ST_F_MONETARY || Number.Type == ST_F_INT;
			if (Field.SumOf.size() == 2 && (!bNumber || !Number.Stored()))
			{
				throw FError(WhereOf(Model, Field) + " adds up '" + NameToText(Number.Name) + "', which is not a number kept in the database");
			}
		}

		// What the compute methods of a model may read: the fields that those they work out depend on.
		using FMayRead = std::map<uint32_t, std::set<FFieldAt>>;

		// The fields a path goes through. One that is kept on a delegated parent is reached through the link to
		// that parent first. `MayRead` takes them, and what they are reached by.
		std::vector<FFieldAt> StepsOf(const FRegistry& Registry, FModelClass* Model, const std::string& Path, const std::string& Where, std::set<FFieldAt>& MayRead)
		{
			std::vector<FFieldAt> Steps;
			const std::vector<std::string> Names = Split(Path, '.');
			FModelClass* CurrentModel = Model;
			for (size_t Index = 0;; ++Index)
			{
				const st_name Name = MakePermanentName(Names[Index]);
				int FieldPosition = CurrentModel->Find(Name);
				if (FieldPosition < 0)
				{
					throw FError(Where + " depends on '" + Path + "', but model '" + CurrentModel->NameText + "' has no field '" + Names[Index] + "'");
				}
				MayRead.emplace(CurrentModel, static_cast<uint32_t>(FieldPosition));
				while (CurrentModel->Fields[static_cast<size_t>(FieldPosition)].bInherited)
				{
					const FField& Other = CurrentModel->Fields[static_cast<size_t>(FieldPosition)];
					Steps.emplace_back(CurrentModel, static_cast<uint32_t>(CurrentModel->Find(Other.ViaLink)));
					CurrentModel = Registry.Get(Other.ParentModel);
					FieldPosition = CurrentModel->Find(Name);
				}
				MayRead.insert(Steps.begin(), Steps.end());
				const FField& Other = CurrentModel->Fields[static_cast<size_t>(FieldPosition)];
				Steps.emplace_back(CurrentModel, Other.Slot);
				MayRead.insert(Steps.back());
				if (Other.Type == ST_F_ONE2MANY)
				{ // and the way back, which the list is made from
					MayRead.emplace(Other.LinkedModel, static_cast<uint32_t>(Other.LinkedModel->Find(Other.Inverse)));
				}
				if (Index + 1 == Names.size())
				{
					return Steps;
				}
				const std::string Link = "'" + CurrentModel->NameText + "." + Names[Index] + "'";
				if (Other.Type != ST_F_MANY2ONE && !IsMany(Other.Type))
				{
					throw FError(Where + " depends on '" + Path + "', but " + Link + " does not refer to other records");
				}
				if (Other.Type == ST_F_MANY2ONE && !Other.Stored())
				{
					throw FError(Where + " depends on '" + Path + "', which goes through " + Link + "; that link is not stored, so changes behind it cannot be followed");
				}
				CurrentModel = Registry.Get(Other.Comodel);
				if (!CurrentModel) // untested (always so): a link to a model no app defines is refused before, where links are set up
				{
					throw FError(Where + " depends on '" + Path + "', but " + Link + " refers to a model that no installed app defines");
				}
			}
		}

		void NoteTrigger(std::vector<FField::FTrigger>& List, FField::FTrigger Trigger)
		{
			for (FField::FTrigger& Existing : List)
			{
				if (Existing.Target == Trigger.Target && Existing.Slot == Trigger.Slot && Existing.Path == Trigger.Path) // untested: a trigger noted twice only has the field worked out twice
				{
					Existing.bBoth = Existing.bBoth || Trigger.bBoth; // untested: as above, the two then do what this one does
					return;
				}
			}
			List.push_back(std::move(Trigger));
		}

		// Leaves a note on each field of a path: when it changes, the field `Of` is worked out again.
		void NotePath(const FFieldAt& Of, const std::vector<FFieldAt>& Steps)
		{
			std::string Before; // the path up to, not including, the step in hand
			for (const auto& [On, At] : Steps)
			{
				FField& Other = On->Fields[At];
				const std::string Through = Before.empty() ? NameToText(Other.Name) : Before + "." + NameToText(Other.Name);
				if (Other.Type == ST_F_ONE2MANY)
				{ // the list changes when a record on the other side is pointed here or away
					NoteTrigger(Other.LinkedModel->Fields[static_cast<size_t>(Other.LinkedModel->Find(Other.Inverse))].Triggers, {Of.first, Of.second, Through, true});
				}
				else
				{
					NoteTrigger(Other.Triggers, {Of.first, Of.second, Before, false});
				}
				if (Other.Type == ST_F_MANY2MANY)
				{ // the same links can be changed from the other side, or go with a deleted record
					for (const auto& [Facing, FacingSlot] : Other.Mirrors)
					{
						NoteTrigger(Facing->Fields[FacingSlot].Triggers, {Of.first, Of.second, Through, true});
					}
					NoteTrigger(Other.LinkedModel->GoneTriggers, {Of.first, Of.second, Through, true});
				}
				Before = Through;
			}
		}

		// Marks, for each compute method of a model, the fields it has no business reading: those of the models it
		// reads from that none of its fields says it depends on. A value worked out from one of them would be
		// wrong once that one changes, and nothing would say so.
		void MarkUndeclared(FModelClass* Model, const FMayRead& MayRead)
		{
			for (const auto& [Method, Declared] : MayRead)
			{
				std::set<FModelClass*> Reached{Model};
				for (const FFieldAt& Read : Declared)
				{
					Reached.insert(Read.first);
				}
				auto& Lists = Model->Undeclared[Method];
				for (FModelClass* From : Reached)
				{
					std::vector<uint8_t> Marks(From->Fields.size(), 1);
					for (const FField& Field : From->Fields)
					{
						const bool bItsOwn = From == Model && Field.Compute == Method;
						if (bItsOwn || From->IsKeptByHost(static_cast<int>(Field.Slot)) || Declared.count({From, Field.Slot}))
						{
							Marks[Field.Slot] = 0;
						}
					}
					Lists.emplace_back(From, std::move(Marks));
				}
			}
		}

		// Refuses a computed field that, through what it reads, is worked out from itself.
		void RefuseCircles(const std::map<FFieldAt, std::vector<FFieldAt>>& Uses)
		{
			std::map<FFieldAt, int> Seen; // 1 = being looked at, 2 = fine
			const std::function<void(const FFieldAt&)> Visit = [&](const FFieldAt& Key)
			{
				int& State = Seen[Key];
				if (State == 1)
				{
					throw FError("computed field '" + Key.first->NameText + "." + NameToText(Key.first->Fields[Key.second].Name) + "' depends on itself, directly or through other computed fields");
				}
				if (State == 0) // untested (always so): a field looked at before is then looked at again
				{
					State = 1;
					const auto [First, End] = Uses.equal_range(Key); // none, or the fields it reads
					for (auto Reads = First; Reads != End; ++Reads)
					{
						for (const FFieldAt& Read : Reads->second)
						{
							Visit(Read);
						}
					}
				}
				State = 2;
			};
			for (const auto& [Key, Reads] : Uses)
			{
				Visit(Key);
			}
		}

	} // namespace

	std::unordered_map<st_name, FField::FTargets> SetupComputed(const FRegistry& Registry, std::vector<FAppWarning>& Warnings)
	{
		std::unordered_map<st_name, FField::FTargets> ContextDependents;
		std::map<FFieldAt, std::vector<FFieldAt>> Uses; // a computed field -> the computed fields it reads
		for (auto& Up : Registry.AllModels())
		{
			FModelClass* Model = Up.get();
			FMayRead MayRead;
			for (uint32_t Slot = 0; !Model->bAbstract && Slot < Model->Fields.size(); ++Slot)
			{
				FField& Field = Model->Fields[Slot];
				if (Field.bInherited)
				{
					continue;
				}
				CheckFormerNames(*Model, Field);
				FindMethods(*Model, Field);
				if (!Field.Computed())
				{
					continue;
				}
				Model->ComputedSlots.push_back(Slot);
				for (const st_name Key : Field.ContextKeys)
				{
					ContextDependents[Key].emplace_back(Model, Slot);
				}
				std::set<FFieldAt>& Reads = MayRead[Field.Compute];
				for (const std::string& Path : Field.Depends)
				{
					const std::vector<FFieldAt> Steps = StepsOf(Registry, Model, Path, WhereOf(*Model, Field), Reads);
					if (const std::string Wrong = StoredOverOthers(*Model, Field, Path, Steps); !Wrong.empty())
					{
						const FAppDef* const Older = BuiltBeforeRefusal(Registry, Field);
						if (!Older)
						{
							throw FError(Wrong);
						}
						Warnings.push_back({Older->Name, Wrong});
					}
					if (!Field.SumOf.empty())
					{
						CheckTotal(*Model, Field, Steps);
					}
					NotePath({Model, Slot}, Steps);
					std::copy_if(Steps.begin(), Steps.end(), std::back_inserter(Uses[{Model, Slot}]), [](const FFieldAt& Step)
					{ return Step.first->Fields[Step.second].Computed(); });
				}
			}
			MarkUndeclared(Model, MayRead);
		}
		RefuseCircles(Uses);
		for (auto& Up : Registry.AllModels())
		{
			Up->bReacts = !Up->GoneTriggers.empty() || std::any_of(Up->Fields.begin(), Up->Fields.end(), [](const FField& Field)
			{ return !Field.Triggers.empty(); }); // untested (always so): a model nothing follows is then looked through for nothing
		}
		return ContextDependents;
	}

} // namespace Strata::Core
