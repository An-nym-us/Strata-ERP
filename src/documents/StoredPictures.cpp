// Reading stored pictures for printing (StoredPictures.h), and who may see them.
#include "documents/StoredPictures.h"
#include "Strata/Sdk.h"
#include "Strata/Base.h"
#include "access/Access.h"
#include "documents/FieldPaths.h"
#include "documents/Paper.h"
#include "models/Field.h"
#include "records/Environment.h"
#include <base/models/ir_attachment.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace Strata::Documents
{

	namespace
	{

		constexpr int64_t MostBytes = int64_t{4} * 1024 * 1024; // as of a logo
		constexpr uint32_t MostRows = 1200;                     // of points: 10 cm at 300 to the inch
		constexpr size_t MostPictures = 50;                     // in one file

		// Whether whoever prints may see the field of the record a file is on. One that is on no record yet is nobody's to print.
		// review: the one check of which stored file a layout may print, by its number or through a field
		bool MaySee(const FEnv& Env, const FRecordset& File)
		{
			const std::string Model(File.Get("res_model").AsStr());
			if (Model.empty() || !Env.HasModel(Model))
			{
				return false;
			}
			const FRecordset On = Env[Model].Browse({File.Get("res_id").AsInt()});
			const Core::FField* const Field = FieldOf(Core::ClassOf(On), File.Get("res_field").AsStr());
			return Field != nullptr && Core::FieldShownThrough(Env.Raw(), Core::ClassOf(On), *Field) && !On.Exists().Seen().IsEmpty();
		}

	} // namespace

	std::shared_ptr<const FPicture> FPictureShelf::PictureOf(const FRecordset& File)
	{
		// access: whoever may see a record's picture field has no right to the rows of files: MaySee asks for them
		const FRecordset Stored = File.Sudo().Exists();
		if (Stored.IsEmpty() || !MaySee(File.Env(), Stored))
		{
			return nullptr;
		}
		const auto Found = Read.find(Stored.Id());
		if (Found != Read.end())
		{
			return Found->second;
		}
		std::shared_ptr<const FPicture> Out;
		const bool bSmall = Stored.Get("file_size").AsInt() <= MostBytes;
		// What is read of a file is held until all is printed, so of one of another kind it is no more than its beginning.
		// untested: only spares the memory, as ReadPicture gives nothing for them either
		const bool bMayBe = bSmall && BeginsAsPicture(Base::BytesOf(Stored, 0, 8));
		if (bMayBe)
		{
			std::optional<FPicture> Picture = ReadPicture(Base::BytesOf(Stored, 0, MostBytes), MostRows);
			if (Picture && Printable == MostPictures)
			{
				throw FError("a file of documents holds at most " + std::to_string(MostPictures) + " different pictures");
			}
			Printable += Picture ? 1 : 0;
			Out = Picture ? std::make_shared<const FPicture>(std::move(*Picture)) : nullptr;
		}
		Read.emplace(Stored.Id(), Out);
		return Out;
	}

} // namespace Strata::Documents
