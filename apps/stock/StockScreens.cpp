// What Inventory's screens ask of its models beside the engine (StockScreens.h). Nothing here writes a quant: the buttons
// end in the engine's own steps, and the figures are read as whoever looks at them.
#include "StockScreens.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockMoves.h"

#include "StockBackorder.h"
#include "StockEngineParts.h"
#include "StockLots.h"
#include "StockPerCompany.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

// ---- the figures of a product ----

namespace Stock
{
	FDomain InPlacesCounted(const FEnv& Env, const std::string& Link)
	{
		const FValue Place = Env.Context("location");
		const FValue Warehouse = Env.Context("warehouse_id");
		if (!Place.IsNull())
		{
			return FDomain{{.Field = Link, .OperatorCode = ST_CHILD_OF, .Value = FValue::Ref(Place.AsInt())}};
		}
		const std::string OfWarehouse = Link + ".warehouse_id";
		return Warehouse.IsNull() ? FDomain{{.Field = OfWarehouse, .OperatorCode = ST_NE, .Value = FValue()}} : FDomain{{.Field = OfWarehouse, .OperatorCode = ST_EQ, .Value = FValue::Ref(Warehouse.AsInt())}};
	}
	FDomain MeantForPlacesCounted(const FEnv& Env)
	{
		const FDomain NoFinal{{.Field = "location_final_id", .OperatorCode = ST_EQ, .Value = FValue()}};
		const FDomain HasFinal{{.Field = "location_final_id", .OperatorCode = ST_NE, .Value = FValue()}};
		return (HasFinal && InPlacesCounted(Env, "location_final_id")) || (NoFinal && InPlacesCounted(Env, "location_dest_id"));
	}
} // namespace Stock

