// The printed documents of a model (Screen.h): which there are, and those made in Studio, from making one to taking it away.
#include "Checks.h"
#include "FieldKinds.h"
#include "Layer.h"
#include "Paper.h"
#include "Screen.h"
#include "ScreenFields.h"
#include "Windows.h"

#include <Strata/Base.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Studio"

using namespace Strata;

namespace
{
	constexpr int64_t MostOwnDocuments = 30; // of one model

	// Whether a model has records people keep, which whoever asks may read: a question is gone once it is answered.
	bool HasRecordsToPrint(const FEnv& Env, const std::string& Model)
	{
		return Studio::MayRead(Env, Model) && !(Env[Model].Raw().cache->model->flags & ST_MF_ABSTRACT) &&
		       Base::Search(Env.Sudo()["ir.model"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}, {.Field = "transient", .OperatorCode = ST_EQ, .Value = true}}).IsEmpty();
	}

	// What a new document begins with: whom it is written to and the title. That is the only contact the records link to, or of
	// several the one apps call `partner_id`: an order has one for the delivery too.
	std::string StartOf(const FRecordset& Records, const std::string& Name)
	{
		const std::vector<std::string> Contacts = Records.FieldsWith("->res.partner");
		std::string Contact = Contacts.size() == 1 ? Contacts.front() : "";
		if (std::ranges::find(Contacts, "partner_id") != Contacts.end())
		{
			Contact = "partner_id";
		}
		const std::string Address = Contact.empty() ? "" : " address=\"" + Contact + "\" lang=\"" + Contact + ".lang\"";
		std::string Title = "<title string=\"" + Studio::Escaped(Name) + "\"/>";
		for (const char* Named : {"complete_name", "name"}) // the field a model calls its records by is not told to an app
		{
			Title = Studio::SlotOf(Records, Named) ? "<title><field name=\"" + std::string(Named) + "\"/></title>" : Title;
		}
		return "<document string=\"" + Studio::Escaped(Name) + "\"" + Address + ">" + Title + "</document>";
	}
} // namespace

std::string Studio::TitleOfDocument(const FRecordset& Document)
{
	std::string Name;
	try
	{
		Name = TitleOf(WholeScreen(Document));
	}
	catch (const FError&)
	{ // an app that is at fault: the others are listed all the same
	}
	return Name.empty() ? TextIn(Document, "name") : Name;
}

bool Studio::HasBeenPublished(const FRecordset& Document)
{
	return Document.Get("key").AsStr() != DocumentKey || !PublishedOn(Document, 1).IsEmpty();
}

std::string FStudioScreen::Documents_Implementation(std::string_view Model)
{
	Studio::RequireSettings(Env());
	Studio::FDocument Out = Studio::FDocument::array();
	if (!Studio::MayRead(Env(), std::string(Model)))
	{
		return Out.dump();
	}
	const FDomain There = FDomain{{.Field = "active", .OperatorCode = ST_EQ, .Value = true}} || FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Studio::DocumentKey}};
	const FDomain Documents{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}, {.Field = "type", .OperatorCode = ST_EQ, .Value = Studio::PaperKind}, {.Field = "inherit_id", .OperatorCode = ST_EQ, .Value = FValue()}};
	for (const FRecordset&& View : Base::Search(Env().Sudo()["ir.ui.view"], (Documents && There).OrderBy("priority, id").WithArchived()))
	{
		const bool bActive = View.Get("active").AsBool();
		const bool bDown = !bActive && Studio::HasBeenPublished(View);
		Out.push_back({{"view", View.Id()}, {"name", Studio::TitleOfDocument(View)}, {"own", View.Get("key").AsStr() == Studio::DocumentKey}, {"published", bActive}, {"down", bDown}});
	}
	return Out.dump();
}

int64_t FStudioScreen::MakeDocument_Implementation(std::string_view Model, std::string_view Name)
{
	Studio::RequireSettings(Env());
	const std::string Of(Model), Called(Name);
	if (!HasRecordsToPrint(Env(), Of))
	{
		throw FMissingError(LOCTEXT("NothingToPrint", "There are no records here that could be printed."));
	}
	if (!Studio::IsLabel(Called))
	{
		throw FError(FLocText::Format(LOCTEXT("DocumentName", "Give the document a name of at most {0} characters."), Studio::LongestLabel));
	}
	const FRecordset Views = Env().Sudo()["ir.ui.view"];
	Env().LockKey("making a document");
	if (Base::SearchCount(Views, FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Studio::DocumentKey}, {.Field = "model", .OperatorCode = ST_EQ, .Value = Of}}.WithArchived()) >= MostOwnDocuments)
	{
		throw FError(FLocText::Format(LOCTEXT("DocumentsMost", "At most {0} documents can be made here. Take one away first."), MostOwnDocuments));
	}
	return Base::Create(Views, Env().Vals({{"name", Called}, {"model", Of}, {"type", Studio::PaperKind}, {"key", Studio::DocumentKey}, {"active", false}, {"arch_db", StartOf(Env()[Of], Called)}})).Id();
}

void FStudioScreen::DropDocument_Implementation(int64_t View)
{
	Studio::RequireSettings(Env());                  // first: nobody else makes them wait who arrange the document
	Cast<FStudioVersion>(*this).KeepToOneself(View); // what is published meanwhile would have nothing to be published on
	RequireEditor(View);
	const FRecordset Going = ScreenCalled(View);
	if (Going.Get("key").AsStr() != Studio::DocumentKey)
	{
		throw FError(LOCTEXT("ShippedDocument", "This document belongs to an app. Only one made in Studio can be deleted."));
	}
	Base::Unlink(Going); // with its layer (FStudioView), its drafts and its history
}

#undef LOCTEXT_NAMESPACE
