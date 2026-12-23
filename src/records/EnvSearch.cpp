// The base model's search: a domain turned into what the storage is asked.
#include "access/Access.h"

#include "models/ParentPaths.h"
#include "records/EnvParts.h"

#include <algorithm>
#include <iterator>
#include <unordered_set>
#include <utility>

namespace Strata::Core
{

	namespace
	{

		std::vector<st_id> IdList(const std::string& Where, const st_value& Value)
		{
			std::vector<st_id> Ids;
			if (Value.type == ST_IDS)
			{
				Ids.assign(Value.u.ids, Value.u.ids + Value.len);
			}
			else if (Value.type == ST_INT || Value.type == ST_REF)
			{
				Ids.push_back(Value.u.i);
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

		// For the length of one search: what it is for, and that its conditions are the caller's.
		struct FSearchingFor
		{
			FEnv* Before = GSearching;
			int WordsBefore = std::exchange(GAppsWords, 0);
			explicit FSearchingFor(FEnv* Env)
			{
				GSearching = Env;
			}
			~FSearchingFor()
			{
				GSearching = Before;
				GAppsWords = WordsBefore;
			}
		};

		// The records one step below these in the tree, or above them.
		std::vector<st_id> NextInTree(FEnv* Env, FModelClass* Tree, const FField& Parent, bool bBelow, const std::vector<st_id>& From)
		{
			if (bBelow)
			{
				FStoreTerm Below;
				Below.Column = Parent.Column;
				Below.OperatorCode = ST_IN;
				Below.Ids = From;
				// access: TreeIds keeps what may be read, and the search the ids go into is narrowed by the rules
				return Env->Store().Search(Tree->Table, {Below}, FStorePage{});
			}
			std::vector<st_id> Next;
			FCache* Cache = Env->Cache(Tree);
			for (st_id Id : From)
			{
				st_value Above{};
				if (!CellGet(Env, Cache, Cache->Row(Id), Parent.Slot, &Above))
				{
					Env->Abi.error = 0; // no such record: it has nothing above it
					continue;
				}
				if (Above.type == ST_REF)
				{
					Next.push_back(Above.u.i);
				}
			}
			return Next;
		}

		// The given records with all those below them (child_of) or above them
		// (parent_of) in the tree that the model's parent field makes (_parent_name, "parent_id" unless it names another). A user's own search goes only by way of records they
		// may read: what stands below or above a hidden one would tell that there is one.
		std::vector<st_id> TreeIds(FModelClass* Tree, uint32_t OperatorCode, const std::string& Where, const st_value& Value)
		{
			FEnv* Env = GSearching;
			if (!Env)
			{
				throw FError("child_of and parent_of cannot be used in a rule");
			}
			const int Parent = Tree->Find(Tree->TreeParent());
			if (Parent < 0 || Tree->Fields[static_cast<size_t>(Parent)].LinkedModel != Tree || !Tree->Fields[static_cast<size_t>(Parent)].Stored())
			{
				throw FError("model '" + Tree->NameText + "' has no '" + NameToText(Tree->TreeParent()) + "' that makes a tree of its records, so child_of and parent_of cannot be used on it");
			}
			if (!GAppsWords)
			{ // what is found by the tree tells who stands below whom
				RequireRight(Env, Tree, ST_PERM_READ);
			}
			const bool bOwnWords = !GAppsWords && HasRecordRules(Env, Tree, ST_PERM_READ); // untested (without "HasRecordRules(Env, Tree, ST_PERM_READ)"): of a model without rules everything is readable: asked for nothing
			if (Tree->bParentStore && !bOwnWords)                                          // untested (never so): the walk below finds the same, a level at a time
			{                                                                              // access: none needed, as for the walk below: without rules on the model the user may read every record in it
				return TreeByPath(Env->Store(), *Tree, IdList(Where, Value), OperatorCode == ST_CHILD_OF);
			}
			std::vector<st_id> All = IdList(Where, Value);
			if (bOwnWords)
			{
				All = ReadableOf(Env, Tree, All);
			}
			std::unordered_set<st_id> Seen(All.begin(), All.end());
			std::vector<st_id> Frontier = All;
			while (!Frontier.empty())
			{
				std::vector<st_id> Next = NextInTree(Env, Tree, Tree->Fields[static_cast<size_t>(Parent)], OperatorCode == ST_CHILD_OF, Frontier);
				if (bOwnWords)
				{
					Next = ReadableOf(Env, Tree, Next);
				}
				Frontier.clear();
				for (st_id Id : Next)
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

		FStorePage SearchPage(FEnv* Env, FModelClass* Model, const st_domain& Domain, const FEnv::FSearchStart& Start)
		{
			FStorePage Page;
			Page.Limit = Domain.limit;
			Page.Offset = Domain.offset;
			const FMayFollow MayFollow = [Env](const FModelClass* Linked)
			{ return MayOrderThrough(Env, Linked); };
			if (Domain.norder)
			{
				for (uint32_t Index = 0; Index < Domain.norder; ++Index)
				{
					AddOrder(Model, Domain.order[Index].field, Domain.order[Index].desc != 0, Page.Order, 0, MayFollow);
				}
			}
			else
			{
				bool bAllShown = true;
				const std::string Shown = OrderShownTo(Env, Model, bAllShown);
				Page.Order = ParseOrder(Model, bAllShown ? std::string_view(Model->OrderSpec) : std::string_view(Shown), 0, MayFollow); // speed: parsed for each search; Model->Order is the system's
			}
			Page.Order.push_back({"id", false, {}});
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
		const FVal* Test = Env ? Env->ContextValue(ActiveTest) : nullptr;
		return Test && Test->Type == ST_BOOL && !Test->IntValue;
	}

	static FStoreTerm WordedByApp(FModelClass* Model, const FField& Field, uint32_t OperatorCode, const st_value& Value);

	// Why a field that is not stored cannot be searched, and what to search instead.
	static std::string NotStoredToSearch(const FField& Field, const std::string& Where)
	{
		const std::string Refused = "searching on " + Where + " is not supported: it is not stored";
		if (Field.SumOf.empty())
		{
			return Refused + (Field.Computed() ? " (declare it with .stored() to search on it)" : "");
		}
		const std::string Children = NameToText(Field.SumOf[0]);
		const std::string Number = Field.SumOf.size() == 2 ? NameToText(Field.SumOf[1]) : "id";
		return Refused + ", but added up from its children when read: search the children instead, as [('" + Children + "." + Number + "', '>=', 100)]";
	}
	static FStoreTerm SomeLinkedTerm(FModelClass* Model, std::string_view Path, bool bNone, const st_domain& Linked);
	static std::vector<FStoreTerm> ConditionTerms(FModelClass* Model, const st_domain& Domain, bool& bArchivedToo);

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
				if (Value.type != ST_INT && Value.type != ST_REF && Value.type != ST_NULL)
				{
					throw FError("searching on 'id' takes a record id");
				}
				Term.Value = FVal::From(Value);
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
				Link->Column = Field.LinkedModel->Fields[static_cast<size_t>(Field.LinkedModel->Find(Field.Inverse))].Column;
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
			if (Value.type == ST_NULL || (Value.type == ST_BOOL && !Value.u.i))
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
		FEnv* UserSearching()
		{
			return GSearching && !GSearching->bAsSystem ? GSearching : nullptr;
		}

		// The way to the records a field links to, for a condition on them, for a user who may read such records.
		std::shared_ptr<FStoreLink> LinkToSearch(const FField& Field, const std::string& Where)
		{
			if (!Field.LinkedModel)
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
			if (FEnv* const Env = UserSearching())
			{
				std::ranges::move(ReachTerms(Env, Field.LinkedModel, ST_PERM_READ), std::back_inserter(Link->Terms));
			}
			else if (FEnv* const Marked = GSearching ? GSearching : GRuleFor)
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
			if (!bHolds && !bNotEmpty)
			{
				return Term; // the store says the same: no value is not "= 5" nor "> 5", and is "!= 5"
			}
			FStoreTerm Nothing;
			Nothing.Column = Term.Column;
			Nothing.OperatorCode = bHolds ? ST_EQ : ST_NE;
			FStoreTerm Both;
			Both.Group = bHolds ? FStoreTerm::Any : FStoreTerm::All;
			Both.Parts = {std::move(Term), std::move(Nothing)};
			return Both;
		}

		// A search for text in a field asks it of one that holds text, and a pattern does not end in \\, which would escape
		// nothing: PostgreSQL refuses both, and memory would answer them otherwise (305).
		void RequireTextSearch(const FField& Field, const std::string& Where, uint32_t OperatorCode, const st_value& Value)
		{
			const bool bPart = OperatorCode == ST_LIKE || OperatorCode == ST_ILIKE || OperatorCode == ST_NOT_LIKE || OperatorCode == ST_NOT_ILIKE;
			const bool bPattern = OperatorCode == ST_EQ_LIKE || OperatorCode == ST_EQ_ILIKE;
			if (!bPart && !bPattern)
			{
				return;
			}
			const bool bHoldsText = Field.Type == ST_F_CHAR || Field.Type == ST_F_TEXT || Field.Type == ST_F_SELECTION || Field.Type == ST_F_HTML || Field.Type == ST_F_REFERENCE;
			if (!bHoldsText)
			{
				throw FError("searching for text in " + Where + " is not supported: it does not hold text");
			}
			if (!bPattern || Value.type != ST_STR)
			{
				return;
			}
			const std::string_view Pattern(Value.u.s, Value.len);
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

		// A condition on a value the record keeps itself.
		FStoreTerm ValueTerm(FModelClass* Model, const FField& Field, const std::string& Where, uint32_t OperatorCode, const st_value& Value)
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
				// False stands for "has none", as Odoo writes it.
				const FVal Empty = EmptyValue(Field);
				// untested (without "Value.type == ST_BOOL"): the number 0 is what an empty number holds
				const bool bNone = Value.type == ST_NULL || (Value.type == ST_BOOL && !Value.u.i);
				Term.Value = bNone ? Empty : Checked(Model, Field, Value);
				if (!Empty.IsNull())
				{
					return WithEmpties(std::move(Term), Empty);
				}
			}
			return Term;
		}

		// The field a search names. One kept from the user would tell what it holds, a guess at a time.
		const FField& SearchedField(const FModelClass* Model, const std::string& Name)
		{
			const int FieldPosition = Model->Find(FindPermanentName(Name));
			if (FieldPosition < 0)
			{
				throw FError(NoSuchField(Model, Name));
			}
			const FField& Field = Model->Fields[static_cast<size_t>(FieldPosition)];
			if (GSearching && !GAppsWords)
			{
				RequireShown(GSearching, Model, Field);
			}
			return Field;
		}

		// The way to the delegated parent record that keeps `Field`, a condition on which applies there.
		FStoreTerm ToDelegatedParent(const FModelClass* Model, const FField& Field)
		{
			FStoreTerm Term;
			Term.Link = std::make_shared<FStoreLink>();
			Term.Link->Kind = FStoreLink::Parent;
			Term.Link->Table = Model->ModelRegistry->Get(Field.ParentModel)->Table;
			Term.Link->Column = Model->Fields[static_cast<size_t>(Model->Find(Field.ViaLink))].Column;
			return Term;
		}

		// A condition on a field kept on the delegated parent record: it applies there.
		FStoreTerm ParentTerm(const FModelClass* Model, const FField& Field, std::string_view Path, uint32_t OperatorCode, const st_value& Value)
		{
			FStoreTerm Term = ToDelegatedParent(Model, Field);
			Term.OperatorCode = OperatorCode;
			Term.Link->Terms.push_back(SearchTerm(Model->ModelRegistry->Get(Field.ParentModel), Path, OperatorCode, Value));
			return Term;
		}

		// A condition on a link the record keeps itself: one to a record on its way out counts as no link, as it reads.
		FStoreTerm UnlessGoing(const FField& Field, FStoreTerm Term)
		{
			std::vector<FStoreTerm> Going = GSearching ? LinksToOneOnItsWayOut(GSearching, Field) : std::vector<FStoreTerm>();
			if (Going.empty())
			{
				return Term;
			}
			const bool bNull = Term.Value.IsNull();
			const bool bFindsNone = Term.OperatorCode == ST_NOT_IN || (Term.OperatorCode == ST_EQ && bNull) || (Term.OperatorCode == ST_NE && !bNull);
			FStoreTerm Both;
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
			if (Field.Type != ST_F_MANY2ONE || !Field.LinkedModel || !Field.Stored())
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

	// Turns one search condition on `Model` into what the store understands. `Path` is a
	// field name, "id", or a walk through relational fields ("line_ids.price").
	FStoreTerm SearchTerm(FModelClass* Model, std::string_view Path, uint32_t OperatorCode, const st_value& Value)
	{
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
			return IdTerm(Model, Where, OperatorCode, Value);
		}
		const FField& Field = SearchedField(Model, Head);
		if (Field.bInherited)
		{
			return ParentTerm(Model, Field, Path, OperatorCode, Value);
		}
		if (Field.SearchMethodId && Rest.empty())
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
			FStoreTerm Term;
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

	// Which terms an "any" before them reads on the records its field leads to, rather than on these.
	static std::vector<bool> OnLinkedRecords(const st_domain& Domain, const std::vector<uint32_t>& Ends)
	{
		std::vector<bool> OnLinked(Domain.n, false);
		for (uint32_t Index = 0, Until = 0; Index < Domain.n; ++Index)
		{
			if (Index < Until)
			{
				OnLinked[Index] = true; // an "any" within one is read with the conditions it stands in
			}
			else if (Domain.terms[Index].op == ST_ANY || Domain.terms[Index].op == ST_NOT_ANY)
			{
				Until = Ends[Index + 1];
			}
		}
		return OnLinked;
	}

	// "Some record `Path` leads to meets `Linked`" (with `bNone`: none does), as Odoo's "any" and "not any". Along a path
	// of several links it is asked of the last; on the way there a link leads to some record, as in any other path.
	// review: records archived on the far side count, as they do for a path ("line_ids.price"); Odoo leaves them out
	static FStoreTerm SomeLinkedTerm(FModelClass* Model, std::string_view Path, bool bNone, const st_domain& Linked)
	{
		static thread_local int GLinkedDepth = 0; // "any" within "any": each one a query within a query
		struct FDeeper
		{
			FDeeper()
			{
				++GLinkedDepth;
			}
			~FDeeper()
			{
				--GLinkedDepth;
			}
		} Deeper;
		const size_t DotAt = Path.find('.');
		const std::string Head(Path.substr(0, DotAt));
		const std::string_view Rest = DotAt == std::string_view::npos ? std::string_view() : Path.substr(DotAt + 1);
		const std::string Where = "'" + Model->NameText + "." + Head + "'";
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
			Term.Link->Terms.push_back(SomeLinkedTerm(Model->ModelRegistry->Get(Field.ParentModel), Path, bNone, Linked));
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
	static FOpenCondition TakeLast(std::vector<FOpenCondition>& Stack)
	{
		if (Stack.empty())
		{
			throw FError("the search conditions are incomplete: an \"and\", \"or\" or \"not\" has nothing after it to apply to");
		}
		FOpenCondition Top = std::move(Stack.back());
		Stack.pop_back();
		return Top;
	}

	// The "any" or "not any" at `Index`, with the condition after it, which `Ends` says where it ends.
	static FStoreTerm LinkedConditionAt(FModelClass* Model, const st_domain& Domain, uint32_t Index, const std::vector<uint32_t>& Ends)
	{
		if (Ends[Index + 1] > Domain.n)
		{
			throw FError("the search conditions are incomplete: an \"any\" has no conditions after it to apply to");
		}
		const st_domain Linked{Domain.terms + Index + 1, Ends[Index + 1] - Index - 1, 0, 0, 0, nullptr};
		const st_term& Term = Domain.terms[Index];
		return SomeLinkedTerm(Model, NameToText(Term.field), Term.op == ST_NOT_ANY, Linked);
	}

	// What was asked for, condition by condition, as the store understands it: all must hold.
	// An "and", "or" or "not" stands before the conditions it applies to, so the
	// list is read from its end: what each one applies to is then already known.
	// `bArchivedToo` is set when one of them names "active" or asks for archived records.
	static std::vector<FStoreTerm> ConditionTerms(FModelClass* Model, const st_domain& Domain, bool& bArchivedToo)
	{
		const std::vector<uint32_t> Ends = ConditionEnds(Domain.n, [&Domain](uint32_t Index)
		{ return Domain.terms[Index].op; });
		const std::vector<bool> OnLinked = OnLinkedRecords(Domain, Ends);
		std::vector<FOpenCondition> Stack;
		static const st_name ActiveName = MakePermanentName("active");
		const auto Pop = [&Stack]()
		{ return TakeLast(Stack); };
		for (uint32_t Index = Domain.n; Index-- > 0;)
		{
			const st_term& Term = Domain.terms[Index];
			FOpenCondition Entry;
			if (OnLinked[Index])
			{
				continue; // read by the "any" before it, on the records its field leads to
			}
			if (Term.op == ST_ANY || Term.op == ST_NOT_ANY)
			{
				Entry.Term = LinkedConditionAt(Model, Domain, Index, Ends);
			}
			else if (Term.op == ST_AND || Term.op == ST_OR)
			{
				FOpenCondition First = Pop(), Second = Pop();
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
		std::vector<FStoreTerm> Terms;
		std::transform(Stack.rbegin(), Stack.rend(), std::back_inserter(Terms), [](FOpenCondition& Entry)
		{ return std::move(Entry.Term); });
		return Terms;
	}

	// A condition on a computed field, as the app's own search method words it: with other fields.
	static FStoreTerm WordedByApp(FModelClass* Model, const FField& Field, uint32_t OperatorCode, const st_value& Value)
	{
		const std::string Where = "'" + Model->NameText + "." + NameToText(Field.Name) + "'";
		FEnv* const Env = GSearching;
		if (!Env)
		{
			throw FError("searching on " + Where + " asks a method, which a rule cannot");
		}
		if (GAppsWords == 8)
		{
			throw FError("searching on " + Where + " never ends: '" + Field.SearchMethod + "' gives a condition on the field itself");
		}
		const FWatch Everything(Env);
		const FRecordset None(Env->Raw(), st_rs{&Env->Cache(Model)->Abi, nullptr, 0, 0});
		const FValue Said = None.CallDynamic(Field.SearchMethod, {FValue(static_cast<int64_t>(OperatorCode)), FValue(Value)});
		if (Said.Raw.type != ST_PTR)
		{
			throw FError("searching on " + Where + " is not supported this way: '" + Field.SearchMethod + "' gave no conditions");
		}
		bool bArchivedToo = false; // only the conditions of the search itself decide that
		FStoreTerm Term;
		struct FWord
		{
			~FWord()
			{
				--GAppsWords;
			}
		} Word;
		++GAppsWords;
		Term.Parts = ConditionTerms(Model, *static_cast<const st_domain*>(Said.Raw.u.p), bArchivedToo);
		Term.Group = FStoreTerm::All;
		return Term;
	}

	// The conditions of a search, with those that always hold for this user: archived records out of sight, the
	// record rules; and for everybody, records on their way out. All must hold.
	std::vector<FStoreTerm> SearchTerms(FEnv* Env, FModelClass* Model, const st_domain& Domain)
	{
		if (Model->bAbstract)
		{
			throw FError("model '" + Model->NameText + "' is abstract and cannot be searched");
		}
		const bool bChecked = Env && !Env->bAsSystem; // a user's search: the right to read, and the record rules
		if (bChecked)
		{
			RequireRight(Env, Model, ST_PERM_READ);
		}
		const FSearchingFor SearchingFor(Env);
		// Set once the conditions name "active" themselves or ask for archived records; the context can ask too.
		bool bArchivedToo = Model->ActiveSlot < 0 || !Env || AsksForArchived(Env);
		std::vector<FStoreTerm> Terms = ConditionTerms(Model, Domain, bArchivedToo);
		if (!bArchivedToo)
		{ // archived records stay out of sight
			FStoreTerm Active;
			Active.Column = Model->Fields[static_cast<size_t>(Model->ActiveSlot)].Column;
			Active.OperatorCode = ST_EQ;
			Active.Value.Type = ST_BOOL;
			Active.Value.IntValue = 1;
			Terms.push_back(std::move(Active));
		}
		if (Env && !Model->OffRecords.empty())
		{ // a switched-off app's records stay out of sight, archived or not
			FStoreTerm Off;
			Off.Column = "id";
			Off.OperatorCode = ST_NOT_IN;
			Off.Ids = Model->OffRecords;
			Terms.push_back(std::move(Off));
		}
		if (Env)
		{
			// speed: the rules are turned into store conditions again at every search; per
			// environment they change only with the user's access or the context's company.
			std::ranges::move(ReachTerms(Env, Model, ST_PERM_READ), std::back_inserter(Terms));
		}
		return Terms;
	}

	std::vector<FStoreTerm> RuleStoreTerms(FEnv* Env, FModelClass* Model, const st_domain& Domain)
	{
		struct FRuleFor
		{
			FEnv* Before;
			~FRuleFor()
			{
				GRuleFor = Before;
			}
		} const Restore{std::exchange(GRuleFor, Env)};
		return SearchTerms(nullptr, Model, Domain);
	}

	st_rs FoundRecords(FEnv* Env, FCache* Cache, const st_domain& Domain, const FEnv::FSearchStart& Start, bool bTakeFree)
	{
		FModelClass* Model = Cache->ModelClass;
		const std::vector<FStoreTerm> Terms = SearchTerms(Env, Model, Domain);
		const uint64_t AskedIn = Env->Access.Epoch(); // the access the rules were made under: they come last, from a plan held
		for (uint32_t Index = 0; Index < Domain.norder; ++Index)
		{ // the order of the answer would tell it too
			if (const int FieldPosition = Model->Find(Domain.order[Index].field); FieldPosition >= 0)
			{
				RequireShown(Env, Model, Model->Fields[static_cast<size_t>(FieldPosition)], " to order by");
			}
		}
		FStorePage Page = SearchPage(Env, Model, Domain, Start);
		Page.bTakeFree = bTakeFree;
		// access: SearchTerms added the record rules
		std::vector<st_id> Ids = Env->Store().Search(Model->Table, Terms, Page);
		Env->CheckMemory(Ids.size() * (Cache->Cells.size() * (sizeof(st_cell) + 1) + 64));
		const st_rs Found = Browse(Env, Cache, Ids.data(), static_cast<uint32_t>(Ids.size()));
		MarkSeen(Env, Cache, Found, AskedIn);
		return Found;
	}

	st_rs STRATA_CALL BaseSearch(st_call* Call, st_domain Domain) noexcept
	{
		const FEntry Env = Enter(Call->env);
		try
		{
			Flush(Env); // what waits is settled first: the conditions may ask the database themselves (child_of), as the search does
			// Taken before the conditions, whose own searches (child_of under record rules) must not start where this one does
			const FEnv::FSearchStart Start = std::exchange(Env->SearchStart, {});
			return FoundRecords(Env, CacheOf(Call->self.cache), Domain, Start, false);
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
				return st_str{"", 0};
			}
			RequireRowsThere(Call->self);
			FCache* Cache = CacheOf(Call->self.cache);
			FModelClass* Model = Cache->ModelClass;
			if (Model->RecName)
			{
				st_value Value{};
				if (!CellGet(Env, Cache, Call->self.rows[0], static_cast<uint32_t>(Model->Find(Model->RecName)), &Value))
				{
					return st_str{"", 0};
				}
				if (Value.type == ST_STR && Value.len > 0)
				{
					return st_str{Value.u.s, Value.len};
				}
			}
			const st_blob* Blob = Env->Blob(Model->NameText + "," + std::to_string(Cache->Ids[Call->self.rows[0]]));
			return st_str{Blob->data, Blob->len};
		}
		catch (const std::exception& Exception)
		{
			Env->Fail(Exception);
		}
		return st_str{"", 0};
	}

} // namespace Strata::Core
