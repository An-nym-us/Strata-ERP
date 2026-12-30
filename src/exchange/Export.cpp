// Records as a file (Exchange.h): the fields that were asked for, also through links, a line for each record of a list.
#include "access/Access.h"
#include "Strata/Base.h"
#include "basics/Values.h"
#include "basics/WorkMeasure.h"
#include "exchange/Columns.h"
#include "exchange/Exchange.h"
#include "exchange/RequestParts.h"
#include "exchange/Sheets.h"
#include "models/ModelClass.h"
#include "records/Environment.h"

#include <Strata/BaseModels.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#define LOCTEXT_NAMESPACE "Exchange"

namespace Strata::Server::Exchange
{
	using namespace Strata::Core;

	namespace
	{
		using EKind = Sheets::FCell::EKind;

		// The external id of a record ("base.main_partner"); empty when it has none.
		std::string ExternalId(const FRecordset& Record)
		{
			const FRecordset Rows = Base::Search(Record.Env().Sudo()["ir.model.data"], FDomain{{.Field = "model", .OperatorCode = ST_EQ, .Value = Record.Model()}, {.Field = "res_id", .OperatorCode = ST_EQ, .Value = Record.Id()}}.OrderBy("id").Limit(1));
			return Rows.IsEmpty() ? std::string() : std::string(Rows.Get("module").AsStr()) + "." + std::string(Rows.Get("name").AsStr());
		}

		// Makes the lines of records for the columns that were asked for.
		class FExport
		{
		public:
			explicit FExport(Core::FEnv* InEnv)
				: Env(InEnv), Clock(ClockOf(InEnv))
			{
			}

			// How many lines these records make, refused when that is more than a file may have. Counted before anything is made:
			// lists in lists can make millions of lines, and a refusal is to cost no more than the records it reads.
			size_t CountAllLines(const FRecordset& Records, const FModelClass* Model, const std::vector<FColumn>& Columns) const
			{
				if (!Records.IsEmpty()) // untested: only faster
				{
					LoadTogether(Records, Model, Columns); // untested: only faster
				}
				FCounted Counted;
				const size_t Most = (Sheets::MostWritten / std::max<size_t>(1, Columns.size())) + 1;
				size_t Total = 0;
				for (uint32_t Index = 0; Index < Records.Num(); ++Index)
				{
					Total += CountLines(Records[Index], Model, Columns, std::string(), Most, Counted);
					RequireFewLines(1 + Total, Columns.size()); // the headings are one more
				}
				return Total;
			}

			// Writes the lines of these records, telling `Progress` (when there is one) how many records are behind. A record's
			// lines are held until they are written. Answers how many there were.
			int64_t WriteLines(const FRecordset& Records, const FModelClass* Model, const std::vector<FColumn>& Columns, Sheets::ISheetWriter& Writer, const FProgress& Progress) const
			{
				int64_t Written = 0;
				int64_t Done = 0;
				for (const FRecordset&& Record : Records)
				{
					FWorkMeasure::FHeld Held;
					for (Sheets::FRow& Line : Lines(Record, Model, Columns, Columns.size(), Held))
					{
						Writer.Add(std::move(Line));
						++Written;
					}
					if (Progress)
					{
						Progress(++Done, Records.Num());
					}
				}
				return Written;
			}

		private:
			Core::FEnv* Env;
			const std::chrono::time_zone* Clock;
			// What the work gives; nothing when the person may not read what it needs.
			template <typename WorkType>
			static auto UnlessRefused(const WorkType& Work) -> decltype(Work())
			{
				try
				{
					return Work();
				}
				catch (const FAccessError&)
				{
					return {};
				}
			}
			// Lines already counted, by the way to a record and its id ("stop_ids/trip_id/7"): the same records come back in lists in lists.
			struct FCounted
			{
				FCounted() = default;
				FCounted(const FCounted&) = delete;
				FCounted& operator=(const FCounted&) = delete;
				FCounted(FCounted&&) = delete;
				FCounted& operator=(FCounted&&) = delete;
				~FCounted() = default;

				std::unordered_map<std::string, size_t> Lines{};
				FWorkMeasure::FHeld Held{};
			};

