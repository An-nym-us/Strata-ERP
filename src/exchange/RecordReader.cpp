// Reading the rows of an import as records (RecordReader.h): a record's own cells first, then the lines of each of its lists.
#include "exchange/RecordReader.h"
#include "basics/Values.h"
#include "exchange/Columns.h"
#include "exchange/Exchange.h"
#include "exchange/ImportParts.h"
#include "models/Field.h"
#include "models/ModelClass.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <Strata/BaseModels.h>

#define LOCTEXT_NAMESPACE "Exchange"

namespace Strata::Server::Exchange
{
	using namespace Strata::Core;

	namespace
	{
		// What a record read from the rows takes, never less: itself in its list and among those that failed, a value under its
		// field's name, a text beside its letters, one of many links, and one line of a list as it is sent.
		constexpr size_t BytesOfRecord = 288, BytesOfValue = 112, BytesOfText = 48, BytesOfLink = 40, BytesOfLine = 160;

		// What a cell that says nothing makes of a field.
		FJson EmptyValue(uint32_t Type)
		{
			if (IsMany(Type))
			{
				return FJson::array();
			}
			return Type == ST_F_BOOL ? FJson(false) : FJson(nullptr);
		}
	} // namespace

	// A cell as the value of a field, the way a client would send it.
	FJson FRecordReader::Value(const FModelClass* Model, const FField& Field, const std::string& By, const std::string& Said, FPlace Place)
	{
		FJson Out = FJson::array();
		if (Field.Type == ST_F_MANY2ONE)
		{
			Out = Finder.Linked(Field.LinkedModel, By, Said, Place);
			return Out;
		}
		if (Field.Type != ST_F_MANY2MANY)
		{
			Out = Values.ValueOf(Model, Field, Said, Rows.IsNumber(Place));
			return Out;
		}
		for (size_t At = 0; At <= Said.size();)
		{
			const size_t Next = std::min(Said.find(',', At), Said.size());
			const std::string One = TrimmedCell(std::string_view(Said).substr(At, Next - At));
			if (!One.empty())
			{
				Held.Count(BytesOfLink);
				Out.push_back(Finder.Linked(Field.LinkedModel, By, One, Place));
			}
			At = Next + 1;
		}
		return Out;
	}

	// Whether a line of a list is one of the record it stands under. A new record has none yet.
	bool FRecordReader::IsLineOf(const FField& List, st_id Line, st_id Owner) const
	{
		const Strata::FEnv Work(Env->Raw());
		const FRecordset There = Work[std::string_view(List.LinkedModel->NameText)].Browse({Line});
		return (Owner != 0) && There.Sudo().Related(NameToText(List.Inverse)).Id() == Owner;
	}

	FRecordReader::FParted::FParted(Core::FEnv* InEnv, const FModelClass* Model, const std::vector<FColumn>& Columns)
	{
		for (const FColumn& Column : Columns)
		{
			const std::string& First = Column.Path.at(0);
			const bool bList = Column.Path.size() > 1 && FieldOf(InEnv, Model, First).Type == ST_F_ONE2MANY;
			(bList ? Lists[First] : Own).push_back(bList ? Column.Rest() : Column);
		}
	}

	// The line after those of the record that begins at `Row`: a line that fills none of the model's own columns goes on
	// with the lists of the record above it.
	size_t FRecordReader::EndOfRecord(const FParted& Columns, size_t Row, size_t To) const
	{
		size_t Next = Row + 1;
		while (!Columns.Own.empty() && !Columns.Lists.empty() && Next < To && !Rows.Fills(Next, Columns.Own))
		{
			++Next;
		}
		return Next;
	}

	// Gives `Body` the cells of a record's own fields (`bIds`: those that say which record it is), and notes what it throws, unless
	// that ends the import.
	template <typename BodyType>
	void FRecordReader::ReadCells(const std::vector<FColumn>& Own, bool bIds, FParsed& One, size_t Owner, const BodyType& Body)
	{
		for (const FColumn& Column : Own)
		{
			if (IsId(Column.Path.at(0)) != bIds)
			{
				continue;
			}
			try
			{
				Body(Column, Rows.Text({.Row = One.Row, .Column = Column.At}));
			}
			catch (const FError& Exception)
			{
				if (EndsImport(Exception))
				{
					throw;
				}
				Problems.AddRemark(One.Row, NumberAs<int64_t>(Column.At), Exception.what());
				One.bGood = false;
				Problems.MarkFailed(Owner);
			}
		}
	}

