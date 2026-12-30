// Names of databases (DatabaseNames.h).
#include "Strata/Sdk.h"
#include "databases/DatabaseNames.h"

#include "basics/OpenFile.h"
#include "basics/Text.h"
#include "basics/Values.h"
#include "server/HttpEdge.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>

namespace Strata::Databases
{

	std::string WhyNoName(const std::string& Name)
	{
		const bool bGood = !Name.empty() && Name.size() <= 63 && Ascii::IsLetterOrDigit(Name.front()) && !Name.ends_with('.') && Ascii::AreLettersDigitsOr(Name, ".-_");
		if (!bGood)
		{
			return "a database is called by 1 to 63 letters, digits, dots, hyphens and underscores, beginning with a letter or a digit and ending with no dot";
		}
		// Its files are a folder of that name, which Windows would take for a device (problem 359).
		return Core::IsDeviceName(Core::PathFrom(Name)) ? "on Windows '" + Name + "' is the name of a device, not of a folder: choose another" : "";
	}

	std::string NameByAddress(const std::string& Filter, const std::string& Host)
	{
		const std::string Plain = Host.starts_with("www.") ? Host.substr(4) : Host;
		std::string Out;
		const size_t Begin = Filter.starts_with('^') ? 1 : 0;
		const size_t End = Filter.size() - (Filter.ends_with('$') ? 1 : 0);
		for (size_t At = Begin; At < End; ++At)
		{
			const std::string_view Two = std::string_view(Filter).substr(At, 2);
			if (Two == "%d" || Two == "%h")
			{
				Out += Two == "%h" ? Host : Plain.substr(0, Plain.find('.'));
				++At;
				continue;
			}
			Out += Filter.at(At);
		}
		return WhyNoName(Out).empty() ? Out : "";
	}

	namespace
	{
		// A filter taken apart: the first sign in it, and what stands before that and after the last.
		struct FFilterParts
		{
			std::string Before{}, After{}, Sign{}; // the last: "%d" or "%h"; empty: there is none, and Before is all of it
			bool bOneSign = true;

			explicit FFilterParts(const std::string& Filter)
			{
				const size_t Begin = Filter.starts_with('^') ? 1 : 0;
				const std::string Plain = Core::Lower(std::string_view(Filter).substr(Begin, Filter.size() - Begin - (Filter.ends_with('$') ? 1 : 0)));
				const size_t First = std::min(Plain.find("%d"), Plain.find("%h"));
				Before = Plain.substr(0, First);
				if (First == std::string::npos)
				{
					return;
				}
				Sign = Plain.substr(First, 2);
				const size_t LastOfH = Plain.rfind("%h");
				size_t Last = Plain.rfind("%d");
				if (Last == std::string::npos || (LastOfH != std::string::npos && LastOfH > Last))
				{
					Last = LastOfH;
				}
				After = Plain.substr(Last + 2);
				bOneSign = First == Last;
			}
		};
	} // namespace

	bool CanBeOpened(const std::string& Filter, const std::string& Name)
	{
		const FFilterParts Parts(Filter);
		if (Parts.Sign.empty())
		{
			return IsSameName(Parts.Before, Name);
		}
		const std::string Given = Core::Lower(Name);
		if (Given.size() <= Parts.Before.size() + Parts.After.size() || !Given.starts_with(Parts.Before) || !Given.ends_with(Parts.After))
		{
			return false;
		}
		// The first part of an address has no dot in it.
		return !Parts.bOneSign || Parts.Sign == "%h" || !Strata::HasPart(Given.substr(Parts.Before.size(), Given.size() - Parts.Before.size() - Parts.After.size()), '.');
	}

	std::string AddressOf(const std::string& Filter, const std::string& Name, const std::string& Host)
	{
		std::string Own;
		const FFilterParts Parts(Filter);
		if (!CanBeOpened(Filter, Name) || !Parts.bOneSign)
		{
			return Own;
		}
		if (Parts.Sign.empty())
		{
			Own = Host;
			return Own;
		}
		Own = Core::Lower(Name).substr(Parts.Before.size(), Name.size() - Parts.Before.size() - Parts.After.size());
		if (Parts.Sign != "%h" && (Server::IsLocalAddress(Host) || Host.ends_with(".localhost")))
		{
			Own += ".localhost";
		}
		else if (Parts.Sign != "%h")
		{
			const size_t DotAt = Host.find('.');
			const bool bDeeper = DotAt != std::string::npos && Host.find('.', DotAt + 1) != std::string::npos; // untested (always so): npos + 1 is 0
			Own += "." + (bDeeper ? Host.substr(DotAt + 1) : Host);
		}
		return Own;
	}

	bool IsSameName(const std::string& Left, const std::string& Right)
	{
		return Core::Lower(Left) == Core::Lower(Right);
	}

} // namespace Strata::Databases
