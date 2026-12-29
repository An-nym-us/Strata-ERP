// Who may let the goods of a transfer go: which transfers need an approval, who gives it, and the marks of those that wait.
#include "StockApproval.h"
#include "StockCountParts.h"
#include "StockDocumentParts.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "stock/StockEngineParts.h"

#include <array>
#include <functional>
#include <map>
#include <string>
#include <string_view>

using namespace Strata;
using namespace StockEngine;

#define LOCTEXT_NAMESPACE "Stock"

namespace
{
	constexpr auto ApprovalFields = std::to_array<std::string_view>({"approval_state", "approval_asked_by_id", "approval_asked_on", "approved_by_id", "approved_on"});

	bool IsWaiting(const FRecordset& Transfer)
	{
		return Transfer.Sudo().Get("approval_state").AsStr() == "to_approve";
	}

	// Which records need an approval, and whether the person at work gives it: the switch and the role are asked once for each
	// company. Records are read as the system: what is asked is what they are, not what the person may see of them.
	class FApprovalRules
	{
	public:
		explicit FApprovalRules(const FEnv& Where) : Env(Where)
		{
		}
		// Of a transfer, or anything else with an operation type and a company of its own (a pick round).
		bool Needs(const FRecordset& Transfer)
		{
			return SaysSo(Transfer) && IsOn(Transfer.Sudo().Related("company_id"));
		}
		// Of a move: its own type or its transfer's says so, and the transfer's company decides.
		bool MoveNeeds(const FRecordset& Move)
		{
			const FRecordset Transfer = Move.Sudo().Related("picking_id");
			return (SaysSo(Move) || (!Transfer.IsEmpty() && SaysSo(Transfer))) && IsOn((Transfer.IsEmpty() ? Move.Sudo() : Transfer).Related("company_id"));
		}
		// Whether the person at work is an Inventory administrator in the company, or nobody is: the system user, whom no
		// request can be. Being the system for a while (sudo) does not count: the person is the same.
		bool MayApprove(const FRecordset& Company)
		{
			const auto Found = Allowed.find(Company.Id());
			return Found != Allowed.end() ? Found->second : Allowed.emplace(Company.Id(), AsksNobody() || IsAdministratorIn(Company)).first->second;
		}
		bool MustAsk(const FRecordset& Transfer)
		{
			return Needs(Transfer) && !MayApprove(Transfer.Sudo().Related("company_id"));
		}
		bool MoveMustAsk(const FRecordset& Move)
		{
			const FRecordset Transfer = Move.Sudo().Related("picking_id");
			return MoveNeeds(Move) && !MayApprove((Transfer.IsEmpty() ? Move.Sudo() : Transfer).Related("company_id"));
		}

	private:
		static bool SaysSo(const FRecordset& One)
		{
			const FRecordset Type = One.Sudo().Related("picking_type_id");
			return !Type.IsEmpty() && Type.Get("needs_approval").AsBool();
		}
		bool IsOn(const FRecordset& Company)
		{
			const auto Found = Switched.find(Company.Id());
			return Found != Switched.end() ? Found->second : Switched.emplace(Company.Id(), StockApproval::IsSwitchedOn(Company)).first->second;
		}
		[[nodiscard]] bool AsksNobody() const
		{
			return Env.Uid() == Env.Sudo().Ref("base.user_root").Id();
		}
		[[nodiscard]] bool IsAdministratorIn(const FRecordset& Company) const
		{
			try
			{
				const auto Scope = Env.WithCompany(Company);
				return Env.HasGroup(StockCounting::Administrator);
			}
			catch (const FAccessError&) // not a company of theirs
			{
				return false;
			}
		}

		FEnv Env;
		std::map<st_id, bool> Switched{}, Allowed{};
	};

	// Takes everything the transfers say of an approval off them.
	// access: as the system; each caller asked the user's right, or follows what happened to the transfer
	void ForgetApproval(const FRecordset& Transfers)
	{
		FVals Nothing = Transfers.Env().Vals({});
		for (const std::string_view Field : ApprovalFields)
		{
			Nothing.Set(Field, FValue());
		}
		Base::Write(Transfers.Sudo(), Nothing);
	}

	void RefuseTypedApproval(const FEnv& Env, const FVals& Vals)
	{
		for (const std::string_view Field : ApprovalFields)
		{
			if (Vals.Has(Field) && !Env.IsSudo())
			{
				throw FError(LOCTEXT("ApprovalTyped", "An approval is not typed in: it is asked for and given with the buttons of the transfer."));
			}
		}
	}

