// Records on their way out: a delete of very many records marks them (ir.deletion) and a background job removes them in
// steps. From the mark on they are gone for everybody but that job: the conditions that leave them out of every search,
// and which of some records are among them.
#include "access/Access.h"
#include "Strata/Sdk.h"
#include "access/AccessParts.h"
#include "access/AccessPlan.h"
#include "access/KeptCopies.h"
#include "basics/Values.h"
#include "models/Registry.h"
#include "records/Database.h"
#include "storage/Store.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	// Which models have records on their way out, read once and shared until ir.deletion changes (as FSettings is).
	struct FDeletionsUnderWay
	{
		FDeletionsUnderWay(FTablesSeen Seen, size_t ModelCount)
			: MadeFrom(std::move(Seen)), MarkedBy(ModelCount), GoesWith(ModelCount)
		{
		}
		FDeletionsUnderWay(const FDeletionsUnderWay&) = delete;
		FDeletionsUnderWay& operator=(const FDeletionsUnderWay&) = delete;
		FDeletionsUnderWay(FDeletionsUnderWay&&) = delete;
		FDeletionsUnderWay& operator=(FDeletionsUnderWay&&) = delete;
		~FDeletionsUnderWay() = default;

		const FTablesSeen MadeFrom;
		std::string MarksTable{}; // of ir.deletion.record
		// By a model's place in the registry: the deletions (ids of ir.deletion) that mark records of it.
		std::vector<std::vector<st_id>> MarkedBy;
		// By the same: its links to a record it is deleted with (ondelete cascade) of a model that has records on their
		// way out, marked or going with others in turn.
		std::vector<std::vector<const FField*>> GoesWith;
		bool bAny = false;
	};

	namespace
	{

		// A record that goes with one on its way out is itself gone only this many links up; one further down shows until
		// its step has run, with the link that leads up read as empty.
		constexpr int MostLinksUp = 3;

		// The deletions there are, each noted with its model. A model no installed app has any more is nobody's to search.
		void ReadDeletions(FEnv* Env, FDeletionsUnderWay& Under)
		{
			FEnv& Asked = RequirePointed(Env);
			const FRegistry& Models = *Asked.ModelRegistry;
			const std::string& Deletions = Models.TableOf("ir.deletion");
			Under.MarksTable = Models.TableOf("ir.deletion.record");
			// access: none, which models have records on their way out is asked for every search, whoever searches
			const std::vector<st_id> Ids = Asked.Store().Search(Deletions, {}, {});
			const std::vector<std::vector<FVal>> Rows = Asked.Store().Read(Deletions, Ids, {"res_model"}); // access: none, as above
			for (size_t Index = 0; Index < Rows.size(); ++Index)
			{
				const std::vector<FVal>& Row = Rows.at(Index);
				const FModelClass* Model = Row.empty() ? nullptr : Models.Get(FindPermanentName(Row.at(0).StringValue)); // untested (without "Row.empty()"): a deletion that ends between the two reads
				if (Model != nullptr)
				{
					Under.MarkedBy.at(Model->Abi.index).push_back(Ids.at(Index));
					Under.bAny = true;
				}
			}
		}

		// The links through which records go with those on their way out: of the models that point at a marked model with
		// ondelete cascade, and of those that point at these, MostLinksUp times over.
		void FindWhatGoesWith(const FRegistry& Models, FDeletionsUnderWay& Under)
		{
			std::vector<const FModelClass*> Reached;
			for (const auto& Model : Models.AllModels())
			{
				if (!Under.MarkedBy.at(Model->Abi.index).empty()) // untested (always so): links more are followed, to records that all stay
				{
					Reached.push_back(Model.get());
				}
			}
			for (int Round = 0; Round < MostLinksUp; ++Round)
			{
				std::vector<const FModelClass*> Next;
				for (const FModelClass* Above : Reached)
				{
					for (const auto& [Owner, Slot] : Above->Referrers)
					{
						const FField* Link = &Owner->Fields.at(Slot);
						std::vector<const FField*>& Known = Under.GoesWith.at(Owner->Abi.index);
						// untested (without "std::find(Known.begin(), Known.end(), Link) == Known.end()"): the same link asked about twice
						if (Link->Ondelete == ST_OD_CASCADE && std::ranges::find(Known, Link) == Known.end())
						{
							Known.push_back(Link);
							Next.push_back(Owner);
						}
					}
				}
				Reached = std::move(Next);
			}
		}

		// Held like the settings (KeptOf in src/settings/Settings.cpp): read again once a committed transaction changed
		// ir.deletion, and from this transaction's own rows once it did itself.
		const FDeletionsUnderWay& DeletionsUnderWay(FEnv* Env)
		{
			const FTablesNow Now(Env);
			if (Now.StillHolds(Env->Access.Deletions().get())) // untested (never so): they are then read again, which is only slower
			{
				return *Env->Access.Deletions();
			}
			if (!Env->Access.IsWritten()) // untested (never so): they are then read again, which is only slower
			{
				if (const std::shared_ptr<const FDeletionsUnderWay> Known = Env->OwningDatabase->Access.Deletions(); Now.StillHolds(Known.get())) // untested (never so): reading them again gives the same, only later
				{
					Env->Access.KeepDeletions(Known);
					return *Env->Access.Deletions();
				}
			}
			const auto Built = std::make_shared<FDeletionsUnderWay>(Now.Seen(), Env->ModelRegistry->AllModels().size());
			ReadDeletions(Env, *Built);
			FindWhatGoesWith(*Env->ModelRegistry, *Built);
			Env->Access.KeepDeletions(Built);
			if (Now.MayBeShared()) // untested (always so; never so): others would take up what is not saved yet, and only for as long as it is not
			{
				Env->OwningDatabase->Access.KeepDeletions(Env->Access.Deletions()); // untested: without it everyone reads them for themselves, which only takes longer
			}
			return *Env->Access.Deletions();
		}

		// "No mark of one of these deletions names the record."
		FStoreTerm NotMarked(const FDeletionsUnderWay& Under, const std::vector<st_id>& Deletions)
		{
			FStoreTerm OfThese;
			OfThese.Column = "deletion_id";
			OfThese.OperatorCode = ST_IN;
			OfThese.Ids = Deletions;
			FStoreTerm Term;
			Term.Link = std::make_shared<FStoreLink>();
			Term.Link->Kind = FStoreLink::Children;
			Term.Link->Table = Under.MarksTable;
			Term.Link->Column = "res_id";
			Term.Link->Terms.push_back(std::move(OfThese));
			Term.Link->bNegate = true;
			return Term;
		}

		// "The record this link points at is one that is going": `Staying` is what that record would meet if it were not.
		FStoreTerm PointsAtOneGoing(const FField& Link, std::vector<FStoreTerm> Staying)
		{
			if (Link.LinkedModel == nullptr) // untested (always so): only links are given
			{
				throw FError("'" + Link.Label + "' does not lead to records");
			}
			FStoreTerm Term;
			Term.Link = std::make_shared<FStoreLink>();
			Term.Link->Table = Link.LinkedModel->Table;
			Term.Link->Column = Link.Column;
			Term.Link->Terms.push_back(Together(FStoreTerm::Not, std::move(Staying)));
			return Term;
		}

		// The conditions a record of the model meets unless it is on its way out: marked, or going with a record that is,
		// `LinksUp` links up at the most.
		std::vector<FStoreTerm> StayingTerms(const FDeletionsUnderWay& Under, const FModelClass* Model, int LinksUp)
		{
			std::vector<FStoreTerm> Out;
			if (!Under.MarkedBy.at(Model->Abi.index).empty()) // untested (always so): no mark of no deletion names a record, which only takes longer
			{
				Out.push_back(NotMarked(Under, Under.MarkedBy.at(Model->Abi.index)));
			}
			for (const FField* Link : Under.GoesWith.at(Model->Abi.index))
			{
				const FField& Leads = RequirePointed(Link);
				std::vector<FStoreTerm> Above = LinksUp > 0 ? StayingTerms(Under, Leads.LinkedModel, LinksUp - 1) : std::vector<FStoreTerm>();
				if (Above.empty()) // untested (never so): a condition more, which every record meets
				{
					continue; // untested: as above
				}
				FStoreTerm Term = PointsAtOneGoing(Leads, std::move(Above));
				Term.Link->bNegate = true; // the record goes with that one
				Out.push_back(std::move(Term));
			}
			return Out;
		}

	} // namespace

	// review: every way to a record has to pass here or through DropOnTheirWayOut: a search, count or total (SearchTerms), a
	// read by id (FLoading), a link (EmptyLinksOnTheirWayOut, ShownOf), a condition through a link (LinkedCondition). All do; a
	// new way to read has to be made to. Not asked: the marks of the model that access to this one is taken through (417)
	std::vector<FStoreTerm> NotOnTheirWayOut(FEnv* Env, const FModelClass* Model)
	{
		if (Env->bRemovesInSteps)
		{
			return {};
		}
		const FDeletionsUnderWay& Under = DeletionsUnderWay(Env);
		return Under.bAny ? StayingTerms(Under, Model, MostLinksUp) : std::vector<FStoreTerm>();
	}

	void DropOnTheirWayOut(FEnv* Env, const FModelClass* Model, std::vector<st_id>& Ids)
	{
		std::vector<FStoreTerm> Terms = NotOnTheirWayOut(Env, Model);
		if (Terms.empty() || Ids.empty()) // untested (without): storage is then asked which of them are there, and says the same
		{
			return;
		}
		FStoreTerm Among;
		Among.Column = "id";
		Among.OperatorCode = ST_IN;
		Among.Ids = Ids;
		Terms.push_back(std::move(Among)); // untested: every record is then asked about, which only takes longer
		// access: none, asked for everybody alike: which of these records a big delete has marked, whoever may read them
		const std::vector<st_id> Staying = RequirePointed(Env).Store().Search(Model->Table, Terms, FStorePage{});
		const std::set<st_id> Kept(Staying.begin(), Staying.end());
		std::erase_if(Ids, [&](st_id Id)
		{ return !Kept.contains(Id); });
	}

	std::vector<FStoreTerm> LinksToOneOnItsWayOut(FEnv* Env, const FField& Link)
	{
		std::vector<FStoreTerm> Staying = (Link.LinkedModel != nullptr) ? NotOnTheirWayOut(Env, Link.LinkedModel) : std::vector<FStoreTerm>();
		return Staying.empty() ? std::vector<FStoreTerm>() : std::vector<FStoreTerm>{PointsAtOneGoing(Link, std::move(Staying))};
	}

} // namespace Strata::Core
