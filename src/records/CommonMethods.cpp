// What every model can do that is written with the same tools apps use: copying records, the values a new one starts
// with, and finding records by name. (Creating, reading and changing them is in src/records.)
#include "records/CommonMethods.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "basics/AppHandles.h"
#include "basics/Values.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "records/Environment.h"
#include "records/Files.h"
#include "storage/Store.h"

#include <Strata/BaseModels.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		bool IsDelegateLink(const FModelClass& Model, const FField& Field) noexcept
		{
			return std::ranges::any_of(Model.Delegates, [&](const auto& Delegate) noexcept
			{ return Delegate.second == Field.Name; });
		}

		// Whether a copy is given what this field holds: not what is worked out (also on the record it delegates to), nor the
		// lines, which are copied one by one.
		bool IsGivenToCopy(const FModelClass& Model, const FField& Field)
		{
			FStorePath Through;
			// untested (without "!Model.IsKeptByHost(NumberAs<int>(Field.Slot))"): those the host adds are marked so; this is for an app that declares one itself
			return Field.bCopy && !KeptField(&Model, Field, Through).Computed() && !Model.IsKeptByHost(NumberAs<int>(Field.Slot)) && Field.Type != ST_F_ONE2MANY && !IsDelegateLink(Model, Field);
		}

		// The files of a field for a copy of its record: a file belongs to one record, so each gets a row of its own that names the
		// same bytes. Those still arriving stay behind, and so does what whoever copies may not see. An AI agent hands on no
		// files (the owner, 2026-12-15), so its copies start without them.
		// review: rows of files are read and made as the system here, once reading the record and making one are asked
		void GiveFilesToCopy(const FModelClass& Model, const FField& Field, const FRecordset& Record, FVals& Vals)
		{
			Record.CheckAccess(EPerm::Read); // before a file is touched, as nobody has rights to the rows of files themselves
			Record.Browse(nullptr, 0).CheckAccess(EPerm::Create);
			const FEntry Env = Enter(Record.Env().Raw());
			if (Env->Who.Agent || !FieldShownThrough(Env->Raw(), &Model, Field))
			{
				return;
			}
			const std::string Name = NameToText(Field.Name);
			// access: files are read through their record, asked right above
			const FRecordset Whole = Record.Sudo().Related(Name).Filtered([](const FRecordset& File)
			{ return File.Get("ready").AsBool(); });
			if (Whole.IsEmpty())
			{
				return;
			}
			uint64_t Bytes = 0;
			for (const FRecordset&& File : Whole)
			{
				Bytes += NumberCutTo<uint64_t>(File.Get("file_size").AsInt());
			}
			RequireRoomForFiles(Whole.Browse(nullptr, 0), Bytes); // a second row that names the same bytes counts once more
			const FRecordset Own = Base::Copy(Whole, Record.Env().Vals({{"res_model", FValue()}, {"res_field", FValue()}, {"res_id", FValue()}}));
			Vals.Set(Name, Field.Type == ST_F_MANY2MANY ? FValue::Ids(Own) : FValue::Ref(Own.Id()));
		}

		// What a copy of a record is made with: its own values, and over them those the caller gave.
		FVals ValuesForCopy(const FModelClass& Model, const FRecordset& Record, const FVals& Overrides)
		{
			FVals Vals = Record.Env().Vals();
			const FValsObj* Given = HostSide(Overrides.Raw());
			for (const FField& Field : Model.Fields)
			{
				if (!IsGivenToCopy(Model, Field))
				{
					continue;
				}
				const std::string Name = NameToText(Field.Name);
				if (!Model.bFiles && Field.LinkedModel != nullptr && Field.LinkedModel->bFiles)
				{
					if (Given == nullptr || !Overrides.Has(Name)) // else one would be made for nobody
					{
						GiveFilesToCopy(Model, Field, Record, Vals);
					}
				}
				else if (Field.Type == ST_F_MANY2MANY)
				{
					Vals.Set(Name, FValue::Ids(Record.Related(Name)));
				}
				else
				{
					Vals.Set(Name, Record.Get(Name));
				}
			}
			if (Given != nullptr)
			{
				for (const auto& [Key, Value] : Given->Items)
				{
					GApi->vals_set(Vals.Raw(), Key, Value);
				}
			}
			return Vals;
		}

		// Copies the lines that are copied along with their record.
		void CopyLines(const FModelClass* Model, const FRecordset& Record, const FRecordset& New)
		{
			for (const FField& Field : Model->Fields)
			{
				if (Field.Type != ST_F_ONE2MANY || !Field.bCopy || Field.Computed() || Field.bInherited || (Field.Inverse == 0U))
				{
					continue;
				}
				const FRecordset Lines = Record.Related(NameToText(Field.Name));
				if (!Lines.IsEmpty())
				{
					Base::Copy(Lines, Record.Env().Vals({{NameToText(Field.Inverse), FValue::Ref(New.Id())}}));
				}
			}
		}

		FRecordset CopyRecords(const TCall<FRecordset(FVals)>& Self, const FVals& Overrides)
		{
			const FModelClass* Model = ClassOf(Self);
			const FRecordset None = Self.Browse(nullptr, 0);
			std::vector<st_id> Made;
			for (uint32_t Index = 0; Index < Self.Num(); ++Index)
			{
				const FRecordset Record = Self[Index];
				const FRecordset New = Base::Create(None, ValuesForCopy(RequirePointed(Model), Record, Overrides));
				CopyLines(Model, Record, New);
				Made.push_back(New.Id());
			}
			return Self.Browse(Made.data(), NumberAs<uint32_t>(Made.size()));
		}

		FVals DefaultValues(const TCall<FVals()>& Self)
		{
			const FModelClass& Model = RequirePointed(ClassOf(Self));
			const FEntry Env = Enter(Self.RawEnv()); // a sudo set's defaults are worked out as sudo (414)
			FVals Vals = Self.Env().Vals();
			const FRecordset None = Self.Browse(nullptr, 0);
			for (const FField& Field : Model.Fields)
			{
				if (Field.Computed() || Model.IsKeptByHost(NumberAs<int>(Field.Slot)))
				{
					continue;
				}
				st_value Value = Detail::NoValue();
				if (const FVal* FromContext = ContextDefault(Env, &Model, Field))
				{
					Value = FromContext->View();
				}
				else if (Field.DefaultMethodId != 0U)
				{
					if (GApi->call_dynamic(Env->Raw(), None.Raw(), MethodName(Field.DefaultMethodId), nullptr, 0, &Value) == 0)
					{
						Detail::Raise(Env->Raw());
					}
				}
				else if (Field.bHasDefault)
				{
					Value = Model.Defaults.at(Field.Slot).View();
				}
				else
				{
					continue;
				}
				GApi->vals_set(Vals.Raw(), Field.Name, Value);
			}
			return Vals;
		}
	} // namespace

	FDomain SearchOfName(const FModelClass* Model, std::string_view Name, const FDomain& Conditions, int64_t Limit)
	{
		FDomain All = Conditions;
		if (!Name.empty())
		{
			if (Model->RecName == 0U)
			{
				throw FError("model '" + Model->NameText + "' has no name field to search by");
			}
			const std::string Field = NameToText(Model->RecName);
			All = FDomain{{.Field = Field, .OperatorCode = ST_ILIKE, .Value = FValue(Name)}} && Conditions;
		}
		if (Limit > 0)
		{
			All.Limit(NumberAs<uint32_t>(std::min(Limit, int64_t{UINT32_MAX}))); // an app may ask for more than there can be, meaning all
		}
		return All;
	}

	void DefineCommonMethods(FAppDef& App)
	{
		FModelBuilder(ModelDefOf(App, "base"))
			.Method(Base::Copy, [](TCall<FRecordset(FVals)>& Self, FVals Overrides)
		{ return CopyRecords(Self, Overrides); })
			.Method(Base::DefaultGet, [](TCall<FVals()>& Self)
		{ return DefaultValues(Self); })
			.Method(Base::NameSearch, [](TCall<FRecordset(std::string_view, FDomain, int64_t)>& Self, std::string_view Name, const FDomain& Conditions, int64_t Limit)
		{ return Base::Search(Self.Browse(nullptr, 0), SearchOfName(ClassOf(Self), Name, Conditions, Limit)); })
			.Method(Base::Onchange, [](TCall<FVals(FVals, std::string_view)>& Self, FVals Values, std::string_view Changed)
		{ return FormChanged(Self, Values, Changed); });
	}
} // namespace Strata::Core
