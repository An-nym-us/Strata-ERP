// What a client sent, turned into values: every name looked up, every value converted to its field's type.
#include "server/ServerInput.h"
#include "Strata/Sdk.h"
#include "access/Access.h"
#include "basics/Crypto.h"
#include "basics/OutsideJson.h"
#include "basics/Values.h"
#include "basics/WorkMeasure.h"
#include "models/Definitions.h"
#include "models/Field.h"
#include "records/Environment.h"
#include "server/ServerFiles.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace Strata::Server
{

	namespace
	{
		// The most record ids one list of a request may name: each one takes a row in memory. More are reached by conditions,
		// which the database works through.
		constexpr size_t MostIdsInRequest = 1000000;

		// A text kept for as long as the request is worked on.
		std::string_view KeptFor(const FRequest& ClientRequest, std::string_view Text)
		{
			const st_blob& Kept = RequirePointed(ClientRequest.Env()->Blob(Text));
			return {std::data(Kept.data), Kept.len};
		}

		void RequireFewEnoughIds(const FJson& List, const std::string& What)
		{
			if (List.size() > MostIdsInRequest)
			{
				RefuseRequest(400, What + " names at most " + std::to_string(MostIdsInRequest) + " records; reach more with search conditions");
			}
		}

		// The most commands ([4, id] and the like) the lists of one request give together, those on the lines of a list counted,
		// each once for every record it is carried out for: each writes by itself, and a million of the shortest held a thread
		// for seconds (547).
		constexpr size_t MostCommandsInRequest = 50000;
		// The most fields an order names: the database reads each of them against all before it, and does not look at its clock (483).
		constexpr std::ptrdiff_t MostInOrder = 32;

		// A record a request links to must be one its user may read: a link is not a way to reach
		// a record the rules hide, nor to learn that it exists (the refusal reads as for a missing one).
		void RequireLinkable(const FRequest& ClientRequest, FModelClass* Target, const std::vector<st_id>& Ids)
		{
			if (Target == nullptr)
			{
				return;
			}
			if (Target->bFiles)
			{
				RequireFilesSeen(ClientRequest, Ids);
				return;
			}
			Core::RequireRight(ClientRequest.Env(), Target, ST_PERM_READ);
			Core::RequireRows(ClientRequest.Env(), Target, ST_PERM_READ, Ids);
		}

		st_value IdList(FRequest& ClientRequest, const FJson& Json, const std::string& What, uint32_t Type = ST_IDS)
		{
			if (!Json.is_array())
			{
				RefuseRequest(400, What + " expects a list of record ids");
			}
			RequireFewEnoughIds(Json, What);
			std::vector<st_id>& List = ClientRequest.NewIds();
			for (const FJson& Item : Json)
			{
				const std::optional<int64_t> Id = Core::WholeNumberIn(Item);
				if (!Id)
				{
					RefuseRequest(400, What + " expects a list of record ids");
				}
				List.push_back(*Id);
			}
			return FValue::Ids(List.data(), NumberAs<uint32_t>(List.size()), Type).Raw;
		}

		void CountCommands(FRequest& ClientRequest, size_t More, const std::string& What)
		{
			if (ClientRequest.CountCommands(More) > MostCommandsInRequest)
			{
				RefuseRequest(400, What + ": one request gives at most " + std::to_string(MostCommandsInRequest) + " commands, each counted for every record it changes; link many records with one list of their ids, and send the rest in another request");
			}
		}

		// The records a list links to at once, counted for every record that gets the list. For one record it is one statement;
		// for several, one each, which counts as a command.
		st_value LinkList(FRequest& ClientRequest, const FJson& Json, const std::string& What, uint32_t Type = ST_IDS)
		{
			const st_value List = IdList(ClientRequest, Json, What, Type);
			if (ClientRequest.ReadsValuesFor() > 1)
			{
				CountCommands(ClientRequest, 1, What);
				if (ClientRequest.CountLinks(List.len) > MostIdsInRequest)
				{
					RefuseRequest(400, What + ": one request makes at most " + std::to_string(MostIdsInRequest) + " links, the list counted for every record it is given to; send the rest in another request");
				}
			}
			return List;
		}

		// Whether such a command has all it needs; false for one there is none of. `Size`: how many things stand in its list.
		constexpr bool IsWholeCommand(int64_t OperatorCode, bool bHasId, bool bHasValues, size_t Size) noexcept
		{
			switch (OperatorCode)
			{
				case ST_CMD_CREATE:
					return bHasValues;
				case ST_CMD_UPDATE:
					return bHasId && bHasValues;
				case ST_CMD_DELETE:
				case ST_CMD_UNLINK:
				case ST_CMD_LINK:
					return bHasId;
				case ST_CMD_SET:
					return Size == 3;
				default:
					return OperatorCode == ST_CMD_CLEAR;
			}
		}

		// One change of a list of records: [4, id] and the like. The records it names that its user must be able to read are
		// added to `Named`, for the list to ask about all at once.
		st_command CommandFrom(FRequest& ClientRequest, const Core::FField& Field, const FJson& Item, const std::string& What, std::vector<st_id>& Named)
		{
			const std::string Shape = What + " takes a list of record ids, or commands: [0, 0, {values}] creates, [1, id, {values}] updates, [2, id] deletes, [3, id] takes out, "
			                                 "[4, id] puts in, [5] empties, [6, 0, [ids]] replaces";
			const std::optional<int64_t> Operator = Item.is_array() && !Item.empty() ? Core::WholeNumberIn(Item[0]) : std::nullopt;
			if (!Operator)
			{
				RefuseRequest(400, Shape);
			}
			st_command Command{};
			const int64_t OperatorCode = *Operator;
			Command.op = NumberCutTo<uint32_t>(OperatorCode); // one there is none of is refused below
			const int64_t Id = Item.size() >= 2 ? Core::WholeNumberIn(Item[1]).value_or(0) : 0;
			const bool bHasId = Id > 0;
			const bool bHasValues = Item.size() == 3 && Item[2].is_object();
			if (Field.LinkedModel->bFiles && OperatorCode <= ST_CMD_DELETE)
			{
				RefuseRequest(400, What + " holds files: put them in with [4, id] and take them out with [3, id]");
			}
			if (!IsWholeCommand(OperatorCode, bHasId, bHasValues, Item.size()))
			{
				RefuseRequest(400, Shape);
			}
			if (OperatorCode == ST_CMD_SET)
			{
				const st_value List = LinkList(ClientRequest, Item[2], What);
				Command.ids = Detail::IdsIn(List).data();
				Command.n = List.len;
				const std::vector<st_id> Listed = Core::IdsIn(List);
				Named.insert(Named.end(), Listed.begin(), Listed.end());
			}
			else if (OperatorCode == ST_CMD_UNLINK)
			{
				Command.id = Id; // nothing is refused, as for {"remove": [id]}: what may be taken out is settled where links are written (EnvLinks.cpp)
			}
			else if (OperatorCode != ST_CMD_CREATE && OperatorCode != ST_CMD_CLEAR)
			{
				Command.id = Id;
				Named.push_back(Command.id);
			}
			if (OperatorCode == ST_CMD_CREATE || OperatorCode == ST_CMD_UPDATE)
			{
				Command.vals = ValsFrom(ClientRequest, Field.LinkedModel, Item[2], What).Raw();
			}
			return Command;
		}

		// Changes to the records of a to-many field, written as Odoo writes them. Every record they name, but to take it out,
		// is one the user may read: what a form is told while it is filled in is worked out from them, before any right to write is asked.
		// The model it links to is there, the registry refuses a to-many field to a model no installed app defines; but in an
		// abstract model, whose methods can be given values, it is never looked up.
		st_value CommandList(FRequest& ClientRequest, const Core::FField& Field, const FJson& Json, const std::string& What)
		{
			if (Field.LinkedModel == nullptr)
			{
				RefuseRequest(400, What + " is a list of an abstract model, which holds no records");
			}
			CountCommands(ClientRequest, Json.size(), What);
			auto* Commands = static_cast<st_command*>(ClientRequest.Env()->Arena.Alloc(sizeof(st_command) * Json.size()));
			auto Next = Detail::ListOf(Commands, Json.size()).begin();
			std::vector<st_id> Named;
			for (const FJson& Item : Json)
			{
				*Next++ = CommandFrom(ClientRequest, Field, Item, What, Named);
			}
			RequireLinkable(ClientRequest, Field.LinkedModel, Named);
			return Detail::PointerValue<ST_COMMANDS>(Commands, NumberAs<uint32_t>(Json.size()));
		}

		// A reference: "res.partner,5", or the {"model": ..., "id": ...} that reading the field gives.
		st_value ReferredFrom(const FRequest& ClientRequest, const Core::FField& Field, const FJson& Json, const std::string& What)
		{
			Core::FReferred To;
			const auto Part = [&](const char* Name)
			{ return Json.is_object() ? Json.value(Name, FJson()) : FJson(); };
			const std::optional<int64_t> Id = Core::WholeNumberIn(Part("id"));
			if (const FJson Model = Part("model"); Model.is_string() && Id)
			{
				To.Model = Model.get<std::string>();
				To.Id = *Id;
			}
			else if (!Json.is_string() || !Core::FReferred::Parse(Json.get_ref<const std::string&>(), To))
			{
				RefuseRequest(400, What + R"( expects a model and a record id: {"model": "res.partner", "id": 5})");
			}
			Core::RequireReferable(ClientRequest.Env(), Field, To);
			return FValue(KeptFor(ClientRequest, To.Text())).Raw;
		}

		// Records for a list: all of them, what to add or remove, or Odoo's commands.
		st_value ListFrom(FRequest& ClientRequest, const Core::FField& Field, const FJson& Json, const std::string& What)
		{
			if (Json.is_object())
			{
				if (Json.size() == 1 && Json.contains("add"))
				{
					const st_value List = LinkList(ClientRequest, Json["add"], What, ST_IDS_ADD);
					RequireLinkable(ClientRequest, TargetOf(ClientRequest, Field), Core::IdsIn(List));
					return List;
				}
				if (Json.size() == 1 && Json.contains("remove"))
				{
					return LinkList(ClientRequest, Json["remove"], What, ST_IDS_REMOVE);
				}
				RefuseRequest(400, What + R"( expects a list of record ids, or {"add": [...]} or {"remove": [...]})");
			}
			if (Json.is_array() && !Json.empty() && Json[0].is_array())
			{
				return CommandList(ClientRequest, Field, Json, What);
			}
			const st_value List = LinkList(ClientRequest, Json, What);
			RequireLinkable(ClientRequest, TargetOf(ClientRequest, Field), Core::IdsIn(List));
			return List;
		}

		// A link: a record id, or the {"id": ..., "name": ...} that reading the field gives.
		st_value LinkFrom(const FRequest& ClientRequest, const Core::FField& Field, const FJson& Json, const std::string& What)
		{
			const std::optional<int64_t> Linked = Core::WholeNumberIn(Json.is_object() && Json.contains("id") ? Json["id"] : Json);
			if (!Linked)
			{
				RefuseRequest(400, What + " expects a record id");
			}
			if (*Linked <= 0)
			{
				return st_value{};
			}
			RequireLinkable(ClientRequest, TargetOf(ClientRequest, Field), {*Linked});
			return FValue::Ref(*Linked).Raw;
		}

		std::string BytesFrom(const FJson& Json, const std::string& What)
		{
			std::string Bytes;
			if (!Json.is_string() || !Core::Crypto::FromBase64(Json.get_ref<const std::string&>(), Core::Crypto::EBase64::Standard, Bytes))
			{
				RefuseRequest(400, What + " expects its bytes as base64 text");
			}
			return Bytes;
		}

		// A value for one field, as create and write take it.
		st_value ForField(FRequest& ClientRequest, const FModelClass* Model, const Core::FField& Field, const FJson& Json)
		{
			const std::string What = "field '" + Model->NameText + "." + NameToText(Field.Name) + "'";
			if (Json.is_null())
			{
				return st_value{};
			}
			const auto Keep = [&](const std::string& Bytes)
			{ return KeptFor(ClientRequest, Bytes); };
			switch (Field.Type)
			{
				case ST_F_ONE2MANY:
				case ST_F_MANY2MANY:
					return ListFrom(ClientRequest, Field, Json, What);
				case ST_F_BOOL:
					return BooleanFrom(Json, What);
				case ST_F_INT:
					return WholeNumberFrom(Json, What);
				case ST_F_FLOAT:
				case ST_F_MONETARY:
					return NumberFrom(Json, What);
				case ST_F_DATE:
					return TextFrom(Json, What, "a date, like \"2026-12-31\"");
				case ST_F_DATETIME:
					return TextFrom(Json, What, "a date and time, like \"2026-12-31 23:59:59\"");
				case ST_F_BINARY:
					return FValue::Bytes(Keep(BytesFrom(Json, What))).Raw;
				case ST_F_JSON: // any JSON, given as itself and not as text holding it
					return FValue(Keep(Json.dump())).Raw;
				case ST_F_MANY2ONE:
					return LinkFrom(ClientRequest, Field, Json, What);
				case ST_F_REFERENCE:
					return ReferredFrom(ClientRequest, Field, Json, What);
				default:
					return TextFrom(Json, What);
			}
		}

		// The model a search goes on to through a link, none where the field is no link. Whether its records may be read is asked before
		// anything after it is looked at: what is wrong with that would tell which fields such records have (600).
		const FModelClass* SearchedThrough(const FRequest& ClientRequest, const Core::FField& Field)
		{
			const FModelClass* const Model = TargetOf(ClientRequest, Field);
			if (Model != nullptr)
			{
				Core::RequireRight(ClientRequest.Env(), Model, ST_PERM_READ);
			}
			return Model;
		}

		// A search path names a field, "id", or a walk through links ("line_ids.price").
		// It is checked here so that only names the models really have are ever kept. Gives the last field (none for "id").
		const Core::FField* CheckPath(const FRequest& ClientRequest, const FModelClass* Model, std::string_view Path)
		{
			for (size_t Depth = 0;; ++Depth)
			{
				if (Depth == Core::MostPathFields)
				{
					RefuseRequest(400, "a search path goes through at most " + std::to_string(Core::MostPathFields) + " fields");
				}
				const size_t DotAt = Path.find('.');
				const std::string_view Head = Path.substr(0, DotAt);
				if (Head == "id" && DotAt == std::string_view::npos)
				{
					return nullptr;
				}
				const Core::FField& Field = FieldOf(Model, Head);
				if (DotAt == std::string_view::npos)
				{
					return &Field;
				}
				// review: FieldOf refuses hidden fields, but not the records a path leads through: whether the number found tells of hidden ones
				Model = SearchedThrough(ClientRequest, Field);
				if (Model == nullptr)
				{
					RefuseRequest(400, "'" + NameForMessage(Head) + "' does not lead to other records, so nothing can follow it in a search path");
				}
				Path = Path.substr(DotAt + 1);
			}
		}

		st_op OpFrom(const FJson& Json)
		{
			const auto& Text = Json.get_ref<const std::string&>();
			const std::optional<st_op> OperatorCode = Core::OperatorNamed(Text);
			if (!OperatorCode)
			{
				RefuseRequest(400, "'" + NameForMessage(Text) + "' is not a search operator; " + Core::OperatorsToUse);
			}
			return *OperatorCode;
		}

		// Reads search conditions, as Odoo writes them, into a domain one after the other.
		class FConditionReader
		{
		public:
			// `InTaken`: how many conditions were read so far, in this list and those it stands within.
			FConditionReader(FRequest& InRequest, const FModelClass* InModel, FDomain& InDomain, size_t& InTaken, int InDepth = 0) noexcept
				: ClientRequest(&InRequest), Model(InModel), Domain(&InDomain), Taken(&InTaken), Depth(InDepth)
			{
			}

			// "|" and "&" apply to the next two conditions, "!" to the next one.
			void Take(const FJson& Item)
			{
				CountMore(1);
				if (Owed == 0)
				{
					Owed = 1;
				}
				if (Item.is_string())
				{
					TakeSign(Item.get_ref<const std::string&>());
					return;
				}
				--Owed;
				if (!Item.is_array() || Item.size() != 3 || !Item[0].is_string() || !Item[1].is_string())
				{
					RefuseRequest(400, R"(a search condition is [field, operator, value], like ["name", "=", "Ada"])");
				}
				const auto& Path = Item[0].get_ref<const std::string&>();
				const Core::FField* Last = CheckPath(*ClientRequest, Model, Path);
				const st_op OperatorCode = OpFrom(Item[1]);
				if (OperatorCode == ST_ANY || OperatorCode == ST_NOT_ANY)
				{
					TakeLinked(Path, Last, OperatorCode == ST_NOT_ANY, Item[2]);
					return;
				}
				TakeCondition(Path, OperatorCode, Item[2]);
			}

			void RequireComplete() const
			{
				if (Owed != 0)
				{
					RefuseRequest(400, R"(the search conditions are incomplete: a "|", "&" or "!" has nothing after it to apply to)");
				}
			}

		private:
			// Refused before they are read, not once they are all made: a request holds millions of them (547).
			void CountMore(size_t More)
			{
				*Taken += More;
				Core::RequireFewConditions(*Taken);
			}

			void TakeSign(const std::string& Sign)
			{
				if (Sign != "|" && Sign != "&" && Sign != "!")
				{
					RefuseRequest(400, R"(between search conditions only "|" (or), "&" (and) and "!" (not) may stand, each before what it applies to)");
				}
				if (Sign == "|")
				{
					Domain->Operator(ST_OR);
				}
				else
				{
					Domain->Operator(Sign == "&" ? ST_AND : ST_NOT);
				}
				Owed += Sign == "!" ? 0 : 1;
			}

			void TakeCondition(const std::string& Path, st_op OperatorCode, const FJson& Given)
			{
				const std::string What = "the value searched for in '" + NameForMessage(Path) + "'";
				const bool bLists = OperatorCode == ST_IN || OperatorCode == ST_NOT_IN;
				bool bValues = false; // a list of texts or other values, rather than of record ids
				for (size_t Index = 0; bLists && Given.is_array() && Index < Given.size(); ++Index)
				{
					bValues = bValues || !Given[Index].is_number_integer(); // untested (always so): numbers searched for one by one find the same
				}
				if (bValues)
				{
					TakeOneOf(Path, OperatorCode == ST_NOT_IN, Given, What);
					return;
				}
				// One id may stand for a list of one, as Odoo has it: ["user_ids", "in", 7].
				const bool bIds = bLists ? !Given.is_number_integer() : ((OperatorCode == ST_CHILD_OF || OperatorCode == ST_PARENT_OF) && Given.is_array());
				Domain->WhereNamed(MakeRequestName(Path), OperatorCode, FValue(bIds ? IdList(*ClientRequest, Given, What) : ValueOfAnyType(*ClientRequest, Given, What)));
			}

			// "Some record the path leads to meets these conditions" (or none does), read on the model it leads to.
			void TakeLinked(const std::string& Path, const Core::FField* Last, bool bNone, const FJson& Given)
			{
				const FModelClass* const Linked = (Last != nullptr) ? SearchedThrough(*ClientRequest, *Last) : nullptr;
				if (Linked == nullptr)
				{
					RefuseRequest(400, "'" + NameForMessage(Path) + "' does not lead to other records, so \"any\" cannot be used on it");
				}
				if (!Given.is_array())
				{
					RefuseRequest(400, R"(after "any" come search conditions on the records it leads to, a list like [["name", "=", "Ada"]])");
				}
				if (Depth == 8)
				{
					RefuseRequest(400, "search conditions go through \"any\" at most 8 times within one another");
				}
				FDomain Conditions;
				FConditionReader Reader(*ClientRequest, Linked, Conditions, *Taken, Depth + 1);
				for (const FJson& Item : Given)
				{
					Reader.Take(Item);
				}
				Reader.RequireComplete();
				Domain->WhereLinkedNamed(MakeRequestName(Path), bNone, Conditions);
			}

			// One of these values, or none of them: one condition, however many there are.
			void TakeOneOf(const std::string& Path, bool bNone, const FJson& Values, const std::string& What)
			{
				if (Values.size() > MostIdsInRequest)
				{
					RefuseRequest(400, What + " is one of at most " + std::to_string(MostIdsInRequest) + " values");
				}
				if (bNone)
				{
					Domain->Operator(ST_NOT);
				}
				std::vector<st_value>& List = ClientRequest->NewValues();
				for (const FJson& One : Values)
				{
					st_value Value = ValueOfAnyType(*ClientRequest, One, What);
					if (Value.type == ST_STR)
					{
						Value = Detail::TextValue(KeptFor(*ClientRequest, Detail::TextIn(Value)));
					}
					List.push_back(Value);
				}
				Domain->WhereNamed(MakeRequestName(Path), ST_IN, FValue(Detail::PointerValue<Core::ListOfValues>(List.data(), NumberAs<uint32_t>(List.size()))));
			}

			FRequest* ClientRequest;
			const FModelClass* Model;
			FDomain* Domain;
			size_t* Taken;
			int Depth;        // how many "any" this reader stands within
			int64_t Owed = 0; // conditions still to come for the "|", "&" and "!" read so far
		};

	} // namespace

	FJson ReadBody(const std::string& Body, bool bThrow)
	{
		Core::FWorkMeasure::CountAsked(Body);
		return Core::ReadOutsideJson(Body, bThrow);
	}

	FJson ParseBody(const std::string& Body)
	{
		FJson In = FJson::object();
		if (Body.find_first_not_of(" \t\r\n") == std::string::npos)
		{
			return In;
		}
		try
		{
			In = ReadBody(Body, true);
		}
		catch (const FJson::parse_error& Exception)
		{
			RefuseRequest(400, "the request body is not valid JSON (the problem is at character " + std::to_string(Exception.byte) + ")");
		}
		if (!In.is_object())
		{
			RefuseRequest(400, "the request body must be a JSON object, like {\"ids\": [1]}");
		}
		return In;
	}

	std::optional<int64_t> NumberUnder(const FJson& In, const char* Key, int64_t Most, const char* Expected)
	{
		if (!In.contains(Key))
		{
			return std::nullopt;
		}
		const std::optional<int64_t> Number = Core::WholeNumberIn(In[Key]);
		if (!Number || *Number < 0 || *Number > Most)
		{
			RefuseRequest(400, Expected);
		}
		return Number;
	}

	st_value BooleanFrom(const FJson& Json, const std::string& What)
	{
		if (!Json.is_boolean())
		{
			RefuseRequest(400, What + " expects true or false");
		}
		return FValue(Json.get<bool>()).Raw;
	}

	st_value WholeNumberFrom(const FJson& Json, const std::string& What)
	{
		const std::optional<int64_t> Number = Core::WholeNumberIn(Json);
		if (!Number)
		{
			RefuseRequest(400, What + (Json.is_number_integer() ? " expects a whole number up to 9223372036854775807" : " expects a whole number"));
		}
		return FValue(*Number).Raw;
	}

	st_value NumberFrom(const FJson& Json, const std::string& What)
	{
		if (!Json.is_number())
		{
			RefuseRequest(400, What + " expects a number");
		}
		return FValue(Json.get<double>()).Raw;
	}

	st_value TextFrom(const FJson& Json, const std::string& What, const char* Expected)
	{
		if (!Json.is_string())
		{
			RefuseRequest(400, What + " expects " + Expected);
		}
		return FValue(std::string_view(Json.get_ref<const std::string&>())).Raw;
	}

	st_value ValueOfAnyType(FRequest& ClientRequest, const FJson& Json, const std::string& What)
	{
		if (Json.is_null())
		{
			return st_value{};
		}
		if (Json.is_boolean())
		{
			return FValue(Json.get<bool>()).Raw;
		}
		if (Json.is_number_integer())
		{
			return WholeNumberFrom(Json, What);
		}
		if (Json.is_number())
		{
			return FValue(Json.get<double>()).Raw;
		}
		if (Json.is_string())
		{
			return TextFrom(Json, What);
		}
		if (Json.is_array())
		{
			return IdList(ClientRequest, Json, What);
		}
		RefuseRequest(400, What + " cannot be an object");
	}

	// The owner, night 1. Every value a client sends to be saved comes through here: created, written, copied, imported,
	// given to a method, on a line of a list, or a place in an order. A worked-out field has a refusal of its own, and what
	// a client says of who made or changed a record is left aside without a word, both in the core.
	void RequireSettable(const FRequest& ClientRequest, const FModelClass* Model, const Core::FField& Field)
	{
		if (!ClientRequest.IsForm() && Field.IsReadOnly() && (!Field.Computed() || Field.bEndsReadOnly) && !RequirePointed(Model).IsKeptByHost(NumberAs<int>(Field.Slot)))
		{
			throw FError("'" + Field.Label + "' on " + Model->Description + " is read-only: it cannot be set from outside");
		}
	}

	FVals ValsFrom(FRequest& ClientRequest, const FModelClass* Model, const FJson& Json, const std::string& What)
	{
		if (!Json.is_object())
		{
			RefuseRequest(400, What + R"( must be an object of field names and values, like {"name": "Ada"})");
		}
		FVals Vals(GApi->vals_new(ClientRequest.Env()->Raw()));
		for (auto FoundEntry = Json.begin(); FoundEntry != Json.end(); ++FoundEntry)
		{
			const Core::FField& Field = FieldOf(Model, FoundEntry.key());
			RequireSettable(ClientRequest, Model, Field);
			GApi->vals_set(Vals.Raw(), Field.Name, ForField(ClientRequest, Model, Field, FoundEntry.value()));
		}
		return Vals;
	}

	FDomain& DomainFrom(FRequest& ClientRequest, const FModelClass* Model, const FJson& Json, uint32_t Limit)
	{
		FDomain& Domain = ClientRequest.NewDomain();
		if (!Json.is_null())
		{
			if (!Json.is_array())
			{
				RefuseRequest(400, R"(search conditions are a list, like [["name", "=", "Ada"]])");
			}
			size_t Taken = 0;
			FConditionReader Conditions(ClientRequest, Model, Domain, Taken);
			for (const FJson& Item : Json)
			{
				Conditions.Take(Item);
			}
			Conditions.RequireComplete();
		}
		Domain.Limit(Limit);
		return Domain;
	}

	FDomain& DomainUnder(FRequest& ClientRequest, const FModelClass* Model, const FJson& In, uint32_t Limit)
	{
		const FJson Everything; // no conditions
		FDomain& Domain = DomainFrom(ClientRequest, Model, In.contains("domain") ? In["domain"] : Everything, Limit);
		if (In.contains("active_test") && In["active_test"] == false) // untested (without "In.contains("active_test")"): what is not there is not false either
		{
			Domain.WithArchived();
		}
		return Domain;
	}

	const std::string& OrderText(const FJson& In, const char* Like)
	{
		const FJson& Order = In["order"];
		if (!Order.is_string())
		{
			RefuseRequest(400, std::string(R"("order" is text, like ")") + Like + "\"");
		}
		const auto& Text = Order.get_ref<const std::string&>();
		if (std::ranges::count(Text, ',') >= MostInOrder)
		{
			RefuseRequest(400, "\"order\" names at most " + std::to_string(MostInOrder) + " fields");
		}
		return Text;
	}

	void OrderFrom(FDomain& Domain, const FJson& In)
	{
		if (In.contains("order"))
		{
			const std::string& Order = OrderText(In, "name desc, id");
			try
			{
				Domain.OrderBy(Order, &MakeRequestName);
			}
			catch (const FError& Exception)
			{
				RefuseRequest(400, Exception.what());
			}
		}
	}

	namespace
	{
		// Each id once, where it first stood.
		void DropRepeated(std::vector<st_id>& Ids)
		{
			std::unordered_set<st_id> Named;
			std::erase_if(Ids, [&Named](st_id Id)
			{ return !Named.insert(Id).second; });
		}
	} // namespace

	std::vector<st_id> IdsFrom(const FJson& In, bool bRequired)
	{
		std::vector<st_id> Ids;
		if (!In.contains("ids"))
		{
			if (bRequired)
			{
				RefuseRequest(400, "\"ids\" is missing: the list of record ids this applies to");
			}
			return Ids;
		}
		const FJson& Json = In["ids"];
		if (!Json.is_array())
		{
			RefuseRequest(400, "\"ids\" is a list of record ids");
		}
		RequireFewEnoughIds(Json, "\"ids\"");
		for (const FJson& Item : Json)
		{
			const std::optional<int64_t> Id = Core::WholeNumberIn(Item);
			if (!Id || *Id <= 0)
			{
				RefuseRequest(400, "\"ids\" is a list of record ids");
			}
			Ids.push_back(*Id);
		}
		DropRepeated(Ids);
		return Ids;
	}

	FRecordset RecordsFrom(const FRequest& ClientRequest, FModelClass* Model, const FJson& In, bool bRequired)
	{
		const std::vector<st_id> Ids = IdsFrom(In, bRequired);
		Core::FEnv& Env = RequirePointed(ClientRequest.Env());
		Core::FCache* const Cache = Env.Cache(Model);
		Core::RequireRoomFor(&Env, Cache, Ids.size());
		return {Env.Raw(), Browse(&Env, Cache, Ids.data(), NumberAs<uint32_t>(Ids.size()))};
	}

	void RefuseUnknownKeys(const FJson& In, std::initializer_list<const char*> Known, const char* Action)
	{
		for (auto FoundEntry = In.begin(); FoundEntry != In.end(); ++FoundEntry)
		{
			if (std::ranges::none_of(Known, [&](const char* Key)
			{ return FoundEntry.key() == Key; }))
			{
				std::string List;
				for (const char* Key : Known)
				{
					List += (List.empty() ? "" : ", ") + std::string("\"") + Key + "\"";
				}
				RefuseRequest(400, "'" + NameForMessage(FoundEntry.key()) + "' is not understood by " + Action + ", which takes " + List);
			}
		}
	}

} // namespace Strata::Server
