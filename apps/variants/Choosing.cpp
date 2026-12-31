// Working out what can be chosen of a product (Choosing.h).
#include "Choosing.h"

#include <Strata/Sdk.h>

#include <algorithm>
#include <bit>

#define LOCTEXT_NAMESPACE "Variants"

using namespace Strata;

namespace
{
	constexpr uint64_t BitOf(size_t Option)
	{
		return uint64_t{1} << Option;
	}
	// Every value of an attribute that has so many of them, up to 60.
	constexpr uint64_t FirstBits(size_t Count)
	{
		return BitOf(Count) - 1;
	}
} // namespace

namespace Variants
{
	FChoosing::FChoosing(std::vector<FQuestion> InQuestions, const std::vector<std::pair<st_id, st_id>>& Apart)
		: Asked(std::move(InQuestions))
	{
		if (Asked.size() > MostAttributes)
		{
			throw FUserError(FLocText::Format(LOCTEXT("ManyAttributes", "A product has {0} kinds of choices at the most, such as color and size."), MostAttributes));
		}
		FReach Every{};
		for (size_t Question = 0; Question < Asked.size(); ++Question)
		{
			if (Asked[Question].Options.size() > MostValues)
			{
				throw FUserError(FLocText::Format(LOCTEXT("ManyValues", "A product has {0} values of \"{1}\" at the most."), MostValues, Asked[Question].Name));
			}
			Every[Question] = FirstBits(Asked[Question].Options.size());
		}
		for (size_t Question = 0; Question < Asked.size(); ++Question)
		{
			for (size_t Option = 0; Option < Asked[Question].Options.size(); ++Option)
			{
				FOption& One = Asked[Question].Options[Option];
				One.GoesWith = Every;
				One.GoesWith[Question] = BitOf(Option); // of its own attribute it is the only one
				Offered[Question] |= One.bOffered ? BitOf(Option) : 0;
			}
		}
		for (const auto& [Left, Right] : Apart)
		{
			const std::optional<FPlace> One = PlaceOf(Left), Other = PlaceOf(Right);
			if (One && Other)
			{
				Asked[One->Question].Options[One->Option].GoesWith[Other->Question] &= ~BitOf(Other->Option);
				Asked[Other->Question].Options[Other->Option].GoesWith[One->Question] &= ~BitOf(One->Option);
			}
		}
	}

	std::optional<FPlace> FChoosing::PlaceOf(st_id Value) const
	{
		for (size_t Question = 0; Question < Asked.size(); ++Question)
		{
			const std::vector<FOption>& Options = Asked[Question].Options;
			const auto Found = std::ranges::find(Options, Value, &FOption::Id);
			if (Found != Options.end())
			{
				return FPlace{Question, static_cast<size_t>(Found - Options.begin())};
			}
		}
		return std::nullopt;
	}

	std::optional<std::vector<FPlace>> FChoosing::FirstAnswers(const std::vector<st_id>& Values) const
	{
		std::vector<FPlace> Out(Values.size());
		std::set<size_t> Answered;
		for (const st_id Value : Values)
		{
			const std::optional<FPlace> Place = PlaceOf(Value);
			// As many different questions as there are values, each of them among the first so many: none is left out.
			if (!Place || Place->Question >= Out.size() || !Answered.insert(Place->Question).second)
			{
				return std::nullopt;
			}
			Out[Place->Question] = *Place;
		}
		return Out;
	}

	// What is still open once this value is chosen; nothing when an attribute is left with none.
	std::optional<FReach> FChoosing::OpenAfter(const FReach& Open, const FPlace& Place) const
	{
		FReach Out = Open;
		for (size_t Question = 0; Question < Asked.size(); ++Question)
		{
			Out[Question] &= At(Place).GoesWith[Question];
			if (Out[Question] == 0)
			{
				return std::nullopt;
			}
		}
		return Out;
	}

	// The values as one combination; nothing unless there is exactly one of each attribute.
	std::optional<FPicked> FChoosing::WholeOf(const std::vector<st_id>& Values) const
	{
		const std::optional<std::vector<FPlace>> Places = FirstAnswers(Values);
		if (!Places || Places->size() != Asked.size()) // untested: the values of a combination that was made stay with its family, one of each attribute
		{
			return std::nullopt;
		}
		FPicked Out{};
		for (const FPlace& Place : *Places)
		{
			Out[Place.Question] = static_cast<uint8_t>(Place.Option);
		}
		return Out;
	}

	void FChoosing::Bar(const std::vector<st_id>& Values)
	{
		if (const std::optional<FPicked> Whole = WholeOf(Values))
		{
			Barred.insert(*Whole);
		}
	}

	void FChoosing::AllowOnly(const std::vector<std::vector<st_id>>& Combinations)
	{
		std::vector<FPicked> Allowed;
		for (const std::vector<st_id>& Values : Combinations)
		{
			const std::optional<FPicked> Whole = WholeOf(Values);
			std::optional<FReach> Open = Offered;
			for (size_t Question = 0; Whole && Open && Question < Asked.size(); ++Question)
			{
				Open = OpenAfter(*Open, {Question, (*Whole)[Question]});
			}
			if (Whole && Open && !Barred.contains(*Whole))
			{
				Allowed.push_back(*Whole);
			}
		}
		Only = std::move(Allowed);
	}

