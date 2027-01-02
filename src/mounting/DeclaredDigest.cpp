// The digest of what is declared in records (DeclaredDigest.h).
#include "mounting/DeclaredDigest.h"

#include "basics/Crypto.h"
#include "basics/Values.h"
#include "models/Declared.h"
#include "models/Definitions.h"

#include <Strata/Sdk.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <initializer_list>
#include <memory>
#include <numeric>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		// Parts of a line, each after its length: no two lists of parts make one text.
		std::string Together(std::initializer_list<std::string_view> Parts)
		{
			std::string Out;
			for (const std::string_view Part : Parts)
			{
				Out += std::to_string(Part.size()) + ":";
				Out += Part;
			}
			return Out;
		}

		std::string ValueInDigest(const FVal& Value)
		{
			const std::string Type = std::to_string(Value.Type) + " ";
			if (Value.IsText())
			{
				return Type + Value.StringValue;
			}
			if (Value.Type == ST_FLOAT)
			{ // the shortest text that names this very number, on every computer
				std::array<char, 40> Buffer{};
				const auto End = std::to_chars(Buffer.data(), std::to_address(Buffer.end()), Value.FloatValue).ptr;
				return Type + std::string(Buffer.data(), End);
			}
			return Type + std::to_string(Value.IntValue);
		}

		std::string NamesInDigest(const std::vector<st_name>& Names)
		{
			return std::accumulate(Names.begin(), Names.end(), std::string(), [](std::string Before, st_name Name)
			{
				const std::string Text = NameToText(Name);
				Before += Together({Text});
				return Before;
			});
		}

		// The lines of one declared model, each of which begins with the app and the model.
		class FModelLines
		{
		public:
			FModelLines(std::vector<std::string>& InLines, const std::string& App, const FModelDef& InModel)
				: Lines(InLines), Model(InModel), Name(NameToText(InModel.Name)), Start(Together({App, Name, InModel.bExtends ? "extends" : "makes"}))
			{
			}
			FModelLines(const FModelLines&) = delete;
			FModelLines& operator=(const FModelLines&) = delete;
			FModelLines(FModelLines&&) = delete;
			FModelLines& operator=(FModelLines&&) = delete;
			~FModelLines() = default;

			void AddAll()
			{
				const std::string Takes = NamesInDigest(Model.Inherit);
				Add({"model", Model.WhyOut, Takes});
				AddAttributes("", Model.Attributes);
				for (const FFieldDef& Field : Model.Fields)
				{
					const std::string FieldName = NameToText(Field.Name);
					const std::string Type = std::to_string(Field.Type);
					Add({"field", FieldName, Type, Field.WhyOut});
					AddAttributes(FieldName, Field.Attributes);
				}
				for (const FConstraintDef& Rule : Model.Constraints)
				{
					const std::string Kind = std::to_string(Rule.Kind);
					const std::string RuleName = NameToText(Rule.Name);
					const std::string Of = NamesInDigest(Rule.Fields);
					Add({"rule", Kind, RuleName, Of});
				}
				for (const FRecordRuleDef& Rule : Model.RecordRules)
				{
					const std::string Key = NameToText(Rule.Key);
					const std::string Perms = std::to_string(Rule.Perms);
					const std::string Flags = std::to_string(Rule.Flags);
					const std::string Domain = DomainText(Rule.Domain);
					Add({"record rule", Key, Rule.Sentence, Perms, Flags, Domain});
				}
			}

		private:
			void Add(std::initializer_list<std::string_view> Parts)
			{
				Lines.push_back(Start + Together(Parts));
			}
			void AddAttributes(const std::string& Field, const std::vector<std::pair<st_name, FVal>>& Attributes)
			{
				for (const auto& [Attribute, Value] : Attributes)
				{
					const std::string Called = NameToText(Attribute);
					const std::string Says = ValueInDigest(Value);
					Add({"attribute", Field, Called, Says});
				}
			}

			std::vector<std::string>& Lines;
			const FModelDef& Model;
			const std::string Name;
			const std::string Start;
		};
	} // namespace

	std::string FingerprintOf(const FGiven& Given)
	{
		std::vector<std::string> Lines;
		for (const FDeclared& One : Given.Sets)
		{
			if (One.bNamesOnly) // of an app that goes: no part of the classes
			{
				continue;
			}
			for (const FModelDef& Model : RequirePointed(One.Parts.get()).Models)
			{
				FModelLines(Lines, One.App, Model).AddAll();
			}
		}
		for (const FLeftOut& Part : Given.LeftOut)
		{
			Lines.push_back(Together({Part.App, Part.Model, "left out", Part.Field}));
		}
		std::ranges::stable_sort(Lines);
		std::string All = "what is declared in records, 1\n"; // another number, should a line ever be written otherwise
		for (const std::string& Line : Lines)
		{
			All += Together({Line});
		}
		return Crypto::Sha256Hex(All);
	}
} // namespace Strata::Core
