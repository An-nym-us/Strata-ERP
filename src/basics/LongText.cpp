// A text that may grow longer than the memory it should take (LongText.h).
#include "basics/LongText.h"
#include "basics/Crypto.h"
#include "basics/FairTurns.h"
#include "basics/KeptToTheEnd.h"
#include "basics/OpenFile.h"
#include "basics/WithoutThrowing.h"

#include <Strata/Sdk.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <map>
#include <mutex>
#include <string_view>
#include <system_error>
#include <utility>

#ifndef _WIN32
#	include <fcntl.h>
#	include <unistd.h>
#endif

namespace Strata::Core
{
	namespace
	{
		constexpr size_t UsuallyInMemory = size_t{4} * 1024 * 1024;
		constexpr uint64_t UsuallyLeftFree = uint64_t{1024} * 1024 * 1024;
		constexpr uint64_t MostAhead = uint64_t{32} * 1024 * 1024; // taken beyond what is needed now, so that the disk is not asked for each line
		constexpr uint64_t PartOfOne = 4, PartOfGroup = 2;         // one person's texts take this part of the room, a group's this

		std::atomic<size_t> GMostInMemory{UsuallyInMemory};
		constinit thread_local FTurnHolder GWriter{0};

		// The room on the disk that long texts take, all of them together, each person's and each group's.
		class FRoom
		{
		public:
			FRoom() = default;
			FRoom(const FRoom&) = delete;
			FRoom& operator=(const FRoom&) = delete;
			FRoom(FRoom&&) = delete;
			FRoom& operator=(FRoom&&) = delete;
			~FRoom() = delete; // kept to the program's end

