// The rules a page of an app is sent with (PageRules.h).
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "basics/KeptToTheEnd.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "server/PageRules.h"

#include <Strata/sdk/SdkFixed.h>

#include <algorithm>
#include <array>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Server
{
	namespace
	{
		// One part of a Content-Security-Policy an app may speak of.
		struct FPagePart
		{
			std::string_view Name;
			TFixedList<std::string_view, 2> MayBe; // the sources it may name; 'none' always
			std::string_view Unasked;              // what is said when it does not speak of it; empty: nothing, as default-src holds for it
		};

		// review: this is all an app can open up, for every page a stranger sees. Nothing here lets a script run that is not a
		// file of this server ('unsafe-inline', 'unsafe-eval', a hash, another host), nor anything be sent or loaded elsewhere.
		// Beyond the usual rules it goes in one place: frame-ancestors 'self', this server's own pages around it.
		TListView<const FPagePart> PageParts()
		{
			static constexpr auto Parts = std::to_array<FPagePart>({
				{.Name = "default-src", .MayBe = {"'self'"}, .Unasked = "'self'"},
				{.Name = "script-src", .MayBe = {"'self'"}, .Unasked = ""},
				{.Name = "script-src-elem", .MayBe = {"'self'"}, .Unasked = ""},
				{.Name = "script-src-attr", .MayBe = {}, .Unasked = ""}, // a script written into a page is never one of its files
				{.Name = "worker-src", .MayBe = {"'self'"}, .Unasked = ""},
				{.Name = "style-src", .MayBe = {"'self'", "'unsafe-inline'"}, .Unasked = ""},
				{.Name = "style-src-elem", .MayBe = {"'self'", "'unsafe-inline'"}, .Unasked = ""},
				{.Name = "style-src-attr", .MayBe = {"'unsafe-inline'"}, .Unasked = ""},
				{.Name = "img-src", .MayBe = {"'self'", "data:"}, .Unasked = ""},
				{.Name = "font-src", .MayBe = {"'self'"}, .Unasked = ""},
				{.Name = "media-src", .MayBe = {"'self'"}, .Unasked = ""},
				{.Name = "manifest-src", .MayBe = {"'self'"}, .Unasked = ""},
				{.Name = "connect-src", .MayBe = {"'self'"}, .Unasked = ""},
				{.Name = "frame-src", .MayBe = {"'self'", "blob:"}, .Unasked = ""},
				{.Name = "child-src", .MayBe = {"'self'", "blob:"}, .Unasked = ""},
				{.Name = "object-src", .MayBe = {}, .Unasked = "'none'"},
				{.Name = "base-uri", .MayBe = {}, .Unasked = "'none'"},
				{.Name = "form-action", .MayBe = {"'self'"}, .Unasked = "'self'"},
				{.Name = "frame-ancestors", .MayBe = {"'self'"}, .Unasked = "'none'"},
			});
			return Detail::ListOf(Parts.data(), Parts.size());
		}

		// The words of a text, in small letters.
		std::vector<std::string> WordsOf(std::string_view Text)
		{
			std::string Spaced = Core::Lower(Text);
			std::ranges::replace_if(Spaced, Ascii::IsSpace, ' ');
			return Core::Split(Spaced, ' ');
		}

		// What an app asked for, by the part's name; of a part named twice the first counts, as in a browser.
		std::map<std::string, std::vector<std::string>> PartsAsked(std::string_view Asked)
		{
			std::map<std::string, std::vector<std::string>> Out;
			for (const std::string& One : Core::Split(Asked, ';'))
			{
				std::vector<std::string> Words = WordsOf(One);
				const std::string Name = Words.front(); // Split gives no empty piece
				Words.erase(Words.begin());
				Out.emplace(Name, std::move(Words));
			}
			return Out;
		}

		// The sources of a part that are on its list, as they are sent.
		std::string SourcesTaken(const FPagePart& Part, const std::vector<std::string>& Asked, std::vector<std::string>& NotTaken)
		{
			std::string Out;
			for (const std::string& Source : Asked)
			{
				if (Part.MayBe.contains(Source))
				{
					Out += (Out.empty() ? "" : " ") + Source;
				}
				else if (Source != "'none'")
				{
					NotTaken.push_back(std::string(Part.Name) + " " + Source);
				}
			}
			return Out.empty() ? "'none'" : Out;
		}

		// 'sandbox' as it is sent: it only takes away from a page, and each of its words gives back a little of that, so it may
		// have any of them. What is no such word is left out.
		std::string SandboxTaken(const std::vector<std::string>& Asked, std::vector<std::string>& NotTaken)
		{
			std::string Out = "sandbox";
			for (const std::string& Word : Asked)
			{
				if (Word.starts_with("allow-") && std::ranges::all_of(Word, [](char Letter) noexcept
				{ return (Letter >= 'a' && Letter <= 'z') || Letter == '-'; }))
				{
					Out += " " + Word;
				}
				else
				{
					NotTaken.push_back("sandbox " + Word);
				}
			}
			return Out;
		}

		// Tells whoever runs the server, once, what a page asked for and did not get; so many different ones at the most, as
		// an app might put into its rules what a stranger sent it.
		void SayNotTaken(const std::vector<std::string>& NotTaken)
		{
			static constinit std::mutex Mutex;
			static Core::TKeptToTheEnd<std::set<std::string>> const Kept;
			std::set<std::string>& Said = *Kept; // words, 50 at most
			const std::scoped_lock<std::mutex> Lock(Mutex);
			for (const std::string& One : NotTaken)
			{
				if (Said.size() < 50 && Said.insert(One).second) // untested (without; < as <=): it is for the log
				{
					std::cerr << "strata server: a page of an app asked for what no page here may do: " << Core::CutAtLetter(One, 200) << "\n"; // untested: as above
				}
			}
		}

		// Takes the headers of this name (in small letters) off an answer and gives their values.
		std::vector<std::string> TakeOff(FReply& Reply, std::string_view Name)
		{
			std::vector<std::string> Out;
			std::erase_if(Reply.Headers, [&](const auto& Header)
			{
				const bool bThis = Core::Lower(Header.first) == Name;
				if (bThis)
				{
					Out.push_back(Header.second);
				}
				return bThis;
			});
			return Out;
		}
	} // namespace

	std::string PageRulesFrom(std::string_view Asked, std::vector<std::string>& NotTaken)
	{
		std::map<std::string, std::vector<std::string>> Wanted = PartsAsked(Asked);
		std::string Out;
		for (const FPagePart& Part : PageParts())
		{
			const auto Found = Wanted.find(std::string(Part.Name));
			const std::string Sources = Found == Wanted.end() ? std::string(Part.Unasked) : SourcesTaken(Part, Found->second, NotTaken);
			if (Found != Wanted.end())
			{
				Wanted.erase(Found);
			}
			if (!Sources.empty())
			{
				Out += (Out.empty() ? "" : "; ") + std::string(Part.Name) + " " + Sources;
			}
		}
		if (const auto Sandbox = Wanted.extract("sandbox"))
		{
			Out += "; " + SandboxTaken(Sandbox.mapped(), NotTaken);
		}
		for (const auto& [Name, Sources] : Wanted)
		{
			NotTaken.push_back(Name);
		}
		return Out;
	}

	void RulePage(FReply& Reply)
	{
		const std::vector<std::string> Asked = TakeOff(Reply, "content-security-policy");
		const std::vector<std::string> Frames = TakeOff(Reply, "x-frame-options");
		const std::vector<std::string> Tells = TakeOff(Reply, "referrer-policy");
		bool bInOwnPages = !Asked.empty();
		std::vector<std::string> NotTaken;
		for (const std::string& One : Asked)
		{ // given twice, both hold: a browser does only what each of them allows
			const std::string Rules = PageRulesFrom(One, NotTaken);
			bInOwnPages = bInOwnPages && Strata::HasPart(Rules, "frame-ancestors 'self'");
			Reply.Headers.emplace_back("Content-Security-Policy", Rules);
		}
		SayNotTaken(NotTaken);
		if (Asked.empty())
		{
			Reply.Headers.emplace_back("Content-Security-Policy", UsualPageRules);
		}
		const bool bDenied = std::ranges::any_of(Frames, [](const std::string& One)
		{ return Core::Lower(One) != "sameorigin"; });
		Reply.Headers.emplace_back("X-Frame-Options", bInOwnPages && !bDenied ? "SAMEORIGIN" : "DENY");
		// With "no-referrer" a browser would not say which page a form was sent from, and the form would be refused (HttpEdge.cpp).
		static constexpr auto TellsNobody = FixedSet<std::string_view>({"no-referrer", "same-origin", "strict-origin", "strict-origin-when-cross-origin"});
		const std::string Tell = Tells.empty() ? std::string() : Core::Lower(Tells.back());
		Reply.Headers.emplace_back("Referrer-Policy", TellsNobody.contains(Tell) ? Tell : "same-origin");
	}
} // namespace Strata::Server
