// The apps' texts in other languages: taken in from .po files, and looked up for the language of the work being done.
#pragma once

#include "basics/FixedLetters.h"

#include <deque>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Strata::Core
{

	// Whether a text names a language: "fr", "fr_BE", "zh_Hans_CN". A request, a job's stored context and a contact all name
	// one as free text, and the system's library reads far more in a name than a language (475): what is none counts as not
	// given, where the context is set (EnvApi.cpp) and where a request says it (ServerRequest.cpp).
	bool IsLanguageName(std::string_view Name);

	inline constexpr size_t LongestLanguageName = 13;
	// The language of the work being done on this thread: the context value "lang" last set.
	using FLanguageName = TFixedLetters<LongestLanguageName>;
	extern thread_local FLanguageName GLang;
	// From now on it is this one; what is no name of a language is none.
	void SetLanguage(std::string_view Name);

	// The texts of every mounted app, a table for each language. Read by many requests while an app is mounted or upgraded.
	class FTranslations
	{
	public:
		FTranslations() = default;
		FTranslations(const FTranslations&) = delete;
		FTranslations& operator=(const FTranslations&) = delete;
		FTranslations(FTranslations&&) = delete;
		FTranslations& operator=(FTranslations&&) = delete;
		~FTranslations() = default;

		// Takes in one language's .po file; a text that is there already is replaced.
		void Add(const std::string& Lang, std::string_view PoText);
		// The text kept for (namespace, key) in a language ("fr_BE" falls back to "fr"), if its source is still `Source`.
		// It stays where it is for as long as the process runs, also when another takes its place: apps hold on to it.
		const std::string* Find(std::string_view Lang, std::string_view Namespace, std::string_view Key, std::string_view Source) const;
		std::vector<std::string> Languages() const;

	private:
		struct FEntry
		{
			std::string Source{};
			const std::string* Text = nullptr; // one of Given
		};
		mutable std::shared_mutex Mutex{};
		std::unordered_map<std::string, std::unordered_map<std::string, FEntry>> Tables{}; // by language, then "Namespace,Key"
		std::deque<std::string> Given{};                                                   // every text there ever was
	};
	FTranslations& Translations(); // those of this process
	const std::string* TextFor(std::string_view Lang, std::string_view Namespace, std::string_view Key, std::string_view Source);
	// One entry of a .po file: its context (the key), the text it translates, and the translation.
	struct FPoEntry
	{
		std::string Context{}, Source{}, Text{};
	};
	// The entries of a .po file, with a text wrapped over several lines put back together.
	std::vector<FPoEntry> ReadPoEntries(std::string_view Bytes);

} // namespace Strata::Core
