// The one question of a validation (StockBackorder.h): what of the transfers is not ready, which goods are past their
// expiration date, and what somebody answered. Nothing the window shows is trusted: with the answer the transfers are kept,
// the user's right to them is asked and the question is worked out anew; when it is another one by then, it is asked again.
#include "StockBackorder.h"

#include "StockApproval.h"
#include "StockBatch.h"
#include "StockEngineParts.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockMoves.h"

#include <algorithm>
#include <exception>
#include <functional>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	// One row of the question: goods of a transfer that are not all ready (how much was asked for and is ready), or that are
	// past their expiration date (their lot, its date and how much of it would go).
	struct FAskedGoods
	{
		st_id Transfer = 0;
		st_id Product = 0;
		st_id Lot = 0;
		st_id Unit = 0;
		double Asked = 0;
		double Ready = 0;
		FDatetimeValue Date{};
	};
	struct FQuestion
	{
		std::vector<FAskedGoods> Short;
		std::vector<FAskedGoods> Expired;
		[[nodiscard]] bool IsEmpty() const noexcept
		{
			return Short.empty() && Expired.empty();
		}
		// All the question is about in one text, the same whatever order the transfers come in: an answer is to just this.
		std::string About() const
		{
			std::vector<std::string> Rows;
			const auto Say = [&Rows](const char* What, const std::vector<FAskedGoods>& Goods)
			{
				for (const FAskedGoods& One : Goods)
				{
					std::string Row = What;
					for (const st_id Id : {One.Transfer, One.Product, One.Lot, One.Unit})
					{
						Row += " " + std::to_string(Id);
					}
					Rows.push_back(Row + " " + std::to_string(One.Asked) + " " + std::to_string(One.Ready) + " " + std::to_string(One.Date.Micros));
				}
			};
			Say("short", Short);
			Say("expired", Expired);
			std::ranges::stable_sort(Rows);
			std::string Text;
			for (const std::string& Row : Rows)
			{
				Text += Row + "\n";
			}
			return Text;
		}
	};
	// Thrown by a step that meets an open question, and caught in this file (AskWhenOpen) once the step is taken back.
	struct FOpenQuestion : std::exception
	{
		FOpenQuestion(FQuestion Asked, std::vector<st_id> Of, st_id By) noexcept
			: Question(std::move(Asked)), Transfers(std::move(Of)), Batch(By)
		{
		}
		FQuestion Question;
		std::vector<st_id> Transfers;
		st_id Batch;
	};

	// What has to be decided before the transfers are validated: the rest of those whose operation type asks, and whether
	// goods past their expiration date go, which a type cannot answer.
	FQuestion QuestionOf(const FRecordset& Transfers)
	{
		FQuestion Question;
		for (const FRecordset&& Transfer : Transfers)
		{
			if (Transfer.Related("picking_type_id").Get("create_backorder").AsStr() == "ask")
			{
				for (const auto& [Id, Ready] : MovesNotAllReady(Transfer))
				{
					const FRecordset Move = Transfer.Env()["stock.move"].Browse({Id});
					Question.Short.push_back({.Transfer = Transfer.Id(), .Product = IdIn(Move, "product_id"), .Unit = IdIn(Move, "uom_id"), .Asked = Move.Get("product_uom_qty").AsFloat(), .Ready = InProductUnit(Move, Ready, true)});
				}
			}
			for (const FRecordset&& Line : ExpiredLinesOf(Transfer))
			{
				// access: whoever validates the line is told the date of its lot, which is why they are asked
				const FRecordset Lot = Line.Sudo().Related("lot_id");
				Question.Expired.push_back({.Transfer = Transfer.Id(), .Product = IdIn(Line, "product_id"), .Lot = Lot.Id(), .Unit = IdIn(Line, "uom_id"), .Ready = Line.Get("quantity").AsFloat(), .Date = Lot.Get("expiration_date").AsDatetime()});
			}
		}
		return Question;
	}

	void AddGoods(const FEnv& System, st_id Wizard, std::string_view Of, const std::vector<FAskedGoods>& Goods)
	{
		std::vector<FVals> Rows;
		Rows.reserve(Goods.size());
		for (const FAskedGoods& One : Goods)
		{
			Rows.push_back(System.Vals({{Of, FValue::Ref(Wizard)}, {"picking_id", FValue::Ref(One.Transfer)}, {"product_id", FValue::Ref(One.Product)}, {"lot_id", LinkOrNone(One.Lot)}, {"expiration_date", One.Lot != 0 ? FValue(One.Date) : FValue()}, {"quantity_asked", FValue(One.Asked)}, {"quantity_ready", FValue(One.Ready)}, {"uom_id", FValue::Ref(One.Unit)}}));
		}
		System["stock.backorder.confirmation.goods"].CreateMany(Rows);
	}
	// The transfers to tick off, each once: only where more than one leaves a rest, for else the two buttons say it.
	void AddTransfers(const FEnv& System, st_id Wizard, const std::vector<FAskedGoods>& Short)
	{
		std::vector<st_id> Transfers;
		for (const FAskedGoods& One : Short)
		{
			if (Transfers.empty() || Transfers.back() != One.Transfer) // the rows come transfer by transfer
			{
				Transfers.push_back(One.Transfer);
			}
		}
		if (Transfers.size() < 2)
		{
			return;
		}
		std::vector<FVals> Rows;
		Rows.reserve(Transfers.size());
		for (const st_id Transfer : Transfers)
		{
			Rows.push_back(System.Vals({{"wizard_id", FValue::Ref(Wizard)}, {"picking_id", FValue::Ref(Transfer)}}));
		}
		System["stock.backorder.confirmation.line"].CreateMany(Rows);
	}
	// The window with this question, or this news, over the screen it was asked from.
	FVals WindowOn(const FEnv& Env, const std::string& Title, st_id Wizard)
	{
		return Env.Vals({{"type", "ir.actions.act_window"}, {"name", Env.Hold(Title)}, {"res_model", "stock.backorder.confirmation"}, {"view_mode", "form"}, {"target", "new"}, {"res_id", Wizard}});
	}
	// The window that asks. The question is the user's own, though only the server may make one.
	// access: made as the system from what the step just read of transfers the user sees (RequireSeen)
	FVals WindowOf(const FEnv& Env, const FOpenQuestion& Open, bool bAgain)
	{
		const FEnv System = Env.Sudo();
		const std::string About = Open.Question.About();
		const st_id Wizard = Base::Create(System["stock.backorder.confirmation"], System.Vals({{"pick_ids", FValue::Ids(Open.Transfers)}, {"batch_id", LinkOrNone(Open.Batch)}, {"show_transfers", Open.Transfers.size() > 1}, {"is_asked_again", bAgain}, {"asked_about", FValue(About)}})).Id();
		AddGoods(System, Wizard, "short_of_id", Open.Question.Short);
		AddGoods(System, Wizard, "expired_of_id", Open.Question.Expired);
		AddTransfers(System, Wizard, Open.Question.Short);
		const std::string Title = (Open.Question.Short.empty() ? LOCTEXT("AskExpired", "Send expired goods?") : LOCTEXT("AskBackorder", "Create a backorder?")).ToString();
		return WindowOn(Env, Title, Wizard);
	}

	void RefuseTyped(const FEnv& Env, const FVals& Vals, std::initializer_list<std::string_view> Fields)
	{
		for (const std::string_view Field : Fields)
		{
			if (Vals.Has(Field) && !Env.IsSudo())
			{
				throw FError(LOCTEXT("BackorderTyped", "What a validation asks about is not typed in: only whether a transfer makes a backorder is."));
			}
		}
	}
} // namespace

