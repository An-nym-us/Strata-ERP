// Long answers, written out in pieces (LongAnswer.h).
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/Crypto.h"
#include "basics/LongText.h"
#include "basics/Text.h"
#include "basics/WorkMeasure.h"
#include "server/HttpEdge.h"
#include "server/LongAnswer.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace Strata::Server
{
	namespace
	{
		thread_local FLongAnswer* GLongAnswer = nullptr;

		constexpr size_t ReadAtOnce = size_t{1024} * 1024;
		constexpr size_t WorthPuttingBy = size_t{16} * 1024; // as text; as JSON it takes several times as much memory
	} // namespace

	FLongAnswer::FLongAnswer() noexcept
	{
		GLongAnswer = this;
	}

	FLongAnswer::~FLongAnswer()
	{
		GLongAnswer = nullptr;
	}

	FLongAnswer* FLongAnswer::Current() noexcept
	{
		return GLongAnswer;
	}

	void FLongAnswer::Begin()
	{
		if (Mark.empty())
		{                                               // review: a record may hold any text; that none holds this one rests on its being new and random for each answer
			Kept = std::make_unique<Core::FLongText>(); // before the mark, which says that it is there
			Mark = "\"" + Core::Crypto::NewToken() + ":";
		}
		Parts.push_back({.Begin = Kept->Size(), .End = Kept->Size()});
	}

	void FLongAnswer::Add(std::string_view Text)
	{
		Kept->Add(Text);
	}

	FJson FLongAnswer::End()
	{
		Parts.back().End = Kept->Size();
		return Mark.substr(1) + std::to_string(Parts.size() - 1);
	}

	bool FLongAnswer::HoldsParts(std::string_view Text) const noexcept
	{
		return !Mark.empty() && Strata::HasPart(Text, Mark);
	}

	void FLongAnswer::Walk(std::string_view Text, const std::function<void(std::string_view)>& Plain, const std::function<void(const FPart&)>& Part) const
	{
		for (size_t At = 0;;)
		{
			const size_t Found = Mark.empty() ? std::string_view::npos : Text.find(Mark, At);
			Plain(Text.substr(At, Found == std::string_view::npos ? Found : Found - At));
			if (Found == std::string_view::npos)
			{
				return;
			}
			const size_t Number = Found + Mark.size();
			const size_t Closed = Text.find('"', Number);
			Part(Parts.at(NumberCutTo<size_t>(Core::WholeNumber(Text.substr(Number, Closed - Number)).value_or(-1))));
			At = Closed + 1;
		}
	}

	void FLongAnswer::ReadPart(const FPart& Part, const std::function<void(const std::string&)>& Take)
	{
		for (uint64_t At = Part.Begin; At < Part.End;)
		{
			const std::string Some = Kept->Read(At, NumberAs<size_t>(std::min<uint64_t>(ReadAtOnce, Part.End - At)));
			Take(Some);
			At += Some.size();
		}
	}

	FReply FLongAnswer::ReplyWith(std::string_view Text)
	{
		// speed: a long answer is written twice, the parts and then the whole; sent from the parts it would be written once
		const auto Whole = std::make_shared<Core::FLongText>();
		Walk(Text, [&](std::string_view Plain)
		{ Whole->Add(Plain); }, [&](const FPart& Part)
		{ ReadPart(Part, [&](const std::string& Some)
		  { Whole->Add(Some); }); });
		return ReplyOf(Whole);
	}

	std::string FLongAnswer::HashOf(std::string_view Text)
	{
		std::string Framed;
		Walk(Text, [&](std::string_view Plain)
		{ Framed += Plain; }, [&](const FPart& Part)
		{
			std::string Hash;
			ReadPart(Part, [&](const std::string& Some)
			{ Hash = Core::Crypto::Sha256Hex(Hash + Some); });
			Framed += Hash;
		});
		return Core::Crypto::Sha256Hex(Framed);
	}

	namespace
	{
		// About how long a value is as text, without writing it.
		size_t LengthOf(const FJson& Value)
		{
			if (Value.is_string())
			{
				return Value.get_ref<const std::string&>().size();
			}
			size_t Length = 1;
			if (Value.is_structured())
			{
				for (const FJson& One : Value) // no deeper than a document may be (Core::DeepestJson)
				{
					Length += LengthOf(One);
				}
			}
			return Length;
		}

		// Where an answer is held whole (an agent's tool), it is no longer than a piece.
		[[noreturn]] void RefuseSoLong()
		{
			RefuseRequest(413, "this holds more than " + std::to_string(TextPerPiece >> 20U) + " MB of text: ask for fewer records at once, or for fewer of their fields");
		}

		// Between two pieces: an answer nobody waits for any more is not finished, nor one that keeps a change of the apps
		// waiting. It only reads, so it can be asked for again.
		void StopWhenInVain()
		{
			if (HasAskerGone() || IsChangeWaiting())
			{
				throw FProblem(503, "the apps are being changed, for which this long answer was stopped: ask for it again in a moment", "busy");
			}
		}

		// Puts the things of a list by, one after another.
		class FPuttingBy
		{
		public:
			explicit FPuttingBy(FLongAnswer& InLong)
				: Long(&InLong)
			{
				Long->Begin();
			}
			// How long it was as text.
			size_t Add(const FJson& One)
			{
				const std::string Text = JsonText(One);
				Long->Add(bAny ? "," : "[");
				Long->Add(Text);
				bAny = true;
				return Text.size();
			}
			FJson End()
			{
				Long->Add(bAny ? "]" : "[]");
				return Long->End();
			}

		private:
			FLongAnswer* Long;
			bool bAny = false;
		};
	} // namespace

	FJson ListInPieces(FRequest* Beside, size_t Count, size_t PerPiece, const FMakePiece& Make)
	{
		FLongAnswer* const Long = FLongAnswer::Current();
		FJson Held = FJson::array();
		const size_t AnsweredBefore = Core::FWorkMeasure::Answer(); // what is put by is held no more
		size_t At = 0;
		size_t Length = 0;
		if ((Long == nullptr) || Count <= PerPiece)
		{ // as most lists are: all of it in one piece, which needs no putting by
			At = Make(0, Count, [&](FJson One)
			{
				Length += LengthOf(One);
				Held.push_back(std::move(One));
				return Length < TextPerPiece; // untested (< as <=): to the byte
			});
			if (At >= Count)
			{
				return Held;
			}
			if (Long == nullptr)
			{
				RefuseSoLong();
			}
		}
		FPuttingBy Whole(*Long);
		for (const FJson& One : Held)
		{
			Whole.Add(One);
		}
		Core::FWorkMeasure::AnswerIs(AnsweredBefore);
		while (At < Count)
		{
			Length = 0;
			const auto Write = [&]
			{
				At = Make(At, std::min(PerPiece, Count - At), [&](const FJson& One)
				{
					Length += Whole.Add(One);
					return Length < TextPerPiece; // untested (< as <=): to the byte
				});
			};
			if (Beside != nullptr)
			{
				Beside->WorkBeside(Write);
			}
			else
			{
				Write();
			}
			if (At < Count)
			{
				StopWhenInVain();
			}
			Core::FWorkMeasure::AnswerIs(AnsweredBefore);
		}
		Held = Whole.End();
		return Held;
	}

	FJson PutBy(FJson Value)
	{
		FLongAnswer* const Long = FLongAnswer::Current();
		if (Long == nullptr)
		{
			return Value;
		}
		const std::string Text = JsonText(Value);
		if (Text.size() < WorthPuttingBy || Long->HoldsParts(Text)) // what is long in it was put by already
		{
			return Value;
		}
		Long->Begin();
		Long->Add(Text);
		return Long->End();
	}

	FReply ReplyOf(std::shared_ptr<Core::FLongText> Text)
	{
		FReply Out;
		if (Text->IsInMemory())
		{
			Out.Body = Text->Read(0, NumberAs<size_t>(Text->Size()));
			return Out;
		}
		Out.Size = Text->Size();
		Out.Headers = {{"Content-Type", "application/json"}, {"Cache-Control", "no-store"}}; // it holds records: no cache keeps them
		Out.Read = [Kept = std::move(Text)](uint64_t At, size_t Most)
		{ return Kept->Read(At, Most); };
		return Out;
	}
} // namespace Strata::Server
