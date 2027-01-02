// The base model's search: a domain turned into what the storage is asked.
#include "access/Access.h"
#include "Strata/Base.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "records/Environment.h"
#include "storage/Store.h"

#include "models/ParentPaths.h"
#include "records/EnvParts.h"
#include "records/MadeTogether.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iterator>
#include <memory>
#include <ranges>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		std::vector<st_id> IdList(const std::string& Where, const st_value& Value)
		{
			std::vector<st_id> Ids;
			if (Value.type == ST_IDS)
			{
				Ids = IdsIn(Value);
			}
			else if (Value.type == ST_INT || Value.type == ST_REF)
			{
				Ids.push_back(Detail::WholeIn(Value));
			}
			else if (Value.type != ST_NULL)
			{
				throw FError("searching on " + Where + " takes a record id or a list of them");
			}
			return Ids;
		}

		// The environment a search is being prepared for; none while a rule is.
		thread_local FEnv* GSearching = nullptr;
		// The environment a record rule is being prepared for (RuleStoreTerms), for the records on their way out.
		thread_local FEnv* GRuleFor = nullptr;
		// Whether the conditions at hand are an app's own (what a search method said), and how many of those stand
		// inside one another. Such conditions may name fields the user does not see: it is the app that asks.
		thread_local int GAppsWords = 0;
		// How many ids child_of and parent_of have found for the search at hand and those it is asked in the middle of.
		thread_local size_t GTreeIds = 0;
		// How many links to other records the conditions of the search at hand follow, each step of a path counted.
		thread_local size_t GLinkedConditions = 0;

		// Puts another value in a variable for as long as this lives, and then what it held before.
		template <class ValueType>
		class TForNow
		{
		public:
			TForNow(ValueType& InVariable, ValueType Meanwhile) noexcept
				: Variable(InVariable), Before(std::exchange(InVariable, Meanwhile))
			{
				static_assert(std::is_trivially_copyable_v<ValueType>, "putting it back throws nothing");
			}
			~TForNow()
			{
				Variable = Before;
			}
			TForNow(const TForNow&) = delete;
			TForNow(TForNow&&) = delete;
			TForNow& operator=(const TForNow&) = delete;
			TForNow& operator=(TForNow&&) = delete;

		private:
			ValueType& Variable;
			ValueType Before;
		};

		// A path a request names is asked about before (CheckPath); here come those of a view, a printed document and a filter too.
		void RequireShortPath(std::string_view Path)
		{
			if (NumberAs<size_t>(std::ranges::count(Path, '.')) >= MostPathFields)
			{
				throw FError("a search path goes through at most " + std::to_string(MostPathFields) + " fields");
			}
		}

		// A condition on linked records is made with everything that says which of them this user may read, and becomes a query
		// within the query: thousands of them take what thousands of record rules take, however short they are to write.
		// review: whether 1000 is right: a search of the search bar has a few, and a list of values is one condition
		void RequireFewLinkedConditions()
		{
			constexpr size_t Most = 1000;
			if ((GSearching != nullptr) && ++GLinkedConditions > Most) // untested (always so): a rule is made once and kept, whoever searches
			{
				throw FError("a search takes at most " + std::to_string(Most) + " conditions on linked records, one for each link a condition follows; one condition can name many values: field in [...]");
			}
		}

		// What an id found by child_of takes until the search is over: in the condition, among the statement's values and in
		// libpq's copy of them, in bytes.
		constexpr size_t TreeIdBytes = 32;

		// Refuses these ids beside those the search holds already, when they are more than may be held.
		void RequireRoomForTree(FEnv* Env, size_t Ids)
		{
			RequirePointed(Env).CheckMemory((GTreeIds + Ids) * TreeIdBytes);
		}

		// The records one step below these in the tree, or above them.
		std::vector<st_id> NextInTree(FEnv* Env, FModelClass* Tree, const FField& Parent, bool bBelow, const std::vector<st_id>& From)
		{
			std::vector<st_id> Next;
			if (bBelow)
			{
				FStoreTerm Below;
				Below.Column = Parent.Column;
				Below.OperatorCode = ST_IN;
				Below.Ids = From;
				// access: TreeIds keeps what may be read, and the search the ids go into is narrowed by the rules
				Next = RequirePointed(Env).Store().Search(Tree->Table, {Below}, CountedPage(Env, (GTreeIds + From.size()) * TreeIdBytes));
				return Next;
			}
			FCache* Cache = RequirePointed(Env).Cache(Tree);
			for (const st_id Id : From)
			{
				st_value Above = Detail::NoValue();
				if (!CellGet(Env, Cache, RequirePointed(Cache).Row(Id), Parent.Slot, &Above))
				{
					RequirePointed(Env).Abi.error = 0; // no such record: it has nothing above it
					continue;
				}
				if (Above.type == ST_REF)
				{
					Next.push_back(Detail::WholeIn(Above));
				}
			}
			return Next;
		}

		// The given records with all those below them (child_of) or above them
		// (parent_of) in the tree that the model's parent field makes (_parent_name, "parent_id" unless it names another). A user's own search goes only by way of records they
		// may read: what stands below or above a hidden one would tell that there is one.
		std::vector<st_id> FindInTree(FModelClass* InTree, uint32_t OperatorCode, const std::string& Where, const st_value& Value)
		{
			std::vector<st_id> All;
			FModelClass& Tree = RequirePointed(InTree);
			FEnv* Env = GSearching;
			if (Env == nullptr)
			{
				throw FError("child_of and parent_of cannot be used in a rule");
			}
			const int Parent = Tree.Find(Tree.TreeParent());
			if (Parent < 0 || Tree.Fields.at(static_cast<size_t>(Parent)).LinkedModel != &Tree || !Tree.Fields.at(static_cast<size_t>(Parent)).Stored())
			{
				throw FError("model '" + Tree.NameText + "' has no '" + NameToText(Tree.TreeParent()) + "' that makes a tree of its records, so child_of and parent_of cannot be used on it");
			}
			if (GAppsWords == 0)
			{ // what is found by the tree tells who stands below whom
				RequireRight(Env, &Tree, ST_PERM_READ);
			}
			const bool bOwnWords = (GAppsWords == 0) && HasRecordRules(Env, &Tree, ST_PERM_READ); // untested (without "HasRecordRules(Env, &Tree, ST_PERM_READ)"): of a model without rules everything is readable: asked for nothing
			if (Tree.bParentStore && !bOwnWords)                                                  // untested (never so): the walk below finds the same, a level at a time
			{                                                                                     // access: without rules on the model the user may read every record in it; an app's own conditions answer for themselves, also on a model with rules, as in the walk below
				All = TreeByPath(Env->Store(), Tree, IdList(Where, Value), OperatorCode == ST_CHILD_OF, CountedPage(Env, GTreeIds * TreeIdBytes).Held);
				return All;
			}
			All = IdList(Where, Value);
			if (bOwnWords)
			{
				All = ReadableOf(Env, &Tree, All);
			}
			std::unordered_set<st_id> Seen(All.begin(), All.end());
			std::vector<st_id> Frontier = All;
			while (!Frontier.empty())
			{
				std::vector<st_id> Next = NextInTree(Env, &Tree, Tree.Fields.at(static_cast<size_t>(Parent)), OperatorCode == ST_CHILD_OF, Frontier);
				if (bOwnWords)
				{
					Next = ReadableOf(Env, &Tree, Next);
				}
				RequireRoomForTree(Env, 2 * (All.size() + Next.size())); // as a list, and as a set beside it
				Frontier.clear();
				for (const st_id Id : Next)
				{
					if (Seen.insert(Id).second)
					{
						Frontier.push_back(Id);
						All.push_back(Id);
					}
				}
			}
			return All;
		}

		// The same, counted: a search may name the same tree again and again, and holds what each condition found.
		std::vector<st_id> TreeIds(FModelClass* Tree, uint32_t OperatorCode, const std::string& Where, const st_value& Value)
		{
			std::vector<st_id> Found = FindInTree(Tree, OperatorCode, Where, Value);
			RequireRoomForTree(GSearching, Found.size());
			GTreeIds += Found.size();
			return Found;
		}

		// The order and slice a search asks for. Without an order the model's own
		// applies; records that tie always come in id order, so pages never overlap.
		// Whether records may be put in the order of those a link leads to (problem 326): only where the user may read them all,
		// without rules that keep some from them, and every field their order names. Elsewhere they go by the link itself, the
		// number of the record it leads to: the order of the answer tells nothing of what is hidden, and does not say it is.
		bool MayOrderThrough(FEnv* Env, const FModelClass* Linked)
		{
			if (!IsOperationAllowed(Env, Linked, ST_PERM_READ) || HasRecordRules(Env, Linked, ST_PERM_READ))
			{
				return false;
			}
			bool bAllShown = true;
			OrderShownTo(Env, Linked, bAllShown);
			return bAllShown;
		}

		// What narrows a user's reading of the records others delegate to: the rules; or, with no right to read them at all, a
		// condition that no record meets.
		// review: whether every search, order, group, sum and path made for a person carries these terms, and none is built without a reader
		std::vector<FStoreTerm> DelegateReachTerms(FEnv* Env, FModelClass* Parent)
		{
			if (IsOperationAllowed(Env, Parent, ST_PERM_READ))
			{
				return ReachTerms(Env, Parent, ST_PERM_READ);
			}
			FStoreTerm NoRecord;
			NoRecord.Column = "id";
			NoRecord.OperatorCode = ST_IN; // one of none
			return {NoRecord};
		}

	} // namespace

	FForReader ForReader(FEnv* Env)
	{
		return {.MayOrderThrough = [Env](const FModelClass* Linked)
		{ return MayOrderThrough(Env, Linked); },
		        .ReadsOf = [Env](FModelClass* Parent)
		{ return DelegateReachTerms(Env, Parent); }};
	}

	namespace
	{
		FStorePage SearchPage(FEnv* Env, const FModelClass* Model, const st_domain& Domain, const FEnv::FSearchStart& Start)
		{
			FStorePage Page;
			Page.Limit = Domain.limit;
			Page.Offset = Domain.offset;
			const FForReader Reader = ForReader(Env);
			if (Domain.norder != 0U)
			{
				for (const st_order& Order : Detail::ListOf(Domain.order, Domain.norder))
				{
					AddOrder(Model, Order.field, Order.desc != 0, Page.Order, 0, Reader);
				}
			}
			else
			{
				bool bAllShown = true;
				const std::string Shown = OrderShownTo(Env, Model, bAllShown);
				Page.Order = ParseOrder(Model, bAllShown ? std::string_view(Model->OrderSpec) : std::string_view(Shown), 0, Reader); // speed: parsed for each search; Model->Order is the system's
			}
			Page.Order.push_back({.Column = "id", .bDescending = false, .Through = {}});
			if (Start.Model == Model) // untested (always so): the search route sets it for the model it then searches
			{
				Page.From = Start.Id;
				Page.bBefore = Start.bBefore;
			}
			return Page;
		}

	} // namespace

	bool AsksForArchived(const FEnv* Env)
	{
		static const st_name ActiveTest = MakePermanentName("active_test");
		const FVal* Test = (Env != nullptr) ? Env->ContextValue(ActiveTest) : nullptr;
		return (Test != nullptr) && Test->Type == ST_BOOL && (Test->IntValue == 0);
	}

	namespace
	{
		FStoreTerm WordedByApp(FModelClass* Model, const FField& Field, uint32_t OperatorCode, const st_value& Value);

		// Why a field that is not stored cannot be searched, and what to search instead.
		std::string NotStoredToSearch(const FField& Field, const std::string& Where)
		{
			const std::string Refused = "searching on " + Where + " is not supported: it is not stored";
			if (Field.SumOf.empty())
			{
				return Refused + (Field.Computed() ? " (declare it with .stored() to search on it)" : "");
			}
			const std::string Children = NameToText(Field.SumOf.at(0));
			const std::string Number = Field.SumOf.size() == 2 ? NameToText(Field.SumOf.at(1)) : "id";
			return Refused + ", but added up from its children when read: search the children instead, as [('" + Children + "." + Number + "', '>=', 100)]";
		}
		FStoreTerm SomeLinkedTerm(const FModelClass* Model, std::string_view Path, bool bNone, const st_domain& Linked);
		std::vector<FStoreTerm> ConditionTerms(FModelClass* Model, const st_domain& Domain, bool& bArchivedToo);
	} // namespace

	namespace
	{

		// A condition on records by their own number.
		FStoreTerm IdTerm(FModelClass* Model, const std::string& Where, uint32_t OperatorCode, const st_value& Value)
		{
			FStoreTerm Term;
			Term.OperatorCode = OperatorCode;
			Term.Column = "id";
			if (OperatorCode == ST_CHILD_OF || OperatorCode == ST_PARENT_OF)
			{
				Term.OperatorCode = ST_IN;
				Term.Ids = TreeIds(Model, OperatorCode, Where, Value);
				return Term;
			}
			if (OperatorCode == ST_IN || OperatorCode == ST_NOT_IN)
			{
				Term.Ids = IdList(Where, Value);
			}
			else
			{
				// A record's number is compared as a number. A search for text in it the database refuses as a fault of the
				// server, and memory would answer it (508).
				if (OperatorCode != ST_EQ && OperatorCode != ST_NE && OperatorCode != ST_LT && OperatorCode != ST_LE && OperatorCode != ST_GT && OperatorCode != ST_GE)
				{
					throw FError("searching on 'id' compares a record's number: with =, !=, <, <=, >, >=, in or not in");
				}
				// False stands for "has none", as in any other field, and every record has a number: Odoo finds nothing for it.
				const bool bNone = Value.type == ST_BOOL && (Detail::WholeIn(Value) == 0) && (OperatorCode == ST_EQ || OperatorCode == ST_NE);
				if (!bNone && Value.type != ST_INT && Value.type != ST_REF && Value.type != ST_NULL)
				{
					throw FError("searching on 'id' takes a record id");
				}
				Term.Value = bNone ? FVal{} : FVal::From(Value);
				if (Term.Value.Type == ST_REF)
				{
					Term.Value.Type = ST_INT;
				}
			}
			return Term;
		}

		// The way from a model's records to the ones a field of it links to.
		std::shared_ptr<FStoreLink> LinkOf(const FField& Field)
		{
			auto Link = std::make_shared<FStoreLink>();
			Link->Table = Field.LinkedModel->Table;
			if (Field.Type == ST_F_MANY2ONE)
			{
				Link->Kind = FStoreLink::Parent;
				Link->Column = Field.Column;
			}
			else if (Field.Type == ST_F_ONE2MANY)
			{
				Link->Kind = FStoreLink::Children;
				Link->Column = InverseOf(Field).Column;
			}
			else
			{
				Link->Kind = FStoreLink::Related;
				Link->RelationTable = Field.RelationTableName;
				Link->RelationColumnMine = Field.RelationColumn1;
				Link->RelationColumnOther = Field.RelationColumn2;
			}
			return Link;
		}

		// A condition on a list itself: compared with record ids, or with null or False for "has none".
		void CompareList(FStoreLink& Link, const std::string& Where, uint32_t OperatorCode, const st_value& Value)
		{
			if (OperatorCode != ST_EQ && OperatorCode != ST_NE && OperatorCode != ST_IN && OperatorCode != ST_NOT_IN)
			{
				throw FError(Where + " lists records; search it with =, !=, in or not in");
			}
			const bool bNegative = OperatorCode == ST_NE || OperatorCode == ST_NOT_IN;
			if (Value.type == ST_NULL || (Value.type == ST_BOOL && (Detail::WholeIn(Value) == 0)))
			{
				Link.bNegate = !bNegative;
			}
			else
			{
				Link.bNegate = bNegative;
				FStoreTerm In;
				In.Column = "id";
				In.OperatorCode = ST_IN;
				In.Ids = IdList(Where, Value);
				Link.Terms.push_back(std::move(In));
			}
		}

		// The user a search is for, when it is not the system's own.
		FEnv* UserSearching() noexcept
		{
			return (GSearching != nullptr) && !GSearching->bAsSystem ? GSearching : nullptr;
		}

		// The way to the records a field links to, for a condition on them, for a user who may read such records.
		std::shared_ptr<FStoreLink> LinkToSearch(const FField& Field, const std::string& Where)
		{
			if (Field.LinkedModel == nullptr)
			{
				throw FError(Where + " refers to model '" + NameToText(Field.Comodel) + "', which is not installed");
			}
			if (FEnv* const Env = UserSearching())
			{ // asked first: what is wrong with the conditions on them would tell which fields such records have
				RequireRight(Env, Field.LinkedModel, ST_PERM_READ);
			}
			return LinkOf(Field);
		}

		// The condition that `Link` leads to a record meeting its conditions: one the user may not read does not count, a
		// user cannot find out about it; nor does one that a big delete has marked, for anybody.
		FStoreTerm LinkedCondition(const FField& Field, std::shared_ptr<FStoreLink> Link)
		{
			RequireFewLinkedConditions();
			if (FEnv* const Env = UserSearching())
			{
				std::ranges::move(ReachTerms(Env, Field.LinkedModel, ST_PERM_READ), std::back_inserter(Link->Terms));
			}
			else if (FEnv* const Marked = (GSearching != nullptr) ? GSearching : GRuleFor)
			{ // the system's own search, or the conditions of a rule, which hold whoever may read what they look at
				std::ranges::move(NotOnTheirWayOut(Marked, Field.LinkedModel), std::back_inserter(Link->Terms));
			}
			FStoreTerm Term;
			Term.Link = std::move(Link);
			return Term;
		}

		// A condition on the linked records of a field, or on what `Rest` of the path names of them.
		FStoreTerm LinkTerm(const FField& Field, const std::string& Where, std::string_view Rest, uint32_t OperatorCode, const st_value& Value)
		{
			std::shared_ptr<FStoreLink> Link = LinkToSearch(Field, Where);
			if (!Rest.empty())
			{ // "some linked record meets the rest of the path"
				Link->Terms.push_back(SearchTerm(Field.LinkedModel, Rest, OperatorCode, Value));
			}
			else
			{
				CompareList(*Link, Where, OperatorCode, Value);
			}
			return LinkedCondition(Field, std::move(Link));
		}

		// What a field without a value counts as when it is compared, as in Odoo: false, 0 or a text of no letters. Null:
		// the field's kind has no such value (a date, a link, a choice), and nothing is nothing.
		FVal EmptyValue(const FField& Field)
		{
			switch (Field.Type)
			{
				case ST_F_BOOL:
					return FVal::From(FValue(false).Raw);
				case ST_F_INT:
					return FVal::OfInt(0);
				case ST_F_FLOAT:
				case ST_F_MONETARY:
					return FVal::From(FValue(0.0).Raw);
				case ST_F_CHAR:
				case ST_F_TEXT:
				case ST_F_HTML:
					return FVal::From(FValue("").Raw);
				default:
					return FVal{};
			}
		}

		// The comparison `Term`, which the store asks of a value that is there, made to hold for records without one
		// as it does for the empty value: "done is false" finds what was never set, "amount is not 0" does not.
		FStoreTerm WithEmpties(FStoreTerm Term, const FVal& Empty)
		{
			const int Beside = Compare(Empty, Term.Value);
			const uint32_t Code = Term.OperatorCode;
			const bool bHolds = (Beside == 0 && (Code == ST_EQ || Code == ST_LE || Code == ST_GE)) || (Beside < 0 && (Code == ST_LT || Code == ST_LE)) || (Beside > 0 && (Code == ST_GT || Code == ST_GE));
			const bool bNotEmpty = Beside == 0 && Code == ST_NE;
			FStoreTerm Both;
			if (!bHolds && !bNotEmpty)
			{
				Both = std::move(Term);
				return Both; // the store says the same: no value is not "= 5" nor "> 5", and is "!= 5"
			}
			FStoreTerm Nothing;
			Nothing.Column = Term.Column;
			Nothing.OperatorCode = bHolds ? ST_EQ : ST_NE;
			Both.Group = bHolds ? FStoreTerm::Any : FStoreTerm::All;
			Both.Parts = {std::move(Term), std::move(Nothing)};
			return Both;
		}

		// Whether a condition looks for a piece of a text, or for a pattern.
		constexpr bool LooksForText(uint32_t OperatorCode) noexcept
		{
			return OperatorCode == ST_LIKE || OperatorCode == ST_ILIKE || OperatorCode == ST_NOT_LIKE || OperatorCode == ST_NOT_ILIKE || OperatorCode == ST_EQ_LIKE || OperatorCode == ST_EQ_ILIKE;
		}

		// A search for text in a field asks it of one that holds text, and a pattern does not end in \\, which would escape
		// nothing: PostgreSQL refuses both, and memory would answer them otherwise (305).
		void RequireTextSearch(const FField& Field, const std::string& Where, uint32_t OperatorCode, const st_value& Value)
		{
			if (!LooksForText(OperatorCode))
			{
				return;
			}
			const bool bHoldsText = Field.Type == ST_F_CHAR || Field.Type == ST_F_TEXT || Field.Type == ST_F_SELECTION || Field.Type == ST_F_HTML || Field.Type == ST_F_REFERENCE;
			if (!bHoldsText)
			{
				throw FError("searching for text in " + Where + " is not supported: it does not hold text");
			}
			if ((OperatorCode != ST_EQ_LIKE && OperatorCode != ST_EQ_ILIKE) || Value.type != ST_STR)
			{
				return;
			}
			const std::string_view Pattern = Detail::TextIn(Value);
			size_t Escapes = 0;
			for (auto Back = Pattern.rbegin(); Back != Pattern.rend() && *Back == '\\'; ++Back)
			{
				++Escapes;
			}
			if (Escapes % 2 == 1)
			{
				throw FError("the pattern searched for in " + Where + " ends with \\, which stands before nothing");
			}
		}

		// What a condition on this field compares with, as the field's own kind. False stands for "has none", as Odoo writes it.
		FVal WantedValue(const FModelClass* Model, const FField& Field, const st_value& Value)
		{
			// untested (without "Value.type == ST_BOOL"): the number 0 is what an empty number holds
			const bool bNone = Value.type == ST_NULL || (Value.type == ST_BOOL && (Detail::WholeIn(Value) == 0));
			return bNone ? EmptyValue(Field) : Checked(Model, Field, Value);
		}

		// A condition on a value the record keeps itself.
		FStoreTerm ValueTerm(const FModelClass* Model, const FField& Field, const std::string& Where, uint32_t OperatorCode, const st_value& Value)
		{
			FStoreTerm Term;
			Term.OperatorCode = OperatorCode;
			if (!Field.Stored())
			{
				throw FError(NotStoredToSearch(Field, Where));
			}
			Term.Column = Field.Column;
			RequireTextSearch(Field, Where, OperatorCode, Value);
			if (OperatorCode == ST_IN || OperatorCode == ST_NOT_IN)
			{
				if (Field.Type != ST_F_INT && Field.Type != ST_F_MANY2ONE)
				{
					throw FError("'in' on " + Where + " is not supported: it works on whole numbers and links");
				}
				Term.Ids = IdList(Where, Value);
			}
			else
			{
				if (Field.Type == ST_F_SELECTION && Value.type == ST_STR && LooksForText(OperatorCode))
				{ // a piece of a choice's word is no choice itself
					Term.Value = FVal::From(Value);
					RequireKeepable(Model, Field, Term.Value);
				}
				else
				{
					Term.Value = WantedValue(Model, Field, Value);
				}
				if (const FVal Empty = EmptyValue(Field); !Empty.IsNull())
				{
					Term = WithEmpties(std::move(Term), Empty);
				}
			}
			return Term;
		}

		// Whether a field holds a value of its own that is looked for among others as it is: not a number of a record or a whole
		// number, which has a list of its own (FStoreTerm::Ids), nor what the database compares no two of.
		bool IsPlainValue(const FField& Field) noexcept
		{
			return Field.Type != ST_F_INT && Field.Type != ST_F_MANY2ONE && !IsMany(Field.Type) && Field.Type != ST_F_BINARY && Field.Type != ST_F_JSON && (Field.SearchMethodId == 0U);
		}

		// One of these values, in a field that holds one of its own. Each is read as "=" reads it: false stands for "has none".
		FStoreTerm AmongValues(const FModelClass* Model, const FField& Field, const std::string& Where, TListView<const st_value> Values)
		{
			FStoreTerm Among;
			FStoreTerm OneOf;
			Among.OperatorCode = ST_IN;
			Among.Column = Field.Column;
			OneOf.Group = FStoreTerm::Any;
			for (const st_value& Value : Values)
			{
				FStoreTerm One = ValueTerm(Model, Field, Where, ST_EQ, Value);
				const bool bOrNone = One.Group == FStoreTerm::Any; // the empty value, or none (WithEmpties)
				FVal& Wanted = bOrNone ? One.Parts.front().Value : One.Value;
				if ((bOrNone || Wanted.IsNull()) && OneOf.Parts.empty())
				{
					FStoreTerm Nothing;
					Nothing.Column = Field.Column;
					Nothing.OperatorCode = ST_EQ;
					OneOf.Parts.push_back(std::move(Nothing));
				}
				if (!Wanted.IsNull())
				{
					Among.Values.push_back(std::move(Wanted));
				}
			}
			if (!Among.Values.empty())
			{
				OneOf.Parts.push_back(std::move(Among));
			}
			return OneOf;
		}

		// The field a search names. One kept from the user would tell what it holds, a guess at a time.
		const FField& SearchedField(const FModelClass* Model, const std::string& Name)
		{
			const int FieldPosition = RequirePointed(Model).Find(FindPermanentName(Name));
			if (FieldPosition < 0)
			{
				throw FError(NoSuchField(Model, Name));
			}
			const FField& Field = RequirePointed(Model).Fields.at(static_cast<size_t>(FieldPosition));
			if ((GSearching != nullptr) && (GAppsWords == 0))
			{
				RequireShown(GSearching, Model, Field);
			}
			return Field;
		}

		// The way to the delegated parent record that keeps `Field`, a condition on which applies there.
		FStoreTerm ToDelegatedParent(const FModelClass* Model, const FField& Field)
		{
			RequireFewLinkedConditions();
			FStoreTerm Term;
			Term.Link = std::make_shared<FStoreLink>();
			Term.Link->Kind = FStoreLink::Parent;
			Term.Link->Table = RequirePointed(Model).ModelRegistry->Get(Field.ParentModel)->Table;
			Term.Link->Column = RequirePointed(Model).RequireField(Field.ViaLink).Column;
			return Term;
		}

		// A condition on a field kept on the delegated parent record: it applies there. That record is one of its own: for a
		// user it counts only when they may read it, or a search would tell them what it holds a guess at a time (490).
		FStoreTerm ParentTerm(const FModelClass* Model, const FField& Field, std::string_view Path, uint32_t OperatorCode, const st_value& Value)
		{
			FModelClass* const Parent = RequirePointed(Model).ModelRegistry->Get(Field.ParentModel);
			FStoreTerm Term = ToDelegatedParent(Model, Field);
			Term.OperatorCode = OperatorCode;
			Term.Link->Terms.push_back(SearchTerm(Parent, Path, OperatorCode, Value));
			if (FEnv* const Env = UserSearching())
			{
				std::ranges::move(DelegateReachTerms(Env, Parent), std::back_inserter(Term.Link->Terms));
			}
			return Term;
		}

		// A condition on a link the record keeps itself: one to a record on its way out counts as no link, as it reads.
		FStoreTerm UnlessGoing(const FField& Field, FStoreTerm Term)
		{
			std::vector<FStoreTerm> Going = (GSearching != nullptr) ? LinksToOneOnItsWayOut(GSearching, Field) : std::vector<FStoreTerm>();
			FStoreTerm Both;
			if (Going.empty())
			{
				Both = std::move(Term);
				return Both;
			}
			const bool bNull = Term.Value.IsNull();
			const bool bFindsNone = Term.OperatorCode == ST_NOT_IN || (Term.OperatorCode == ST_EQ && bNull) || (Term.OperatorCode == ST_NE && !bNull);
			Both.Group = bFindsNone ? FStoreTerm::Any : FStoreTerm::All;
			if (!bFindsNone)
			{
				Going.front().Link->bNegate = true; // only of records whose link stays
			}
			Both.Parts = {std::move(Going.front()), std::move(Term)};
			return Both;
		}

		// A link to one of some records, or to one above or below them in their tree.
		FStoreTerm TreeTerm(const FField& Field, const std::string& Where, uint32_t OperatorCode, const st_value& Value)
		{
			if (Field.Type != ST_F_MANY2ONE || (Field.LinkedModel == nullptr) || !Field.Stored())
			{
				throw FError(Where + " is not a stored link to one record, so child_of and parent_of cannot be used on it");
			}
			FStoreTerm Term;
			Term.Column = Field.Column;
			Term.OperatorCode = ST_IN;
			Term.Ids = TreeIds(Field.LinkedModel, OperatorCode, Where, Value);
			return Term;
		}

	} // namespace

	namespace
	{
		TListView<const st_value> ValuesOf(const st_value& List)
		{
			return Detail::ListIn<st_value, ListOfValues>(List);
		}

		// One of these values, in "id" or a field that is asked for whole numbers or records: those go as one list. What is none
		// ("has none") is asked once, and any other value by itself, as is every one of a field whose app words its search.
		FStoreTerm AmongNumbers(FModelClass* Model, const std::string& Name, const st_value& List)
		{
			const int Place = RequirePointed(Model).Find(FindPermanentName(Name));
			const bool bByApp = Place >= 0 && (RequirePointed(Model).Fields.at(static_cast<size_t>(Place)).SearchMethodId != 0U);
			FStoreTerm OneOf;
			OneOf.Group = FStoreTerm::Any;
			std::vector<st_id> Numbers;
			bool bNone = false;
			for (const st_value& Value : ValuesOf(List))
			{
				const bool bEmpty = Value.type == ST_NULL || (Value.type == ST_BOOL && (Detail::WholeIn(Value) == 0));
				if (Value.type == ST_INT && !bByApp)
				{
					Numbers.push_back(Detail::WholeIn(Value));
				}
				else if (!bEmpty || !bNone)
				{
					OneOf.Parts.push_back(SearchTerm(Model, Name, ST_EQ, Value));
					bNone = bNone || bEmpty;
					RequireFewConditions(OneOf.Parts.size());
				}
			}
			if (!Numbers.empty())
			{
				OneOf.Parts.push_back(SearchTerm(Model, Name, ST_IN, FValue::Ids(Numbers).Raw));
			}
			return OneOf;
		}

		// A text looked for in the names of the records a field links to, as Odoo reads ('partner_id', 'ilike', 'acme'): one of them
		// has it in the field that stands for its name; with "not", none of them has.
		FStoreTerm NameTerm(const FModelClass* Model, const FField& Field, uint32_t OperatorCode, const st_value& Value)
		{
			if (Field.LinkedModel != nullptr && Field.LinkedModel->RecName == 0U)
			{
				throw FError("model '" + Field.LinkedModel->NameText + "' has no name field to search by");
			}
			const bool bNone = OperatorCode == ST_NOT_LIKE || OperatorCode == ST_NOT_ILIKE;
			uint32_t Has = OperatorCode;
			if (bNone)
			{
				Has = OperatorCode == ST_NOT_LIKE ? ST_LIKE : ST_ILIKE;
			}
			const st_term Named{.field = (Field.LinkedModel != nullptr) ? Field.LinkedModel->RecName : 0, .op = Has, .value = Value};
			return SomeLinkedTerm(Model, NameToText(Field.Name), bNone, st_domain{.terms = &Named, .n = 1, .limit = 0, .offset = 0, .norder = 0, .order = nullptr});
		}
	} // namespace

	// Turns one search condition on `Model` into what the store understands. `Path` is a
	// field name, "id", or a walk through relational fields ("line_ids.price").
	FStoreTerm SearchTerm(FModelClass* Model, std::string_view Path, uint32_t OperatorCode, const st_value& Value)
	{
		RequireShortPath(Path);
		const size_t DotAt = Path.find('.');
		const std::string Head(Path.substr(0, DotAt));
		const std::string_view Rest = DotAt == std::string_view::npos ? std::string_view() : Path.substr(DotAt + 1);
		const std::string Where = "'" + Model->NameText + "." + Head + "'";
		if (Head == "id")
		{
			if (!Rest.empty())
			{
				throw FError("'id' is a record's own number, not a link to other records");
			}
			if (Value.type == ListOfValues)
			{
				return AmongNumbers(Model, Head, Value);
			}
			return IdTerm(Model, Where, OperatorCode, Value);
		}
		const FField& Field = SearchedField(Model, Head);
		if (Field.bInherited)
		{
			return ParentTerm(Model, Field, Path, OperatorCode, Value);
		}
		if (Value.type == ListOfValues && Rest.empty())
		{
			return IsPlainValue(Field) ? AmongValues(Model, Field, Where, ValuesOf(Value)) : AmongNumbers(Model, Head, Value);
		}
		if ((Field.SearchMethodId != 0U) && Rest.empty())
		{
			return WordedByApp(Model, Field, OperatorCode, Value);
		}
		if (Field.Computed() && !Field.Stored())
		{
			throw FError(NotStoredToSearch(Field, Where));
		}
		if (Rest.empty() && (OperatorCode == ST_CHILD_OF || OperatorCode == ST_PARENT_OF))
		{
			return UnlessGoing(Field, TreeTerm(Field, Where, OperatorCode, Value));
		}
		const bool bRelational = Field.Type == ST_F_MANY2ONE || IsMany(Field.Type);
		if (!Rest.empty() && !bRelational)
		{
			throw FError(Where + " does not refer to other records, so '" + std::string(Path) + "' cannot be searched");
		}
		if (bRelational && Rest.empty() && LooksForText(OperatorCode))
		{
			return NameTerm(Model, Field, OperatorCode, Value);
		}
		if (bRelational && (!Rest.empty() || IsMany(Field.Type)))
		{
			return LinkTerm(Field, Where, Rest, OperatorCode, Value);
		}

		return UnlessGoing(Field, ValueTerm(Model, Field, Where, OperatorCode, Value));
	}

	namespace
	{

		// A condition, or several already put together, and how deep the groups in it go.
		struct FOpenCondition
		{
			FStoreTerm Term{};
			int Depth = 1;
		};

		// Puts two conditions together under an "and" or an "or".
		FOpenCondition Join(FStoreTerm::EGroup Group, FOpenCondition First, FOpenCondition Second)
		{
			FOpenCondition Entry;
			// "a or (b or c)" is one list of three: long lists stay flat however they were written.
			if (Second.Term.Group == Group && (First.Term.Group != Group || Second.Term.Parts.size() > First.Term.Parts.size()))
			{
				std::swap(First, Second);
			}
			if (First.Term.Group == Group)
			{
				Entry = std::move(First);
			}
			else
			{
				Entry.Term.Group = Group;
				Entry.Depth = First.Depth + 1;
				Entry.Term.Parts.push_back(std::move(First.Term));
			}
			if (Second.Term.Group == Group)
			{
				Entry.Depth = std::max(Entry.Depth, Second.Depth);
				for (FStoreTerm& Part : Second.Term.Parts)
				{
					Entry.Term.Parts.push_back(std::move(Part));
				}
			}
			else
			{
				Entry.Depth = std::max(Entry.Depth, Second.Depth + 1);
				Entry.Term.Parts.push_back(std::move(Second.Term));
			}
			return Entry;
		}

	} // namespace

	namespace
	{
		// Which terms an "any" before them reads on the records its field leads to, rather than on these.
		std::vector<bool> OnLinkedRecords(const st_domain& Domain, const std::vector<uint32_t>& Ends)
		{
			const TListView<const st_term> Terms = Detail::ListOf(Domain.terms, Domain.n);
			std::vector<bool> OnLinked(Domain.n, false);
			for (uint32_t Index = 0, Until = 0; Index < Domain.n; ++Index)
			{
				if (Index < Until)
				{
					OnLinked.at(Index) = true; // an "any" within one is read with the conditions it stands in
				}
				else if (Terms.at(Index).op == ST_ANY || Terms.at(Index).op == ST_NOT_ANY)
				{
					Until = Ends.at(Index + size_t{1});
				}
			}
			return OnLinked;
		}

		// "Some record `Path` leads to meets `Linked`" (with `bNone`: none does), as Odoo's "any" and "not any". Along a path
		// of several links it is asked of the last; on the way there a link leads to some record, as in any other path.
		// review: records archived on the far side count, as they do for a path ("line_ids.price"); Odoo leaves archived lines out,
		// which shows when a condition taken over from Odoo is compared with it
		FStoreTerm SomeLinkedTerm(const FModelClass* Model, std::string_view Path, bool bNone, const st_domain& Linked)
		{
			static thread_local int GLinkedDepth = 0; // "any" within "any": each one a query within a query
			const TForNow<int> Deeper(GLinkedDepth, GLinkedDepth + 1);
			const size_t DotAt = Path.find('.');
			const std::string Head(Path.substr(0, DotAt));
			const std::string_view Rest = DotAt == std::string_view::npos ? std::string_view() : Path.substr(DotAt + 1);
			const std::string Where = "'" + RequirePointed(Model).NameText + "." + Head + "'";
			if (GLinkedDepth > 8)
			{
				throw FError("the search conditions go through \"any\" more than 8 times within one another");
			}
			if (Head == "id")
			{
				throw FError("'id' is a record's own number, not a link to other records, so \"any\" cannot be used on it");
			}
			const FField& Field = SearchedField(Model, Head);
			if (Field.bInherited)
			{
				FStoreTerm Term = ToDelegatedParent(Model, Field);
				Term.Link->Terms.push_back(SomeLinkedTerm(RequirePointed(Model).ModelRegistry->Get(Field.ParentModel), Path, bNone, Linked));
				return Term;
			}
			if (Field.Type != ST_F_MANY2ONE && !IsMany(Field.Type))
			{
				throw FError(Where + " does not refer to other records, so \"any\" cannot be used on it");
			}
			if (Field.Computed() && !Field.Stored())
			{
				throw FError(NotStoredToSearch(Field, Where));
			}
			std::shared_ptr<FStoreLink> Link = LinkToSearch(Field, Where);
			if (!Rest.empty())
			{
				Link->Terms.push_back(SomeLinkedTerm(Field.LinkedModel, Rest, bNone, Linked));
			}
			else
			{
				bool bArchivedToo = true; // what is asked of the linked records leaves this search's own archived ones be
				Link->Terms = ConditionTerms(Field.LinkedModel, Linked, bArchivedToo);
				Link->bNegate = bNone;
			}
			return LinkedCondition(Field, std::move(Link));
		}

		// The condition read last, which an "and", "or" or "not" before it applies to.
		FOpenCondition TakeLast(std::vector<FOpenCondition>& Stack)
		{
			if (Stack.empty())
			{
				throw FError(R"(the search conditions are incomplete: an "and", "or" or "not" has nothing after it to apply to)");
			}
			FOpenCondition Top = std::move(Stack.back());
			Stack.pop_back();
			return Top;
		}

		// The "any" or "not any" at `Index`, with the condition after it, which `Ends` says where it ends.
		FStoreTerm LinkedConditionAt(const FModelClass* Model, const st_domain& Domain, uint32_t Index, const std::vector<uint32_t>& Ends)
		{
			const size_t First = Index + size_t{1};
			const size_t End = Ends.at(First);
			if (End > Domain.n)
			{
				throw FError("the search conditions are incomplete: an \"any\" has no conditions after it to apply to");
			}
			const TListView<const st_term> Terms = Detail::ListOf(Domain.terms, Domain.n);
			const TListView<const st_term> After = Terms.subspan(First).first(End - First);
			const st_domain Linked{.terms = After.data(), .n = NumberAs<uint32_t>(After.size()), .limit = 0, .offset = 0, .norder = 0, .order = nullptr};
			const st_term& Term = Terms.at(Index);
			return SomeLinkedTerm(Model, NameToText(Term.field), Term.op == ST_NOT_ANY, Linked);
		}
	} // namespace

	void RequireFewConditions(size_t Count)
	{
		constexpr size_t Most = 5000; // no screen and no app comes near this many
		if (Count > Most)
		{
			throw FError("a search takes at most " + std::to_string(Most) + " conditions, the words between them counted; this one has " + std::to_string(Count) + " or more");
		}
	}

	namespace
	{
		// What was asked for, condition by condition, as the store understands it: all must hold.
		// An "and", "or" or "not" stands before the conditions it applies to, so the
		// list is read from its end: what each one applies to is then already known.
		// `bArchivedToo` is set when one of them names "active" or asks for archived records.
		std::vector<FStoreTerm> ConditionTerms(FModelClass* Model, const st_domain& Domain, bool& bArchivedToo)
		{
			RequireFewConditions(Domain.n);
			const TListView<const st_term> Terms = Detail::ListOf(Domain.terms, Domain.n);
			const std::vector<uint32_t> Ends = ConditionEnds(Domain.n, [Terms](uint32_t Index)
			{ return Terms.at(Index).op; });
			const std::vector<bool> OnLinked = OnLinkedRecords(Domain, Ends);
			std::vector<FOpenCondition> Stack;
			static const st_name ActiveName = MakePermanentName("active");
			const auto Pop = [&Stack]()
			{ return TakeLast(Stack); };
			for (uint32_t Index = Domain.n; Index-- > 0;)
			{
				const st_term& Term = Terms.at(Index);
				FOpenCondition Entry;
				if (OnLinked.at(Index))
				{
					continue; // read by the "any" before it, on the records its field leads to
				}
				if (Term.op == ST_ANY || Term.op == ST_NOT_ANY)
				{
					Entry.Term = LinkedConditionAt(Model, Domain, Index, Ends);
				}
				else if (Term.op == ST_AND || Term.op == ST_OR)
				{
					FOpenCondition First = Pop();
					FOpenCondition Second = Pop();
					Entry = Join(Term.op == ST_AND ? FStoreTerm::All : FStoreTerm::Any, std::move(First), std::move(Second));
				}
				else if (Term.op == ST_NOT)
				{
					FOpenCondition Part = Pop();
					Entry.Term.Group = FStoreTerm::Not;
					Entry.Depth = Part.Depth + 1;
					Entry.Term.Parts.push_back(std::move(Part.Term));
				}
				else if (Term.op == ST_TRUE || Term.op == ST_WITH_ARCHIVED)
				{
					Entry.Term.Group = FStoreTerm::All; // every one of no conditions holds
					bArchivedToo = bArchivedToo || Term.op == ST_WITH_ARCHIVED;
				}
				else
				{
					bArchivedToo = bArchivedToo || Term.field == ActiveName;
					Entry.Term = SearchTerm(Model, NameToText(Term.field), Term.op, Term.value);
				}
				if (Entry.Depth > 64)
				{
					throw FError("the search conditions are nested too deeply");
				}
				Stack.push_back(std::move(Entry));
			}
			std::vector<FStoreTerm> Out;
			std::ranges::transform(std::views::reverse(Stack), std::back_inserter(Out), [](FOpenCondition& Entry) noexcept
			{ return std::move(Entry.Term); });
			return Out;
		}

		// Whether a comparison is of one value with the field's own: not a search for text in it, nor among a list or in a tree.
		constexpr bool ComparesValues(uint32_t OperatorCode) noexcept
		{
			return OperatorCode == ST_EQ || OperatorCode == ST_NE || OperatorCode == ST_LT || OperatorCode == ST_LE || OperatorCode == ST_GT || OperatorCode == ST_GE;
		}

		// A condition on a computed field, as the app's own search method words it: with other fields. The method is handed a value
		// compared with as a stored field's condition has it (701): a date as a date, "not set" as what an empty field holds.
		FStoreTerm WordedByApp(FModelClass* Model, const FField& Field, uint32_t OperatorCode, const st_value& Value)
		{
			const std::string Where = "'" + Model->NameText + "." + NameToText(Field.Name) + "'";
			FEnv* const Env = GSearching;
			if (Env == nullptr)
			{
				throw FError("searching on " + Where + " asks a method, which a rule cannot");
			}
			if (GAppsWords == 8)
			{
				throw FError("searching on " + Where + " never ends: '" + Field.SearchMethod + "' gives a condition on the field itself");
			}
			const FWatch Everything(Env);
			const FRecordset None(Env->Raw(), st_rs{.cache = &Env->Cache(Model)->Abi, .rows = nullptr, .n = 0, .reserved = 0});
			const bool bOfItsKind = ComparesValues(OperatorCode) && !IsMany(Field.Type);
			const FVal Wanted = bOfItsKind ? WantedValue(Model, Field, Value) : FVal(); // held while the method runs
			const int64_t Asked = OperatorCode;
			const FValue Said = None.CallDynamic(Field.SearchMethod, {FValue(Asked), FValue(bOfItsKind ? Wanted.View() : Value)});
			if (Said.Raw.type != ST_PTR)
			{
				throw FError("searching on " + Where + " is not supported this way: '" + Field.SearchMethod + "' gave no conditions");
			}
			bool bArchivedToo = false; // only the conditions of the search itself decide that
			FStoreTerm Term;
			const TForNow<int> OneMore(GAppsWords, GAppsWords + 1);
			Term.Parts = ConditionTerms(Model, RequirePointed(Detail::PointedAtBy<st_domain>(Said.Raw)), bArchivedToo);
			Term.Group = FStoreTerm::All;
			return Term;
		}
	} // namespace

	// The conditions of a search, with those that always hold for this user: archived records out of sight, the
	// record rules; and for everybody, records on their way out. All must hold.
	std::vector<FStoreTerm> SearchTerms(FEnv* Env, FModelClass* Model, const st_domain& Domain)
	{
		if (Model->bAbstract)
		{
			throw FError("model '" + Model->NameText + "' is abstract and cannot be searched");
		}
		const bool bChecked = (Env != nullptr) && !Env->bAsSystem; // a user's search: the right to read, and the record rules
		if (bChecked)
		{
			RequireRight(Env, Model, ST_PERM_READ);
		}
		// For the length of this search: what it is for, and that its conditions are the caller's.
		const TForNow<FEnv*> SearchingFor(GSearching, Env);
		const TForNow<int> CallersWords(GAppsWords, 0);
		const TForNow<size_t> FoundInTrees(GTreeIds, GTreeIds); // goes on from what the searches around it hold
		const TForNow<size_t> LinkedHere(GLinkedConditions, 0);
		// Set once the conditions name "active" themselves or ask for archived records; the context can ask too.
		bool bArchivedToo = Model->ActiveSlot < 0 || (Env == nullptr) || AsksForArchived(Env);
		std::vector<FStoreTerm> Terms = ConditionTerms(Model, Domain, bArchivedToo);
		if (!bArchivedToo)
		{ // archived records stay out of sight
			FStoreTerm Active;
			Active.Column = Model->Fields.at(static_cast<size_t>(Model->ActiveSlot)).Column;
			Active.OperatorCode = ST_EQ;
			Active.Value.Type = ST_BOOL;
			Active.Value.IntValue = 1;
			Terms.push_back(std::move(Active));
		}
		if ((Env != nullptr) && !Model->OffRecords.empty())
		{ // a switched-off app's records stay out of sight, archived or not
			FStoreTerm Off;
			Off.Column = "id";
			Off.OperatorCode = ST_NOT_IN;
			Off.Ids = Model->OffRecords;
			Terms.push_back(std::move(Off));
		}
		if (Env != nullptr)
		{
			// speed: the rules are turned into store conditions again at every search; per
			// environment they change only with the user's access or the context's company.
			std::ranges::move(ReachTerms(Env, Model, ST_PERM_READ), std::back_inserter(Terms));
		}
		return Terms;
	}

	std::vector<FStoreTerm> RuleStoreTerms(FEnv* Env, FModelClass* Model, const st_domain& Domain)
	{
		const TForNow<FEnv*> RuleFor(GRuleFor, Env);
		return SearchTerms(nullptr, Model, Domain);
	}

	namespace
	{
		// Whether a record is there, asked while records are made together: along with the others their values link to, once each
		// (FMadeTogether::FWhoMay, of nobody). A thousand lines name the same few products and places.
		bool IsThereTogether(FEnv& Env, const FModelClass& Model, st_id One)
		{
			const auto IsCertain = [&](st_id Id)
			{ return Env.Transaction.IsThere(&Model, Id); };
			if (IsCertain(One)) // untested (never so): one made here is then sent to storage to be asked for, which is only slower
			{
				return true;
			}
			FMadeTogether& Made = RequirePointed(Env.CreatedInBatch);
			const FMadeTogether::FWhoMay There{.Model = &Model, .Uid = 0, .Perm = 0, .Epoch = 0};
			std::vector<st_id> Unknown = Made.NamedOf(&Model);
			std::erase_if(Unknown, IsCertain);
			if (std::ranges::find(Unknown, One) == Unknown.end())
			{
				Unknown.push_back(One);
			}
			Made.TakeAllowed(There, Unknown);
			if (std::ranges::find(Unknown, One) == Unknown.end())
			{
				return true;
			}
			FStoreTerm Among;
			Among.Column = "id";
			Among.OperatorCode = ST_IN;
			Among.Ids = std::move(Unknown);
			// access: the caller's own search has no other condition, so whoever asks may know of every record
			const std::vector<st_id> Found = Env.Store().Search(Model.Table, {Among}, FStorePage{});
			Made.KeepAllowed(There, Found);
			return std::ranges::find(Found, One) != Found.end();
		}

		FFoundIds FindIds(FEnv* Env, FModelClass* InModel, const st_domain& Domain, const FEnv::FSearchStart& Start, bool bTakeFree)
		{
			FModelClass& Model = RequirePointed(InModel);
			const std::vector<FStoreTerm> Terms = SearchTerms(Env, &Model, Domain);
			FEnv& Asking = RequirePointed(Env);
			const uint64_t AskedIn = Asking.Access.Epoch(); // the access the rules were made under: they come last, from a plan held
			for (const st_order& Order : Detail::ListOf(Domain.order, Domain.norder))
			{ // the order of the answer would tell it too
				if (const int FieldPosition = Model.Find(Order.field); FieldPosition >= 0)
				{
					RequireShown(Env, &Model, Model.Fields.at(static_cast<size_t>(FieldPosition)), " to order by");
				}
			}
			FStorePage Page = SearchPage(Env, &Model, Domain, Start);
			Page.bTakeFree = bTakeFree;
			Page.Held = CountedPage(Env).Held; // any number may be found: they count as they come; untested (without): refused all the same, once they are browsed
			if (const st_id One = Asking.CreatedInBatch == nullptr ? 0 : OnlyOneAsked(Terms, Page); One != 0)
			{
				return FFoundIds{.Ids = IsThereTogether(Asking, Model, One) ? std::vector<st_id>{One} : std::vector<st_id>{}, .AskedIn = AskedIn};
			}
			// access: SearchTerms added the record rules
			return FFoundIds{.Ids = Asking.Store().Search(Model.Table, Terms, Page), .AskedIn = AskedIn};
		}
	} // namespace

	FFoundIds SearchIds(FEnv* Env, FModelClass* Model, const st_domain& Domain)
	{
		Flush(Env); // what waits is settled first: the conditions may ask the database themselves (child_of), as the search does
		// Taken before the conditions, whose own searches (child_of under record rules) must not start where this one does
		const FEnv::FSearchStart Start = std::exchange(Env->SearchStart, {});
		return FindIds(Env, Model, Domain, Start, false);
	}

	st_rs RecordsFound(FEnv* Env, FModelClass* Model, const FFoundIds& Found)
	{
		FCache* Cache = RequirePointed(Env).Cache(Model);
		RequireRoomFor(Env, Cache, Found.Ids.size());
		const st_rs Records = Browse(Env, Cache, Found.Ids.data(), NumberAs<uint32_t>(Found.Ids.size()));
		if (Found.AskedIn)
		{
			MarkSeen(Env, Cache, Records, *Found.AskedIn);
		}
		return Records;
	}

	st_rs FoundRecords(FEnv* Env, FCache* Cache, const st_domain& Domain, const FEnv::FSearchStart& Start, bool bTakeFree)
	{
		return RecordsFound(Env, Cache->ModelClass, FindIds(Env, Cache->ModelClass, Domain, Start, bTakeFree));
	}

	st_rs STRATA_CALL BaseSearch(st_call* Call, st_domain Domain) noexcept
	{
		const FEntry Env = Enter(Call->env);
		try
		{
			FModelClass* const Model = CacheOf(Call->self.cache)->ModelClass;
			return RecordsFound(Env, Model, SearchIds(Env, Model, Domain));
		}
		catch (const std::exception& Exception)
		{
			Env->Fail(Exception);
		}
		return st_rs{};
	}

	int64_t STRATA_CALL BaseSearchCount(st_call* Call, st_domain Domain) noexcept
	{
		const FEntry Env = Enter(Call->env);
		try
		{
			FModelClass* Model = CacheOf(Call->self.cache)->ModelClass;
			Flush(Env); // before the conditions, as for a search
			const std::vector<FStoreTerm> Terms = SearchTerms(Env, Model, Domain);
			// access: SearchTerms added the record rules
			return Env->Store().Count(Model->Table, Terms, Domain.limit);
		}
		catch (const std::exception& Exception)
		{
			Env->Fail(Exception);
		}
		return 0;
	}

	st_str STRATA_CALL BaseDisplayName(st_call* Call) noexcept
	{
		const FEntry Env = Enter(Call->env);
		try
		{
			if (Call->self.n == 0)
			{
				return st_str{.ptr = "", .len = 0};
			}
			RequireRowsThere(Call->self);
			FCache* Cache = CacheOf(Call->self.cache);
			const FModelClass& Model = RequirePointed(Cache->ModelClass);
			if (Model.RecName != 0U)
			{
				st_value Value = Detail::NoValue();
				if (!CellGet(Env, Cache, Detail::RowsOf(Call->self).at(0), Model.RequireSlot(Model.RecName), &Value))
				{
					return st_str{.ptr = "", .len = 0};
				}
				if (Value.type == ST_STR && Value.len > 0)
				{
					const std::string_view Name = Detail::TextIn(Value);
					return st_str{.ptr = Name.data(), .len = Name.size()};
				}
				if (Value.type == ST_REF)
				{ // named by a link, as a stock line by its product: the name of what it leads to, which a link shows to everybody who sees it
					const st_id Id = Detail::WholeIn(Value);
					FCache* const Linked = Env->Cache(Model.Fields.at(Model.RequireSlot(Model.RecName)).LinkedModel);
					const st_blob* Kept = Env->Blob(Base::DisplayName(FRecordset(Env->Raw(), Browse(Env, Linked, &Id, 1)).Sudo()));
					return st_str{.ptr = std::data(Kept->data), .len = Kept->len};
				}
			}
			const st_blob* Blob = Env->Blob(Model.NameText + "," + std::to_string(Detail::IdAt(Call->self, 0)));
			return st_str{.ptr = std::data(Blob->data), .len = Blob->len};
		}
		catch (const std::exception& Exception)
		{
			Env->Fail(Exception);
		}
		return st_str{.ptr = "", .len = 0};
	}

} // namespace Strata::Core