			// How many lines Lines() makes of a record, the same way, without making them; counting stops past `Most`.
			size_t CountLines(const FRecordset& Record, const FModelClass* Model, const std::vector<FColumn>& Columns, const std::string& Way, size_t Most, FCounted& Counted) const
			{
				const std::string Key = Way + std::to_string(Record.Id());
				if (const auto Found = Counted.Lines.find(Key); Found != Counted.Lines.end())
				{
					return Found->second;
				}
				size_t Count = 1;
				for (const auto& [Name, Rest] : ColumnsThroughLinks(Columns))
				{
					const FRecordset Linked = Record.Related(Name);
					size_t Theirs = 0;
					for (uint32_t Index = 0; Index < Linked.Num() && Theirs <= Most; ++Index)
					{
						Theirs += UnlessRefused([&] { // a record the person may not open makes no line, as in Lines()
							RequireReadable(Env, CacheOf(Linked[Index].Raw().cache), Linked[Index].Raw());
							return CountLines(Linked[Index], FieldOf(Env, Model, Name).LinkedModel, Rest, Way + Name + "/", Most, Counted);
						});
					}
					Count = std::max(Count, Theirs);
				}
				Counted.Held.Count(128 + Key.size()); // untested: a place in the list, beside the record itself
				Counted.Lines.emplace(Key, Count);
				return Count;
			}

			// A text as a cell has it, counted before it is made: the same long one may be asked for in very many columns.
			static Sheets::FCell TextCell(std::string_view Text, FWorkMeasure::FHeld& Held)
			{
				Held.Count(Text.size());
				return {.Text = std::string(Text), .Kind = EKind::Text};
			}

			// One value of a record as a cell.
			Sheets::FCell Cell(const FRecordset& Record, const FModelClass* Model, const FField& Field, FWorkMeasure::FHeld& Held) const
			{
				const std::string Name = NameToText(Field.Name);
				const FValue Value = Record.Get(Name);
				if (Value.IsNull())
				{
					return {};
				}
				switch (Field.Type)
				{
					case ST_F_BOOL:
						return {.Text = Value.AsBool() ? "1" : "0", .Kind = EKind::Logical};
					case ST_F_INT:
						return {.Text = std::to_string(Value.AsInt()), .Kind = EKind::Number};
					case ST_F_FLOAT:
					case ST_F_MONETARY:
						return {.Text = Sheets::NumberText(Value.AsFloat()), .Kind = EKind::Number};
					case ST_F_DATE:
						return {.Text = Value.AsDate().ToString(), .Kind = EKind::Date};
					case ST_F_DATETIME:
					{
						FDatetimeValue At = Value.AsDatetime();
						if (Clock != nullptr)
						{
							At.Micros = Clock->to_local(std::chrono::sys_time<std::chrono::microseconds>(std::chrono::microseconds(At.Micros))).time_since_epoch().count();
						}
						return {.Text = At.ToString(), .Kind = EKind::Moment};
					}
					case ST_F_SELECTION:
						for (const auto& [Choice, Shown] : Field.Selection)
						{
							if (Value.AsStr() == Choice)
							{
								return TextCell(DeclaredText(Model, std::string("selection.").append(Name).append(".").append(Choice), Shown), Held);
							}
						}
						return TextCell(Value.AsStr(), Held);
					case ST_F_REFERENCE:
					case ST_F_MANY2ONE: // the name of a linked record is shown whoever may open it, as on the screens
						return TextCell(Base::DisplayName(Record.Sudo().Related(Name)), Held);
					case ST_F_ONE2MANY:
					case ST_F_MANY2MANY:
					{
						std::string Out;
						const FRecordset Linked = Record.Related(Name);
						for (uint32_t Index = 0; Index < Linked.Num(); ++Index)
						{
							const std::string_view One = Base::DisplayName(Linked[Index]);
							Held.Count(3 * (One.size() + 1)); // it grows, and is moved then
							Out += Out.empty() ? "" : ",";
							Out += One;
						}
						return {.Text = std::move(Out), .Kind = EKind::Text};
					}
					default:
						return TextCell(Value.AsStr(), Held);
				}
			}

