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
#include <string_view>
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

	bool IsPictureColor(std::string_view Text) noexcept
	{
		return Text.size() == 7 && Text.starts_with('#') && Text.find_first_not_of("0123456789abcdefABCDEF", 1) == std::string_view::npos;
	}

	namespace
	{
		// A drawing with a colour wherever it says currentColor.
		std::string Colored(std::string Drawing, std::string_view Color)
		{
			constexpr std::string_view Open = "currentColor";
			for (size_t At = Drawing.find(Open); At != std::string::npos; At = Drawing.find(Open, At))
			{
				Drawing.replace(At, Open.size(), Color);
			}
			return Drawing;
		}
	} // namespace

	std::string Picture(const std::string& App, const std::string& Name)
	{
		FRuntime& Runtime = TheRuntime();
		std::shared_lock<std::shared_mutex> const Lock(Runtime.Mutex);
		const FAppDef* const Found = Runtime.Apps.Find(App);
		if (Found == nullptr)
		{
			return "";
		}
		std::string_view Color;
		auto File = std::ranges::find(Found->Pictures, Name, &FAppDef::FFile::Name);
		if (File == Found->Pictures.end()) // otherwise a comma in it is one of the file's name
		{
			const size_t Comma = std::min(Name.find(','), Name.size());
			Color = std::string_view(Name).substr(std::min(Comma + 1, Name.size()));
			File = std::ranges::find(Found->Pictures, Name.substr(0, Comma), &FAppDef::FFile::Name);
		}
		const std::string Path = File == Found->Pictures.end() ? std::string() : File->Name;
		const bool bSvg = Path.ends_with(".svg");
		if (!bSvg && !Path.ends_with(".png"))
		{
			return "";
		}
		const std::string Bytes = bSvg && IsPictureColor(Color) ? Colored(std::string(File->Bytes), Color) : std::string(File->Bytes);
		return std::string(bSvg ? "data:image/svg+xml;base64," : "data:image/png;base64,") + Crypto::ToBase64(Bytes, Crypto::EBase64::Standard);
	}

} // namespace Strata::Host
