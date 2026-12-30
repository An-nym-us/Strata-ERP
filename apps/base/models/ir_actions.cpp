// What a server action may be saved as (ir_actions.h): a field of its model set to a value written as JSON, a method of its
// model that may be called from outside, or other actions of the same model that do not lead back to it.
#include "Strata/Sdk.h"
#include "basics/OutsideJson.h"
#include "basics/Values.h"
#include "records/Environment.h"
#include <base/models/ir_actions.h>

#include <cstdint>
#include <string>
#include <string_view>

namespace Strata
{

	namespace
	{

		[[noreturn]] void RefuseAction(const char* Key, const char* Text)
		{
			throw FError(FLocText("Base", Key, Text));
		}

		// Whether the children of `Action`, and theirs, come back to `Start` or go deeper than DeepestChain; and whether they
		// are all of `ModelName`.
		void CheckChildren(const FRecordset& Action, st_id Start, std::string_view ModelName, int Depth)
		{
			const FRecordset Children = Action.Related("child_ids");
			if (!Children.IsEmpty() && Depth >= FIrActionsServer::DeepestChain)
			{
				RefuseAction("ActionDeep", "Multi actions go eight actions deep at the most.");
			}
			for (uint32_t Index = 0; Index < Children.Num(); ++Index)
			{
				const FRecordset Child = Children[Index];
				if (Child.Id() == Start)
				{
					RefuseAction("ActionCycle", "A multi action may not lead back to itself.");
				}
				if (Child.Get("model_name").AsStr() != ModelName)
				{
					RefuseAction("ActionChildModel", "The actions of a multi action are all of its own model.");
				}
				CheckChildren(Child, Start, ModelName, Depth + 1);
			}
		}

		// "Update Record": the field is one of the model's own, and the value is JSON.
		void CheckWritten(const FIrActionsServer& Action, const Core::FModelClass& Model)
		{
			const std::string_view Path = Action.UpdatePath.Get();
			const Core::FField* Field = Path.empty() || Strata::HasPart(Path, '.') ? nullptr : Model.FieldNamed(Core::FindPermanentName(Path));
			if (Field == nullptr)
			{
				RefuseAction("ActionField", "Update Record sets a field of the action's own model: name one of its fields.");
			}
			if (Core::ReadOutsideJson(Action.Value.Get()).is_discarded())
			{
				RefuseAction("ActionValue", "The value is written as JSON: \"done\", 3, true, null, or the id of a record.");
			}
		}
		// "Call a Method": the method is there, and one that may be called from outside.
		void CheckCalled(const FIrActionsServer& Action, const Core::FModelClass& Model)
		{
			const std::string_view Called = Action.Method.Get();
			const st_name MethodName = Called.empty() ? 0 : Core::FindPermanentName(Called);
			if ((MethodName == 0U) || !Model.OnlyForCode(std::string(Called), MethodName).empty() || !Model.Chains.Has(Core::MethodFind(MethodName)))
			{
				RefuseAction("ActionMethod", "Call a Method names a method of the action's model whose name does not start with _.");
			}
		}

	} // namespace

	void FIrActionsServer::CheckServerAction_Implementation()
	{
		for (const FIrActionsServer& Action : *this)
		{
			const FRecordset System = Action.Sudo();
			const std::string OwnModel(System.Get("model_name").AsStr());
			const st_name ModelKey = Core::FindPermanentName(OwnModel);
			const Core::FModelClass* Model = (ModelKey != 0U) ? Core::Owner(Env().Raw())->ModelRegistry->Get(ModelKey) : nullptr;
			const std::string_view Kind = Action.State.Get();
			if (Model == nullptr)
			{
				RefuseAction("ActionModel", "The model of the action is not installed.");
			}
			if (Kind == "object_write")
			{
				CheckWritten(Action, *Model);
			}
			else if (Kind == "method")
			{
				CheckCalled(Action, *Model);
			}
			else // "multi", the only other kind
			{
				if (System.Related("child_ids").IsEmpty())
				{
					RefuseAction("ActionChildren", "A multi action runs at least one other action.");
				}
				CheckChildren(System, Action.Id(), OwnModel, 0);
			}
		}
	}

} // namespace Strata
