// Views that inherit from each other: which one stands on its own, and the whole of it with every change made to it.
#pragma once

#include <Strata/BaseModels.h>

#include <string>
#include <string_view>
#include <vector>

namespace pugi
{
	class xml_document;
	class xml_node;
} // namespace pugi

namespace Strata::Core
{

	// What one change of a view is anchored on, as an XPath. An element found by its name or id stays the same when the view
	// changes around it ("named"); one found by its place ("//group[2]") or by other attributes may be another element once
	// some app adds one before it.
	struct FChangeAnchor
	{
		std::string At{};
		std::string Position{};
		bool bNamed = false;
	};
	// The changes a view that changes another makes: its root, or each element of a <data>. None when it cannot be read.
	std::vector<FChangeAnchor> ChangeAnchors(std::string_view Arch);

	// A view names something that is not there: an element of the view it changes, a field or a method of its model. An app
	// or a part of one may be gone, so a change written optional="1", and any of a layer, is then left out.
	struct FMissingPart : FError
	{
		FMissingPart() = delete; // it says what is wrong
		using FError::FError;
		[[nodiscard]] const char* what() const noexcept override;
	};
	// A change that was left out of a view, and why.
	struct FLeftOutChange
	{
		FRecordset View;   // whose change it is
		int64_t Index = 0; // which of its changes, the first being 0; -1: every one, as the view cannot be read or the work is spent before it
		std::string At;    // the element it is written as
		std::string Why;
	};

	// Refuses a view by its name.
	[[noreturn]] void ViewFail(const FRecordset& View, const std::string& Why);
	// The same for one that names what is not there (FMissingPart).
	[[noreturn]] void ViewLacks(const FRecordset& View, const std::string& What);
	// Whether a view is nothing but changes to another.
	bool IsExtension(const FRecordset& View);
	// The view that stands on its own which this one (through others, maybe) changes.
	FRecordset RootOf(FRecordset View);
	// Puts the whole of a view that stands on its own into `Document`: as it is written, or made out of another, and then
	// the changes of every view that inherits from it, lowest priority number first, and after all of those the layers'
	// (ir.ui.view, layer). Gives the changes that were left out because they do not fit: those of layers, and those
	// written optional="1".
	std::vector<FLeftOutChange> CombineView(const Strata::FEnv& Env, const FRecordset& Primary, pugi::xml_document& Document);

} // namespace Strata::Core
