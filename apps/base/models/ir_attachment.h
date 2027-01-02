// The models behind files on records: what each file is and whose, and what is still to be cleared from the store.
// An app holds files with a field: Image("image_1920"), File("contract"), Files("attachment_ids"). Nothing else is
// needed: adding, showing, deleting, and who may do so follow from the record the field is on.
#pragma once

#include <Strata/Model.h>

namespace Strata
{

	// class IrAttachment(models.Model):
	//     _name = 'ir.attachment'
	// Nobody has rights to its rows: a file is reached through its record, by whoever may see that record.
	struct FIrAttachment : TModel<FIrAttachment>
	{
		STRATA_MODEL_CLASS(FIrAttachment)
		static constexpr auto _name = "ir.attachment";
		static constexpr auto _description = "Attachment";
		static constexpr auto _order = "id desc";
		static constexpr bool _by_code = true; // not even Settings: a file's place says who may fetch it

		FChar Name = Char("name").Required();
		FChar ResModel = Char("res_model").String("Resource Model").Help("The model of the record the file belongs to; none while nobody has saved it yet.");
		FChar ResField = Char("res_field").String("Resource Field");
		FInteger ResId = Integer("res_id").String("Resource ID").Index();
		FChar Mimetype = Char("mimetype").String("Mime Type");
		FInteger FileSize = Integer("file_size").String("File Size").Default(0);
		FInteger Received = Integer("received").Default(0).Help("How many of its bytes have arrived.");
		FBoolean Ready = Boolean("ready").Default(false).Help("All of it has arrived.");
		FChar StoreKey = Char("store_key").Secret().Index(); // searched while files and their bytes are held (CountNaming)
		FChar SmallKey = Char("small_key").Secret().Index();

		// Files somebody added and never saved on a record are deleted after a day, and what could not be cleared
		// from the store before is tried again. Run by the server every hour.
		STRATA_METHOD("_cron_clear", ClearUnused)
		void ClearUnused_Implementation(); // src/records/Files.cpp

		// A file an app made or was sent, kept at once; whole, and nobody's until it is written to a record's file field by the
		// same person. And what is in one: up to `Most` bytes from a place on, fewer only at its end.
		STRATA_METHOD("_add", Add)
		Strata::FRecordset Add_Implementation(std::string_view Called, std::string_view Bytes);
		STRATA_METHOD("_bytes", Bytes)
		std::string_view Bytes_Implementation(int64_t At, int64_t Most);

		// A picture as it may go out to anybody: without what it says beside what it shows (src/records/PictureNotes.h).
		STRATA_METHOD("_shown_bytes", ShownBytes)
		std::string_view ShownBytes_Implementation(int64_t Most);

		// A copy names the same bytes, as any row made or changed to name bytes does: before it is made or written it holds
		// the bytes (only those another work may know), so that a deletion at the same time counts it or it is refused, and
		// it is refused when they are going. Whoever may not do it is refused before anything is held.
		STRATA_METHOD("copy", CopyNamingSameBytes)
		Strata::FRecordset CopyNamingSameBytes_Implementation(FSuper Super, FVals Values);
		STRATA_METHOD("create", CreateNamingBytes)
		Strata::FRecordset CreateNamingBytes_Implementation(FSuper Super, FVals Values);
		STRATA_METHOD("write", WriteNamingBytes)
		bool WriteNamingBytes_Implementation(FSuper Super, FVals Values);
	};

	// A file whose row is gone, and whose bytes are still to go. Written with the deletion, so nothing is
	// lost when it is undone, and nothing stays behind when the server stops in between.
	struct FIrAttachmentGoing : TModel<FIrAttachmentGoing>
	{
		STRATA_MODEL_CLASS(FIrAttachmentGoing)
		static constexpr auto _name = "ir.attachment.going";
		static constexpr auto _description = "Deleted files still in the store";
		static constexpr bool _by_code = true;
		static constexpr auto _rec_name = "store_key";

		FChar StoreKey = Char("store_key").Required().Secret().Index(); // asked whether bytes stored by a work are going (RequireBytesStillNamed)
	};

	namespace Base
	{
		inline constexpr TMethod<std::string_view(int64_t, int64_t)> FileBytes{"_bytes"};
		// What is in a file: up to `Most` bytes from a place on, fewer only at its end.
		inline std::string_view BytesOf(const FRecordset& File, int64_t At, int64_t Most)
		{
			return FileBytes(File, At, Most);
		}
		inline constexpr TMethod<std::string_view(int64_t)> PictureShown{"_shown_bytes"};
		// A picture for people who are not logged in: where and when a photograph was taken, by whom and with what, and words written
		// into it stay behind; it looks the same. Refused when it is larger than `Most` bytes, as part of one shows nothing.
		inline std::string_view PictureToShow(const FRecordset& File, int64_t Most)
		{
			return PictureShown(File, Most);
		}
		inline constexpr TMethod<FRecordset(std::string_view, std::string_view)> FileAdd{"_add"};
		// A file made here, to be written to a file field of a record by the same person.
		inline FRecordset AddFile(const FEnv& Env, std::string_view Name, std::string_view Bytes)
		{
			return FileAdd(Env["ir.attachment"], Name, Bytes);
		}
	} // namespace Base

} // namespace Strata