			// The columns that go on through a link, by the link, in the order they come.
			static std::vector<std::pair<std::string, std::vector<FColumn>>> ColumnsThroughLinks(const std::vector<FColumn>& Columns)
			{
				std::vector<std::pair<std::string, std::vector<FColumn>>> Out;
				for (const FColumn& Column : Columns)
				{
					if (Column.Path.size() > 1)
					{
						const auto Found = std::ranges::find_if(Out, [&](const auto& One)
						{ return One.first == Column.Path.at(0); }); // untested: a link walked twice gives the same cells
						(Found == Out.end() ? Out.emplace_back(Column.Path.at(0), std::vector<FColumn>()) : *Found).second.push_back(Column.Rest());
					}
				}
				return Out;
			}

			// Notes the records at the end of every path at once, so that they are loaded together and
			// not one by one as the lines are made. Without it a file is the same and takes longer.
			void LoadTogether(const FRecordset& Records, const FModelClass* Model, const std::vector<FColumn>& Columns) const
			{
				for (const FColumn& Column : Columns)
				{
					// untested: only faster
					if (Column.Path.size() == 1 && !IsId(Column.Path.at(0)) && FieldOf(Env, Model, Column.Path.at(0)).Type == ST_F_MANY2ONE)
					{
						std::ignore = Records.Sudo().Related(Column.Path.at(0)); // untested: only faster
					}
				}
				for (const auto& [Name, Rest] : ColumnsThroughLinks(Columns))
				{
					const FRecordset Linked = Records.Related(Name);
					if (!Linked.IsEmpty()) // untested: only faster
					{
						UnlessRefused([&] {                                                    // refused: some of them are out of reach, and Lines finds out which
							LoadTogether(Linked, FieldOf(Env, Model, Name).LinkedModel, Rest); // untested: only faster
							return true;
						});
					}
				}
			}

			// The lines of one record: the first holds its own values, and every list gives a line for each
			// record in it, beside the others' (as Odoo lays them out). What they take is counted in `Held`.
			std::vector<Sheets::FRow> Lines(const FRecordset& Record, const FModelClass* Model, const std::vector<FColumn>& Columns, size_t Width, FWorkMeasure::FHeld& Held) const
			{
				const size_t OneRow = Sheets::BytesOfRow(Sheets::FRow()) + (Width * sizeof(Sheets::FCell));
				RequireReadable(Env, CacheOf(Record.Raw().cache), Record.Raw()); // whatever loaded it: a name shown under sudo may have
				Held.Count(OneRow);
				Sheets::FRow Own(Width);
				for (const FColumn& Column : Columns)
				{
					const std::string& First = Column.Path.at(0);
					if (First == ".id")
					{
						Own.at(Column.At) = {.Text = std::to_string(Record.Id()), .Kind = EKind::Number};
					}
					else if (First == "id")
					{
						Own.at(Column.At) = TextCell(ExternalId(Record), Held);
					}
					else if (Column.Path.size() == 1)
					{
						Own.at(Column.At) = Cell(Record, Model, FieldOf(Env, Model, First), Held);
					}
				}
				std::vector<Sheets::FRow> Out;
				Out.push_back(std::move(Own));
				for (const auto& [Name, Rest] : ColumnsThroughLinks(Columns))
				{
					const FRecordset Linked = Record.Related(Name);
					size_t Row = 0;
					for (uint32_t Index = 0; Index < Linked.Num(); ++Index)
					{
						// a record the person may not open: its cells stay empty
						std::vector<Sheets::FRow> Theirs = UnlessRefused([&]
						{ return Lines(Linked[Index], FieldOf(Env, Model, Name).LinkedModel, Rest, Width, Held); });
						const size_t Wanted = std::max(Out.size(), Row + Theirs.size());
						Held.Count((Wanted - Out.size()) * OneRow);
						Out.resize(Wanted, Sheets::FRow(Width));
						for (Sheets::FRow& Line : Theirs)
						{
							Sheets::FRow& Beside = Out.at(Row);
							for (const FColumn& Column : Rest)
							{
								Beside.at(Column.At) = std::move(Line.at(Column.At));
							}
							++Row;
						}
					}
				}
				return Out;
			}
		};

