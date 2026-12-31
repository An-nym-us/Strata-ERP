// The website's own small words: what it says itself, beside what its editors wrote ("Close", "Send", "There is no page
// here"). A page says them in its own language, whoever reads it; what is said to its editors is in theirs (LOCTEXT).
#pragma once

#include <Strata/Sdk.h>
#include <Strata/sdk/SdkChecks.h>
#include <studio/Documents.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace Website
{
	// Each stands under the same number in every row of the table (OwnWordsTable.cpp).
	enum class EOwnWord : uint8_t
	{
		Close, // a window, or the notice above the page
		Leave,
		OldEnough,
		Menu,
		Yes,
		No,
		Back, // the picture or the step before
		On,   // the next picture
		Compare,
		PlayedBy, // {0}: the website that has the film
		MapBy,
		Days, // below the numbers of a countdown, as the three after it
		Hours,
		Minutes,
		Seconds,
		Copied,
		CopyLink,
		ByEmail,
		Choose,
		OnlyTicked, // when a question is asked. {0}: the earlier one; {1}: an answer to it
		OnlyUnticked,
		OnlyAnswered,
		OnlyUnanswered,
		OnlyIs,
		OnlyNot,
		StepNth,
		Next,
		StepOf,
		NotSent,
		NeedsScript,
		Send,
		NoPage,
		NoPageWords,
		ToFrontPage,
		Unreadable, // what is wrong with an answer. {0}: its question
		AnswerTooLong,
		NoEmail,
		NoPhone,
		NoNumber,
		NoDate,
		NoChoice,
		OtherForm,
		Needed,
		TooLongTogether,
		NoForm,
		Thanks,
		NothingSaid,
		TooMuch,
		NewTab,        // read out behind a link that opens one
		SomeForPeople, // where there is no page: who logs in may find one (ScriptOpening.h)
		LogIn,
		NothingForYou, // {0}: the name of whoever is logged in
		LogInAsOther,
		NotLookedUp,
		Count
	};

	// One language of the table.
	struct FOwnLanguage
	{
		std::string_view Code; // "de", "pt_BR"
		std::array<std::string_view, static_cast<size_t>(EOwnWord::Count)> Words{};
	};
	// Every language the words are brought in, English first.
	Strata::TListView<const FOwnLanguage> OwnLanguages() noexcept;
	// The same for the editor: {"en": ["Close", ...], "de": [...]}.
	Studio::FDocument OwnWordsKnown();

	// The words in one language. What the website says for one itself comes first, by the English word ({"own_words": {"de":
	// {"Send": "Ab damit"}}}): apart from its translated texts, where a menu entry "Menu" of a restaurant would be the same
	// word. A language that is not in the table has them in English.
	class FOwnWords
	{
	public:
		// `Site`: what all pages share; it has to outlive this. `Language`: as Strata says it, "pt_BR" is found under "pt" too.
		FOwnWords(const Studio::FDocument& Site, std::string_view Language);

		std::string TextOf(EOwnWord Word) const;
		// With these in the places of "{0}", "{1}", as FLocText::Format puts them there.
		template <class... ArgumentTypes>
		std::string With(EOwnWord Word, const ArgumentTypes&... Arguments) const
		{
			const std::string Words = TextOf(Word);
			return Strata::FLocText::Format(Strata::FLocText("Website", "", Words.c_str()), Arguments...); // no language has a text without a key, so it stays what it is
		}

	private:
		const Studio::FDocument* Said; // the website's own, or nothing
		const FOwnLanguage* Known;
	};
} // namespace Website
