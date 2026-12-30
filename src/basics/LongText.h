// A text that may grow longer than the memory it should take: up to a few megabytes it is held in memory, beyond that in a
// file of its own without a name, which only this program can open and which is gone when the text is, or the program.
#pragma once

#include "basics/FairTurns.h"
#include "basics/MemoryLimits.h"
#include "basics/OpenFile.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace Strata::Core
{
	// Why a long text could not be written: the disk of the folder for temporary files has too little room left.
	inline constexpr const char* NoRoomForText = "the server has no room for an answer this long at the moment; try again later, or ask for less at once";

	// review: the disk is one for everybody. Of the room there is for long texts, which is what the disk has free but for a
	// gigabyte, one person's take a quarter at the most, however many they have, and those of one customer's networks a half
	// together; and room is counted as taken before anything is written into it, so that many texts growing at once do not use
	// the same room. A text never has more than twice its length: a short one does not hold the room of a long one. Several
	// customers of one provider are not counted together.
	class FLongText
	{
	public:
		// For as long as one lives, long texts begun on this thread are written for this person (0: nobody in particular),
		// and count with their group too.
		class FWriter
		{
		public:
			explicit FWriter(const FTurnHolder& Writer) noexcept;
			~FWriter();
			FWriter(const FWriter&) = delete;
			FWriter& operator=(const FWriter&) = delete;
			FWriter(FWriter&&) = delete;
			FWriter& operator=(FWriter&&) = delete;

		private:
			const FTurnHolder Before;
		};

		FLongText() noexcept;
		~FLongText();
		FLongText(const FLongText&) = delete;
		FLongText& operator=(const FLongText&) = delete;
		FLongText(FLongText&&) = delete;
		FLongText& operator=(FLongText&&) = delete;

		// Throws an FError of NoRoomForText when what is written does not fit.
		void Add(std::string_view Text);
		// Up to `Most` bytes from a place on; none at its end.
		std::string Read(uint64_t At, size_t Most);
		[[nodiscard]] uint64_t Size() const noexcept
		{
			return Length;
		}
		[[nodiscard]] bool IsInMemory() const noexcept
		{
			return !File;
		}

		// For tests: how much one text holds in memory; 0 for the usual.
		static void SetMostInMemory(size_t Bytes) noexcept;
		// How much of the disk all long texts may take together, a person's a quarter of it and a group's a half; 0: as much as
		// there is.
		static void SetMostOnDisk(uint64_t Bytes);

	private:
		void TakeRoom(uint64_t Whole);
		void MoveToFile();

		std::string Memory{};                  // all of it, until there is a file
		FOpenFile File{nullptr, &std::fclose}; // all of it, once it is long
		FMemoryShare Share{};                  // of what is in memory
		uint64_t Length = 0;
		uint64_t RoomTaken = 0;   // on the disk, for it to grow into
		const FTurnHolder Person; // whose it is
		bool bAtTheEnd = false;   // the file stands where the next text goes
	};
} // namespace Strata::Core
