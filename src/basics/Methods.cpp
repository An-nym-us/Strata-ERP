// The methods there are, by number: the same name is the same number in every app, and always has the same signature.
#include "basics/Values.h"
#include "Strata/Sdk.h"
#include "basics/KeptToTheEnd.h"
#include "basics/WithoutThrowing.h"

#include <cstdint>
#include <map>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		struct FMethodTable
		{
			FMethodTable() = default;
			FMethodTable(const FMethodTable&) = delete;
			FMethodTable& operator=(const FMethodTable&) = delete;
			FMethodTable(FMethodTable&&) = delete;
			FMethodTable& operator=(FMethodTable&&) = delete;
			~FMethodTable() = delete; // kept to the program's end

			std::mutex Mutex{};
			struct FInfo
			{
				st_name Name;
				uint64_t MethodSignature;
			};
			std::vector<FInfo> List{FInfo{.Name = 0, .MethodSignature = 0}}; // every number that was ever given
			std::map<std::pair<st_name, uint64_t>, uint32_t> NumberOf{};     // the same, by what it was given for
			std::unordered_map<st_name, uint32_t> Declared{};                // the one number of a name that an app has declared
		};
		FMethodTable& Methods()
		{
			static TKeptToTheEnd<FMethodTable> const Table;
			return *Table; // a table of names
		}

		// Where the methods this thread declares and asks for are noted (FMethodsDeclaredHere); none: they are not.
		thread_local FMethodsDeclaredHere::FNoted* GNotedHere = nullptr;

	} // namespace

	// review: who calls a method before it is declared has a number of what it takes and gives, not of the name alone. So a call with
	// other arguments than the method was declared with later finds nothing under its number, and never the function that takes others.
	uint32_t MethodId(st_name Name, uint64_t MethodSignature)
	{
		if (Name == 0U)
		{
			return 0; // no name could be made: there is no such method, and none that all of them would share
		}
		FMethodTable& Table = Methods();
		const std::scoped_lock<std::mutex> Lock(Table.Mutex);
		if (const auto Known = Table.Declared.find(Name); Known != Table.Declared.end())
		{
			return Table.List.at(Known->second).MethodSignature == MethodSignature ? Known->second : 0;
		}
		uint32_t Id = 0;
		if (const auto Asked = Table.NumberOf.find({Name, MethodSignature}); Asked != Table.NumberOf.end())
		{
			Id = Asked->second;
		}
		else
		{
			Id = NumberAs<uint32_t>(Table.List.size());
			Table.List.push_back({.Name = Name, .MethodSignature = MethodSignature}); // first: without memory for the other a number is lost, and none given twice
			Table.NumberOf.emplace(std::pair(Name, MethodSignature), Id);
		}
		if (GNotedHere != nullptr)
		{
			GNotedHere->Asked.insert(Id);
		}
		return Id;
	}

	bool DeclareMethod(uint32_t Id)
	{
		FMethodTable& Table = Methods();
		const std::scoped_lock<std::mutex> Lock(Table.Mutex);
		if (Id == 0 || Id >= Table.List.size())
		{
			return false;
		}
		const st_name Name = Table.List.at(Id).Name;
		if (const auto Known = Table.Declared.find(Name); Known != Table.Declared.end())
		{
			return Known->second == Id;
		}
		if (GNotedHere != nullptr)
		{
			GNotedHere->Made.push_back(Id); // first: what is noted and was not declared is none to take back
		}
		Table.Declared.emplace(Name, Id);
		return true;
	}

	EMethodState StateOfMethod(uint32_t Id)
	{
		FMethodTable& Table = Methods();
		const std::scoped_lock<std::mutex> Lock(Table.Mutex);
		const auto Known = Table.Declared.find(Table.List.at(Id).Name);
		if (Known == Table.Declared.end())
		{
			return EMethodState::Unknown;
		}
		return Known->second == Id ? EMethodState::Declared : EMethodState::DeclaredOtherwise;
	}

	FMethodsDeclaredHere::FMethodsDeclaredHere() noexcept(false)
	{
		GNotedHere = Noted.get();
	}

	FMethodsDeclaredHere::~FMethodsDeclaredHere()
	{
		GNotedHere = nullptr; // untested: left out, the next method would be noted in a list that is gone, which no check sees without the sanitizers
	}

	// Asks for no memory: there may be none, which is why the app was refused.
	void FMethodsDeclaredHere::TakeBack() noexcept
	{
		WithoutThrowing("taking back the methods of an app that was refused", [this]
		{
			FMethodTable& Table = Methods();
			const std::scoped_lock<std::mutex> Lock(Table.Mutex);
			for (const uint32_t Id : Noted->Made)
			{
				if (const auto Known = Table.Declared.find(Table.List.at(Id).Name); Known != Table.Declared.end() && Known->second == Id)
				{
					Table.Declared.erase(Known);
				}
			}
			Noted->Made.clear();
		});
	}

	uint32_t MethodFind(st_name Name)
	{
		FMethodTable& Table = Methods();
		const std::scoped_lock<std::mutex> Lock(Table.Mutex);
		const auto FoundEntry = Table.Declared.find(Name);
		return FoundEntry == Table.Declared.end() ? 0 : FoundEntry->second;
	}

	uint32_t MethodCount()
	{
		FMethodTable& Table = Methods();
		const std::scoped_lock<std::mutex> Lock(Table.Mutex);
		return NumberAs<uint32_t>(Table.List.size() - 1);
	}

	uint64_t MethodSig(uint32_t Id)
	{
		FMethodTable& Table = Methods();
		const std::scoped_lock<std::mutex> Lock(Table.Mutex);
		return Id < Table.List.size() ? Table.List.at(Id).MethodSignature : 0;
	}

	st_name MethodName(uint32_t Id)
	{
		FMethodTable& Table = Methods();
		const std::scoped_lock<std::mutex> Lock(Table.Mutex);
		return Id < Table.List.size() ? Table.List.at(Id).Name : 0;
	}

} // namespace Strata::Core
