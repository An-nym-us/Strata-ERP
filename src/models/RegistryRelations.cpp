// Fields that link to other records, tied to the models they lead to. It is done once every model has its fields, as each end of
// a link needs to see the other.
#include "models/RegistryParts.h"
#include "Strata/Sdk.h"
#include "basics/Values.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "storage/Store.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <map>
#include <string>
#include <utility>

namespace Strata::Core
{

	namespace
	{

		// A link to one record: what becomes of the record when the one it points at is deleted.
		void SetupLink(FModelClass* Model, FField& Field)
		{
			// A record that cannot exist without its link goes with it (a delegated
			// parent) or blocks the delete (any other required link, and one to a company).
			const bool bDelegated = std::ranges::any_of(Model->Delegates, [&](const auto& Delegate) noexcept
			{ return Delegate.second == Field.Name; });
			if (Field.Ondelete == 0U && bDelegated)
			{
				Field.Ondelete = ST_OD_CASCADE;
			}
			else if (Field.Ondelete == 0U)
			{
				// What belonged to one company alone would be every company's without it, so a company still named is not deleted.
				const bool bOwner = Field.LinkedModel != nullptr && Field.LinkedModel->NameText == "res.company";
				Field.Ondelete = Field.Required() || bOwner ? ST_OD_RESTRICT : ST_OD_SET_NULL;
			}
			if (Field.Ondelete == ST_OD_SET_NULL && Field.Required())
			{
				throw FError("field '" + Model->NameText + "." + NameToText(Field.Name) +
				             "' is required, so it cannot be cleared when the record it points at is deleted; use Restrict or Cascade");
			}
			if ((Field.LinkedModel != nullptr) && !Field.LinkedModel->bAbstract && Field.Stored()) // untested (without "Field.Stored()"): memory, where the tests notice, finds nothing in a column that is not there; PostgreSQL would refuse
			{                                                                                      // an abstract model has no table for the link to be checked against
				Field.LinkedModel->Referrers.emplace_back(Model, Field.Slot);
			}
		}

		// A list of records found through a link of theirs back to this model.
		void SetupInverse(FModelClass* Model, const FField& Field, const std::string& Where)
		{
			const int InversePosition = (Field.Inverse != 0U) ? Field.LinkedModel->Find(Field.Inverse) : -1;
			if (InversePosition < 0)
			{
				throw FError(Where + " finds its records through '" + Field.LinkedModel->NameText + "." + NameToText(Field.Inverse) + "', but there is no such field");
			}
			FField& Link = Field.LinkedModel->Fields.at(static_cast<size_t>(InversePosition));
			if (Link.Type != ST_F_MANY2ONE || !Link.Stored()) // a delegated parent's is kept there, not here
			{
				throw FError(Where + " finds its records through '" + Field.LinkedModel->NameText + "." + NameToText(Field.Inverse) + "', which is not a stored many2one field");
			}
			Link.Watchers.emplace_back(Model, Field.Slot);
		}

		// A list of records kept in a table of pairs: the names of that table and its two columns.
		void SetupRelationTable(const FModelClass* Model, FField& Field)
		{
			const std::string& Mine = Model->Table;
			const std::string& Theirs = Field.LinkedModel->Table;
			if (Field.RelationTableName.empty() && (Field.bFromRecords || Field.LinkedModel->NameText == "ir.attachment"))
			{ // a model may have several fields that hold files, each with files of its own; what people declare never shares a table unsaid
				Field.RelationTableName = Mine + "_" + NameToText(Field.Name) + "_rel";
			}
			if (Field.RelationTableName.empty())
			{
				Field.RelationTableName = (Mine < Theirs ? Mine + "_" + Theirs : Theirs + "_" + Mine) + "_rel";
			}
			if (Field.RelationColumn1.empty())
			{ // Odoo's names; a relation of a model with itself needs two different ones
				Field.RelationColumn1 = Mine + "_id";
				Field.RelationColumn2 = Mine == Theirs ? Theirs + "_rel_id" : Theirs + "_id";
			}
		}

