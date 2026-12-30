// How much of what a move brought is still nobody's. This is the one place where it is counted.
//
// At a place that moves brought goods to, for each quant there (LeftOfBrought):
//
//     what the done moves brought there, and the corrections that had them bring more
//   + what came back there of what the moves after them took on: corrected down, or returned
//   - what was taken from there or is held there by the moves after them, the returns and the corrections, open ones too;
//     not by a draft among the moves after them: it is no one's step yet, as Odoo counts it
//
// "The done moves" are those asked about and all others that bring for the same steps: a receipt and its backorder share
// their storage. Of that, for the moves that ask (ThereFor):
//
//   + what those moves hold themselves
//     no more than the quant has beside what others hold: goods scrapped, counted away or moved off by hand are gone
//   - what open returns that start there still ask for, and what other steps pushed on ask for and is not still to come
//
// access: the engine's own reckoning, read as the system: it is of all moves, whoever may see them, and is told to nobody.
#include "StockBrought.h"
#include "StockLots.h"
#include "Strata/Base.h"
#include "stock/StockEngineParts.h"
#include "stock/StockMoves.h"

#include <algorithm>
#include <map>
#include <set>

using namespace Strata;

namespace StockEngine
{
	bool IsReturn(const FRecordset& Move)
	{
		return IdIn(Move, "origin_returned_move_id") != 0;
	}
	bool FollowsOrigin(const FRecordset& Move)
	{
		return Move.Get("follows_origin").AsBool();
	}
	FRecordset WithAdded(const FRecordset& Moves)
	{
		const FRecordset Read = Moves.Sudo();
		return Read.IsEmpty() ? Read : Read | Base::Search(Read, FDomain{{.Field = "corrected_move_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Read)}, {.Field = "origin_returned_move_id", .OperatorCode = ST_EQ, .Value = FValue()}});
	}

	namespace
	{
		FRecordset NotCancelled(const FRecordset& Moves)
		{
			return Moves.Filtered([](const FRecordset& Move)
			{ return StateOf(Move) != "cancel"; });
		}
		// The moves the reckoning is of: those that bring, those after them, and all of these with every return and
		// correction made of any of them since. As the system, none of them cancelled.
		struct FMovesAbout
		{
			FRecordset Bringing, After, All;
		};
		// speed: a search for the corrections of each turn, two when nothing was corrected or returned
		FMovesAbout MovesAbout(const FRecordset& Origins)
		{
			const FRecordset Given = Origins.Sudo();
			const FRecordset Every = WithAdded(Given | Given.Mapped("move_dest_ids").Mapped("move_orig_ids"));
			FMovesAbout About{.Bringing = NotCancelled(Every), .After = NotCancelled(WithAdded(Every.Mapped("move_dest_ids"))), .All = Given};
			About.All = About.Bringing | About.After;
			for (FRecordset Turn = About.All; !Turn.IsEmpty();)
			{
				Turn = NotCancelled(WithAdded(Turn.Mapped("returned_move_ids"))) - About.All;
				About.All = About.All | Turn;
			}
			return About;
		}
		FRecordset DoneOf(const FRecordset& Moves)
		{
			return Moves.Filtered([](const FRecordset& Move)
			{ return StateOf(Move) == "done"; });
		}

		// Whether a move takes a part of what was brought: any but a draft that is neither a return nor a correction.
		bool TakesPart(const FRecordset& Move)
		{
			return StateOf(Move) != "draft" || IsReturn(Move) || IdIn(Move, "corrected_move_id") != 0;
		}

		std::map<FQuantKey, double> LeftAmong(const FMovesAbout& About)
		{
			std::set<st_id> Places;
			for (const FRecordset&& Line : DoneOf(About.Bringing).Mapped("move_line_ids"))
			{
				Places.insert(IdIn(Line, "location_dest_id"));
			}
			std::map<FQuantKey, double> Left;
			for (const FRecordset&& Line : DoneOf(About.All).Mapped("move_line_ids"))
			{
				if (Places.contains(IdIn(Line, "location_dest_id")))
				{
					Left[KeyOfLine(Line, true)] += Line.Get("quantity_product_uom").AsFloat();
				}
			}
			for (const FRecordset&& Line : About.All.Filtered(TakesPart).Mapped("move_line_ids"))
			{
				if (const auto Found = Left.find(KeyOfLine(Line, false)); Found != Left.end())
				{
					Found->second -= Line.Get("quantity_product_uom").AsFloat();
				}
			}
			return Left;
		}

		// Gives back what the moves hold, and takes off what the quants no longer have beside what others hold. What is not
		// counted, by its place or its product, has no quant and is all there.
		void KeepToWhatIsThere(std::map<FQuantKey, double>& Left, const FRecordset& Asking)
		{
			std::map<FQuantKey, double> Held;
			for (const FRecordset&& Line : Asking.Mapped("move_line_ids"))
			{
				const FQuantKey Key = KeyOfLine(Line, false);
				if (const auto Found = Left.find(Key); Found != Left.end())
				{
					Found->second += Line.Get("quantity_product_uom").AsFloat();
					Held[Key] += Line.Get("quantity_held").AsFloat();
				}
			}
			const FEnv System = Asking.Env();
			for (auto& [Key, Quantity] : Left)
			{
				if (KeepsStock(System["stock.location"].Browse({Key.Location})) && CountsProduct(System["product.product"].Browse({Key.Product})))
				{
					const FRecordset Quant = Base::Search(System["stock.quant"], KeyDomain(Key).Limit(1));
					Quantity = std::min(Quantity, (Quant.IsEmpty() ? 0.0 : FreeIn(Quant)) + Held[Key]);
				}
				Quantity = std::max(Quantity, 0.0);
			}
		}

		// Takes off what a move asks for and does not hold: of its product, and of its lots when it names some.
		void TakeOffPromised(std::map<FQuantKey, double>& Left, const FRecordset& Move, double Quantity)
		{
			const FRecordset Lots = Move.Related("restrict_lot_ids");
			for (auto& [Key, Lies] : Left)
			{
				if (Key.Product == IdIn(Move, "product_id") && (Lots.IsEmpty() || Lots.Contains(Key.Lot)))
				{
					const double Part = std::min(Lies, Quantity);
					Lies -= Part;
					Quantity -= Part;
				}
			}
		}
		// Whether an open return takes goods from where these moves brought them: linked after them, or, once it lets go of
		// that link (FreeOverReserved), still from where the move it takes back ended. One that starts elsewhere, as a
		// return of rejected goods does from quarantine, asks for nothing here.
		bool StartsWhereBrought(const FRecordset& Return, const FMovesAbout& About)
		{
			return About.After.Contains(Return.Id()) || IdIn(Return, "location_id") == IdIn(Return.Related("origin_returned_move_id"), "location_dest_id");
		}
		std::map<st_id, double> ComingByProduct(const FMovesAbout& About)
		{
			std::map<st_id, double> Coming;
			for (const FRecordset&& Move : Unfinished(About.Bringing))
			{
				Coming[IdIn(Move, "product_id")] += Move.Get("product_qty").AsFloat();
			}
			return Coming;
		}

		std::map<FQuantKey, double> ThereAmong(const FMovesAbout& About, const FRecordset& Asking)
		{
			std::map<FQuantKey, double> Left = LeftAmong(About);
			KeepToWhatIsThere(Left, Asking);
			std::map<st_id, double> Coming = ComingByProduct(About);
			for (const FRecordset&& Other : Unfinished(About.All) - Asking)
			{
				double Promised = std::max(Other.Get("product_qty").AsFloat() - HeldForMove(Other), 0.0);
				if (!IsReturn(Other) && About.After.Contains(Other.Id()) && FollowsOrigin(Other))
				{
					double& Later = Coming[IdIn(Other, "product_id")];
					const double Part = std::min(Later, Promised);
					Later -= Part;
					Promised -= Part;
				}
				else if (!IsReturn(Other) || !StartsWhereBrought(Other, About))
				{
					continue;
				}
				TakeOffPromised(Left, Other, Promised);
			}
			return Left;
		}
	} // namespace

	std::map<FQuantKey, double> LeftOfBrought(const FRecordset& Origins)
	{
		return LeftAmong(MovesAbout(Origins));
	}
	std::map<FQuantKey, double> ThereFor(const FRecordset& Origins, const FRecordset& Asking)
	{
		return ThereAmong(MovesAbout(Origins), Asking.Sudo());
	}
	FRecordset FollowingAfter(const FRecordset& Origins)
	{
		return MovesAbout(Origins).After.Filtered(&FollowsOrigin);
	}
	// review: two receipts of one product at one place, a part of the first scrapped and both arriving in one step: what is
	// free there is then of both, and the first one's steps may ask for as much as before the scrap
	std::map<st_id, double> ToTakeOn(const FRecordset& Origins, const FRecordset& Asking)
	{
		const FMovesAbout About = MovesAbout(Origins);
		std::map<st_id, double> Sums;
		FRecordset First; // the step what still comes is for, as nobody knows yet where it is put: the one that starts highest up
		for (const FRecordset&& Step : Asking.Sudo())
		{
			Sums.try_emplace(IdIn(Step, "rule_id"));
			if (First.IsEmpty() || (IdIn(Step, "location_id") != IdIn(First, "location_id") && Stock::IsWithin(First.Related("location_id"), Step.Related("location_id"))))
			{
				First = Step;
			}
		}
		const std::map<FQuantKey, double> There = ThereAmong(About, Asking.Sudo());
		for (const auto& [Key, Rule] : StepsTakingOn(DoneOf(About.Bringing), Asking.Sudo(), There))
		{
			Sums[Rule] += There.at(Key);
		}
		for (const auto& [Product, Quantity] : ComingByProduct(About))
		{
			Sums[IdIn(First, "rule_id")] += Quantity;
		}
		return Sums;
	}
} // namespace StockEngine
