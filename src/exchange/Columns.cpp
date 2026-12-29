// Reading the paths of columns and the fields they go through (Columns.h).
#include "exchange/Columns.h"
#include "Strata/Sdk.h"
#include "access/Access.h"
#include "basics/Values.h"
#include "exchange/Exchange.h"
#include "exchange/RequestParts.h"
#include "models/ModelClass.h"
#include "records/Environment.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <set>
#include <string>
#include <vector>

#define LOCTEXT_NAMESPACE "Exchange"

namespace Strata::Server::Exchange
{
	using namespace Strata::Core;

	const FField& FieldOf(Core::FEnv* Env, const FModelClass* Model, const std::string& Name)
	{
		const FModelClass& Asked = RequirePointed(Model);
		const st_name Id = FindPermanentName(Name);
		const int Slot = (Id != 0U) ? Asked.Find(Id) : -1;
		if (Slot < 0 || !FieldShown(Env, Model, Asked.Fields.at(static_cast<size_t>(Slot))))
		{
			RefuseImport(NoSuchField(Model, Name.size() > 80 ? Name.substr(0, 80) + "..." : Name));
		}
		return Asked.Fields.at(static_cast<size_t>(Slot));
	}

	bool IsId(const std::string& Step) noexcept
	{
		return Step == "id" || Step == ".id";
	}

	FError NoFiles(const FField& Field)
	{
		FError Said(FLocText::Format(LOCTEXT("NoFiles", "'{0}' holds a file or a picture, which a sheet cannot."), Field.Label));
		return Said;
	}

	std::vector<std::string> StepsOfPath(const std::string& Path)
	{
		std::vector<std::string> Out;
		for (size_t At = 0; At <= Path.size();)
		{
			const size_t Next = std::min(Path.find('/', At), Path.size());
			Out.push_back(Path.substr(At, Next - At));
			At = Next + 1;
		}
		if (Out.size() > 8)
		{
			RefuseImport("a path goes through at most 8 fields");
		}
		for (size_t At = 0; At + 1 < Out.size(); ++At)
		{
			if (IsId(Out.at(At)))
			{
				RefuseImport("nothing follows '" + Out.at(At) + "' in a path");
			}
		}
		return Out;
	}

	const std::chrono::time_zone* ClockOf(const Core::FEnv* Env)
	{
		const std::string Zone = ZoneOf(Env);
		return Zone.empty() ? nullptr : std::chrono::locate_zone(Zone);
	}

	namespace
	{
		// `Named`: the step of the path that leads to the linked record.
		[[noreturn]] void RefuseUnnamedLink(const std::string& Path, const std::string& Named)
		{
			RefuseImport("'" + Path + "': a linked record is found by its name ('" + Named + "'), or by '" + Named + "/id' or '" + Named + "/.id'");
		}

		// Whether every step of a column's path may be written by an import: no file, and each link found by a name or an id.
		void CheckSteps(Core::FEnv* Env, const FModelClass* Model, const std::string& Path, const std::vector<std::string>& Parts)
		{
			const FModelClass* On = Model;
			for (size_t Step = 0; Step < Parts.size() && !IsId(Parts.at(Step)); ++Step)
			{
				const std::string& Named = Parts.at(Step);
				const FField& Field = FieldOf(Env, On, Named);
				if (Step + 1 == Parts.size())
				{
					if (Field.Type == ST_F_BINARY)
					{
						throw NoFiles(Field);
					}
					break;
				}
				if ((Field.LinkedModel == nullptr) || (Field.Type != ST_F_ONE2MANY && !IsId(Parts.at(Step + 1))))
				{
					RefuseUnnamedLink(Path, Named);
				}
				On = Field.LinkedModel;
			}
		}
	} // namespace

	std::vector<FColumn> ColumnsOf(Core::FEnv* Env, const FModelClass* Model, const FJson& Fields)
	{
		std::vector<FColumn> Out;
		std::set<std::string> Seen;
		for (size_t At = 0; At < Fields.size(); ++At)
		{
			if (Fields[At].is_null())
			{
				continue; // a column that is left out
			}
			if (!Fields[At].is_string())
			{
				RefuseImport("\"fields\" is a list of fields, one for each column, with null for a column to leave out");
			}
			const std::string Path = Fields[At].get<std::string>();
			const std::vector<std::string> Parts = StepsOfPath(Path);
			// A link is said once, by its name, "/id" or "/.id"; so is the record itself.
			std::string Said = Path;
			if (IsId(Parts.back()))
			{
				Said = Parts.size() == 1 ? "id" : Path.substr(0, Path.rfind('/'));
			}
			if (!Seen.insert(Said).second)
			{
				throw FError(FLocText::Format(LOCTEXT("Twice", "Two columns are for the same field, '{0}'"), Path));
			}
			CheckSteps(Env, Model, Path, Parts);
			Out.push_back(FColumn{.Path = Parts, .At = At});
		}
		if (Out.empty())
		{
			throw FError(LOCTEXT("NoColumns", "No column is for a field: there is nothing to import"));
		}
		return Out;
	}

} // namespace Strata::Server::Exchange

#undef LOCTEXT_NAMESPACE
