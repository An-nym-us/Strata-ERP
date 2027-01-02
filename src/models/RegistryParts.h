// What the files that build the model classes share with each other and nobody else: Registry.cpp, whose Setup() takes the
// steps below one after another, and the Registry*.cpp beside it, one for the subject of each.
#pragma once

#include "models/Registry.h"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace Strata::Core
{

	// The options of models and fields, as names.
	struct FKeys
	{
		st_name Base = MakePermanentName("base"), Description = MakePermanentName("description"), Table = MakePermanentName("table"),
				RecName = MakePermanentName("rec_name"), Abstract = MakePermanentName("abstract"), Transient = MakePermanentName("transient"), Required = MakePermanentName("required"),
				Readonly = MakePermanentName("readonly"), Label = MakePermanentName("label"), DefaultValue = MakePermanentName("default"),
				Comodel = MakePermanentName("comodel"), Selection = MakePermanentName("selection"), SelectionAdd = MakePermanentName("selection_add"),
				Help = MakePermanentName("help"), Store = MakePermanentName("store"), Name = MakePermanentName("name"), Inverse = MakePermanentName("inverse"),
				Relation = MakePermanentName("relation"), Column1 = MakePermanentName("column1"), Column2 = MakePermanentName("column2"), Ondelete = MakePermanentName("ondelete"), Compute = MakePermanentName("compute"),
				Depends = MakePermanentName("depends"), Related = MakePermanentName("related"), SumOf = MakePermanentName("sum_of"), Order = MakePermanentName("order"), Digits = MakePermanentName("digits"),
				Size = MakePermanentName("size"), Index = MakePermanentName("index"), TextIndex = MakePermanentName("text_index"), Copy = MakePermanentName("copy"), CurrencyField = MakePermanentName("currency_field"),
				Domain = MakePermanentName("domain"), DefaultMethod = MakePermanentName("default_method"), GroupExpand = MakePermanentName("group_expand"), RuleText = MakePermanentName("rule_text"), SearchMethod = MakePermanentName("search_method"), RenamedFrom = MakePermanentName("renamed_from"), LogAccess = MakePermanentName("log_access"),
				CreateDate = MakePermanentName("create_date"), WriteDate = MakePermanentName("write_date"), Active = MakePermanentName("active"),
				CreateUid = MakePermanentName("create_uid"), WriteUid = MakePermanentName("write_uid"), ResUsers = MakePermanentName("res.users"),
				InverseMethod = MakePermanentName("inverse_method"), DependsContext = MakePermanentName("depends_context"), DependsOnModels = MakePermanentName("depends_on_models"), Secret = MakePermanentName("secret"),
				Groups = MakePermanentName("groups"), CheckCompany = MakePermanentName("check_company"),
				ForDatabase = MakePermanentName("for_database"), Replaces = MakePermanentName("replaces"), ImpliedGroup = MakePermanentName("implied_group"),
				ModelsWith = MakePermanentName("models_with"), OwnTable = MakePermanentName("own_table"), Through = MakePermanentName("access_through"), AboutField = MakePermanentName("about_field"), InsidersOnly = MakePermanentName("insiders_only"), ByCode = MakePermanentName("by_code"), CodeMethods = MakePermanentName("code_methods"), Optional = MakePermanentName("optional"), ParentStore = MakePermanentName("parent_store"), ParentPath = MakePermanentName("parent_path"), ParentId = MakePermanentName("parent_id"), ParentName = MakePermanentName("parent_name"), ResId = MakePermanentName("res_id");
	};
	const FKeys& AttributeNames();

	inline bool IsTrue(const FVal& Value) noexcept
	{
		return Value.Type == ST_FLOAT ? !Detail::IsNothing(Value.FloatValue) : (Value.Type != ST_NULL && Value.Type != ST_STR && Value.IntValue != 0);
	}

	// The model a list declared OwnTable() holds its records in, for the model `Owner` that has the
	// list: "project.task" and a list of "mail.message" give "project.task.message".
	inline std::string OwnTableOf(const FModelClass* Owner, const std::string& Template)
	{
		return Owner->NameText + Template.substr(std::min(Template.rfind('.'), Template.size()));
	}

	// "field 'sale.order.name'", as errors about a field start.
	inline std::string WhereOf(const FModelClass& Model, const FField& Field)
	{
		return "field '" + Model.NameText + "." + NameToText(Field.Name) + "'";
	}

	// The number of the method `Named` that `Model` has and that is declared with one of `Signatures`; throws an
	// error that starts with `Where` ("field 'x.y' is computed by") and ends with `Shape` ("take nothing") otherwise.
	uint32_t MethodFor(const FModelClass& Model, const std::string& Named, std::initializer_list<uint64_t> Signatures, const std::string& Where, const char* Shape);

	// The order in which a model's definitions, and the models it takes from, are looked at: the newest override first.
	class FInheritance
	{
	public:
		// The model itself is the first. Throws when it takes from itself, or its bases cannot be put in one order.
		std::vector<FNode> OrderOf(FModelClass* Model);

	private:
		std::map<const FModelClass*, std::vector<FNode>> Known{}; // of the models asked for so far
		std::set<const FModelClass*> Busy{};                      // those being worked out now
	};

	// One definition of a field: an app's, with the model definition it stands in.
	struct FFieldPiece
	{
		const FModelDef* Definition;
		const FFieldDef* FieldDefinition;
	};
	// The field these definitions make together, the oldest first; throws when they do not fit each other, or ask for what cannot be.
	FField ReadField(const FModelClass& Model, st_name Name, const std::vector<FFieldPiece>& Pieces);

	// ---- the steps of FRegistry::Setup, in their order; each throws Strata::FError, naming what does not fit ----

	// Gives every model its fields, those of the models it delegates to among them.
	void SetupFields(const FRegistry& Registry);
	// Ties the fields that link to records to the models they lead to, and those models back to them.
	void SetupRelations(const FRegistry& Registry);
	void CheckThroughLinks(const FRegistry& Registry);
	// Finds the methods fields name, and leaves a note (a trigger) on each field a computed one depends on. Gives the computed
	// fields that are worked out from a value of the context, by its key.
	std::unordered_map<st_name, FField::FTargets> SetupComputed(const FRegistry& Registry);
	// What each model's records must keep to, and the methods that are run or told when some of its fields change.
	void SetupConstraints(const FRegistry& Registry);
	// Marks the models and fields everyone's access is worked out from, and the fields that hold files.
	void SetupWatchedSlots(const FRegistry& Registry);
	// The record rules each model's own definitions declare.
	void SetupRecordRules(const FRegistry& Registry);

} // namespace Strata::Core
