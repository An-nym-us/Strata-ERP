// The methods a model's fields name (what works them out, gives their default, words a search on them), and
// what each computed field is worked out from: which changes anywhere mean it has to be worked out again.
#include "basics/Text.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "models/RegistryParts.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata::Core
{

	uint32_t MethodFor(const FModelClass& Model, const std::string& Named, std::initializer_list<uint64_t> Signatures, const std::string& Where, const char* Shape)
	{
		const uint32_t Id = MethodFind(MakePermanentName(Named));
		if (!Model.Chains.Has(Id)) // a name that is no method has the number 0, whose chain is empty
		{
			throw FError(Where + " method '" + Named + "', which model '" + Model.NameText + "' does not have");
		}
		if (std::ranges::find(Signatures, MethodSig(Id)) == Signatures.end())
		{
			throw FError(Where + " method '" + Named + "', which has to " + Shape);
		}
		return Id;
	}

	namespace
	{

		// A name the model keeps to code but no method has would leave the method that was meant open to everybody.
		void CheckCodeMethods(const FModelClass& Model)
		{
			for (const st_name Method : Model.CodeMethods)
			{
				if (!Model.Chains.Has(MethodFind(Method)))
				{
					throw FError("model '" + Model.NameText + "' keeps method '" + NameToText(Method) + "' to code, but has no such method");
				}
			}
		}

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
			if (MethodSig(Field.DefaultMethodId) >> 4U != 0)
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
				const FField& Step = Through->Fields.at(Slot);
				// A many2many the path ends on is the record's own links (Odoo's sale line over its taxes); through one, each
				// record linked from many would be rewritten with every change.
				const bool bOwnLinks = Step.Type == ST_F_MANY2MANY && &Step == &Steps.back().first->Fields.at(Steps.back().second);
				if (!IsMany(Step.Type) || bOwnLinks)
				{
					continue;
				}
				const bool bParts = Step.Type == ST_F_ONE2MANY && InverseOf(Step).Ondelete == ST_OD_CASCADE;
				if (!bParts)
				{
					return WhereOf(Model, Field) + " is stored and worked out from '" + Path + "', but " + NameToText(Step.Comodel) + " records are not parts of " + Through->NameText +
					       " (deleting it does not delete them): every change to one of them would rewrite it, and whoever changes another would wait. Declare a total that is worked out when read, " +
					       TotalInstead(Path) + ", or leave out Store().";
				}
			}
			return "";
		}

		// A total of children (SumOf, CountOf) reads a list made by the children's link back, and adds up a number kept in the
		// database: the database adds it up.
		void CheckTotal(const FModelClass& Model, const FField& Field, const std::vector<FFieldAt>& Steps)
		{
			const FField& List = Steps.front().first->Fields.at(Steps.front().second);
			if (List.Type != ST_F_ONE2MANY)
			{
				throw FError(WhereOf(Model, Field) + " adds up '" + NameToText(List.Name) + "', which is not a list of children (One2many)");
			}
			const FField& Number = Steps.back().first->Fields.at(Steps.back().second);
			const bool bNumber = Number.Type == ST_F_FLOAT || Number.Type == ST_F_MONETARY || Number.Type == ST_F_INT;
			if (Field.SumOf.size() == 2 && (!bNumber || !Number.Stored()))
			{
				throw FError(WhereOf(Model, Field) + " adds up '" + NameToText(Number.Name) + "', which is not a number kept in the database");
			}
		}

		// What the compute methods of a model may read: the fields that those they work out depend on.
		using FMayRead = std::map<uint32_t, std::set<FFieldAt>>;

		// Refuses a path that `Where` says a field depends on; `Why` goes on after it.
		[[noreturn]] void RefusePath(const std::string& Where, const std::string& Path, const std::string& Why)
		{
			throw FError(Where + " depends on '" + Path + "', " + Why);
		}

		// The fields a path goes through. One that is kept on a delegated parent is reached through the link to
		// that parent first. `MayRead` takes them, and what they are reached by.
		std::vector<FFieldAt> StepsOf(const FRegistry& Registry, FModelClass* Model, const std::string& Path, const std::string& Where, std::set<FFieldAt>& MayRead)
		{
			std::vector<FFieldAt> Steps;
			const std::vector<std::string> Names = Split(Path, '.');
			FModelClass* CurrentModel = Model;
			for (size_t Index = 0;; ++Index)
			{
				const st_name Name = MakePermanentName(Names.at(Index));
				const FField* Found = RequirePointed(CurrentModel).FieldNamed(Name);
				if (Found == nullptr)
				{
					RefusePath(Where, Path, "but model '" + RequirePointed(CurrentModel).NameText + "' has no field '" + Names.at(Index) + "'");
				}
				MayRead.emplace(CurrentModel, Found->Slot);
				while (Found->bInherited)
				{
					Steps.emplace_back(CurrentModel, RequirePointed(CurrentModel).RequireSlot(Found->ViaLink));
					CurrentModel = Registry.Get(Found->ParentModel);
					Found = &RequirePointed(CurrentModel).RequireField(Name);
				}
				MayRead.insert(Steps.begin(), Steps.end());
				const FField& Other = *Found;
				Steps.emplace_back(CurrentModel, Other.Slot);
				MayRead.insert(Steps.back());
				if (Other.Type == ST_F_ONE2MANY)
				{ // and the way back, which the list is made from
					MayRead.emplace(Other.LinkedModel, InverseOf(Other).Slot);
				}
				if (Index + 1 == Names.size())
				{
					return Steps;
				}
				const std::string Link = "'" + RequirePointed(CurrentModel).NameText + "." + Names.at(Index) + "'";
				if (Other.Type != ST_F_MANY2ONE && !IsMany(Other.Type))
				{
					RefusePath(Where, Path, "but " + Link + " does not refer to other records");
				}
				if (Other.Type == ST_F_MANY2ONE && !Other.Stored())
				{
					RefusePath(Where, Path, "which goes through " + Link + "; that link is not stored, so changes behind it cannot be followed");
				}
				CurrentModel = Registry.Get(Other.Comodel);
				if (CurrentModel == nullptr) // untested (always so): a link to a model no app defines is refused before, where links are set up
				{
					RefusePath(Where, Path, "but " + Link + " refers to a model that no installed app defines");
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
				FField& Other = On->Fields.at(At);
				const std::string Through = Before.empty() ? NameToText(Other.Name) : Before + "." + NameToText(Other.Name);
				if (Other.Type == ST_F_ONE2MANY)
				{ // the list changes when a record on the other side is pointed here or away
					NoteTrigger(Other.LinkedModel->Fields.at(InverseOf(Other).Slot).Triggers, {.Target = Of.first, .Slot = Of.second, .Path = Through, .bBoth = true});
				}
				else
				{
					NoteTrigger(Other.Triggers, {.Target = Of.first, .Slot = Of.second, .Path = Before, .bBoth = false});
				}
				if (Other.Type == ST_F_MANY2MANY)
				{ // the same links can be changed from the other side, or go with a deleted record
					for (const auto& [Facing, FacingSlot] : Other.Mirrors)
					{
						NoteTrigger(Facing->Fields.at(FacingSlot).Triggers, {.Target = Of.first, .Slot = Of.second, .Path = Through, .bBoth = true});
					}
					NoteTrigger(Other.LinkedModel->GoneTriggers, {.Target = Of.first, .Slot = Of.second, .Path = Through, .bBoth = true});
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
					const FModelClass& ReadFrom = RequirePointed(From);
					std::vector<uint8_t> Marks(ReadFrom.Fields.size(), 1);
					for (const FField& Field : ReadFrom.Fields)
					{
						const bool bItsOwn = From == Model && Field.Compute == Method;
						if (bItsOwn || ReadFrom.IsKeptByHost(NumberAs<int>(Field.Slot)) || (Declared.contains({From, Field.Slot})))
						{
							Marks.at(Field.Slot) = 0;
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
					throw FError("computed field '" + Key.first->NameText + "." + NameToText(Key.first->Fields.at(Key.second).Name) + "' depends on itself, directly or through other computed fields");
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

		// Notes with each model the fields that add its records up, and those worked out from such a field: a change of one
		// record forgets them all. A stored one is refused, as its value would stay wrong.
		void NoteAddedUp(const FRegistry& Registry, const std::map<FFieldAt, std::vector<FFieldAt>>& Uses)
		{
			std::map<FFieldAt, std::set<st_name>> Models;
			const std::function<const std::set<st_name>&(const FFieldAt&)> ModelsOf = [&](const FFieldAt& At) -> const std::set<st_name>&
			{
				const auto [Found, bNew] = Models.try_emplace(At);
				if (bNew)
				{
					const FField& Field = At.first->Fields.at(At.second);
					std::set<st_name> Own(Field.AddsUp.begin(), Field.AddsUp.end());
					const auto Reads = Uses.find(At);
					for (const FFieldAt& Read : Reads == Uses.end() ? std::vector<FFieldAt>{} : Reads->second)
					{
						const std::set<st_name>& Theirs = ModelsOf(Read); // no circle: RefuseCircles
						Own.insert(Theirs.begin(), Theirs.end());
					}
					Models.at(At) = std::move(Own);
				}
				return Models.at(At);
			};
			for (const auto& Up : Registry.AllModels())
			{
				for (const uint32_t Slot : Up->ComputedSlots)
				{
					const FFieldAt At{&*Up, Slot};
					const FField& Field = Up->Fields.at(Slot);
					for (const st_name Name : ModelsOf(At))
					{
						if (Field.Stored())
						{
							throw FError("field '" + Up->NameText + "." + NameToText(Field.Name) + "' is stored, but worked out from one that adds up records of '" + NameToText(Name) + "': its value would stay as it was when one of them changes");
						}
						FModelClass* const Counted = Registry.Get(Name);
						if (Counted == nullptr)
						{
							throw FError("field '" + Up->NameText + "." + NameToText(Field.Name) + "': DependsOnModels() names '" + NameToText(Name) + "', which is no model");
						}
						Counted->AddedUpBy.emplace_back(At);
					}
				}
			}
		}

		// A path the field is worked out from, and that links along it are read for that.
		void TakeInput(FField& Field, const FField::FTargets& Path)
		{
			for (const auto& [Through, At] : Path)
			{
				Through->bLinksRead = Through->bLinksRead || Through->Fields.at(At).LinkedModel != nullptr; // untested (always so): links nothing is worked out through are then noted for nothing
			}
			Field.Inputs.push_back(Path);
		}

		// The fields one method sets are worked out together: from the paths of each of them.
		void ShareInputs(FModelClass& Model)
		{
			std::map<uint32_t, std::set<FField::FTargets>> OfMethod;
			for (const uint32_t Slot : Model.ComputedSlots)
			{
				const FField& Field = Model.Fields.at(Slot);
				if (Field.Compute != 0) // a related field and a total have no method: each is worked out by itself
				{
					OfMethod[Field.Compute].insert(Field.Inputs.begin(), Field.Inputs.end());
				}
			}
			for (const uint32_t Slot : Model.ComputedSlots)
			{
				FField& Field = Model.Fields.at(Slot);
				if (Field.Compute != 0)
				{
					const std::set<FField::FTargets>& All = OfMethod.at(Field.Compute);
					Field.Inputs.assign(All.begin(), All.end());
				}
				Field.bReadsOthers = std::ranges::any_of(Field.Inputs, [](const FField::FTargets& Path)
				{
					const FField& First = Path.front().first->Fields.at(Path.front().second);
					return Path.size() > 1 || IsMany(First.Type) || (First.Computed() && !First.Stored()); // what is not stored may itself come from others
				});
			}
		}

		// Follows what a computed field says it depends on: `Reads` gets the fields its method may read, `Uses` the computed ones.
		void FollowDepends(const FRegistry& Registry, const FFieldAt& Computed, std::set<FFieldAt>& Reads, std::map<FFieldAt, std::vector<FFieldAt>>& Uses)
		{
			FModelClass& Model = *Computed.first;
			FField& Field = Model.Fields.at(Computed.second);
			for (const std::string& Path : Field.Depends)
			{
				const std::vector<FFieldAt> Steps = StepsOf(Registry, Computed.first, Path, WhereOf(Model, Field), Reads);
				if (const std::string Wrong = StoredOverOthers(Model, Field, Path, Steps); !Wrong.empty())
				{
					throw FError(Wrong);
				}
				if (!Field.SumOf.empty())
				{
					CheckTotal(Model, Field, Steps);
				}
				NotePath(Computed, Steps);
				TakeInput(Field, Steps);
				std::ranges::copy_if(Steps, std::back_inserter(Uses[Computed]), [](const FFieldAt& Step)
				{ return Step.first->Fields.at(Step.second).Computed(); });
			}
		}

	} // namespace

	std::unordered_map<st_name, FField::FTargets> SetupComputed(const FRegistry& Registry)
	{
		std::unordered_map<st_name, FField::FTargets> ContextDependents;
		std::map<FFieldAt, std::vector<FFieldAt>> Uses; // a computed field -> the computed fields it reads
		for (const auto& Up : Registry.AllModels())
		{
			FModelClass& Model = *Up;
			CheckCodeMethods(Model);
			FMayRead MayRead;
			for (uint32_t Slot = 0; !Model.bAbstract && Slot < Model.Fields.size(); ++Slot)
			{
				FField& Field = Model.Fields.at(Slot);
				if (Field.bInherited)
				{
					continue;
				}
				CheckFormerNames(Model, Field);
				FindMethods(Model, Field);
				if (!Field.Computed())
				{
					continue;
				}
				Model.ComputedSlots.push_back(Slot);
				for (const st_name Key : Field.ContextKeys)
				{
					ContextDependents[Key].emplace_back(&Model, Slot);
				}
				FollowDepends(Registry, {&Model, Slot}, MayRead[Field.Compute], Uses);
			}
			MarkUndeclared(&Model, MayRead);
			ShareInputs(Model);
		}
		RefuseCircles(Uses);
		NoteAddedUp(Registry, Uses);
		for (const auto& Up : Registry.AllModels())
		{
			Up->bReacts = !Up->GoneTriggers.empty() || std::any_of(Up->Fields.begin(), Up->Fields.end(), [](const FField& Field)
			{ return !Field.Triggers.empty(); }); // untested (always so): a model nothing follows is then looked through for nothing
		}
		return ContextDependents;
	}

} // namespace Strata::Core
