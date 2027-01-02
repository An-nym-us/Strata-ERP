// The printed documents of a model (Screen.h): which there are, and those made in Studio, from making or copying one to taking
// it away.
#include "Checks.h"
#include "CopiedDocuments.h"
#include "FieldKinds.h"
#include "LabelSheets.h"
#include "Layer.h"
#include "Paper.h"
#include "Screen.h"
#include "ScreenFields.h"
#include "Windows.h"

#include <Strata/Base.h>
#include <pugixml.hpp>

#include <algorithm>
#include <set>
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

	// Refuses one more document of this name for a model, and has the others wait who make one, so that none is too many.
	void RequireRoomFor(const FEnv& Env, const std::string& Model, const std::string& Name)
	{
		if (!HasRecordsToPrint(Env, Model))
		{
			throw FMissingError(LOCTEXT("NothingToPrint", "There are no records here that could be printed."));
		}
		if (!Studio::IsLabel(Name))
		{
			throw FError(FLocText::Format(LOCTEXT("DocumentName", "Give the document a name of at most {0} characters."), Studio::LongestLabel));
		}
		Env.LockKey("making a document");
		if (Base::SearchCount(Env.Sudo()["ir.ui.view"], FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Studio::DocumentKey}, {.Field = "model", .OperatorCode = ST_EQ, .Value = Model}}.WithArchived()) >= MostOwnDocuments)
		{
			throw FError(FLocText::Format(LOCTEXT("DocumentsMost", "At most {0} documents can be made here. Take one away first."), MostOwnDocuments));
		}
	}

	// A document of Studio's, in nobody's Print menu yet. `Copied`: what it is a copy of, empty for none.
	int64_t MakeView(const FEnv& Env, const std::string& Model, const std::string& Name, const std::string& Arch, const std::string& Copied = "")
	{
		FVals Values = Env.Vals({{"name", Name}, {"model", Model}, {"type", Studio::PaperKind}, {"key", Studio::DocumentKey}, {"active", false}, {"arch_db", Arch}});
		if (!Copied.empty())
		{
			Values.Set("studio_copied", Copied);
		}
		return Base::Create(Env.Sudo()["ir.ui.view"], Values).Id(); // access: RequireSettings, which both callers ask first
	}

	// Whom a new letter is written to: the only contact the records link to, or of several the one apps call `partner_id`, as an order
	// has one for the delivery too. As attributes, empty for nobody.
	std::string AddressOf(const FRecordset& Records)
	{
		const std::vector<std::string> Contacts = Records.FieldsWith("->res.partner");
		std::string Contact = Contacts.size() == 1 ? Contacts.front() : "";
		if (std::ranges::find(Contacts, "partner_id") != Contacts.end())
		{
			Contact = "partner_id";
		}
		return Contact.empty() ? "" : " address=\"" + Contact + "\" lang=\"" + Contact + ".lang\"";
	}

	// What a new document begins with: the title, and what stands at its sheet. `Labels`: of a sheet of labels, which is written to nobody
	// (NewSheetOf), empty for a letter.
	std::string StartOf(const FRecordset& Records, const std::string& Name, const std::string& Labels)
	{
		std::string Title = "<title string=\"" + Studio::Escaped(Name) + "\"/>";
		for (const char* Named : {"complete_name", "name"}) // the field a model calls its records by is not told to an app
		{
			Title = Studio::SlotOf(Records, Named) ? "<title><field name=\"" + std::string(Named) + "\"/></title>" : Title;
		}
		return "<document string=\"" + Studio::Escaped(Name) + "\"" + (Labels.empty() ? AddressOf(Records) : Labels) + ">" + Title + "</document>";
	}

	// ---- which there are ----

	// The documents of these models, in the order the Print menu has them, also those made here that it does not show. Under Sudo.
	FRecordset DocumentsOf(const FEnv& System, const FDomain& Models)
	{
		const FDomain There = FDomain{{.Field = "active", .OperatorCode = ST_EQ, .Value = true}} || FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = Studio::DocumentKey}};
		const FDomain Documents{{.Field = "type", .OperatorCode = ST_EQ, .Value = Studio::PaperKind}, {.Field = "inherit_id", .OperatorCode = ST_EQ, .Value = FValue()}};
		return Base::Search(System["ir.ui.view"], (Models && Documents && There).OrderBy("priority, id").WithArchived());
	}

	// How the sheet of a document is divided where it is one of labels, "4x12"; empty for a letter, and for one that does not open.
	std::string LabelsOf(const FRecordset& View)
	{
		pugi::xml_document Document;
		try
		{
			const std::string Arch = Studio::WholeScreen(View);
			// not fuzzed: the engine read and bounded it before
			Document.load_buffer(Arch.data(), Arch.size());
		}
		catch (const FError&)
		{ // an app that is at fault: the others are listed all the same
		}
		return Document.document_element().attribute("labels").value();
	}

	// One line of the list. `View`: under Sudo.
	Studio::FDocument LineOf(const FRecordset& View)
	{
		const bool bOffered = View.Get("active").AsBool(), bPublished = Studio::HasBeenPublished(View), bOwn = View.Get("key").AsStr() == Studio::DocumentKey;
		const std::string Name = Studio::TitleOfDocument(View), Model = Studio::TextIn(View, "model"), Labels = LabelsOf(View);
		return {{"view", View.Id()}, {"name", Name}, {"own", bOwn}, {"published", bPublished}, {"offered", bOffered}, {"model", Model}, {"labels", Labels}};
	}

	// The documents a window prints that somebody opens for records of `Model`, as one that asks how many labels they want: those of the
	// models whose records are gone once it is closed, and that link to it by one field. Under Sudo.
	// access: a model counts where whoever `Env` works for may read it, which is never asked as the system, and its links are those they see
	std::vector<FRecordset> DocumentsOfWindows(const FEnv& Env, const std::string& Model)
	{
		std::set<std::string> Linked;
		for (const FRecordset&& Found : Base::Search(Env.Sudo()["ir.model"], FDomain{{.Field = "transient", .OperatorCode = ST_EQ, .Value = true}}))
		{
			const std::string Asking = Studio::TextIn(Found, "model");
			if (Studio::MayRead(Env, Asking) && Env[Asking].FieldsWith("->" + Model).size() == 1)
			{
				Linked.insert(Asking);
			}
		}
		std::vector<FRecordset> Out;
		for (const FRecordset&& View : DocumentsOf(Env.Sudo(), FDomain{{.Field = "model", .OperatorCode = ST_NE, .Value = Model}}))
		{
			if (Linked.contains(Studio::TextIn(View, "model")))
			{
				Out.push_back(View);
			}
		}
		return Out;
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
	for (const FRecordset&& View : DocumentsOf(Env().Sudo(), FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model}}))
	{
		Out.push_back(LineOf(View));
	}
	for (const FRecordset& View : DocumentsOfWindows(Env(), std::string(Model)))
	{
		Out.push_back(LineOf(View));
	}
	return Out.dump();
}

int64_t FStudioScreen::MakeDocument_Implementation(std::string_view Model, std::string_view Name, std::string_view Sheet)
{
	Studio::RequireSettings(Env());
	const std::string Of(Model), Called(Name), Labels = Studio::NewSheetOf(Sheet);
	RequireRoomFor(Env(), Of, Called);
	return MakeView(Env(), Of, Called, StartOf(Env()[Of], Called, Labels));
}

int64_t FStudioScreen::CopyDocument_Implementation(int64_t View, std::string_view Name)
{
	Studio::RequireSettings(Env());
	RequireEditor(View);
	const FRecordset Copied = ScreenCalled(View);
	if (!Studio::IsPaper(Copied))
	{
		throw FMissingError(LOCTEXT("NoDocument", "This is no printed document."));
	}
	const std::string Of = Studio::TextIn(Copied, "model"), Called(Name);
	RequireRoomFor(Env(), Of, Called);
	// review: with its roles, never as WholeScreen has it: the copy would show everybody what is kept from some
	const std::string Arch = Studio::CopiedAs(Studio::WholeWithRoles(Copied), Called);
	return MakeView(Env(), Of, Called, Arch, Arch);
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
