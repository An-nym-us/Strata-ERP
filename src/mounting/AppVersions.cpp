// Reading what an app's library says of itself: the interface it was built for, its version, and the "depends" text.
#include "Strata/Sdk.h"
#include "basics/Text.h"
#include "models/Definitions.h"
#include "mounting/AppVersions.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		// The table of host functions of each interface that is taken, from the oldest to today's: what a library built for it
		// knows. A released one's ends after its last function (tests/released); one of a build in between, before its interface
		// was complete, may name other functions than this host's at the same places and is not known here.
		// 19 has five functions more than 18: two say how a field and a model are declared, three are for what an app declares out
		// of records. 20 has two more, for a route and for a job that change the classes.
		// review: the next interface puts its own line behind and gives the one before the end it was released with, as 18 has it
		struct FInterfaceTable
		{
			uint32_t Version;
			uint64_t Size;
		};
		constexpr auto InterfaceTables = std::to_array<FInterfaceTable>({
			{.Version = 18, .Size = offsetof(st_host_api, route_form) + sizeof(st_host_api::route_form)},
			{.Version = 19, .Size = offsetof(st_host_api, left_out) + sizeof(st_host_api::left_out)},
			{.Version = STRATA_ABI_VERSION, .Size = sizeof(st_host_api)},
		});
		static_assert(InterfaceTables.size() == STRATA_ABI_VERSION - STRATA_ABI_OLDEST + 1, "a line for each interface that is taken");

		bool IsKnownTable(uint32_t Version, uint64_t Size)
		{
			return std::ranges::any_of(InterfaceTables, [&](const FInterfaceTable& Known) noexcept
			{ return Known.Version == Version && Known.Size == Size; });
		}

		bool IsName(std::string_view Text)
		{
			if (Text.empty() || Text.size() > 64 || Text.at(0) < 'a' || Text.at(0) > 'z' || Text == "after")
			{
				return false;
			}
			return std::ranges::all_of(Text, [](char Character) noexcept
			{ return (Character >= 'a' && Character <= 'z') || (Character >= '0' && Character <= '9') || Character == '_'; });
		}

		// "1", "1.2", "19.0.1.3": numbers joined by dots.
		bool IsVersion(std::string_view Text)
		{
			if (Text.empty() || Text.size() > 32 || Text.front() == '.' || Text.back() == '.' || Strata::HasPart(Text, ".."))
			{
				return false;
			}
			return std::ranges::all_of(Text, [](char Character) noexcept
			{ return (Character >= '0' && Character <= '9') || Character == '.'; });
		}

		constexpr bool IsFingerprint(std::string_view Text)
		{
			return !Text.empty() && Text.size() <= 64 && std::ranges::all_of(Text, [](char Character) noexcept
			{ return (Character >= '0' && Character <= '9') || (Character >= 'a' && Character <= 'f'); });
		}

		[[noreturn]] void Refuse(std::string_view Entry, const char* Why)
		{
			throw FError("its dependencies are not written as Strata reads them (see st_app_info in Strata/Abi.h): '" + std::string(Entry) + "' " + Why);
		}

		// "@1.2:8f3a", after the "@": the version of the app needed that the build saw, and the fingerprint of its headers.
		void ReadBuildNote(FAppDef::FNeed& Need, std::string_view Built, const std::string& Entry)
		{
			const size_t Colon = Built.find(':');
			Need.Built = std::string(Built.substr(0, Colon));
			if (Colon != std::string_view::npos)
			{
				Need.Interface = std::string(Built.substr(Colon + 1));
			}
			if (!IsVersion(Need.Built) || (Colon != std::string_view::npos && !IsFingerprint(Need.Interface)))
			{
				Refuse(Entry, "has a build note that is not \"@<version>:<fingerprint>\"");
			}
		}

		// "sale 1.2 @1.4:8f3a": an app that is needed, the oldest version that will do, and what the build saw.
		FAppDef::FNeed ReadNeed(const std::vector<std::string>& Words, const std::string& Entry)
		{
			FAppDef::FNeed Need;
			Need.App = Words.at(0);
			if (!IsName(Need.App))
			{
				Refuse(Entry, "does not start with an app name (lowercase letters, digits and '_')");
			}
			size_t At = 1;
			if (At < Words.size() && !Words.at(At).starts_with('@'))
			{
				Need.Min = Words.at(At++);
				if (!IsVersion(Need.Min))
				{
					Refuse(Entry, "has a version that is not numbers and dots");
				}
			}
			if (At < Words.size() && Words.at(At).starts_with('@'))
			{
				ReadBuildNote(Need, std::string_view(Words.at(At)).substr(1), Entry);
				++At;
			}
			if (At != Words.size())
			{
				Refuse(Entry, "has more than a name, a version and a build note");
			}
			return Need;
		}

		// One entry of the "depends" text, cut into words: "after crm", "=8f3a", or an app that is needed.
		void ReadEntry(FAppDef& App, const std::vector<std::string>& Words, const std::string& Entry)
		{
			if (Words.at(0) == "after")
			{
				if (Words.size() != 2 || !IsName(Words.at(1)))
				{
					Refuse(Entry, "should be \"after <app>\"");
				}
				App.After.push_back(Words.at(1));
				return;
			}
			if (Words.at(0).starts_with('='))
			{
				if (Words.size() != 1 || !IsFingerprint(std::string_view(Words.at(0)).substr(1)) || !App.Interface.empty())
				{
					Refuse(Entry, "should be one \"=<fingerprint>\" in lowercase hexadecimal");
				}
				App.Interface = Words.at(0).substr(1);
				return;
			}
			FAppDef::FNeed Need = ReadNeed(Words, Entry);
			if (Need.App == App.Name || std::ranges::find(App.Depends, Need.App) != App.Depends.end())
			{
				Refuse(Entry, "names an app twice, or the app itself");
			}
			App.Depends.push_back(Need.App);
			App.Needs.push_back(std::move(Need));
		}
	} // namespace

	std::string MajorVersion(std::string_view Version)
	{
		const std::string_view First = Version.substr(0, Version.find('.'));
		const size_t Digit = First.find_first_not_of('0');
		return Digit == std::string_view::npos ? "0" : std::string(First.substr(Digit));
	}

	bool DoesVersionFit(const std::string& Min, const std::string& Version)
	{
		return Min.empty() || (CompareVersions(Version, Min) >= 0 && MajorVersion(Version) == MajorVersion(Min));
	}

	std::string VersionRangeText(const std::string& Min)
	{
		return Min + " or newer, below " + std::to_string(std::stoll(MajorVersion(Min).substr(0, 15)) + 1) + ".0";
	}

	int CompareVersions(std::string_view Left, std::string_view Right)
	{
		size_t LeftAt = 0;
		size_t RightAt = 0;
		const auto Part = [](std::string_view Text, size_t& At)
		{
			int64_t Number = 0;
			for (; At < Text.size() && Text.at(At) != '.'; ++At)
			{
				if (std::isdigit(NumberCutTo<unsigned char>(Text.at(At))) && Number < 100000000000)
				{
					Number = (Number * 10) + Text.at(At) - '0';
				}
			}
			++At;
			return Number;
		};
		while (LeftAt < Left.size() || RightAt < Right.size())
		{
			const int64_t First = Part(Left, LeftAt);
			const int64_t Second = Part(Right, RightAt);
			if (First != Second)
			{
				return First < Second ? -1 : 1;
			}
		}
		return 0;
	}

	void ReadDepends(FAppDef& App, std::string_view Text)
	{
		if (!IsName(App.Name))
		{
			throw FError("its name '" + App.Name + "' is not lowercase letters, digits and '_', starting with a letter");
		}
		if (!IsVersion(App.Version))
		{ // the apps built against it carry it in their build notes, which must stay readable
			throw FError("its version '" + App.Version + "' is not numbers and dots (\"1.2\")");
		}
		while (!Text.empty())
		{
			const size_t Comma = Text.find(',');
			const std::string Entry(Text.substr(0, Comma));
			Text = Comma == std::string_view::npos ? std::string_view() : Text.substr(Comma + 1);
			const std::vector<std::string> Words = Split(Entry, ' ');
			if (!Words.empty())
			{
				ReadEntry(App, Words, Entry);
			}
		}
	}

	std::string WhyUnreadable(const st_app_info& Info)
	{
		if (Info.abi_version < STRATA_ABI_OLDEST || Info.abi_version > STRATA_ABI_VERSION)
		{
			return "it was built for Strata interface v" + std::to_string(Info.abi_version) + ", this host speaks v" + std::to_string(STRATA_ABI_VERSION) +
			       (Info.abi_version > STRATA_ABI_VERSION ? ": it needs a newer Strata, or has to be rebuilt for this one" : ": it has to be rebuilt for this one");
		}
		// The table of functions an older library knows is the beginning of this host's; the other structs are the same.
		constexpr uint64_t Ours = STRATA_LAYOUT_HASH;
		constexpr uint32_t TableBits = STRATA_LAYOUT_TABLE_BITS;
		constexpr uint64_t Structs = (uint64_t{1} << TableBits) - 1;
		const uint64_t Table = Info.layout_hash >> TableBits;
		if ((Info.layout_hash & Structs) != (Ours & Structs) || Table > (Ours >> TableBits) || Info.struct_size > sizeof(st_app_info))
		{
			return "its data layout does not match this host (different SDK headers or struct packing settings)";
		}
		return IsKnownTable(Info.abi_version, Table) ? "" : "it was built with a table of host functions its interface was never released with: it has to be rebuilt";
	}

	const st_app_info* InfoOf(st_entry_fn Entry, std::string& ErrorText)
	{
		const st_app_info* Info = RequirePointed(Entry)();
		if (Info == nullptr)
		{
			ErrorText = "its entry point returned nothing";
			return nullptr;
		}
		// The first two fields are checked before anything else is trusted.
		const std::string Why = WhyUnreadable(*Info);
		if (!Why.empty())
		{
			ErrorText = Why;
			return nullptr;
		}
		if ((Info->name == nullptr) || ((*Info->name) == 0) || (Info->define == nullptr))
		{
			ErrorText = "it does not declare an app name";
			return nullptr;
		}
		return Info;
	}

} // namespace Strata::Core
