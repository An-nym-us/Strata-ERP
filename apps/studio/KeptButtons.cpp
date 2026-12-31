// Telling buttons apart that run the same (KeptButtons.h).
#include "KeptButtons.h"
#include "KeptReading.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace
{
	using Studio::FTelling;
	using FTold = std::map<std::string, FTelling>; // by the key of each

	// The buttons of a screen that run the same, each of which is looked for among those that were remembered.
	// review: one sign is enough where none speaks against it: an app that takes a kept button away and has an open one look like it in
	// each respect that told the two apart shows no more than it says itself
	class FSameButtons
	{
	public:
		// `InLeft`: their numbers on the screen.
		FSameButtons(Studio::FThings& InThings, std::vector<size_t> InLeft)
			: Things(InThings), Left(std::move(InLeft))
		{
		}
		FSameButtons(const FSameButtons&) = delete;
		FSameButtons& operator=(const FSameButtons&) = delete;
		FSameButtons(FSameButtons&&) = delete;
		FSameButtons& operator=(FSameButtons&&) = delete;
		~FSameButtons() = default;

		// Gives each its key, as NameButtons says. What is in doubt then, if anything.
		std::optional<Studio::FDoubt> Name(const FTold& There, const FTold& Gone, bool bDecided)
		{
			FTold Were = There;
			FindEach(Were, true);
			const bool bLongGone = Were.empty();
			if (bLongGone)
			{
				Were = Gone;
				FindEach(Were, There.empty()); // beside others one more may as well be new
			}
			if (Left.empty())
			{
				return std::nullopt;
			}
			const std::string& Runs = Things.at(Left.front()).Runs;
			if (Were.empty() || bDecided)
			{
				size_t Number = 1;
				for (const size_t At : Left)
				{
					Things.at(At).Key = FreshKey(Runs, There, Gone, Number);
				}
				return std::nullopt;
			}
			Studio::FDoubt Out{.Key = Runs + "#?", .Were = {}, .Are = Left.size(), .bLongGone = bLongGone};
			for (const auto& [Key, Telling] : Were)
			{
				Out.Were.insert(Key);
			}
			for (const size_t At : Left)
			{
				Things.at(At).Key = Out.Key;
			}
			return Out;
		}

	private:
		Studio::FThings& Things;
		std::vector<size_t> Left; // those not found yet

		// The first key from this number on that no other has; the number after it is the next to be tried.
		static std::string FreshKey(const std::string& Runs, const FTold& There, const FTold& Gone, size_t& Number)
		{
			std::string Out;
			do
			{
				Out = Number == 1 ? Runs : Runs + "#" + std::to_string(Number);
				++Number;
			} while (There.contains(Out) || Gone.contains(Out));
			return Out;
		}

		// Takes out of `Were`, and of those that are left here, all that are the same for sure. `bByRest`: also where one of each is left.
		void FindEach(FTold& Were, bool bByRest)
		{
			FindAlike(Were);
			while (FindBySign(Were, 1)) // a name that lasts counts more than all else
			{
			}
			while (FindBySign(Were, std::tuple_size_v<FTelling>))
			{
			}
			if (bByRest && Were.size() == 1 && Left.size() == 1)
			{
				Take(Were, Were.begin()->first, Left.front());
			}
		}

		void Take(FTold& Were, const std::string& Key, size_t Button)
		{
			Things.at(Button).Key = Key;
			std::erase(Left, Button);
			Were.erase(std::string(Key));
		}

		// Those alike in every respect go by their order, where there are as many as there were.
		void FindAlike(FTold& Were)
		{
			std::map<FTelling, std::vector<std::string>> Keys;
			std::map<FTelling, std::vector<size_t>> Buttons;
			for (const auto& [Key, Telling] : Were)
			{
				Keys[Telling].push_back(Key);
			}
			for (const size_t At : Left)
			{
				Buttons[Things.at(At).Telling].push_back(At);
			}
			for (auto& [Telling, Same] : Keys)
			{
				const auto Found = Buttons.find(Telling);
				if (Found == Buttons.end() || Found->second.size() != Same.size())
				{
					continue;
				}
				// As they were given: the tenth after the ninth.
				// untested: only ten buttons that are alike in all would show the second half of it
				std::ranges::stable_sort(Same, [](const std::string& One, const std::string& Other)
				{ return One.size() == Other.size() ? One < Other : One.size() < Other.size(); });
				for (size_t Turn = 0; Turn < Same.size(); ++Turn)
				{
					Take(Were, Same.at(Turn), Found->second.at(Turn));
				}
			}
		}

		// Those of which something speaks that one alone said and one alone says, and nothing of any other. `Respects`: how many of
		// them are asked. Whether there was one: without it something else may tell apart those that are left.
		bool FindBySign(FTold& Were, size_t Respects)
		{
			std::map<std::string, std::set<size_t>> Found; // which may be it, by the key
			std::map<size_t, std::set<std::string>> MayBe; // and which it may be, by the button
			for (size_t Respect = 0; Respect < Respects; ++Respect)
			{
				std::map<std::string, std::vector<std::string>> Said;
				std::map<std::string, std::vector<size_t>> Says;
				for (const auto& [Key, Telling] : Were)
				{
					Said[Telling.at(Respect)].push_back(Key);
				}
				for (const size_t At : Left)
				{
					Says[Things.at(At).Telling.at(Respect)].push_back(At);
				}
				for (const auto& [What, Keys] : Said)
				{
					const auto Now = Says.find(What);
					if (!What.empty() && Keys.size() == 1 && Now != Says.end() && Now->second.size() == 1)
					{
						Found[Keys.front()].insert(Now->second.front());
						MayBe[Now->second.front()].insert(Keys.front());
					}
				}
			}
			bool bAny = false;
			for (const auto& [Key, Buttons] : Found)
			{
				if (Buttons.size() == 1 && MayBe.at(*Buttons.begin()).size() == 1)
				{
					Take(Were, Key, *Buttons.begin());
					bAny = true;
				}
			}
			return bAny;
		}
	};

	FTold ThoseOf(const Studio::FKnownButtons& Buttons, const std::string& Runs)
	{
		const auto Found = Buttons.find(Runs);
		return Found == Buttons.end() ? FTold() : Found->second;
	}
} // namespace

