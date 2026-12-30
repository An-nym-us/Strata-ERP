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

	struct FEnv;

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

	// Why a view is refused.
	struct FViewProblem : FError
	{
		std::string Why{};   // without the view's name before it
		std::string Marks{}; // of the element that is wrong, where the view is marked (ViewMarks.h)

		FViewProblem() = delete; // it says what is wrong
		explicit FViewProblem(const std::string& Message)
			: FError(Message), Why(Message)
		{
		}
		FViewProblem(const FRecordset& View, std::string InWhy, std::string InMarks);
		[[nodiscard]] const char* what() const noexcept override;
	};
	// A view names something that is not there: an element of the view it changes, a field or a method of its model. An app
	// or a part of one may be gone, so a change written optional="1", and any of a layer, is then left out.
	struct FMissingPart : FViewProblem
	{
		FMissingPart() = delete; // it says what is wrong
		using FViewProblem::FViewProblem;
		[[nodiscard]] const char* what() const noexcept override;
	};
	// A change that was left out of a view, and why.
	struct FLeftOutChange
	{
		FRecordset View;   // whose change it is
		int64_t Index = 0; // which of its changes, the first being 0; -1: every one, as the view cannot be read or the work is spent before it
		std::string At;    // the element it is written as
		std::string Why;
		std::string PlainWhy{}; // the same without the view's name before it
		int OwnLine = 0;        // of the changes being edited, in a view with marks; 0: it is none of theirs
	};

	// The key of the view that holds what people changed in a screen's XML on the screen itself (OwnChanges.h).
	inline constexpr const char* OwnChangesKey = FIrUiView::OwnChangesKey;
	bool IsOwnChanges(const FRecordset& View);

	// Refuses a view by its name. `Marks`: those of the element that is wrong (MarksOf).
	[[noreturn]] void ViewFail(const FRecordset& View, const std::string& Why, const std::string& Marks = {});
	// The same for one that names what is not there (FMissingPart).
	[[noreturn]] void ViewLacks(const FRecordset& View, const std::string& What, const std::string& Marks = {});
	// Whether a view is nothing but changes to another.
	bool IsExtension(const FRecordset& View);
	// The view that stands on its own which this one (through others, maybe) changes.
	FRecordset RootOf(FRecordset View);
	// What a view is of, and which kind it is.
	struct FViewKind
	{
		std::string Model{}, Type{};
	};
	FViewKind KindOf(const FRecordset& Root);
	// How a view is put together when it is not only to be shown.
	struct FCombineAsked
	{
		bool bOwnChanges = true;            // false: as the apps made it, without what was changed on the screen itself
		const std::string* Tried = nullptr; // changes of one's own, in place of those that are kept: they are tried, nothing is written
		bool bMarks = false;                // every element says where it was written (ViewMarks.h)
		FEnv* Asker = nullptr;              // who tries them, which needs the marks: what is kept from them is for these changes as if it were not there
	};

	// Puts the whole of a view that stands on its own into `Document`: as it is written, or made out of another, and then
	// the changes of every view that inherits from it, lowest priority number first, and after all of those the layers'
	// (ir.ui.view, layer), those made on the screen itself last. Gives the changes that were left out because they do not
	// fit: those of layers, and those written optional="1".
	std::vector<FLeftOutChange> CombineView(const Strata::FEnv& Env, const FRecordset& Primary, pugi::xml_document& Document, const FCombineAsked& Asked = {});
	// The same for a screen Strata makes from the fields of a model, as `Arch`: only changes of one's own can be made to it,
	// kept in `Own` (none: it holds no view).
	std::vector<FLeftOutChange> CombineMadeView(const Strata::FEnv& Env, const FViewKind& Kind, const std::string& Arch, const FRecordset& Own, pugi::xml_document& Document, const FCombineAsked& Asked = {});

} // namespace Strata::Core
