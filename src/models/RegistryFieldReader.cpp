// One field as every definition of it in the installed apps makes it together: its type, its options and what they may not say.
#include "models/RegistryParts.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"

#include "basics/Text.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{

		std::vector<std::pair<std::string, std::string>> DecodeSelection(const std::string& Text)
		{
			std::vector<std::pair<std::string, std::string>> Out;
			size_t FoundAt = 0;
			while (FoundAt <= Text.size())
			{
				const size_t LineEnd = Text.find('\n', FoundAt);
				std::string const Line = Text.substr(FoundAt, LineEnd == std::string::npos ? std::string::npos : LineEnd - FoundAt);
				const size_t EqualsAt = Line.find('=');
				if (!Line.empty())
				{
					Out.emplace_back(Line.substr(0, EqualsAt), EqualsAt == std::string::npos ? Line : Line.substr(EqualsAt + 1));
				}
				if (LineEnd == std::string::npos)
				{
					break;
				}
				FoundAt = LineEnd + 1;
			}
			return Out;
		}

		// "order_line" as "Order Line", and without the end that says a link: "partner_id" as "Partner", "tag_ids" as "Tag".
		std::string TitleFromName(std::string Text)
		{
			for (const std::string_view End : {"_ids", "_id"})
			{
				if (Text.size() > End.size() && Text.ends_with(End)) // untested (> as >=): a field called "_id" and nothing more is none an app has
				{
					Text.resize(Text.size() - End.size());
					break; // untested: none ends in both, "_id_ids"
				}
			}
			bool bUp = true;
			for (char& Character : Text)
			{
				if (Character == '_')
				{
					Character = ' ';
					bUp = true;
				}
				else if (bUp)
				{
					Character = NumberCutTo<char>(std::toupper(NumberCutTo<unsigned char>(Character)));
					bUp = false;
				}
			}
			return Text;
		}

		// Reads one field out of its definitions. The steps run in the order Read() has them: each may lean on the ones before.
		class FFieldReader
		{
		public:
			FFieldReader(const FModelClass& Owner, st_name Name)
				: Model(Owner), Where("field '" + Owner.NameText + "." + NameToText(Name) + "'")
			{
				Field.Name = Name;
			}
			FFieldReader(const FFieldReader&) = delete;
			FFieldReader& operator=(const FFieldReader&) = delete;
			FFieldReader(FFieldReader&&) = delete;
			FFieldReader& operator=(FFieldReader&&) = delete;
			~FFieldReader() = default;

			FField Read(const std::vector<FFieldPiece>& Pieces)
			{
				for (const FFieldPiece& Piece : Pieces)
				{
					Merge(Piece);
				}
				if (Type == ST_F_KEEP)
				{
					throw FError("app '" + Field.Apps.back() + "' overrides " + Where + ", but no installed app defines it");
				}
				Field.Type = Type;
				Field.Column = NameToText(Field.Name);
				Field.bFromRecords = RequirePointed(Pieces.front().Definition).bFromRecords;
				ReadFlags();
				ReadSettings();
				ReadLinks();
				ReadRelationColumns();
				ReadLimits();
				ReadOptions();
				ReadPaths();
				if (!Field.ComputeName.empty() || !Field.Related.empty() || !Field.SumOf.empty())
				{
					ReadComputed();
				}
				else if (!Field.Depends.empty())
				{
					throw FError(Where + " has depends() but no compute method");
				}
				if (IsMany(Type))
				{
					Field.Flags &= uint32_t{ST_FF_COMPUTED} | uint32_t{ST_FF_READONLY} | uint32_t{ST_FF_SECRET}; // no column of its own, and an empty list is always allowed
				}
				ReadDefault();
				return std::move(Field);
			}

		private:
			const FModelClass& Model;
			FField Field{};
			std::string Where; // "field 'sale.order.name'", as errors start
			uint32_t Type = ST_F_KEEP;
			std::map<st_name, FVal> Attributes{};

			[[nodiscard]] bool Has(st_name Key) const
			{
				return Attributes.contains(Key);
			}
			[[nodiscard]] const FVal& Given(st_name Key) const
			{
				static const FVal Nothing;
				const auto Found = Attributes.find(Key);
				return Found == Attributes.end() ? Nothing : Found->second;
			}
			[[nodiscard]] const std::string& Text(st_name Key) const
			{
				return Given(Key).StringValue;
			}
			[[nodiscard]] int64_t Number(st_name Key) const
			{
				return Given(Key).IntValue;
			}
			[[nodiscard]] bool On(st_name Key) const
			{
				return IsTrue(Given(Key));
			}

			void AddChoices(const std::string& Choices)
			{
				for (const auto& NameAndValue : DecodeSelection(Choices))
				{
					const auto Hit = std::ranges::find_if(Field.Selection, [&](const auto& Choice) noexcept
					{ return Choice.first == NameAndValue.first; });
					if (Hit != Field.Selection.end())
					{
						Hit->second = NameAndValue.second;
					}
					else
					{
						Field.Selection.push_back(NameAndValue);
					}
				}
			}
			// Takes what one definition says: over what the older ones said, unless it makes the field another type.
			void Merge(const FFieldPiece& Piece)
			{
				if (Piece.FieldDefinition->Type != ST_F_KEEP)
				{
					if (Type != Piece.FieldDefinition->Type)
					{ // incompatible redefinition: start over (the first one finds nothing to forget)
						Attributes.clear();
						Field.Selection.clear();
					}
					Type = Piece.FieldDefinition->Type;
				}
				for (const auto& [Key, Value] : Piece.FieldDefinition->Attributes)
				{
					if (Key == AttributeNames().Selection)
					{
						Field.Selection = DecodeSelection(Value.StringValue);
					}
					else if (Key == AttributeNames().SelectionAdd)
					{
						AddChoices(Value.StringValue);
					}
					else
					{
						Attributes[Key] = Value;
					}
				}
				const std::string App = (Piece.Definition->App != nullptr) ? Piece.Definition->App->Name : "?";
				if (std::ranges::find(Field.Apps, App) == Field.Apps.end())
				{
					Field.Apps.push_back(App);
				}
			}
			void ReadFlags()
			{
				Field.Flags = !Has(AttributeNames().Store) || On(AttributeNames().Store) ? uint32_t{ST_FF_STORED} : 0;
				const auto Switches = std::to_array<std::pair<st_name, uint32_t>>({{AttributeNames().Required, ST_FF_REQUIRED}, {AttributeNames().Readonly, ST_FF_READONLY}, {AttributeNames().Secret, ST_FF_SECRET}});
				for (const auto& [Key, Flag] : Switches)
				{
					Field.Flags |= On(Key) ? Flag : 0;
				}
				for (const auto& [Key, Value] : Attributes)
				{
					if (IsTrue(Value))
					{
						Field.Marks.push_back(Key);
					}
				}
				Field.bCheckCompany = On(AttributeNames().CheckCompany);
			}
			void ReadSettings()
			{
				Field.bForDatabase = On(AttributeNames().ForDatabase);
				Field.Replaces = Text(AttributeNames().Replaces);
				Field.ImpliedGroup = Text(AttributeNames().ImpliedGroup);
				Field.Groups = Split(Text(AttributeNames().Groups), ','); // "sale.group_sale_manager,base.group_system": the roles that see the field
				Field.Label = Has(AttributeNames().Label) ? Text(AttributeNames().Label) : TitleFromName(NameToText(Field.Name));
				Field.Help = Text(AttributeNames().Help);
			}
			void ReadLinks()
			{
				const std::string& Named = Text(AttributeNames().Comodel); // none: no name
				Field.Comodel = MakePermanentName(Has(AttributeNames().OwnTable) && !Model.bAbstract ? OwnTableOf(&Model, Named) : Named);
				Field.Inverse = MakePermanentName(Text(AttributeNames().Inverse));
				Field.RelationTableName = Text(AttributeNames().Relation);
				if (const size_t At = Field.RelationTableName.find('%'); At != std::string::npos)
				{ // a mixin's links: a table for each model that takes it
					Field.RelationTableName.replace(At, 1, Model.Table);
				}
			}
			[[noreturn]] void RefuseColumns(const std::string& Why) const
			{
				throw FError(Where + " " + Why + R"(: Relation("table", "column1", "column2"))");
			}
			// Odoo's column1 and column2: on a many2many that names its table, both named, and different.
			void ReadRelationColumns()
			{
				if (!Has(AttributeNames().Column1) && !Has(AttributeNames().Column2))
				{
					return;
				}
				Field.RelationColumn1 = Text(AttributeNames().Column1);
				Field.RelationColumn2 = Text(AttributeNames().Column2);
				if (Type != ST_F_MANY2MANY)
				{
					RefuseColumns("names relation table columns, which only a many2many has");
				}
				if (Field.RelationTableName.empty())
				{
					RefuseColumns("names the columns of its relation table but not the table");
				}
				if (Field.RelationColumn1.empty() || Field.RelationColumn2.empty())
				{
					RefuseColumns("names one column of its relation table; a many2many names both of its columns");
				}
				if (Field.RelationColumn1 == Field.RelationColumn2)
				{
					RefuseColumns("names the same column twice; the two columns of a relation table are two different ones");
				}
			}
			void ReadLimits()
			{
				if (Has(AttributeNames().Ondelete))
				{
					const int64_t Given = Number(AttributeNames().Ondelete);
					if (Type != ST_F_MANY2ONE || Given < ST_OD_SET_NULL || Given > ST_OD_CASCADE)
					{
						throw FError(Where + ": on_delete takes SetNull, Restrict or Cascade, on a many2one field");
					}
					Field.Ondelete = NumberAs<uint32_t>(Given);
				}
				if (Has(AttributeNames().Digits))
				{
					const int64_t Given = Number(AttributeNames().Digits);
					if (Type != ST_F_FLOAT || Given < 0 || Given > 15)
					{
						throw FError(Where + ": Digits() takes 0 to 15 decimals, on a Float field");
					}
					Field.Digits = NumberAs<int>(Given);
				}
				if (Has(AttributeNames().Size))
				{
					const int64_t Given = Number(AttributeNames().Size);
					if (Type != ST_F_CHAR || Given < 1 || !std::in_range<uint32_t>(Given))
					{
						throw FError(Where + ": Size() takes a number of characters, on a Char field");
					}
					Field.Size = NumberAs<uint32_t>(Given);
				}
			}
			void ReadOptions()
			{
				Field.ModelsWith = Has(AttributeNames().ModelsWith) ? MakePermanentName(Text(AttributeNames().ModelsWith)) : 0;
				if (Type == ST_F_REFERENCE && Field.Selection.empty() && (Field.ModelsWith == 0U))
				{
					throw FError(Where + " names no models it may link to");
				}
				Field.bIndex = On(AttributeNames().Index);
				Field.bTextIndex = On(AttributeNames().TextIndex);
				if (Field.bTextIndex && Type != ST_F_CHAR && Type != ST_F_TEXT)
				{
					throw FError(Where + ": TextIndex() is for a Char or a Text");
				}
				Field.bCopy = Has(AttributeNames().Copy) ? On(AttributeNames().Copy) : Type != ST_F_ONE2MANY; // lines are copied only when asked, as in Odoo
				Field.ContextDefault = MakePermanentName("default_" + NameToText(Field.Name));
				Field.Domain = Text(AttributeNames().Domain);
				Field.DefaultMethod = Text(AttributeNames().DefaultMethod);
				Field.GroupExpand = Text(AttributeNames().GroupExpand);
				Field.RuleText = Text(AttributeNames().RuleText);
				Field.SearchMethod = Text(AttributeNames().SearchMethod);
				Field.Formerly = Split(Text(AttributeNames().RenamedFrom), ',');
				if (Type == ST_F_MONETARY)
				{
					Field.CurrencyField = Has(AttributeNames().CurrencyField) ? Text(AttributeNames().CurrencyField) : "currency_id";
					Field.CurrencyName = MakePermanentName(Field.CurrencyField);
				}
				else if (Has(AttributeNames().CurrencyField))
				{
					throw FError(Where + ": CurrencyField() belongs on a Monetary field");
				}
			}
			// What the field is worked out from, and by what.
			void ReadPaths()
			{
				for (const std::string& Key : Split(Text(AttributeNames().DependsContext), ','))
				{
					Field.ContextKeys.push_back(MakePermanentName(Key));
				}
				for (const std::string& Name : Split(Text(AttributeNames().DependsOnModels), ','))
				{
					Field.AddsUp.push_back(MakePermanentName(Name));
				}
				Field.Depends = Split(Text(AttributeNames().Depends), ',');
				if (Has(AttributeNames().Related))
				{
					for (const std::string& Step : Split(Text(AttributeNames().Related), '.'))
					{
						Field.Related.push_back(MakePermanentName(Step));
					}
					Field.Depends = {Text(AttributeNames().Related)}; // what it reads, whatever else it says
				}
				if ((Type == ST_F_RELATED) != !Field.Related.empty())
				{
					throw FError(Where + ": a related field is declared with Related(\"link.field\")");
				}
				Field.ComputeName = Text(AttributeNames().Compute);
				if (!Field.ComputeName.empty() && !Field.Related.empty())
				{
					throw FError(Where + " is a related field; it cannot have a compute method as well");
				}
				if (Has(AttributeNames().InverseMethod))
				{
					Field.InverseName = Text(AttributeNames().InverseMethod);
					if (Field.ComputeName.empty() || IsMany(Type))
					{
						throw FError(Where + ": Inverse() belongs on a computed field that holds one value");
					}
				}
				ReadTotal();
			}
			// A total of children (SumOf, CountOf): worked out by the framework when read, never stored.
			void ReadTotal()
			{
				if (!Has(AttributeNames().SumOf))
				{
					return;
				}
				const std::string Path = Text(AttributeNames().SumOf);
				for (const std::string& Step : Split(Path, '.'))
				{
					Field.SumOf.push_back(MakePermanentName(Step));
				}
				Field.Depends = {Path};
				if (Field.SumOf.size() > 2 || !Field.ComputeName.empty()) // a related field is refused below: it is not a number
				{
					throw FError(Where + R"( is a total of children: SumOf("children", "number") or CountOf("children"), with no compute method and no other path)");
				}
				if (On(AttributeNames().Store))
				{
					throw FError(Where + " is a total of children, worked out when it is read: it is never stored. Leave out Store().");
				}
				const bool bFits = Field.SumOf.size() == 1 ? Type == ST_F_INT : Type == ST_F_FLOAT || Type == ST_F_MONETARY || Type == ST_F_INT;
				if (!bFits)
				{
					throw FError(Where + " is a total of children, so it is a Float or Monetary field (SumOf) or an Integer one (CountOf, or SumOf whole numbers)");
				}
			}
			void ReadComputed()
			{
				if (IsMany(Type) && On(AttributeNames().Store))
				{
					throw FError(Where + ": a computed list of records cannot be stored");
				}
				// Such a field is only read, unless it has an inverse method or is declared with Readonly(false): then a
				// value set on a related field goes to the record it comes from, and one set on a stored field stays
				// until what the field is worked out from changes (Odoo's editable computed fields).
				const bool bEditable = Has(AttributeNames().Readonly) && !On(AttributeNames().Readonly);
				Field.bWriteThrough = bEditable && !Field.Related.empty();
				Field.bOverwritable = bEditable && Field.Related.empty() && Field.InverseName.empty() && On(AttributeNames().Store);
				const bool bTakesValues = Field.bWriteThrough || Field.bOverwritable || !Field.InverseName.empty();
				if (Field.Required() && !bTakesValues)
				{ // one that can be set may be (Odoo's res.company.name): a value given to it must not be empty
					throw FError(Where + " is computed and cannot be set, so it cannot be required");
				}
				if (Has(AttributeNames().DefaultValue))
				{
					throw FError(Where + " is computed, so it cannot have a default");
				}
				Field.Flags |= uint32_t{ST_FF_COMPUTED} | uint32_t{ST_FF_READONLY};
				if (bTakesValues)
				{
					Field.Flags &= ~static_cast<uint32_t>(ST_FF_READONLY);
				}
				if (!On(AttributeNames().Store))
				{
					Field.Flags &= ~static_cast<uint32_t>(ST_FF_STORED); // kept only when asked
				}
			}
			void ReadDefault()
			{
				if (Has(AttributeNames().DefaultValue))
				{
					std::string ErrorText;
					if (!ConvertToFieldType(Field, Given(AttributeNames().DefaultValue), Field.DefaultValue, ErrorText))
					{
						throw FError("default of " + Where + ": " + ErrorText);
					}
					Field.bHasDefault = true;
				}
			}
		};

	} // namespace

	FField ReadField(const FModelClass& Model, st_name Name, const std::vector<FFieldPiece>& Pieces)
	{
		return FFieldReader(Model, Name).Read(Pieces);
	}

} // namespace Strata::Core
