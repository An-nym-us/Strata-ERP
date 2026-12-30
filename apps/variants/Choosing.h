// What can be chosen of a product with choices, worked out without a database: which values go together, what is still possible
// once something is chosen above, and what takes the place of a value that is not any more.
//
// The attributes stand in an order. The first is free, and each further one is judged by what is chosen above it, never by what
// stands below. A value is possible only when a whole combination can still be made with it: so nobody reaches a dead end.
#pragma once

#include <Strata/Abi.h>

#include <array>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Variants
{
	inline constexpr size_t MostAttributes = 8, MostValues = 60; // of one product; one value is one bit of 64
	// Values looked at to find a whole combination: for one search, and for all of an answer. Nobody waits longer for a screen.
	inline constexpr int64_t MostSteps = 10000, MostAnswerSteps = 100000;

	// For each attribute the values of it that are meant, one bit for each.
	using FReach = std::array<uint64_t, MostAttributes>;
	// A whole combination: the place of the value chosen of each attribute.
	using FPicked = std::array<uint8_t, MostAttributes>;

	// One value of a product's attribute. A value that is not offered is known, and never possible.
	struct FOption
	{
		st_id Id = 0;
		std::string Name{}, Color{}, SecondColor{};
		double Extra = 0;
		bool bOffered = true;
		FReach GoesWith{}; // worked out by FChoosing
	};
	// An attribute with its values, in the order they are asked and shown in.
	struct FQuestion
	{
		st_id Id = 0;
		std::string Name{}, Shown{};
		std::vector<FOption> Options{};
	};
	// A value by where it stands.
	struct FPlace
	{
		size_t Question = 0, Option = 0;
	};
	// What a search for a whole combination came to: one, that there is none, or nothing before its steps ran out.
	struct FFound
	{
		std::optional<FPicked> Whole{};
		bool bGaveUp = false;
	};
	// What is said of a value: whether it can be had at all, whether it can be now, and why not.
	struct FJudged
	{
		bool bThere = false, bPossible = false;
		std::string Why{};
		FFound Now{}; // a whole combination with it and what is chosen above
	};
	// What can be chosen now. Something is chosen of every attribute, unless nothing at all can be had.
	struct FChoices
	{
		std::vector<std::vector<FJudged>> Judged{}; // of each attribute, each value
		std::vector<FPlace> Chosen{};
		std::vector<std::string> Changes{}; // sentences on what was asked for and is not possible
	};

	class FChoosing
	{
	public:
		// `Apart`: pairs of values that do not go together; it does not matter which of the two was said to exclude the other.
		// More attributes or values than a product may have are refused.
		FChoosing(std::vector<FQuestion> InQuestions, const std::vector<std::pair<st_id, st_id>>& Apart);

		// One whole combination that is not offered.
		void Bar(const std::vector<st_id>& Values);
		// From now on these whole combinations alone are possible, those barred before left out.
		void AllowOnly(const std::vector<std::vector<st_id>>& Combinations);

		// Refuses choices nobody could use: an attribute with nothing offered, no combination at all, or so many exclusions
		// that finding out whether each value can be had by itself takes more than MostSteps. Values chosen together may still
		// take more, as there are too many of those to try them all: Choose then says that it could not work it out.
		void RequireUsable() const;
		// Refuses values that are no whole combination of these, and says what is wrong.
		void RequireWhole(const std::vector<st_id>& Values) const;
		// What can be chosen when these are wanted. A value unknown here, and a second one of an attribute, is passed over.
		// A value whose search ran out of steps is not possible and says so; something of every attribute is chosen all the same.
		FChoices Choose(const std::vector<st_id>& Wanted) const;

		const std::vector<FQuestion>& Questions() const
		{
			return Asked;
		}
		const FOption& At(const FPlace& Place) const
		{
			return Asked[Place.Question].Options[Place.Option];
		}
		// Where a value stands; nothing for one that is not among these.
		std::optional<FPlace> PlaceOf(st_id Value) const;
		// Where these values stand, in the order their attributes are asked in, however they are given: they answer the first
		// questions, one each. Nothing when one is not among these values, two are of one attribute, or a question before
		// one of them has no answer.
		std::optional<std::vector<FPlace>> FirstAnswers(const std::vector<st_id>& Values) const;

	private:
		std::optional<FReach> OpenAfter(const FReach& Open, const FPlace& Place) const;
		std::optional<FPicked> WholeOf(const std::vector<st_id>& Values) const;
		std::optional<FPlace> BlockerOf(const FPlace& Place, const std::vector<FPlace>& Chosen) const;
		bool Reaches(size_t Question, const FReach& Open, FPicked& Picked, int64_t& Left) const;
		FFound Find(const std::vector<FPlace>& Chosen, int64_t& Left) const;
		std::string WhyNot(const FPlace& Place, const std::vector<FPlace>& Chosen, bool bGaveUp) const;
		std::vector<FJudged> Judge(size_t Question, const std::vector<FPlace>& Chosen, const std::optional<FPicked>& Known, int64_t& Left) const;
		std::string ChangeSaid(const FPlace& Wanted, const FPlace& Taken, const std::vector<FPlace>& Chosen, bool bGaveUp) const;

		std::vector<FQuestion> Asked;
		FReach Offered{};
		std::set<FPicked> Barred{};
		std::optional<std::vector<FPicked>> Only{};
	};
} // namespace Variants
