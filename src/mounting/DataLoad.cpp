// The records an app's data files give: found by their external ids, made or updated, and deleted when no file gives them any more.
#include "Strata/Sdk.h"
#include "Strata/Base.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include <utility>

#include "access/RoleRights.h"
#include "mounting/AppRules.h"
#include "mounting/Apps.h"
#include "mounting/AppsTurn.h"
#include "mounting/DataFormats.h"
#include "mounting/DataLoad.h"
#include "mounting/Runtime.h"
#include "records/Environment.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{

	namespace
	{
		// The user the system works as: whoever comes after it is a person.
		constexpr st_id SystemUser = 1;

		// Whether the records of a model are parts of the program, which people cannot change or change in a way of their own
		// (Studio's changes of a screen lie beside it): they are what the version in use says.
		bool IsOfProgram(const std::string& Model) noexcept
		{
			return (Model.starts_with("ir.") && Model != "ir.sequence") || Model == "res.groups" || Model == "res.groups.privilege";
		}

		// Those of a list's commands that `Holds` says yes to.
		std::vector<st_command> CommandsThat(const FValue& Given, const std::function<bool(const st_command&)>& Holds)
		{
			std::vector<st_command> Out;
			std::ranges::copy_if(Detail::CommandsIn(Given.Raw), std::back_inserter(Out), Holds);
			return Out;
		}

		// Whether a record belongs to the people who use the database: code gave it to them (FIrModelData::Assign), or somebody
		// has changed it since a file made it.
		bool IsKept(const FRecordset& Row)
		{
			return Row.Get("noupdate").AsBool() || Row.Get("changed").AsBool();
		}

		// Whose last writer is a person: of the record itself, or of one it delegates to and is changed with. None for a model that
		// notes no writer.
		std::optional<FDomain> ByPeople(const FRegistry& Registry, const FModelClass& Model)
		{
			std::optional<FDomain> Out;
			if (Model.WriteUidSlot >= 0)
			{ // Whoever wrote last may have been deleted since, which empties write_uid. What base made before there were users has
				// no create_uid either: of that alone nobody can say it.
				Out = FDomain{{.Field = "write_uid", .OperatorCode = ST_GT, .Value = int64_t{SystemUser}}} || FDomain{{.Field = "write_uid", .OperatorCode = ST_EQ, .Value = FValue()}, {.Field = "create_uid", .OperatorCode = ST_NE, .Value = FValue()}};
			}
			for (const auto& [Parent, Link] : Model.Delegates)
			{
				if (const std::optional<FDomain> Above = ByPeople(Registry, RequirePointed(Registry.Get(Parent))))
				{
					const FDomain Linked = FDomain::SomeLinked(NameToText(Link), *Above);
					Out = Out.has_value() ? *Out || Linked : Linked;
				}
			}
			return Out;
		}

		std::vector<std::string> IdsUnder(const FAppDef& App, const char* Attribute)
		{
			std::vector<std::string> Out;
			for (const FAppDef::FFile& File : App.Data)
			{
				FormatOf(File.Name).AddIds(App.Name, File, Attribute, Out);
			}
			return Out;
		}

		// Whether a value for a field that lists records adds new ones to those there are. One that begins by letting go of all
		// there are ((5,) or (6, 0, [...])) says what the list is, and may be written again.
		bool AddsRecords(const FValue& Value)
		{
			if (Value.Raw.type != ST_COMMANDS)
			{
				return false;
			}
			const auto Commands = Detail::CommandsIn(Value.Raw);
			const auto First = std::ranges::find_if(Commands, [](const st_command& Command) noexcept
			{ return Command.op == ST_CMD_CREATE || Command.op == ST_CMD_CLEAR || Command.op == ST_CMD_SET; });
			return First != Commands.end() && First->op == ST_CMD_CREATE;
		}
	} // namespace

	IDataFormat::~IDataFormat() = default;

	std::string FullId(const std::string& App, std::string_view Id)
	{
		return !Strata::HasPart(Id, '.') ? App + "." + std::string(Id) : std::string(Id);
	}

	const IDataFormat& FormatOf(const std::string& FileName) noexcept
	{
		const bool bCsv = FileName.size() > 4 && FileName.ends_with(".csv");
		return bCsv ? CsvFormat() : XmlFormat();
	}

	void LoadDataFile(FEnv& Env, const std::string& App, const std::string& File, std::string_view Bytes)
	{
		FDataLoad(Env, App).LoadFile({.Name = File, .Bytes = Bytes});
	}

	std::vector<std::string> DataIds(const FAppDef& App)
	{
		return IdsUnder(App, "id");
	}

	std::vector<std::string> FormerIds(const FAppDef& App)
	{
		std::vector<std::string> Out = IdsUnder(App, "formerly");
		for (const auto& [Key, Former] : FormerRules(App))
		{
			if (!IsStillDeclared(Former))
			{
				Out.push_back(Former);
			}
		}
		return Out;
	}

	FDataLoad::FDataLoad(FEnv& LoadingEnv, std::string LoadedApp)
		: Env(LoadingEnv), EnvForApps(&LoadingEnv.Abi), App(std::move(LoadedApp))
	{
	}

	void FDataLoad::Fail(const std::string& Why) const
	{
		throw FError("app '" + App + "'" + (Place.empty() ? "" : ", " + Place) + ": " + Why);
	}

	void FDataLoad::LoadFile(const FAppDef::FFile& File)
	{
		Place = File.Name;
		// A model that keeps something of a record an administrator filled in tells an app's own data by this.
		const FContextScope Scope = AppEnv().WithContext({{"loading_data", true}});
		try
		{
			FormatOf(File.Name).LoadRecords(*this, File);
			if (Env.UnfitViews != nullptr)
			{
				for (FUnfitView& One : *Env.UnfitViews)
				{
					One.From = One.From.empty() ? "app '" + App + "', " + File.Name + ": " : One.From;
				}
			}
		}
		catch (const FError& Problem)
		{ // what a model refused (a required field, a rule, a view that does not fit) is said with the file it came from
			const std::string Why = Problem.what();
			if (Why.starts_with("app '"))
			{
				throw;
			}
			Fail(Why);
		}
		Place.clear();
	}

	const FModelClass* FDataLoad::ModelOf(const std::string& Name, const std::string& Where) const
	{
		const FModelClass* Model = Env.ModelRegistry->Get(FindPermanentName(Name));
		if ((Model == nullptr) || Model->bAbstract)
		{
			Fail(Where + ": there is no model '" + Name + "' (is the app that has it in \"depends\"?)");
		}
		if (Name == "ir.rule")
		{
			Fail(Where + ": record rules are declared in C++ next to the model's fields (Rule, switched on with RuleOn), not in data files");
		}
		return Model;
	}

	std::string_view FDataLoad::PackedFile(std::string_view Path) const
	{
		const FAppDef* const Own = TheRuntime().Apps.Find(App);
		const std::vector<FAppDef::FFile> None;
		for (const FAppDef::FFile& File : (Own == nullptr) ? None : Own->Pictures)
		{
			if (App + "/" + File.Name != Path)
			{
				continue;
			}
			if (File.Bytes.size() > LargestPackedFile)
			{
				Fail("the file '" + std::string(Path) + "' has " + std::to_string(File.Bytes.size()) + " bytes; a data file takes one of " + std::to_string(LargestPackedFile) + " at the most");
			}
			return File.Bytes;
		}
		Fail("there is no file '" + std::string(Path) + "' in the app. file= names one of the app's own, like \"" + App + R"(/static/terms.html", which app.json lists under "files")");
	}

	FRecordset FDataLoad::DataRow(const std::string& Full) const
	{
		const size_t DotAt = Full.find('.');
		return Base::Search(AppEnv()["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = Full.substr(0, DotAt)}, {.Field = "name", .OperatorCode = ST_EQ, .Value = Full.substr(DotAt + 1)}});
	}

	const FReferred& FDataLoad::RecordOf(std::string_view Id)
	{
		const std::string Full = FullId(App, Id);
		auto Found = Known.find(Full);
		if (Found == Known.end())
		{
			const FRecordset Row = DataRow(Full);
			if (NotMade.contains(Full))
			{
				Fail("the record '" + Full + "' was deleted by somebody, and cannot be made again; the server's log says why");
			}
			if (Row.IsEmpty())
			{
				Fail("there is no record with the external id '" + Full + "'. Files load in the order app.json lists them, and a record must come before what refers to it");
			}
			Found = Known.emplace(Full, FReferred{.Model = std::string(Row.Get("model").AsStr()), .Id = Row.Get("res_id").AsInt()}).first;
		}
		return Found->second;
	}

	void FDataLoad::MakeOrUpdateRecord(const FModelClass* Model, const std::string& Id, const FVals& Given)
	{
		if (Id.empty())
		{
			Fail("a record of " + Model->NameText + " has no id. Every record needs one, so that loading the file again updates it instead of making another");
		}
		const FRecordset Records = AppEnv()[Model->NameText];
		const std::string Full = FullId(App, Id);
		const size_t DotAt = Full.find('.');
		Seen.insert(Full);
		const FRecordset Row = DataRow(Full);
		const bool bHolders = Model->NameText == "res.groups" && Given.Has("user_ids");
		const FVals Values = bHolders ? WithoutFirstLogin(Given, !Row.IsEmpty()) : Given;
		st_id RecordId = 0;
		if (!Row.IsEmpty())
		{
			if (Row.Get("model").AsStr() != Model->NameText)
			{
				Fail("the external id '" + Full + "' belongs to a record of " + std::string(Row.Get("model").AsStr()) + ", not of " + Model->NameText);
			}
			const FRecordset Record = Records.Browse({Row.Get("res_id").AsInt()}).Exists();
			if (!Record.IsEmpty())
			{
				const bool bWhole = PlacesBefore == nullptr || (MadeNow != nullptr && MadeNow->contains(Full));
				const FVals Written = bWhole ? Values : ForUpgrade(RequirePointed(Model), Record, Values, !IsOfProgram(Model->NameText) && IsKept(Row));
				if (Written.Num() > 0)
				{
					Base::Write(Record, Written);
				}
				RecordId = Record.Id();
			}
			else
			{ // someone deleted it: it is made again, and is the file's
				RecordId = MakeAgain(RequirePointed(Model), Full, Values);
				if (RecordId == 0)
				{
					return;
				}
				Again += (Again.empty() ? "" : ",") + Full;
				NoteMade(Full);
				Base::Write(Row, AppEnv().Vals({{"res_id", static_cast<int64_t>(RecordId)}, {"changed", false}}));
			}
		}
		else
		{
			RecordId = Base::Create(Records, Values).Id();
			Base::Create(AppEnv()["ir.model.data"], AppEnv().Vals({{"module", Full.substr(0, DotAt)}, {"name", Full.substr(DotAt + 1)}, {"model", Model->NameText}, {"res_id", static_cast<int64_t>(RecordId)}}));
			NoteMade(Full);
			if (Model->NameText == "res.groups")
			{
				MadeRoles.push_back(RecordId);
			}
		}
		Known[Full] = {.Model = Model->NameText, .Id = RecordId};
	}

	FVals FDataLoad::WithoutFirstLogin(const FVals& Values, bool bThere) const
	{
		const bool bUpgrade = bThere && PlacesBefore != nullptr;
		if (!bUpgrade && IsFirstLoginAdministrator(AppEnv()))
		{
			return Values;
		}
		const st_id First = AppEnv().Ref("base.user_admin", false).Id();
		FVals Out = AppEnv().Vals({});
		for (const FField& Field : RequirePointed(Env.ModelRegistry->Get(FindPermanentName("res.groups"))).Fields)
		{
			const std::string Name = NameToText(Field.Name);
			if (!Values.Has(Name))
			{
				continue;
			}
			const FValue Given = Values.Get(Name);
			if (Name != "user_ids")
			{
				Out.Set(Name, Given);
				continue;
			}
			const std::vector<st_command> Others = CommandsThat(Given, [First](const st_command& Command) noexcept
			{ return Command.op != ST_CMD_LINK || Command.id != First; });
			if (!Others.empty())
			{
				Out.Set(Name, FValue{Detail::PointerValue<ST_COMMANDS>(Others.data(), NumberAs<uint32_t>(Others.size()))});
			}
		}
		return Out;
	}

	void FDataLoad::NoteMade(const std::string& Full)
	{
		if (MadeNow != nullptr)
		{
			MadeNow->insert(Full);
		}
	}

	st_id FDataLoad::MakeAgain(const FModelClass& Model, const std::string& Full, const FVals& Values)
	{
		if (!Full.starts_with(App + "."))
		{ // only the app whose record it is has the whole of it, and makes it again when it is upgraded
			WriteToServerLog("app '" + App + "': what it adds to the record '" + Full + "' is left out: somebody has deleted that record");
			Known.erase(Full);
			NotMade.insert(Full);
			return 0;
		}
		const FRecordset Records = AppEnv()[Model.NameText];
		if (PlacesBefore == nullptr || IsOfProgram(Model.NameText))
		{
			return Base::Create(Records, Values).Id();
		}
		st_id Made = 0;
		try
		{
			AppEnv().Atomic([&]
			{ Made = Base::Create(Records, Values).Id(); });
		}
		catch (const FFault&)
		{
			throw; // a bug is no reason to go on without a record
		}
		catch (const FError& Problem)
		{ // what people put in its place, a currency of the same code, is no reason to keep the database shut
			WriteToServerLog("app '" + App + "': the record '" + Full + "', which somebody has deleted, is not made again: " + Problem.what());
			Known.erase(Full);
			NotMade.insert(Full);
		}
		return Made;
	}

	bool FDataLoad::IsNewHere(const FModelClass& Model, const FField& Field) const
	{
		if (Field.bInherited)
		{
			const FModelClass& Parent = RequirePointed(Env.ModelRegistry->Get(Field.ParentModel));
			return IsNewHere(Parent, Parent.RequireField(Field.Name));
		}
		const auto& Before = RequirePointed(PlacesBefore);
		if (Field.Type == ST_F_MANY2MANY)
		{
			const auto Table = Before.lower_bound({Field.RelationTableName, ""});
			return Field.Stored() && (Table == Before.end() || Table->first != Field.RelationTableName);
		}
		if (Field.Type == ST_F_ONE2MANY)
		{
			return Field.Inverse != 0 && Field.LinkedModel != nullptr && !Before.contains({Field.LinkedModel->Table, InverseOf(Field).Column});
		}
		return Field.Stored() && !Before.contains({Model.Table, Field.Column});
	}

	FVals FDataLoad::ForUpgrade(const FModelClass& Model, const FRecordset& Record, const FVals& Values, bool bKept) const
	{
		const FContextScope WithArchived = AppEnv().WithContext({{"active_test", false}});
		// A list without a line has not been given those of the file yet, or somebody has deleted them one by one, which leaves no
		// trace on the record: then they come back, as a deleted record does.
		const auto HasLines = [&](const std::string& Name)
		{ return !Record.Related(Name).IsEmpty(); };
		FVals Out = AppEnv().Vals({});
		for (const FField& Field : Model.Fields)
		{
			const std::string Name = NameToText(Field.Name);
			if (!Values.Has(Name))
			{
				continue;
			}
			const FValue Given = Values.Get(Name);
			if (IsNewHere(Model, Field) || (!bKept && (!AddsRecords(Given) || !HasLines(Name))))
			{
				Out.Set(Name, Given);
			}
			else if (!bKept)
			{ // the records it would add are there already; what else the list says of them holds
				const std::vector<st_command> Rest = CommandsThat(Given, [](const st_command& Command) noexcept
				{ return Command.op != ST_CMD_CREATE; });
				if (!Rest.empty())
				{
					Out.Set(Name, FValue{Detail::PointerValue<ST_COMMANDS>(Rest.data(), NumberAs<uint32_t>(Rest.size()))});
				}
			}
		}
		return Out;
	}

	void MarkChangedByPeople(FEnv& Env)
	{
		const Strata::FEnv AppEnv(&Env.Abi);
		std::map<std::string, std::multimap<st_id, st_id>> Files; // by model, the rows of ir.model.data by the record they name
		const FRecordset Rows = Base::Search(AppEnv["ir.model.data"], FDomain{{.Field = "noupdate", .OperatorCode = ST_NE, .Value = true}, {.Field = "changed", .OperatorCode = ST_NE, .Value = true}});
		for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
		{
			const FRecordset Row = Rows[Index];
			if (std::string Model(Row.Get("model").AsStr()); !IsOfProgram(Model))
			{
				Files[std::move(Model)].emplace(Row.Get("res_id").AsInt(), Row.Id());
			}
		}
		std::vector<st_id> Found;
		for (const auto& [Name, RowOf] : Files)
		{
			const FModelClass* const Model = Env.ModelRegistry->Get(FindPermanentName(Name));
			if (Model == nullptr || Model->bAbstract)
			{
				continue;
			}
			const std::optional<FDomain> Theirs = ByPeople(RequirePointed(Env.ModelRegistry.get()), *Model);
			if (!Theirs.has_value())
			{
				continue;
			}
			std::vector<st_id> Ids;
			Ids.reserve(RowOf.size());
			for (const auto& [Record, Row] : RowOf)
			{
				Ids.push_back(Record);
			}
			const FRecordset Changed = Base::Search(AppEnv[Name], (FDomain{{.Field = "id", .OperatorCode = ST_IN, .Value = FValue::Ids(Ids)}} && *Theirs).WithArchived());
			for (const st_id Record : Changed.Ids())
			{
				const auto [First, Last] = RowOf.equal_range(Record);
				for (auto Named = First; Named != Last; ++Named)
				{
					Found.push_back(Named->second);
				}
			}
		}
		if (!Found.empty())
		{
			Base::Write(Rows.Browse(Found.data(), NumberAs<uint32_t>(Found.size())), AppEnv.Vals({{"changed", true}}));
			WriteToServerLog(std::to_string(Found.size()) + " more records that apps brought were changed by people: upgrades leave them as they are (ir.model.data, changed)");
		}
	}

	void FDataLoad::TakeOver(const FModelClass* Model, const std::string& Id, const std::string& Formerly)
	{
		const size_t DotAt = Formerly.find('.');
		const std::string Full = FullId(App, Id);
		if (Id.empty() || DotAt == 0 || DotAt == std::string::npos || Formerly == Full)
		{
			Fail("formerly=\"" + Formerly + "\" of '" + Full + "' names the external id the record had in another app, or under another name: \"app.id\"");
		}
		const FRecordset Row = DataRow(Formerly);
		if (Row.IsEmpty() || !DataRow(Full).IsEmpty())
		{
			return;
		}
		if (Row.Get("model").AsStr() != Model->NameText)
		{
			Fail("formerly=\"" + Formerly + "\" is a record of " + std::string(Row.Get("model").AsStr()) + ", not of " + Model->NameText);
		}
		Base::Write(Row, AppEnv().Vals({{"module", Full.substr(0, Full.find('.'))}, {"name", Full.substr(Full.find('.') + 1)}}));
		Known.erase(Formerly);
	}

	void FDataLoad::DeleteRecord(std::string_view Id)
	{
		const std::string Full = FullId(App, Id);
		const FRecordset Row = DataRow(Full);
		if (Row.IsEmpty())
		{
			return;
		}
		const std::string ModelName(Row.Get("model").AsStr());
		if (PlacesBefore != nullptr && !IsOfProgram(ModelName) && IsKept(Row))
		{
			WriteToServerLog("app '" + App + "': its files delete '" + Full + "', and it stays: somebody has changed it");
			return;
		}
		if (Env.ModelRegistry->Get(MakePermanentName(ModelName)) != nullptr)
		{
			const FRecordset Record = AppEnv()[ModelName].Browse({Row.Get("res_id").AsInt()}).Exists();
			if (!Record.IsEmpty())
			{
				Base::Unlink(Record);
			}
		}
		Base::Unlink(Row);
		Known.erase(Full);
	}

	bool FDataLoad::DeleteUnlessNeeded(const FRecordset& Row, const std::string& ModelName, const char* Why) const
	{
		const FRecordset Record = AppEnv()[ModelName].Browse({Row.Get("res_id").AsInt()}).Exists();
		if (!Record.IsEmpty())
		{
			try
			{
				AppEnv().Atomic([&]
				{ Base::Unlink(Record); });
				WriteToServerLog("app '" + App + "': " + ModelName + " " + std::to_string(Row.Get("res_id").AsInt()) + " ('" + App + "." +
				                 std::string(Row.Get("name").AsStr()) + "') is deleted, " + Why);
			}
			catch (const FFault&)
			{
				throw; // a bug is no reason to keep a record
			}
			catch (const FError&)
			{
				return false;
			}
		}
		return true;
	}

	void FDataLoad::DropUnseen(bool bLeaving)
	{
		const FRecordset Rows = Base::Search(AppEnv()["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = App}}.OrderBy("id", true));
		for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
		{
			const FRecordset Row = Rows[Index];
			if ((Seen.contains(App + "." + std::string(Row.Get("name").AsStr()))) || Row.Get("noupdate").AsBool())
			{ // still in the files, or made by code and not by a file: the id of a model, say, that other apps have too
				if (bLeaving)
				{
					Base::Unlink(Row); // the app's name for it goes, and not what it names
				}
				continue;
			}
			if (!bLeaving && Row.Get("changed").AsBool())
			{
				continue; // no file gives it any more, and somebody has made it theirs
			}
			const std::string ModelName(Row.Get("model").AsStr());
			const FModelClass* Model = Env.ModelRegistry->Get(MakePermanentName(ModelName));
			const bool bHasRecords = (Model != nullptr) && !Model->bAbstract;
			if (bHasRecords ? DeleteUnlessNeeded(Row, ModelName, bLeaving ? "as the app leaves" : "as the app's data files no longer have it") : !bLeaving)
			{
				Base::Unlink(Row);
			}
		}
	}

} // namespace Strata::Core
