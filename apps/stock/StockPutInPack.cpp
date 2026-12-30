// The window a transfer's goods are packed in: filled with what is left to pack, checked against the lines as they are once
// they are kept, and the lines split where only a part goes in. Everything is written as the user.
#include "StockPutInPack.h"
#include "StockBatch.h"
#include "StockDocumentParts.h"
#include "StockLots.h"
#include "StockPackageParts.h"
#include "StockPackages.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockEngineParts.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	constexpr auto PackingLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"picking_id", "stock.picking"}, {"result_package_id", "stock.package"}, {"package_type_id", "stock.package.type"}, {"location_dest_id", "stock.location"}, {"line_ids", "stock.put.in.pack.line"}});
	constexpr auto PackingLineLinks = std::to_array<std::pair<std::string_view, std::string_view>>({{"wizard_id", "stock.put.in.pack"}, {"move_line_id", "stock.move.line"}});

	// Refuses a transfer that is over, and one nobody is asked to pack.
	void RequirePackable(const FRecordset& Transfer)
	{
		if (IsFinished(Transfer))
		{
			throw FError(LOCTEXT("PackedTooLate", "This transfer is done or cancelled: nothing is packed on it any more."));
		}
		if (!UsesPackages(Transfer.Env()) && !Transfer.Get("package_required").AsBool())
		{
			throw FError(LOCTEXT("NoPackingAsked", "Nothing is packed on this transfer."));
		}
	}

	// As many items as a form reads of its lines at once (client/src/fields/X2manyList.vue). A window holds no more: what
	// nobody is shown is not packed.
	constexpr size_t MostItems = 200;

	// What a window begins with: its lines and how much of each goes in, and the words that say which lines those are.
	struct FFilledIn
	{
		std::vector<std::pair<FRecordset, double>> Items{};
		std::string Hint{};
		bool bMoreLeft = false; // than it shows
	};
	bool IsPicked(const FRecordset& Line)
	{
		return Line.Get("picked").AsBool();
	}
	// As many of the lines as a window holds, in their order.
	FFilledIn FillIn(const FRecordset& InOrder, const std::function<double(const FRecordset&)>& GoesIn, std::string Hint)
	{
		FFilledIn Out{.Hint = std::move(Hint)};
		for (const FRecordset&& Line : InOrder)
		{
			if (Out.Items.size() < MostItems)
			{
				Out.Items.emplace_back(Line, GoesIn(Line));
			}
		}
		Out.bMoreLeft = InOrder.Num() > Out.Items.size();
		if (Out.bMoreLeft)
		{
			Out.Hint += (Out.Hint.empty() ? "" : " ") + FLocText::Format(LOCTEXT("MoreItemsLeft", "Items left that are not shown here, and not packed by this: {0}. Pack these first, or look for what goes in by its name, code or number."), std::to_string(InOrder.Num() - Out.Items.size()));
		}
		return Out;
	}
	// All that is left, what is picked before the rest; once something is picked, only that goes in by itself.
	FFilledIn AllThatIsLeft(const FRecordset& Goods)
	{
		const FRecordset Left = LeftToPack(Goods);
		const FRecordset Picked = Left.Filtered(IsPicked);
		const bool bOnlyPicked = !Goods.Filtered(IsPicked).IsEmpty();
		const auto GoesIn = [bOnlyPicked](const FRecordset& Line)
		{ return !bOnlyPicked || IsPicked(Line) ? Line.Get("quantity").AsFloat() : 0.0; };
		return FillIn(Picked | (Left - Picked), GoesIn, bOnlyPicked && Picked.Num() < Left.Num() ? LOCTEXT("OnlyPickedFilledIn", "Only what is picked is filled in.").ToString() : std::string());
	}

	// The transfer's lines that say how much, asked for as the person who packs. Refused when there are none.
	FRecordset GoodsToPack(const FRecordset& Transfer)
	{
		const FRecordset Goods = WithGoods(Unfinished(AllLinked(Transfer, "move_line_ids")));
		RequirePlacesSeen(Goods);
		if (Goods.IsEmpty())
		{
			throw FError(LOCTEXT("NothingToPack", "There is nothing to pack: no quantity is held back or picked."));
		}
		return Goods;
	}

	// Begins a window with these items, and answers with it. `Start`: what else it says at once.
	FVals ShowWindow(const FRecordset& Transfer, const FFilledIn& FilledIn, FVals Start)
	{
		const FEnv Env = Transfer.Env();
		st_id Opened = 0;
		Env.Atomic([&]
		{
			Start.Set("picking_id", FValue::Ref(Transfer.Id()));
			Start.Set("hint", FValue(std::string_view(FilledIn.Hint)));
			Start.Set("more_left", FilledIn.bMoreLeft);
			const FRecordset Wizard = Base::Create(Env["stock.put.in.pack"], Start);
			std::vector<FVals> Items;
			Items.reserve(FilledIn.Items.size());
			for (const auto& [Line, Quantity] : FilledIn.Items)
			{
				Items.push_back(Env.Vals({{"wizard_id", FValue::Ref(Wizard.Id())}, {"move_line_id", FValue::Ref(Line.Id())}, {"quantity_left", Line.Get("quantity")}, {"quantity", FValue(Quantity)}}));
			}
			// access: items of the user's own new window, of lines they were asked for (GoodsToPack); nobody else puts one into a window
			Env.Sudo()["stock.put.in.pack.line"].CreateMany(Items);
			Opened = Wizard.Id();
		});
		return Env.Vals({{"type", "ir.actions.act_window"}, {"name", LOCTEXT("PackingWindow", "Put in Pack").ToString()}, {"res_model", "stock.put.in.pack"}, {"view_mode", "form"}, {"target", "new"}, {"res_id", FValue::Ref(Opened)}});
	}
	// A window with what is left to pack. `Just`: what was done just before.
	FVals OpenWindow(const FRecordset& Transfer, const std::string& Just)
	{
		return ShowWindow(Transfer, AllThatIsLeft(GoodsToPack(Transfer)), Transfer.Env().Vals({{"last_packed", FValue(std::string_view(Just))}}));
	}

	// Those of the lines that are called so: by a code or number that is just that, else by a name, code or number with it.
	FRecordset LinesCalled(const FRecordset& Lines, std::string_view Name)
	{
		const FEnv Env = Lines.Env();
		for (const bool bWhole : {true, false})
		{
			const auto Called = [&](std::string_view Field)
			{ return FDomain{{.Field = Field, .OperatorCode = bWhole ? ST_EQ : ST_ILIKE, .Value = Name}}; };
			FDomain Any = FDomain::Any({Called("product_id.barcode"), Called("product_id.default_code"), Called("product_id.name")});
			// A lot is not looked for while nobody is shown it: finding a line by one would tell of it.
			Any = UsesLots(Env) ? FDomain::Any({Any, Called("lot_id.name"), Called("lot_name")}) : Any;
			const FRecordset Found = Lines & Base::Search(Lines, Any && FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Lines)}});
			if (!Found.IsEmpty())
			{
				return Found;
			}
		}
		throw FError(FLocText::Format(LOCTEXT("NothingCalledSo", "Nothing that is left to pack here has \"{0}\" in its name, code or number."), std::string(Name)));
	}
	// How much of each line the person said goes in, by line. Nothing while the window is as it was opened, all of it filled in:
	// who looks for one item then does not mean the others.
	std::map<st_id, double> SaidToGoIn(const FRecordset& Wizard)
	{
		std::map<st_id, double> Said;
		bool bAsOpened = true;
		for (const FRecordset&& Item : AllLinked(Wizard, "line_ids"))
		{
			const double Quantity = Item.Get("quantity").AsFloat();
			bAsOpened = bAsOpened && IsAboutZero(Quantity - Item.Get("quantity_left").AsFloat());
			if (!IsAboutZero(Quantity))
			{
				Said[IdIn(Item, "move_line_id")] = Quantity;
			}
		}
		return bAsOpened ? std::map<st_id, double>() : Said;
	}
	// What was looked for before what was chosen until now, before the rest of what is left.
	FFilledIn FoundFirst(const FRecordset& Left, const FRecordset& Found, const std::map<st_id, double>& Said)
	{
		const FRecordset Chosen = Left.Filtered([&](const FRecordset& Line)
		{ return Said.contains(Line.Id()); });
		if (const size_t Together = (Found | Chosen).Num(); Together > MostItems)
		{
			throw FError(FLocText::Format(LOCTEXT("FoundTooMany", "That would be {0} items, and one window packs {1} at the most: look for fewer, or pack what is chosen first."), std::to_string(Together), std::to_string(MostItems)));
		}
		const auto GoesIn = [&](const FRecordset& Line)
		{
			if (const auto Typed = Said.find(Line.Id()); Typed != Said.end())
			{
				return Typed->second;
			}
			return Found.Contains(Line.Id()) ? Line.Get("quantity").AsFloat() : 0.0;
		};
		return FillIn(Found | Chosen | Left, GoesIn, LOCTEXT("FoundFilledIn", "What you looked for is shown first and goes in. Of the rest only what you chose does.").ToString());
	}

	// How much of a line goes into the package, in the line's unit.
	struct FChosenPart
	{
		FRecordset Line;
		FRecordset Into; // the package, once it is known
		double Quantity = 0, All = 0;

		[[nodiscard]] bool IsWhole() const noexcept
		{
			return Quantity > All - (QuantityStep / 2); // untested (> as >=): no part is less by exactly half a step
		}
	};

	// Part of a line is an amount its unit is counted in, and of a serial product whole pieces. All of it is, whatever it is.
	void RequireCountable(const FChosenPart& Part)
	{
		const FRecordset Line = Part.Line.Sudo();
		const bool bSerial = IsSerial(Line.Related("product_id"));
		const double Step = bSerial ? 1.0 : Line.Related("uom_id").Get("rounding").AsFloat();
		const double Amount = bSerial ? InProductUnit(Line, Part.Quantity) : Part.Quantity;
		if (!Part.IsWhole() && Step > 0 && !IsAboutZero(RoundTo(Amount, Step) - Amount))
		{
			throw FError(FLocText::Format(LOCTEXT("PackedInSteps", "{0} is packed in steps of {1}: {2} is not one."), NamedWithLot(Part.Line.Env(), Line), Step, Amount));
		}
	}

	// What the window asks for, refused when it is more than is left of a line now: called once the lines are kept.
	std::vector<FChosenPart> PartsWithinWhatIsLeft(const FRecordset& Items)
	{
		std::vector<FChosenPart> Parts;
		for (const FRecordset&& Item : Items)
		{
			const double Asked = RoundTo(Item.Get("quantity").AsFloat(), QuantityStep);
			if (IsAboutZero(Asked))
			{
				continue;
			}
			const FRecordset Line = AllLinked(Item, "move_line_id");
			const double Left = LeftToPack(Line).IsEmpty() ? 0 : Line.Get("quantity").AsFloat();
			if (Asked > Left + (QuantityStep / 2)) // untested (> as >=): no quantity is over by exactly half a step
			{
				throw FError(FLocText::Format(LOCTEXT("PackedTooMuch", "{0}: {1} {2} can still be packed, not {3}."), NamedWithLot(Item.Env(), Line.Sudo()), Left, std::string(Line.Related("uom_id").Get("name").AsStr()), Asked));
			}
			Parts.push_back({.Line = Line, .Into = Item.Env()["stock.package"], .Quantity = Asked, .All = Left});
			RequireCountable(Parts.back());
		}
		if (Parts.empty())
		{
			throw FError(LOCTEXT("NothingChosenToPack", "Say how much of at least one item goes in."));
		}
		return Parts;
	}

	// Packages one press makes at the most.
	constexpr double MostPackages = 500;

	// One item in parts of so much each, as Odoo's package size: the last takes what remains.
	std::vector<FChosenPart> InPartsOf(double Size, const std::vector<FChosenPart>& Chosen)
	{
		const FChosenPart& All = Chosen.front();
		if (Chosen.size() > 1)
		{
			throw FError(LOCTEXT("SizeOfOneItem", "Packages of one size are filled with one item at a time: let one line go in, and say zero on the others."));
		}
		if (All.Quantity > Size * MostPackages)
		{
			throw FError(FLocText::Format(LOCTEXT("TooManyPackages", "That would be more than {0} packages at once: take a larger size, or let less go in."), MostPackages));
		}
		std::vector<FChosenPart> Parts;
		double Packed = 0;
		while (All.Quantity - Packed > QuantityStep / 2)
		{
			Parts.push_back({.Line = All.Line, .Into = All.Into, .Quantity = RoundTo(std::min(Size, All.Quantity - Packed), QuantityStep), .All = RoundTo(All.All - Packed, QuantityStep)});
			RequireCountable(Parts.back());
			Packed = RoundTo(Packed + Parts.back().Quantity, QuantityStep);
		}
		return Parts;
	}

	// Puts the part into its package. The rest stays on the line, and what goes in becomes a line of its own.
	void PutPartInto(const FChosenPart& Part)
	{
		const FRecordset& Line = Part.Line;
		const FEnv Env = Line.Env();
		const FValue Into = FValue::Ref(Part.Into.Id());
		if (Part.IsWhole())
		{
			Base::Write(Line, Env.Vals({{"result_package_id", Into}}));
			return;
		}
		// access: what the line itself says of its goods, for a line of the same goods
		const FRecordset Said = Line.Sudo();
		const FVals Values = Env.Vals({{"quantity", FValue(Part.Quantity)}, {"result_package_id", Into}, {"picked", Said.Get("picked")}, {"inspection_result", Said.Get("inspection_result")}, {"expiration_date", Said.Get("expiration_date")}});
		Base::Write(Line, Env.Vals({{"quantity", FValue(RoundTo(Part.All - Part.Quantity, QuantityStep))}})); // lets go first of what the part is to hold
		Base::Copy(Line, Values);
	}

	// Puts them all into their packages. The stock of those that go in in part is kept first, all of it in id order, whatever the
	// order of the items. The moves follow once, when their lines say as much as before again: short in between, one would
	// take its transfer along, and a batch would hear of a change that is none.
	void PutPartsInto(const std::vector<FChosenPart>& Parts)
	{
		FRecordset Split = Parts.front().Line.Browse(std::vector<st_id>{});
		for (const FChosenPart& Part : Parts)
		{
			Split = Part.IsWhole() ? Split : Split | Part.Line;
		}
		TakeQuantsInIdOrder(Split.Env(), HeldBy(Split, 1));
		{
			const FFollowingLater Later;
			for (const FChosenPart& Part : Parts)
			{
				PutPartInto(Part);
			}
		}
		FollowChangedLines(AllLinked(Split, "move_id"));
	}

	// The package the window names, one of the transfer's, kept to this work; or a new one of the type it names.
	FRecordset PackageFor(const FRecordset& Wizard, const FRecordset& Transfer)
	{
		const FRecordset Chosen = AllLinked(Wizard, "result_package_id");
		const FRecordset Type = AllLinked(Wizard, "package_type_id");
		RequireSeen(Chosen);
		RequireSeen(Type);
		FRecordset Package = Chosen;
		if (Chosen.IsEmpty())
		{
			// access: whoever may write the transfer's lines may pack them, also where only the operation asks for packages and
			// their switch is off; the company is the transfer's own
			Package = NewPackage(Wizard.Env().Sudo(), IdIn(Transfer.Sudo(), "company_id"), Type.Id());
			return Package;
		}
		LockPackageTrees(Chosen);
		if (!PackagesOn(Transfer).Contains(Chosen.Id()))
		{
			throw FError(LOCTEXT("PackageOfOthers", "This package is not one of this transfer's: choose one of those, or a new one."));
		}
		return Package;
	}

	// The transfer's open lines that go into this package, or into one around or inside it.
	FRecordset LinesInto(const FRecordset& Transfer, const FRecordset& Package)
	{
		const FRecordset Together = TreesOf(Package);
		return Unfinished(AllLinked(Transfer, "move_line_ids")).Filtered([&](const FRecordset& Line)
		{ return Together.Contains(IdIn(Line.Sudo(), "result_package_id")); });
	}
	// Refuses when these lines do not all go to one place and the window names none of theirs to bring them all to.
	void RequireOnePlaceFor(const FRecordset& Wizard, const FRecordset& Lines)
	{
		const FRecordset Places = AllLinked(Lines, "location_dest_id");
		const st_id Named = IdIn(Wizard, "location_dest_id");
		if (Named != 0 && !Places.Contains(Named))
		{
			throw FError(LOCTEXT("PackedElsewhere", "The package goes to one of the places its goods were meant for: choose one of those."));
		}
		if (Named == 0 && Places.Num() > 1)
		{
			throw FError(LOCTEXT("SayWherePackageGoes", "What goes in was meant for several places. Say in \"Goes To\" where the whole package goes."));
		}
	}
	// As Odoo: all that goes into the package is brought to the place the window names.
	void BringToOnePlace(const FRecordset& Wizard, const FRecordset& Lines)
	{
		const st_id Named = IdIn(Wizard, "location_dest_id");
		const FRecordset Others = Lines.Filtered([&](const FRecordset& Line)
		{ return Named != 0 && IdIn(Line, "location_dest_id") != Named; });
		if (!Others.IsEmpty())
		{
			Base::Write(Others, Others.Env().Vals({{"location_dest_id", FValue::Ref(Named)}}));
		}
	}

	// Packs what a window says. Gives what was done, in words.
	std::string PackChosen(const FRecordset& Wizard)
	{
		Wizard.EnsureOne();
		RequireSeen(Wizard);
		std::string Answer;
		InBatchedStep(Wizard.Env(), [&]
		{
			Wizard.Sudo().LockForChange();
			if (Wizard.Get("packed").AsBool())
			{
				throw FError(LOCTEXT("PackedAlready", "This was packed already."));
			}
			const FRecordset Transfer = AllLinked(Wizard, "picking_id");
			const FRecordset Asked = AllLinked(Wizard, "line_ids");
			RequireMayChangeTransfers(Transfer);
			RequireSeen(Asked);
			RequirePlacesSeen(AllLinked(Asked, "move_line_id"));
			LockTransfersThenMoves(AllLinked(AllLinked(Asked, "move_line_id"), "move_id"));
			RequirePackable(Transfer);
			const FRecordset Items = Asked.Exists(); // a line taken away meanwhile took its item along
			const FRecordset Lines = AllLinked(Items, "move_line_id");
			Lines.Sudo().LockForChange(); // read again as they are now
			if (!(Lines - AllLinked(Transfer, "move_line_ids")).IsEmpty())
			{
				throw FError(LOCTEXT("PackedOfOthers", "Only what this transfer moves is packed here."));
			}
			std::vector<FChosenPart> Parts = PartsWithinWhatIsLeft(Items);
			const double Size = AllLinked(Wizard, "result_package_id").IsEmpty() ? RoundTo(Wizard.Get("package_capacity").AsFloat(), QuantityStep) : 0; // a package that is there takes all of it
			Parts = IsAboutZero(Size) ? Parts : InPartsOf(Size, Parts);
			FRecordset Packages = Wizard.Env()["stock.package"];
			for (FChosenPart& Part : Parts)
			{
				Part.Into = Packages.IsEmpty() || !IsAboutZero(Size) ? PackageFor(Wizard, Transfer) : Packages;
				Packages = Packages | Part.Into;
			}
			FRecordset Together = LinesInto(Transfer, Packages);
			for (const FChosenPart& Part : Parts)
			{
				Together = Together | Part.Line;
			}
			RequireOnePlaceFor(Wizard, Together);
			PutPartsInto(Parts);
			BringToOnePlace(Wizard, LinesInto(Transfer, Packages));
			RequireLightEnough(Packages, true);
			Base::Write(Wizard, Wizard.Env().Vals({{"packed", true}}));
			Answer = Packages.Num() == 1 ? PutInto(Packages) : FLocText::Format(LOCTEXT("PackedInSeveral", "Packed into {0} packages, {1} to {2}."), std::to_string(Packages.Num()), std::string(Packages[0].Get("name").AsStr()), std::string(Packages[Packages.Num() - 1].Get("name").AsStr()));
		});
		return Answer;
	}
} // namespace