			// Takes some of it for a person. False when there is not so much, or not for them.
			bool Take(const FTurnHolder& Person, uint64_t Bytes)
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				const uint64_t OnDisk = Free() + Written; // what was written is no longer free, but was
				const uint64_t ForAll = (Most != 0U) ? std::min(Most, OnDisk) : OnDisk;
				const bool bFits = Taken + Bytes <= ForAll && TakenBy(ByPerson, Person.Number) + Bytes <= ForAll / PartOfOne &&
				                   (Person.Group == 0 || TakenBy(ByGroup, Person.Group) + Bytes <= ForAll / PartOfGroup);
				if (bFits)
				{
					uint64_t& Theirs = ByPerson[Person.Number];
					uint64_t& OfGroup = ByGroup[Person.Group]; // both are there before anything is counted
					Taken += Bytes;
					Theirs += Bytes;
					OfGroup += Bytes;
				}
				return bFits;
			}
			void NoteWritten(uint64_t Bytes)
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Written += Bytes;
			}
			// A text is gone, that had taken so much and written so much of it.
			void GiveBack(const FTurnHolder& Person, uint64_t Bytes, uint64_t OfIt)
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Taken -= Bytes;
				Written -= OfIt;
				GiveBackOf(ByPerson, Person.Number, Bytes);
				GiveBackOf(ByGroup, Person.Group, Bytes);
			}
			void SetMost(uint64_t Bytes)
			{
				const std::scoped_lock<std::mutex> Lock(Mutex);
				Most = Bytes;
			}

		private:
			using FTaken = std::map<int64_t, uint64_t>;

			static uint64_t TakenBy(const FTaken& Some, int64_t Whose)
			{
				const auto Found = Some.find(Whose);
				return Found == Some.end() ? 0 : Found->second;
			}
			static void GiveBackOf(FTaken& Some, int64_t Whose, uint64_t Bytes)
			{
				const auto Theirs = Some.find(Whose);
				Theirs->second -= Bytes;
				if (Theirs->second == 0)
				{
					Some.erase(Theirs); // untested: only that it does not grow
				}
			}

			// How much more may be written; none where the disk cannot say.
			static uint64_t Free()
			{
				std::error_code Failed;
				const std::filesystem::space_info Disk = std::filesystem::space(std::filesystem::temp_directory_path(Failed), Failed);
				return !Failed && Disk.available > UsuallyLeftFree ? Disk.available - UsuallyLeftFree : 0; // untested (> as >=): to the byte
			}

			std::mutex Mutex{};
			FTaken ByPerson{}, ByGroup{};
			uint64_t Taken = 0, Written = 0;
			uint64_t Most = 0; // for all of them, whatever the disk has; 0: no such limit
		};

		FRoom& Room()
		{
			static TKeptToTheEnd<FRoom> const One;
			return *One; // numbers alone: each open file is its text's own
		}

		// Opens a new file in the folder for temporary files that nobody else can open and that goes when it is closed, or with
		// the program however that ends; none when there cannot be one.
		// review: it holds what a person asked for. On Windows it is opened for this program alone (no sharing, not handed to a
		// program it starts) and deleted when closed; elsewhere it is made for this account alone and loses its name at once.
		FOpenFile OpenNamelessFile()
		{
			const std::filesystem::path Place = std::filesystem::temp_directory_path() / ("strata-" + Crypto::Hex(Crypto::RandomBytes(16)));
#ifdef _WIN32
			return OpenFile(Place, "w+bxNTD");
#else
			const int Opened = ::open(Place.c_str(), O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, S_IRUSR | S_IWUSR);
			if (Opened >= 0)
			{
				::unlink(Place.c_str());
			}
			std::FILE* const Out = Opened < 0 ? nullptr : ::fdopen(Opened, "w+b");
			if (Opened >= 0 && !Out)
			{
				::close(Opened);
			}
			return FOpenFile(Out, &std::fclose);
#endif
		}
	} // namespace

	void FLongText::SetMostInMemory(size_t Bytes) noexcept
	{
		GMostInMemory = (Bytes != 0U) ? Bytes : UsuallyInMemory;
	}

	void FLongText::SetMostOnDisk(uint64_t Bytes)
	{
		Room().SetMost(Bytes);
	}

	FLongText::FWriter::FWriter(const FTurnHolder& Writer) noexcept
		: Before(std::exchange(GWriter, Writer))
	{
	}

	FLongText::FWriter::~FWriter()
	{
		GWriter = Before;
	}

	FLongText::FLongText() noexcept
		: Person(GWriter)
	{
		WithoutThrowing("making the room of long texts", []
		{ Room(); }); // untested: made before the first text, it is there until the last is gone
	}

	FLongText::~FLongText()
	{
		if (RoomTaken > 0)
		{
			WithoutThrowing("the room of a long text was not given back", [this]
			{ Room().GiveBack(Person, RoomTaken, File ? Length : 0); }); // untested (Length, always so): room is taken a moment before there is a file
		}
	}

	void FLongText::Add(std::string_view Text)
	{
		if (!File && Memory.size() + Text.size() <= GMostInMemory)
		{
			Memory += Text;
			Length += Text.size();
			Share.Keep(Memory.size());
			return;
		}
		TakeRoom(Length + Text.size());
		if (!File)
		{
			MoveToFile();
		}
		// Where a write fails, the file stands anywhere: the next text finds its place anew
		const bool bThere = std::exchange(bAtTheEnd, false) || GoTo(File.get(), Length); // untested (bAtTheEnd, left true): only after a disk that failed
		if (!bThere || !WriteBytes(File.get(), Text))
		{
			throw FError(NoRoomForText); // untested: a disk that fails, or was filled by others since it was asked
		}
		bAtTheEnd = true;
		Length += Text.size();
		Room().NoteWritten(Text.size());
	}

	// Has room on the disk for a text of this length. What is there already stays as it is when there is too little.
	void FLongText::TakeRoom(uint64_t Whole)
	{
		if (Whole <= RoomTaken)
		{
			return;
		}
		const uint64_t Needed = Whole - RoomTaken;
		const uint64_t More = std::max(Needed, std::min(Length, MostAhead)); // as much again as there is
		if (Room().Take(Person, More))
		{
			RoomTaken += More;
		}
		else if (Room().Take(Person, Needed))
		{
			RoomTaken += Needed;
		}
		else
		{
			throw FError(NoRoomForText);
		}
	}

	void FLongText::MoveToFile()
	{
		FOpenFile Opened(nullptr, &std::fclose);
		try
		{
			Opened = OpenNamelessFile();
		}
		catch (const std::filesystem::filesystem_error&)
		{                                // untested: a computer without a folder for temporary files
			throw FError(NoRoomForText); // untested: as above
		}
		if (!Opened || !WriteBytes(Opened.get(), Memory))
		{
			throw FError(NoRoomForText); // untested: as above, or a full disk
		}
		File = std::move(Opened);
		bAtTheEnd = true;
		Room().NoteWritten(Memory.size());
		Memory = std::string();
		Share.Keep(0);
	}

	std::string FLongText::Read(uint64_t At, size_t Most)
	{
		std::string Out;
		if (At >= Length)
		{
			return Out;
		}
		const auto Wanted = NumberAs<size_t>(std::min<uint64_t>(Most, Length - At));
		if (!File)
		{
			Out.assign(Memory, NumberAs<size_t>(At), Wanted);
			return Out;
		}
		Out.assign(Wanted, '\0');
		bAtTheEnd = false;
		if (!GoTo(File.get(), At) || ReadBytes(File.get(), Out) != Wanted)
		{
			throw FError("what was written of a long answer could not be read again"); // untested: a disk that fails
		}
		return Out;
	}
} // namespace Strata::Core
