// Reads the small part of Python that data files and views use (PythonText.h), and writes plain values of it as JSON.
#include "Strata/Sdk.h"
#include "basics/PythonText.h"

#include "basics/Text.h"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace Strata::Core
{
	namespace
	{
		class FPyReader
		{
			const std::function<int64_t(std::string_view)>* RecordId;
			std::string_view SourceText;
			std::string_view Attribute;
			bool bSmallLetters; // `true` and `false` count as True and False
			size_t At = 0;

			[[noreturn]] void RefuseText(const std::string& Why) const
			{
				throw FError(std::string(Attribute) + "=\"" + std::string(SourceText) + "\": " + Why +
				             ". It can hold True, False, None, numbers, quoted texts, ref('id'), lists, and Command.create, update, delete, unlink, link, clear or set");
			}
			void Skip()
			{
				while (At < SourceText.size() && Ascii::IsSpace(SourceText.at(At)))
				{
					++At;
				}
			}
			bool SkipCharacterIf(char Character)
			{
				Skip();
				if (At < SourceText.size() && SourceText.at(At) == Character)
				{
					++At;
					return true;
				}
				return false;
			}
			std::vector<FPythonValue> Sequence(char Close)
			{
				std::vector<FPythonValue> Items;
				while (!SkipCharacterIf(Close))
				{
					Items.push_back(Value());
					if (!SkipCharacterIf(','))
					{
						if (!SkipCharacterIf(Close))
						{
							RefuseText(std::string("',' or '") + Close + "' is missing");
						}
						break;
					}
				}
				return Items;
			}
			// A value inside a value inside a value: each level is a call inside a call, and a
			// text made of a hundred thousand brackets would run the program out of stack.
			size_t Depth = 0;
			struct FDeeper
			{
				size_t& Depth;
				explicit FDeeper(size_t& In) noexcept
					: Depth(In)
				{
					++Depth;
				}
				~FDeeper()
				{
					--Depth;
				}
				FDeeper(const FDeeper&) = delete;
				FDeeper& operator=(const FDeeper&) = delete;
				FDeeper(FDeeper&&) = delete;
				FDeeper& operator=(FDeeper&&) = delete;
			};
			// Goes past the digits at `End`, with a '_' between two of them as Python allows; says how many there were.
			size_t SkipDigits(size_t& End) const
			{
				const auto IsDigit = [this](size_t Place)
				{ return Place < SourceText.size() && Ascii::IsDigit(SourceText.at(Place)); };
				size_t Count = 0;
				while (IsDigit(End) || ((Count != 0U) && End < SourceText.size() && SourceText.at(End) == '_' && IsDigit(End + 1)))
				{
					Count += IsDigit(End) ? size_t{1} : size_t{0};
					++End;
				}
				return Count;
			}
			// A number as Python writes one: 12, -1.5, 1e5, 1_000. 007 is none.
			FPythonValue Number()
			{
				const auto Is = [this](size_t Place, std::string_view Any)
				{ return Place < SourceText.size() && Strata::HasPart(Any, SourceText.at(Place)); };
				size_t End = At + (Is(At, "+-") ? 1 : 0);
				const size_t Whole = End;
				const size_t WholeDigits = SkipDigits(End);
				const bool bPoint = Is(End, ".");
				End += bPoint ? 1 : 0;
				const size_t DigitsAfter = bPoint ? SkipDigits(End) : 0;
				bool bNumber = WholeDigits > 0 || DigitsAfter > 0;
				const bool bPower = bNumber && Is(End, "eE");
				if (bPower)
				{
					End += Is(End + 1, "+-") ? size_t{2} : size_t{1};
					bNumber = SkipDigits(End) > 0;
				}
				std::string Written(SourceText.substr(At, End - At));
				std::erase(Written, '_');
				FPythonValue Out;
				Out.Kind = bPoint || bPower ? FPythonValue::Float : FPythonValue::Int;
				const std::string_view Digits = std::string_view(Written).substr(Written.starts_with('+') ? 1 : 0);
				Out.Real = DecimalNumber(Digits);
				bool bTooBig = !std::isfinite(Out.Real);
				if (Out.Kind == FPythonValue::Int)
				{
					bTooBig = ReadNumber(Digits, Out.Number).Error == std::errc::result_out_of_range || bTooBig;
				}
				bNumber = bNumber && ((Out.Number == 0) || SourceText.at(Whole) != '0');
				if (!bNumber || (End < SourceText.size() && (Ascii::IsLetterOrDigit(SourceText.at(End)) || Is(End, "._"))))
				{
					RefuseText("'" + std::string(SourceText.substr(At, End + 1 - At)) + "' is not a number");
				}
				if (bTooBig)
				{ // a number held as "inf" or cut to the largest there is would not be the one written
					RefuseText("the number " + Written + " is too big");
				}
				At = End;
				return Out;
			}
			// {key: value, ...}, from its opening brace on.
			FPythonValue Dictionary()
			{
				FPythonValue Out;
				++At;
				Out.Kind = FPythonValue::Dict;
				while (!SkipCharacterIf('}'))
				{
					Out.Items.push_back(Value());
					if (!SkipCharacterIf(':'))
					{
						RefuseText("':' is missing after a key");
					}
					Out.Items.push_back(Value());
					if (!SkipCharacterIf(','))
					{
						if (!SkipCharacterIf('}'))
						{
							RefuseText("',' or '}' is missing");
						}
						break;
					}
				}
				return Out;
			}
			// What a letter behind a backslash stands for: the end of a line, a tab, or itself.
			static constexpr char MeantBy(char Letter) noexcept
			{
				if (Letter == 'n')
				{
					return '\n';
				}
				return Letter == 't' ? '\t' : Letter;
			}
			// A text in quotes, from the first quote to the one that closes it.
			FPythonValue QuotedText(char Quote)
			{
				FPythonValue Out;
				Out.Kind = FPythonValue::Str;
				for (++At; At < SourceText.size() && SourceText.at(At) != Quote; ++At)
				{
					if (SourceText.at(At) == '\\' && At + 1 < SourceText.size())
					{
						Out.Text += MeantBy(SourceText.at(++At));
					}
					else
					{
						Out.Text += SourceText.at(At);
					}
				}
				if (At >= SourceText.size())
				{
					RefuseText("a text is not closed");
				}
				++At;
				return Out;
			}
			// A name: True, False, None, or a call with what it is given.
			FPythonValue Word()
			{
				FPythonValue Out;
				size_t End = At;
				while (End < SourceText.size() && (Ascii::IsLetterOrDigit(SourceText.at(End)) || SourceText.at(End) == '_' || SourceText.at(End) == '.'))
				{
					++End;
				}
				const std::string Name(SourceText.substr(At, End - At));
				At = End;
				const bool bTrue = Name == "True" || (bSmallLetters && Name == "true");
				if (bTrue || Name == "False" || (bSmallLetters && Name == "false"))
				{
					Out.Kind = FPythonValue::Bool;
					Out.Number = static_cast<int64_t>(bTrue);
				}
				else if (Name != "None")
				{
					ReadCall(Name, Out);
				}
				return Out;
			}
			// `name(...)`, of which the name was read; ref("external id") gives the number of the record.
			void ReadCall(const std::string& Name, FPythonValue& Out)
			{
				if (!SkipCharacterIf('('))
				{
					RefuseText("'" + Name + "' is not known");
				}
				Out.Kind = FPythonValue::Call;
				Out.Text = Name;
				Out.Items = Sequence(')');
				if (Name == "ref")
				{
					if (!*RecordId)
					{
						RefuseText("ref() is for data files");
					}
					if (Out.Items.size() != 1 || Out.Items.at(0).Kind != FPythonValue::Str)
					{
						RefuseText("ref takes one external id in quotes");
					}
					const auto Id = (*RecordId)(Out.Items.at(0).Text);
					Out = FPythonValue();
					Out.Kind = FPythonValue::Int;
					Out.Number = Id;
				}
			}
			FPythonValue Value()
			{
				const FDeeper Deeper(Depth);
				if (Depth > 64)
				{
					RefuseText("it is nested more than 64 deep");
				}
				Skip();
				if (At >= SourceText.size())
				{
					RefuseText("it ends too soon");
				}
				const char Character = SourceText.at(At);
				if (Character == '[' || Character == '(')
				{
					FPythonValue Out;
					++At;
					Out.Kind = FPythonValue::List;
					Out.Items = Sequence(Character == '[' ? ']' : ')');
					return Out;
				}
				if (Character == '{')
				{
					return Dictionary();
				}
				if (Character == '\'' || Character == '"')
				{
					return QuotedText(Character);
				}
				if (Ascii::IsDigit(Character) || Character == '-' || Character == '+' || Character == '.')
				{
					return Number();
				}
				if (Ascii::IsLetter(Character) || Character == '_')
				{
					return Word();
				}
				RefuseText(std::string("'") + Character + "' is not expected there");
			}

		public:
			FPyReader(std::string_view Source, const std::function<int64_t(std::string_view)>& InRecordId, std::string_view InAttribute, bool bInSmallLetters = false) noexcept
				: RecordId(&InRecordId), SourceText(Source), Attribute(InAttribute), bSmallLetters(bInSmallLetters)
			{
			}
			FPythonValue ReadWholeText()
			{
				FPythonValue Out = Value();
				Skip();
				if (At != SourceText.size())
				{
					RefuseText("there is more after the value");
				}
				return Out;
			}
		};

		std::string JsonText(const std::string& Text)
		{
			std::string Out = "\"";
			for (const char Character : Text)
			{
				if (Character == '"' || Character == '\\')
				{
					Out += '\\';
					Out += Character;
				}
				else if (NumberCutTo<unsigned char>(Character) < 0x20)
				{
					Out += std::format("\\u{:04x}", NumberCutTo<unsigned>(Character));
				}
				else
				{
					Out += Character;
				}
			}
			return Out + "\"";
		}

		std::string PyJson(const FPythonValue& Python)
		{
			std::string Out;
			if (Python.Kind == FPythonValue::None)
			{
				return "null";
			}
			if (Python.Kind == FPythonValue::Bool)
			{
				return (Python.Number != 0) ? "true" : "false";
			}
			if (Python.Kind == FPythonValue::Int)
			{
				return std::to_string(Python.Number);
			}
			if (Python.Kind == FPythonValue::Float)
			{
				std::array<char, 40> Number{};
				return {Number.data(), std::to_chars(Number.data(), std::to_address(Number.end()), Python.Real).ptr};
			}
			if (Python.Kind == FPythonValue::Str)
			{
				return JsonText(Python.Text);
			}
			if (Python.Kind == FPythonValue::List)
			{
				for (const FPythonValue& Item : Python.Items)
				{
					Out += (Out.empty() ? "" : ",") + PyJson(Item);
				}
				return "[" + Out + "]";
			}
			if (Python.Kind != FPythonValue::Dict)
			{
				throw FError("not a plain value"); // a call
			}
			for (size_t Index = 0; Index + 1 < Python.Items.size(); Index += 2)
			{
				const FPythonValue& Key = Python.Items.at(Index);
				if (Key.Kind != FPythonValue::Str)
				{
					throw FError("a key is not a text");
				}
				Out += (Out.empty() ? "" : ",") + JsonText(Key.Text) + ":" + PyJson(Python.Items.at(Index + 1));
			}
			return "{" + Out + "}";
		}
	} // namespace

	FPythonValue ReadPython(std::string_view Source, const std::function<int64_t(std::string_view)>& RecordId, std::string_view Attribute)
	{
		return FPyReader(Source, RecordId, Attribute).ReadWholeText();
	}

	FPythonValue ReadViewOptions(std::string_view Source)
	{
		const std::function<int64_t(std::string_view)> NoRecords;
		return FPyReader(Source, NoRecords, "options", true).ReadWholeText();
	}

	bool PythonToJson(std::string_view Source, std::string& Json)
	{
		try
		{
			Json = PyJson(ReadPython(Source));
			return IsUtf8(Json); // JSON is UTF-8: a text in another encoding is not a plain value a client could read
		}
		catch (const FError&)
		{
			return false; // it names things only a client knows (uid, today), or is not Python
		}
	}

} // namespace Strata::Core
