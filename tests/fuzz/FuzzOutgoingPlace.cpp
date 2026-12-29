// Fuzz target: where a connection may go, as a person or the settings file writes it (ReadInsidePlace, ReadNetwork, ReadOutgoingRule).
// Whatever it is, it is a plain name or address with a port that can be, or it is refused; and a rule that was read is
// written as one that reads the same.
#include "Fuzz.h"
#include "Strata/Sdk.h"

#include "wire/OutgoingRule.h"

#include <stdexcept>
#include <string>

namespace
{
	using namespace Strata;
	using namespace Strata::Network;

	void ExpectNetwork(const FNetwork& Network)
	{
		Fuzz::Expect((Network.First.Count == 4 || Network.First.Count == 16) && Network.Bits >= 0 && Network.Bits <= NumberAs<int>(Network.First.Count) * 8, "a network that is none");
	}

	void ExpectPlace(const FInsidePlace& Place)
	{
		Fuzz::Expect(IsPlainHostName(Place.Host), "a place that is no name and no address");
		Fuzz::Expect(Place.Port >= FInsidePlace::EveryPort && Place.Port <= 65535, "a port there is not");
	}
} // namespace

STRATA_FUZZ_TARGET(OutgoingPlace)
{
	Fuzz::WasTaken<std::invalid_argument>([&]
	{
		const FInsidePlace Place = ReadInsidePlace(Input);
		ExpectPlace(Place);
		Fuzz::Expect(Place.Port != FInsidePlace::EveryPort, "a place open on every port, which only a test may have");
	});
	Fuzz::WasTaken<std::invalid_argument>([&]
	{
		ExpectNetwork(ReadNetwork(Input));
	});
	Fuzz::WasTaken<std::invalid_argument>([&]
	{
		const FOutgoingRule Rule = ReadOutgoingRule(Input);
		Fuzz::Expect(Rule.Inside.size() <= MostInsidePlaces && Rule.Refused.size() <= MostInsidePlaces && !Rule.bOperators, "a rule that allows more than one can");
		for (const FInsidePlace& Place : Rule.Inside)
		{
			ExpectPlace(Place);
		}
		for (const FNetwork& Network : Rule.Refused)
		{
			ExpectNetwork(Network);
		}
		const std::string Written = WriteOutgoingRule(Rule);
		Fuzz::Expect(WriteOutgoingRule(ReadOutgoingRule(Written)) == Written, "a rule that does not read as it was written");
	});
}
