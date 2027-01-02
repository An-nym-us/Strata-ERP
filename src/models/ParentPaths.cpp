// Keeping parent_path (ParentPaths.h): written when a record is made or moved, read for child_of and parent_of, and filled
// in for the records of a model that has just begun to keep it. The paths hold digits and "/" alone, so a path followed by
// "%" is a pattern that means what it says; it goes to the database as a value, never as part of the statement.
#include "models/ParentPaths.h"
#include "basics/Values.h"
#include "basics/WorkMeasure.h"
#include "models/ModelClass.h"
#include "storage/Store.h"

#include <Strata/Sdk.h>

#include <algorithm>
#include <cstddef>
#include <functional>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		const std::string& PathColumn(const FModelClass& Model)
		{
			return Model.Fields.at(static_cast<size_t>(Model.ParentPathSlot)).Column;
		}
		const std::string& ParentColumn(const FModelClass& Model)
		{
			return Model.Fields.at(static_cast<size_t>(Model.TreeParentSlot)).Column;
		}

		// The paths the records have now, by id. A record that is not there, or has no path yet, has none here. What they take
		// is told to `Page` while they are read: the paths of a long chain are long.
		std::unordered_map<st_id, std::string> PathsOf(IStore& Store, const FModelClass& Model, const std::vector<st_id>& Ids, const FStorePage& Page)
		{
			FStoreTerm Among;
			Among.Column = "id";
			Among.OperatorCode = ST_IN;
			Among.Ids = Ids;
			std::vector<st_id> Found;
			std::vector<std::vector<FVal>> Rows;
			// access: the callers ask: a move only after the parent may be written, a search only where the user may read every
			// record or the conditions are an app's own, which answers for them (FindInTree)
			Store.SearchRead(Model.Table, {Among}, Page, {PathColumn(Model)}, Found, Rows);
			std::unordered_map<st_id, std::string> Paths;
			for (size_t Index = 0; Index < Found.size(); ++Index)
			{
				if (Rows.at(Index).at(0).IsText()) // untested (without): a path is empty only between a record's insert and the writing of its path, in one step
				{
					Paths.emplace(Found.at(Index), std::move(Rows.at(Index).at(0).StringValue));
				}
			}
			return Paths;
		}

		std::string PathOf(IStore& Store, const FModelClass& Model, st_id Id)
		{
			// access: as PathsOf
			std::vector<std::vector<FVal>> Rows = Store.Read(Model.Table, {Id}, {PathColumn(Model)});
			// Every record has its path from the moment it is made (FillParentPaths gave one to those from before): this one is
			// gone, or never was, and only a parent can be (the records moved are held). Said in the words the database's own
			// check of the link gives (EnvValues.cpp), which the memory store does not make.
			if (Rows.at(0).empty() || !Rows.at(0).at(0).IsText()) // untested (without "!Rows.at(0).at(0).IsText()"): as in PathsOf
			{
				throw FError("'" + Model.Fields.at(static_cast<size_t>(Model.TreeParentSlot)).Label + "' links to a record that does not exist");
			}
			return std::move(Rows.at(0).at(0).StringValue);
		}

		// The records of a path, from the top: "1/5/12/" holds 1, 5 and 12.
		std::vector<st_id> IdsInPath(std::string_view Path)
		{
			std::vector<st_id> Ids;
			while (!Path.empty())
			{
				st_id Id = 0;
				const FNumberRead Read = ReadNumber(Path, Id);
				// untested: the host writes every path, of digits and "/" alone
				if (Read.Error != std::errc())
				{
					// untested: as above
					break;
				}
				Ids.push_back(Id);
				Path = Path.substr(std::min(Path.size(), Read.Length + 1)); // the number and the "/" after it
			}
			return Ids;
		}

		// The records whose path starts with this one: the record it is of, and all below it.
		FStoreTerm StartingWith(const FModelClass& Model, const std::string& Path)
		{
			FStoreTerm Term;
			Term.Column = PathColumn(Model);
			Term.OperatorCode = ST_EQ_LIKE;
			Term.Value = FVal::OfStr(Path + "%");
			return Term;
		}

		FStoreTerm IsEmpty(const std::string& Column)
		{
			FStoreTerm Term;
			Term.Column = Column;
			Term.OperatorCode = ST_EQ;
			return Term;
		}

		void WritePaths(IStore& Store, const FModelClass& Model, const std::vector<st_id>& Ids, const std::vector<std::string>& Paths)
		{
			std::vector<std::vector<FVal>> Rows;
			Rows.reserve(Paths.size());
			for (const std::string& Path : Paths)
			{
				Rows.push_back({FVal::OfStr(Path)});
			}
			Store.UpdateRows(Model.Table, {PathColumn(Model)}, Ids, Rows);
		}

		// The parents the records name themselves, by id; none for one at the top, or that is not there.
		std::unordered_map<st_id, st_id> ParentsOf(IStore& Store, const FModelClass& Model, const std::vector<st_id>& Ids)
		{
			std::unordered_map<st_id, st_id> Parents;
			const std::vector<std::vector<FVal>> Rows = Store.Read(Model.Table, Ids, {ParentColumn(Model)}); // access: as PathsOf
			for (size_t Index = 0; Index < Ids.size() && Index < Rows.size(); ++Index)
			{
				if (!Rows.at(Index).empty() && !Rows.at(Index).at(0).IsNull())
				{
					Parents.emplace(Ids.at(Index), Rows.at(Index).at(0).IntValue);
				}
			}
			return Parents;
		}

		st_id ParentIn(const std::unordered_map<st_id, st_id>& Parents, st_id Id)
		{
			const auto Found = Parents.find(Id);
			return Found == Parents.end() ? 0 : Found->second;
		}

		// A path that is read or made is held so many times over until it is written: as it came, as it will be kept, and twice
		// in the statement that writes it.
		constexpr size_t TimesHeld = 4;
		// The most a record adds to its parent's path: the digits of its number and the "/".
		constexpr size_t MostDigits = 20;

		// The paths a move gives: of a record that moves with several others the last alone. The paths of a long chain are long,
		// so what they take is told before more of them are kept (MoveParentPaths).
		class FMovedPaths
		{
		public:
			explicit FMovedPaths(const std::function<void(size_t)>& InHeld)
				: Held(InHeld)
			{
			}
			FMovedPaths(const FMovedPaths&) = delete;
			FMovedPaths& operator=(const FMovedPaths&) = delete;
			FMovedPaths(FMovedPaths&&) = delete;
			FMovedPaths& operator=(FMovedPaths&&) = delete;
			~FMovedPaths() = default;
			void Keep(st_id Id, const std::string& Path)
			{
				const auto [Kept, bNew] = Paths.try_emplace(Id);
				Bytes = Bytes + (bNew ? sizeof(std::pair<st_id, std::string>) : 0) + Path.size() - Kept->second.size(); // of which the old path is a part
				Kept->second = Path;
			}
			// Tells of these many bytes beside those kept.
			void Expect(size_t More) const
			{
				Held(Bytes + More);
			}
			std::unordered_map<st_id, std::string> Take()
			{
				return std::move(Paths);
			}

		private:
			const std::function<void(size_t)>& Held;
			std::unordered_map<st_id, std::string> Paths{};
			size_t Bytes = 0;
		};

		// Writes the paths of these records and of all below them, a level at a time, as the parents they name say it. `Seen`:
		// those that are left alone, to which every one written is added: a circle ends where it began. `Moved`: what is
		// written is kept there, unless null.
		void WriteDown(IStore& Store, const FModelClass& Model, std::vector<std::pair<st_id, std::string>> Level, std::unordered_set<st_id>& Seen, FMovedPaths* Moved)
		{
			while (!Level.empty())
			{
				std::vector<st_id> Ids;
				std::vector<std::string> Paths;
				std::unordered_map<st_id, std::string> Above;
				for (const auto& [Id, Path] : Level)
				{
					Seen.insert(Id);
					Ids.push_back(Id);
					Paths.push_back(Path);
					Above.emplace(Id, Path);
					if (Moved != nullptr)
					{
						Moved->Keep(Id, Path);
					}
				}
				WritePaths(Store, Model, Ids, Paths);
				Level.clear();
				// access: as PathsOf: what is below goes with the ones moved, or the tables are being made
				const FIdPairs Children = Store.Children(Model.Table, ParentColumn(Model), Ids);
				if (Moved != nullptr)
				{
					size_t Bytes = 0;
					for (const auto& [Up, Below] : Children)
					{
						Bytes += Above.at(Up).size() + MostDigits;
					}
					Moved->Expect(TimesHeld * Bytes); // before any path of the next level is made
				}
				for (const auto& [Up, Below] : Children)
				{
					if (Seen.insert(Below).second)
					{
						Level.emplace_back(Below, Above.at(Up) + std::to_string(Below) + "/");
					}
				}
			}
		}

		// The records from this one up, as the parents they name say it; ends where a circle closes.
		std::vector<st_id> WalkUp(IStore& Store, const FModelClass& Model, st_id From)
		{
			std::vector<st_id> Up;
			for (st_id Id = From; (Id != 0) && std::ranges::find(Up, Id) == Up.end(); Id = ParentIn(ParentsOf(Store, Model, {Id}), Id))
			{
				Up.push_back(Id);
			}
			return Up;
		}

		// The path of the record others are moved below. Refuses when it is one of them or stands below one: by its path, and by
		// the parents themselves where the two do not agree (records that stood in a circle when their paths were first made).
		std::string PathToMoveBelow(IStore& Store, const FModelClass& Model, const std::vector<st_id>& Ids, st_id Parent)
		{
			const std::string Path = PathOf(Store, Model, Parent);
			std::vector<st_id> Above = IdsInPath(Path);
			const std::unordered_map<st_id, st_id> Parents = ParentsOf(Store, Model, Above);
			bool bAgree = true;
			for (size_t Index = 0; Index < Above.size(); ++Index)
			{
				bAgree = bAgree && ParentIn(Parents, Above.at(Index)) == ((Index != 0U) ? Above.at(Index - 1) : 0);
			}
			if (!bAgree)
			{
				const std::vector<st_id> Up = WalkUp(Store, Model, Parent);
				Above.insert(Above.end(), Up.begin(), Up.end());
			}
			if (std::ranges::any_of(Ids, [&](st_id Id)
			{ return std::ranges::find(Above, Id) != Above.end(); }))
			{
				throw FError("a record of '" + Model.Description + "' cannot be put below itself, nor below one of those under it");
			}
			return Path;
		}

		// Of these records, those whose path is not their parent's and their own number. `Held` is told what the paths take that
		// are read for it.
		std::unordered_set<st_id> OutOfPlace(IStore& Store, const FModelClass& Model, const std::vector<st_id>& Ids, const std::function<void(size_t)>& Held)
		{
			const std::unordered_map<st_id, st_id> Parents = ParentsOf(Store, Model, Ids);
			std::vector<st_id> Above;
			Above.reserve(Parents.size());
			for (const auto& [Id, Parent] : Parents)
			{
				Above.push_back(Parent);
			}
			size_t Kept = 0;
			size_t Read = 0;
			FStorePage Page;
			Page.Held = [&](size_t Bytes)
			{
				Read = Bytes;
				Held(Kept + Read);
			};
			const std::unordered_map<st_id, std::string> Paths = PathsOf(Store, Model, Ids, Page);
			Kept = Read; // while the paths above them are read
			const std::unordered_map<st_id, std::string> Tops = PathsOf(Store, Model, Above, Page);
			std::unordered_set<st_id> Out;
			for (const auto& [Id, Path] : Paths)
			{
				const auto Top = Tops.find(ParentIn(Parents, Id));
				if (Path != (Top == Tops.end() ? "" : Top->second) + std::to_string(Id) + "/")
				{
					Out.insert(Id);
				}
			}
			return Out;
		}

		// Records that name one another as parents are reached from no top. Each circle is opened at the record with the lowest
		// number in it, which gets a path of its own; all others get theirs from it. The parents stay as they are, for whoever
		// runs the server to put right: it is said which they are.
		void FillCircles(IStore& Store, const FModelClass& Model)
		{
			const auto WithoutPath = [&]                                                                 // the first of those there still are: each circle that is opened gives all of its records one
			{ return Store.Search(Model.Table, {IsEmpty(PathColumn(Model))}, FStorePage{.Limit = 1}); }; // access: none, the tables are being made, before any request
			for (std::vector<st_id> Left = WithoutPath(); !Left.empty(); Left = WithoutPath())
			{
				std::vector<st_id> Up = WalkUp(Store, Model, Left.at(0));
				const st_id Closes = ParentIn(ParentsOf(Store, Model, {Up.back()}), Up.back());
				Up.erase(Up.begin(), std::ranges::find(Up, Closes)); // what only stands below the circle
				const st_id Lowest = *std::ranges::min_element(Up);
				std::string Which;
				for (const st_id One : Up)
				{
					Which += (Which.empty() ? "" : ", ") + std::to_string(One);
				}
				std::cerr << "strata: records of '" << Model.NameText << "' name one another as parents: " << Which << ". " << Lowest << " stands at the top until the parent of one of them is taken away\n"; // untested: the log is for people to read
				std::unordered_set<st_id> Seen;
				WriteDown(Store, Model, {{Lowest, std::to_string(Lowest) + "/"}}, Seen, nullptr);
			}
		}

	} // namespace

	// speed: records made below others in one tree wait for each other, too; a lock per branch would let more through
	// review: one lock for the whole tree, taken by a move, by a record made below another and by a deletion before they read
	// a path or list what is below, and before the statement holds a row of the model. Rows that the same work held in an
	// earlier statement still come before it: two such works may wait for each other in a circle, which PostgreSQL ends as
	// 40P01 and the memory store as a clash, both "try again", never as a wrong path
	void KeepTreeStill(IStore& Store, const FModelClass& Model)
	{
		Store.LockKey("the parent paths of " + Model.Table);
	}

	std::string NewParentPath(IStore& Store, const FModelClass& Model, st_id Id, st_id Parent)
	{
		if (Parent == 0)
		{
			return std::to_string(Id) + "/"; // at the top: no other path is read
		}
		return PathOf(Store, Model, Parent) + std::to_string(Id) + "/"; // the tree is held already (FCreating::HoldTree)
	}

	std::unordered_map<st_id, std::string> MoveParentPaths(IStore& Store, const FModelClass& Model, const std::vector<st_id>& Ids, st_id Parent, const std::function<void(size_t)>& Held)
	{
		// All are asked before any moves, so that a refusal leaves every path as it was.
		const std::string Top = (Parent != 0) ? PathToMoveBelow(Store, Model, Ids, Parent) : std::string();
		const std::unordered_set<st_id> Astray = OutOfPlace(Store, Model, Ids, Held);
		FMovedPaths Moved(Held);
		FStorePage Page;
		Page.Held = [&Moved](size_t Bytes)
		{ Moved.Expect(TimesHeld * Bytes); };
		for (const st_id Id : Ids)
		{ // one after another: a record moved earlier may stand below a later one, and its path is read as it is by then
			const std::string Was = PathOf(Store, Model, Id);
			const std::string Now = Top + std::to_string(Id) + "/";
			if (Astray.contains(Id))
			{ // its old path does not say what is below it: the records there do, but those moved now, which have their own turn
				std::unordered_set<st_id> Seen(Ids.begin(), Ids.end());
				WriteDown(Store, Model, {{Id, Now}}, Seen, &Moved);
				continue;
			}
			// untested: a shortcut: moved again where it is, every path comes out as it was
			if (Now == Was)
			{
				// untested: as above
				continue;
			}
			std::vector<st_id> Moving;
			std::vector<std::vector<FVal>> Rows;
			// speed: one search a record moved, as in Odoo; many records moved together could share one
			// access: as PathsOf: the move was allowed, and the records below go with the ones moved
			Store.SearchRead(Model.Table, {StartingWith(Model, Was)}, Page, {PathColumn(Model)}, Moving, Rows);
			Moved.Expect(TimesHeld * Moving.size() * Now.size()); // they may stand deeper than before
			for (size_t Index = 0; Index < Moving.size(); ++Index)
			{
				std::string& Path = Rows.at(Index).at(0).StringValue;
				Path.replace(0, Was.size(), Now);
				FWorkMeasure::CountWritten(1, Path.size());
				Moved.Keep(Moving.at(Index), Path);
			}
			Store.UpdateRows(Model.Table, {PathColumn(Model)}, Moving, Rows);
		}
		return Moved.Take();
	}

	std::vector<st_id> TreeByPath(IStore& Store, const FModelClass& Model, const std::vector<st_id>& Ids, bool bBelow, const std::function<void(size_t)>& Held)
	{
		std::vector<st_id> Out;
		FStorePage Page;
		size_t Kept = 0; // the paths of the records asked about, once they are read
		Page.Held = [&](size_t Bytes)
		{ Held(Kept + Bytes); };
		std::vector<std::string> Paths;
		for (auto& [Id, Path] : PathsOf(Store, Model, Ids, Page))
		{
			Paths.push_back(std::move(Path));
		}
		// What stands below a record comes right after it.
		std::ranges::stable_sort(Paths);
		if (Paths.empty()) // untested (never so): a shortcut: of no paths, the "any" of none and the walk up find nothing either
		{
			return Out;
		}
		if (bBelow)
		{
			FStoreTerm AnyOf;
			AnyOf.Group = FStoreTerm::Any;
			std::string_view Above = "none"; // no path starts with it
			for (const std::string& Path : Paths)
			{
				if (!Path.starts_with(Above)) // what stands below another one asked about is found with that one
				{
					AnyOf.Parts.push_back(StartingWith(Model, Path));
					Above = Path;
					Kept += sizeof(FStoreTerm) + (4 * Path.size()); // the condition, the path itself, and twice in the statement
				}
			}
			// speed: one condition a record asked about that stands below no other of them
			// access: as PathsOf: a search uses this where the model has no record rules, or for an app's own conditions
			Out = Store.Search(Model.Table, {AnyOf}, Page);
			return Out;
		}
		std::unordered_set<st_id> Seen;
		for (const std::string& Path : Paths)
		{
			for (const st_id Up : IdsInPath(Path))
			{
				if (Seen.insert(Up).second) // untested (always so): an id twice in the list finds what once does; it is kept short
				{
					Out.push_back(Up);
				}
			}
		}
		return Out;
	}

	void FillParentPaths(IStore& Store, const FModelClass& Model)
	{
		// access: none, the tables are being made, before any request
		if (Store.Count(Model.Table, {IsEmpty(PathColumn(Model))}, 1) == 0) // untested (never so): a shortcut: filled again, every path comes out as it was
		{
			return;
		}
		// From the top down: some of the records under no other, then those under them, and so on; and then the next.
		Store.ForEachBatch(Model.Table, {IsEmpty(ParentColumn(Model))}, [&](const std::vector<st_id>& Ids) // access: none, as above
		{
			std::vector<std::pair<st_id, std::string>> Tops;
			Tops.reserve(Ids.size());
			for (const st_id Id : Ids)
			{
				Tops.emplace_back(Id, std::to_string(Id) + "/");
			}
			std::unordered_set<st_id> Seen;
			WriteDown(Store, Model, std::move(Tops), Seen, nullptr);
		});
		FillCircles(Store, Model);
	}

} // namespace Strata::Core
