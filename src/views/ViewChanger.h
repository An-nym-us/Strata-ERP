// Changes a view's XML as the views that inherit from it say: <xpath expr="..." position="after">...</xpath>, as in Odoo.
#pragma once

#include "views/ElementSearch.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Strata::Core
{

	// An element as it was written, for a message: <xpath expr="//group" position="inside">. One of more than 500 bytes is cut.
	std::string DescribeElement(const pugi::xml_node& Node);
	// Takes an element out of its document, what is innermost in it first: pugixml's own way calls itself once per level.
	void RemoveElement(const pugi::xml_node& Node);
	// The lists of roles an element asks for, each of which its reader has to pass: the one in groups, and those in
	// and_groups, which are parted by ";". One without any role is for nobody.
	std::vector<std::string> RoleLists(const pugi::xml_node& Node);

	// Whose change it is. An app may change everything; a layer never lets anyone see an element who did not before.
	enum class EChangedBy : uint8_t
	{
		App,
		Layer
	};

	class FViewChanger
	{
	public:
		// `InDocument` is the view that is changed, and has to stay for as long as this.
		explicit FViewChanger(pugi::xml_document& InDocument) noexcept
			: Document(InDocument)
		{
		}
		FViewChanger(const FViewChanger&) = delete;
		FViewChanger& operator=(const FViewChanger&) = delete;
		FViewChanger(FViewChanger&&) = delete;
		FViewChanger& operator=(FViewChanger&&) = delete;
		~FViewChanger() = default;

		// Makes one change: finds the element it names and does there what its position says. In a replace, an
		// element whose text is "$0" holds a copy of the element replaced.
		void ApplySpec(const pugi::xml_node& Spec, EChangedBy By);
		// From now on an element this says is kept from whoever asks is as if it were not there.
		void HideFrom(std::function<bool(const pugi::xml_node&)> InIsKept) noexcept
		{
			IsKept = std::move(InIsKept);
		}
		// Counts a copy of an element kept while changes are tried, as part of what they cost.
		void CountCopy(const pugi::xml_node& Node)
		{
			Work.CountCopy(Node);
		}
		// How large the view is as it is now. One that is past the limits of a view is refused.
		FXmlShape ShapeWithinLimits() const;

	private:
		enum class EWhere : uint8_t
		{
			Inside,
			Before,
			After,
			Instead // before it, and the element itself goes
		};

		pugi::xml_document& Document;
		FViewWork Work{};                                    // what all the changes cost so far
		std::function<bool(const pugi::xml_node&)> IsKept{}; // HideFrom

		pugi::xml_node Find(const pugi::xml_node& Spec, const FXmlShape& Shape);
		void CopyReplaced(const pugi::xml_node& Target, const pugi::xml_node& Spec);
		void KeepRolesOf(const std::vector<pugi::xml_node>& Was, const pugi::xml_node& Moved);
		void ChangeAttributes(const pugi::xml_node& Target, const pugi::xml_node& Spec, EChangedBy By);
		static pugi::xml_node PlaceOne(pugi::xml_node Beside, const pugi::xml_node& Child, const pugi::xml_node& Moved, EWhere Where);
		void Place(const pugi::xml_node& Target, const pugi::xml_node& Spec, EWhere Where, const std::vector<std::string>& Roles, EChangedBy By);
		pugi::xml_node FindMoved(const pugi::xml_node& Child, EChangedBy By);
	};

} // namespace Strata::Core
