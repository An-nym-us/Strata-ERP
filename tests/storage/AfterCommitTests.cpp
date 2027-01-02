// What follows a commit, when one environment has worked in the transaction of another: the one that commits takes it over.
#include "Harness.h"
#include "records/AfterCommit.h"
#include "records/Transaction.h"
#include "worlds/NoMemoryLeft.h"

#include <exception>
#include <set>
#include <string>

using namespace Strata;

namespace
{
	void StorageAfterCommitTestsEach()
	{
		Run("after a commit: the bytes another environment stored are taken over with no memory left, each once", []
		{
			if (!CanBeWithoutMemory())
			{
				Skip("the address sanitizer ends the program when there is no memory", "a build without the address sanitizer");
				return;
			}
			const std::string Mine(64, 'a');
			const std::string Theirs(64, 'b');
			const std::string Later(64, 'c'); // as long as keys are: a text of its own memory
			Core::FAfterCommit Owner;
			Core::FAfterCommit Other;
			Owner.NoteBytesStored(Mine, 0);
			Other.NoteBytesStored(Theirs, 3);
			bool bHadNone = false;
			bool bKept = false;
			bool bTaken = false;
			bool bLeft = true;
			{
				const FNoMemoryLeft Nothing;
				try
				{
					Owner.NoteBytesStored(Later, 0);
				}
				catch (const std::exception&)
				{
					bHadNone = true;
				}
				Owner.TakeOver(Other); // an exception here would end the whole server: a loan of the transaction ends in a destructor
				bKept = Owner.HasStored(Mine);
				bTaken = Owner.HasStored(Theirs);
				bLeft = Other.HasStored(Theirs);
			}
			CHECK(bHadNone);
			CHECK(bKept && bTaken);
			CHECK(!bLeft); // else they go with the other, and the saved row that names them has no bytes
			Other.NoteBytesStored(Later, 1);
			CHECK(Other.HasStored(Later) && !Owner.HasStored(Later));
		});

		Run("after a commit: a transaction that was lent is taken back with no memory left, with the bytes held in it", []
		{
			if (!CanBeWithoutMemory())
			{
				Skip("the address sanitizer ends the program when there is no memory", "a build without the address sanitizer");
				return;
			}
			Core::FTransaction Lender(nullptr, nullptr);
			Core::FTransaction Borrower(nullptr, nullptr); // neither opens a connection
			Lender.NoteBytesGroup(3);
			Lender.LendTo(Borrower);
			Borrower.NoteBytesGroup(7);
			CHECK_ERROR("one transaction", Lender.RequireUnshared());
			CHECK_ERROR("one transaction", Borrower.RequireUnshared());
			{
				const FNoMemoryLeft Nothing;
				Lender.TakeBack(Borrower); // an exception here would end the whole server, as above
			}
			CHECK(Lender.BytesGroups() == (std::set<int>{3, 7}));
			CHECK(Borrower.BytesGroups().empty() && !Borrower.IsOpen());
			Lender.RequireUnshared();
			Borrower.RequireUnshared();
		});
	}
} // namespace

extern const FArea StorageAfterCommitTests;
constinit const FArea StorageAfterCommitTests("after a commit", {}, StorageAfterCommitTestsEach);