std::vector<Studio::FDoubt> Studio::NameButtons(FThings& Things, const FKnownButtons& There, const FKnownButtons& Gone, bool bDecided)
{
	std::map<std::string, std::vector<size_t>> Same;
	for (size_t At = 0; At < Things.size(); ++At)
	{
		if (!Things.at(At).Runs.empty())
		{
			Same[Things.at(At).Runs].push_back(At);
		}
	}
	std::vector<FDoubt> Out;
	for (const auto& [Runs, Buttons] : Same)
	{
		if (std::optional<FDoubt> Doubt = FSameButtons(Things, Buttons).Name(ThoseOf(There, Runs), ThoseOf(Gone, Runs), bDecided))
		{
			Out.push_back(*std::move(Doubt));
		}
	}
	return Out;
}

Studio::FKnownButtons Studio::ButtonsOn(const FThings& Things)
{
	FKnownButtons Out;
	for (const FThing& Thing : Things)
	{
		if (!Thing.Runs.empty())
		{
			Out[Thing.Runs].insert_or_assign(Thing.Key, Thing.Telling);
		}
	}
	return Out;
}

Studio::FKnownButtons Studio::ButtonsWhere(const FKnownButtons& Buttons, const std::function<bool(const std::string& Key)>& IsMeant)
{
	FKnownButtons Out;
	for (const auto& [Runs, Same] : Buttons)
	{
		for (const auto& [Key, Telling] : Same)
		{
			if (IsMeant(Key))
			{
				Out[Runs].emplace(Key, Telling);
			}
		}
	}
	return Out;
}

void Studio::AddButtons(FKnownButtons& To, const FKnownButtons& More)
{
	for (const auto& [Runs, Buttons] : More)
	{
		To[Runs].insert(Buttons.begin(), Buttons.end());
	}
}
