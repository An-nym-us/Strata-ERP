// The fingerprint of an app's build, and what a database says of the builds of the apps this server runs.
#include "Strata/Sdk.h"
#include "basics/Crypto.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "mounting/AppBuilds.h"
#include "mounting/AppVersions.h"
#include "mounting/Runtime.h"
#include "mounting/StoredApps.h"

#include <cstddef>
#include <cstdint>
#include <format>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		// The declarations as one text. Each piece has its length before it, in digits of one width, and a list is one piece
		// made of its items, so that no two declarations read alike.
		// review: a member added to FModelDef, FFieldDef, FConstraintDef or FRecordRuleDef that an upgrade writes into the
		// database has to be added here too, or a build that changes only it is not brought up to date at start
		class FBuildText
		{
		public:
			void AddText(std::string_view Piece)
			{
				Text += std::format("{:016x}", Piece.size());
				Text += Piece;
			}
			void AddName(st_name Name)
			{
				AddText(NameToText(Name));
			}
			void AddNumber(uint64_t Number)
			{
				AddText(std::to_string(Number));
			}
			// Every part of a value: its kind, its number, and its text or bytes (a list of ids is kept as their bytes).
			void AddValue(const FVal& Value)
			{
				AddNumber(Value.Type);
				AddNumber(NumberCutTo<uint64_t>(Value.IntValue));
				AddText(Value.Type == ST_FLOAT ? Value.Text() : Value.StringValue);
			}
			template <class TItems, class TAddItem>
			void AddList(const TItems& Items, TAddItem AddItem)
			{
				FBuildText List;
				for (const auto& Item : Items)
				{
					AddItem(List, Item);
				}
				AddText(List.Text);
			}
			void AddFiles(const std::vector<FAppDef::FFile>& Files);
			void AddConditions(const std::vector<FConstraintDef::FCondition>& Conditions);
			void AddModel(const FModelDef& Model);
			void AddRules(const FModelDef& Model);

			std::string Text{};
		};

		void AddAttribute(FBuildText& Out, const std::pair<st_name, FVal>& Attribute)
		{
			Out.AddName(Attribute.first);
			Out.AddValue(Attribute.second);
		}

		void FBuildText::AddConditions(const std::vector<FConstraintDef::FCondition>& Conditions)
		{
			AddList(Conditions, [](FBuildText& Out, const FConstraintDef::FCondition& Condition)
			{
				Out.AddName(Condition.Field);
				Out.AddNumber(Condition.OperatorCode);
				Out.AddValue(Condition.Value);
				Out.AddList(Condition.Ids, [](FBuildText& Ids, st_id Id)
				{ Ids.AddNumber(NumberCutTo<uint64_t>(Id)); });
			});
		}

		// What the methods of a model are is left out: code is not kept in the database, and where it was loaded is not the same twice.
		void FBuildText::AddModel(const FModelDef& Model)
		{
			AddName(Model.Name);
			AddNumber(static_cast<uint64_t>(Model.bExtends));
			AddList(Model.Inherit, [](FBuildText& Out, st_name Parent)
			{ Out.AddName(Parent); });
			AddList(Model.Delegates, [](FBuildText& Out, const std::pair<st_name, st_name>& Delegate)
			{
				Out.AddName(Delegate.first);
				Out.AddName(Delegate.second);
			});
			AddList(Model.Attributes, AddAttribute);
			AddList(Model.Fields, [](FBuildText& Out, const FFieldDef& Field)
			{
				Out.AddName(Field.Name);
				Out.AddNumber(Field.Type);
				Out.AddList(Field.Attributes, AddAttribute);
			});
			AddRules(Model);
		}

		void FBuildText::AddRules(const FModelDef& Model)
		{
			AddList(Model.Constraints, [](FBuildText& Out, const FConstraintDef& Rule)
			{
				Out.AddNumber(Rule.Kind);
				Out.AddName(Rule.Name);
				Out.AddList(Rule.Fields, [](FBuildText& Fields, st_name Field)
				{ Fields.AddName(Field); });
				Out.AddConditions(Rule.Check);
				Out.AddText(Rule.Message);
			});
			AddList(Model.RecordRules, [](FBuildText& Out, const FRecordRuleDef& Rule)
			{
				Out.AddName(Rule.Key);
				Out.AddText(Rule.TextKey);
				Out.AddText(Rule.Sentence);
				Out.AddConditions(Rule.Domain);
				Out.AddNumber(Rule.Perms);
				Out.AddNumber(Rule.Flags);
			});
			AddList(Model.RuleSwitches, [](FBuildText& Out, const FRuleSwitchDef& Switch)
			{
				Out.AddText(Switch.Rule);
				Out.AddText(Switch.Role);
				Out.AddNumber(Switch.Mode);
			});
		}

		// Whether the database has the app at the version this server has.
		bool IsAtStoredVersion(const FStoredApps& Stored, const FAppDef& App)
		{
			return CompareVersions(Stored.VersionOf(App.Name), App.Version) == 0; // none is "", no version
		}

		// A file of text with its lines ending in LF: one that holds no zero byte is taken for text.
		std::string WithLineFeeds(std::string_view Bytes)
		{
			std::string Out;
			if (Strata::HasPart(Bytes, '\0'))
			{
				Out = Bytes;
				return Out;
			}
			Out.reserve(Bytes.size());
			for (size_t At = 0; At < Bytes.size(); ++At)
			{
				if (Bytes.at(At) != '\r' || At + 1 == Bytes.size() || Bytes.at(At + 1) != '\n')
				{
					Out += Bytes.at(At);
				}
			}
			return Out;
		}

		void FBuildText::AddFiles(const std::vector<FAppDef::FFile>& Files)
		{
			AddList(Files, [](FBuildText& Out, const FAppDef::FFile& File)
			{
				Out.AddText(File.Name);
				Out.AddText(WithLineFeeds(File.Bytes));
			});
		}

	} // namespace

	std::string BuildOf(const FAppDef& App)
	{
		FBuildText Declared;
		Declared.AddText(App.Summary); // kept in the app's own row (ir.module.module)
		Declared.AddList(App.Models, [](FBuildText& Out, const FModelDef& Model)
		{ Out.AddModel(Model); });
		Declared.AddFiles(App.Data);
		Declared.AddFiles(App.Pictures); // a data file may put one of the pictures into a record
		return Crypto::Sha256Hex(Declared.Text).substr(0, BuildDigits);
	}

	FBuildsNoted CompareBuilds(const FRuntime& Runtime, const FStoredApps& Stored, const std::set<std::string>& Apps)
	{
		std::set<std::string> Other;
		std::set<std::string> Unnoted;
		for (const std::string& Name : Apps)
		{
			const FAppDef* const App = Runtime.Apps.Find(Name);
			if ((App == nullptr) || !IsAtStoredVersion(Stored, *App))
			{
				continue; // new to the database, or at another version: set up as such
			}
			const auto Noted = Stored.Builds.find(Name);
			if (Noted == Stored.Builds.end())
			{
				Unnoted.insert(Name);
			}
			else if (Noted->second != BuildOf(*App))
			{
				Other.insert(Name);
			}
		}
		return {.Other = std::move(Other), .Unnoted = std::move(Unnoted)};
	}

} // namespace Strata::Core