	// Whether a whole combination can be made of what is open, from this attribute on. It takes the first value that leaves
	// something of every attribute and goes on; it calls itself once for each attribute, eight times at the most.
	// `Left`: the steps it may still take; below nothing once they ran out, and then the answer is no whatever is there.
	bool FChoosing::Reaches(size_t Question, const FReach& Open, FPicked& Picked, int64_t& Left) const
	{
		if (Question == Asked.size())
		{
			return !Barred.contains(Picked);
		}
		for (size_t Option = 0; Option < Asked[Question].Options.size(); ++Option)
		{
			if ((Open[Question] & BitOf(Option)) == 0)
			{
				continue;
			}
			if (Left <= 0)
			{
				Left = -1;
				return false;
			}
			Left -= 1;
			Picked[Question] = static_cast<uint8_t>(Option);
			const std::optional<FReach> Next = OpenAfter(Open, {Question, Option});
			if (Next && Reaches(Question + 1, *Next, Picked, Left))
			{
				return true;
			}
		}
		return false;
	}

	// Looks for a whole combination with these, for as many steps as one search may take of those that are left.
	FFound FChoosing::Find(const std::vector<FPlace>& Chosen, int64_t& Left) const
	{
		if (Only)
		{
			const auto Found = std::ranges::find_if(*Only, [&](const FPicked& One)
			{ return std::ranges::all_of(Chosen, [&](const FPlace& Place) noexcept
			  { return One[Place.Question] == Place.Option; }); });
			return {Found == Only->end() ? std::nullopt : std::optional<FPicked>(*Found), false};
		}
		std::optional<FReach> Open = Offered;
		for (const FPlace& Place : Chosen)
		{
			Open = Open ? OpenAfter(*Open, Place) : std::nullopt;
		}
		if (!Open)
		{
			return {};
		}
		const int64_t Allowed = std::min(Left, MostSteps);
		int64_t Mine = Allowed;
		FPicked Picked{};
		const bool bWhole = Reaches(0, *Open, Picked, Mine);
		Left -= Allowed - Mine;
		return {bWhole ? std::optional<FPicked>(Picked) : std::nullopt, Mine < 0};
	}

	// The value chosen above that this one does not go with, if it is one alone that forbids it.
	std::optional<FPlace> FChoosing::BlockerOf(const FPlace& Place, const std::vector<FPlace>& Chosen) const
	{
		const auto Found = std::ranges::find_if(Chosen, [&](const FPlace& Above) noexcept
		{ return (At(Above).GoesWith[Place.Question] & BitOf(Place.Option)) == 0; });
		return Found == Chosen.end() ? std::nullopt : std::optional<FPlace>(*Found);
	}

	// Why a value cannot be had with what is chosen above; `bGaveUp`: nobody knows, as looking for it took too long.
	std::string FChoosing::WhyNot(const FPlace& Place, const std::vector<FPlace>& Chosen, bool bGaveUp) const
	{
		if (const std::optional<FPlace> Blocker = BlockerOf(Place, Chosen))
		{
			return FLocText::Format(LOCTEXT("NotIn", "not in {0}"), At(*Blocker).Name);
		}
		return (bGaveUp ? LOCTEXT("NotWorkedOut", "could not be worked out with what is chosen above") : LOCTEXT("NotWithAbove", "not with what is chosen above")).ToString();
	}

	// `Known`: a whole combination with everything chosen above. Its value of this attribute is possible without looking for
	// it, so that something is left to choose here even when every other search runs out of steps.
	std::vector<FJudged> FChoosing::Judge(size_t Question, const std::vector<FPlace>& Chosen, const std::optional<FPicked>& Known, int64_t& Left) const
	{
		std::vector<FJudged> Out;
		for (size_t Option = 0; Option < Asked[Question].Options.size(); ++Option)
		{
			const FPlace Place{Question, Option};
			std::vector<FPlace> With = Chosen;
			With.push_back(Place);
			FJudged One;
			One.Now = Known && (*Known)[Question] == Option ? FFound{Known, false} : Find(With, Left);
			One.bPossible = One.Now.Whole.has_value();
			const FFound Alone = One.bPossible ? One.Now : Find({Place}, Left); // untested (always "Find({Place}, Left)"): what is possible now is possible alone; only faster
			One.bThere = Alone.Whole || Alone.bGaveUp;
			if (One.bThere && !One.bPossible)
			{
				One.Why = WhyNot(Place, Chosen, One.Now.bGaveUp);
			}
			Out.push_back(std::move(One));
		}
		return Out;
	}