std::map<st_id, Stock::FFigures> Stock::FiguresOf(const FRecordset& Products)
{
	std::map<st_id, FFigures> Figures;
	const FEnv Env = Products.Env();
	const FDomain Mine{{.Field = "product_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Products)}};
	const FDomain From = InPlacesCounted(Env, "location_id");
	const FDomain To = MeantForPlacesCounted(Env);
	const FValue Until = Env.Context("to_date");
	const FDomain InTime = Until.IsNull() ? OpenMoves() : OpenMoves() && FDomain{{.Field = "date", .OperatorCode = ST_LE, .Value = Until}};
	// speed: every quant and open move of the products shown is added up on each look; the indexes by product carry it
	for (const std::vector<FValue>& Row : Env["stock.quant"].ReadGroup(Mine && From, {"product_id"}, {"quantity:sum", "reserved_quantity:sum"}))
	{
		FFigures& One = Figures[Row.at(0).AsInt()];
		One.OnHand = Row.at(1).AsFloat();
		One.Reserved = Row.at(2).AsFloat();
	}
	for (const std::vector<FValue>& Row : Env["stock.quant"].ReadGroup(Mine && From && FDomain{{.Field = "location_id.chain_only", .OperatorCode = ST_EQ, .Value = true}}, {"product_id"}, {"quantity:sum", "reserved_quantity:sum"}))
	{
		Figures[Row.at(0).AsInt()].Kept = Row.at(1).AsFloat() - Row.at(2).AsFloat();
	}
	for (const bool bIn : {true, false}) // a move that starts and ends in the places counted brings and takes nothing
	{
		const FDomain Crossing = bIn ? To && FDomain::Not(From) : From && FDomain::Not(To);
		for (const std::vector<FValue>& Row : Env["stock.move"].ReadGroup(Mine && InTime && Crossing, {"product_id"}, {"product_qty:sum"}))
		{
			FFigures& One = Figures[Row.at(0).AsInt()];
			(bIn ? One.Incoming : One.Outgoing) = Row.at(1).AsFloat();
		}
	}
	return Figures;
}

void FStockProductFigures::ComputeQuantities_Implementation()
{
	// access: the record rules of stock.quant and stock.move, as the reader; the fields are shown to Inventory users alone
	std::map<st_id, Stock::FFigures> Figures = Stock::FiguresOf(*this);
	for (const FStockProductFigures& Product : *this)
	{
		const Stock::FFigures One = Figures[Product.Id()]; // nothing for a product never moved
		Product.QtyAvailable = One.OnHand;
		Product.FreeQty = RoundTo(One.OnHand - One.Reserved - One.Kept, QuantityStep);
		Product.IncomingQty = One.Incoming;
		Product.OutgoingQty = One.Outgoing;
		Product.VirtualAvailable = RoundTo(One.OnHand + One.Incoming - One.Outgoing, QuantityStep);
	}
}

// ---- the overview's cards ----

std::map<st_id, int64_t> FStockOverviewCard::CountTransfers(const FDomain& Which) const
{
	std::map<st_id, int64_t> Counts;
	for (const std::vector<FValue>& Row : Env()["stock.picking"].ReadGroup(Which && FDomain{{.Field = "picking_type_id", .OperatorCode = ST_IN, .Value = FValue::Ids(*this)}}, {"picking_type_id"}, {"__count"}))
	{
		Counts[Row.at(0).AsInt()] = Row.at(1).AsInt();
	}
	return Counts;
}

void FStockOverviewCard::ComputePickingCount_Implementation()
{
	const FDomain Ready{{.Field = "state", .OperatorCode = ST_EQ, .Value = "assigned"}};
	const FDomain Waiting = FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "waiting"}} || FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "confirmed"}};
	std::map<st_id, int64_t> Drafts = CountTransfers(FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "draft"}});
	std::map<st_id, int64_t> ReadyOf = CountTransfers(Ready);
	std::map<st_id, int64_t> WaitingOf = CountTransfers(Waiting);
	std::map<st_id, int64_t> LateOf = CountTransfers((Ready || Waiting) && FDomain{{.Field = "scheduled_date", .OperatorCode = ST_LT, .Value = Now()}});
	std::map<st_id, int64_t> DoneOf = CountTransfers(FDomain{{.Field = "state", .OperatorCode = ST_EQ, .Value = "done"}, {.Field = "date_done", .OperatorCode = ST_GE, .Value = Now().AddSeconds(-7.0 * 86400)}});
	std::map<st_id, int64_t> ToApprove = CountTransfers(FDomain{{.Field = "approval_state", .OperatorCode = ST_EQ, .Value = "to_approve"}});
	for (const FStockOverviewCard& Type : *this)
	{
		const st_id Id = Type.Id();
		const int64_t Open = ReadyOf[Id] + WaitingOf[Id];
		Type.CountDraft = Drafts[Id];
		Type.CountReady = ReadyOf[Id];
		Type.CountWaiting = WaitingOf[Id];
		Type.CountLate = LateOf[Id];
		Type.CountDone = DoneOf[Id];
		Type.CountToApprove = ToApprove[Id];
		Type.CountOpen = Open;
		Type.ReadyShare = (Open != 0) ? 100.0 * static_cast<double>(ReadyOf[Id]) / static_cast<double>(Open) : 0.0;
	}
}

// ---- what a move, a line and a transfer start with ----

namespace
{
	// Fields a new record takes over: its own field, and the one of the other record it is read from.
	using FTaken = std::pair<std::string_view, std::string_view>;
	// Whether the values leave the field open. A form sends what it was not given as empty, which a field that must have a
	// value cannot stay; an empty contact or transfer is an answer.
	bool IsLeftOpen(const FVals& Vals, std::string_view Field)
	{
		return !Vals.Has(Field) || (Vals.Get(Field).IsNull() && Field != "partner_id" && Field != "picking_id");
	}
	// Takes what the values leave open from the record of `Model` they link to by `Link`, one the user may read
	// (RequireSeen). Looks at it only when something is open: the engine makes its moves and lines with everything given.
	void TakeWhatIsOpen(const FEnv& UserEnv, FVals& Vals, std::string_view Link, std::string_view Model, TListView<const FTaken> Fields)
	{
		const bool bOpen = std::ranges::any_of(Fields, [&](const auto& One)
		{ return IsLeftOpen(Vals, One.first); });
		if (!bOpen || !Vals.Has(Link) || Vals.Get(Link).IsNull())
		{
			return;
		}
		const FRecordset From = UserEnv[Model].Browse({Vals.Get(Link).AsInt()});
		RequireSeen(From);
		for (const FTaken& One : Fields)
		{
			if (IsLeftOpen(Vals, One.first))
			{
				Vals.Set(One.first, From.Get(One.second));
			}
		}
	}
	void TakeWhatIsOpen(const FEnv& UserEnv, FVals& Vals, std::string_view Link, std::string_view Model, std::initializer_list<FTaken> Fields)
	{
		TakeWhatIsOpen(UserEnv, Vals, Link, Model, Detail::ListOf(Fields.begin(), Fields.size()));
	}
	// What a move or a line takes them from.
	constexpr auto TakenFrom = std::to_array<std::pair<std::string_view, std::string_view>>({{"move_id", "stock.move"}, {"picking_id", "stock.picking"}, {"product_id", "product.product"}});
	// What a transfer takes from its operation type. An array: as a constexpr std::initializer_list its names were empty where
	// Visual Studio 2022 built it for debugging (820).
	constexpr auto OfItsType = std::to_array<FTaken>({{"location_id", "default_location_src_id"}, {"location_dest_id", "default_location_dest_id"}, {"company_id", "company_id"}, {"move_type", "move_type"}});
} // namespace

