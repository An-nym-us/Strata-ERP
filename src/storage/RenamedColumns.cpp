// Which column holds the values of one that was renamed, forward or back (RenamedColumns.h).
#include "storage/RenamedColumns.h"
#include "Strata/Sdk.h"
#include "storage/Store.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// One table while its plan is made.
		struct FPlanner
		{
			const std::string& Table;
			const std::vector<FColumnSpec>& ColumnList;
			const std::set<std::string>& Have;
			const FHoldsMore& HoldsMore;
			FRenamePlan Plan;

			FPlanner(const std::string& InTable, const std::vector<FColumnSpec>& InColumns, const std::set<std::string>& InHave, const FHoldsMore& InHoldsMore, std::map<std::string, std::string> Notes)
				: Table(InTable), ColumnList(InColumns), Have(InHave), HoldsMore(InHoldsMore), Plan{.Moved = {}, .Notes = std::move(Notes)}
			{
			}
			FPlanner(const FPlanner&) = delete;
			FPlanner& operator=(const FPlanner&) = delete;
			FPlanner(FPlanner&&) = delete;
			FPlanner& operator=(FPlanner&&) = delete;
			~FPlanner() = default;

			[[nodiscard]] std::string NotedFor(const std::string& Name) const
			{
				const auto Found = Plan.Notes.find(Name);
				return Found == Plan.Notes.end() ? std::string() : Found->second;
			}
			// Whether a column is there that is no field of this version. A field takes nothing from another one.
			[[nodiscard]] bool IsOutside(const std::string& Name) const
			{
				return (Have.contains(Name)) && std::ranges::none_of(ColumnList, [&](const FColumnSpec& Column) noexcept
				{ return Column.Name == Name; });
			}
			// The column noted to hold the values of `Name`, where it is there and no field of this version; "" when none is.
			[[nodiscard]] std::string HolderOf(const std::string& Name) const
			{
				const std::string Holder = NotedFor(Name);
				return IsOutside(Holder) ? Holder : std::string();
			}
			// `To` is a copy of `From` until the change of apps is made lasting: an unfinished one is then made again.
			void Copy(const std::string& From, const std::string& To)
			{
				Plan.Moved.push_back({.Table = Table, .From = From, .To = To});
				Plan.Notes.erase(From);
				Plan.Notes[To] = From;
			}
			// Both columns are there and nothing is noted of them: a database from before the notes. Whether a copy loses
			// nothing, or the new column holds all the old one does.
			[[nodiscard]] bool IsNewInUse(const std::string& Former, const std::string& Now) const
			{
				if (!HoldsMore(Now, Former))
				{
					return false;
				}
				if (!HoldsMore(Former, Now))
				{
					return true;
				}
				throw FError("the columns '" + Former + "' and '" + Now + "' of the table '" + Table + "' both hold values the other does not, and '" + Now + "' is the new name of '" + Former +
				             "': the database does not say which of the two is in use, so nothing was copied. Back up the database, look at both, "
				             "empty the one that is out of date (UPDATE " +
				             Table + " SET " + Former + " = NULL, or " + Now + "), and start again");
			}
			// Takes `Column` over from the first of its former names that says where its values are, the latest name first.
			// Gives the column that holds them now: `Column` itself when it did already, or when no former name says any.
			std::string TakeFromFormer(const FColumnSpec& Column)
			{
				std::string From;
				const std::string& Now = Column.Name;
				for (const std::string& Former : Column.Formerly)
				{
					if ((Have.contains(Now)) && NotedFor(Former) == Now)
					{
						break; // the column of an even older name is out of date, and left as it is
					}
					if ((Have.contains(Former)) && (Have.contains(Now)) && IsNewInUse(Former, Now))
					{
						Plan.Notes[Former] = Now;
						break;
					}
					if (Have.contains(Former))
					{
						From = Former;
					}
					else
					{
						From = Have.contains(Now) ? std::string() : HolderOf(Former);
					}
					if (!From.empty())
					{
						Copy(From, Now);
						return From;
					}
				}
				From = Now;
				return From;
			}
			void Add(const FColumnSpec& Column)
			{
				std::string InUse = HolderOf(Column.Name);
				if (!InUse.empty())
				{
					Copy(InUse, Column.Name);
				}
				else
				{
					Plan.Notes.erase(Column.Name); // a field of its own, whatever was called so before
					InUse = TakeFromFormer(Column);
				}
				for (const std::string& Former : Column.Formerly)
				{ // for an earlier build that comes back: what it looks for under that name is here
					if ((!Have.contains(Former)) && (!Have.contains(NotedFor(Former))))
					{
						Plan.Notes[Former] = InUse;
					}
				}
				for (const auto& [Name, Holder] : Plan.Notes)
				{ // a change of apps was made lasting, and cut off before the column it copied from was taken away
					if (Holder == Column.Name && InUse == Column.Name && IsOutside(Name))
					{
						Plan.Moved.push_back({.Table = Table, .From = Name, .To = Column.Name, .bOnlyOldLeft = true});
					}
				}
			}
		};

	} // namespace

	// review: every way two builds of one app can follow each other, also when a change is cut off between two steps
	FRenamePlan PlanRenames(const std::string& Table, const std::vector<FColumnSpec>& ColumnList, const std::set<std::string>& Have,
	                        FColumnNotes Notes, const FHoldsMore& HoldsMore)
	{
		FPlanner Planner(Table, ColumnList, Have, HoldsMore, std::move(Notes));
		for (const FColumnSpec& Column : ColumnList)
		{
			Planner.Add(Column);
		}
		return {.Moved = std::move(Planner.Plan.Moved), .Notes = std::move(Planner.Plan.Notes)};
	}

	void NoteMoveDone(FColumnNotes& Notes, const FMovedColumn& One)
	{
		Notes.erase(One.To);
		for (auto& [Name, Holder] : Notes)
		{
			if (Holder == One.From)
			{
				Holder = One.To;
			}
		}
		Notes[One.From] = One.To;
	}

	std::string ColumnInUse(const FColumnNotes& Notes, const std::string& Name)
	{
		const auto Found = Notes.find(Name);
		return Found == Notes.end() ? Name : Found->second;
	}

	std::vector<std::string> NamesOfOneColumn(const FColumnNotes& Notes, const std::string& Name)
	{
		std::vector<std::string> Names{ColumnInUse(Notes, Name)};
		for (const auto& [Other, Holder] : Notes)
		{
			if (Holder == Names.front())
			{
				Names.push_back(Other);
			}
		}
		return Names;
	}

	void ForgetColumn(FColumnNotes& Notes, const std::string& Column)
	{
		std::erase_if(Notes, [&](const auto& Note)
		{ return Note.second == Column; });
	}

} // namespace Strata::Core
