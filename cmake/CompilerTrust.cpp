// Run by cmake/StrataApp.cmake when a build folder is made: does this compiler keep what an object holds? cl 19.51.36248 and
// 19.52.37029 lose the numbers of an object that a function gives back when a check that may throw stands before their next use: a
// set of records counts as empty and the loop over it is left out, without a word (996). Of the two classes below the first is made
// as FRecordset is (wrong in 19.52 with /sdl), the second writes its numbers later (wrong in both). Ends with 0 when all are right.
namespace
{
	struct FRows
	{
		const int* Model;
		const unsigned* Ids;
		unsigned Num;
		unsigned Unused;
	};

	// Asked through pointers the compiler cannot see through, as the host's functions are.
	int KeepAll(const void* /*Asked*/, FRows Rows)
	{
		return Rows.Num == 3 ? 1 : 0;
	}
	const void* AskAs(const void* Asked, int /*bSystem*/)
	{
		return Asked;
	}
	int (*volatile const Keep)(const void*, FRows) = KeepAll;
	const void* (*volatile const As)(const void*, int) = AskAs;

	// Its numbers are given to its members.
	class FGiven
	{
		const void* Asked = nullptr;
		FRows Rows{};

	public:
		FGiven(const void* InAsked, FRows InRows) noexcept
			: Asked(InAsked), Rows(InRows)
		{
		}
		[[nodiscard]] const void* Through() const
		{
			if (Asked == nullptr)
			{
				throw 1;
			}
			return Asked;
		}
		[[nodiscard]] FGiven Sudo() const
		{
			return {As(Through(), 1), Rows};
		}
		void LockForChange() const
		{
			if (Keep(Through(), Rows) == 0)
			{
				throw 2;
			}
		}
		[[nodiscard]] unsigned Num() const noexcept
		{
			return Rows.Num;
		}
	};

	// Its numbers are written once it stands: wrong without /sdl too.
	class FWritten
	{
		const void* Asked = nullptr;
		FRows Rows{};

	public:
		FWritten(const void* InAsked, FRows InRows) noexcept
			: Asked(InAsked)
		{
			Rows = InRows;
		}
		[[nodiscard]] const void* Through() const
		{
			if (Asked == nullptr)
			{
				throw 1;
			}
			return Asked;
		}
		[[nodiscard]] FWritten Sudo() const
		{
			return {As(Through(), 1), Rows};
		}
		void LockForChange() const
		{
			if (Keep(Through(), Rows) == 0)
			{
				throw 2;
			}
		}
		[[nodiscard]] unsigned Num() const noexcept
		{
			return Rows.Num;
		}
	};

	template <typename SetType>
	unsigned CountKept(const SetType& Records)
	{
		const SetType Kept = Records.Sudo();
		Kept.LockForChange();
		return Kept.Num();
	}
	template <typename SetType>
	unsigned LoopKept(const SetType& Records)
	{
		SetType Kept = Records.Sudo();
		Kept.LockForChange();
		unsigned Seen = 0;
		for (unsigned Index = 0; Index != Kept.Num(); ++Index)
		{
			Seen += static_cast<unsigned>(As(&Seen, 1) != nullptr);
		}
		return Seen;
	}

	unsigned (*volatile const GivenCount)(const FGiven&) = CountKept<FGiven>;
	unsigned (*volatile const GivenLoop)(const FGiven&) = LoopKept<FGiven>;
	unsigned (*volatile const WrittenCount)(const FWritten&) = CountKept<FWritten>;
	unsigned (*volatile const WrittenLoop)(const FWritten&) = LoopKept<FWritten>;
} // namespace

int main()
{
	const int Model = 1;
	const unsigned Ids[3] = {7, 8, 9};
	const FRows Rows{&Model, &Ids[0], 3, 0};
	const FGiven Given(&Model, Rows);
	const FWritten Written(&Model, Rows);
	int Wrong = 0;
	Wrong += static_cast<int>(GivenCount(Given) != 3);
	Wrong += static_cast<int>(GivenLoop(Given) != 3) * 2;
	Wrong += static_cast<int>(WrittenCount(Written) != 3) * 4;
	Wrong += static_cast<int>(WrittenLoop(Written) != 3) * 8;
	return Wrong;
}