	// Runs a write by a person that may take confirmed records out of their approval (another operation type, transfer or
	// company), and refuses it when it did. What the engine writes as the system keeps each move with its own type.
	// A draft is still being made up: its maker chooses what it is, as for a new one.
	// review: that no button ends in a write by the system, or of a draft, that takes a record out of its approval
	bool WriteUnlessItEscapes(const FRecordset& Records, bool (FApprovalRules::*MustAsk)(const FRecordset&), const std::function<bool()>& Write)
	{
		if (Records.Env().IsSudo())
		{
			return Write();
		}
		RequireSeen(Records); // before anything is read of them: one that is hidden is answered as one that is not there
		bool bDone = false;
		Records.Env().Atomic([&]
		{
			FApprovalRules Before(Records.Env());
			FApprovalRules After(Records.Env());
			const FRecordset Held = Records.Filtered([&](const FRecordset& One)
			{ return StateOf(One.Sudo()) != "draft" && (Before.*MustAsk)(One); });
			bDone = Write();
			if (!Held.Filtered([&](const FRecordset& One)
			{ return !(After.*MustAsk)(One); })
			         .IsEmpty())
			{
				throw FAccessError(LOCTEXT("ApprovalEscaped", "This would take goods out of the approval they need. Ask an Inventory administrator, or cancel and start again."));
			}
		});
		return bDone;
	}
} // namespace

namespace StockApproval
{
	bool IsSwitchedOn(const FRecordset& Company)
	{
		const FEnv System = Company.Env().Sudo();
		try
		{
			const auto Scope = System.WithCompany(Company);
			// access: the server asks whether an approval is needed; nobody is shown the setting
			return System.Setting("stock_approvals").AsBool();
		}
		// review: the settings of a company the person does not work in cannot be read, even as the system: its approvals count
		// as switched on, so an operation type of it that says so still asks
		catch (const FAccessError&) // untested: no step of a person reaches another company's transfers today
		{
			return true;
		}
	}

	void RequireApproval(const FRecordset& Moves)
	{
		FApprovalRules Rules(Moves.Env());
		const FRecordset Refused = Moves.Filtered([&](const FRecordset& Move)
		{ return Rules.MoveMustAsk(Move); });
		if (!Refused.IsEmpty())
		{
			throw FAccessError(FLocText::Format(LOCTEXT("ApprovalNeeded", "{0}: an Inventory administrator validates this. Nothing has moved: open the transfer and ask for approval."), NamesOf(Refused.Mapped("picking_id"))));
		}
	}

	bool MustAskAny(const FRecordset& Transfers)
	{
		FApprovalRules Rules(Transfers.Env());
		return !Transfers.Filtered([&](const FRecordset& Transfer)
		{ return Rules.MustAsk(Transfer); })
		            .IsEmpty();
	}

	// review: a switch turned off at the same moment may leave a mark behind; it keeps nobody from validating the transfer, and
	// goes with its state or with the next change of a switch
	void AskFor(const FRecordset& Transfers)
	{
		Transfers.Sudo().LockForChange(); // access: the callers asked the user's right to change them
		FApprovalRules Rules(Transfers.Env());
		for (const FRecordset&& Transfer : Transfers)
		{
			if (IsFinished(Transfer) || !Rules.Needs(Transfer))
			{
				throw FError(FLocText::Format(LOCTEXT("NoApprovalNeeded", "{0} needs no approval."), std::string(Base::DisplayName(Transfer))));
			}
			if (AvailabilityOf(Transfer) == "none")
			{
				throw FError(FLocText::Format(LOCTEXT("NothingToApprove", "{0}: nothing is ready yet, so there is nothing to approve."), std::string(Base::DisplayName(Transfer))));
			}
			if (!IsWaiting(Transfer))
			{
				Base::Write(Transfer.Sudo(), Transfer.Env().Vals({{"approval_state", "to_approve"}, {"approval_asked_by_id", FValue::Ref(Transfer.Env().Uid())}, {"approval_asked_on", FValue(Now())}}));
				PostNote(Transfer, LOCTEXT("ApprovalAsked", "Asked for approval. An Inventory administrator validates the transfer.").ToString());
			}
		}
	}

	void ForgetUnneeded(const FEnv& Where)
	{
		// access: a switch or a type is for everybody's transfers; what they say of an approval nobody waits for goes with it
		const FRecordset Waiting = Base::Search(Where.Sudo()["stock.picking"], FDomain{{.Field = "approval_state", .OperatorCode = ST_EQ, .Value = "to_approve"}});
		FApprovalRules Rules(Where);
		const FRecordset Free = Waiting.Filtered([&](const FRecordset& Transfer)
		{ return !Rules.Needs(Transfer); });
		if (!Free.IsEmpty()) // untested: it only spares a write about no transfers
		{
			Free.LockForChange();
			ForgetApproval(Free);
		}
	}
} // namespace StockApproval

// ---- operation types, rounds and counts ----

