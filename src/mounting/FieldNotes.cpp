// The fields' places as the database noted them, and what an upgrade makes of them (FieldNotes.h).
#include "mounting/FieldNotes.h"
#include "Strata/Sdk.h"
#include "basics/Crypto.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "mounting/AppsTurn.h"
#include "mounting/PartsThatGo.h"
#include "storage/Store.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		using FPlace = std::pair<std::string, std::string>; // table and column
		using FNotesByPlace = std::map<FPlace, FFieldNote>;

		// Whether a note says that there was such a column and nothing more (NoteColumnsOfBefore).
		bool IsPlaceOnly(const FFieldNote& Note) noexcept
		{
			return Note.Model.empty();
		}

		// What is known of each place; one that is only known to be there is left out.
		FNotesByPlace ByPlace(const std::vector<FFieldNote>& Notes)
		{
			FNotesByPlace Out;
			for (const FFieldNote& Note : Notes)
			{
				if (!IsPlaceOnly(Note))
				{
					Out.emplace(FPlace{Note.Table, Note.Column}, Note);
				}
			}
			return Out;
		}

		// Visit(model, field) for each field that has a column of its own.
		template <class F>
		void ForEachColumn(const FRegistry& Registry, const F& Visit)
		{
			for (const auto& Model : Registry.AllModels())
			{
				for (const FField& Field : Model->Fields)
				{
					// untested (without "!IsMany(Field.Type)"): a list has no column, so nothing is found or noted under one
					if (!Model->bAbstract && Field.Stored() && !IsMany(Field.Type)) // one of a delegated model is never stored here
					{
						Visit(*Model, Field);
					}
				}
			}
		}

		// Worked out from other fields, and by nobody but the app: it is worked out again, and no value of it is carried over.
		bool IsWorkedOut(const FField& Field) noexcept
		{
			return Field.Computed() && !Field.bOverwritable;
		}

		// What narrows the values a field takes: a line for each choice, the table a link leads to, how long a text may be, how
		// many decimals are kept.
		std::string DetailOf(const FField& Field)
		{
			switch (Field.Type)
			{
				case ST_F_CHAR:
					return Field.Size == 0 ? "" : std::to_string(Field.Size);
				case ST_F_FLOAT:
					return Field.Digits < 0 ? "" : std::to_string(Field.Digits);
				case ST_F_MANY2ONE:
				case ST_F_MANY2MANY:
					return Field.LinkedModel->Table;
				case ST_F_SELECTION:
				case ST_F_REFERENCE:
				{
					std::string Choices;
					for (const auto& [Choice, Label] : Field.Selection)
					{
						Choices += Choice + "\n";
					}
					return Choices;
				}
				default:
					return "";
			}
		}

		// What tells the rule a declared field is worked out by from another; "" for every other field.
		std::string RuleOf(const FField& Field)
		{
			if (!Field.bFromRecords || !Field.Stored() || Field.ComputeName.empty())
			{
				return "";
			}
			std::string Rule = Field.ComputeName;
			for (const std::string& Path : Field.Depends)
			{
				Rule += "\n" + Path;
			}
			return Sha256Hex(Rule + "\n\n" + Field.RuleText);
		}

		FFieldNote NoteOf(const FModelClass& Model, const FField& Field)
		{
			const bool bList = Field.Type == ST_F_MANY2MANY;
			const std::string Name = NameToText(Field.Name);
			return {.Table = bList ? Field.RelationTableName : Model.Table, .Column = bList ? "" : Field.Column, .App = OwnerOf(Model, Field), .Model = Model.NameText, .Field = Name, .Label = Field.Label.empty() ? Name : Field.Label, .Kind = TypeName(Field.Type), .Detail = DetailOf(Field), .Rule = RuleOf(Field)};
		}

		// A note for each table, each column and each table of links these classes have.
		FNotesByPlace NotesOf(const FRegistry& Registry)
		{
			FNotesByPlace Out;
			const auto Add = [&](FFieldNote Note)
			{
				FPlace Place(Note.Table, Note.Column);
				Out.emplace(std::move(Place), std::move(Note)); // two that share a place: the first one is as good
			};
			for (const auto& Model : Registry.AllModels())
			{
				if (Model->bAbstract)
				{
					continue;
				}
				Add({.Table = Model->Table, .Column = RecordsColumn, .App = Model->OriginApp, .Model = Model->NameText, .Field = "", .Label = Model->Description.empty() ? Model->NameText : Model->Description, .Kind = "table", .Detail = ""});
				for (const FField& Field : Model->Fields)
				{
					// untested (without "!Field.bInherited"): it is the place of the delegated model's own field, which is noted once
					if (!Field.bInherited && Field.Type == ST_F_MANY2MANY && !Field.Computed())
					{
						Add(NoteOf(*Model, Field));
					}
				}
			}
			ForEachColumn(Registry, [&](const FModelClass& Model, const FField& Field)
			{ Add(NoteOf(Model, Field)); });
			return Out;
		}

		// ---- values that do not fit ----

		struct FMisfits
		{
			int64_t Count = 0;
			st_id Example = 0;
		};
		// Which values of a column do not fit: those among the ones that meet these conditions for which `Fits` says no, or all of
		// them where there is no `Fits`, so that the database counts them by itself.
		struct FFitting
		{
			std::vector<FStoreTerm> Among{};
			std::function<bool(const FVal&)> Fits{};
		};

		FStoreTerm Comparing(const std::string& Column, uint32_t OperatorCode, const FVal& Value)
		{
			FStoreTerm Term;
			Term.Column = Column;
			Term.OperatorCode = OperatorCode;
			Term.Value = Value;
			return Term;
		}
		FStoreTerm EitherOf(FStoreTerm One, FStoreTerm Other)
		{
			FStoreTerm Any;
			Any.Group = FStoreTerm::Any;
			Any.Parts.push_back(std::move(One));
			Any.Parts.push_back(std::move(Other));
			return Any;
		}

		// The records whose value in a column does not fit.
		// speed: with `Fits` every value of the column is read, some at a time; only for a field that takes fewer values than before
		FMisfits FindMisfits(IStore& Store, const FColumnChange& Place, const FFitting& Fitting)
		{
			std::vector<FStoreTerm> Terms = Fitting.Among;
			Terms.push_back(Comparing(Place.Column, ST_NE, FVal{}));
			Terms.push_back(Comparing("id", ST_GT, FVal::OfInt(0)));
			FMisfits Out;
			// access: none, an upgrade looks at every record, and tells no value of any
			for (std::vector<st_id> Ids = Store.Search(Place.Table, Terms, FStorePage{.Limit = 500}); !Ids.empty(); Ids = Store.Search(Place.Table, Terms, FStorePage{.Limit = 500}))
			{
				if (!Fitting.Fits)
				{
					Out = {.Count = Store.Count(Place.Table, Terms), .Example = Ids.front()}; // access: as above
					break;
				}
				const std::vector<std::vector<FVal>> Rows = Store.Read(Place.Table, Ids, {Place.Column}); // access: as above
				for (size_t At = 0; At < Ids.size(); ++At)
				{
					if (!Fitting.Fits(Rows.at(At).at(0)))
					{
						Out.Example = Out.Count == 0 ? Ids.at(At) : Out.Example;
						++Out.Count;
					}
				}
				Terms.back().Value = FVal::OfInt(Ids.back());
			}
			return Out;
		}

		// Whether a value reads back from the field as it is stored: the engine cuts, rounds or leaves out what a field does not take.
		bool ReadsBack(const FField& Field, const FVal& Stored)
		{
			FVal Read;
			std::string Why;
			if (!ConvertToFieldType(Field, Stored, Read, Why))
			{
				return false;
			}
			return Compare(Read, Stored) == 0;
		}

		[[noreturn]] void RefuseMisfits(const FModelClass& Model, const FField& Field, const std::string& Was, const FMisfits& Found)
		{
			const std::string Kind = TypeName(Field.Type);
			const std::string How = Was == Kind ? "takes fewer values than before (" + Kind + ")" : "is of the type " + Kind + " and was of the type " + Was;
			throw FError(std::format("app '{}': in this version the field '{}.{}' {}, and {} a value that does not fit, the one with the id {} among them. Nothing was changed. "
			                         "Give the new field another name and move the values in a step of the upgrade (Migrate), or correct them first",
			                         NoteOf(Model, Field).App, Model.NameText, NameToText(Field.Name), How, Found.Count == 1 ? "1 record holds" : std::to_string(Found.Count) + " records hold", Found.Example));
		}

		// The field type a column of this sort is kept for; a text for every other sort.
		const char* KindOfSort(EColumnSort Sort) noexcept
		{
			struct FKind
			{
				EColumnSort Sort;
				uint32_t Type;
			};
			static constexpr std::array<FKind, 7> Kinds{{{.Sort = EColumnSort::Flag, .Type = ST_F_BOOL}, {.Sort = EColumnSort::Whole, .Type = ST_F_INT}, {.Sort = EColumnSort::Decimal, .Type = ST_F_FLOAT}, {.Sort = EColumnSort::Day, .Type = ST_F_DATE}, {.Sort = EColumnSort::Moment, .Type = ST_F_DATETIME}, {.Sort = EColumnSort::Bytes, .Type = ST_F_BINARY}, {.Sort = EColumnSort::Json, .Type = ST_F_JSON}}};
			const auto Found = std::ranges::find(Kinds, Sort, &FKind::Sort);
			return TypeName(Found == Kinds.end() ? ST_F_TEXT : Found->Type);
		}

		// The change a column of this sort needs for the field to be kept in it, whatever it holds: which of its values do
		// not fit then is what FittingAfter says. A link is the number of a record, and no number to count or to show.
		// review: that nothing but a whole number is carried over, and that it is exactly what it was
		FColumnChange ChangeFor(const FModelClass& Model, const FField& Field, EColumnSort Held, const std::string& Was)
		{
			const EColumnSort Wanted = SortOfField(Field.Type);
			const bool bCarried = Held == EColumnSort::Whole && Was != TypeName(ST_F_MANY2ONE) && (Wanted == EColumnSort::Decimal || Field.Type == ST_F_CHAR || Field.Type == ST_F_TEXT) && !IsWorkedOut(Field);
			return {.Table = Model.Table, .Column = Field.Column, .Type = Field.Type, .Digits = Field.Digits, .bEmptied = !bCarried};
		}
		// Which values of the column do not fit the field once they are carried over so.
		FFitting FittingAfter(const FField& Field, const FColumnChange& Change)
		{
			if (Change.bEmptied)
			{
				return {};
			}
			if (SortOfField(Field.Type) == EColumnSort::Decimal)
			{ // a number with decimals holds every whole number up to 2 to the power of 53, and of the larger ones only some
				constexpr int64_t Most = int64_t{1024} * 1024 * 1024 * 1024 * 1024 * 8;
				return {.Among = {EitherOf(Comparing(Change.Column, ST_GT, FVal::OfInt(Most)), Comparing(Change.Column, ST_LT, FVal::OfInt(-Most)))}};
			}
			return {.Fits = [&Field](const FVal& Stored)
			{ return ReadsBack(Field, FVal::OfStr(std::to_string(Stored.IntValue))); }};
		}

		// Throws unless every value of a column that is to change fits, or is worked out again.
		void RequireChangeFits(IStore& Store, const FModelClass& Model, const FField& Field, const FColumnChange& Change, const std::string& Was)
		{
			if (IsWorkedOut(Field))
			{
				return;
			}
			if (const FMisfits Found = FindMisfits(Store, Change, FittingAfter(Field, Change)); Found.Count > 0)
			{
				RefuseMisfits(Model, Field, Was, Found);
			}
		}

		// ---- values a field of the same sort takes no more ----

		// Whether every line of `Was` is among those of `Now`.
		bool HasEveryLine(std::string_view Now, std::string_view Was)
		{
			while (!Was.empty())
			{
				const std::string_view Line = Was.substr(0, Was.find('\n') + 1); // each ends with its line break
				if (!Now.starts_with(Line) && !HasPart(Now, "\n" + std::string(Line)))
				{
					return false;
				}
				Was.remove_prefix(Line.size());
			}
			return true;
		}

		// A number that says how much a field takes at most; none: it takes any.
		bool TakesAsMuch(const FFieldNote& Was, const FFieldNote& Now) noexcept
		{
			// untested (without "Now.Detail.empty()"): the values are looked at, and every one fits
			return Now.Detail.empty() || (Was.Kind == Now.Kind && !Was.Detail.empty() && WholeNumber(Was.Detail) <= WholeNumber(Now.Detail));
		}

		// Whether the field may not take a value it took when `Was` was noted.
		bool TakesFewer(const FFieldNote& Was, const FFieldNote& Now)
		{
			if (Now.Kind == "char" || Now.Kind == "float")
			{
				return !TakesAsMuch(Was, Now);
			}
			if (Now.Kind == "selection" || Now.Kind == "reference")
			{
				return Was.Kind != Now.Kind || !HasEveryLine(Now.Detail, Was.Detail);
			}
			// untested (without "(Now.Kind == "many2one" || Now.Kind == "html")"): the values are looked at, and every one fits
			return (Now.Kind == "many2one" || Now.Kind == "html") && (Was.Kind != Now.Kind || Was.Detail != Now.Detail);
		}
		// Which values of its column a field that takes fewer now does not take.
		FFitting FittingNow(const FField& Field)
		{
			if (Field.Type == ST_F_MANY2ONE)
			{
				return {}; // the numbers of other records
			}
			if (Field.Type == ST_F_HTML)
			{ // a text shown as HTML from now on: what stands for something else there would be read as that, or run
				return {.Among = {EitherOf(Comparing(Field.Column, ST_LIKE, FVal::OfStr("<")), Comparing(Field.Column, ST_LIKE, FVal::OfStr("&")))}};
			}
			return {.Fits = [&Field](const FVal& Stored)
			{ return ReadsBack(Field, Stored); }};
		}

		// The sort of values a column has; Other when there is no such column.
		EColumnSort SortHeld(const std::map<std::string, std::map<std::string, EColumnSort>>& Sorts, const std::string& Table, const std::string& Column)
		{
			const auto Columns = Sorts.find(Table);
			if (Columns == Sorts.end())
			{
				return EColumnSort::Other;
			}
			const auto Found = Columns->second.find(Column);
			return Found == Columns->second.end() ? EColumnSort::Other : Found->second;
		}
	} // namespace

	namespace
	{
		// Whether a note is of a part that is left out: of its field, or of all it adds, on whichever model has it; and of the
		// tables a model has of its own, called after it, while the model or what brings them to it is out.
		bool IsOfPart(const FRegistry& Today, const FFieldNote& Note, const FLeftOut& Part)
		{
			if ((Part.Field.empty() || Part.Field.find('.') != std::string::npos) && Note.Model.starts_with(Part.Model + "."))
			{
				return true; // these go by the app that made the list, not by the one that declared the model
			}
			return Note.App == Part.App && (Part.Field.empty() || Note.Field == Part.Field) && HasFieldsOf(Today, Note.Model, Part.Model);
		}
	} // namespace

	FPlacesInUse::FPlacesInUse(const FRegistry& InToday, const std::vector<FFieldNote>& Notes, const std::set<std::string>& Off, const FGiven& Given)
		: Today(InToday), Unread(Given.Unread)
	{
		for (const auto& Model : InToday.AllModels())
		{
			if (Model->bAbstract)
			{
				continue;
			}
			Tables.insert(Model->Table);
			for (const FField& Field : Model->Fields)
			{
				if (!Field.RelationTableName.empty()) // untested (always so): no table is called ""
				{
					Tables.insert(Field.RelationTableName);
					Columns.emplace(Field.RelationTableName, Field.RelationColumn1);
					Columns.emplace(Field.RelationTableName, Field.RelationColumn2);
				}
			}
		}
		ForEachColumn(InToday, [&](const FModelClass& Model, const FField& Field)
		{ Columns.emplace(Model.Table, Field.Column); });
		std::ranges::copy_if(Notes, std::back_inserter(OfOff), [&](const FFieldNote& Note)
		{ return Off.contains(Note.App) || Unread.contains(Note.App); });
		std::ranges::copy_if(Notes, std::back_inserter(Waiting), [&](const FFieldNote& Note)
		{ return std::ranges::any_of(Given.LeftOut, [&](const FLeftOut& Part)
		  { return IsOfPart(InToday, Note, Part); }); });
		for (const std::string& App : Off)
		{
			if (std::ranges::find(OfOff, App, &FFieldNote::App) == OfOff.end())
			{
				Unknown = App;
			}
		}
	}

	std::string FPlacesInUse::UsedBy(const std::string& Table, const std::string& Column) const
	{
		const bool bWhole = Column.empty() || Column == RecordsColumn;
		if (bWhole ? Tables.contains(Table) : Columns.contains({Table, Column}))
		{
			return "the apps that are installed";
		}
		const auto Kept = std::ranges::find_if(OfOff, [&](const FFieldNote& Note) noexcept
		{ return Note.Table == Table && (bWhole || Note.Column.empty() || Note.Column == Column); }); // a table of links with all its columns
		if (Kept == OfOff.end())
		{
			return "";
		}
		return "the app '" + Kept->App + "', " + (Unread.contains(Kept->App) ? "whose fields made in this database could not be read when they were last looked at: the server's log says why" : "which is switched off: switch it on first");
	}

	std::string FPlacesInUse::UsedBy(const FFieldNote& Note) const
	{
		if (!Unknown.empty())
		{
			return "the app '" + Unknown + "' perhaps, of which nothing is known while it is switched off: switch it on first";
		}
		std::string Who = UsedBy(Note.Table, Note.Column);
		if (Who.empty() && std::ranges::find(Waiting, Note) != Waiting.end())
		{
			Who = "the app '" + Note.App + "', with which it was made in this database and has it again as soon as it fits: delete it there first";
		}
		return Who;
	}

	void FPlacesInUse::StopWaitingFor(const std::vector<std::string>& Going)
	{
		std::erase_if(Waiting, [&](const FFieldNote& Note)
		{ return std::ranges::find(Going, Note.Detail) != Going.end(); }); // no other kind has the name of a table there
	}

	bool FPlacesInUse::HasField(const std::string& Model, const std::string& Field) const
	{
		const FModelClass* const Now = Today.get().Get(FindPermanentName(Model));
		if (Now != nullptr && (Field.empty() || Now->FieldNamed(FindPermanentName(Field)) != nullptr))
		{
			return true;
		}
		const auto IsOfIt = [&](const FFieldNote& Note) noexcept
		{ return Note.Model == Model && Note.Field == Field; };
		return std::ranges::any_of(Waiting, IsOfIt) || std::ranges::any_of(OfOff, [&](const FFieldNote& Note) noexcept
		{ return !Note.bGone && IsOfIt(Note); });
	}

	std::vector<FColumnChange> WorkOutColumnChanges(IStore& Store, const FRegistry& Next)
	{
		const std::map<std::string, std::map<std::string, EColumnSort>> Sorts = Store.ColumnSorts();
		const FNotesByPlace Notes = ByPlace(Store.LoadFieldNotes()); // access: none, what fields the apps had; no model reaches it
		std::unique_ptr<IStore> Reader;                              // of its own: `Store` would go on expecting the values it once read
		std::vector<FColumnChange> Out;
		ForEachColumn(Next, [&](const FModelClass& Model, const FField& Field)
		{
			const EColumnSort Held = SortHeld(Sorts, Model.Table, Field.Column);
			if (Held == EColumnSort::Other || Held == SortOfField(Field.Type))
			{
				return;
			}
			const auto Noted = Notes.find({Model.Table, Field.Column});
			const std::string Was = Noted == Notes.end() ? KindOfSort(Held) : Noted->second.Kind;
			if (Was == TypeName(Field.Type))
			{
				return; // it was so when the app was set up: the column was changed by somebody else, or memory cannot tell its sort
			}
			const FColumnChange Change = ChangeFor(Model, Field, Held, Was);
			if (!Reader) // untested (always so): one for each column does as well, and takes longer
			{
				Reader = Store.Connect();
			}
			RequireChangeFits(*Reader, Model, Field, Change, Was);
			Out.push_back(Change);
		});
		return Out;
	}

	void RequirePlacesFree(IStore& Store, const FRegistry& Shipped)
	{
		const FNotesByPlace Taking = NotesOf(Shipped);
		for (const FFieldNote& Was : Store.LoadFieldNotes()) // access: none, what fields the apps had; no model reaches it
		{
			const std::string& Name = Was.Field.empty() ? Was.Model : Was.Field;
			const auto Takes = Taking.find({Was.Table, Was.Column});
			if (Name.starts_with("x_") && Takes != Taking.end() && Takes->second.App != Was.App)
			{
				const std::string Place = Was.Model + (Was.Field.empty() ? "" : "." + Was.Field);
				throw FError("app '" + Takes->second.App + "' brings '" + Place + "', and this database keeps what was made in it under that name with the app '" + Was.App + "': delete or rename that one first");
			}
		}
	}

	namespace
	{
		// Why a declared field cannot be kept in its place; "" when it can.
		std::string WhyNotKept(IStore& Store, const FModelClass& Model, const FField& Field, const FFieldNote* Was, EColumnSort Held)
		{
			if (Held != EColumnSort::Other && Held != SortOfField(Field.Type))
			{
				return "its place in the database holds values of another kind";
			}
			if (Was == nullptr || IsWorkedOut(Field) || !TakesFewer(*Was, NoteOf(Model, Field)))
			{
				return "";
			}
			const FMisfits Found = FindMisfits(Store, {.Table = Model.Table, .Column = Field.Column}, FittingNow(Field));
			return Found.Count == 0 ? "" : std::to_string(Found.Count) + " records hold a value that it does not take, the one with the id " + std::to_string(Found.Example) + " among them";
		}
	} // namespace

	bool IsWorkedOutBy(const FFieldNote& Note, const FField& Field)
	{
		return Note.Rule == RuleOf(Field);
	}

	std::vector<FLeftOut> DeclaredThatDoNotFit(IStore& Store, const FRegistry& Registry)
	{
		std::vector<FLeftOut> Out;
		const FNotesByPlace Notes = ByPlace(Store.LoadFieldNotes()); // access: as above
		const auto Sorts = Store.ColumnSorts();
		const auto Leave = [&Out](const FModelClass& Model, const FField& Field, const std::string& Why)
		{
			if (!Why.empty())
			{
				Out.push_back({.App = OwnerOf(Model, Field), .Model = Model.NameText, .Field = NameToText(Field.Name), .Why = Why});
			}
		};
		ForEachColumn(Registry, [&](const FModelClass& Model, const FField& Field)
		{
			if (Field.bFromRecords)
			{
				const auto Was = Notes.find({Model.Table, Field.Column});
				Leave(Model, Field, WhyNotKept(Store, Model, Field, Was == Notes.end() ? nullptr : &Was->second, SortHeld(Sorts, Model.Table, Field.Column)));
			}
		});
		for (const auto& Model : Registry.AllModels())
		{
			for (const FField& Field : Model->Fields)
			{
				if (Field.bFromRecords && !Field.bInherited && !Model->bAbstract && Field.Type == ST_F_MANY2MANY && !Field.Computed())
				{
					const auto Was = Notes.find({Field.RelationTableName, ""});
					const bool bOthers = Was != Notes.end() && Was->second.Detail != DetailOf(Field) && Store.CountLinks(Field.RelationTableName) > 0; // access: as above
					Leave(*Model, Field, bOthers ? "its table holds links to records of another model" : "");
				}
			}
		}
		return Out;
	}

	void MakeColumnChanges(IStore& Store, const FRegistry& Next, const std::vector<FColumnChange>& Changes)
	{
		const FNotesByPlace Notes = ByPlace(Store.LoadFieldNotes()); // access: as above
		ForEachColumn(Next, [&](const FModelClass& Model, const FField& Field)
		{
			const auto Change = std::ranges::find_if(Changes, [&](const FColumnChange& One) noexcept
			{ return One.Table == Model.Table && One.Column == Field.Column; });
			if (Change == Changes.end())
			{
				return;
			}
			const auto Noted = Notes.find({Model.Table, Field.Column});
			const std::string Was = Noted == Notes.end() ? "another type" : Noted->second.Kind;
			// access: none, how many records an upgrade writes anew is said in the server's log
			WriteToServerLog(std::format("app '{}': the values of '{}.{}' are stored as {} from now on; the whole table is written anew ({} in all), and nobody else reads or writes it until the upgrade is done",
			                             NoteOf(Model, Field).App, Model.NameText, NameToText(Field.Name), TypeName(Field.Type), Store.Count(Model.Table, {})));
			Store.ChangeColumn(*Change, [&]
			{ RequireChangeFits(Store, Model, Field, *Change, Was); });
		});
	}

	void RequireValuesFit(IStore& Store, const FRegistry& Registry, const std::vector<FMovedColumn>& Moved, const std::set<std::string>& Off)
	{
		if (!Off.empty())
		{
			return;
		}
		FNotesByPlace Notes = ByPlace(Store.LoadFieldNotes()); // access: as above
		for (const FMovedColumn& One : Moved)
		{
			if (const auto Was = Notes.find({One.Table, One.From}); Was != Notes.end())
			{
				Notes.insert_or_assign({One.Table, One.To}, Was->second);
			}
		}
		ForEachColumn(Registry, [&](const FModelClass& Model, const FField& Field)
		{
			const auto Was = Notes.find({Model.Table, Field.Column});
			if (Was == Notes.end() || IsWorkedOut(Field) || !TakesFewer(Was->second, NoteOf(Model, Field)))
			{
				return;
			}
			if (const FMisfits Found = FindMisfits(Store, {.Table = Model.Table, .Column = Field.Column}, FittingNow(Field)); Found.Count > 0)
			{
				RefuseMisfits(Model, Field, Was->second.Kind, Found);
			}
		});
	}

	namespace
	{
		// The links in a column that no class knows any more stop nobody from deleting the record they lead to, and take no
		// record with them: they are emptied with it.
		void LoosenLink(IStore& Store, const FRegistry& Registry, const FFieldNote& Note)
		{
			const bool bTargetStays = std::ranges::any_of(Registry.AllModels(), [&](const auto& Model)
			{ return Model->Table == Note.Detail; });
			if (Note.Kind == "many2one" && bTargetStays)
			{
				Store.EnsureReference(Note.Table, Note.Column, Note.Detail, ST_OD_SET_NULL);
			}
		}

		// Whether a column's values are under another name now, and it goes, or went back under this one.
		bool IsMoved(const std::vector<FMovedColumn>& Moved, const std::string& Table, const std::string& Column)
		{
			return std::ranges::any_of(Moved, [&](const FMovedColumn& One) noexcept
			{ return One.Table == Table && One.From == Column; });
		}

		// Whether any record has a value in a column.
		bool HoldsValue(IStore& Store, const std::string& Table, const std::string& Column)
		{
			return Store.Count(Table, {Comparing(Column, ST_NE, FVal{})}, 1) > 0; // access: none, an upgrade asks whether a column was ever used
		}

		// The columns of the models' tables that no field has and nothing is noted of, as fields that are gone: those with a value,
		// and those a database without notes had (`Bare`). An empty one an upgrade that failed has left behind: its field is new.
		void AddUnknown(IStore& Store, const std::vector<FMovedColumn>& Moved, const std::set<FPlace>& Bare, FNotesByPlace& Now)
		{
			for (const auto& [Table, Columns] : Store.ColumnSorts())
			{
				const auto Records = Now.find({Table, RecordsColumn});
				if (Records == Now.end())
				{
					continue;
				}
				for (const auto& [Column, Sort] : Columns)
				{
					if (!IsMoved(Moved, Table, Column) && Column != RowStampColumn && !Now.contains({Table, Column}) && (Bare.contains({Table, Column}) || HoldsValue(Store, Table, Column)))
					{
						Now.emplace(FPlace{Table, Column}, FFieldNote{.Table = Table, .Column = Column, .App = Records->second.App, .Model = Records->second.Model, .Field = Column, .Label = Column, .Kind = KindOfSort(Sort), .Detail = "", .bGone = true});
					}
				}
			}
		}
	} // namespace

	std::set<std::pair<std::string, std::string>> PlacesKept(IStore& Store)
	{
		std::set<std::pair<std::string, std::string>> Out;
		for (const FFieldNote& Note : Store.LoadFieldNotes()) // access: as above
		{
			if (Note.bGone)
			{
				Out.emplace(Note.Table, Note.Column);
			}
		}
		return Out;
	}

	std::set<std::pair<std::string, std::string>> PlacesKnown(IStore& Store, const std::vector<FMovedColumn>& Moved)
	{
		std::set<std::pair<std::string, std::string>> Out;
		for (const FFieldNote& Note : Store.LoadFieldNotes()) // access: as above
		{
			Out.emplace(Note.Table, Note.Column);
		}
		for (const FMovedColumn& One : Moved)
		{
			Out.emplace(One.Table, One.To);
		}
		return Out;
	}

	void NoteColumnsOfBefore(IStore& Store)
	{
		std::vector<FFieldNote> Notes = Store.LoadFieldNotes(); // access: as above
		if (!std::ranges::all_of(Notes, IsPlaceOnly))
		{
			return;
		}
		// An upgrade may have failed since they were written, and the version before gone on: what it has added is known as well. A
		// new column in a table that was there is the failed upgrade's own, unless a record has a value in it.
		const size_t Had = Notes.size();
		std::set<FPlace> Places;
		std::set<std::string> Tables;
		for (const FFieldNote& Note : Notes)
		{
			Places.emplace(Note.Table, Note.Column);
			Tables.insert(Note.Table);
		}
		const auto IsKnownNow = [&](const std::string& Table, const std::string& Column)
		{
			if (Had == 0)
			{
				return true;
			}
			return Tables.contains(Table) ? HoldsValue(Store, Table, Column) : Store.Count(Table, {}, 1) > 0; // access: none, whether a table has records
		};
		for (const auto& [Table, Columns] : Store.ColumnSorts())
		{
			for (const auto& [Column, Sort] : Columns)
			{
				if (Column != RowStampColumn && !Places.contains({Table, Column}) && IsKnownNow(Table, Column))
				{
					Notes.push_back({.Table = Table, .Column = Column, .App = "", .Model = "", .Field = Column, .Label = Column, .Kind = KindOfSort(Sort), .Detail = ""});
				}
			}
		}
		if (Notes.size() == Had)
		{
			return; // nothing to add, or a new database
		}
		Store.Begin();
		try
		{
			Store.KeepFieldNotes(Notes); // access: as above
			Store.Commit();
		}
		catch (...)
		{
			Store.Rollback(); // untested: only a database that fails halfway comes here
			throw;
		}
	}

	void RenewFieldNotes(IStore& Store, const FRegistry& Registry, const std::vector<FMovedColumn>& Moved, const std::set<std::string>& Off)
	{
		const std::vector<FFieldNote> Before = Store.LoadFieldNotes(); // access: as above
		FNotesByPlace Now = NotesOf(Registry);
		std::set<FPlace> Bare;
		for (const FFieldNote& Was : Before)
		{
			if (IsPlaceOnly(Was))
			{
				Bare.emplace(Was.Table, Was.Column);
			}
			if (const auto Stays = Now.find({Was.Table, Was.Column}); Stays != Now.end())
			{
				if (!Off.empty() && !IsPlaceOnly(Was) && TakesFewer(Was, Stays->second))
				{ // looked at once every app is back
					Stays->second.Kind = Was.Kind;
					Stays->second.Detail = Was.Detail;
				}
				continue;
			}
			if (IsMoved(Moved, Was.Table, Was.Column) || (IsPlaceOnly(Was) && Off.empty()))
			{
				continue; // AddUnknown names the latter, if it is of a model's table
			}
			FFieldNote Kept = Was;
			Kept.Rule.clear();                                             // no value is worked out meanwhile
			if (!Was.bGone && !IsPlaceOnly(Was) && !Off.contains(Was.App)) // untested (without "!Was.bGone"): a link let go of twice is no different
			{
				Kept.bGone = true;
				LoosenLink(Store, Registry, Kept);
			}
			Now.emplace(FPlace{Was.Table, Was.Column}, std::move(Kept));
		}
		if (Off.empty())
		{
			AddUnknown(Store, Moved, Bare, Now);
		}
		std::vector<FFieldNote> Notes;
		Notes.reserve(Now.size());
		for (auto& [Place, Note] : Now)
		{
			Notes.push_back(std::move(Note));
		}
		if (Notes != Before) // untested (always so): the same notes are written once more
		{
			Store.KeepFieldNotes(Notes); // access: as above
		}
	}

} // namespace Strata::Core
