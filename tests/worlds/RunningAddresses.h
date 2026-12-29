// Addresses that run or read something where they are gone to, in every spelling a browser still takes for them: what checks an
// address refuses each. client/tests/running-addresses.js has the same for the client, and asks the browser's own reader there.
#pragma once

#include <Strata/sdk/SdkLetters.h>

#include <array>
#include <string>
#include <string_view>
#include <vector>

// "javascript:x", "JAVASCRIPT:x", "java\tscript:x" ... and the same of data, vbscript, blob and file.
inline std::vector<std::string> RunningAddresses()
{
	constexpr std::array<std::string_view, 5> Schemes{{"javascript", "data", "vbscript", "blob", "file"}};
	constexpr std::array<std::string_view, 3> Skipped{{"\t", "\n", "\r"}};                 // a browser leaves them out wherever they stand
	constexpr std::array<std::string_view, 5> Before{{" ", "   ", "\x01", "\x1f", "\t "}}; // and these before the first letter
	std::vector<std::string> All;
	for (const std::string_view Scheme : Schemes)
	{
		const std::string Word(Scheme);
		const std::string Large = Strata::Ascii::Upper(Scheme);
		const std::string Rest = ":alert(1)";
		std::string Mixed = Large; // every second letter a small one
		for (size_t At = 1; At < Word.size(); At += 2)
		{
			Mixed.at(At) = Word.at(At);
		}
		for (const std::string& Spelt : {Word, Large, Mixed})
		{
			All.push_back(Spelt + Rest);
		}
		for (const std::string_view Sign : Skipped)
		{
			All.push_back(Word.substr(0, 2).append(Sign).append(Word.substr(2)).append(Rest));
			All.push_back(std::string(Word).append(Sign).append(Rest));
			All.push_back(std::string(Sign).append(Word).append(Rest));
		}
		for (const std::string_view Sign : Before)
		{
			All.push_back(std::string(Sign).append(Word).append(Rest));
		}
	}
	return All;
}

// The first of them that is not refused, or nothing: `StatusOf` gives the server's answer to one.
template <typename AskType>
std::string RunningAddressTaken(const AskType& StatusOf)
{
	for (const std::string& Address : RunningAddresses())
	{
		if (StatusOf(Address) != 422)
		{
			return Address;
		}
	}
	return {};
}
