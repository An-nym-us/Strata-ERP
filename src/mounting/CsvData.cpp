// Data files in CSV. A file is named after its model ("data/res.partner.tag.csv"). Its first
// line names the fields; the column "id" gives each record its external id, and
// a column "field/id" (or "field:id") names other records by theirs. An empty
// cell leaves the field alone.
#include "basics/Text.h"
#include "Strata/Sdk.h"
#include "basics/KeptToTheEnd.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "mounting/DataFormats.h"
#include "mounting/DataLoad.h"
#include "mounting/GivenRecord.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		using FCells = std::vector<std::string>; // one line of the file

		// The records a cell names by their external ids, with commas between them.
		std::vector<st_id> RecordsNamed(FDataLoad& Load, const std::string& Cell)
		{
			std::vector<st_id> Ids;
			for (size_t At = 0; At <= Cell.size();)
			{
				const size_t End = std::min(Cell.find(',', At), Cell.size());
				const std::string_view One = Trimmed(std::string_view(Cell).substr(At, End - At));
				if (!One.empty())
				{
					Ids.push_back(Load.RecordOf(One).Id);
				}
				At = End + 1;
			}
			return Ids;
		}

		// What a cell gives the record, in the column of this name.
		void LoadCell(FDataLoad& Load, FGivenRecord& Record, std::string Name, const std::string& Cell)
		{
			const bool bById = Name.size() > 3 && (Name.ends_with("/id") || Name.ends_with(":id"));
			if (bById)
			{
				Name.resize(Name.size() - 3);
			}
			const FField& Field = Record.FieldOf(Name);
			if (Trimmed(Cell).empty())
			{
				return;
			}
			if (!bById)
			{
				Record.SetText(Field, Cell);
			}
			else if (IsMany(Field.Type))
			{
				Record.SetRecords(Field, RecordsNamed(Load, Cell));
			}
			else
			{
				Record.SetRecord(Field, Trimmed(Cell));
			}
		}

		void LoadLine(FDataLoad& Load, const FModelClass* Model, const FCells& Header, const FCells& Line)
		{
			FGivenRecord Record(Load, Model);
			std::string Id;
			for (size_t Column = 0; Column < Header.size() && Column < Line.size(); ++Column)
			{
				const std::string Name(Trimmed(Header.at(Column)));
				if (Name == "id")
				{
					Id = std::string(Trimmed(Line.at(Column)));
					continue;
				}
				LoadCell(Load, Record, Name, Line.at(Column));
			}
			Record.Save(Id);
		}

		class FCsvFormat final : public IDataFormat
		{
		public:
			FCsvFormat() = default;
			FCsvFormat(const FCsvFormat&) = delete;
			FCsvFormat& operator=(const FCsvFormat&) = delete;
			FCsvFormat(FCsvFormat&&) = delete;
			FCsvFormat& operator=(FCsvFormat&&) = delete;
			~FCsvFormat() override = default;
			void LoadRecords(FDataLoad& Load, const FAppDef::FFile& File) const override
			{
				std::string ModelName = File.Name.substr(File.Name.find_last_of("/\\") + 1);
				ModelName.resize(ModelName.size() - 4);
				const FModelClass* Model = Load.ModelOf(ModelName, "a CSV file is named after its model");
				const std::vector<FCells> Rows = ParseCsv(File.Bytes);
				for (size_t RowIndex = 1; RowIndex < Rows.size(); ++RowIndex)
				{
					Load.NowAt(File.Name + " line " + std::to_string(RowIndex + 1)); // good enough to find it: a cell with a line break in it counts as one
					LoadLine(Load, Model, Rows.at(0), Rows.at(RowIndex));
				}
			}

			void AddIds(const std::string& App, const FAppDef::FFile& File, const char* Attribute, std::vector<std::string>& Out) const override
			{
				const std::vector<FCells> Rows = ParseCsv(File.Bytes);
				for (size_t Column = 0; !Rows.empty() && Column < Rows.at(0).size(); ++Column)
				{
					for (size_t Row = 1; Trimmed(Rows.at(0).at(Column)) == Attribute && Row < Rows.size(); ++Row)
					{
						if (Column < Rows.at(Row).size() && !Trimmed(Rows.at(Row).at(Column)).empty())
						{
							Out.push_back(FullId(App, Trimmed(Rows.at(Row).at(Column))));
						}
					}
				}
			}
		};

	} // namespace

	const IDataFormat& CsvFormat() noexcept
	{
		static TKeptToTheEnd<FCsvFormat> const Format; // it holds nothing
		return *Format;
	}

} // namespace Strata::Core