	// "Size L is not made in Red. Size M is chosen now."
	std::string FChoosing::ChangeSaid(const FPlace& Wanted, const FPlace& Taken, const std::vector<FPlace>& Chosen, bool bGaveUp) const
	{
		const std::string& Question = Asked[Wanted.Question].Name;
		if (const std::optional<FPlace> Blocker = BlockerOf(Wanted, Chosen))
		{
			return FLocText::Format(LOCTEXT("ChangedFor", "{0} {1} is not made in {2}. {0} {3} is chosen now."), Question, At(Wanted).Name, At(*Blocker).Name, At(Taken).Name);
		}
		if (bGaveUp)
		{
			return FLocText::Format(LOCTEXT("ChangedUnknown", "Whether {0} {1} is made with what is chosen above could not be worked out. {0} {2} is chosen now."), Question, At(Wanted).Name, At(Taken).Name);
		}
		return FLocText::Format(LOCTEXT("Changed", "{0} {1} is not made with what is chosen above. {0} {2} is chosen now."), Question, At(Wanted).Name, At(Taken).Name);
	}

	FChoices FChoosing::Choose(const std::vector<st_id>& Wanted) const
	{
		FChoices Out;
		std::optional<FPicked> Known;
		int64_t Left = MostAnswerSteps;
		for (size_t Question = 0; Question < Asked.size(); ++Question)
		{
			std::vector<FJudged> Judged = Judge(Question, Out.Chosen, Known, Left);
			std::optional<FPlace> Meant;
			for (const st_id Value : Wanted)
			{
				const std::optional<FPlace> Place = PlaceOf(Value);
				Meant = !Meant && Place && Place->Question == Question ? Place : Meant;
			}
			const auto First = std::ranges::find_if(Judged, &FJudged::bPossible);
			if (First == Judged.end())
			{
				break; // of the first attribute already, with nothing chosen yet: below it, the combination known has a value
			}
			const bool bKept = Meant && Judged[Meant->Option].bPossible;
			const FPlace Taken = bKept ? *Meant : FPlace{Question, static_cast<size_t>(First - Judged.begin())};
			if (Meant && !bKept && Judged[Meant->Option].bThere) // one nobody can have is not spoken of
			{
				Out.Changes.push_back(ChangeSaid(*Meant, Taken, Out.Chosen, Judged[Meant->Option].Now.bGaveUp));
			}
			Known = Judged[Taken.Option].Now.Whole;
			Out.Chosen.push_back(Taken);
			Out.Judged.push_back(std::move(Judged));
		}
		return Out;
	}

	void FChoosing::RequireUsable() const
	{
		int64_t Left = MostSteps;
		bool bAny = false;
		for (size_t Question = 0; Question < Asked.size(); ++Question)
		{
			if (Offered[Question] == 0)
			{
				throw FUserError(FLocText::Format(LOCTEXT("NothingOffered", "At least one value of \"{0}\" has to be offered."), Asked[Question].Name));
			}
			for (size_t Option = 0; Option < Asked[Question].Options.size(); ++Option)
			{
				const FFound Found = Find({FPlace{Question, Option}}, Left);
				bAny = bAny || Found.Whole;
			}
		}
		if (Left < 0)
		{
			throw FUserError(LOCTEXT("TooTangled", "So many values do not go together here that nobody could be told quickly what is left. Take some of these exclusions away, or make two products of this one."));
		}
		if (!bAny)
		{
			throw FUserError(LOCTEXT("NothingGoesTogether", "No combination is left that can be chosen. Take an exclusion away."));
		}
	}

	void FChoosing::RequireWhole(const std::vector<st_id>& Values) const
	{
		std::vector<FPlace> Chosen;
		for (const st_id Value : Values)
		{
			const std::optional<FPlace> Place = PlaceOf(Value);
			if (!Place)
			{
				throw FUserError(LOCTEXT("NoSuchValue", "This product does not have one of the values chosen."));
			}
			if (std::ranges::any_of(Chosen, [&](const FPlace& One) noexcept
			{ return One.Question == Place->Question; }))
			{
				throw FUserError(FLocText::Format(LOCTEXT("TwoValues", "Choose one value of \"{0}\", not two."), Asked[Place->Question].Name));
			}
			if (!At(*Place).bOffered)
			{
				throw FUserError(FLocText::Format(LOCTEXT("ValueNotOffered", "{0} {1} is not offered any more."), Asked[Place->Question].Name, At(*Place).Name));
			}
			if (const std::optional<FPlace> Blocker = BlockerOf(*Place, Chosen))
			{
				throw FUserError(FLocText::Format(LOCTEXT("NotTogether", "{0} {1} is not made in {2}."), Asked[Place->Question].Name, At(*Place).Name, At(*Blocker).Name));
			}
			Chosen.push_back(*Place);
		}
		for (size_t Question = 0; Question < Asked.size(); ++Question)
		{
			if (std::ranges::none_of(Chosen, [&](const FPlace& One) noexcept
			{ return One.Question == Question; }))
			{
				throw FUserError(FLocText::Format(LOCTEXT("ValueMissing", "Choose a value of \"{0}\" too."), Asked[Question].Name));
			}
		}
		if (const std::optional<FPicked> Whole = WholeOf(Values); Whole && Barred.contains(*Whole))
		{
			throw FUserError(LOCTEXT("CombinationNotOffered", "This combination is not offered any more."));
		}
	}
} // namespace Variants

#undef LOCTEXT_NAMESPACE