FVals FPackingTransfer::ActionOpenPacking_Implementation()
{
	EnsureOne();
	RequireMayChangeTransfers(*this);
	RequirePackable(*this);
	return OpenWindow(*this, {});
}

FVals FPackingLine::ActionTakeOutAndPackOn_Implementation()
{
	RequirePlacesSeen(*this);
	const FRecordset Transfer = AllLinked(*this, "picking_id");
	Transfer.EnsureOne();
	RequireMayChangeTransfers(Transfer);
	RequirePackable(Transfer);
	const std::string Done(Call(Stock::TakeOutOfPack));
	return OpenWindow(Transfer, Done);
}

void FStockPutInPack::ComputePackageChoices_Implementation()
{
	for (const FStockPutInPack& Wizard : *this)
	{
		const FRecordset Transfer = Wizard.Related("picking_id").Seen();
		Wizard.Set("package_choice_ids", FValue::Ids(Env()["stock.package"].Browse(PackagesOn(Transfer).Ids()).Seen()));
	}
}

void FStockPutInPack::ComputePlaceChoices_Implementation()
{
	for (const FStockPutInPack& Wizard : *this)
	{
		FRecordset Lines = Env()["stock.move.line"];
		for (const FRecordset&& Item : Wizard.Related("line_ids"))
		{
			if (!IsAboutZero(Item.Get("quantity").AsFloat()))
			{
				Lines = Lines | Item.Related("move_line_id").Seen();
			}
		}
		const FRecordset Package = Wizard.Related("result_package_id").Seen();
		if (!Package.IsEmpty())
		{
			Lines = Lines | LinesInto(Wizard.Related("picking_id").Seen(), Package);
		}
		const FRecordset Places = Lines.Mapped("location_dest_id").Seen();
		Wizard.Set("place_choice_ids", FValue::Ids(Places));
		Wizard.Set("has_several_places", Places.Num() > 1);
	}
}

