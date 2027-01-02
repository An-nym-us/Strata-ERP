// What people change in a screen's XML on the screen itself. The apps' views stay as they are: the changes are kept as one view
// more for each screen, written as any view that inherits (<xpath expr="..." position="after">), and come after all others.
// So an app's update still arrives, taking the changes back is deleting that view, and one that no longer fits after an
// update is left out and told of instead of taking the screen with it (ir.ui.view, layer).
//
// Why the changes are written and not the finished screen, the difference worked out from it: what is kept is what was
// written, each change with the place its author chose. A difference can only guess at places ("the third group"), and those
// are the first an update breaks.
#pragma once

#include "views/InheritedViews.h"
#include "views/OwnText.h"

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace Strata::Core
{

	// A screen of a model: the view with this id, or the first of the type.
	struct FAskedScreen
	{
		int64_t ViewId = 0;
		std::string Type{};
	};
	// Whose changes a screen is wanted with.
	struct FOwnAsked
	{
		bool bOwn = true;                  // false: as the apps have it
		const std::string* Text = nullptr; // these in place of those that are kept; nothing is written
	};
	struct FScreenXml
	{
		int64_t Id = 0; // of the view that stands on its own; 0: made from the fields
		std::string Type{};
		std::string Whole{};              // for who changes it: its elements say for which roles they are and where they were written
		std::string Arch{};               // as the person asking gets the screen
		std::vector<st_id> Views{};       // the views that have a part in it
		std::vector<FViewFault> Faults{}; // the own changes that do not fit, or what is wrong with their text; then nothing else is given
	};

	// The screen of a model for a person who changes it: `Records` are the model's, in their environment. They have to be
	// allowed to read them; whether they may change views is for the caller to ask. A field kept from them is not in it, and
	// changes that name one are told what they would be of a field that does not exist.
	FScreenXml ScreenXmlFor(const FRecordset& Records, const FAskedScreen& Screen, const FOwnAsked& Asked = {});
	// Keeps `Text` as the changes of the screen `Of`, in place of those it has; without any change in it they are taken back.
	// `Views` are ir.ui.view in the environment of who does it. The text was tried before.
	void KeepOwnChanges(const FRecordset& Views, const FViewKind& Kind, const FScreenXml& Of, const std::string& Text);
	// Every screen that is changed so, a line each, for whoever runs the server (strata views): the number to take its changes
	// back by, the model, the kind of view, how many changes, who made the last and when. A person's name is made plain, so
	// that none tells the console of the server what to do.
	std::vector<std::string> ListOwnChanges(const Strata::FEnv& Env);
	// Takes the changes of these screens back (ListOwnChanges' numbers), or, for "all", every one. Gives how many screens are
	// the apps' own again. Refuses a number that is none of them: then nothing is taken back.
	size_t TakeBackOwnChanges(const Strata::FEnv& Env, const std::string& Which);

} // namespace Strata::Core
