// The bytes of whole values (Strata/sdk/SdkMemory.h, TextOver and ValuesOver): only of what has no unused ones, and each in its place.
#include "Harness.h"
#include "Strata/Sdk.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace Strata;

namespace
{
	struct FFull
	{
		int32_t First;
		int32_t Second;
	};
	struct FWithUnused
	{
		char First;
		int32_t Second; // three unused bytes before it
	};
	struct FWithUnusedEnd
	{
		int32_t First;
		char Second;
	};
	struct FHolder
	{
		std::string Text;
	};

	template <class T>
	concept CHasBytes = requires(TListView<const T> Values) { Detail::TextOver(Values); };
	template <class T>
	concept CComesFromBytes = requires(std::string_view Text) { Detail::ValuesOver<T>(Text); };

	static_assert(CHasBytes<FFull> && CHasBytes<std::array<FFull, 2>> && CHasBytes<int64_t> && CHasBytes<char>);
	static_assert(!CHasBytes<FWithUnused> && !CHasBytes<FWithUnusedEnd> && !CHasBytes<std::array<FWithUnused, 2>>);
	static_assert(!CHasBytes<FHolder> && !CHasBytes<const char*> && !CHasBytes<double> && !CHasBytes<st_value>);
	static_assert(CComesFromBytes<FFull> && CComesFromBytes<st_id> && !CComesFromBytes<FWithUnusedEnd> && !CComesFromBytes<const char*> && !CComesFromBytes<double>);

	void BasicsWholeBytesTestsEach()
	{
		Run("whole bytes: every byte of every value, in order, and none of none", []
		{
			const std::vector<uint16_t> Numbers = {0x0101, 0x0202, 0x0303};
			CHECK_EQ(std::string(Detail::TextOver(TListView<const uint16_t>(Numbers))), std::string("\1\1\2\2\3\3"));
			CHECK(Detail::TextOver(TListView<const uint16_t>()).empty());
			const std::array<FFull, 2> Alike{{FFull{.First = 1, .Second = 2}, FFull{.First = 1, .Second = 2}}};
			const TListView<const FFull> Both(Alike);
			CHECK(Detail::TextOver(Both.first(1)) == Detail::TextOver(Both.subspan(1)));
		});
	}
} // namespace

extern const FArea BasicsWholeBytesTests;
constinit const FArea BasicsWholeBytesTests("whole bytes", {}, BasicsWholeBytesTestsEach);
