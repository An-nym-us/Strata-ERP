// Places in lists, numbers of another kind and pointers, looked at before they are used (Strata/sdk/SdkChecks.h): at their edges, and one
// past them. And what an app's own copy of a key does to
// the list of keys, and a name the host cannot keep.
#include "Harness.h"
#include "Strata/Sdk.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

using namespace Strata;

namespace
{
	// Refused as a fault of whoever asked, never as something a person did wrong: an FFault that says `Words`.
	template <class WorkType>
	void CheckFault(const std::string& Words, const WorkType& Work)
	{
		std::string Said = "nothing";
		try
		{
			Work();
		}
		catch (const FFault& Fault)
		{
			Said = Fault.what();
		}
		CHECK_EQ(Said, Words);
	}
	// A host that has no memory left for a name.
	st_name STRATA_CALL KeepsNothing(const char* /*unused*/, uint64_t /*unused*/) noexcept
	{
		return 0;
	}
	constexpr double Endless = std::numeric_limits<double>::infinity();
	constexpr double NoNumber = std::numeric_limits<double>::quiet_NaN();

	void BasicsCheckTestsEach()
	{
		Run("checks: a place in a list is given up to the last one, and the one behind it is refused in words", []
		{
			std::vector<int> Numbers{7, 8, 9};
			const TListView<int> Items = Detail::ListOf(Numbers.data(), Numbers.size());
			CHECK_EQ(Items.at(0), 7);
			CHECK_EQ(Items.at(2), 9);
			CheckFault("place 3 was asked of a list of 3, whose places start at 0", [&]
			{ return Items.at(3); });
			CheckFault("place 18446744073709551615 was asked of a list of 3, whose places start at 0", [&]
			{ return Items.at(SIZE_MAX); });
			CheckFault("place 0 was asked of a list of 0, whose places start at 0", []
			{ return TListView<const int>().at(0); });
			Items.at(1) = 80; // the items themselves, not a copy
			CHECK_EQ(Numbers.at(1), 80);
			CHECK_EQ(Items[2], 9); // in brackets it is looked at too
			CheckFault("place 3 was asked of a list of 3, whose places start at 0", [&]
			{ return Items[3]; });
			int Total = 0;
			for (const int Number : Items)
			{
				Total += Number;
			}
			CHECK_EQ(Total, 96);
		});

		Run("checks: a part of a list goes to its end and no further", []
		{
			const std::array<int, 3> Numbers{{7, 8, 9}};
			const TListView<const int> Items(Numbers);
			CHECK_EQ(Items.subspan(1).size(), size_t{2});
			CHECK_EQ(Items.subspan(1).at(0), 8);
			CHECK_EQ(Items.subspan(3).size(), size_t{0});
			CHECK_EQ(Items.first(2).size(), size_t{2});
			CHECK_EQ(Items.first(2).at(1), 8);
			CHECK_EQ(Items.first(3).size(), size_t{3});
			CheckFault("place 2 was asked of a list of 2, whose places start at 0", [&]
			{ return Items.first(2).at(2); }); // it is there, but not in this part
			CheckFault("place 4 was asked of a list of 3, whose places start at 0", [&]
			{ return Items.subspan(4).size(); });
			CheckFault("place 4 was asked of a list of 3, whose places start at 0", [&]
			{ return Items.first(4).size(); });
		});

		Run("checks: a whole number as another kind is that number, or it is refused", []
		{
			CHECK_EQ(NumberAs<uint32_t>(uint64_t{4294967295}), UINT32_MAX);
			CheckFault("the number 4294967296 does not fit in 4 bytes", []
			{ return NumberAs<uint32_t>(uint64_t{4294967296}); });
			CHECK_EQ(NumberAs<uint32_t>(0), uint32_t{0});
			CheckFault("the number -1 does not fit in 4 bytes", []
			{ return NumberAs<uint32_t>(-1); });
			CHECK_EQ(NumberAs<int>(int64_t{INT32_MIN}), INT32_MIN);
			CheckFault("the number -2147483649 does not fit in 4 bytes", []
			{ return NumberAs<int>(int64_t{INT32_MIN} - 1); });
			CHECK_EQ(NumberAs<int64_t>(uint64_t{INT64_MAX}), INT64_MAX);
			CheckFault("the number 9223372036854775808 does not fit in 8 bytes", []
			{ return NumberAs<int64_t>(uint64_t{INT64_MAX} + 1); });
			CHECK_EQ(NumberAs<char>(int64_t{65}), 'A'); // letters too
			CheckFault("the number 256 does not fit in 1 bytes", []
			{ return NumberAs<unsigned char>(256); });
			CheckFault("the number -28 does not fit in 1 bytes", [] // a letter past the first 128, whose byte is asked for with NumberCutTo
			{ return NumberAs<unsigned char>(int8_t{-28}); });
			static_assert(NumberAs<uint8_t>(255) == 255);
		});

		Run("checks: a number cut to another kind keeps its lowest bits, and a fraction is cut towards zero and stays in reach", []
		{
			CHECK_EQ(NumberCutTo<uint8_t>(uint64_t{0x1234}), uint8_t{0x34});
			CHECK_EQ(NumberCutTo<unsigned char>(int8_t{-28}), uint8_t{228});
			CHECK_EQ(NumberCutTo<uint32_t>(-1), UINT32_MAX);
			CHECK_EQ(NumberCutTo<int64_t>(2.9), int64_t{2});
			CHECK_EQ(NumberCutTo<int64_t>(-2.9), int64_t{-2});
			CHECK_EQ(NumberCutTo<uint32_t>(-0.9), uint32_t{0});
			CHECK_EQ(NumberCutTo<uint32_t>(-1.5), uint32_t{0});
			CHECK_EQ(NumberCutTo<uint32_t>(4294967294.0), UINT32_MAX - 1);
			CHECK_EQ(NumberCutTo<uint32_t>(4294967295.0), UINT32_MAX);
			CHECK_EQ(NumberCutTo<uint32_t>(4294967296.0), UINT32_MAX);
			CHECK_EQ(NumberCutTo<int64_t>(0x1p62), NumberAs<int64_t>(uint64_t{1} << 62U));
			CHECK_EQ(NumberCutTo<int64_t>(0x1p63), INT64_MAX);
			CHECK_EQ(NumberCutTo<int64_t>(-0x1p63), INT64_MIN);
			CHECK_EQ(NumberCutTo<int64_t>(-1e300), INT64_MIN);
			CHECK_EQ(NumberCutTo<int>(Endless), INT32_MAX);
			CHECK_EQ(NumberCutTo<int>(-Endless), INT32_MIN);
			CHECK_EQ(NumberCutTo<int>(NoNumber), 0);
			CHECK_EQ(NumberCutTo<double>(int64_t{3}), 3.0);
		});

		Run("checks: what a pointer points to is given, and a pointer to nothing is refused", []
		{
			int Number = 7;
			RequirePointed(&Number) = 8;
			CHECK_EQ(Number, 8);
			int* Nothing = nullptr;
			CheckFault("a pointer to nothing was used", [&]
			{ return RequirePointed(Nothing); });
		});

		// A length is kept in 32 bits: cut, a text of 4 GB and a letter was kept as one letter and nobody was told.
		Run("checks: a text longer than a value can say is refused, not kept shorter", []
		{
			const std::string Letter = "x";
			CheckFault("a text of 4294967297 bytes is longer than a value can be", [&]
			{ return FValue(std::string_view(Letter.data(), (size_t{1} << 32U) + 1)); }); // only its length is looked at, never its letters
			CHECK_EQ(FValue(std::string_view(Letter)).AsStr(), "x");
		});

		Run("checks: a key given another key's name is called that, a copy too, and the other keeps its own", []
		{
			TField<int64_t> First("first");
			const TField<int64_t> Second("second");
			First.Bind();
			First = Second;
			CHECK_EQ(std::string_view(First.Text), "second");
			CHECK_EQ(First.NameNumber(), Detail::MakePermanentName("second"));
			First = TField<int64_t>("third");
			CHECK_EQ(First.NameNumber(), Detail::MakePermanentName("third"));
			CHECK_EQ(Second.NameNumber(), Detail::MakePermanentName("second"));
			const TField<int64_t> Copy(First);
			CHECK_EQ(std::string_view(Copy.Text), "third");
			CHECK_EQ(Copy.NameNumber(), First.NameNumber());
		});

		// The host answers 0 for a name it could not keep, which is the number of no name: a value given under it would be lost.
		Run("checks: a name the host could not keep is refused, and no name is no error", []
		{
			const st_host_api* const Before = GApi;
			st_host_api Forgetful{};
			Forgetful.make_permanent_name = &KeepsNothing;
			GApi = &Forgetful;
			CheckFault("there is no memory left for the name 'state'", []
			{ return Detail::MakePermanentName("state"); });
			CHECK_EQ(Detail::MakePermanentName(""), st_name{0});
			GApi = Before;
		});
	}
} // namespace

extern const FArea BasicsCheckTests;
constinit const FArea BasicsCheckTests("checks", {}, BasicsCheckTestsEach);