namespace
{
	// For whoever reads the record: whether its company has approvals switched on. A form not told its company yet is one of
	// the company at work.
	template <class RecordType>
	void SayWhetherSwitchedOn(RecordType& Records)
	{
		for (const RecordType& One : Records)
		{
			const FRecordset Company = One.Sudo().Related("company_id");
			One.UsesApprovals = StockApproval::IsSwitchedOn(Company.IsEmpty() ? One.Env().Company() : Company);
		}
	}
	// Whether the reader would be refused validating these: what the buttons show.
	template <class RecordType>
	void SayWhoMustAsk(RecordType& Records)
	{
		FApprovalRules Rules(Records.Env());
		for (const RecordType& One : Records)
		{
			One.MustAskApproval = !IsFinished(One) && Rules.MustAsk(One);
		}
	}
} // namespace

void FStockApprovalType::ComputeUsesApprovals_Implementation()
{
	SayWhetherSwitchedOn(*this);
}

bool FStockApprovalType::ForgetOnWrite_Implementation(FSuper Super, FVals Vals)
{
	bool bDone = false;
	Env().Atomic([&]
	{
		bDone = Super(Vals); // which asks the user's right to change the types
		if (Vals.Has("needs_approval"))
		{
			StockApproval::ForgetUnneeded(Env());
		}
	});
	return bDone;
}

void FStockApprovalBatch::ComputeMustAskApproval_Implementation()
{
	SayWhoMustAsk(*this);
}

void FStockApprovalCount::ComputeUsesApprovals_Implementation()
{
	SayWhetherSwitchedOn(*this);
}

// ---- transfers and moves ----

void FStockApprovalPicking::ComputeMustAskApproval_Implementation()
{
	SayWhoMustAsk(*this);
}

FRecordset FStockApprovalPicking::RefuseTypedOnCreate_Implementation(FSuper Super, FVals Vals)
{
	RefuseTypedApproval(Env(), Vals);
	return Super(Vals);
}

bool FStockApprovalPicking::GuardApprovalOnWrite_Implementation(FSuper Super, FVals Vals)
{
	RefuseTypedApproval(Env(), Vals);
	const auto Write = [&]
	{ return Super(Vals); };
	return Vals.Has("picking_type_id") || Vals.Has("company_id") ? WriteUnlessItEscapes(*this, &FApprovalRules::MustAsk, Write) : Write();
}

bool FStockApprovalMove::GuardApprovalOnWrite_Implementation(FSuper Super, FVals Vals)
{
	const auto Write = [&]
	{ return Super(Vals); };
	return Vals.Has("picking_id") || Vals.Has("picking_type_id") || Vals.Has("company_id") ? WriteUnlessItEscapes(*this, &FApprovalRules::MoveMustAsk, Write) : Write();
}

std::string FStockApprovalPicking::ActionAskApproval_Implementation()
{
	RequireSeen(*this);
	CheckAccess(EPerm::Write);
	Env().Atomic([&]
	{
		Cast<FStockPicking>(Filtered([](const FRecordset& Transfer)
		{ return StateOf(Transfer) == "draft"; }))
			.ActionConfirm(); // as validating a draft does: what is ready is known once it holds stock
		StockApproval::AskFor(*this);
	});
	return LOCTEXT("ApprovalWaits", "Thank you. An Inventory administrator looks at the transfer, and the goods move when they validate it.").ToString();
}

bool FStockApprovalPicking::ActionSendBack_Implementation()
{
	RequireSeen(*this);
	CheckAccess(EPerm::Write);
	Env().Atomic([&]
	{
		Sudo().LockForChange(); // access: asked above; its mark is read as kept
		FApprovalRules Rules(Env());
		for (const FRecordset& Transfer : *this)
		{
			if (!Rules.MayApprove(Transfer.Sudo().Related("company_id")))
			{
				throw FAccessError(LOCTEXT("ApprovalAdministrator", "Only an Inventory administrator of the transfer's company does this."));
			}
			if (!IsWaiting(Transfer))
			{
				throw FError(FLocText::Format(LOCTEXT("NotWaitingForApproval", "{0} does not wait for approval."), std::string(Base::DisplayName(Transfer))));
			}
			ForgetApproval(Transfer);
			PostNote(Transfer, LOCTEXT("ApprovalSentBack", "Sent back without approval. Look at the transfer again, then ask once more.").ToString());
		}
	});
	return true; // untested (return false): the screens read the record again whatever a button answers
}

void FStockApprovalPicking::SettleApproval_Implementation()
{
	FApprovalRules Rules(Env());
	for (const FRecordset& Transfer : *this)
	{
		if (!IsFinished(Transfer) || !IsWaiting(Transfer))
		{
			continue;
		}
		if (StateOf(Transfer) == "done" && Rules.Needs(Transfer))
		{
			// access: the one who validated it was asked whether they may approve before its goods moved (RequireApproval)
			Base::Write(Transfer.Sudo(), Env().Vals({{"approval_state", "approved"}, {"approved_by_id", FValue::Ref(Env().Uid())}, {"approved_on", FValue(Now())}}));
			continue;
		}
		ForgetApproval(Transfer);
	}
}

#undef LOCTEXT_NAMESPACE
