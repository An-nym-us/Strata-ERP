// Which view a screen of a model is, and what of it a person gets.
#pragma once

#include "views/InheritedViews.h"

#include <pugixml.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	struct FEnv;
	struct FModelClass;

	// A view of a model with every change made to it, before anything is taken out of it for a user.
	struct FFoundView
	{
		FFoundView() = default;
		FFoundView(const FFoundView&) = delete;
		FFoundView& operator=(const FFoundView&) = delete;
		FFoundView(FFoundView&&) = delete;
		FFoundView& operator=(FFoundView&&) = delete;
		~FFoundView() = default;

		pugi::xml_document Document{};
		std::vector<FLeftOutChange> LeftOut{};
		int64_t Id = 0; // 0: made from the model's fields, as nobody wrote one
		std::string Type{};
	};

	// Puts the view asked for, by its id or else the first of its type, into `Found`. The views themselves are the
	// administrators' to change, so they are read as the system, `Env` (as Odoo reads them): who may have one is for the
	// caller to ask.
	void FindView(const Strata::FEnv& Env, const FModelClass* Model, int64_t ViewId, std::string_view AskedType, FFoundView& Found, const FCombineAsked& Asked = {});
	// What the user of `Reader` is sent of a view found, in their language; what is not there for them is taken out of it, and
	// a form gets its smart buttons (LinkedButtons.h), whose actions `System` reads.
	std::string ArchFor(FEnv* Reader, const Strata::FEnv& System, const FFoundView& Found, const FModelClass* Model);
	// What was changed on the screen itself of the view `Root`, or, where that holds none, of the screen of this kind made from
	// the fields: one view, or none. `bArchived`: one that is switched off as well.
	FRecordset OwnChangesTo(const Strata::FEnv& Env, const FRecordset& Root, const FViewKind& Kind, bool bArchived = false);

} // namespace Strata::Core
