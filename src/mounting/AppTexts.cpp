// What an app shows people, for its translators: the words of its models and screens; and the pictures it ships.
#include "basics/Crypto.h"
#include "Strata/Host.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "mounting/Runtime.h"
#include "views/ViewTexts.h"
#include "views/Views.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <vector>

namespace Strata::Host
{

	using namespace Strata::Core;

	namespace
	{
		// The words of one field: its label, its help and the choices written in the code.
		void AddFieldTexts(std::vector<FTextInfo>& Out, const FModelClass& Model, const FField& Field)
		{
			const std::string Name = NameToText(Field.Name);
			if (!Field.Label.empty())
			{
				Out.push_back({.Namespace = Model.NameText, .Key = "field." + Name, .Source = Field.Label});
			}
			if (!Field.Help.empty())
			{
				Out.push_back({.Namespace = Model.NameText, .Key = "help." + Name, .Source = Field.Help});
			}
			for (const auto& [Value, Label] : Field.ModelsWith ? decltype(Field.Selection)() : Field.Selection)
			{
				Out.push_back({.Namespace = Model.NameText, .Key = std::format("selection.{}.{}", Name, Value), .Source = Label});
			}
		}
	} // namespace

	std::vector<FTextInfo> ModelTexts(const std::string& App)
	{
		FRuntime& Runtime = TheRuntime();
		std::unique_lock<std::shared_mutex> const Lock(Runtime.Mutex);
		std::vector<FTextInfo> Out;
		for (const auto& Model : Runtime.OwningDatabase().ModelRegistry->AllModels())
		{
			// The model's own description belongs to the app that first declared it.
			for (const FNode& Node : Model->InheritanceOrder)
			{
				if ((Node.Definition != nullptr) && !Node.Definition->bExtends && Node.Definition->Name == Model->Name && Node.Definition->App->Name == App && !Model->Description.empty())
				{
					Out.push_back({.Namespace = Model->NameText, .Key = "model", .Source = Model->Description});
				}
			}
			for (const FModelDef* const Definition : Model->Defs)
			{
				for (const FConstraintDef& Rule : Definition->Constraints)
				{
					if (Definition->App->Name == App && !Rule.Message.empty())
					{
						Out.push_back({.Namespace = Model->NameText, .Key = "rule." + NameToText(Rule.Name), .Source = Rule.Message});
					}
				}
			}
			for (const Core::FField& Field : Model->Fields)
			{
				if (std::ranges::find(Field.Apps, App) != Field.Apps.end() && !Field.bInherited)
				{
					AddFieldTexts(Out, *Model, Field);
				}
			}
		}
		std::vector<std::array<std::string, 3>> Screens;
		ScreenTexts(Runtime.OwningDatabase(), App, Screens);
		for (const auto& [Model, Key, Text] : Screens)
		{
			Out.push_back({.Namespace = Model, .Key = Key, .Source = Text});
		}
		return Out;
	}

	std::string Picture(const std::string& App, const std::string& Name)
	{
		FRuntime& Runtime = TheRuntime();
		std::shared_lock<std::shared_mutex> const Lock(Runtime.Mutex);
		const size_t DotAt = Name.rfind('.');
		const std::string Kind = DotAt == std::string::npos ? "" : Name.substr(DotAt + 1);
		const bool bSvg = Kind == "svg";
		const FAppDef* const Found = Runtime.Apps.Find(App);
		if ((!bSvg && Kind != "png") || (Found == nullptr))
		{
			return "";
		}
		for (const FAppDef::FFile& File : Found->Pictures)
		{
			if (File.Name == Name)
			{
				return std::string(bSvg ? "data:image/svg+xml;base64," : "data:image/png;base64,") + Crypto::ToBase64(File.Bytes, Crypto::EBase64::Standard);
			}
		}
		return "";
	}

} // namespace Strata::Host
