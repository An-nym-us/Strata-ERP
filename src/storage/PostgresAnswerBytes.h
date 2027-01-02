// What the answer to a page takes in memory while it is read from PostgreSQL (StorePostgres.cpp).
#pragma once

#include "basics/Values.h"
#include "storage/Store.h"

#include <cstddef>
#include <functional>
#include <libpq-fe.h>
#include <vector>

namespace Strata::Core
{

	// What the answer to a page takes in memory while it is read, told to the page (FStorePage::Held) before a piece is copied.
	class FAnswerBytes
	{
	public:
		explicit FAnswerBytes(const FStorePage& InPage) noexcept
			: Page(InPage)
		{
		}
		// A piece has come: it and the copy of it are both there for a while.
		void Expect(const PGresult* Piece)
		{
			const size_t Coming = Bytes + (2 * PQresultMemorySize(Piece));
			if (Page.get().Held && Coming > Told + Step)
			{
				Page.get().Held(Coming);
				Told = Coming;
			}
		}
		void Add(const std::vector<FVal>& Line) noexcept
		{
			Bytes += BytesOf(Line);
		}
		void TellAll() const
		{
			if (Page.get().Held && (Bytes != 0U)) // nothing found: nothing to ask about
			{
				Page.get().Held(Bytes);
			}
		}

	private:
		// Rows that come one by one are told of together: who is told looks through all that an environment holds.
		static constexpr size_t Step = size_t{64} << 10U;
		std::reference_wrapper<const FStorePage> Page;
		size_t Bytes = 0, Told = 0;
	};

} // namespace Strata::Core