		// Two fields that use one table of pairs must be the two sides of one relation.
		void RequireTwoSides(const std::string& Table, const FModelClass* UserModel, const FField& Field, const FModelClass* OtherModel, const FField& Other)
		{
			const std::string Both = "fields '" + UserModel->NameText + "." + NameToText(Field.Name) + "' and '" + OtherModel->NameText + "." + NameToText(Other.Name) + "'";
			if (Other.RelationColumn1 == Field.RelationColumn1 && Other.RelationColumn2 == Field.RelationColumn2)
			{
				throw FError(Both + " would share the relation table '" + Table + "'; give one of them its own with relation()");
			}
			if (Other.RelationColumn2 != Field.RelationColumn1 || Field.LinkedModel != OtherModel)
			{ // the two sides of one relation see its columns the other way round, each from its own model; each is asked from both sides
				throw FError(Both + " both use the relation table '" + Table + "', but not as its two sides: one reads (" + Field.RelationColumn1 + ", " + Field.RelationColumn2 + ") from '" +
				             UserModel->NameText + "' to '" + Field.LinkedModel->NameText + "', the other (" + Other.RelationColumn1 + ", " + Other.RelationColumn2 + ") from '" + OtherModel->NameText + "' to '" +
				             Other.LinkedModel->NameText + "'");
			}
		}

		// Once each: what is deleted from a table of pairs when a record of the model is.
		void AddCleanup(FModelClass* Model, FRelSpec Spec)
		{
			for (const FRelSpec& Relation : Model->RelCleanup)
			{
				if (Relation.Table == Spec.Table && Relation.HolderColumn == Spec.HolderColumn) // untested: deleting the links again finds none
				{
					return;
				}
			}
			Model->RelCleanup.push_back(std::move(Spec));
		}

		// The fields that use one table of pairs, told of each other.
		void TieRelation(const std::string& Table, const FField::FTargets& Users)
		{
			for (const auto& [UserModel, Slot] : Users)
			{
				FField& Field = UserModel->Fields.at(Slot);
				for (const auto& [OtherModel, OtherSlot] : Users)
				{
					if (OtherModel == UserModel && OtherSlot == Slot)
					{
						continue;
					}
					RequireTwoSides(Table, UserModel, Field, OtherModel, OtherModel->Fields.at(OtherSlot));
					Field.Mirrors.emplace_back(OtherModel, OtherSlot);
				}
				AddCleanup(UserModel, FRelSpec{.Table = Table, .HolderColumn = Field.RelationColumn1, .LinkedColumn = Field.RelationColumn2});
				AddCleanup(Field.LinkedModel, FRelSpec{.Table = Table, .HolderColumn = Field.RelationColumn2, .LinkedColumn = Field.RelationColumn1});
				Field.LinkedModel->RelDependents.emplace_back(UserModel, Slot); // a record that goes is taken out of the lists that may hold it
			}
		}