FVals StockBackorder::AskWhenOpen(const FEnv& Env, const std::string& Answered, const std::function<FVals()>& Step)
{
	try
	{
		FVals Out = Env.Vals();
		Env.Atomic([&]
		{ Out = Step(); });
		return Out;
	}
	catch (const FOpenQuestion& Open)
	{
		return WindowOf(Env, Open, !Answered.empty());
	}
}

// access: made as the system, for whoever validated: the words are of transfers they just validated or saw
FVals StockBackorder::WindowTelling(const FEnv& Env, const std::string& Words)
{
	const FEnv System = Env.Sudo();
	const st_id Wizard = Base::Create(System["stock.backorder.confirmation"], System.Vals({{"told", FValue(Words)}})).Id();
	return WindowOn(Env, LOCTEXT("WhatHappened", "What Happened").ToString(), Wizard);
}

void StockBackorder::RequireDecided(const FRecordset& Transfers, st_id Batch, const std::string& Answered)
{
	FQuestion Question = QuestionOf(Transfers);
	if (!Question.IsEmpty() && Question.About() != Answered)
	{
		throw FOpenQuestion(std::move(Question), Transfers.Ids(), Batch);
	}
}

// speed: the transfers are kept twice, here before the question and by the engine after it; the second time waits for nobody
FVals StockBackorder::ValidateTransfers(const FRecordset& Transfers, const std::string& Answered)
{
	const FEnv Env = Transfers.Env();
	return AskWhenOpen(Env, Answered, [&]
	{
		PrepareToValidate(Transfers); // what a draft would do is known once it holds stock; asked about, it is a draft again
		if (!Answered.empty() && Unfinished(Transfers).IsEmpty())
		{
			throw FError(FLocText::Format(LOCTEXT("ValidatedMeanwhile", "{0}: somebody validated or cancelled this meanwhile. Your answer changed nothing."), NamesOf(Transfers)));
		}
		StockApproval::RequireApproval(Unfinished(AllLinked(Transfers, "move_ids"))); // who may not validate is not asked how
		RequireDecided(Transfers, 0, Answered);
		Transfers.Call(Stock::ValidateTransfer);
		return Env.Vals();
	});
}

bool FStockBackorderConfirmation::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RefuseTyped(Env(), Vals, {"pick_ids", "batch_id", "show_transfers", "is_asked_again", "asked_about", "told"});
	return Super(Vals);
}

bool FStockBackorderConfirmationLine::CheckOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RefuseTyped(Env(), Vals, {"wizard_id", "picking_id"});
	return Super(Vals);
}

FVals FStockBackorderConfirmation::Process_Implementation()
{
	const FRecordset Without = AllLinked(*this, "line_ids").Filtered([](const FRecordset& Line)
	{ return !Line.Get("to_backorder").AsBool(); });
	return Answer(AllLinked(Without, "picking_id").Ids());
}

FVals FStockBackorderConfirmation::ProcessCancelBackorder_Implementation()
{
	return Answer(AllLinked(*this, "pick_ids").Ids());
}

FVals FStockBackorderConfirmation::Answer(const std::vector<st_id>& WithoutBackorder)
{
	EnsureOne();
	RequireSeen(*this);
	const std::string Answered(Get("asked_about").AsStr());
	const FContextScope Chosen = Env().WithContext({{"picking_ids_not_to_backorder", FValue::Ids(WithoutBackorder)}}); // Odoo's word for it, read in StockDone.cpp
	const FRecordset Batch = AllLinked(*this, "batch_id");
	return Batch.IsEmpty() ? StockBackorder::ValidateTransfers(AllLinked(*this, "pick_ids"), Answered) : FinishRound(Batch, Answered);
}

#undef LOCTEXT_NAMESPACE
