// Putting a view together with the views that inherit from it (InheritedViews.h), within the bounds one view has.
#include "Strata/Sdk.h"
#include "Strata/Base.h"
#include "views/ElementSearch.h"
#include "views/InheritedViews.h"
#include "views/ViewChanger.h"
#include "views/ViewChecks.h"
#include "views/WholeXml.h"
#include "views/XmlShape.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Core
{
	const char* FMissingPart::what() const noexcept
	{
		return FError::what();
	}

	namespace
	{
		// A view as it is written, and again with each change made to it (`What` says which), stays inside the bounds
		// XmlShape gives.
		void CheckShape(const FRecordset& View, const pugi::xml_node& Node, const std::string& What)
		{
			const FXmlShape Shape = XmlShape(Node);
			if (!Shape.Repeated.empty())
			{
				ViewFail(View, "its XML is not well-formed: " + Shape.Repeated);
			}
			const std::string Problem = ShapeProblem(Shape, What);
			if (!Problem.empty())
			{
				ViewFail(View, Problem);
			}
		}

		void Parse(const FRecordset& View, pugi::xml_document& Document)
		{
			const std::string Xml(View.Get("arch_db").AsStr());
			// fuzzed: ViewInherit
			const pugi::xml_parse_result Parsed = ReadXml(Document, Xml); // without memory a layer that hides something would be left out as one that is no XML
			if (!Parsed)
			{
				ViewFail(View, std::string("its XML is not well-formed: ") + Parsed.description());
			}
			if (!Document.document_element())
			{
				ViewFail(View, "it has no XML");
			}
			CheckShape(View, Document, "its elements are");
		}

		// The changes a view that changes another holds: the elements in its <data>, or written side by side without one.
		std::vector<pugi::xml_node> ChangesIn(const pugi::xml_document& Specs)
		{
			std::vector<pugi::xml_node> Changes;
			for (const pugi::xml_node& Top : Specs.children())
			{
				if (std::string_view(Top.name()) == "data")
				{
					std::ranges::copy_if(Top.children(), std::back_inserter(Changes), [](const pugi::xml_node& Child)
					{ return Child.type() == pugi::node_element; });
				}
				else if (Top.type() == pugi::node_element)
				{
					Changes.push_back(Top);
				}
			}
			return Changes;
		}

		// One view being put together out of those that have a part in it. `Depth` counts the steps from view to view, which
		// end only where nobody made a circle.
		class FCombining
		{
		public:
			FCombining(const Strata::FEnv& InEnv, pugi::xml_document& InDocument) noexcept
				: Env(InEnv), Document(InDocument), Changer(InDocument)
			{
			}
			FCombining(const FCombining&) = delete;
			FCombining& operator=(const FCombining&) = delete;
			FCombining(FCombining&&) = delete;
			FCombining& operator=(FCombining&&) = delete;
			~FCombining() = default;

			// The whole of a view that stands on its own: the layers come after what every app changes, so nothing an app
			// writes is anchored on what a layer made or took away.
			std::vector<FLeftOutChange> CombineAll(const FRecordset& Primary)
			{
				Combine(Primary, 0);
				const bool bCheck = !Layers.empty() && PassesChecks(); // a view wrong without them is no layer's fault
				for (const FRecordset& Layer : Layers)
				{
					ApplyLayer(Layer, bCheck);
				}
				return std::move(LeftOut);
			}

		private:
			const Strata::FEnv& Env;
			pugi::xml_document& Document;
			FViewChanger Changer;
			FRecordset Standing{}; // the view that stands on its own the changes now made are of
			std::vector<FRecordset> Layers{};
			std::vector<FLeftOutChange> LeftOut{};
			std::string Spent{}; // that the work for the view is spent, and on what; empty until it is

			void Combine(const FRecordset& Primary, int Depth)
			{
				const FRecordset Parent = Primary.Related("inherit_id");
				if (Parent.IsEmpty())
				{
					Parse(Primary, Document);
					RequireOneTop(Primary);
					Standing = Primary;
				}
				else
				{ // a view of its own made out of another: that one in full, then this one's changes
					RefuseCircle(Primary, Depth);
					Combine(RootOf(Parent), Depth + 1);
					Standing = Primary;
					ApplySpecs(Primary);
				}
				ApplyViewsThatChange(Primary, Depth, false);
			}

			void RequireOneTop(const FRecordset& View) const
			{
				const auto Tops = std::ranges::count(Document.children(), pugi::node_element, &pugi::xml_node::type);
				if (Tops != 1)
				{ // only the first would be shown
					ViewFail(View, (Tops != 0) ? "it has several elements side by side at its top; a view is one" : "nothing would be left of the view");
				}
			}

			static void RefuseCircle(const FRecordset& View, int Depth)
			{
				if (Depth > 50)
				{
					ViewFail(View, "views inherit from each other in a circle");
				}
			}

			// Makes changes to the view, or none of them when one fails as `ProblemType` says: the view is then as it was, and
			// why comes back. Work that is spent (FWorkSpent) is no fault of one change, and is thrown on.
			template <typename ProblemType, typename ChangesType>
			std::optional<std::string> Try(const ChangesType& Changes)
			{
				// First: a copy nothing is left for is not made.
				// untested: finding a change's place is counted too, so without this only how soon the work is spent differs
				Changer.CountCopy(Document);
				pugi::xml_document Before;
				Before.reset(Document);
				RequireWholeCopy(Before, Document); // it may be what everybody sees afterwards
				try
				{
					Changes();
					return std::nullopt;
				}
				catch (const FWorkSpent&)
				{
					Document = std::move(Before);
					throw;
				}
				catch (const ProblemType& Problem)
				{
					Document = std::move(Before);
					return std::string(Problem.what());
				}
			}

			// Whether the view, as far as it is put together, names only what is there.
			[[nodiscard]] bool PassesChecks() const
			{
				try
				{
					CheckWhole(Standing, Standing, Document.document_element());
					return true;
				}
				catch (const FError&)
				{
					return false;
				}
			}

			// One change written optional="1": left out when its place, or a field or method it writes of, is not there. What
			// else is wrong with it is as wrong as in any other.
			void ApplyOptional(const FRecordset& View, const pugi::xml_node& Change, int64_t Index)
			{
				const auto Apply = [&](bool bCheck)
				{
					pugi::xml_document Copy; // "$0" is written over while a change is made, and it may be made twice
					Changer.ApplySpec(AppendWholeCopy(Copy, Change), EChangedBy::App);
					if (bCheck)
					{
						Changer.ShapeWithinLimits(); // the checks call themselves once per level
						CheckNothingMissing();
					}
				};
				std::optional<std::string> Why = Try<FMissingPart>([&]
				{ Apply(true); });
				if (Why && !PassesChecks())
				{ // what the view lacked before is not this change's to answer for
					Why = Try<FMissingPart>([&]
					{ Apply(false); });
				}
				if (Why)
				{
					LeftOut.push_back({.View = View, .Index = Index, .At = DescribeElement(Change), .Why = std::move(*Why)});
				}
			}

			void CheckNothingMissing() const
			{
				if (const std::optional<FMissingPart> Missing = WhatIsMissing())
				{
					throw FMissingPart(*Missing);
				}
			}

			// What the view names that is not there. What else is wrong with it is said when the view is saved.
			[[nodiscard]] std::optional<FMissingPart> WhatIsMissing() const
			{
				try
				{
					CheckWhole(Standing, Standing, Document.document_element());
					return std::nullopt;
				}
				catch (const FMissingPart& Missing)
				{
					return Missing;
				}
				catch (const FError&)
				{
					return std::nullopt;
				}
			}

			// The changes of a layer: all of them where they fit, else each that does. None is ever a reason to show no view.
			// Once the work for the view is spent, what is left of the layers is left out, each layer said once.
			void ApplyLayer(const FRecordset& Layer, bool bCheck)
			{
				if (!Spent.empty())
				{
					LeftOut.push_back({.View = Layer, .Index = -1, .At = {}, .Why = Spent});
					return;
				}
				pugi::xml_document Specs;
				try
				{
					Parse(Layer, Specs);
				}
				catch (const FError& Problem)
				{
					LeftOut.push_back({.View = Layer, .Index = -1, .At = {}, .Why = Problem.what()});
					return;
				}
				const std::vector<pugi::xml_node> Changes = ChangesIn(Specs);
				if (Changes.empty()) // untested: only a layer of nothing whose copy of the view is the one too many would be read past its end
				{
					return; // untested: as above
				}
				const auto Fits = [&](const std::vector<pugi::xml_node>& Some)
				{
					return Try<FError>([&]
					{
						pugi::xml_document Copy;
						for (const pugi::xml_node& Change : Some)
						{
							Changer.ApplySpec(AppendWholeCopy(Copy, Change), EChangedBy::Layer);
						}
						CheckShape(Layer, Document, "with its changes, the elements of the view it changes are");
						RequireOneTop(Layer);
						if (bCheck)
						{
							CheckWhole(Layer, Standing, Document.document_element());
						}
					});
				};
				size_t At = 0;
				try
				{
					for (const bool bEach = Fits(Changes).has_value(); bEach && At < Changes.size(); ++At)
					{
						if (std::optional<std::string> Why = Fits({Changes.at(At)}))
						{
							LeftOut.push_back({.View = Layer, .Index = NumberAs<int64_t>(At), .At = DescribeElement(Changes.at(At)), .Why = std::move(*Why)});
						}
					}
				}
				catch (const FWorkSpent& Problem)
				{
					Spent = Problem.what();
					LeftOut.push_back({.View = Layer, .Index = NumberAs<int64_t>(At), .At = DescribeElement(Changes.at(At)), .Why = "this change and those after it: " + Spent});
				}
			}

			// Applies the changes one inheriting view of an app holds.
			void ApplySpecs(const FRecordset& View)
			{
				pugi::xml_document Specs;
				Parse(View, Specs);
				try
				{
					const std::vector<pugi::xml_node> Changes = ChangesIn(Specs);
					for (size_t At = 0; At < Changes.size(); ++At)
					{
						if (IsOptional(Changes.at(At)))
						{
							ApplyOptional(View, Changes.at(At), NumberAs<int64_t>(At));
						}
						else
						{
							Changer.ApplySpec(Changes.at(At), EChangedBy::App);
						}
					}
				}
				catch (const FError& Problem)
				{
					ViewFail(View, Problem.what());
				}
				CheckShape(View, Document, "with its changes, the elements of the view it changes are");
			}

			// The views that change `View`, lowest priority number first, each followed by those that change it. A layer, and
			// what changes one, waits until all others are done.
			void ApplyViewsThatChange(const FRecordset& View, int Depth, bool bOfLayer)
			{
				RefuseCircle(View, Depth);
				const FRecordset Children = Base::Search(Env["ir.ui.view"], FDomain{{.Field = "inherit_id", .OperatorCode = ST_EQ, .Value = FValue::Ref(View.Id())}, {.Field = "active", .OperatorCode = ST_EQ, .Value = true}}.OrderBy("priority, id") /* not with active_test=false either (S24) */);
				for (uint32_t Index = 0; Index < Children.Num(); ++Index)
				{
					const FRecordset Child = Children[Index];
					if (IsExtension(Child) && !Child.Get("arch_db").IsNull() && !Child.Get("arch_db").AsStr().empty())
					{
						const bool bLayer = bOfLayer || Child.Get("layer").AsBool();
						bLayer ? Layers.push_back(Child) : ApplySpecs(Child);
						ApplyViewsThatChange(Child, Depth + 1, bLayer);
					}
				}
			}
		};

	} // namespace

	void ViewFail(const FRecordset& View, const std::string& Why)
	{
		throw FError("view '" + std::string(View.Get("name").AsStr()) + "': " + Why);
	}

	void ViewLacks(const FRecordset& View, const std::string& What)
	{
		throw FMissingPart("view '" + std::string(View.Get("name").AsStr()) + "': " + What);
	}

	bool IsExtension(const FRecordset& View)
	{
		const FValue Mode = View.Get("mode");
		return Mode.IsNull() || Mode.AsStr().empty() ? !View.Get("inherit_id").IsNull() : Mode.AsStr() == "extension";
	}

	FRecordset RootOf(FRecordset View)
	{
		for (int Depth = 0; IsExtension(View); ++Depth)
		{
			const FRecordset Parent = View.Related("inherit_id");
			if (Parent.IsEmpty() || Depth > 50)
			{
				ViewFail(View, Parent.IsEmpty() ? "it is an extension, but of no view" : "views inherit from each other in a circle");
			}
			View = Parent;
		}
		return View;
	}

	std::vector<FLeftOutChange> CombineView(const Strata::FEnv& Env, const FRecordset& Primary, pugi::xml_document& Document)
	{
		return FCombining(Env, Document).CombineAll(Primary);
	}

	namespace
	{

		// Whether an XPath picks an element by its place: "[2]".
		bool HasPlace(std::string_view At)
		{
			for (size_t Open = At.find('['); Open != std::string_view::npos; Open = At.find('[', Open + 1))
			{
				size_t End = Open + 1;
				while (End < At.size() && (std::isdigit(NumberCutTo<unsigned char>(At.at(End))) != 0))
				{
					++End;
				}
				if (End > Open + 1 && End < At.size() && At.at(End) == ']')
				{
					return true;
				}
			}
			return false;
		}

		// A change written as the element itself names it by every attribute but its position (FindElement).
		FChangeAnchor AnchorOf(const pugi::xml_node& Change)
		{
			FChangeAnchor Anchor;
			Anchor.At = Change.attribute("expr").value();
			if (std::string_view(Change.name()) != "xpath")
			{
				Anchor.At = std::string("//") + Change.name();
				for (const pugi::xml_attribute& Attribute : Change.attributes())
				{
					if (!IsAboutTheChange(Attribute))
					{
						Anchor.At += "[@" + std::string(Attribute.name()) + "='" + Attribute.value() + "']";
					}
				}
			}
			Anchor.Position = (Change.attribute("position") != nullptr) ? Change.attribute("position").value() : "inside";
			Anchor.bNamed = (Strata::HasPart(Anchor.At, "[@name=") || Strata::HasPart(Anchor.At, "[@id=")) && !HasPlace(Anchor.At);
			return Anchor;
		}

	} // namespace

	std::vector<FChangeAnchor> ChangeAnchors(std::string_view Arch)
	{
		pugi::xml_document Document;
		std::vector<FChangeAnchor> Anchors;
		// not fuzzed: a view as it was stored, which was read and checked (fuzzed) when it was saved
		if (!ReadXml(Document, Arch))
		{
			return Anchors; // untested: a view is checked when it is saved, and none is stored unreadable
		}
		std::ranges::transform(ChangesIn(Document), std::back_inserter(Anchors), AnchorOf);
		return Anchors;
	}

} // namespace Strata::Core