		// Walks a path before anything is read: every field on it is there for the person and leads on.
		// Gives what heads its column: the fields' labels.
		std::string HeadOf(Core::FEnv* Env, const FModelClass* Model, const std::vector<std::string>& Path)
		{
			std::string Out;
			for (size_t At = 0; At < Path.size(); ++At)
			{
				Out += Out.empty() ? "" : "/";
				const std::string& Step = Path.at(At);
				if (IsId(Step))
				{
					Out += (Step == "id" ? LOCTEXT("ExternalId", "External ID") : LOCTEXT("RecordId", "ID")).ToString();
					return Out;
				}
				const FField& Field = FieldOf(Env, Model, Step);
				Out += DeclaredText(Model, "field." + Step, Field.Label);
				if (At + 1 == Path.size() && Field.Type == ST_F_BINARY)
				{
					throw NoFiles(Field);
				}
				if (At + 1 < Path.size())
				{
					if (Field.LinkedModel == nullptr)
					{
						RefuseImport("'" + Step + "' does not lead to other records, so nothing can follow it in a path");
					}
					RequireRight(Env, Field.LinkedModel, ST_PERM_READ);
					Model = Field.LinkedModel;
				}
			}
			return Out;
		}
	} // namespace

	FExportedFile ExportFile(Core::FEnv* Env, const FModelClass* Model, const FRecordset& Records, const FJson& In, const FProgress& Progress)
	{
		if (!HasGroup(Env, "base.group_allow_export"))
		{
			throw FAccessError(LOCTEXT("MayNotExport", "You may not export records. Ask your administrator for the role 'Access to export feature'."));
		}
		const FJson& Fields = ListOf(In, "fields", R"(a list of fields, like ["name", "partner_id/city"])");
		const std::string Format = OneOf(In, "format", {"xlsx", "csv"});
		const bool bCompatible = FlagOf(In, "compatible");
		if (Fields.size() > Sheets::MostColumns)
		{ // each is a column, and its path is walked before anything is read (745)
			RefuseImport("\"fields\" is a list of " + std::to_string(Sheets::MostColumns) + " fields at the most");
		}
		std::vector<FColumn> Columns;
		Sheets::FRow Heads;
		FWorkMeasure::FHeld Held;
		for (const FJson& Field : Fields)
		{
			if (!Field.is_string())
			{
				RefuseImport(R"("fields" is a list of fields, like ["name", "partner_id/city"])");
			}
			const std::string Path = Field.get<std::string>();
			Columns.push_back(FColumn{.Path = StepsOfPath(Path), .At = Columns.size()});
			const std::string Head = HeadOf(Env, Model, Columns.back().Path);
			Heads.push_back({.Text = bCompatible ? Path : Head, .Kind = EKind::Text});
			Held.Count(sizeof(Sheets::FCell) + Heads.back().Text.size());
		}
		if (Columns.empty())
		{
			throw FError(LOCTEXT("ChooseFields", "Choose at least one field to export"));
		}
		const FExport Exporting(Env);
		const std::string Name = DeclaredText(Model, "model", Model->Description);
		const std::unique_ptr<Sheets::ISheetWriter> Writer = WriterOf(Name, 1 + Exporting.CountAllLines(Records, Model, Columns), Format);
		Writer->Add(std::move(Heads));
		Held.LetGo();
		const int64_t Written = Exporting.WriteLines(Records, Model, Columns, *Writer, Progress);
		return FExportedFile{.Name = Name + "." + Format, .Bytes = Writer->Finish(), .Rows = Written};
	}

	FJson Export(Core::FEnv* Env, const FModelClass* Model, const FRecordset& Records, const FJson& In)
	{
		const FExportedFile Made = ExportFile(Env, Model, Records, In);
		FJson Out = FileJson(Made.Name, Made.Bytes);
		Out["rows"] = Made.Rows;
		return Out;
	}

} // namespace Strata::Server::Exchange

#undef LOCTEXT_NAMESPACE