namespace
{
	std::string UsageOf(const FRecordset& Type, const char* Link)
	{
		const FRecordset Place = Type.Related(Link);
		return Place.IsEmpty() ? std::string() : std::string(Place.Get("usage").AsStr());
	}

	// The places in which a transfer of this type and contact differs from its type's: the contact's own instead of the
	// general one for vendors or customers. Asked in the company of the type.
	FVals PlacesByContact(const FRecordset& Type, const FRecordset& Contact)
	{
		FVals Places = Type.Env().Vals();
		if (Type.IsEmpty() || Contact.IsEmpty())
		{
			return Places;
		}
		const FRecordset Company = Type.Related("company_id");
		if (UsageOf(Type, "default_location_src_id") == "supplier")
		{
			const FRecordset From = Stock::OwnPlaceOf(Contact, Company, true);
			Places.Set("location_id", FValue::Ref(From.IsEmpty() ? IdIn(Type, "default_location_src_id") : From.Id()));
		}
		if (UsageOf(Type, "default_location_dest_id") == "customer")
		{
			const FRecordset To = Stock::OwnPlaceOf(Contact, Company, false);
			Places.Set("location_dest_id", FValue::Ref(To.IsEmpty() ? IdIn(Type, "default_location_dest_id") : To.Id()));
		}
		return Places;
	}
	// The same for values that name the type and the contact and leave the places open.
	void GoByContactGiven(const FEnv& UserEnv, FVals& Vals)
	{
		if (!Vals.Has("picking_type_id") || Vals.Get("picking_type_id").IsNull() || !Vals.Has("partner_id") || Vals.Get("partner_id").IsNull())
		{
			return;
		}
		const FRecordset Type = UserEnv["stock.picking.type"].Browse({Vals.Get("picking_type_id").AsInt()});
		const FRecordset Contact = UserEnv["res.partner"].Browse({Vals.Get("partner_id").AsInt()});
		RequireSeen(Type);
		RequireSeen(Contact);
		const FVals Places = PlacesByContact(Type, Contact);
		for (const std::string_view Field : {"location_id", "location_dest_id"})
		{
			if (Places.Has(Field) && IsLeftOpen(Vals, Field))
			{
				Vals.Set(Field, Places.Get(Field));
			}
		}
	}
} // namespace

FRecordset FStockMoveLineScreen::FillOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, TListView<const std::pair<std::string_view, std::string_view>>(TakenFrom).first(1)); // its move first: a line is in the transfer of its move, whatever a menu starts it with
	TakeWhatIsOpen(Env(), Vals, "move_id", "stock.move", {{"picking_id", "picking_id"}, {"product_id", "product_id"}, {"uom_id", "uom_id"}, {"location_id", "location_id"}, {"location_dest_id", "location_dest_id"}, {"company_id", "company_id"}});
	TakeStartingLinks(*this, Vals, TakenFrom);
	TakeWhatIsOpen(Env(), Vals, "picking_id", "stock.picking", {{"location_id", "location_id"}, {"location_dest_id", "location_dest_id"}, {"company_id", "company_id"}});
	TakeWhatIsOpen(Env(), Vals, "product_id", "product.product", {{"uom_id", "uom_id"}});
	return Super(Vals);
}

