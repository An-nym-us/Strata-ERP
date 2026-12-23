// The file store in a bucket (BucketStore.h). What is put into a bucket cannot be added to, and files arrive in pieces: each
// piece is an object of its own, "<database>/<key>/<where it begins>". A piece sent again replaces itself, and any server
// can take the next one, as none of them remembers anything about the file.
#include "server/BucketStore.h"
#include "basics/Text.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <optional>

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
			if (Parts.size() != 3 || !Core::IsFileKey(Parts[1]))
			{
				return std::nullopt;
			}
			const std::optional<int64_t> At = Core::WholeNumber(Parts[2]);
			return At && *At >= 0 ? std::optional(std::pair(Parts[1], static_cast<uint64_t>(*At))) : std::nullopt;
		}

		// Goes through all objects whose names begin so, until `Look` has seen enough (false).
		void EachObject(const FBucket& Bucket, const std::string& Beginning, const std::function<bool(const FBucketObject&)>& Look)
		{
			std::string More;
			do
			{
				const FBucketList List = Bucket.List(Beginning, More);
				if (!std::ranges::all_of(List.Objects, Look))
				{
					return;
				}
				More = List.More;
			} while (!More.empty());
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
				throw Core::FStoreFull("There is no room left for files on the server. The file was not added.");
			}
			if (Status != 200)
			{
				throw FError("Files cannot be kept right now. The file was not added.");
			}
		}

		// review: keeping bytes safely in an object store: pieces, two servers at once, a file half brought over from a folder or
		// from the name of the database it is a copy of
		class FBucketStore : public Core::IFileStore
		{
			std::shared_ptr<const FBucket> Bucket;
			std::string Home;                         // the name this database's files are under
			std::vector<std::string> EarlierNames;    // names it used before it was found to be a copy: read, never changed
			std::shared_ptr<Core::IFileStore> Folder; // where its files were before there was a bucket

			void Each(const std::string& Beginning, const std::function<bool(const FBucketObject&)>& Look) const
			{
				EachObject(*Bucket, Beginning, Look);
			}

			// Whether the beginning of a file is under a name: it is the first written, and the last brought over.
			bool HasBeginning(const std::string& Own, const std::string& Key) const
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
			std::optional<std::string> ReadPiece(const std::string& Own, const std::string& Key, uint64_t Piece, uint64_t At, size_t Most) const
			{
				FBucketRequest Request;
				Request.Object = PieceName(Own, Key, Piece);
				Request.Headers["range"] = std::format("bytes={}-{}", At - Piece, At - Piece + Most - 1);
				FBucketAnswer Answer = Bucket->Ask(Request);
				if (Answer.Status == 404 || Answer.Status == 416)
				{
					return std::nullopt;
				}
				if (Answer.Status != 206)
				{
					throw FError("The file cannot be read right now.");
				}
				return std::move(Answer.Body);
			}

			// The first bytes of a read. Pieces are as long as the web client sends them, as a rule; where they are not, the
			// list of them says which one holds the place. `bThere`: there is something of the file under this name.
			std::optional<std::string> ReadFirst(const std::string& Own, const std::string& Key, uint64_t At, size_t Most, bool& bThere) const
			{
				if (std::optional<std::string> Out = ReadPiece(Own, Key, At - At % Core::FilePieceBytes, At, Most))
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
			std::optional<std::string> ReadUnder(const std::string& Own, const std::string& Key, uint64_t At, size_t Most) const
			{
				bool bThere = false;
				std::optional<std::string> Out = ReadFirst(Own, Key, At, Most, bThere);
				if (!Out)
				{
					return bThere ? std::optional<std::string>("") : std::nullopt;
				}
				while (Out->size() < Most)
				{
					const uint64_t Next = At + Out->size();
					const std::optional<std::string> Piece = ReadPiece(Own, Key, Next, Next, Most - Out->size());
					if (!Piece)
					{
						break;
					}
					*Out += *Piece;
				}
				return Out;
			}

			// The file as it was kept before it came here.
			std::string ReadEarlier(const std::string& Key, uint64_t At, size_t Most) const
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
			bool CopyFrom(const std::string& Earlier, const std::string& Key) const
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

			// Brings a file over from the folder, its first piece last.
			void MoveFromFolder(const std::string& Key) const
			{
				std::string First;
				try
				{
					First = Folder->Read(Key, 0, Core::FilePieceBytes);
				}
				catch (const FError&)
				{
					return; // it is not there either: nothing to bring
				}
				uint64_t At = First.size();
				for (std::string Piece = First; Piece.size() == Core::FilePieceBytes; At += Piece.size())
				{
					Piece = Folder->Read(Key, At, Core::FilePieceBytes);
					if (!Piece.empty())
					{
						PutPiece(Key, At, Piece);
					}
				}
				PutPiece(Key, 0, First);
				Folder->Remove(Key);
			}

		public:
			FBucketStore(std::shared_ptr<const FBucket> InBucket, std::string Own, std::vector<std::string> Before, std::shared_ptr<Core::IFileStore> InFolder)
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
			std::string Read(const std::string& Key, uint64_t At, size_t Most) const override
			{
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
			void TakeHome(const std::string& Key) override
			{
				if (HasBeginning(Home, Key) || std::ranges::any_of(EarlierNames, [&](const std::string& Name)
				{ return CopyFrom(Name, Key); }))
				{
					return;
				}
				if (Folder)
				{
					MoveFromFolder(Key);
				}
			}
			std::string PlaceName() const override
			{
				return "bucket " + Bucket->Name();
			}
			// A copy says whose files are there: it inherits from the database it came from that they are all in the bucket.
			std::string HomeName() const override
			{
				return EarlierNames.empty() ? PlaceName() : BucketHomeName(Bucket->Name(), Home);
			}
			std::vector<std::string> KeysWritten(FTime After, FTime Before, size_t Most) const override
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

		// The name is this database's: marked with `Mark` now, or by it before. False: another database marked it.
		bool MarkName(const FBucket& Bucket, const std::string& Own, const std::string& Mark)
		{
			FBucketRequest Request;
			Request.Method = "PUT";
			Request.Object = Own + "/database";
			Request.Headers["if-none-match"] = "*"; // only the first writes it, whoever else tries at the same moment
			Request.Body = Mark;
			const int Status = Bucket.Ask(Request).Status;
			if (Status == 200)
			{
				return true;
			}
			if (Status != 412 && Status != 409) // untested (without "Status != 409"): two servers that write it at the same moment
			{
				throw FError("the bucket cannot be written to: the store answered " + std::to_string(Status));
			}
			FBucketRequest Again;
			Again.Object = Request.Object;
			return Bucket.Ask(Again).Body == Mark;
		}

	} // namespace

	std::string BucketHomeName(const std::string& Bucket, const std::string& Own)
	{
		return "bucket " + Bucket + " " + Own;
	}

	bool IsNameMarkedBy(const FBucket& Bucket, const std::string& Own, const std::string& Mark)
	{
		FBucketRequest Asked;
		Asked.Object = Own + "/database";
		const FBucketAnswer Marked = Bucket.Ask(Asked);
		if (Marked.Status != 200 && Marked.Status != 404)
		{
			throw FError("the file store cannot be reached: it answered " + std::to_string(Marked.Status));
		}
		// untested (without "Marked.Status == 200"): what a store answers with 404 is never a database's fingerprint
		return Marked.Status == 200 && Marked.Body == Mark;
	}

	// review: what is deleted for good when a database is removed: never a name that is not a database's id (an empty one
	// would be the whole bucket)
	void DeleteDatabaseName(const FBucket& Bucket, const std::string& Own)
	{
		if (!Core::IsDatabaseId(Own))
		{
			throw FError("not the name of a database's files");
		}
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
		return Core::OpenMarkedFiles([&](const std::string& Own, const std::string& Mark)
		{ return MarkName(*Bucket, Own, Mark); },
		                             [&](const std::string& Own, const std::vector<std::string>& Before)
		{ return OpenBucketStore(Bucket, Own, Before, bFolder ? Core::OpenFolderStore(Folder, Own, Before) : nullptr); });
	}

} // namespace Strata::Server
