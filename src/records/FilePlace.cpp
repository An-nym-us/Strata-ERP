// Whose a place for files is (FilePlace.h): the mark, the claim to it, and the notes of those that still read it.
#include "records/FilePlace.h"
#include "Strata/Base.h"
#include "Strata/Model.h"
#include "records/Files.h"

#include "Strata/BaseModels.h"
#include "Strata/Host.h"
#include "access/Access.h"
#include "basics/Crypto.h"
#include "basics/Text.h"
#include "records/Environment.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Strata::Core
{

	IPlaceNotes::~IPlaceNotes() = default;

	void RequireDatabaseId(std::string_view Id)
	{
		if (!IsDatabaseId(Id))
		{
			throw FError("not the name of a database's files");
		}
	}

	namespace
	{
		constexpr const char* MarkNote = "database"; // whose the place is
		constexpr const char* ClaimSetting = "database.files_claim";
		constexpr const char* FolderSetting = "database.files_folder_claim"; // to the folder the files were in before the bucket
		constexpr int64_t CertainAfter = int64_t{3} * 3600;                  // seconds: every server of the owner looks at the mark once an hour
		constexpr int64_t EveryServerAfter = int64_t{2} * 3600;              // seconds: as above, and one that is slow at it
		// A copy that has not written its note again for so long is gone. Weeks, since one may be stopped for a while and still
		// name files that it has not brought home.
		constexpr FDays ReaderLasts{30};

		std::string NewDatabaseId()
		{
			const std::string Hex = Crypto::Hex(Crypto::RandomBytes(16));
			return Hex.substr(0, 8) + "-" + Hex.substr(8, 4) + "-" + Hex.substr(12, 4) + "-" + Hex.substr(16, 4) + "-" + Hex.substr(20);
		}

		// A mark, taken apart: the fingerprint, and the word on the line after it. Marks of before had no word.
		struct FMark
		{
			std::string Fingerprint, Word;

			explicit FMark(const std::string& Text)
				: Fingerprint(Text.substr(0, Text.find('\n'))), Word(Text.substr(std::min(Text.size(), Fingerprint.size() + 1)))
			{
			}
		};

		std::vector<std::string> EarlierIds(const std::string& Text)
		{
			std::vector<std::string> Out;
			for (const std::string& One : Split(Text, ','))
			{
				if (IsDatabaseId(One))
				{
					Out.emplace_back(One);
				}
			}
			return Out;
		}

		// The settings that say where the files are, held until it ends: the servers of a database, and those of a copy that
		// still has its id, go one after the other.
		class FHeldPlace
		{
		public:
			explicit FHeldPlace(Host::FEnvPtr InHandle)
				: Handle(std::move(InHandle)), System{Handle.get()}, Env(Owner(System.Raw())), Parameters(Cast<FIrConfigParameter>(System.Sudo()["ir.config_parameter"]))
			{
				const FRecordset Held = Base::Search(Parameters, FDomain{{.Field = "key", .OperatorCode = ST_EQ, .Value = "database.uuid"}}.Limit(1));
				Env->Store().LockRow(ClassOf(Held)->Table, Held.Id()); // access: the system's own setting; its servers go one by one
				Env->Forget();                                         // what is read from here on is as the one before left it
			}
			FHeldPlace(const FHeldPlace&) = delete;
			FHeldPlace& operator=(const FHeldPlace&) = delete;
			FHeldPlace(FHeldPlace&&) = delete;
			FHeldPlace& operator=(FHeldPlace&&) = delete;
			~FHeldPlace() = default;
			std::string Get(const char* Key)
			{
				return Parameters.GetParam(Key, "");
			}
			void Set(const char* Key, const std::string& Value)
			{
				if (Get(Key) != Value) // untested (always so): a setting written as it was only tells every server to read the settings again
				{
					const FKeepingHostSettings Keeping;
					Parameters.SetParam(Key, Value);
				}
			}
			FPlaceOwner Asked()
			{
				return {.Own = Get("database.uuid"), .Fingerprint = Env->Store().Fingerprint(), .Running = Env->Store().RunningSince(), .Claim = FPlaceClaim::Read(Get(ClaimSetting))};
			}
			int64_t Seconds()
			{
				return Env->Store().ClockMicros() / 1000000;
			}
			void Tell(const FPlaceOwner& Asked)
			{
				Base::NoteForOperator(System, "server", "files place " + Asked.Own,
				                      FLocText::Format(NSLOCTEXT("Server", "NoticePlaceTaken", "A copy of the whole PostgreSQL server was started with the files of this one, under {0}. This database has marked them as its own again; the copy takes a place of its own within the hour. Give a copy a data_dir of its own before it is started, and a store of its own when the files are in a bucket."), Asked.Own));
			}
			void Commit()
			{
				System.Commit();
			}

		private:
			Host::FEnvPtr Handle;
			Strata::FEnv System;
			FEnv* Env;
			FIrConfigParameter Parameters;
		};

		// The id of the database is there: made the first time. Of two servers that make it at once, one gives way and reads it.
		void MakeDatabaseId()
		{
			for (int Try = 1;; ++Try)
			{
				try
				{
					const Host::FEnvPtr Handle = Host::NewEnv();
					const Strata::FEnv System{Handle.get()};
					const auto Parameters = Cast<FIrConfigParameter>(System.Sudo()["ir.config_parameter"]);
					if (!IsDatabaseId(Parameters.GetParam("database.uuid", "")))
					{
						const FKeepingHostSettings Keeping;
						Parameters.SetParam("database.uuid", NewDatabaseId());
					}
					System.Commit();
					return;
				}
				catch (const std::exception&)
				{
					if (Try == 2) // untested: two servers of one database started at the same moment
					{
						throw; // untested: as above
					}
				}
			}
		}

		// The next word is in the database for good before it is in the mark: whenever a server stops, the mark says a word the
		// database knows. For the folder the files were in before the bucket as well.
		void PlanWord()
		{
			FHeldPlace Held(Host::NewEnv());
			FPlaceClaim Claim = FPlaceClaim::Read(Held.Get(ClaimSetting));
			if (Claim.Next.empty()) // untested (always so): one a stopped server had planned is forgotten, and the mark may have it
			{
				Claim.Next = Crypto::Hex(Crypto::RandomBytes(16));
				Held.Set(ClaimSetting, Claim.Text());
			}
			FPlaceClaim OfFolder = FPlaceClaim::Read(Held.Get(FolderSetting));
			if (!OfFolder.Word.empty() && OfFolder.Next.empty())
			{
				OfFolder.Next = Claim.Next;
				Held.Set(FolderSetting, OfFolder.Text());
			}
			Held.Commit();
		}

		// How long the claim stands: anew in another run of PostgreSQL, or when somebody else had marked the place (`bAnew`);
		// certain after three hours.
		void Reckon(FPlaceClaim& Claim, const std::string& Running, int64_t Now, bool bAnew)
		{
			if (bAnew || Claim.Run != Running)
			{
				Claim.Run = Running;
				Claim.Since = Now;
			}
			else if ((Claim.Since != 0) && Now - Claim.Since >= CertainAfter)
			{
				Claim.Since = 0;
			}
		}

		// Marks the place with the planned word. False: it is another database's, and stays as it is.
		// review: a copy of the whole server that is started while the owner's Strata servers are all stopped, and runs for three
		// hours before one is started again, passes for the owner: the owner then becomes the copy, or, when its PostgreSQL ran on,
		// takes the mark back. What the copy deleted from records both had is gone. Nothing in the place or in the database shows
		// this from inside; only a bucket or a folder of its own for the copy keeps it from happening (README).
		// review: a clone of a running virtual machine, with its memory, has the same run of PostgreSQL: both are certain and know
		// the word until one of them has changed it, an hour at the most, and what either deletes by then is gone for both. The
		// other then finds a word it does not know and takes the mark back, but is not certain any more; the first, finding that,
		// does the same, and whichever finds a strange word while it is not certain goes to a place of its own.
		bool TakePlace(IPlaceNotes& Notes, FHeldPlace& Held, FPlaceOwner& Asked)
		{
			FPlaceClaim& Claim = Asked.Claim;
			const std::string Word = Claim.Next.empty() ? Claim.Word : Claim.Next; // empty: another server has just written it
			const std::string Mark = Asked.Fingerprint + "\n" + Word;
			std::optional<std::string> Said = Notes.Read(Asked.Own, MarkNote);
			if (!Said && Notes.Make(Asked.Own, MarkNote, Mark))
			{ // the first mark a database ever makes is its own beyond doubt
				Claim = {.Word = Word, .Next = "", .Run = Asked.Running, .Since = Claim.Word.empty() ? 0 : Held.Seconds(), .Taken = Claim.Taken};
				return true;
			}
			Said = Said ? Said : Notes.Read(Asked.Own, MarkNote); // untested: another one marked it between the two
			const FMark Its(Said.value_or(""));
			const bool bEmpty = !Said || Said->empty(); // a server stopped between making the mark and writing it
			if (!bEmpty && Its.Fingerprint != Asked.Fingerprint)
			{
				return false;
			}
			const bool bKnown = Its.Word.empty() || Claim.Knows(Its.Word);
			const bool bCertain = !Claim.Word.empty() && Claim.Run == Asked.Running && Claim.Since == 0;
			if (!bKnown && !bCertain)
			{
				return false;
			}
			if (!bKnown)
			{
				Held.Tell(Asked);
			}
			if (Said != Mark) // untested (always so): written again as it is
			{
				Notes.Write(Asked.Own, MarkNote, Mark);
			}
			Reckon(Claim, Asked.Running, Held.Seconds(), !bKnown);
			Claim.Word = Word;
			Claim.Next.clear();
			return true;
		}

		// Whether the place's mark is this database's, or one that a copy of the whole server has as well.
		bool KnowsMark(const IPlaceNotes& Notes, const FPlaceOwner& Owner)
		{
			const std::optional<std::string> Said = Notes.Read(Owner.Own, MarkNote);
			return Said && FMark(*Said).Fingerprint == Owner.Fingerprint && Owner.Claim.Knows(FMark(*Said).Word);
		}

		// Changes the word in the folder the files were in before the bucket too, every hour once it is certain whose it is.
		// review: until then it is only looked at. A first server that still keeps its files there changes the word within the
		// hour, and one that has left it for a bucket too does so when it is certain: whoever then finds a word it does not know
		// never deletes there. A folder without a mark, or of which another server of this database has another, is nobody's:
		// its files are copied into the bucket and stay. As for any place, a first server that is stopped all that time is not
		// seen, and two that become certain at the same moment both write, of which the later one's word stays.
		void KeepFolder(FFolderOfBefore& Folder, FHeldPlace& Held, const FPlaceOwner& Asked)
		{
			FPlaceOwner Of = Asked;
			FPlaceClaim& Claim = Of.Claim;
			Claim = FPlaceClaim::Read(Held.Get(FolderSetting));
			if (KnowsMark(Folder.Marks(), Of))
			{
				Reckon(Claim, Of.Running, Held.Seconds(), false);
				if (Claim.Since == 0 && !Claim.Next.empty()) // untested (without the second): another server has just written it
				{
					Folder.Marks().Write(Of.Own, MarkNote, Of.Fingerprint + "\n" + Claim.Next);
					Claim.Word = Claim.Next;
					Claim.Next.clear();
				}
				Held.Set(FolderSetting, Claim.Text());
			}
			Folder.Learn(Of);
		}

		// The database takes a new place: the one it had is another's.
		void TakeNewPlace(IPlaceNotes& Notes, FHeldPlace& Held, FPlaceOwner& Asked)
		{
			const std::string Earlier = Held.Get("database.files_before");
			Held.Set("database.files_before", Earlier + (Earlier.empty() ? "" : ",") + Asked.Own);
			Asked.Own = NewDatabaseId();
			Asked.Claim = {.Word = "", .Next = Asked.Claim.Next.empty() ? Crypto::Hex(Crypto::RandomBytes(16)) : Asked.Claim.Next, .Run = "", .Since = 0, .Taken = Held.Seconds()}; // untested (without the new word): another server of the copy came first
			Held.Set("database.uuid", Asked.Own);
			Held.Set(FolderSetting, "");        // the folder of the old id is the other's as well
			if (!TakePlace(Notes, Held, Asked)) // untested (never so): a new id is never taken
			{
				throw FError("the place for files cannot be marked: " + Asked.Own); // untested: a new id is never taken
			}
		}

		// Files put into a bucket are only there: a server started without it, or with another, would find none of them and say
		// of each that it cannot be read.
		void RememberPlace(FHeldPlace& Held, const IFileStore& Store)
		{
			const std::string Kept = Held.Get("database.files_place");
			const std::string Now = Store.PlaceName();
			if (!Kept.empty() && Kept != "yes" && Kept != Now)
			{
				throw FError("the files of this database are in the " + Kept + ": the s3_ settings have to name it");
			}
			Held.Set("database.files_place", Now);
		}

		int64_t SecondsOf(std::chrono::system_clock::time_point When) noexcept
		{
			return std::chrono::duration_cast<std::chrono::seconds>(When.time_since_epoch()).count();
		}
		// Says in the places the database used before that it still reads files there; only where there is such a place. Said
		// before the new place is saved: the other way round the original could delete between the two. A server that stops there
		// leaves the note of a database that never was, which lasts as long as one of a copy that is gone.
		void NoteReader(IPlaceNotes& Notes, const std::string& Own, const std::vector<std::string>& Before)
		{
			for (const std::string& One : Before)
			{
				if (SaysWhose(Notes, One))
				{
					Notes.Write(One, ReaderNote + Own, std::to_string(SecondsOf(std::chrono::system_clock::now())) + "\na copy of this database reads files here until it has brought them all to its own place; it writes the moment above again every hour\n");
				}
			}
		}
		// Whether a copy that left this note may still read there. One whose moment cannot be read may.
		bool MayStillRead(const std::string& Note)
		{
			const std::optional<int64_t> Written = WholeNumber(Note.substr(0, Note.find('\n')));
			return !Written || *Written > SecondsOf(std::chrono::system_clock::now() - ReaderLasts);
		}
	} // namespace

	FPlaceClaim FPlaceClaim::Read(const std::string& Text)
	{
		std::array<std::string, 5> Parts;
		size_t Index = 0;
		for (const std::string& One : Split(Text, ' '))
		{
			if (Index < Parts.size()) // untested: a setting somebody wrote into by hand
			{
				Parts.at(Index++) = One == "-" ? "" : One;
			}
		}
		return {.Word = Parts.at(0), .Next = Parts.at(1), .Run = Parts.at(2), .Since = WholeNumber(Parts.at(3)).value_or(0), .Taken = WholeNumber(Parts.at(4)).value_or(0)};
	}

	std::string FPlaceClaim::Text() const
	{
		const auto DashForNone = [](const std::string& One)
		{ return One.empty() ? std::string("-") : One; };
		return DashForNone(Word) + " " + DashForNone(Next) + " " + DashForNone(Run) + " " + std::to_string(Since) + " " + std::to_string(Taken);
	}

	bool FPlaceClaim::Knows(std::string_view Said) const noexcept
	{
		return !Said.empty() && (Said == Word || Said == Next);
	}

	bool IsMarkedLike(const IPlaceNotes& Notes, const FPlaceOwner& Owner)
	{
		const std::optional<std::string> Said = Notes.Read(Owner.Own, MarkNote);
		return Said && FMark(*Said).Fingerprint == Owner.Fingerprint;
	}

	std::string WhyFilesStay(const IPlaceNotes& Notes, const FPlaceOwner& Owner)
	{
		if (!KnowsMark(Notes, Owner))
		{
			return "their place is marked by another database, or by a copy of the whole PostgreSQL server";
		}
		if (Owner.Claim.Run != Owner.Running || (Owner.Claim.Since != 0))
		{
			return "PostgreSQL was started again, or a copy of the whole server had marked the place, and the two look the same: which of them it is, is certain once Strata has run on it for three hours";
		}
		return WhoStillReads(Notes, Owner.Own);
	}

	std::string WhoStillReads(const IPlaceNotes& Notes, const std::string& Place, const std::string& But)
	{
		for (const std::string& Reader : Notes.NotesOf(Place, ReaderNote))
		{
			const std::optional<std::string> Note = Reader == ReaderNote + But ? std::nullopt : Notes.Read(Place, Reader);
			if (Note && MayStillRead(*Note))
			{
				return "a copy of the database still reads files there (its note is " + Reader + "): they wait until it has them all, or was not started for 30 days";
			}
		}
		return "";
	}

	std::string WhyPlaceStays(const IPlaceNotes& Notes, const std::string& Place, const FPlaceOwner& Owner, const std::vector<std::string>& Before)
	{
		const bool bMarked = Notes.Read(Place, MarkNote).has_value();
		const bool bOwn = Place == Owner.Own;
		if (bOwn && bMarked)
		{
			return WhyFilesStay(Notes, Owner);
		}
		// Without a mark it is from before there were any, when no two databases shared a folder.
		const bool bBefore = std::ranges::find(Before, Place) != Before.end();
		if (!bOwn && (!bBefore || (bMarked && !Notes.Read(Place, CopiedNote))))
		{
			return "nothing says that they were this database's alone; a copy of the whole PostgreSQL server, or the one it is a copy of, may have them there";
		}
		return WhoStillReads(Notes, Place, Owner.Own);
	}

	bool SaysWhose(const IPlaceNotes& Notes, const std::string& Place)
	{
		return Notes.Read(Place, MarkNote) || Notes.Read(Place, CopiedNote); // one brought back from a backup has the latter only
	}

	void ForgetReader(IPlaceNotes& Notes, const std::string& Own, const std::vector<std::string>& Before)
	{
		for (const std::string& One : Before)
		{
			Notes.Remove(One, ReaderNote + Own);
		}
	}

	bool FFolderOfBefore::IsMarkKnown() const
	{
		return KnowsMark(*Notes, Learned());
	}

	bool FFolderOfBefore::LetsGo() const
	{
		return WhyFilesStay(*Notes, Learned()).empty();
	}

	std::string FFilePlace::WhyNothingGoes(FEnv* Env) const
	{
		const Strata::FEnv AppEnv(RequirePointed(Env).Raw());
		std::string Why;
		const auto Parameters = Cast<FIrConfigParameter>(AppEnv.Sudo()["ir.config_parameter"]);
		if (Parameters.GetParam("database.uuid", "") != Own)
		{
			Why = "the database has another place for its files by now, which this server takes up within the hour";
			return Why;
		}
		// speed: the mark is read and the readers are listed each time files are deleted
		FPlaceOwner Asked{.Own = Own, .Fingerprint = RequirePointed(Env).Store().Fingerprint(), .Running = RequirePointed(Env).Store().RunningSince(), .Claim = FPlaceClaim::Read(Parameters.GetParam(ClaimSetting, ""))};
		Why = WhyFilesStay(*Notes, Asked);
		if (Why.empty() && Folder)
		{
			Asked.Claim = FPlaceClaim::Read(Parameters.GetParam(FolderSetting, ""));
			Folder->Learn(Asked);
			// One whose mark is another's is passed over: what is in the bucket goes, and what is there stays for good.
			Why = Folder->IsMarkKnown() && !Folder->LetsGo() ? "it is not certain yet that the folder they were in before is this database's alone, or a copy still reads files there" : "";
		}
		return Why;
	}

	bool FFilePlace::IsEveryServerHere(FEnv* Env)
	{
		const Strata::FEnv AppEnv(RequirePointed(Env).Raw());
		const FPlaceClaim Claim = FPlaceClaim::Read(Cast<FIrConfigParameter>(AppEnv.Sudo()["ir.config_parameter"]).GetParam(ClaimSetting, ""));
		return Claim.Taken == 0 || (RequirePointed(Env).Store().ClockMicros() / 1000000) - Claim.Taken >= EveryServerAfter;
	}

	std::shared_ptr<IFileStore> OpenMarkedFiles(const std::shared_ptr<IPlaceNotes>& Notes, const FOpenPlace& Open, const std::shared_ptr<FFolderOfBefore>& Folder)
	{
		MakeDatabaseId();
		PlanWord();
		FHeldPlace Held(Host::NewEnv());
		FPlaceOwner Asked = Held.Asked();
		const std::string Own = Asked.Own;
		const std::string Claimed = Asked.Claim.Text();
		if (!TakePlace(*Notes, Held, Asked))
		{ // a copy of the database whose place it is, or that one of this: from now on apart
			TakeNewPlace(*Notes, Held, Asked);
		}
		Held.Set(ClaimSetting, Asked.Claim.Text());
		const std::vector<std::string> Before = EarlierIds(Held.Get("database.files_before"));
		const std::shared_ptr<IFileStore> Store = Open(Asked.Own, Before);
		if (Asked.Own == Own && Held.Get("database.files_place") == "yes" && Store->PlaceName() != "yes")
		{ // from the folder into a bucket: the claim it had to the one is kept, that to the other is new
			Held.Set(FolderSetting, Claimed);
		}
		if (Folder)
		{
			KeepFolder(*Folder, Held, Asked);
		}
		RememberPlace(Held, *Store);
		if (Held.Get("database.files_home") != Store->HomeName() && Held.Get("database.files_apart") != Asked.Own)
		{
			NoteReader(*Notes, Asked.Own, Before);
		}
		else
		{
			ForgetReader(*Notes, Asked.Own, Before); // untested: the server that brought the last file over was stopped before it said so
		}
		Held.Commit();
		Store->StandIn(std::make_shared<const FFilePlace>(Notes, Asked.Own, Before, [Notes, Open, Folder]
		{ return OpenMarkedFiles(Notes, Open, Folder); }, Folder));
		return Store;
	}

} // namespace Strata::Core
