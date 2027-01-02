// What was declared in records is judged by rules first, piece by piece; what is left is tried together, and only where that
// fails in halves, so that one piece that does not fit takes nothing with it but what needs it.
#include "models/Declared.h"

#include "Strata/Sdk.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "models/RegistryParts.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		// ---- what may be declared ----

		// One thing that is taken in or left out by itself.
		struct FPiece
		{
			enum class EKind : uint8_t
			{
				Model,  // a new model, with all of it that names no field
				Field,  // one field, of a new model or added to one that is there
				Option, // what a new model says of itself with the name of a field: its order, what its records are called by
				Check,  // a method that is run when some of its fields change, and may refuse it
				Limit   // the same where it says who reaches the records, and the model's record rules: without it there is no model
			};
			EKind Kind = EKind::Model;
			size_t Set = 0, Definition = 0; // the place among what was given, and in it
			size_t At = 0;                  // the place of the field, option or check in the definition
			bool bOut = false;              // its model was left out, and all of it with the model
		};

		bool IsDeclaredName(std::string_view Name, size_t Most = MostLettersOfDeclared)
		{
			const auto IsPlain = [](char Letter) noexcept
			{ return (Letter >= 'a' && Letter <= 'z') || (Letter >= '0' && Letter <= '9') || Letter == '_'; };
			return Name.size() > 2 && Name.size() <= Most && Name.starts_with("x_") && std::ranges::all_of(Name, IsPlain);
		}

		std::string WhyNoName(size_t Most = MostLettersOfDeclared)
		{
			return "its name has to begin with x_ and hold small letters, digits and _ alone, " + std::to_string(Most) + " at the most";
		}

		// What a declared field may say of itself. All else changes a shipped part, gives a role to somebody or names code that is
		// not brought along (FRules::AgainstCode).
		bool MayFieldSay(st_name Key)
		{
			const FKeys& Names = AttributeNames();
			const auto Known = std::to_array<st_name>({Names.Label, Names.Help, Names.DefaultValue, Names.Required, Names.Readonly, Names.Secret, Names.Groups, Names.Selection, Names.Comodel, Names.Inverse, Names.Relation, Names.Column1, Names.Column2, Names.Ondelete, Names.Digits, Names.Size, Names.Index, Names.TextIndex, Names.Copy, Names.CurrencyField, Names.Domain, Names.Related, Names.SumOf, Names.Store, Names.CheckCompany, Names.Compute, Names.Depends, Names.RuleText, Names.DefaultMethod, Names.GroupExpand, MakePermanentName("tracking"), MakePermanentName("reference"), MakePermanentName("image")});
			return std::ranges::find(Known, Key) != Known.end();
		}

		// Which kind of piece an option of a new model is; none: it may not say so.
		std::optional<FPiece::EKind> KindOfOption(st_name Key)
		{
			const FKeys& Names = AttributeNames();
			if (Key == Names.Description || Key == Names.LogAccess || Key == Names.ByCode)
			{
				return FPiece::EKind::Model;
			}
			if (Key == Names.RecName || Key == Names.Order || Key == Names.ParentName || Key == Names.ParentStore)
			{
				return FPiece::EKind::Option;
			}
			if (Key == Names.Through)
			{
				return FPiece::EKind::Limit;
			}
			return std::nullopt;
		}

		// Models nothing may be declared for: access, the apps and the screens are worked out of their records, and the settings
		// have none of their own.
		bool IsOfTheSystem(std::string_view Model) noexcept
		{
			return Model == "base" || Model.starts_with("ir.") || Model.starts_with("res.groups") || Model == "res.config.settings" || Model == "res.users.settings";
		}

		// Whether a name ends as those PostgreSQL gives to what it keeps beside a table, which stand among the tables' own.
		bool EndsAsDatabaseNames(std::string_view Name) noexcept
		{
			return std::ranges::any_of(std::to_array<std::string_view>({"_seq", "_pkey", "_idx"}), [Name](std::string_view End) noexcept
			{ return Name.ends_with(End); });
		}

		// The option said twice, of which a reader could take the one and a rule the other; none: 0.
		st_name SaidTwice(const std::vector<std::pair<st_name, FVal>>& Attributes)
		{
			std::set<st_name> Said;
			const auto Again = std::ranges::find_if(Attributes, [&Said](const auto& Attribute)
			{ return !Said.insert(Attribute.first).second; });
			return Again == Attributes.end() ? 0 : Again->first;
		}

		constexpr bool IsLink(uint32_t Type) noexcept
		{
			return Type == ST_F_MANY2ONE || IsMany(Type);
		}

		const FVal* SaidOf(const FFieldDef& Field, st_name Key) noexcept
		{
			const auto Found = std::ranges::find_if(Field.Attributes, [Key](const auto& Attribute) noexcept
			{ return Attribute.first == Key; });
			return Found == Field.Attributes.end() ? nullptr : &Found->second;
		}

		// Whether a field shows others, adds them up or is worked out from them by a method.
		bool IsWorkedOut(const FFieldDef& Field)
		{
			const FKeys& Names = AttributeNames();
			return SaidOf(Field, Names.Related) != nullptr || SaidOf(Field, Names.SumOf) != nullptr || SaidOf(Field, Names.Compute) != nullptr;
		}

		// Whether `Model` has the fields of `Other`: it is the same, takes from it or delegates to it, however far away.
		bool HasFieldsOf(const FRegistry& Registry, const FModelClass& Model, const FModelClass& Other)
		{
			return &Model == &Other ||
			       std::ranges::any_of(Model.InheritanceOrder, [&](const FNode& Node) noexcept
			{ return Node.ModelClass == &Other; }) ||
			       std::ranges::any_of(Model.Delegates, [&](const auto& Delegate)
			{ return HasFieldsOf(Registry, RequirePointed(Registry.Get(Delegate.first)), Other); });
		}

		// Judges each piece by itself, in the order they were given: of two that take one name the first has it.
		class FRules
		{
		public:
			explicit FRules(const FRegistry& Shipped)
				: Plain(Shipped)
			{
				for (const auto& Model : Shipped.AllModels())
				{
					Tables.insert(Model->Table);
					for (const FField& Field : Model->Fields)
					{
						Tables.insert(Field.RelationTableName);
					}
				}
			}

			// Keeps the name of a model that goes from everybody else.
			void HoldName(const FModelDef& Definition)
			{
				Tables.insert(NameToText(Definition.Name));
			}

			// Why there cannot be such a model; none: there can, and its name is taken now, as this app's.
			std::optional<std::string> AgainstModel(const std::string& App, const FModelDef& Definition)
			{
				const std::string Name = NameToText(Definition.Name);
				if (!IsDeclaredName(Name, MostLettersOfDeclaredModel))
				{
					return WhyNoName(MostLettersOfDeclaredModel);
				}
				// The first to say a name has it, also where its own model cannot be: what waits for an app keeps its table, and
				// nobody else's records come into it.
				if (Plain.get().Get(Definition.Name) != nullptr || !Tables.insert(Name).second)
				{
					return "there is a model or a table of that name already";
				}
				if (!Definition.WhyOut.empty())
				{
					return Definition.WhyOut;
				}
				if (EndsAsDatabaseNames(Name))
				{
					return "its name ends as the database calls what it keeps beside a table";
				}
				if (New.size() >= MostDeclaredModels)
				{
					return "there are " + std::to_string(MostDeclaredModels) + " declared models already, and there may be no more";
				}
				if (!Definition.Delegates.empty() || !HasChecksAlone(Definition) || !Definition.RuleSwitches.empty())
				{
					return "a model declared in records has fields, checks by a method and record rules alone";
				}
				if (std::optional<std::string> Why = AgainstParents(Definition))
				{
					return Why;
				}
				if (const st_name Twice = SaidTwice(Definition.Attributes))
				{
					return "it says '" + NameToText(Twice) + "' twice";
				}
				for (const FRecordRuleDef& Rule : Definition.RecordRules)
				{ // its row is found by the name, among those of the app's own rules
					if (!IsDeclaredName(NameToText(Rule.Key)) || !RuleNames.insert(Rule.Key).second)
					{
						return "its record rule '" + NameToText(Rule.Key) + "' has a name that is said already or does not fit: " + WhyNoName();
					}
				}
				for (const auto& [Key, Value] : Definition.Attributes)
				{
					if (!KindOfOption(Key))
					{
						return "it says '" + NameToText(Key) + "', which only an app's code can say of a model";
					}
					if ((Key == AttributeNames().ByCode || Key == AttributeNames().LogAccess) && Value.Type != ST_BOOL && Value.Type != ST_INT)
					{ // read as no, it would let people make the records
						return "its '" + NameToText(Key) + "' is neither yes nor no";
					}
				}
				New.emplace(Definition.Name, App);
				TakeParents(Definition);
				return std::nullopt;
			}

			// Why this cannot be added to its model; none: it can. The new models were judged before.
			std::optional<std::string> AgainstAdding(const std::string& App, const FModelDef& Definition)
			{
				const FModelClass* const Model = Plain.get().Get(Definition.Name);
				if (Model == nullptr)
				{
					const auto Own = New.find(Definition.Name);
					return (Own != New.end() && Own->second == App) ? AgainstAddingToOwn(Definition) : "no installed app has this model";
				}
				if (Model->bAbstract || IsOfTheSystem(Model->NameText))
				{
					return "nothing can be added to this model but by an app's code";
				}
				if (Model->ShapedLike != 0U)
				{
					return "it holds a list of another model, and fields cannot be added to such a one";
				}
				if (!Definition.Inherit.empty() || !HasPartsAlone(Definition))
				{
					return "to a model an app made, fields and checks by a method can be added and nothing else";
				}
				return std::nullopt;
			}

			// Why an app cannot bring this method; none: it can, and has it on that model now.
			// review: that a declared part never runs in place of code that is there, on no model it lands on
			std::optional<std::string> AgainstMethod(const std::string& App, const FModelDef& Definition, uint32_t Method)
			{
				const st_name Name = MethodName(Method);
				if (!NameToText(Name).starts_with('_'))
				{
					return "a method that comes with declared parts has a name that begins with _";
				}
				const std::vector<st_name> On = LandsOn(Definition.Name);
				for (const st_name One : WithParents(On))
				{
					const FModelClass* const Shipped = Plain.get().Get(One);
					if ((Shipped != nullptr && Shipped->Chains.Has(Method)) || Methods[One].contains(Name))
					{
						return "'" + NameToText(One) + "' has a method of that name already";
					}
				}
				for (const st_name One : On)
				{
					Methods[One].insert(Name);
				}
				Brought.insert({App, Definition.Name, Name});
				return std::nullopt;
			}
			// Whether this app brings a method of that name to that very model.
			[[nodiscard]] bool Brings(const std::string& App, const FModelDef& Definition, st_name Method) const
			{
				return Brought.contains({App, Definition.Name, Method});
			}

			// Why there cannot be such a field; none: there can, and its name is taken now. Its model was judged before.
			std::optional<std::string> AgainstField(const std::string& App, const FModelDef& Definition, const FFieldDef& Field)
			{
				if (!IsDeclaredName(NameToText(Field.Name)))
				{
					return WhyNoName();
				}
				if (std::optional<std::string> Why = TakeName(Definition, Field.Name)) // the first has it, as with a model's
				{
					return Why;
				}
				if (!Field.WhyOut.empty())
				{
					return Field.WhyOut;
				}
				if (Field.Type == ST_F_KEEP || Field.Type > ST_F_REFERENCE)
				{
					return "it says no type there is";
				}
				if (const st_name Twice = SaidTwice(Field.Attributes))
				{
					return "it says '" + NameToText(Twice) + "' twice";
				}
				for (const auto& [Key, Value] : Field.Attributes)
				{
					if (!MayFieldSay(Key))
					{
						return "it says '" + NameToText(Key) + "', which only an app's code can say of a field";
					}
				}
				if (std::optional<std::string> Why = AgainstLimits(Field))
				{
					return Why;
				}
				if (std::optional<std::string> Why = AgainstCode(App, Definition, Field))
				{
					return Why;
				}
				return AgainstLink(Definition, Field);
			}

			// Why the field cannot be now for what the database holds in its place, on its own model or on one that has its fields.
			[[nodiscard]] std::optional<std::string> AgainstHeld(const FDeclared& Given, const FModelDef& Definition, const FFieldDef& Field) const
			{
				for (const auto& [Place, Why] : Given.Unfit)
				{
					if (Place.second == NameToText(Field.Name) && Core::HasFieldsOf(Plain, Place.first, NameToText(Definition.Name)))
					{
						return Why;
					}
				}
				return std::nullopt;
			}

			// Takes the name on the model and on every one that has its fields too; where one has it already, says so.
			std::optional<std::string> TakeName(const FModelDef& Definition, st_name Name)
			{
				const std::vector<st_name> On = LandsOn(Definition.Name);
				for (const st_name One : WithParents(On))
				{
					const FModelClass* const Shipped = Plain.get().Get(One);
					if ((Shipped != nullptr && Shipped->FieldNamed(Name) != nullptr) || Taken[One].contains(Name))
					{
						return "'" + NameToText(One) + "' has a field of that name already";
					}
				}
				if (Added[Definition.Name] >= MostDeclaredFields)
				{
					return "there are " + std::to_string(MostDeclaredFields) + " declared fields for '" + NameToText(Definition.Name) + "' already, and there may be no more";
				}
				if (InAll >= MostDeclaredInAll)
				{
					return "there are " + std::to_string(MostDeclaredInAll) + " declared fields already, and there may be no more";
				}
				++Added[Definition.Name];
				++InAll;
				for (const st_name One : On)
				{
					Taken[One].insert(Name);
				}
				return std::nullopt;
			}

		private:
			std::reference_wrapper<const FRegistry> Plain;
			std::set<std::string> Tables{};                                // of models and of links, the shipped ones and those said for new models
			std::map<st_name, std::string> New{};                          // the declared models that may be, each with its app
			std::map<st_name, std::set<st_name>> Parents{};                // the models each of them takes from
			std::map<st_name, std::set<st_name>> Methods{};                // model -> the methods that come to it with declared parts
			std::set<std::tuple<std::string, st_name, st_name>> Brought{}; // the same by app, model and method, on the model it was said for
			std::set<st_name> RuleNames{};                                 // of their record rules
			std::map<st_name, std::set<st_name>> Taken{};                  // model -> the declared fields it has
			std::map<st_name, size_t> Added{};                             // model -> how many were declared for it
			size_t InAll = 0;                                              // the same of all models
			size_t Following = 0;                                          // how many are worked out from others

			// Whether nothing but methods that are run when fields change is said against records of a model.
			[[nodiscard]] static bool HasChecksAlone(const FModelDef& Definition) noexcept
			{
				return std::ranges::all_of(Definition.Constraints, [](const FConstraintDef& Rule) noexcept
				{ return Rule.Kind == ST_C_METHOD && Rule.Check.empty(); });
			}
			// Whether a definition has fields, methods and checks alone.
			[[nodiscard]] static bool HasPartsAlone(const FModelDef& Definition) noexcept
			{
				return Definition.Attributes.empty() && Definition.Delegates.empty() && HasChecksAlone(Definition) && Definition.RecordRules.empty() && Definition.RuleSwitches.empty();
			}
			[[nodiscard]] std::optional<std::string> AgainstParents(const FModelDef& Definition) const
			{
				for (const st_name Parent : Definition.Inherit)
				{
					const FModelClass* const Mixin = Plain.get().Get(Parent);
					if (Mixin == nullptr || !Mixin->bAbstract || IsOfTheSystem(Mixin->NameText))
					{
						return "it takes from '" + NameToText(Parent) + "', which is no model an installed app made to be taken from";
					}
				}
				return std::nullopt;
			}
			void TakeParents(const FModelDef& Definition)
			{
				Parents[Definition.Name].insert(Definition.Inherit.begin(), Definition.Inherit.end());
			}
			// Why an app cannot add this to a model it declares itself; none: it can. What takes from another model stands alone, so
			// that the model with its own fields is there also while that other one is not.
			std::optional<std::string> AgainstAddingToOwn(const FModelDef& Definition)
			{
				if (!HasPartsAlone(Definition) || (!Definition.Inherit.empty() && !(Definition.Fields.empty() && Definition.Methods.empty() && Definition.Constraints.empty())))
				{
					return "to a model of its own an app adds fields and checks, or, by itself, a model to take from";
				}
				if (std::optional<std::string> Why = AgainstParents(Definition))
				{
					return Why;
				}
				TakeParents(Definition);
				return std::nullopt;
			}
			// A model and every one of the apps' own that has its fields too.
			[[nodiscard]] std::vector<st_name> LandsOn(st_name Name) const
			{
				std::vector<st_name> On{Name};
				if (const FModelClass* const Model = Plain.get().Get(Name))
				{
					for (const auto& Other : Plain.get().AllModels())
					{
						if (Other.get() != Model && HasFieldsOf(Plain, *Other, *Model))
						{
							On.push_back(Other->Name);
						}
					}
				}
				return On;
			}
			// These models, what the declared among them take from, and what every model has.
			[[nodiscard]] std::vector<st_name> WithParents(std::vector<st_name> Some) const
			{
				if (const auto Of = Parents.find(Some.at(0)); Of != Parents.end())
				{
					Some.insert(Some.end(), Of->second.begin(), Of->second.end());
				}
				Some.push_back(AttributeNames().Base);
				return Some;
			}

			// A field names no code but what its own app brings to its model with the declared parts, and what is worked out is
			// stored: how it comes about is said with it, so that everybody can be told what it is worked out from.
			[[nodiscard]] std::optional<std::string> AgainstCode(const std::string& App, const FModelDef& Definition, const FFieldDef& Field) const
			{
				const FKeys& Names = AttributeNames();
				for (const st_name Key : {Names.Compute, Names.DefaultMethod, Names.GroupExpand})
				{
					const FVal* const Named = SaidOf(Field, Key);
					if (Named != nullptr && !Brings(App, Definition, FindPermanentName(Named->StringValue)))
					{
						return "it names the method '" + Named->StringValue + "', which its app does not bring to this model with it";
					}
				}
				const FVal* const Stored = SaidOf(Field, Names.Store);
				const FVal* const From = SaidOf(Field, Names.Depends);
				if (SaidOf(Field, Names.Compute) != nullptr && (Stored == nullptr || !IsTrue(*Stored) || From == nullptr || From->StringValue.empty()))
				{
					return "what a method works out is stored, and says which fields it is worked out from";
				}
				return std::nullopt;
			}

			// What a field says of who may see and set it has to be understood: read as nothing, it would open the field to all.
			[[nodiscard]] std::optional<std::string> AgainstLimits(const FFieldDef& Field)
			{
				const FKeys& Names = AttributeNames();
				for (const st_name Key : {Names.Secret, Names.Readonly, Names.Required, Names.CheckCompany})
				{
					const FVal* const Switch = SaidOf(Field, Key);
					if (Switch != nullptr && Switch->Type != ST_BOOL && Switch->Type != ST_INT)
					{
						return "its '" + NameToText(Key) + "' is neither yes nor no";
					}
				}
				if (const FVal* const Groups = SaidOf(Field, Names.Groups))
				{
					const std::vector<std::string> Roles = Split(Groups->StringValue, ',');
					if (Groups->Type != ST_STR || Roles.empty() || std::ranges::any_of(Roles, [](const std::string& Role)
					{ return Role.find_first_not_of("! \t") == std::string::npos; }))
					{
						return "the roles it is kept for name no role";
					}
				}
				const FVal* const Choices = SaidOf(Field, Names.Selection);
				if (Choices != nullptr && NumberAs<size_t>(std::ranges::count(Choices->StringValue, '\n')) >= MostDeclaredChoices)
				{
					return "it has more than " + std::to_string(MostDeclaredChoices) + " choices";
				}
				if (IsWorkedOut(Field) && ++Following > MostDeclaredFollowing)
				{
					return "there are " + std::to_string(MostDeclaredFollowing) + " declared fields already that are worked out from others, and there may be no more";
				}
				return std::nullopt;
			}

			[[nodiscard]] std::optional<std::string> AgainstLink(const FModelDef& Definition, const FFieldDef& Field) const
			{
				if ((SaidOf(Field, MakePermanentName("reference")) != nullptr) != (Field.Type == ST_F_REFERENCE))
				{ // by that word it is found when a record it may name goes
					return "a field that names records of several models says 'reference', and no other field does";
				}
				const FVal* const Linked = SaidOf(Field, AttributeNames().Comodel);
				if ((Linked != nullptr) != IsLink(Field.Type))
				{
					return Linked == nullptr ? "it leads to records and does not say of which model" : "it leads to no records and names their model";
				}
				if (Linked != nullptr)
				{
					const st_name Name = FindPermanentName(Linked->StringValue);
					if (Plain.get().Get(Name) == nullptr && !New.contains(Name))
					{
						return "it leads to '" + Linked->StringValue + "', which no installed app has";
					}
				}
				const FVal* const Relation = SaidOf(Field, AttributeNames().Relation);
				if (Relation != nullptr && (!IsDeclaredName(Relation->StringValue) || EndsAsDatabaseNames(Relation->StringValue) || Tables.contains(Relation->StringValue)))
				{
					return "its table of links '" + Relation->StringValue + "' is there already or has no fitting name";
				}
				const FVal* const Gone = SaidOf(Field, AttributeNames().Ondelete);
				if (Definition.bExtends && Gone != nullptr && Gone->IntValue == ST_OD_CASCADE)
				{
					return "records of a model an app made cannot be deleted with what a declared field leads to";
				}
				return std::nullopt;
			}
		};

		// ---- what a declared field reads ----

		// Whether somebody who sees a field of these roles might not be shown `Read`.
		bool IsKeptFromSome(const FField& Read, const std::vector<std::string>& Groups)
		{
			return (Read.Flags & uint32_t{ST_FF_SECRET}) != 0U || (!Read.Groups.empty() && Read.Groups != Groups);
		}

		// A list shows, and changes, the links it is found by: those of a field of the other model, or those a table of pairs
		// holds for a field there too.
		void RequireOwnLinks(const FModelClass& Model, const FField& Field)
		{
			if (Field.Type == ST_F_ONE2MANY && !Field.Computed())
			{
				const FModelClass& Linked = RequirePointed(Field.LinkedModel);
				const FField& Link = Linked.RequireField(Field.Inverse);
				const std::string Named = "'" + Linked.NameText + "." + NameToText(Link.Name) + "'";
				if (IsKeptFromSome(Link, Field.Groups))
				{
					throw FError(WhereOf(Model, Field) + " lists records by " + Named + ", which not everybody who sees this one may see: give it the same roles, or none a secret");
				}
				if ((Link.Flags & uint32_t{ST_FF_READONLY}) != 0U && (Field.Flags & uint32_t{ST_FF_READONLY}) == 0U)
				{
					throw FError(WhereOf(Model, Field) + " lists records by " + Named + ", which nobody may set: make this one read only too");
				}
			}
			for (const auto& [Other, Slot] : Field.Mirrors)
			{
				const FField& Mirror = RequirePointed(Other).Fields.at(Slot);
				// untested (without "!Mirror.bFromRecords"): AgainstField lets nobody name a table of an app's; here it is asked of the classes as they are
				if (!Mirror.bFromRecords || Mirror.Groups != Field.Groups || ((Mirror.Flags ^ Field.Flags) & uint32_t{ST_FF_SECRET}) != 0U)
				{
					throw FError(WhereOf(Model, Field) + " would show the links of '" + RequirePointed(Other).NameText + "." + NameToText(Mirror.Name) + "': name a table of its own for them");
				}
			}
		}

		// The fields a path names, "line_ids.price".
		std::vector<st_name> NamesIn(const std::string& Path)
		{
			std::vector<st_name> Out;
			std::ranges::transform(Split(Path, '.'), std::back_inserter(Out), [](const std::string& Step)
			{ return MakePermanentName(Step); });
			return Out;
		}
		// Throws where a field on the way is kept from somebody who sees `Field`, which is worked out from it.
		void RequireOpenPath(const FRegistry& Registry, const FModelClass& Model, const FField& Field, const std::vector<st_name>& Path)
		{
			const FModelClass* Holder = &Model;
			for (const st_name Step : Path)
			{
				const FField& Read = RequirePointed(Holder).RequireField(Step);
				if (IsKeptFromSome(Read, Field.Groups))
				{
					throw FError(WhereOf(Model, Field) + " is worked out from '" + RequirePointed(Holder).NameText + "." + NameToText(Read.Name) + "', which not everybody who sees this one may see: give it the same roles, or none a secret");
				}
				Holder = Registry.Get(Read.Comodel);
			}
		}

		// Throws where a declared field would show what others are kept from somebody, or set what nobody may. A related
		// field without roles of its own takes those of the field it ends at; all else must name the very roles itself. Whom
		// the records on the way are kept from is asked when it is read (EnvCompute.cpp), so it is worked out for each reader.
		// What a method works out is stored once for all who see it, as in Odoo, from records some of them may not see.
		// review: whether every way a declared field reads others is asked about here; a method may read more than it says
		void RequireNothingOpened(const FRegistry& Registry, const FModelClass& Model, const FField& Field)
		{
			if (!Field.Related.empty() && (Field.Stored() || Field.bWriteThrough))
			{
				throw FError(WhereOf(Model, Field) + " shows a field of another record, to each person what they may see there: it is neither stored nor set");
			}
			RequireOwnLinks(Model, Field);
			if (!Field.ComputeName.empty())
			{
				for (const std::string& Path : Field.Depends)
				{
					RequireOpenPath(Registry, Model, Field, NamesIn(Path));
				}
			}
			RequireOpenPath(Registry, Model, Field, Field.Related.empty() ? Field.SumOf : Field.Related);
		}

		// What a record is called by is shown to everybody who sees a link to it.
		void RequireOpenName(const FModelClass& Model)
		{
			const FField* const Name = Model.FieldNamed(Model.RecName);
			if (Name != nullptr && (IsKeptFromSome(*Name, {}) || !Name->Stored()))
			{
				throw FError("model '" + Model.NameText + "' names its records by '" + NameToText(Name->Name) + "': that has to be a stored field everybody sees");
			}
		}

		// Two models, or a model and a table of pairs, would keep their records in one table.
		void RequireTablesApart(const FRegistry& Registry)
		{
			std::map<std::string, const FModelClass*> Owners;
			for (const auto& Model : Registry.AllModels())
			{
				if (Model->bAbstract)
				{
					continue;
				}
				const auto [At, bFirst] = Owners.emplace(Model->Table, Model.get());
				// untested (never so; without "): AgainstModel gives no name of a table twice; here it is asked of the classes as they are
				if (!bFirst && (Model->bFromRecords || RequirePointed(At->second).bFromRecords))
				{
					// untested (left out): as above
					throw FError("models '" + Model->NameText + "' and '" + RequirePointed(At->second).NameText + "' would keep their records in one table");
				}
			}
			for (const auto& Model : Registry.AllModels())
			{
				for (const FField& Field : Model->Fields)
				{
					const auto At = Owners.find(Field.RelationTableName);
					if (At != Owners.end() && (Field.bFromRecords || RequirePointed(At->second).bFromRecords))
					{
						throw FError(WhereOf(*Model, Field) + " would keep its links in the table of model '" + RequirePointed(At->second).NameText + "'");
					}
				}
			}
		}

		// Throws where these classes hold something declared that may not be, which only all of them together show.
		void RequireDeclaredFit(const FRegistry& Registry)
		{
			for (const auto& Model : Registry.AllModels())
			{
				if (Model->bFromRecords)
				{
					RequireOpenName(*Model);
				}
				for (const FField& Field : Model->Fields)
				{
					if (Field.bFromRecords && !Field.bInherited)
					{
						RequireNothingOpened(Registry, *Model, Field);
					}
				}
			}
			RequireTablesApart(Registry);
		}

		// ---- taking in what fits ----

		// The most sets of classes that are made to find what does not fit: each is all the apps' set up anew.
		constexpr size_t MostTries = 1000;
		// The most fields a new model's records are ordered by: a link among them brings in the order of what it leads to.
		constexpr size_t MostOrderedBy = 4;

		class FFitting
		{
		public:
			FFitting(const FRegistry& Shipped, const std::vector<FDeclared>& All) noexcept
				: Plain(Shipped), Given(All)
			{
			}

			FFitted Run()
			{
				Judge();
				FillIn();
				while (LeaveModelsOut() && Tries <= MostTries)
				{
					FillIn();
				}
				for (const auto& [Index, Why] : Waiting)
				{
					LeavePieceOut(Pieces.at(Index), Why);
				}
				std::string Why;
				std::shared_ptr<FRegistry> Classes = Make(Why);
				if (Classes == nullptr)
				{ // there were too many to go on trying, and what is left cannot do without a model that went last
					for (size_t Index = 0; Index < Pieces.size(); ++Index)
					{
						if (Taken.at(Index))
						{
							LeavePieceOut(Pieces.at(Index), Why);
							Taken.at(Index) = false;
						}
					}
					Classes = Make(Why);
				}
				return {.Classes = std::move(Classes), .LeftOut = std::move(LeftOut)};
			}

		private:
			std::reference_wrapper<const FRegistry> Plain;
			std::reference_wrapper<const std::vector<FDeclared>> Given;
			std::vector<FPiece> Pieces{};                                       // those the rules allow, in the order they are tried
			std::vector<bool> Taken{};                                          // whether each is part of what is tried
			std::vector<std::pair<size_t, std::string>> Waiting{};              // those that did not fit, each with what was said of it
			std::map<std::pair<size_t, size_t>, std::vector<size_t>> Methods{}; // by set and definition, the places of the methods that may come with it
			std::vector<FLeftOut> LeftOut{};
			size_t Tries = 0; // how many sets of classes were made to find what fits

			[[nodiscard]] const FModelDef& DefinitionOf(const FPiece& Piece) const
			{
				return RequirePointed(Given.get().at(Piece.Set).Parts.get()).Models.at(Piece.Definition);
			}
			// The field a piece is, or the option of its model it stands for.
			[[nodiscard]] std::string NamedBy(const FPiece& Piece) const
			{
				const FModelDef& Definition = DefinitionOf(Piece);
				if (Piece.Kind == FPiece::EKind::Field)
				{
					return NameToText(Definition.Fields.at(Piece.At).Name);
				}
				if (Piece.Kind == FPiece::EKind::Check)
				{
					return NameToText(Definition.Constraints.at(Piece.At).Name);
				}
				return Piece.Kind == FPiece::EKind::Option ? NameToText(Definition.Attributes.at(Piece.At).first) : WholeName(Definition);
			}
			// What a whole definition is called when it is left out: nothing, which stands for its model, or the model it takes from
			// where that is all it adds to one of its own.
			[[nodiscard]] static std::string WholeName(const FModelDef& Definition)
			{
				return (Definition.bExtends && !Definition.Inherit.empty()) ? NameToText(Definition.Inherit.at(0)) : std::string();
			}
			[[nodiscard]] const std::string& AppOf(const FPiece& Piece) const
			{
				return Given.get().at(Piece.Set).App;
			}
			void LeaveOut(size_t Set, const FModelDef& Definition, const std::string& Field, const std::string& Why)
			{
				FLeftOut Out{.App = Given.get().at(Set).App, .Model = NameToText(Definition.Name), .Field = Field, .Why = Why};
				if (std::ranges::find(LeftOut, Out) == LeftOut.end())
				{
					LeftOut.push_back(std::move(Out));
				}
			}

			void LeavePieceOut(const FPiece& Piece, const std::string& Why)
			{
				LeaveOut(Piece.Set, DefinitionOf(Piece), NamedBy(Piece), Why);
			}

			// Which pieces there are, by the rules alone: the new models of all apps first, for fields may lead to them.
			void Judge()
			{
				FRules Rules(Plain);
				std::vector<FPiece> Open;
				for (size_t Set = 0; Set < Given.get().size(); ++Set)
				{
					for (size_t At = 0; At < RequirePointed(Given.get().at(Set).Parts.get()).Models.size(); ++At)
					{
						Open.push_back({.Kind = FPiece::EKind::Model, .Set = Set, .Definition = At, .bOut = Given.get().at(Set).bNamesOnly});
					}
				}
				std::ranges::stable_sort(Open, {}, [this](const FPiece& Model)
				{ return DefinitionOf(Model).bExtends; }); // what an app adds to a model of its own comes after it
				const auto Added = std::ranges::find_if(Open, [this](const FPiece& Model)
				{ return DefinitionOf(Model).bExtends; });
				std::vector<std::optional<std::string>> Against;
				for (const std::vector<FPiece>& Some : {std::vector<FPiece>(Open.begin(), Added), std::vector<FPiece>(Added, Open.end())})
				{
					std::ranges::move(NotedFirst(Some, [&](const FPiece& Model)
					{ return AgainstDefinition(Rules, Model); }),
					                  std::back_inserter(Against));
				}
				std::vector<FPiece> Fields;
				for (size_t Index = 0; Index < Open.size(); ++Index)
				{
					const FPiece& Model = Open.at(Index);
					if (const std::optional<std::string>& Why = Against.at(Index))
					{
						LeaveOut(Model.Set, DefinitionOf(Model), WholeName(DefinitionOf(Model)), *Why);
						continue;
					}
					AddMethods(Rules, Model);
					Pieces.push_back(Model);
					for (size_t At = 0; At < DefinitionOf(Model).Fields.size(); ++At)
					{
						Fields.push_back({.Kind = FPiece::EKind::Field, .Set = Model.Set, .Definition = Model.Definition, .At = At, .bOut = Model.bOut});
					}
				}
				Open = Pieces;
				AddFields(Rules, Fields);
				AddChecks(Rules, Open);
				for (const FPiece& Model : Open)
				{
					if (!Model.bOut)
					{
						AddOptions(Model);
					}
				}
				// What names fields comes after them; of the fields, those that hold a value of their own before those that lead to others.
				std::ranges::stable_sort(Pieces, {}, [this](const FPiece& Piece)
				{ return RankOf(Piece); });
			}
			// What is said against each of these pieces, in their order: those the database keeps values of are asked about first.
			template <class F>
			[[nodiscard]] std::vector<std::optional<std::string>> NotedFirst(const std::vector<FPiece>& Some, const F& Against) const
			{
				std::vector<std::optional<std::string>> Out(Some.size());
				for (const bool bNoted : {true, false})
				{
					for (size_t Index = 0; Index < Some.size(); ++Index)
					{
						const FPiece& Piece = Some.at(Index);
						if (Given.get().at(Piece.Set).Noted.contains({NameToText(DefinitionOf(Piece).Name), NamedBy(Piece)}) == bNoted)
						{
							Out.at(Index) = Against(Piece);
						}
					}
				}
				return Out;
			}
			[[nodiscard]] std::optional<std::string> AgainstDefinition(FRules& Rules, const FPiece& Model) const
			{
				const FModelDef& Definition = DefinitionOf(Model);
				if (Model.bOut)
				{
					if (!Definition.bExtends)
					{
						Rules.HoldName(Definition);
					}
					return std::nullopt;
				}
				if (Definition.bExtends)
				{ // left out as a whole is all that the app adds to a model
					const std::deque<FModelDef>& Beside = RequirePointed(Given.get().at(Model.Set).Parts.get()).Models;
					const auto Out = std::ranges::find_if(Beside, [&](const FModelDef& Other) noexcept
					{ return Other.Name == Definition.Name && !Other.WhyOut.empty(); });
					return Out != Beside.end() ? Out->WhyOut : Rules.AgainstAdding(AppOf(Model), Definition);
				}
				return Rules.AgainstModel(AppOf(Model), Definition);
			}
			// The methods come with their definition. One that is said again with another field of the model is the same one.
			void AddMethods(FRules& Rules, const FPiece& Model)
			{
				const FModelDef& Definition = DefinitionOf(Model);
				for (size_t At = 0; !Model.bOut && At < Definition.Methods.size(); ++At)
				{
					const uint32_t Method = Definition.Methods.at(At).Method;
					if (Rules.Brings(AppOf(Model), Definition, MethodName(Method)))
					{
						continue;
					}
					if (const std::optional<std::string> Why = Rules.AgainstMethod(AppOf(Model), Definition, Method))
					{
						LeaveOut(Model.Set, Definition, NameToText(MethodName(Method)), *Why);
						continue;
					}
					Methods[{Model.Set, Model.Definition}].push_back(At);
				}
			}
			void AddChecks(const FRules& Rules, const std::vector<FPiece>& Models)
			{
				for (const FPiece& Model : Models)
				{
					const FModelDef& Definition = DefinitionOf(Model);
					for (size_t At = 0; !Model.bOut && At < Definition.Constraints.size(); ++At)
					{
						const FPiece Piece{.Kind = FPiece::EKind::Check, .Set = Model.Set, .Definition = Model.Definition, .At = At};
						if (!Rules.Brings(AppOf(Model), Definition, Definition.Constraints.at(At).Name))
						{
							LeavePieceOut(Piece, "a check is a method its app brings to this model with it");
							continue;
						}
						Pieces.push_back(Piece);
					}
				}
			}
			void AddFields(FRules& Rules, const std::vector<FPiece>& Fields)
			{
				const std::vector<std::optional<std::string>> Against = NotedFirst(Fields, [&](const FPiece& Piece)
				{
					const FModelDef& Definition = DefinitionOf(Piece);
					const FFieldDef& Field = Definition.Fields.at(Piece.At);
					if (Piece.bOut)
					{
						return Rules.TakeName(Definition, Field.Name);
					}
					std::optional<std::string> Why = Rules.AgainstField(AppOf(Piece), Definition, Field);
					return Why ? Why : Rules.AgainstHeld(Given.get().at(Piece.Set), Definition, Field);
				});
				for (size_t Index = 0; Index < Fields.size(); ++Index)
				{
					const FPiece& Piece = Fields.at(Index);
					if (Piece.bOut)
					{
						continue;
					}
					if (const std::optional<std::string>& Why = Against.at(Index))
					{
						LeavePieceOut(Piece, *Why);
						continue;
					}
					Pieces.push_back(Piece);
				}
			}
			void AddOptions(const FPiece& Model)
			{
				const FModelDef& Definition = DefinitionOf(Model);
				for (size_t At = 0; At < Definition.Attributes.size(); ++At)
				{
					const auto& [Key, Value] = Definition.Attributes.at(At);
					const FPiece::EKind Kind = KindOfOption(Key).value_or(FPiece::EKind::Limit);
					if (Key == AttributeNames().Order && Split(Value.StringValue, ',').size() > MostOrderedBy)
					{
						LeaveOut(Model.Set, Definition, NameToText(Key), "records are ordered by " + std::to_string(MostOrderedBy) + " fields at the most");
					}
					else if (Kind != FPiece::EKind::Model)
					{
						Pieces.push_back({.Kind = Kind, .Set = Model.Set, .Definition = Model.Definition, .At = At});
					}
				}
				if (!Definition.RecordRules.empty())
				{
					Pieces.push_back({.Kind = FPiece::EKind::Limit, .Set = Model.Set, .Definition = Model.Definition, .At = Definition.Attributes.size()});
				}
			}
			[[nodiscard]] int RankOf(const FPiece& Piece) const
			{
				if (Piece.Kind != FPiece::EKind::Field)
				{
					return Piece.Kind == FPiece::EKind::Model ? 0 : 5;
				}
				const FFieldDef& Field = DefinitionOf(Piece).Fields.at(Piece.At);
				if (IsWorkedOut(Field))
				{
					return 4;
				}
				if (Field.Type == ST_F_MANY2ONE)
				{
					return 2;
				}
				return SaidOf(Field, AttributeNames().Comodel) != nullptr ? 3 : 1;
			}

			// ---- trying ----

			// The definitions of one app with the pieces that are taken.
			[[nodiscard]] std::shared_ptr<const FAppDef> PartsTaken(size_t Set) const
			{
				const FAppDef& Whole = RequirePointed(Given.get().at(Set).Parts.get());
				auto Out = std::make_shared<FAppDef>();
				Out->Name = Given.get().at(Set).App;
				Out->Version = Whole.Version;
				std::map<std::pair<bool, size_t>, FModelDef> Models; // the new ones before what is added to them
				for (size_t Index = 0; Index < Pieces.size(); ++Index)
				{
					const FPiece& Piece = Pieces.at(Index);
					if (Piece.Set != Set || !Taken.at(Index))
					{
						continue;
					}
					const FModelDef& Definition = Whole.Models.at(Piece.Definition);
					if (Piece.Kind == FPiece::EKind::Model)
					{
						Models.emplace(std::pair(Definition.bExtends, Piece.Definition), HeadOf(Piece));
						continue;
					}
					const auto Found = Models.find({Definition.bExtends, Piece.Definition}); // the models are the first of the pieces
					if (Found == Models.end())
					{
						throw FError("its model is left out");
					}
					FModelDef& Made = Found->second;
					if (Piece.Kind == FPiece::EKind::Field)
					{
						Made.Fields.push_back(Definition.Fields.at(Piece.At));
					}
					else if (Piece.Kind == FPiece::EKind::Check)
					{
						Made.Constraints.push_back(Definition.Constraints.at(Piece.At));
					}
					else if (Piece.At < Definition.Attributes.size())
					{
						Made.Attributes.push_back(Definition.Attributes.at(Piece.At));
					}
					else
					{
						Made.RecordRules = Definition.RecordRules;
					}
				}
				for (auto& [At, Model] : Models)
				{
					Model.App = Out.get();
					Out->Models.push_back(std::move(Model));
				}
				return Out;
			}
			// A model with its methods and nothing in it that names a field.
			[[nodiscard]] FModelDef HeadOf(const FPiece& Piece) const
			{
				const FModelDef& Definition = DefinitionOf(Piece);
				FModelDef Out;
				if (const auto Brought = Methods.find({Piece.Set, Piece.Definition}); Brought != Methods.end())
				{
					for (const size_t At : Brought->second)
					{
						Out.Methods.push_back(Definition.Methods.at(At));
					}
				}
				Out.Name = Definition.Name;
				Out.bExtends = Definition.bExtends;
				Out.bFromRecords = true;
				Out.Inherit = Definition.Inherit;
				std::ranges::copy_if(Definition.Attributes, std::back_inserter(Out.Attributes), [](const auto& Attribute)
				{ return KindOfOption(Attribute.first) == FPiece::EKind::Model; });
				return Out;
			}

			// Whether the pieces that are taken fit; where not, why.
			bool Fits(std::string& Why)
			{
				if (++Tries > MostTries)
				{
					Why = "so many declared parts do not fit that this one was not looked at any more: mend or remove the others first";
					return false;
				}
				return Make(Why) != nullptr;
			}
			// The classes with the pieces that are taken; none, and why, where they do not fit.
			[[nodiscard]] std::shared_ptr<FRegistry> Make(std::string& Why) const
			{
				auto Made = std::make_shared<FRegistry>();
				for (const FAppDef* const App : Plain.get().AllApps())
				{
					Made->AddApp(RequirePointed(App));
				}
				try
				{
					for (size_t Set = 0; Set < Given.get().size(); ++Set)
					{
						if (!Given.get().at(Set).bNamesOnly)
						{
							Made->AddDeclared(PartsTaken(Set));
						}
					}
					Made->Setup();
					RequireDeclaredFit(*Made);
				}
				catch (const std::exception& Problem) // whatever it is, one record may not keep all the apps from starting
				{
					Why = Problem.what();
					Made = nullptr;
				}
				return Made;
			}

			// Takes in all that fits, until another round brings nothing more: a piece may need one that is tried after it.
			void FillIn()
			{
				Taken.assign(Pieces.size(), false);
				Waiting.clear();
				std::vector<size_t> Open;
				for (size_t Index = 0; Index < Pieces.size(); ++Index)
				{
					if (!Pieces.at(Index).bOut)
					{
						Open.push_back(Index);
					}
				}
				for (size_t Before = Open.size() + 1; !Open.empty() && Open.size() < Before;)
				{
					Before = Open.size();
					Waiting.clear();
					TakeIn(Open);
					Open.clear();
					std::ranges::transform(Waiting, std::back_inserter(Open), &std::pair<size_t, std::string>::first);
				}
			}
			void TakeIn(TListView<const size_t> Some)
			{
				const auto Mark = [&](bool bTaken)
				{
					for (const size_t Index : Some)
					{
						Taken.at(Index) = bTaken;
					}
				};
				Mark(true);
				std::string Why;
				if (Fits(Why))
				{
					return;
				}
				Mark(false);
				if (Some.size() == 1)
				{
					Waiting.emplace_back(Some.at(0), Why);
					return;
				}
				TakeIn(Some.first(Some.size() / 2));
				TakeIn(Some.subspan(Some.size() / 2));
			}

			// A model that fits nowhere, or cannot say who reaches its records, is none: it goes with all its pieces. False when
			// there is none such.
			bool LeaveModelsOut()
			{
				bool bAny = false;
				for (const auto& [At, Why] : Waiting)
				{
					const FPiece Of = Pieces.at(At);
					if (Of.bOut || (Of.Kind != FPiece::EKind::Model && Of.Kind != FPiece::EKind::Limit))
					{
						continue;
					}
					LeaveOut(Of.Set, DefinitionOf(Of), WholeName(DefinitionOf(Of)), Why);
					for (size_t Index = 0; Index < Pieces.size(); ++Index)
					{
						FPiece& Piece = Pieces.at(Index);
						if (Piece.Set == Of.Set && Piece.Definition == Of.Definition)
						{
							Piece.bOut = true;
							Taken.at(Index) = false;
						}
					}
					bAny = true;
				}
				std::erase_if(Waiting, [this](const auto& One)
				{ return Pieces.at(One.first).bOut; });
				return bAny;
			}
		};

	} // namespace

	FFitted FitDeclared(const FRegistry& Plain, const std::vector<FDeclared>& Given)
	{
		return FFitting(Plain, Given).Run();
	}

	bool HasFieldsOf(const FRegistry& Registry, const std::string& Model, const std::string& Other)
	{
		const FModelClass* const Has = Registry.Get(FindPermanentName(Model));
		const FModelClass* const Of = Registry.Get(FindPermanentName(Other));
		return Model == Other || (Has != nullptr && Of != nullptr && HasFieldsOf(Registry, *Has, *Of));
	}

	namespace
	{
		using FAttributes = std::vector<std::pair<st_name, FVal>>;

		bool IsSameValue(const FVal& One, const FVal& Other) noexcept
		{
			return One.Type == Other.Type && Compare(One, Other) == 0;
		}
		bool AreSame(const FAttributes& Some, const FAttributes& Others)
		{
			return std::ranges::equal(Some, Others, [](const auto& One, const auto& Other) noexcept
			{ return One.first == Other.first && IsSameValue(One.second, Other.second); });
		}
		bool AreSame(const std::deque<FFieldDef>& Some, const std::deque<FFieldDef>& Others)
		{
			return std::ranges::equal(Some, Others, [](const FFieldDef& One, const FFieldDef& Other)
			{ return One.Name == Other.Name && One.Type == Other.Type && One.WhyOut == Other.WhyOut && AreSame(One.Attributes, Other.Attributes); });
		}
		bool AreSame(const std::vector<FConstraintDef>& Some, const std::vector<FConstraintDef>& Others)
		{
			return std::ranges::equal(Some, Others, [](const FConstraintDef& One, const FConstraintDef& Other) noexcept
			{ return One.Kind == Other.Kind && One.Name == Other.Name && One.Fields == Other.Fields; }); // no other kind joins the classes
		}
		bool AreSame(const std::vector<FRecordRuleDef>& Some, const std::vector<FRecordRuleDef>& Others)
		{
			return std::ranges::equal(Some, Others, [](const FRecordRuleDef& One, const FRecordRuleDef& Other)
			{ return One.Key == Other.Key && One.Sentence == Other.Sentence && One.Perms == Other.Perms && One.Flags == Other.Flags && DomainText(One.Domain) == DomainText(Other.Domain); });
		}
	} // namespace

	// The methods are the app's code, the same as long as the library is; what names them is compared.
	// review: that everything a declared part may say is compared here; what is left out would change unnoticed
	bool DeclareTheSame(const FDeclared& One, const FDeclared& Other)
	{
		return One.App == Other.App && std::ranges::equal(RequirePointed(One.Parts.get()).Models, RequirePointed(Other.Parts.get()).Models, [](const FModelDef& Was, const FModelDef& Now)
		{ return Was.Name == Now.Name && Was.bExtends == Now.bExtends && Was.WhyOut == Now.WhyOut && Was.Inherit == Now.Inherit && AreSame(Was.Attributes, Now.Attributes) && AreSame(Was.Fields, Now.Fields) && AreSame(Was.Constraints, Now.Constraints) && AreSame(Was.RecordRules, Now.RecordRules); });
	}

} // namespace Strata::Core