FRecordset FStockMoveScreen::FillOnCreate_Implementation(FSuper Super, FVals Vals)
{
	TakeStartingLinks(*this, Vals, TakenFrom);
	TakeWhatIsOpen(Env(), Vals, "picking_id", "stock.picking", {{"picking_type_id", "picking_type_id"}, {"location_id", "location_id"}, {"location_dest_id", "location_dest_id"}, {"company_id", "company_id"}, {"partner_id", "partner_id"}, {"date", "scheduled_date"}, {"priority", "priority"}});
	TakeWhatIsOpen(Env(), Vals, "product_id", "product.product", {{"uom_id", "uom_id"}});
	return Super(Vals);
}

FRecordset FStockPickingScreen::FillOnCreate_Implementation(FSuper Super, FVals Vals)
{
	// As in Odoo: the type a menu starts the transfer with is known before its places and its number are asked of it.
	if (!Vals.Has("picking_type_id"))
	{
		const FVals Start = Base::DefaultGet(*this);
		if (Start.Has("picking_type_id") && !Start.Get("picking_type_id").IsNull())
		{
			Vals.Set("picking_type_id", Start.Get("picking_type_id"));
		}
	}
	GoByContactGiven(Env(), Vals);
	TakeWhatIsOpen(Env(), Vals, "picking_type_id", "stock.picking.type", OfItsType);
	return Super(Vals);
}

namespace
{
	// What is planned on a transfer, the field of its moves that follows it, and whether open moves follow or drafts alone.
	struct FFollowed
	{
		std::string_view OnTransfer, OnMove;
		bool bWhileOpen;
	};
	constexpr auto FollowedByMoves = std::to_array<FFollowed>({{.OnTransfer = "scheduled_date", .OnMove = "date", .bWhileOpen = true}, {.OnTransfer = "location_id", .OnMove = "location_id", .bWhileOpen = false}, {.OnTransfer = "location_dest_id", .OnMove = "location_dest_id", .bWhileOpen = false}, {.OnTransfer = "partner_id", .OnMove = "partner_id", .bWhileOpen = false}, {.OnTransfer = "priority", .OnMove = "priority", .bWhileOpen = true}});

	// The moves of the transfers that are to follow a new value: the open ones, or the drafts whose own value was the
	// transfer's (one that goes from another place than the rest keeps it).
	FRecordset MovesFollowing(const FRecordset& Transfers, const FFollowed& What)
	{
		std::vector<st_id> Ids;
		for (const FRecordset&& Transfer : Transfers)
		{
			for (const FRecordset&& Move : Unfinished(AllLinked(Transfer, "move_ids")))
			{
				if (What.bWhileOpen || (StateOf(Move) == "draft" && IdIn(Move, What.OnMove) == IdIn(Transfer, What.OnTransfer)))
				{
					Ids.push_back(Move.Id());
				}
			}
		}
		return Transfers.Env()["stock.move"].Browse(Ids);
	}
} // namespace

bool FStockPickingScreen::TellMovesOnWrite_Implementation(FSuper Super, FVals Vals)
{
	if (Env().IsSudo()) // the engine plans moves by itself, each on its day: only what a person writes on the transfer goes to them
	{
		return Super(Vals);
	}
	std::vector<std::pair<FRecordset, const FFollowed*>> Following;
	for (const FFollowed& What : FollowedByMoves)
	{
		if (Vals.Has(What.OnTransfer))
		{
			RequireSeen(*this);
			Following.emplace_back(MovesFollowing(*this, What), &What);
		}
	}
	bool bDone = false;
	Env().Atomic([&]
	{
		bDone = Super(Vals);
		for (const auto& [Moves, What] : Following)
		{
			Base::Write(Moves, Env().Vals({{What->OnMove, Vals.Get(What->OnTransfer)}})); // asks the user's right to each, and its state once kept
		}
	});
	return bDone;
}

namespace
{
	// The field in which a warehouse names its operation type of this kind; none for a kind it has no such field for.
	const char* TypeFieldOf(std::string_view Code) noexcept
	{
		if (Code == "incoming")
		{
			return "in_type_id";
		}
		if (Code == "outgoing")
		{
			return "out_type_id";
		}
		return Code == "internal" ? "int_type_id" : nullptr;
	}
} // namespace

