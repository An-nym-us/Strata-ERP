// An app whose functions take keys as arguments, in every way C++ hands one over: each ends at the method of the SDK's own key.
#include <Strata/Base.h>
#include <Strata/Sdk.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

using namespace Strata;

namespace
{
	using FTold = TMethod<std::string_view()>;

	std::string ByReference(const FTold& Key, const FRecordset& On)
	{
		return std::string(Key(On));
	}
	std::string ByValue(const FTold Key, const FRecordset& On)
	{
		return std::string(Key(On));
	}
	std::string ByPointer(const FTold* Key, const FRecordset& On)
	{
		return std::string(RequirePointed(Key)(On));
	}
	template <class ResultType, class... ArgumentTypes>
	std::string Deduced(const TMethod<ResultType(ArgumentTypes...)>& Key, const FRecordset& On)
	{
		return std::string(Key(On));
	}
	// Remembered while the library is loaded, before any key has its number.
	constinit const FTold* const Kept = &Base::DisplayName;
	// One written inside a function, which is gone with it.
	std::string Assigned(const FRecordset& On)
	{
		FTold Key{"_not_this_one"};
		Key.Bind();
		Key = Base::DisplayName;
		return std::string(Key(On));
	}
	inline TMethod<int64_t()> PassedKeys{"_passed_keys"}; // one that is not constexpr
} // namespace

STRATA_APP()
{
	App.Extend("res.partner").Method(PassedKeys, [](TCall<int64_t()>& Self) -> int64_t
	{
		const FTold Copied = Base::DisplayName;
		return std::ranges::count(std::to_array<std::string>({ByReference(Base::DisplayName, Self), ByValue(Base::DisplayName, Self), ByPointer(&Base::DisplayName, Self), Deduced(Base::DisplayName, Self), std::string((*Kept)(Self)), Assigned(Self), std::string(Copied(Self))}), "Ada");
	});
}

void StrataAppFiles(Strata::FApp& /*unused*/) noexcept(false)
{
}