		// Ties one field to the models it refers to. `ByTable`: the fields that use each table of pairs.
		void SetupRelation(const FRegistry& Registry, FModelClass* Model, FField& Field, std::map<std::string, FField::FTargets>& ByTable)
		{
			Field.LinkedModel = (Field.Comodel != 0U) ? Registry.Get(Field.Comodel) : nullptr;
			if ((Field.Comodel != 0U) && (Field.LinkedModel == nullptr))
			{ // as in Odoo: every use of a link reads the model it goes to
				throw FError("field '" + Model->NameText + "." + NameToText(Field.Name) + "' refers to model '" + NameToText(Field.Comodel) +
				             "', which no installed app defines");
			}
			if (Field.bInherited)
			{
				return; // it lives on the delegated parent, which is handled as itself; here it only says whose records it names, for the access checks
			}
			if (Field.Type == ST_F_MANY2ONE) // untested (always so): other fields are not stored with a model to link to, and nothing asks what becomes of them
			{
				SetupLink(Model, Field);
			}
			if (!IsMany(Field.Type))
			{
				return;
			}
			const std::string Where = "field '" + Model->NameText + "." + NameToText(Field.Name) + "'";
			if (Field.LinkedModel == nullptr)
			{ // untested (always so): a list of links names its model, and one no app defines is refused above
				throw FError(Where + " refers to no model");
			}
			if (Field.LinkedModel->bAbstract)
			{
				throw FError(Where + " refers to '" + Field.LinkedModel->NameText + "', which is abstract and holds no records");
			}
			if (Field.Computed())
			{
				return; // its records come from a method, not from links kept in storage
			}
			if (Field.Type == ST_F_ONE2MANY)
			{
				SetupInverse(Model, Field, Where);
				return;
			}
			SetupRelationTable(Model, Field);
			ByTable[Field.RelationTableName].emplace_back(Model, Field.Slot);
		}

		// A name the database keeps as the app gave it (a table, a column): as Odoo's check_pg_name, small letters, digits
		// and _, not first a digit, and 63 bytes at most, or PostgreSQL would cut it and two could become one (302).
		void RequireDatabaseName(const std::string& What, const std::string& Name)
		{
			constexpr size_t Longest = 63; // PostgreSQL's NAMEDATALEN less one
			if (Name.size() > Longest)
			{
				throw FError(What + " '" + Name + "' is longer than the 63 bytes the database keeps of a name");
			}
			const bool bPlain = !Name.empty() && (std::isdigit(NumberCutTo<unsigned char>(Name.at(0))) == 0) && std::ranges::all_of(Name, [](char Letter) noexcept
			{ return (Letter >= 'a' && Letter <= 'z') || (Letter >= '0' && Letter <= '9') || Letter == '_'; });
			if (!bPlain)
			{
				throw FError(What + " '" + Name + "' may hold only small letters, digits and _, and not begin with a digit");
			}
		}

		// The names of a model's table, its own columns and its tables of pairs.
		void RequireDatabaseNames(const FModelClass* Model)
		{
			RequireDatabaseName("the table of model '" + Model->NameText + "'", Model->Table);
			for (const FField& Field : Model->Fields)
			{
				const std::string Where = "field '" + Model->NameText + "." + NameToText(Field.Name) + "'";
				if (Field.Stored() && !Field.bInherited && !IsMany(Field.Type))
				{
					RequireDatabaseName("the column of " + Where, Field.Column);
				}
				if (!Field.RelationTableName.empty())
				{ // Odoo refuses a relation table name that is too long, and so does this: the app names a shorter one
					RequireDatabaseName("the relation table of " + Where + " (name one with Relation())", Field.RelationTableName);
					RequireDatabaseName("a column of the relation table of " + Where, Field.RelationColumn1);
					RequireDatabaseName("a column of the relation table of " + Where, Field.RelationColumn2);
				}
			}
		}

	} // namespace

	void SetupRelations(const FRegistry& Registry)
	{
		std::map<std::string, FField::FTargets> ByTable;
		for (const auto& Model : Registry.AllModels())
		{
			for (FField& Field : Model->Fields)
			{
				if (!Model->bAbstract)
				{
					SetupRelation(Registry, Model.get(), Field, ByTable);
				}
			}
			if (!Model->bAbstract)
			{
				RequireDatabaseNames(Model.get());
			}
		}
		for (const auto& [Table, Users] : ByTable)
		{
			TieRelation(Table, Users);
		}
	}