FValue FStockPickingScreen::DefaultPickingType_Implementation()
{
	const std::string Code(Env().Context("default_picking_type_code").AsStr());
	const char* const Link = TypeFieldOf(Code);
	if (Link == nullptr)
	{
		return {};
	}
	const FRecordset Warehouse = Stock::WarehouseOfUser(Env());
	const FRecordset Own = Warehouse.Related(Link);
	if (!Own.IsEmpty() && Own.Get("active").AsBool())
	{
		return FValue::Ref(Own.Id());
	}
	// Its own is archived: the first of the kind there is instead, as one made by hand; of this warehouse before another's.
	const FDomain OfKind{{.Field = "code", .OperatorCode = ST_EQ, .Value = Code}, {.Field = "company_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(Env().Company().Id())}};
	const FRecordset Here = Base::Search(Env()["stock.picking.type"], (OfKind && FDomain{{.Field = "warehouse_id", .OperatorCode = ST_IN, .Value = FValue::Ids(Warehouse)}}).Limit(1));
	return LinkOrNone((Here.IsEmpty() ? Base::Search(Env()["stock.picking.type"], FDomain(OfKind).Limit(1)) : Here).Id());
}

FVals FStockPickingScreen::OnchangePickingType_Implementation()
{
	const FRecordset Type = Related("picking_type_id");
	if (!Type.IsEmpty())
	{
		for (const FTaken& One : OfItsType)
		{
			Set(One.first, Type.Get(One.second));
		}
		GoByContact();
	}
	return Env().Vals();
}

// As Odoo: a receipt comes from the contact's own vendor location and a delivery goes to its own customer location.
void FStockPickingScreen::GoByContact()
{
	const FVals Places = PlacesByContact(Related("picking_type_id"), Related("partner_id"));
	for (const std::string_view Field : {"location_id", "location_dest_id"})
	{
		if (Places.Has(Field))
		{
			Set(Field, Places.Get(Field));
		}
	}
}

void FStockPickingScreen::OnchangePartnerPlaces_Implementation()
{
	if (StateOf(*this) == "draft" && Related("return_id").IsEmpty())
	{
		GoByContact();
	}
}

FVals FStockPickingScreen::OnchangePartnerWarning_Implementation()
{
	const FRecordset Chosen = Related("partner_id");
	if (Chosen.IsEmpty() || !Env().HasGroup("stock.group_warning_stock"))
	{
		return Env().Vals();
	}
	// Somebody at a company is warned of as the company is, unless they have words of their own (Odoo).
	const FRecordset Above = Chosen.Related("parent_id").Seen();
	const FRecordset Of = Chosen.Get("picking_warn").AsStr() == "no-message" && !Above.IsEmpty() ? Above : Chosen;
	const std::string Warn(Of.Get("picking_warn").AsStr());
	const std::string Message(Of.Get("picking_warn_msg").AsStr());
	const std::string Whose(Base::DisplayName(Of));
	if (Warn == "no-message" || Message.empty())
	{
		return Env().Vals();
	}
	if (Warn == "block")
	{
		Set("partner_id", FValue());
	}
	return Env().Vals({{"title", Env().Hold(FLocText::Format(LOCTEXT("PartnerWarning", "About {0}"), Whose))}, {"message", Env().Hold(Message)}});
}

// ---- the buttons ----

void FStockPickingScreen::ComputeAvailability_Implementation()
{
	for (const FStockPickingScreen& Transfer : *this)
	{
		Transfer.Availability = AvailabilityOf(Transfer);
	}
}

void FStockMoveLineScreen::ComputePastDate_Implementation()
{
	for (const FStockMoveLineScreen& Line : *this)
	{
		// access: whoever reads a line is told whether its lot is past a date, and nothing else of the lot
		Line.Set("past_date", IsFinished(Line) ? FValue() : PastDateOf(Line.Sudo().Related("lot_id")));
	}
}

void FStockPickingScreen::ComputeHasExpiredLots_Implementation()
{
	for (const FStockPickingScreen& Transfer : *this)
	{
		Transfer.HasExpiredLots = !ExpiredLinesOf(Transfer).IsEmpty();
	}
}

FVals FStockPickingScreen::ActionValidate_Implementation()
{
	return StockBackorder::ValidateTransfers(*this);
}

#undef LOCTEXT_NAMESPACE
