// Long answers, written out in pieces: a list of as many records as anybody asks for is read, turned into JSON and put by a
// thousand records at a time, fewer where they hold much text, so that the memory a request takes does not grow with what it
// asks for (376). What was put by
// goes into its place when the answer is made, and is sent from there, a piece at a time.
#pragma once
#include "basics/LongText.h"
#include "server/ServerReply.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Server
{
	class FRequest;

	// How many records are held at once while a long list of them is written.
	inline constexpr size_t RecordsPerPiece = 1000;
	// And how much text of theirs: a piece ends once it holds this much, whatever is to come. One larger record is a piece.
	inline constexpr size_t TextPerPiece = size_t{8} << 20U;

	// The answer this thread is working on, for as long as this lives: the parts of it that are too long to hold. In the JSON of
	// the answer a text that nobody can guess stands for each part.
	class FLongAnswer
	{
	public:
		FLongAnswer() noexcept;
		~FLongAnswer();
		FLongAnswer(const FLongAnswer&) = delete;
		FLongAnswer& operator=(const FLongAnswer&) = delete;
		FLongAnswer(FLongAnswer&&) = delete;
		FLongAnswer& operator=(FLongAnswer&&) = delete;
		// The one of this thread; null where answers are held whole (a background job, an agent's tool).
		static FLongAnswer* Current() noexcept;

		// Begins a part, adds to it, and ends it: what End() gives stands for the part in the answer's JSON. One at a time.
		void Begin();
		void Add(std::string_view Text);
		FJson End();

		// The answer with this JSON text, each part in its place.
		FReply ReplyWith(std::string_view Text);
		// A hash of that answer: the same for the same answer, whatever stands for its parts.
		std::string HashOf(std::string_view Text);
		// Whether something in this JSON text stands for a part.
		[[nodiscard]] bool HoldsParts(std::string_view Text) const noexcept;

	private:
		struct FPart
		{
			uint64_t Begin = 0, End = 0; // in Kept
		};
		// Goes through a JSON text in order: what stands there as it is, and the parts that go in between.
		void Walk(std::string_view Text, const std::function<void(std::string_view)>& Plain, const std::function<void(const FPart&)>& Part) const;
		// A part's text, some of it at a time.
		void ReadPart(const FPart& Part, const std::function<void(const std::string&)>& Take);

		std::string Mark{}; // what begins the text that stands for a part; empty: there is no part yet
		std::vector<FPart> Parts{};
		std::unique_ptr<Core::FLongText> Kept{}; // what was put by, from the first part on
	};

	// Takes the next thing of a list. False: the piece is full, and whoever makes it stops after this one.
	using FTakeOne = std::function<bool(FJson One)>;
	// Makes the things of a list from the place `At` on, `Many` at the most, and answers with the place the next piece begins at.
	using FMakePiece = std::function<size_t(size_t At, size_t Many, const FTakeOne& Take)>;
	// A list of an answer, of `Count` things. More than `PerPiece`, or than a piece holds, are made a piece at a time and put by,
	// each in an environment beside the one of `Beside` (FRequest::WorkBeside), when it is given.
	FJson ListInPieces(FRequest* Beside, size_t Count, size_t PerPiece, const FMakePiece& Make);

	// A value that is one of many in the same answer, put by, so that they are not all held until the last is there.
	FJson PutBy(FJson Value);

	// The answer that is this text: in memory when it is short, else read from it while it is sent.
	FReply ReplyOf(std::shared_ptr<Core::FLongText> Text);
} // namespace Strata::Server
