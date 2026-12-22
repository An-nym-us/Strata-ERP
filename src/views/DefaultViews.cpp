// Writes the XML of a view out of what its model declares (DefaultViews.h), one function for each kind.
#include "views/DefaultViews.h"
#include "models/Registry.h"

#include <Strata/Sdk.h>

#include <initializer_list>

namespace Strata::Core
{
	namespace
	{
		std::string FieldElement(const std::string& Name)
		{
			return "<field name=\"" + Name + "\"/>";
		}

		// Whether a field is the record's own: not its number, nor who changed it and when.
		bool IsPlain(const FModelClass* Model, const FField& Field)
		{
			return !Model->IsKeptByHost(static_cast<int>(Field.Slot)) && NameToText(Field.Name) != "id";
		}

		// `Named`: the field a record is called by, or empty. It comes first.
		std::string DefaultList(const FModelClass* Model, const std::string& Named)
		{
			int Shown = 0;
			std::string Out = "<list>";
			if (!Named.empty())
			{
				Out += FieldElement(Named);
				++Shown;
			}
			for (const FField& Field : Model->Fields)
			{
				const bool bFits = Field.Type != ST_F_BINARY && Field.Type != ST_F_HTML && Field.Type != ST_F_TEXT && Field.Type != ST_F_JSON && !IsMany(Field.Type);
				if (Shown < 8 && bFits && IsPlain(Model, Field) && NameToText(Field.Name) != Named && static_cast<int>(Field.Slot) != Model->ActiveSlot)
				{
					Out += FieldElement(NameToText(Field.Name));
					++Shown;
				}
			}
			return Out + "</list>";
		}

		std::string DefaultForm(const FModelClass* Model)
		{
			std::string Out = "<form><sheet><group>";
			for (const FField& Field : Model->Fields)
			{
				if (IsPlain(Model, Field) && !IsMany(Field.Type))
				{
					Out += FieldElement(NameToText(Field.Name));
				}
			}
			Out += "</group>";
			for (const FField& Field : Model->Fields)
			{
				if (IsMany(Field.Type) && !(Field.LinkedModel && Field.LinkedModel->Through))
				{ // what belongs to the record alone, its messages and activities, is the chatter's to show
					Out += "<group>" + FieldElement(NameToText(Field.Name)) + "</group>";
				}
			}
			return Out + "</sheet>" + (HasChatter(Model) ? "<chatter/>" : "") + "</form>";
		}

		// The first of these names that is a stored date or moment of the model, and of the same kind as `Beside`; or null.
		const FField* FirstDate(const FModelClass* Model, std::initializer_list<const char*> Names, const FField* Beside)
		{
			for (const char* Name : Names)
			{
				const int Slot = Model->Find(FindPermanentName(Name));
				const FField* Field = Slot < 0 ? nullptr : &Model->Fields[static_cast<size_t>(Slot)];
				if (Field && Field->Stored() && (Field->Type == ST_F_DATE || Field->Type == ST_F_DATETIME) && (!Beside || Beside->Type == Field->Type))
				{
					return Field;
				}
			}
			return nullptr;
		}

		// A <calendar> or <gantt>, where the names say what begins and what ends; empty where they do not.
		std::string DefaultTimes(const FModelClass* Model, const std::string& Type)
		{
			const FField* Start = FirstDate(Model, {"date_start", "start", "start_date", "date_begin", "date"}, nullptr);
			const FField* Stop = Start ? FirstDate(Model, {"date_stop", "stop", "stop_date", "date_end", "end_date", "date"}, Start) : nullptr;
			if (Start && (Type == "calendar" || (Stop && Stop != Start)))
			{
				const std::string Until = Stop && Stop != Start ? " date_stop=\"" + NameToText(Stop->Name) + "\"" : "";
				return "<" + Type + " date_start=\"" + NameToText(Start->Name) + "\"" + Until + "/>";
			}
			return {};
		}

	} // namespace

	bool HasChatter(const FModelClass* Model)
	{
		const auto Own = [Model](const char* Name)
		{
			const int Slot = Model->Find(FindPermanentName(Name));
			return Slot >= 0 && !Model->Fields[static_cast<size_t>(Slot)].bInherited;
		};
		return Own("message_ids") || Own("activity_ids");
	}

	std::string DefaultArch(const FModelClass* Model, const std::string& Type)
	{
		const std::string Named = Model->RecName ? NameToText(Model->RecName) : Model->Find(MakePermanentName("name")) >= 0 ? "name"
		                                                                                                                    : std::string();
		std::string Out;
		if (Type == "list")
		{
			Out = DefaultList(Model, Named);
		}
		else if (Type == "form")
		{
			Out = DefaultForm(Model);
		}
		else if (Type == "search")
		{
			Out = Named.empty() ? "<search/>" : "<search>" + FieldElement(Named) + "</search>";
		}
		else if (Type == "graph" || Type == "pivot")
		{ // how many records there are; the person picks what to count them by
			Out = "<" + Type + "/>";
		}
		else if (Type == "activity" && Model->Find(FindPermanentName("activity_ids")) >= 0)
		{
			Out = "<activity/>";
		}
		else if (Type == "calendar" || Type == "gantt")
		{
			Out = DefaultTimes(Model, Type);
		}
		if (Out.empty())
		{
			throw FError("model '" + Model->NameText + "' has no " + Type + " view");
		}
		return Out;
	}

} // namespace Strata::Core
