// One model as the installed apps make it together: its fields, its methods and its rules.
#pragma once

#include "models/Field.h"
#include "storage/Store.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata::Core
{

	struct FModelClass;
	struct FEnv;
	class FRegistry;

	// A base of a model class: either one of its own definitions, or another model class.
	struct FNode
	{
		FModelClass* ModelClass = nullptr;
		const FModelDef* Definition = nullptr;
		bool operator==(const FNode& Other) const noexcept
		{
			return ModelClass == Other.ModelClass && Definition == Other.Definition;
		}
	};

	// The methods of a model: of each every version its apps have, the newest override first. A call starts at that one.
	class FMethodChains
	{
	public:
		// Takes the methods of these definitions, the newest first. `Count`: how many method numbers there are.
		void Link(const std::vector<const FModelDef*>& Definitions, uint32_t Count);
		// The numbers there is a chain for, 0 among them, which is no method's.
		[[nodiscard]] uint32_t Num() const
		{
			return NumberAs<uint32_t>(Chains.size());
		}
		// Whether the model has the method of this number; 0 is none.
		[[nodiscard]] bool Has(uint32_t Method) const
		{
			return Method < Chains.size() && Chains.at(Method).len != 0;
		}
		// The chain of a method the model has: a number it has none for is refused, never read past.
		[[nodiscard]] const st_chain& Of(uint32_t Method) const
		{
			// untested: every caller asks Has() first, or calls what every model has (create, write, unlink)
			if (!Has(Method))
			{
				throw FError("the model has no method of number " + std::to_string(Method)); // untested: as above; a missed one is not read past
			}
			return Chains.at(Method);
		}
		// The apps that have a version of the method, as the chain has them.
		[[nodiscard]] const std::vector<std::string>& AppsOf(uint32_t Method) const
		{
			return Versions.at(Method).Apps;
		}
		// Runs the newest version with arguments that are values: for a caller that knows the method by its name only.
		int CallWithValues(st_call& Call, const st_value* Args, uint32_t Count, st_value* Returned) const
		{
			const FVersions& Called = Versions.at(Call.method);
			return Called.Thunks.at(0)(Called.Functions.at(0), &Call, Args, Count, Returned);
		}
		// Puts the chains where apps read them.
		void Show(st_model& Model) const
		{
			Model.chains = Chains.data();
			Model.nchains = Num();
		}

	private:
		struct FVersions
		{
			std::vector<void*> Functions;
			std::vector<st_thunk> Thunks;
			std::vector<std::string> Apps;
		};
		std::vector<FVersions> Versions{}; // by method number
		std::vector<st_chain> Chains{};    // the same, as apps read them
	};

	// Where each field of a model is, by its name: for the host, and as the table apps look theirs up in.
	class FFieldPlaces
	{
	public:
		void Add(st_name Field, uint32_t Slot)
		{
			Places[Field] = Slot;
		}
		// -1: the model has no such field.
		[[nodiscard]] int Find(st_name Field) const
		{
			const auto FoundEntry = Places.find(Field);
			return FoundEntry == Places.end() ? -1 : NumberAs<int>(FoundEntry->second);
		}
		// Writes the table for apps, with what the fields are now.
		void MakeTable(const std::vector<FField>& Fields);
		// Puts the table where apps read it.
		void Show(st_model& Model) const
		{
			Model.ftab = Table.data();
			Model.fmask = NumberAs<uint32_t>(Table.size() - 1);
		}

	private:
		std::unordered_map<st_name, uint32_t> Places{};
		std::vector<st_field_slot> Table{}; // at the place its name's hash gives (st_find_slot), or the next free one; its size is a power of two
	};

	struct FModelClass
	{
		FModelClass() = default;
		FModelClass(const FModelClass&) = delete;
		FModelClass& operator=(const FModelClass&) = delete;
		FModelClass(FModelClass&&) = delete;
		FModelClass& operator=(FModelClass&&) = delete;
		~FModelClass() = default;

		// ---- what it is ----

		st_model Abi{}; // must stay first: apps read this header directly
		FRegistry* ModelRegistry = nullptr;
		st_name Name = 0;
		st_name RecName = 0;
		st_name TreeParentName = 0; // the field whose records stand above, for child_of, parent_of and _parent_store (_parent_name); parent_id unless the model names another
		// A model whose records belong to one of another model, and who may read or change them is who may
		// read or change that one (a message, an activity): the required link to it. 0: access of its own.
		st_name Through = 0;
		// Such a model whose records are each about one field of the record they belong to (a change
		// in its history): the field that holds that field's name. Who may not see the field is not
		// shown the record. 0: none.
		st_name AboutField = 0;
		// Such a model some of whose records are for people inside the company alone (an internal note among a record's
		// messages), however much of the record others may see: those with this value in this field. Whoever does not hold
		// base.group_user is not shown them. 0: none.
		st_name InsidersField = 0;
		bool bAbstract = false;
		bool bTransient = false;   // a wizard: its records are thrown away after a while
		bool bLogAccess = true;    // keeps create_date, write_date, create_uid and write_uid
		bool bByCode = false;      // its records are made, changed and deleted by code under sudo; a request only reads them
		bool bParentStore = false; // keeps parent_path, each record's place in the tree its parent_id makes (_parent_store)
		bool bFiles = false;       // ir.attachment itself
		bool bReacts = false;      // some computed field depends on this model's fields
		// One of the tables access is worked out from (users, roles, their rights, record rules):
		// a change to it makes every user's access be worked out again (FSharedAccess::Generation).
		bool bAccessTable = false;
		// Fields the base model looks after itself; -1: the model has none.
		int CreateDateSlot = -1, WriteDateSlot = -1, CreateUidSlot = -1, WriteUidSlot = -1, ActiveSlot = -1;
		std::string NameText{}, Table{}, Description{}, OriginApp{};
		bool bFromRecords = false;        // declared in records of the database (FModelDef::bFromRecords)
		st_name ShapedLike = 0;           // a list's own table: the abstract model that says what its records look like
		std::string ListedBy{};           // the same: the app that declared the list
		std::string InsidersValue{};      // with InsidersField
		std::string OrderSpec{};          // as declared: "name, id desc"
		std::vector<FStoreOrder> Order{}; // the same, checked; empty: by id

		// ---- what it is made of ----

		std::vector<FNode> Bases{};
		std::vector<FNode> InheritanceOrder{};
		std::vector<const FModelDef*> Defs{}; // own and inherited definitions, in resolution order
		std::vector<std::pair<st_name, st_name>> Delegates{};
		FMethodChains Chains{};
		std::set<st_name> CodeMethods{}; // those of its methods that only code calls, besides the ones whose name starts with '_'

		// ---- its fields, by slot ----

		std::vector<FField> Fields{};
		FFieldPlaces Places{};
		std::vector<FVal> Defaults{};                 // the default row
		int ParentPathSlot = -1, TreeParentSlot = -1; // with bParentStore: parent_path, and the parent_id it follows
		std::vector<uint32_t> ComputedSlots{};        // this model's own computed fields
		std::vector<uint32_t> MonetarySlots{};        // its Monetary fields with their currency beside them, rounded when a record is made
		std::vector<uint32_t> FileSlots{};            // the fields that hold files: links to ir.attachment (SettleFiles)
		// Plain stored fields that were read once: the next read of one of them brings the
		// others along in the same query (Prefetch). Shared by every request, so it is only ever set.
		std::unique_ptr<std::vector<std::atomic<bool>>> ReadBefore{};

		// Why nobody but code calls this method, as a refusal says it: by its name, or because the model says so. "": others may.
		[[nodiscard]] std::string OnlyForCode(const std::string& Method, st_name MethodKey) const
		{
			if (Method.starts_with('_'))
			{
				return "is internal to its app (its name starts with '_')";
			}
			return CodeMethods.contains(MethodKey) ? "is called by code alone" : "";
		}

		// The field whose records stand above in the model's tree: the one it names (_parent_name), or parent_id.
		[[nodiscard]] st_name TreeParent() const
		{
			static const st_name ParentId = MakePermanentName("parent_id");
			return (TreeParentName != 0U) ? TreeParentName : ParentId;
		}
		// The slot of the field; -1: the model has none of that name.
		[[nodiscard]] int Find(st_name Field) const
		{
			return Places.Find(Field);
		}
		// The field of that name; none when the model has no such field.
		[[nodiscard]] const FField* FieldNamed(st_name FieldName) const
		{
			const int Slot = Find(FieldName);
			return Slot < 0 ? nullptr : &Fields.at(static_cast<size_t>(Slot));
		}
		// The field of that name, which the model must have: a name it has no field for is refused (an FError), so that no
		// place is ever read with the -1 of Find(). For a name that code or a declaration gives, not a request's field.
		[[nodiscard]] const FField& RequireField(st_name FieldName) const;
		// Its slot.
		[[nodiscard]] uint32_t RequireSlot(st_name FieldName) const
		{
			return RequireField(FieldName).Slot;
		}
		// Gives the model one more field, at the next slot.
		void AddField(FField Field)
		{
			Field.Slot = NumberAs<uint32_t>(Fields.size());
			Places.Add(Field.Name, Field.Slot);
			Fields.push_back(std::move(Field));
		}
		// Whether a field is one the host keeps itself: the four that say who made a record and changed it last, and when,
		// and parent_path. The base model writes them, and what a caller gives for them is ignored.
		[[nodiscard]] bool IsKeptByHost(int Slot) const noexcept
		{
			return Slot >= 0 && (Slot == CreateDateSlot || Slot == WriteDateSlot || Slot == CreateUidSlot || Slot == WriteUidSlot || Slot == ParentPathSlot);
		}

		// ---- what depends on its records ----

		std::vector<FRelSpec> RelCleanup{};           // relation rows to drop when a record of this model is deleted
		FField::FTargets RelDependents{};             // many2many fields anywhere that may list records of this model
		FField::FTargets Referrers{};                 // stored many2one fields anywhere that point at this model
		FField::FTargets AddedUpBy{};                 // computed fields anywhere worked out from this model's records as a whole
		std::vector<FField::FTrigger> GoneTriggers{}; // computed fields to work out again when a record of this model is deleted
		bool bLinksRead = false;                      // some computed field is worked out through a link or a list of this model
		// By compute method: the models it reads from, each with a 1 for every field that the fields it works
		// out do not say they depend on (st_cache.undeclared).
		std::unordered_map<uint32_t, std::vector<std::pair<FModelClass*, std::vector<uint8_t>>>> Undeclared{};

		// ---- the rules its records keep ----

		struct FRule
		{ // kept by the store
			FStoreConstraint Store{};
			std::string TextKey{}; // "rule.<name>": what its message is translated under
			std::string Message{};
		};
		std::vector<FRule> Rules{};
		struct FCheck
		{ // a method run when one of these fields is written
			uint32_t Method = 0;
			std::vector<uint32_t> Slots{};
		};
		std::vector<FCheck> Checks{};
		std::vector<FCheck> Onchanges{};    // methods run when a form changes one of these fields
		std::vector<FCheck> AfterChanges{}; // methods told of the records on which one of these fields has changed

		// ---- who may reach its records ----

		// Record rules (ir.rule) apps declare on the model, checked; Id is the external id "<app>.<key>".
		struct FDeclaredRule
		{
			std::string Id;
			const FRecordRuleDef* Definition;
		};
		std::vector<FDeclaredRule> RecordRules{};
		// Records a switched-off app's data files made: kept, but no search finds them, so its
		// screens, menus and jobs do not show or run (filled by FDatabase::Rebuild).
		std::vector<st_id> OffRecords{};
		// With bAccessTable: only a write naming one of these fields counts as a change to it; none: every write.
		std::vector<uint32_t> AccessSlots{};

		[[nodiscard]] const FField* ThroughLink() const
		{
			return (Through != 0U) ? &RequireField(Through) : nullptr;
		}
	};

	// What a model shows people, in the language of the request. The texts are keyed by model: "field.<name>" is
	// a field's label, "help.<name>" its help, "selection.<name>.<value>" a choice, "model" the model's description.
	std::string DeclaredText(const FModelClass* Model, const std::string& Key, const std::string& Source);
	// What anyone is told about a field that is not there, and about one that is not there for
	// them: the same words, so the answer does not say which.
	std::string NoSuchField(const FModelClass* Model, std::string_view Field);
	// The field the records of a list link back with (the many2one a one2many names). A list that has none (one that is
	// worked out and names no field, or one of a model only others build on) is refused, not read at the -1 of Find().
	const FField& InverseOf(const FField& List);
	// What a user may see of the records that links lead to, for a search in storage that follows them. Both empty: the
	// system, which sees everything.
	struct FForReader
	{
		// Whether records may be put in the order of those a link leads to.
		std::function<bool(const FModelClass* Linked)> MayOrderThrough{};
		// The conditions a record that others delegate to must meet to be read, or what it keeps counts as nothing (490).
		std::function<std::vector<FStoreTerm>(FModelClass* Parent)> ReadsOf{};
	};
	// The field as the model it is kept on has it: the record a model delegates to, for an inherited one. The links that
	// lead there go to `Through`, narrowed to the records `Reader` may read.
	const FField& KeptField(const FModelClass* Model, const FField& Field, FStorePath& Through, const FForReader& Reader);
	const FField& KeptField(const FModelClass* Model, const FField& Field, FStorePath& Through); // for nobody in particular
	// Adds what a search on `Model` is ordered by when it names `Field`; throws if records cannot be ordered by it. A link
	// is put in the order of the records it leads to, as in Odoo, where `Reader` may order through it; else by itself,
	// the number of the record it leads to.
	void AddOrder(const FModelClass* Model, st_name Field, bool bDescending, std::vector<FStoreOrder>& Order, int Depth = 0, const FForReader& Reader = {});
	// Reads an order written as "name desc, id".
	std::vector<FStoreOrder> ParseOrder(const FModelClass* Model, std::string_view Spec, int Depth = 0, const FForReader& Reader = {});
	// Search conditions on `Model`, as a store takes them; archived records are not left out.
	std::vector<FStoreTerm> StoreTerms(FModelClass* Model, const st_domain& Domain);
	// The same for a record rule asked for in `Env`: a link leads to no record that a big delete has marked, as in a search.
	std::vector<FStoreTerm> RuleStoreTerms(FEnv* Env, FModelClass* Model, const st_domain& Domain);
} // namespace Strata::Core
