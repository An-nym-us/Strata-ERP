// Values on their way out to a client, as JSON (ServerOutput.h).
#include "server/ServerOutput.h"
#include "Strata/Sdk.h"
#include "access/Access.h"
#include "basics/Crypto.h"
#include "basics/OutsideJson.h"
#include "basics/Values.h"
#include "basics/WorkMeasure.h"
#include "models/Field.h"
#include "models/Registry.h"
#include "records/Environment.h"
#include "server/ServerFiles.h"
#include "server/ServerReply.h"
#include "server/ServerRequest.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Server
{

	namespace
	{

		// The value of one field of one record; what went wrong working it out is thrown.
		st_value CellValue(FRequest& ClientRequest, FCache* Cache, uint32_t Row, uint32_t Slot)
		{
			st_value Value = Detail::NoValue();
			if (!CellGet(ClientRequest.Env(), Cache, Row, Slot, &Value))
			{
				ClientRequest.ThrowPendingError();
			}
			return Value;
		}

		// The files a field holds: whoever may see the record may see them, so nothing more is asked.
		FJson FilesValue(FRequest& ClientRequest, FCache* Cache, uint32_t Row, const Core::FField& Field)
		{
			FJson Out = FJson::array();
			const st_value Value = CellValue(ClientRequest, Cache, Row, Field.Slot);
			if (!IsMany(Field.Type))
			{
				Out = Value.type == ST_NULL ? FJson(nullptr) : FileJson(ClientRequest, Detail::WholeIn(Value));
				return Out;
			}
			for (const st_id File : Value.type == ST_IDS ? Core::IdsIn(Value) : std::vector<st_id>())
			{
				Out.push_back(FileJson(ClientRequest, File));
			}
			return Out;
		}

		// The ids a list of links holds of the records its reader may read and that are not archived.
		FJson ReadableLinks(FRequest& ClientRequest, FCache* Cache, uint32_t Row, uint32_t Slot)
		{
			const st_rs Mine = Core::ReadLinked(ClientRequest.Env(), Cache, Row, Slot);
			if (!ClientRequest.Env()->Error.empty())
			{
				ClientRequest.ThrowPendingError();
			}
			FJson Out = FJson::array();
			for (const uint32_t Linked : Detail::RowsOf(Mine))
			{
				Out.push_back(Core::CacheOf(Mine.cache)->Ids.at(Linked));
			}
			return Out;
		}

		// A link to one record: its id, and its name when its model is there.
		FJson LinkJson(FRequest& ClientRequest, const Core::FField& Field, st_id Linked)
		{
			FJson Link = FJson::object();
			Link["id"] = Linked;
			if (FModelClass* Target = TargetOf(ClientRequest, Field))
			{
				Link["name"] = ClientRequest.DisplayName(Target, Linked);
			}
			return Link;
		}

		FJson FieldValue(FRequest& ClientRequest, FCache* Cache, uint32_t Row, uint32_t Slot)
		{
			const Core::FField& Field = Cache->ModelClass->Fields.at(Slot);
			if ((Field.LinkedModel != nullptr) && Field.LinkedModel->bFiles)
			{
				return FilesValue(ClientRequest, Cache, Row, Field);
			}
			if (IsMany(Field.Type) && (Field.LinkedModel != nullptr) && Core::RulesMayHideRecords(ClientRequest.Env(), Field.LinkedModel)) // untested (without "Field.LinkedModel"; without "Core::RulesMayHideRecords(ClientRequest.Env(), Field.LinkedModel)"): a list always has a model, and one that is not narrowed is only filtered in vain
			{                                                                                                                              // a list names the records its reader may read and that are not archived, as in Odoo: the others are not counted either
				return ReadableLinks(ClientRequest, Cache, Row, Slot);
			}
			const st_value Value = CellValue(ClientRequest, Cache, Row, Slot);
			if (Value.type == ST_NULL) // untested (never so): what is not there is null as well, but for a list only on a record whose parent that keeps it is missing
			{
				return IsMany(Field.Type) ? FJson::array() : FJson(nullptr);
			}
			if (Value.type == ST_REF)
			{
				return LinkJson(ClientRequest, Field, Detail::WholeIn(Value));
			}
			if (Field.Type == ST_F_REFERENCE)
			{
				return ReferredJson(ClientRequest, Value);
			}
			if (Field.Type == ST_F_JSON)
			{
				const std::string_view Kept = Detail::TextIn(Value);
				const size_t Before = Core::FWorkMeasure::Answer();
				Core::FWorkMeasure::CountAnswer(Core::TakenByReading(Kept)); // whether there is room for what reading makes of it
				Core::FWorkMeasure::AnswerIs(Before);                        // what it is in the answer is counted by who adds it
				// fuzzed: Json (what is kept was checked when written; one put in by other means is read as outside text, depth limited)
				FJson const Document = Core::ReadOutsideJson(Kept); // not a body: a field's value
				return Document.is_discarded() ? FJson(nullptr) : Document;
			}
			return ValueToJson(Value);
		}

		// The bytes a text takes in an answer: as it is held, and as it is written out, where one is copied as it grows.
		size_t BytesOfText(const std::string& Text)
		{
			const auto Escaped = NumberAs<size_t>(std::ranges::count_if(Text, [](char Letter) noexcept
			{ return NumberCutTo<unsigned char>(Letter) < 0x20 || Letter == '"' || Letter == '\\'; }));
			return (3 * Text.size()) + (10 * Escaped); // \u0000 for one letter, twice while the text grows
		}

		// The bytes the name of a value takes beside it.
		size_t BytesOfName(const std::string& Name)
		{
			return 100 + BytesOfText(Name);
		}

		// The bytes a value takes in an answer, with its place in what holds it: about, and never far too few.
		size_t BytesInAnswer(const FJson& Value)
		{
			constexpr size_t OfPlace = 40;
			constexpr size_t OfList = 80;
			if (Value.is_string())
			{
				return OfPlace + 32 + BytesOfText(Value.get_ref<const std::string&>());
			}
			size_t Bytes = OfPlace;
			if (Value.is_structured())
			{
				Bytes += OfList;
				for (auto Item = Value.begin(); Item != Value.end(); ++Item)
				{
					Bytes += BytesInAnswer(*Item) + (Value.is_object() ? BytesOfName(Item.key()) : 0);
				}
			}
			return Bytes;
		}

	} // namespace

	void CountAnswer(const FJson& Part)
	{
		Core::FWorkMeasure::CountAnswer(BytesInAnswer(Part));
	}

	FJson IdArray(TListView<const st_id> Ids)
	{
		FJson Out = FJson::array();
		for (const st_id Id : Ids)
		{
			Out.push_back(Id);
		}
		return Out;
	}

	FJson IdsJson(const FRecordset& Records)
	{
		FJson Out = FJson::array();
		for (uint32_t Index = 0; Index < Records.Num(); ++Index)
		{
			Out.push_back(Records.Id(Index));
		}
		return Out;
	}

	FJson ValueToJson(const st_value& Value)
	{
		switch (Value.type)
		{
			case ST_BOOL:
				return Detail::WholeIn(Value) != 0;
			case ST_INT:
			case ST_REF:
				return Detail::WholeIn(Value);
			case ST_FLOAT:
				return Detail::FractionIn(Value);
			case ST_STR:
				return std::string(Detail::TextIn(Value));
			case ST_DATE:
				return FDateValue{Detail::WholeIn(Value)}.ToString();
			case ST_DATETIME:
				return FDatetimeValue{Detail::WholeIn(Value)}.ToString();
			case ST_BYTES:
				return Core::Crypto::ToBase64(Detail::TextIn(Value), Core::Crypto::EBase64::Standard); // bytes travel in JSON as base64, as Odoo sends them
			case ST_IDS:
				return IdArray(Detail::IdsIn(Value));
			default:
				return nullptr;
		}
	}

	FJson ReferredJson(FRequest& ClientRequest, const st_value& Value)
	{
		Core::FReferred To;
		FModelClass* Model = nullptr;
		if (Core::FReferred::Parse(Core::FVal::From(Value).StringValue, To))
		{
			Model = ClientRequest.Env()->ModelRegistry->Get(Core::FindPermanentName(To.Model));
		}
		// access: only whether it is there; its name is what a link shows to everybody (DisplayName)
		// speed: one question per record named; a list of many could ask for all of them at once.
		if ((Model == nullptr) || FRecordset(ClientRequest.Env()->Raw(), Browse(ClientRequest.Env(), ClientRequest.Env()->Cache(Model), &To.Id, 1)).Sudo().Exists().IsEmpty())
		{
			return nullptr; // the record is gone, or its model with the app that had it
		}
		return FJson{{"model", To.Model}, {"id", To.Id}, {"name", ClientRequest.DisplayName(Model, To.Id)}};
	}

	std::vector<uint32_t> SlotsFrom(const FModelClass* Model, const FJson* Fields)
	{
		std::vector<uint32_t> Slots;
		if ((Fields == nullptr) || Fields->is_null())
		{ // every field that is there for the person asking
			for (const Core::FField& Field : Model->Fields)
			{
				if (IsVisibleToUser(Model, Field))
				{
					Slots.push_back(Field.Slot);
				}
			}
			return Slots;
		}
		if (!Fields->is_array())
		{
			RefuseRequest(400, "\"fields\" is a list of field names");
		}
		std::vector<bool> Asked(Model->Fields.size());
		for (const FJson& Name : *Fields)
		{
			if (!Name.is_string())
			{
				RefuseRequest(400, "\"fields\" is a list of field names");
			}
			const auto& Text = Name.get_ref<const std::string&>();
			if (Text == "id")
			{
				continue; // always there
			}
			const Core::FField& Field = FieldOf(Model, Text);
			if (!Asked.at(Field.Slot)) // untested (always so): a name given again is the same value again, and a list of millions work without end for each record
			{
				Asked.at(Field.Slot) = true; // untested: as above
				Slots.push_back(Field.Slot);
			}
		}
		return Slots;
	}

	uint32_t WriteRecords(FRequest& ClientRequest, const st_rs& RawRecords, const std::vector<uint32_t>& Slots, const std::function<bool(FJson One)>& Take)
	{
		FCache* Cache = CacheOf(RawRecords.cache);
		// The edge's own check, whatever loaded these records: the user may read every one sent.
		// speed: after a search under the rules this asks nothing; after a method that read
		// under sudo it is one more query.
		Core::RequireReadable(ClientRequest.Env(), Cache, RawRecords);
		// speed: a JSON tree is built (a map node per field of every record) and then written out
		// as text. Writing the text straight from the cache's columns, with each field's name
		// looked up once and not per record, is the usual way to make search_read several times
		// faster on long lists.
		uint32_t Taken = 0;
		for (const uint32_t Row : Detail::RowsOf(RawRecords))
		{
			FJson Record = FJson::object();
			Record["id"] = Cache->Ids.at(Row);
			CountAnswer(Record);
			for (const uint32_t Slot : Slots)
			{ // counted one by one, before the next is made: each of its fields may hold a long text
				const std::string Name = NameToText(Cache->ModelClass->Fields.at(Slot).Name);
				FJson Value = FieldValue(ClientRequest, Cache, Row, Slot);
				Core::FWorkMeasure::CountAnswer(BytesOfName(Name) + BytesInAnswer(Value));
				Record[std::string_view(Name)] = std::move(Value);
			}
			++Taken;
			if (!Take(std::move(Record)))
			{
				return Taken;
			}
		}
		return RawRecords.n;
	}

} // namespace Strata::Server
