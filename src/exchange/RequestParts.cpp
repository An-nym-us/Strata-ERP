// Reading what a request to the exchange says (RequestParts.h).
#include "exchange/RequestParts.h"
#include "basics/Crypto.h"
#include "basics/WorkMeasure.h"
#include "exchange/Exchange.h"
#include "exchange/Sheets.h"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>

#include <Strata/Sdk.h>

#define LOCTEXT_NAMESPACE "Exchange"

namespace Strata::Server::Exchange
{
	using namespace Strata::Core;

	void RefuseImport(const std::string& What)
	{
		throw FMalformed(What);
	}

	std::string TextOf(const FJson& In, const char* Key, const char* Otherwise)
	{
		if (!In.contains(Key) || In[Key].is_null())
		{
			return Otherwise;
		}
		if (!In[Key].is_string())
		{
			RefuseImport("\"" + std::string(Key) + "\" is text");
		}
		return In[Key].get<std::string>();
	}

	bool FlagOf(const FJson& In, const char* Key)
	{
		if (In.contains(Key) && !In[Key].is_boolean())
		{
			RefuseImport("\"" + std::string(Key) + "\" is true or false");
		}
		return In.contains(Key) && In[Key].get<bool>();
	}

	std::string OneOf(const FJson& In, const char* Key, std::initializer_list<const char*> Words)
	{
		const std::string Said = TextOf(In, Key, *Words.begin());
		std::string List;
		for (const char* Word : Words)
		{
			if (Said == Word)
			{
				return Said;
			}
			List += (List.empty() ? "\"" : ", \"") + std::string(Word) + "\"";
		}
		RefuseImport("\"" + std::string(Key) + "\" is one of " + List);
	}

	const FJson& ListOf(const FJson& In, const char* Key, const char* What)
	{
		if (!In.contains(Key) || !In[Key].is_array())
		{
			RefuseImport("\"" + std::string(Key) + "\" is " + What);
		}
		return In[Key];
	}

	void RequireFewLines(size_t Lines, size_t Width)
	{
		if (Lines * Width > Sheets::MostWritten) // untested (> as >=): one value more or less
		{
			throw FError(FLocText::Format(LOCTEXT("TooMuch", "This would be more than {0} values. Choose fewer records or fewer fields."), static_cast<int64_t>(Sheets::MostWritten)));
		}
	}

	std::unique_ptr<Sheets::ISheetWriter> WriterOf(const std::string& Name, size_t Rows, const std::string& Format)
	{
		return Format == "csv" ? Sheets::WriteCsv() : Sheets::WriteXlsx(Name, Rows);
	}

	FJson FileJson(const std::string& Name, std::string_view Bytes)
	{
		FWorkMeasure::CountAnswer(2 * ((Bytes.size() / 3 * 4) + 4)); // the text, and once more in the answer as it is sent
		return FJson{{"name", Name}, {"data", Crypto::ToBase64(Bytes, Crypto::EBase64::Standard)}};
	}

} // namespace Strata::Server::Exchange

#undef LOCTEXT_NAMESPACE
