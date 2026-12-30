// The file store in a bucket (BucketStore.h). What is put into a bucket cannot be added to, and files arrive in pieces: each
// piece is an object of its own, "<database>/<key>/<where it begins>". A piece sent again replaces itself, and any server
// can take the next one, as none of them remembers anything about the file.
#include "server/BucketStore.h"
#include "Strata/Sdk.h"
#include "basics/Text.h"
#include "records/FilePlace.h"
#include "records/Files.h"
#include "server/BucketRequest.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace Strata::Server
{

	namespace
	{

		constexpr int OffsetDigits = 12; // as many for each, so that the list of a file's pieces is in their order

		// What the names of all pieces of a file begin with. Only ever made of a key: with an empty one, or a path, it would be
		// the beginning of other files' names as well.
		std::string NameOfFile(const std::string& Own, const std::string& Key)
		{
			if (!Core::IsFileKey(Key))
			{
				throw FError("not the key of a file");
			}
			return Own + "/" + Key + "/";
		}

		std::string PieceName(const std::string& Own, const std::string& Key, uint64_t At)
		{
			return NameOfFile(Own, Key) + std::format("{:0{}}", At, OffsetDigits);
		}

		// The key and the place of a piece from the name of its object; none for what is no piece (the mark of a database).
		std::optional<std::pair<std::string, uint64_t>> PieceOf(const std::string& Name)
		{
			const std::vector<std::string> Parts = Core::Split(Name, '/');
			if (Parts.size() != 3 || !Core::IsFileKey(Parts.at(1)))
			{
				return std::nullopt;
			}
			const std::optional<int64_t> At = Core::WholeNumber(Parts.at(2));
			return At && *At >= 0 ? std::optional(std::pair(Parts.at(1), NumberAs<uint64_t>(*At))) : std::nullopt;
		}

		// Goes through all objects whose names begin so, until `Look` has seen enough (false).
		void EachObject(const FBucket& Bucket, const std::string& Beginning, const std::function<bool(const FBucketObject&)>& Look)
		{
			std::string More;
			for (;;)
			{
				const FBucketList List = Bucket.List(Beginning, More);
				if (!std::ranges::all_of(List.Objects, Look) || List.More.empty())
				{
					return;
				}
				More = List.More;
			}
		}

		// Deletes all objects whose names begin so; `Last`, when it is among them, after all others.
		void DeleteEach(const FBucket& Bucket, const std::string& Beginning, const std::string& Last = "")
		{
			std::vector<std::string> Names;
			bool bLast = false;
			EachObject(Bucket, Beginning, [&](const FBucketObject& One)
			{
				if (One.Name == Last)
				{
					bLast = true;
				}
				else
				{
					Names.push_back(One.Name);
				}
				return true;
			});
			if (bLast)
			{
				Names.push_back(Last);
			}
			for (const std::string& Name : Names)
			{
				FBucketRequest Request;
				Request.Method = "DELETE";
				Request.Object = Name;
				if (const int Status = Bucket.Ask(Request).Status; Status != 204)
				{
					throw FError("the file store refuses to delete a file: it answered " + std::to_string(Status));
				}
			}
		}

		// What the store answered to bytes it was to keep.
		void RefuseUnlessKept(int Status)
		{
			if (Status == 507)
			{
				throw Core::FStoreFull();
			}
			if (Status != 200)
			{
				throw FError("Files cannot be kept right now. The file was not added.");
			}
		}

		// Files as pieces in a bucket. A file is there once its first piece is, which is written last when it is brought over;
		// what it is brought over from goes only when the bucket itself says that it holds as many bytes.
		class FBucketStore : public Core::IFileStore
		{
		public:
			FBucketStore(const FBucketStore&) = delete;
			FBucketStore& operator=(const FBucketStore&) = delete;
			FBucketStore(FBucketStore&&) = delete;
			FBucketStore& operator=(FBucketStore&&) = delete;
			~FBucketStore() override = default;

		private:
			std::shared_ptr<const FBucket> Bucket;
			std::string Home;                         // the name this database's files are under
			std::vector<std::string> EarlierNames;    // names it used before it was found to be a copy: read, never changed
			std::shared_ptr<Core::IFileStore> Folder; // where its files were before there was a bucket

			void Each(const std::string& Beginning, const std::function<bool(const FBucketObject&)>& Look) const
			{
				EachObject(*Bucket, Beginning, Look);
			}

			// Whether the beginning of a file is under a name: it is the first written, and the last brought over.
			[[nodiscard]] bool HasBeginning(const std::string& Own, const std::string& Key) const
			{
				FBucketRequest Request;
				Request.Method = "HEAD";
				Request.Object = PieceName(Own, Key, 0);
				const int Status = Bucket->Ask(Request).Status;
				if (Status != 200 && Status != 404)
				{
					throw FError("Files cannot be reached right now.");
				}
				return Status == 200;
			}

			// Up to `Most` bytes of one piece from a place in the file on; none when there is no such piece or it ends before.
			[[nodiscard]] std::optional<std::string> ReadPiece(const std::string& Own, const std::string& Key, uint64_t Piece, uint64_t At, size_t Most) const
			{
				FBucketRequest Request;
				Request.Object = PieceName(Own, Key, Piece);
				Request.Headers["range"] = std::format("bytes={}-{}", At - Piece, At - Piece + Most - 1);
				FBucketAnswer Answer = Bucket->Ask(Request);
				if (Answer.Status == 404 || Answer.Status == 416)
				{
					return std::nullopt;
				}
				if (Answer.Status != 206 || Answer.Body.size() > Most)
				{
					throw FError("The file cannot be read right now.");
				}
				return std::move(Answer.Body);
			}

			// The first bytes of a read. Pieces are as long as the web client sends them, as a rule; where they are not, the
			// list of them says which one holds the place. `bThere`: there is something of the file under this name.
			std::optional<std::string> ReadFirst(const std::string& Own, const std::string& Key, uint64_t At, size_t Most, bool& bThere) const
			{
				if (std::optional<std::string> Out = ReadPiece(Own, Key, At - (At % Core::FilePieceBytes), At, Most))
				{
					return Out;
				}
				uint64_t Holding = 0;
				Each(NameOfFile(Own, Key), [&](const FBucketObject& One)
				{
					const auto Piece = PieceOf(One.Name);
					if (Piece && Piece->second <= At)
					{
						bThere = true;
						Holding = Piece->second;
					}
					return true;
				});
				return bThere ? ReadPiece(Own, Key, Holding, At, Most) : std::nullopt;
			}

			// The file from a place on, piece after piece; none when nothing of it is under this name.
			[[nodiscard]] std::optional<std::string> ReadUnder(const std::string& Own, const std::string& Key, uint64_t At, size_t Most) const
			{
				bool bThere = false;
				std::optional<std::string> Out = ReadFirst(Own, Key, At, Most, bThere);
				if (!Out)
				{
					if (bThere)
					{
						Out.emplace();
					}
					return Out;
				}
				while (Out->size() < Most)
				{
					const uint64_t Next = At + Out->size();
					const std::optional<std::string> Piece = ReadPiece(Own, Key, Next, Next, Most - Out->size());
					if (!Piece || Piece->empty()) // some stores answer a range of an empty object with nothing, and not that there is none
					{
						break;
					}
					*Out += *Piece;
				}
				return Out;
			}

			// The file as it was kept before it came here.
			[[nodiscard]] std::string ReadEarlier(const std::string& Key, uint64_t At, size_t Most) const
			{
				for (const std::string& Name : EarlierNames)
				{
					if (std::optional<std::string> Out = ReadUnder(Name, Key, At, Most))
					{
						return std::move(*Out);
					}
				}
				if (Folder)
				{
					return Folder->Read(Key, At, Most);
				}
				throw FError("The file cannot be read right now.");
			}

			void PutPiece(const std::string& Key, uint64_t At, std::string_view Bytes) const
			{
				FBucketRequest Request;
				Request.Method = "PUT";
				Request.Object = PieceName(Home, Key, At);
				Request.Body = Bytes;
				RefuseUnlessKept(Bucket->Ask(Request).Status);
			}

			// Copies a file from under a name of before, inside the store, as from the folder: its first piece last, so that
			// one half copied is still read there. False when its beginning is not there: it is not whole under that name.
			[[nodiscard]] bool CopyFrom(const std::string& Earlier, const std::string& Key) const
			{
				if (!HasBeginning(Earlier, Key))
				{
					return false;
				}
				Each(NameOfFile(Earlier, Key), [&](const FBucketObject& One)
				{
					if (const auto Piece = PieceOf(One.Name); Piece && Piece->second > 0)
					{
						RefuseUnlessKept(Bucket->Copy(One.Name, PieceName(Home, Key, Piece->second)).Status);
					}
					return true;
				});
				RefuseUnlessKept(Bucket->Copy(PieceName(Earlier, Key, 0), PieceName(Home, Key, 0)).Status);
				return true;
			}

			// The folder's file goes, once the bucket lists as many bytes of it as the folder has, and when the folder is this
			// database's: it asks so itself (Core::OpenFolderStore).
			void DropFromFolder(const std::string& Key, uint64_t Size) const
			{
				uint64_t There = 0;
				Each(NameOfFile(Home, Key), [&](const FBucketObject& One)
				{
					There += PieceOf(One.Name) ? One.Size : 0;
					return true;
				});
				if (There == Size)
				{
					Folder->Remove(Key);
				}
			}

			// Brings a file over from the folder, its first piece last. False: it is not there. It throws when not all of it can
			// be read: what has come then is no file yet, and the folder's stays.
			[[nodiscard]] bool MoveFromFolder(const std::string& Key) const
			{
				const std::optional<uint64_t> Size = Folder ? Folder->SizeOf(Key) : std::nullopt;
				if (!Size)
				{
					return false;
				}
				const auto Bring = [&](uint64_t At)
				{
					const std::string Piece = Folder->Read(Key, At, Core::FilePieceBytes);
					if (Piece.size() != std::min<uint64_t>(Core::FilePieceBytes, *Size - At))
					{
						throw FError("The file cannot be read right now.");
					}
					PutPiece(Key, At, Piece);
				};
				for (uint64_t At = Core::FilePieceBytes; At < *Size; At += Core::FilePieceBytes)
				{
					Bring(At);
				}
				Bring(0);
				DropFromFolder(Key, *Size);
				return true;
			}

		public:
			FBucketStore(std::shared_ptr<const FBucket> InBucket, std::string Own, std::vector<std::string> Before, std::shared_ptr<Core::IFileStore> InFolder) noexcept
				: Bucket(std::move(InBucket)), Home(std::move(Own)), EarlierNames(std::move(Before)), Folder(std::move(InFolder))
			{
			}
			void Put(const std::string& Key, uint64_t At, std::string_view Bytes) override
			{
				if (At > 0 && !HasBeginning(Home, Key))
				{ // its first piece was written, and it has gone since
					throw FError("The file is not there any more. Add it again.");
				}
				PutPiece(Key, At, Bytes);
			}
			[[nodiscard]] std::string Read(const std::string& Key, uint64_t At, size_t Most) const override
			{
				if (Most == 0)
				{
					(void)NameOfFile(Home, Key);
					return ""; // there is no way to ask a store for a range of nothing
				}
				std::optional<std::string> Out = ReadUnder(Home, Key, At, Most);
				// untested (without "Out->size() == Most"; without "(!Folder && EarlierNames.empty())"): the store is asked once more than it has to be
				const bool bWhole = Out && (Out->size() == Most || (!Folder && EarlierNames.empty()) || HasBeginning(Home, Key)); // else half of it was brought over
				return bWhole ? std::move(*Out) : ReadEarlier(Key, At, Most);
			}
			// What is under a name of before is left as it is: the database it was found to be a copy of may still name it.
			void Remove(const std::string& Key) override
			{
				DeleteEach(*Bucket, NameOfFile(Home, Key));
				if (Folder)
				{
					Folder->Remove(Key);
				}
			}
			// Brings a file over from where it was read from until now, in the same order: a name of before, then the folder.
			// speed: a copy of a database copies all its files once, inside the store, piece by piece
			bool TakeHome(const std::string& Key) override
			{
				if (HasBeginning(Home, Key))
				{ // the folder may still have it: a server was stopped after the last piece
					if (const std::optional<uint64_t> Size = Folder ? Folder->SizeOf(Key) : std::nullopt)
					{
						DropFromFolder(Key, *Size);
					}
					return true;
				}
				return std::ranges::any_of(EarlierNames, [&](const std::string& Name)
				{ return CopyFrom(Name, Key); }) ||
				       MoveFromFolder(Key);
			}
			// This server's folder first, as the first database moves its files from there to its name in the bucket.
			[[nodiscard]] bool IsLeftBehind(const std::string& Key) const override
			{
				return (Folder && Folder->IsLeftBehind(Key)) || std::ranges::any_of(EarlierNames, [&](const std::string& Name)
				{ return HasBeginning(Name, Key); });
			}
			[[nodiscard]] std::vector<std::string> KeysOnThisServer(size_t Most) const override
			{
				return Folder ? Folder->KeysWritten(FTime::min(), FTime::max(), Most) : std::vector<std::string>();
			}
			void ClearHalfCopies(FTime Before) override
			{
				if (Folder)
				{
					Folder->ClearHalfCopies(Before);
				}
			}
			[[nodiscard]] std::string PlaceName() const override
			{
				return "bucket " + Bucket->Name();
			}
			// A copy says whose files are there: it inherits from the database it came from that they are all in the bucket.
			[[nodiscard]] std::string HomeName() const override
			{
				return EarlierNames.empty() ? PlaceName() : BucketHomeName(Bucket->Name(), Home);
			}
			[[nodiscard]] std::vector<std::string> KeysWritten(FTime After, FTime Before, size_t Most) const override
			{
				std::map<std::string, int64_t> Last; // when the newest piece of each file was written
				Each(Home + "/", [&](const FBucketObject& One)
				{
					if (const auto Piece = PieceOf(One.Name))
					{
						int64_t& Newest = Last[Piece->first];
						Newest = std::max(Newest, One.Written);
					}
					return true;
				});
				std::vector<std::string> Out;
				for (const auto& [Key, Written] : Last)
				{
					const FTime Moment{std::chrono::seconds(Written)};
					if (Moment >= After && Moment < Before && Out.size() < Most)
					{
						Out.push_back(Key);
					}
				}
				return Out;
			}
		};

		// The notes of places in a bucket (records/FilePlace.h).
		class FBucketNotes : public Core::IPlaceNotes
		{
		public:
			FBucketNotes(const FBucketNotes&) = delete;
			FBucketNotes& operator=(const FBucketNotes&) = delete;
			FBucketNotes(FBucketNotes&&) = delete;
			FBucketNotes& operator=(FBucketNotes&&) = delete;
			~FBucketNotes() override = default;
			explicit FBucketNotes(std::shared_ptr<const FBucket> InBucket) noexcept
				: Bucket(std::move(InBucket))
			{
			}
			[[nodiscard]] std::optional<std::string> Read(const std::string& Place, const std::string& Note) const override
			{
				FBucketRequest Request;
				Request.Object = ObjectOf(Place, Note);
				FBucketAnswer Answer = Bucket->Ask(Request);
				if (Answer.Status != 200 && Answer.Status != 404)
				{
					throw FError("the bucket cannot be read: the store answered " + std::to_string(Answer.Status));
				}
				return Answer.Status == 200 ? std::optional(std::move(Answer.Body)) : std::nullopt;
			}
			bool Make(const std::string& Place, const std::string& Note, const std::string& Text) override
			{ // only the first writes it, whoever else tries at the same moment. Looked at first: some stores take no notice of the
				// condition, and would write over the mark of another database (533). There two that write it at the same moment both
				// take it for theirs; nothing goes for that, as the mark is read again before anything is deleted (WhyFilesStay), and
				// the one that finds the other's an hour later takes a place of its own
				if (Read(Place, Note))
				{
					return false;
				}
				const int Status = PutNote(Place, Note, Text, {{"if-none-match", "*"}});
				const bool bThere = Status == 412 || Status == 409; // untested (without "Status == 409"): two servers that write it at the same moment
				RefuseUnless(Status == 200 || bThere, Status);
				return !bThere;
			}
			void Write(const std::string& Place, const std::string& Note, const std::string& Text) override
			{
				const int Status = PutNote(Place, Note, Text, {});
				RefuseUnless(Status == 200, Status);
			}
			void Remove(const std::string& Place, const std::string& Note) override
			{
				FBucketRequest Request;
				Request.Method = "DELETE";
				Request.Object = ObjectOf(Place, Note);
				const int Status = Bucket->Ask(Request).Status;
				RefuseUnless(Status == 204, Status);
			}
			[[nodiscard]] std::vector<std::string> NotesOf(const std::string& Place, const std::string& Beginning) const override
			{
				std::vector<std::string> Out;
				EachObject(*Bucket, ObjectOf(Place, Beginning), [&](const FBucketObject& One)
				{
					Out.push_back(One.Name.substr(Place.size() + 1));
					return true;
				});
				return Out;
			}

		private:
			// As in a folder: a place is a database's id, and nothing else is ever asked for or written (467).
			static std::string ObjectOf(const std::string& Place, const std::string& Note)
			{
				Core::RequireDatabaseId(Place);
				return Place + "/" + Note;
			}
			[[nodiscard]] int PutNote(const std::string& Place, const std::string& Note, const std::string& Text, std::map<std::string, std::string> Headers) const
			{
				FBucketRequest Request;
				Request.Method = "PUT";
				Request.Object = ObjectOf(Place, Note);
				Request.Headers = std::move(Headers);
				Request.Body = Text;
				return Bucket->Ask(Request).Status;
			}
			static void RefuseUnless(bool bDone, int Status)
			{
				if (!bDone)
				{
					throw FError("the bucket cannot be written to: the store answered " + std::to_string(Status));
				}
			}
			std::shared_ptr<const FBucket> Bucket;
		};

	} // namespace

	std::string BucketHomeName(const std::string& Bucket, const std::string& Own)
	{
		return "bucket " + Bucket + " " + Own;
	}

	std::shared_ptr<Core::IPlaceNotes> NotesInBucket(const std::shared_ptr<const FBucket>& Bucket)
	{
		return std::make_shared<FBucketNotes>(Bucket);
	}

	// Never a name that is not a database's id: an empty one would be the whole bucket.
	void DeleteDatabaseName(const FBucket& Bucket, const std::string& Own)
	{
		Core::RequireDatabaseId(Own);
		DeleteEach(Bucket, Own + "/", Own + "/database"); // the mark last: until then the name stays the database's
	}

	std::shared_ptr<Core::IFileStore> OpenBucketStore(const std::shared_ptr<const FBucket>& Bucket, const std::string& Own, const std::vector<std::string>& Before, const std::shared_ptr<Core::IFileStore>& Folder)
	{
		return std::make_shared<FBucketStore>(Bucket, Own, Before, Folder);
	}

	std::shared_ptr<Core::IFileStore> OpenDatabaseBucket(const FBucketPlace& Place, const std::string& Folder)
	{
		const auto Bucket = std::make_shared<const FBucket>(Place);
		std::error_code Problem;
		const bool bFolder = std::filesystem::is_directory(Core::PathFrom(Folder), Problem);
		// The bucket's mark says nothing about the folder: another database may have its files there (Core::FFolderOfBefore).
		const auto Earlier = bFolder ? std::make_shared<Core::FFolderOfBefore>(Core::NotesInFolder(Folder)) : nullptr;
		return Core::OpenMarkedFiles(NotesInBucket(Bucket), [Bucket, Earlier, Around = std::string(Folder)](const std::string& Own, const std::vector<std::string>& Before)
		{
			const auto LetsGo = [Earlier]
			{ return Earlier->LetsGo(); };
			return OpenBucketStore(Bucket, Own, Before, Earlier ? Core::OpenFolderStore(Around, Own, Before, LetsGo) : nullptr);
		}, Earlier);
	}

} // namespace Strata::Server