void FStockPutInPack::ComputePackedLines_Implementation()
{
	for (const FStockPutInPack& Wizard : *this)
	{
		const FRecordset Open = WithGoods(Unfinished(Wizard.Related("picking_id").Seen().Mapped("move_line_ids")));
		Wizard.Set("packed_line_ids", FValue::Ids(Open - LeftToPack(Open)));
	}
}

FRecordset FStockPutInPack::CheckOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, PackingLinks);
	return Super(Vals);
}

bool FStockPutInPack::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RequireGivenSeen(Env(), Vals, PackingLinks);
	return Super(Vals);
}

bool FStockPutInPackLine::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RequireGivenSeen(Env(), Vals, PackingLineLinks);
	return Super(Vals);
}

FVals FStockPutInPack::ActionLookFor_Implementation()
{
	EnsureOne();
	RequireSeen(*this);
	const FRecordset Transfer = AllLinked(*this, "picking_id");
	RequireMayChangeTransfers(Transfer);
	RequirePackable(Transfer);
	const std::string Name = WithoutSpacesAround(Get("look_for").AsStr());
	if (Name.empty())
	{
		throw FError(LOCTEXT("NothingLookedFor", "Say what to look for: a name, code or number."));
	}
	const FRecordset Left = LeftToPack(GoodsToPack(Transfer));
	FVals Start = Env().Vals({{"last_packed", Get("last_packed")}});
	for (const std::string_view Link : {"result_package_id", "package_type_id", "location_dest_id"}) // chosen already, and asked for again when it packs
	{
		if (const st_id Chosen = IdIn(*this, Link); Chosen != 0)
		{
			Start.Set(Link, FValue::Ref(Chosen));
		}
	}
	Start.Set("package_capacity", Get("package_capacity"));
	return ShowWindow(Transfer, FoundFirst(Left, LinesCalled(Left, Name), SaidToGoIn(*this)), Start);
}

std::string FStockPutInPack::ActionPack_Implementation()
{
	return PackChosen(*this);
}

FVals FStockPutInPack::ActionPackAndGoOn_Implementation()
{
	const std::string Done = PackChosen(*this);
	return OpenWindow(AllLinked(*this, "picking_id"), Done);
}

#undef LOCTEXT_NAMESPACE
