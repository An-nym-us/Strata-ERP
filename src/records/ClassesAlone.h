// The mark of a thread that changes the classes within one transaction: its first transaction has them alone, and no other is
// begun beside it (IStore::BeginWithClassesAlone).
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>

namespace Strata::Core
{

	// For how long the classes are tried for in all, in milliseconds. Tests set another.
	extern std::atomic<int> GClassesAlonePatienceMs;
	// What is said, word for word, where others did not let go of them for that long: nothing has changed then.
	inline constexpr const char* ClassesNotFree = "the models of this database are in use by work that takes long: nothing was changed, try again when it is done";
	// What another transaction is refused with on the thread that has them.
	inline constexpr const char* ClassesHeldHere = "the models of this database are being changed here, in one transaction: nothing else is begun beside it";

	// While one of these lives, the first transaction its thread opens (FTransaction) has the classes alone, and every other is
	// refused at once: PostgreSQL sees no deadlock where a thread waits on one connection for what it holds on another. What was
	// begun beside the classes before (EClassesShare::Beside) goes on, as the turn of apps does. It outlives that transaction.
	class FClassesAlone
	{
		enum class EStage : uint8_t
		{
			Waits, // no transaction was begun yet
			Held,
			Over // it ended, kept or taken back
		};

	public:
		FClassesAlone(); // refused on a thread that has one
		~FClassesAlone();
		FClassesAlone(const FClassesAlone&) = delete;
		FClassesAlone& operator=(const FClassesAlone&) = delete;
		FClassesAlone(FClassesAlone&&) = delete;
		FClassesAlone& operator=(FClassesAlone&&) = delete;

		// What the transaction that has the classes keeps until it has ended. Empty: one as every other.
		class FHold
		{
		public:
			FHold() noexcept = default;
			FHold(const FHold&) = delete;
			FHold& operator=(const FHold&) = delete;
			FHold(FHold&& Other) noexcept;
			FHold& operator=(FHold&& Other) noexcept;
			~FHold();
			[[nodiscard]] bool IsEmpty() const noexcept
			{
				return Stage == nullptr;
			}
			// The transaction is open. One that was not got may be tried for again.
			void NoteBegan() noexcept
			{
				bBegan = true;
			}

		private:
			friend class FClassesAlone;
			void LetGo() noexcept;
			std::shared_ptr<EStage> Stage{};
			bool bBegan = false;
		};
		// For the transaction this thread is about to open. Throws ClassesHeldHere where that is not its first.
		static FHold Take();
		// Throws ClassesHeldHere where this thread may not begin one by any other way: none at all, or `bBeside` the classes none
		// while they are held.
		static void RefuseAnother(bool bBeside);

	private:
		const std::shared_ptr<EStage> Stage;
	};

} // namespace Strata::Core
