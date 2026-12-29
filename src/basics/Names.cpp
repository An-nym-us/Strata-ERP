// Names: the number each text of the code goes by. Those of the code are kept for good (MakePermanentName); a text
// from a request gets one that is lent, and gone with the request (MakeRequestName). See Values.h.
#include "basics/Values.h"
#include "Strata/Sdk.h"
#include "basics/KeptToTheEnd.h"

#include <cstddef>
#include <deque>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <unordered_map>

namespace Strata::Core
{

	namespace
	{

		struct FNameTable
		{
			FNameTable() = default;
			FNameTable(const FNameTable&) = delete;
			FNameTable& operator=(const FNameTable&) = delete;
			FNameTable(FNameTable&&) = delete;
			FNameTable& operator=(FNameTable&&) = delete;
			~FNameTable() = delete; // kept to the program's end

			std::shared_mutex Mutex{};
			std::deque<std::string> Strs{std::string()};
			std::unordered_map<std::string_view, st_name> Ids{};
		};
		FNameTable& Names()
		{
			static TKeptToTheEnd<FNameTable> const Table;
			return *Table; // a table of names
		}

	} // namespace

	st_name MakePermanentName(std::string_view Text)
	{
		if (Text.empty())
		{
			return 0;
		}
		FNameTable& Table = Names();
		{
			std::shared_lock<std::shared_mutex> const Lock(Table.Mutex);
			const auto FoundEntry = Table.Ids.find(Text);
			if (FoundEntry != Table.Ids.end())
			{
				return FoundEntry->second;
			}
		}
		std::unique_lock<std::shared_mutex> const Lock(Table.Mutex);
		const auto FoundEntry = Table.Ids.find(Text);
		if (FoundEntry != Table.Ids.end())
		{
			return FoundEntry->second;
		}
		Table.Strs.emplace_back(Text);
		const auto Id = NumberAs<st_name>(Table.Strs.size() - 1);
		Table.Ids.emplace(std::string_view(Table.Strs.back()), Id);
		return Id;
	}

	st_name FindPermanentName(std::string_view Text)
	{
		FNameTable& Table = Names();
		std::shared_lock<std::shared_mutex> const Lock(Table.Mutex);
		const auto FoundEntry = Table.Ids.find(Text);
		return FoundEntry == Table.Ids.end() ? 0 : FoundEntry->second;
	}

	// The names lent to the request a thread is answering, oldest first.
	struct FRequestNames
	{
		std::deque<std::string> Strs{};
		std::unordered_map<std::string_view, st_name> Ids{};
	};
	namespace
	{
		// Where the outermost FRequestNamesScope of this thread keeps them: nothing there until the first is lent.
		constinit thread_local std::unique_ptr<FRequestNames>* GRequestNames = nullptr;

		FRequestNames* RequestNames() noexcept
		{
			return (GRequestNames != nullptr) ? GRequestNames->get() : nullptr;
		}
	} // namespace

	st_name MakeRequestName(std::string_view Text)
	{
		if (Text.empty())
		{
			return 0;
		}
		if (const st_name Kept = FindPermanentName(Text))
		{
			return Kept;
		}
		if (GRequestNames == nullptr)
		{
			throw FFault("a name was to be lent outside of a request");
		}
		if (!*GRequestNames)
		{
			*GRequestNames = std::make_unique<FRequestNames>();
		}
		FRequestNames& Lent = **GRequestNames;
		if (const auto FoundEntry = Lent.Ids.find(Text); FoundEntry != Lent.Ids.end())
		{
			return FoundEntry->second;
		}
		const st_name Id = RequestNameBit | NumberAs<st_name>(Lent.Strs.size());
		Lent.Strs.emplace_back(Text);
		Lent.Ids.emplace(std::string_view(Lent.Strs.back()), Id);
		return Id;
	}

	FRequestNamesScope::FRequestNamesScope() noexcept
		: Before((RequestNames() != nullptr) ? RequestNames()->Strs.size() : 0)
	{
		if (GRequestNames == nullptr)
		{
			GRequestNames = &Own;
		}
	}

	FRequestNamesScope::~FRequestNamesScope()
	{
		if (GRequestNames == &Own)
		{
			GRequestNames = nullptr;
			return;
		}
		FRequestNames* const Lent = RequestNames();
		while ((Lent != nullptr) && Lent->Strs.size() > Before)
		{
			Lent->Ids.erase(Lent->Strs.back());
			Lent->Strs.pop_back();
		}
	}

	bool IsSameName(st_name Left, st_name Right)
	{
		// untested (without "((Left | Right) & RequestNameBit)"): two permanent names are never one text, so comparing them only takes longer
		return Left == Right || ((((Left | Right) & RequestNameBit) != 0U) && NameToText(Left) == NameToText(Right));
	}

	namespace
	{
		constexpr st_str ViewOf(std::string_view Text) noexcept
		{
			return {.ptr = Text.data(), .len = Text.size()};
		}
	} // namespace

	st_str NameToTextView(st_name Name)
	{
		if ((Name & RequestNameBit) != 0U)
		{
			const size_t At = Name & ~RequestNameBit;
			const FRequestNames* const Lent = RequestNames();
			return (Lent != nullptr) && At < Lent->Strs.size() ? ViewOf(Lent->Strs.at(At)) : ViewOf("");
		}
		FNameTable& Table = Names();
		std::shared_lock<std::shared_mutex> const Lock(Table.Mutex);
		if (Name >= Table.Strs.size())
		{
			return ViewOf("");
		}
		return ViewOf(Table.Strs.at(Name));
	}

	std::string NameToText(st_name Name)
	{
		const st_str Text = NameToTextView(Name);
		return {Text.ptr, NumberAs<size_t>(Text.len)};
	}

} // namespace Strata::Core