	namespace
	{
		// A model whose records are each about a field of the record they belong to keeps that field's name in a stored text
		// field of its own, which every search of it compares (409).
		void RequireAboutFieldOfItsOwn(const FModelClass& Model)
		{
			if ((Model.AboutField == 0U) || Model.bAbstract)
			{
				return;
			}
			const int Slot = Model.Find(Model.AboutField);
			const FField* Named = Slot < 0 ? nullptr : &Model.Fields.at(static_cast<size_t>(Slot));
			if ((Named == nullptr) || Named->Type != ST_F_CHAR || !Named->Stored() || (Model.Through == 0U))
			{
				throw FError("model '" + Model.NameText + "' says which field of the record it belongs to each is about in '" + NameToText(Model.AboutField) + "', which has to be a stored text field of its own, and it has to belong to a record");
			}
		}

		// A model that keeps some of its records for insiders says so by a choice each of its records has made: one that is
		// empty, or a value nobody can choose, would leave a record out of what is kept without anybody noticing.
		void RequireInsidersChoice(const FModelClass& Model)
		{
			if (Model.InsidersField == 0U || Model.bAbstract)
			{
				return;
			}
			const FField* const Named = Model.FieldNamed(Model.InsidersField);
			const bool bChoice = Named != nullptr && Named->Type == ST_F_SELECTION && Named->Stored() && Named->Required() && std::ranges::any_of(Named->Selection, [&](const auto& One)
			{ return One.first == Model.InsidersValue; });
			if (!bChoice || Model.Through == 0U)
			{
				throw FError("model '" + Model.NameText + "' keeps for insiders the records with '" + Model.InsidersValue + "' in '" + NameToText(Model.InsidersField) + "', which has to be a choice of a stored, required selection of its own, and it has to belong to a record");
			}
		}

		// A record named by a link has the name of the record it leads to, which may be named by a link again: that must end somewhere.
		void RequireNamesToEnd(const FRegistry& Registry, const FModelClass& Model)
		{
			const FModelClass* Named = &Model;
			for (size_t Steps = 0; Named != nullptr && !Named->bAbstract && Named->RecName != 0U; ++Steps)
			{
				if (Steps > Registry.AllModels().size()) // untested (> as >=): a circle is as long a little later
				{
					throw FError("model '" + Model.NameText + "' names its records by '" + NameToText(Model.RecName) + "', whose own name leads back to where it began: name them by a field that holds a name");
				}
				const FField* const Field = Named->FieldNamed(Named->RecName);
				Named = Field != nullptr && Field->Type == ST_F_MANY2ONE ? Field->LinkedModel : nullptr;
			}
		}
	} // namespace

	// Who may read a record that takes its access from another one is asked of that one, and so on up: it must end somewhere.
	void CheckThroughLinks(const FRegistry& Registry)
	{
		for (const auto& Up : Registry.AllModels())
		{
			const FModelClass* AccessHolder = Up.get();
			for (size_t Steps = 0; (AccessHolder != nullptr) && (AccessHolder->Through != 0U) && !AccessHolder->bAbstract; ++Steps)
			{
				const int Slot = AccessHolder->Find(AccessHolder->Through);
				const FField* Link = Slot < 0 ? nullptr : &AccessHolder->Fields.at(static_cast<size_t>(Slot));
				if ((Link == nullptr) || Link->Type != ST_F_MANY2ONE || !Link->Stored() || !Link->Required() || (Link->LinkedModel == nullptr) || Steps > Registry.AllModels().size()) // untested (without "Link->Type != ST_F_MANY2ONE"; without "!Link->Stored()"; without "!Link->LinkedModel"; > as >=): what is no link has no model, lists and what is worked out cannot be required, a delegated parent's is neither, and a link to no model is refused before; a circle is as long a little later
				{
					throw FError("model '" + AccessHolder->NameText + "' takes its access from the record in '" + NameToText(AccessHolder->Through) + "', which has to be a stored, required many2one to a model with access of its own");
				}
				AccessHolder = Link->LinkedModel;
			}
			RequireAboutFieldOfItsOwn(*Up);
			RequireInsidersChoice(*Up);
			RequireNamesToEnd(Registry, *Up);
		}
	}

} // namespace Strata::Core
