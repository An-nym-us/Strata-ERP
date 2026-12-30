// Describing the models, their fields and their methods to a client (ServerDescribe.h).
#include "server/ServerDescribe.h"
#include "Strata/Host.h"
#include "Strata/Sdk.h"
#include "Strata/Server.h"
#include "access/Access.h"
#include "basics/Values.h"
#include "basics/Version.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "models/ModelClass.h"
#include "models/Registry.h"
#include "server/ServerLive.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"
#include "storage/Store.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace Strata::Server
{

	namespace
	{

		const char* SigName(uint64_t Code) noexcept
		{
			switch (Code)
			{
				case ST_SIG_NOTHING:
					return "nothing";
				case ST_SIG_BOOL:
					return "boolean";
				case ST_SIG_INT:
					return "integer";
				case ST_SIG_FLOAT:
					return "float";
				case ST_SIG_TEXT:
					return "text";
				case ST_SIG_VALUE:
					return "value";
				case ST_SIG_VALS:
					return "values";
				case ST_SIG_RECORDS:
					return "records";
				case ST_SIG_DOMAIN:
					return "conditions";
				default:
					return "?";
			}
		}

		// Methods for code alone are not. Records cannot be passed as an argument from outside (the records a method runs on can).
		bool IsCallableFromOutside(const FModelClass* Model, uint32_t Method, const std::string& Name, uint64_t MethodSignature)
		{
			if (!RequirePointed(Model).OnlyForCode(Name, MethodName(Method)).empty())
			{
				return false;
			}
			const std::vector<uint64_t> Taken = ArgCodes(MethodSignature);
			return std::ranges::find(Taken, uint64_t{ST_SIG_RECORDS}) == Taken.end();
		}

		FJson ValJson(const FVal& Value)
		{
			switch (Value.Type)
			{
				case ST_BOOL:
					return Value.IntValue != 0;
				case ST_INT:
				case ST_REF:
					return Value.IntValue;
				case ST_FLOAT:
					return Value.FloatValue;
				case ST_STR:
					return Value.StringValue;
				case ST_DATE:
				case ST_DATETIME:
					return Value.Text();
				default:
					return nullptr;
			}
		}

		// What becomes of a link when its record is deleted (st_ondelete).
		const char* OnDeleteName(uint32_t Way) noexcept
		{
			if (Way == ST_OD_CASCADE)
			{
				return "cascade";
			}
			return Way == ST_OD_RESTRICT ? "restrict" : "set null";
		}

		// Where a field's records are: their model, and what a screen may do with them. A field is only described when
		// IsVisibleToUser lets it through, which needs a person asking: here and below FRequest::AskingEnv() is never none.
		void DescribeLink(FJson& Json, const Core::FField& Field)
		{
			if (Field.Comodel != 0U)
			{
				Json["model"] = NameToText(Field.Comodel);
				if ((Field.LinkedModel != nullptr) && Field.LinkedModel->bFiles)
				{ // how a screen shows it: a picture, one file, or any number
					static const st_name ImageMark = MakePermanentName("image");
					const bool bImage = std::ranges::find(Field.Marks, ImageMark) != Field.Marks.end();
					const char* const OneOrMore = Field.Type == ST_F_MANY2ONE ? "file" : "files";
					Json["file"] = bImage ? "image" : OneOrMore;
				}
				if (Field.Type == ST_F_MANY2ONE && (Field.LinkedModel != nullptr) && Core::IsOperationAllowed(FRequest::AskingEnv(), Field.LinkedModel, ST_PERM_READ))
				{ // the person asking may read such records: a screen can offer to open the one linked
					Json["open"] = true;
				}
				static const st_name PictureField = MakePermanentName("image_1920");
				// untested (>= as >): no model has its picture as its first field (res.partner's, which res.users has too, comes after the name)
				if ((Field.LinkedModel != nullptr) && Field.LinkedModel->Find(PictureField) >= 0)
				{ // people, mostly: they are shown with their face
					Json["pictured"] = true;
				}
				static const st_name ColorField = MakePermanentName("color");
				const Core::FField* const Color = (Field.LinkedModel != nullptr) ? Field.LinkedModel->FieldNamed(ColorField) : nullptr;
				if ((Color != nullptr) && Color->Type == ST_F_INT)
				{ // a tag, or a bar of a calendar, is drawn in the linked record's colour
					Json["colored"] = true;
				}
			}
			if (Field.Inverse != 0U)
			{
				Json["inverse"] = NameToText(Field.Inverse);
			}
			if (Field.Type == ST_F_MANY2ONE)
			{
				Json["on_delete"] = OnDeleteName(Field.Ondelete);
			}
		}

		// The choices of a selection field, worded for who asks.
		FJson ChoicesJson(const FModelClass* Model, const Core::FField& Field)
		{
			FJson Choices = FJson::array();
			for (const auto& [Value, Label] : Field.Selection)
			{
				const bool bModels = (Field.ModelsWith != 0U) || Field.Type == ST_F_REFERENCE;
				const FModelClass* const Target = bModels ? FRequest::AskingEnv()->ModelRegistry->Get(Core::FindPermanentName(Value)) : nullptr;
				if (bModels)
				{ // the models the person asking may link to: the others are not named
					if ((Target == nullptr) || !Core::IsOperationAllowed(FRequest::AskingEnv(), Target, ST_PERM_READ))
					{
						continue;
					}
				}
				FJson Choice = FJson::object();
				Choice["value"] = Value;
				Choice["label"] = (Field.ModelsWith != 0U) && (Target != nullptr) ? DeclaredText(Target, "model", Target->Description) : DeclaredText(Model, "selection." + NameToText(Field.Name) + "." + Value, Label);
				Choices.push_back(std::move(Choice));
			}
			return Choices;
		}

		// What a value of the field has to be.
		void DescribeLimits(FJson& Json, const Core::FField& Field)
		{
			if (Field.Digits >= 0)
			{
				Json["digits"] = Field.Digits;
			}
			if (Field.Size != 0U)
			{
				Json["size"] = Field.Size;
			}
			if (!Field.CurrencyField.empty())
			{
				Json["currency_field"] = Field.CurrencyField;
			}
			if (!Field.Domain.empty())
			{
				Json["domain"] = Field.Domain;
			}
		}

		// Whether every field a path like "order_id.name" goes through is there for the user: one that is not is not named.
		bool IsPathShown(const FModelClass* Model, std::string_view Path)
		{
			while ((Model != nullptr) && !Path.empty())
			{
				const size_t DotAt = Path.find('.');
				const Core::FField* const Step = Model->FieldNamed(FindPermanentName(std::string(Path.substr(0, DotAt))));
				if ((Step == nullptr) || !IsVisibleToUser(Model, *Step))
				{
					return false;
				}
				Model = Step->LinkedModel;
				Path = DotAt == std::string_view::npos ? std::string_view() : Path.substr(DotAt + 1);
			}
			return true;
		}

		// What a computed field is worked out from: what the user is told of it, as a field kept from them is not named (595).
		void DescribeComputed(FJson& Json, const FModelClass* Model, const Core::FField& Field)
		{
			Json["computed"] = true;
			Json["stored"] = Field.Stored();
			FJson& Depends = Json["depends"] = FJson::array();
			std::ranges::copy_if(Field.Depends, std::back_inserter(Depends), [Model](const std::string& Path)
			{ return IsPathShown(Model, Path); });
			std::string Related;
			for (const st_name Step : Field.Related)
			{
				Related += (Related.empty() ? "" : ".") + NameToText(Step);
			}
			if (!Related.empty() && IsPathShown(Model, Related))
			{
				Json["related"] = Related;
			}
		}

		// What to use in place of a field or method that a later version no longer has.
		void SayDeprecated(FJson& Json, std::string_view Kind, const std::string& Name)
		{
			if (std::string Text = Core::DeprecationOf(Kind, Name); !Text.empty())
			{
				Json["deprecated"] = std::move(Text);
			}
		}

		FJson FieldJson(const FModelClass* Model, const Core::FField& Field)
		{
			FJson Json = FJson::object();
			const std::string Name = NameToText(Field.Name);
			Json["name"] = Name;
			Json["type"] = TypeName(Field.Type);
			Json["label"] = DeclaredText(Model, "field." + Name, Field.Label);
			if (!Field.Help.empty())
			{
				Json["help"] = DeclaredText(Model, "help." + Name, Field.Help);
			}
			Json["required"] = Field.Required();
			Json["readonly"] = HasFlag(Field.Flags, ST_FF_READONLY);
			Core::FStorePath Through;
			const Core::FField& Kept = Core::KeptField(Model, Field, Through);
			Json["sortable"] = (!Kept.Computed() || Kept.Stored()) && Field.Type != ST_F_REFERENCE; // and grouped by: the database has it, and what it has is what is shown
			Json["searchable"] = !Kept.Computed() || Kept.Stored() || (Kept.SearchMethodId != 0U);
			DescribeLink(Json, Field);
			if (!Field.Selection.empty())
			{
				Json["selection"] = ChoicesJson(Model, Field);
			}
			if (Field.bHasDefault)
			{
				Json["default"] = ValJson(Field.DefaultValue);
			}
			if (const Core::FRegistry::FSetting* Setting = FRequest::AskingEnv()->ModelRegistry->SettingOf(Field.Name); (Setting != nullptr) && Setting->Model == Model)
			{ // a setting: whose it is (the database's, each company's, each user's), and that its value is never shown
				static constexpr std::array<const char*, 3> Levels{{"database", "company", "user"}};
				Json["level"] = Levels.at(static_cast<size_t>(Setting->Level));
				Json["secret"] = Setting->bSecret;
			}
			DescribeLimits(Json, Field);
			if (Field.Computed())
			{
				DescribeComputed(Json, Model, Field);
			}
			if (Field.bInherited)
			{
				Json["kept_on"] = NameToText(Field.ParentModel);
			}
			SayDeprecated(Json, "field", Model->NameText + "." + Name);
			if (IsAdministrator())
			{
				Json["apps"] = Field.Apps;
			}
			return Json;
		}

		FJson ModelSummary(const FModelClass* Model)
		{
			FJson Json = FJson::object();
			Json["model"] = Model->NameText;
			Json["description"] = DeclaredText(Model, "model", Model->Description);
			bool bAllShown = true;
			const std::string Order = Core::OrderShownTo(FRequest::AskingEnv(), Model, bAllShown); // no name of a field kept from the user (S3)
			Json["order"] = Order.empty() ? "id" : Order;
			Json["abstract"] = Model->bAbstract;
			Json["transient"] = Model->bTransient;
			SayDeprecated(Json, "model", Model->NameText);
			return Json;
		}

		// The methods a model has, its apps' helpers too: "remote" says which may be called from outside.
		FJson MethodsJson(const FModelClass* Model)
		{
			FJson Methods = FJson::array();
			for (uint32_t Id = 1; Id < Model->Chains.Num(); ++Id)
			{
				if (!Model->Chains.Has(Id))
				{
					continue;
				}
				const uint64_t MethodSignature = MethodSig(Id);
				const std::string Name = NameToText(MethodName(Id));
				FJson Method = FJson::object();
				Method["name"] = Name;
				FJson Args = FJson::array();
				for (const uint64_t Code : ArgCodes(MethodSignature))
				{
					Args.push_back(SigName(Code));
				}
				Method["args"] = std::move(Args);
				Method["returns"] = SigName(MethodSignature & 15U);
				Method["remote"] = IsCallableFromOutside(Model, Id, Name, MethodSignature);
				SayDeprecated(Method, "method", Model->NameText + "." + Name);
				if (IsAdministrator())
				{
					Method["apps"] = Model->Chains.AppsOf(Id); // newest override first
				}
				Methods.push_back(std::move(Method));
			}
			return Methods;
		}

	} // namespace

	std::vector<uint64_t> ArgCodes(uint64_t MethodSignature)
	{
		std::vector<uint64_t> Codes;
		for (MethodSignature >>= 4U; MethodSignature != 0U; MethodSignature >>= 4U)
		{
			Codes.push_back(MethodSignature & 15U);
		}
		return Codes;
	}

	FJson ModelsJson(const FRequest& ClientRequest)
	{
		FJson Out = FJson::array();
		for (const auto& Model : ClientRequest.Env()->ModelRegistry->AllModels())
		{
			if (Core::KnowsModel(ClientRequest.Env(), Model.get()))
			{
				Out.push_back(ModelSummary(Model.get()));
			}
		}
		return Out;
	}

	FJson MayJson(const FModelClass* Model)
	{
		FJson Json = FJson::object();
		Json["create"] = (FRequest::AskingEnv() != nullptr) && Core::IsOperationAllowed(FRequest::AskingEnv(), Model, ST_PERM_CREATE);
		Json["write"] = (FRequest::AskingEnv() != nullptr) && Core::IsOperationAllowed(FRequest::AskingEnv(), Model, ST_PERM_WRITE);
		Json["unlink"] = (FRequest::AskingEnv() != nullptr) && Core::IsOperationAllowed(FRequest::AskingEnv(), Model, ST_PERM_UNLINK);
		return Json;
	}

	FJson ModelJson(const FModelClass& Model)
	{
		FJson Json = ModelSummary(&Model);
		Json["may"] = MayJson(&Model);
		if ((Model.RecName != 0U) && IsVisibleToUser(&Model, Model.Fields.at(Model.RequireSlot(Model.RecName))))
		{ // one that is not there for the person asking is not named either
			Json["name_field"] = NameToText(Model.RecName);
		}
		FJson Fields = FJson::array();
		for (const Core::FField& Field : Model.Fields)
		{
			if (IsVisibleToUser(&Model, Field))
			{ // a field that is not there for the person asking is not described
				Fields.push_back(FieldJson(&Model, Field));
			}
		}
		Json["fields"] = std::move(Fields);
		Json["methods"] = MethodsJson(&Model);
		return Json;
	}

	FJson InfoJson(const FRequest& ClientRequest)
	{
		FJson Json = FJson::object();
		Json["name"] = "strata";
		Json["version"] = Core::StrataVersion;
		Json["interface"] = STRATA_ABI_VERSION;
		if (IsAdministrator())
		{
			FJson Apps = FJson::array();
			for (const FAppDef* AppDef : ClientRequest.Env()->ModelRegistry->AllApps())
			{
				Apps.push_back(AppDef->Name);
			}
			Json["installed"] = std::move(Apps);
		}
		Json["default_limit"] = DefaultLimit;
		const FModelClass* const Inbox = ClientRequest.Env()->ModelRegistry->Get(FindPermanentName("mail.notification"));
		Json["inbox"] = (Inbox != nullptr) && IsOperationAllowed(ClientRequest.Env(), Inbox, ST_PERM_READ); // whether the top bar's bell and clock have something to show this person
		Json["screens"] = MarkOfScreens(ClientRequest.Env());                                               // to ask with whether any screen's XML was changed since (POST /api/live)
		Json["languages"] = Host::Languages();                                                              // those the apps have texts for, besides the one they are written in
		return Json;
	}

} // namespace Strata::Server