	void FRecordReader::ReadOwnFields(FModelClass* Model, const std::vector<FColumn>& Own, FParsed& One, size_t Owner)
	{
		ReadCells(Own, true, One, Owner, [&](const FColumn& Column, const std::string& Said)
		{
			if (!Said.empty())
			{
				Finder.RecordOfIdCell(Model, Column.Path.at(0), Said, One, Column.At);
				Held.Count(One.NewExternalId.size()); // the record's own copy, which outlives what the finder keeps
			}
		});
		ReadCells(Own, false, One, Owner, [&](const FColumn& Column, const std::string& Said)
		{
			const std::string& First = Column.Path.at(0);
			const FField& Field = FieldOf(Env, Model, First);
			if (!Said.empty() || One.Update) // untested: only spares counting what is not kept
			{
				Held.Count(BytesOfValue + First.size() + (Rows.IsNumber({.Row = One.Row, .Column = Column.At}) ? 0 : BytesOfText + Said.size()));
			}
			if (!Said.empty())
			{
				One.Values[std::string_view(First)] = Value(Model, Field, Column.Path.size() > 1 ? Column.Path.at(1) : std::string(), Said, {.Row = One.Row, .Column = Column.At});
			}
			else if (One.Update)
			{ // nothing said empties a field of a record there is; a new one gets its default
				One.Values[std::string_view(First)] = EmptyValue(Field.Type);
			}
		});
	}

	// The lines of one list of a record, which stand from its first line to before `To`. `Name`: the list's field as the
	// columns name it.
	void FRecordReader::ReadList(const std::string& Name, const FField& List, const std::vector<FColumn>& Columns, size_t To, FParsed& One, size_t Owner)
	{
		FJson Commands = FJson::array();
		for (FParsed& Line : Records(List.LinkedModel, Columns, One.Row, To, &Owner))
		{
			// speed: one line at a time; a file that changes very many of them by their ids would gain from reading them together.
			const bool bOther = (Line.Update != 0) && !IsLineOf(List, Line.Update, One.Update);
			if (bOther || !Line.NewExternalId.empty())
			{
				Problems.AddRemark(Line.Row, -1, bOther ? LOCTEXT("NotItsLine", "This line belongs to another record").ToString() : FLocText::Format(LOCTEXT("NewLineId", "There is no line '{0}'; a new line cannot be given an external id"), Line.NewExternalId));
				Line.bGood = false;
				Problems.MarkFailed(Owner);
			}
			One.bGood = One.bGood && Line.bGood;
			Held.Count(BytesOfLine);
			Commands.push_back((Line.Update != 0) ? FJson::array({1, Line.Update, std::move(Line.Values)}) : FJson::array({0, 0, std::move(Line.Values)}));
		}
		if (!Commands.empty())
		{
			One.Values[std::string_view(Name)] = std::move(Commands);
		}
	}

	// The records in the lines From..To. `Owner`: the first line of the record whose list this is, or null.
	std::vector<FParsed> FRecordReader::Records(FModelClass* Model, const std::vector<FColumn>& Columns, size_t From, size_t To, const size_t* Owner)
	{
		const FParted Parted(Env, Model, Columns);
		std::vector<FParsed> Out;
		for (size_t Row = From; Row < To;)
		{
			if (!Rows.Fills(Row, Columns))
			{
				++Row; // an empty line
				continue;
			}
			const size_t Next = EndOfRecord(Parted, Row, To);
			Held.Count(BytesOfRecord);
			FParsed One;
			One.Row = Row;
			One.Values = FJson::object();
			ReadOwnFields(Model, Parted.Own, One, (Owner != nullptr) ? *Owner : Row);
			for (const auto& [Name, Theirs] : Parted.Lists)
			{
				ReadList(Name, FieldOf(Env, Model, Name), Theirs, Next, One, (Owner != nullptr) ? *Owner : Row);
			}
			Out.push_back(std::move(One));
			Row = Next;
		}
		return Out;
	}

} // namespace Strata::Server::Exchange

#undef LOCTEXT_NAMESPACE
