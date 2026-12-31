// The kinds of pieces other apps bring (`_kinds` in Part.h), read into the table the website's own kinds are said in (Pieces.h),
// so that both are checked in one way. What an app says is trusted no more than what an editor sends: a kind that is not as
// Part.h describes it is none, and the reason is kept for the log.
#pragma once

#include "Pieces.h"

#include <Strata/sdk/SdkChecks.h>
#include <studio/Documents.h>

#include <cstddef>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Website
{
	inline constexpr size_t MostBrought = 12; // pieces of apps on one page: each asks the database

	// Whether a type is one of an app's, there or not: "shop.products". The website's own have no dot.
	bool IsBroughtType(std::string_view Type);
	// The technical name of the app in such a type.
	std::string_view AppOf(std::string_view Type);

	struct FBroughtKind
	{
		std::string_view Type;
		std::vector<FMember> Allowed;            // the members it has, and behind them those it had once
		size_t Has = 0;                          // how many of them it has
		bool bFromKept = false;                  // whether a browser may have it drawn from the list it keeps
		const Studio::FDocument* Said = nullptr; // everything the app says of it

		Strata::TListView<const FMember> Members() const
		{
			return Strata::TListView<const FMember>(Allowed).first(Has);
		}
		Strata::TListView<const FMember> Gone() const
		{
			return Strata::TListView<const FMember>(Allowed).subspan(Has);
		}
	};

	using FAppTitles = std::map<std::string, std::string, std::less<>>; // what apps are called, by their technical names

	// What was answered when apps were asked for their kinds, by their technical names.
	struct FKindsSaid
	{
		FAppTitles Titles{};                                             // of the apps that are installed
		std::map<std::string, Studio::FDocument, std::less<>> Answers{}; // a list each
		std::set<std::string, std::less<>> Failed{};                     // whose kinds are not known now, though they may well have some
	};

	class FBroughtKinds
	{
	public:
		FBroughtKinds() = default; // no app brings any
		explicit FBroughtKinds(FKindsSaid WasSaid);
		FBroughtKinds(FBroughtKinds&&) = default;
		FBroughtKinds& operator=(FBroughtKinds&&) = default;
		FBroughtKinds(const FBroughtKinds&) = delete; // the table points into what was said
		FBroughtKinds& operator=(const FBroughtKinds&) = delete;
		~FBroughtKinds() = default;

		// The kind of that name, or null.
		const FBroughtKind* Find(std::string_view Type) const;
		Strata::TListView<const FBroughtKind> All() const noexcept
		{
			return Kinds;
		}
		// What an installed app is called, by its technical name.
		std::string_view TitleOf(std::string_view App) const;
		// Whether this app could not say which kinds it has.
		bool HasFailed(std::string_view App) const
		{
			return Said.Failed.contains(App);
		}
		// Why kinds were left out, a line for each.
		Strata::TListView<const std::string> Refused() const noexcept
		{
			return Reasons;
		}

	private:
		FKindsSaid Said{};
		std::vector<std::vector<std::string_view>> Choices{}; // of all members that have some
		std::vector<FBroughtKind> Kinds{};
		std::vector<std::string> Reasons{};

		FBroughtKind ReadKind(std::string_view App, const Studio::FDocument& One);
		FMember ReadMember(const Studio::FDocument& One);
	};
} // namespace Website
