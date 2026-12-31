// What other apps bring to the website, asked for (Part.h) and made ready to be shown: their kinds of pieces, the pieces
// drawn, pages, signs, stylesheet and pictures; and what a visitor sends to one of them. Each app is asked for itself: one
// that fails is undone and logged, and the website goes on with what the others bring. Where two requests got in each other's
// way the server does the whole request again, whatever was made of it here.
#pragma once

#include "BroughtKinds.h"
#include "Messages.h"
#include "Picture.h"
#include "Render.h"

#include <Strata/Sdk.h>

#include <exception>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Website
{
	// Which page is read, and how.
	struct FAsked
	{
		std::string Path;                        // behind "/site/", in the language the pages are written in
		std::string Query;                       // what stands behind the "?", as it was sent
		std::string Language;                    // the one in the address, none for the first
		std::string Read;                        // the one it is read in, "fr"
		bool bForEditor = false;                 // whether somebody arranges it
		bool bForPeople = false;                 // whether somebody who logged in reads it: apps are asked as for an editor, whose rights are no visitor's either, and nothing is marked
		const Studio::FDocument* Kept = nullptr; // the list a browser keeps, where that asks
	};

	// Says in the log what went wrong with an app, about each thing once a minute: a page is asked for often.
	void Report(std::string_view About, std::string_view What);
	// Has an app do something: true when it went well. What it changed is undone where it did not, and the reason logged.
	template <class WorkType>
	bool Tried(const Strata::FEnv& Env, std::string_view About, const WorkType& Work)
	{
		try
		{
			Env.Atomic(Work); // speed: on PostgreSQL two statements for each, a savepoint and its end
			return true;
		}
		catch (const std::exception& Problem)
		{
			Report(About, Problem.what());
			return false;
		}
	}

	// The kinds of pieces there are beside the website's own; what is none of them is logged.
	FBroughtKinds KindsBrought(const Strata::FEnv& Env);
	// The same, asked for when they are needed first: a page without a piece of an app needs none.
	class FKindsAsked
	{
	public:
		explicit FKindsAsked(const Strata::FEnv& WorkEnv)
			: Env(WorkEnv)
		{
		}
		explicit FKindsAsked(const Strata::FEnv&&) = delete; // it would be gone before the kinds are asked for
		FKindsAsked(const FKindsAsked&) = delete;
		FKindsAsked& operator=(const FKindsAsked&) = delete;
		FKindsAsked(FKindsAsked&&) = delete;
		FKindsAsked& operator=(FKindsAsked&&) = delete;
		~FKindsAsked() = default;

		const FBroughtKinds& operator()()
		{
			if (!Kinds)
			{
				Kinds.emplace(KindsBrought(Env));
			}
			return *Kinds;
		}

	private:
		const Strata::FEnv& Env;
		std::optional<FBroughtKinds> Kinds{};
	};
	// The kinds as the editor offers them, each with what it asks for, a new one and ready sections.
	Studio::FDocument KitBrought(const FBroughtKinds& Kinds);

	// The pieces of apps in these sections, in the order they stand there.
	std::vector<const Studio::FDocument*> BroughtIn(const Studio::FDocument& Sections);
	// A piece as it was written, which is what is checked, and in the language it is read in, which is what is drawn.
	struct FBroughtItem
	{
		const Studio::FDocument* Written = nullptr;
		const Studio::FDocument* Read = nullptr;
	};
	// Draws them, each by what its app says of it. `Site`: what every page shares, in the language it is read in. `Private`: the
	// pictures of the page that not everybody is given. FPageTooLong where they alone are longer than a page may be.
	FBroughtDrawn DrawBrought(const Strata::FEnv& Env, const std::vector<FBroughtItem>& Items, const Studio::FDocument& Site, const FBroughtKinds& Kinds, const FAsked& Asked, const FPrivatePictures& Private);

	// A page of an app, as Part.h describes it, or where to go on to from its address.
	struct FBroughtPage
	{
		std::string Onward{}, Title{}, Description{}, Picture{};
		Studio::FDocument Content{};
		bool bUnlisted = false, bPrivate = false;
	};
	// None where no page can stand at that address, whatever an app would say.
	std::optional<FBroughtPage> PageBrought(const Strata::FEnv& Env, const FAsked& Asked, FKindsAsked& Kinds);
	// The addresses of those pages, each once and each one a page can stand at.
	std::vector<std::string> AddressesBrought(const Strata::FEnv& Env);

	std::vector<FHeadingSign> SignsBrought(const Strata::FEnv& Env, const FAsked& Asked);
	// The stylesheets of all apps, joined.
	std::string LookBrought(const Strata::FEnv& Env);
	// No bytes where no app has a picture of that key.
	FPictureFile PictureBrought(const Strata::FEnv& Env, std::string_view Key);

	// A piece as `/site/assets/part` gives it: {"type", "language", "kept"}, sent by a browser. None where there is no piece of
	// that type which may be asked for in this way, and it is not said why.
	std::optional<std::string> DrawFromKept(const Strata::FEnv& Env, const Studio::FDocument& Sent);
	// Gives what somebody sent to the app it is for: {"to": "shop.order", "fields", "kept", "once", "instead", "path", "website"}.
	// "path": the page it was sent from, its language before it; "website" is asked of robots alone.
	FTaken TakeBrought(const Strata::FEnv& Env, const Studio::FDocument& Sent);
} // namespace Website
