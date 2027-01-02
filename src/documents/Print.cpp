// Prints records with a layout (Print.h), each as its company wants it and in the language of whoever gets it.
#include "Strata/Sdk.h"
#include "Strata/Base.h"
#include "documents/Document.h"
#include "documents/Labels.h"
#include "documents/LayoutValues.h"
#include "documents/Paper.h"
#include "documents/Print.h"
#include "documents/StoredPictures.h"

#include "Strata/BaseModels.h"
#include "basics/WorkMeasure.h"
#include "basics/XmlMemory.h"
#include "documents/CompanyPaper.h"
#include "views/WholeXml.h"
#include <base/models/ir_wording.h>

#include <pugixml.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#define LOCTEXT_NAMESPACE "Base"

namespace Strata::Documents
{

	namespace
	{

		constexpr uint32_t MostAtOnce = 200; // records in one file

		// A name a file can have on every system.
		std::string FileNameOf(std::string Name)
		{
			for (char& One : Name)
			{
				One = static_cast<unsigned char>(One) < ' ' || Strata::HasPart(std::string_view("\\/:*?\"<>|"), One) ? '-' : One;
			}
			return Name + ".pdf";
		}

		// The language of whoever gets the document, where the layout says whose it is and that is known to whoever prints: read as
		// them, or the language of the paper would tell what a hidden field holds.
		FValue LanguageOf(const FRecordset& Record, const pugi::xml_node& Root)
		{
			const std::string Path = Root.attribute("lang").value();
			const std::string_view Said = Path.empty() ? std::string_view() : Base::Worded(Record, Path);
			return Said.empty() ? Record.Env().Context("lang") : FValue(Said);
		}

		std::string LayoutFor(const FRecordset& Records, int64_t Layout)
		{
			const FVals View = Base::GetView(Records, Layout, "document");
			if (View.Get("type").AsStr() != "document")
			{
				throw FError("view " + std::to_string(Layout) + " is a screen, not a document");
			}
			return std::string(View.Get("arch").AsStr());
		}

		constexpr uint32_t MostLabels = 5000; // in one file, over a hundred sheets

		// The records as labels, side by side on the pages.
		FPrinted PrintLabels(const FRecordset& Records, int64_t Layout, const pugi::xml_node& Root, const FLabelSheet& Sheet)
		{
			const FRecordset Company = CompanyOf(Records[0]);
			const auto [Width, Height] = Sheet.Paper ? *Sheet.Paper : PaperOf(Company);
			uint64_t Labels = 0;
			std::map<std::string, std::string, std::less<>> Layouts; // by language
			FPictureShelf Shelf;                                     // kept until the end: a picture is put in the file once
			std::vector<FDocument> Documents;
			for (const FRecordset&& Record : Records)
			{
				const FValue Language = LanguageOf(Record, Root);
				const FContextScope Scope = Record.Env().WithContext({{"lang", Language}});
				const std::string Spoken(Language.AsStr());
				if (!Layouts.contains(Spoken)) // untested (always so): the same layout read again is the same, only slower
				{
					Layouts.emplace(Spoken, LayoutFor(Records, Layout));
				}
				Documents.push_back(Fill(Record, Layouts.at(Spoken), Shelf));
				Labels += Documents.back().Copies;
			}
			if (Labels == 0 || Labels > MostLabels)
			{
				throw FError(FLocText::Format(LOCTEXT("TooManyLabels", "Between 1 and {0} labels are printed at once, and these are {1}."), std::to_string(MostLabels), std::to_string(Labels)));
			}
			const std::string Name = Root.attribute("string").value();
			FPdfPaper Paper(Width * PointsPerMillimetre, Height * PointsPerMillimetre, LookOf(Company).Letters);
			DrawLabels(Paper, Documents, Sheet);
			return {.Name = FileNameOf(Name), .Bytes = Paper.Finish(Name)};
		}

