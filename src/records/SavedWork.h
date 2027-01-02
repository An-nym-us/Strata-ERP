// What a whole piece of work, a request or a background job, has come to on its thread: whether any of it was saved, and
// whether it met classes that are not the database's any more. Whoever would do it again asks here first.
#pragma once

namespace Strata::Core
{

	// What is said of work that is not done again, because a part of it stays.
	inline constexpr const char* SavedInPart = "Another server changed what the database is worked with in the middle of this. It was saved in part and is not done again: look at what is there before you go on";

	// One whole piece of work on this thread, for as long as this lives. What one inside another saved, the outer one saved too.
	// review: what counts as saved: every commit that kept a change, or may have kept it (FEnv::KeepForGood), and what is saved
	// beside the records by a change of apps. What an app sent out of the server itself (a letter, a call) is not known here, as
	// it is not after a clash either.
	class FWholeWork
	{
	public:
		FWholeWork() noexcept
			: Around(Here)
		{
			Here = this;
		}
		~FWholeWork()
		{
			Here = Around;
		}
		FWholeWork(const FWholeWork&) = delete;
		FWholeWork& operator=(const FWholeWork&) = delete;
		FWholeWork(FWholeWork&&) = delete;
		FWholeWork& operator=(FWholeWork&&) = delete;

		// Something of it stays whatever happens now: it is not done again from its start.
		[[nodiscard]] bool HasSaved() const noexcept
		{
			return bSaved;
		}
		// Some transaction of it found other classes, whatever became of the words that said so.
		[[nodiscard]] bool HasOtherClasses() const noexcept
		{
			return bOtherClasses;
		}

		// Whether this thread is in the middle of one.
		static bool IsUnderWay() noexcept
		{
			return Here != nullptr;
		}
		// Whether the one this thread is in the middle of met other classes, and what is done now is a part of it.
		static bool IsWithOtherClasses() noexcept
		{
			return Here != nullptr && !bBeside && Here->bOtherClasses;
		}
		static void NoteSaved() noexcept;
		static void NoteOtherClasses() noexcept;

	private:
		friend class FBesideWork;
		static constinit thread_local FWholeWork* Here;
		static constinit thread_local bool bBeside;
		FWholeWork* const Around;
		bool bSaved = false;
		bool bOtherClasses = false;
	};

	// What is done while this lives is not a part of the work the thread does for somebody: that a login is still used, what is
	// counted, what the operator is told. All of it may be there twice, and none of it says how the work itself goes.
	class FBesideWork
	{
	public:
		FBesideWork() noexcept
			: bBefore(FWholeWork::bBeside)
		{
			FWholeWork::bBeside = true;
		}
		~FBesideWork()
		{
			FWholeWork::bBeside = bBefore;
		}
		FBesideWork(const FBesideWork&) = delete;
		FBesideWork& operator=(const FBesideWork&) = delete;
		FBesideWork(FBesideWork&&) = delete;
		FBesideWork& operator=(FBesideWork&&) = delete;

	private:
		const bool bBefore;
	};

} // namespace Strata::Core