		void RequireNoMore(const FRecordset& Records, uint32_t Most)
		{
			if (Records.IsEmpty() || Records.Num() > Most)
			{
				throw FError(FLocText::Format(LOCTEXT("TooManyPrinted", "Choose between 1 and {0} records to print at once."), std::to_string(Most)));
			}
		}

	} // namespace

	std::vector<FLayout> LayoutsOf(const FRecordset& Model)
	{
		std::vector<FLayout> Out;
		const FRecordset Views = Base::Search(Model.Env().Sudo()["ir.ui.view"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Model.Model()}, {.Field = "type", .OperatorCode = ST_EQ, .Value = "document"}, {.Field = "inherit_id", .OperatorCode = ST_EQ, .Value = FValue()}, {.Field = "active", .OperatorCode = ST_EQ, .Value = true}}.OrderBy("priority, id")); // not with active_test=false either (S24)
		for (const FRecordset&& View : Views)
		{
			const std::string Layout = LayoutFor(Model, View.Id());
			Core::FWorkMeasure::FHeld Held; // until its name is read
			Held.Count(Core::BytesOfReadXml(Layout));
			pugi::xml_document Document;
			// fuzzed: Layout
			Core::ReadXml(Document, Layout);
			Out.push_back({.Id = View.Id(), .Name = Document.document_element().attribute("string").value()});
		}
		return Out;
	}

	// A document holds only what its user may see, however the layout is written
	FPrinted Print(const FRecordset& Records, int64_t Layout)
	{
		RequireNoMore(Records, Records.IsEmpty() ? MostAtOnce : MostLabels); // how many of its layout is asked below
		Records.CheckAccess(EPerm::Read);                                    // untested: the layout is read next, through GetView on these records, which asks the same and says the same
		std::map<st_id, FSender> Senders;                                    // kept until the end: a logo is put in the file once
		FPictureShelf Shelf;                                                 // and so is any other picture
		const FRecordset First = CompanyOf(Records[0]);                      // the paper the file starts with; each record sets its own below
		const auto [Width, Height] = PaperOf(First);
		FPdfPaper Paper(Width * PointsPerMillimetre, Height * PointsPerMillimetre, LookOf(First).Letters);
		const std::string Written = LayoutFor(Records, Layout);
		Core::FWorkMeasure::FHeld Held; // this layout as it is read, until all are printed
		Held.Count(Core::BytesOfReadXml(Written));
		pugi::xml_document Asked; // in the language of whoever prints: it says whose language the paper is in
		// fuzzed: Layout
		Core::ReadXml(Asked, Written);
		if (const std::optional<FLabelSheet> Sheet = LabelSheetOf(Asked.document_element()))
		{
			return PrintLabels(Records, Layout, Asked.document_element(), *Sheet);
		}
		RequireNoMore(Records, MostAtOnce);
		std::string Name(Asked.document_element().attribute("string").value());
		Name += " (" + std::to_string(Records.Num()) + ")";
		for (const FRecordset&& Record : Records)
		{
			const FRecordset Company = CompanyOf(Record);
			const FLook Look = LookOf(Company);
			Paper.SetLetters(Look.Letters);
			const FContextScope Scope = Record.Env().WithContext({{"lang", LanguageOf(Record, Asked.document_element())}});
			const FDocument Document = Fill(Record, LayoutFor(Records, Layout), Shelf);
			const auto [RecordWidth, RecordHeight] = SizeOfSheet(Document.Sheet, PaperOf(Company));
			Paper.Width = RecordWidth * PointsPerMillimetre;
			Paper.Height = RecordHeight * PointsPerMillimetre;
			if (!Senders.contains(Company.Id())) // untested (always so): the same company read again is the same, only slower
			{
				Senders.emplace(Company.Id(), SenderOf(Company));
			}
			Draw(Paper, Document, Senders.at(Company.Id()), Look, LOCTEXT("PageOf", "Page {0} / {1}").ToString());
			Name = Records.Num() == 1 ? Document.Title : Name;
		}
		return {.Name = FileNameOf(Name), .Bytes = Paper.Finish(Name)};
	}

} // namespace Strata::Documents

#undef LOCTEXT_NAMESPACE
