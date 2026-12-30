// Pictures written by hand, for the tests of what is printed.
#pragma once

#include <Strata/sdk/SdkChecks.h>

#include <cstdint>
#include <string>

// A number of so many bytes, the largest first.
inline std::string Number(uint32_t Value, uint32_t Bytes)
{
	std::string Out;
	for (uint32_t Left = Bytes; Left > 0; --Left)
	{
		Out += Strata::NumberCutTo<char>(Value >> (8 * (Left - 1)));
	}
	return Out;
}

inline std::string JpegPart(uint32_t Mark, const std::string& Held)
{
	return Number(Mark, 2) + Number(Strata::NumberAs<uint32_t>(Held.size()) + 2, 2) + Held;
}

// A JPEG with everything a program needs that draws it, each part to be changed by a test. The points are all of one colour.
struct FMadeJpeg
{
	uint32_t Mark = 0xFFC0, Height = 8, Width = 8, Values = 3, Bits = 8;
	std::string Before = JpegPart(0xFFE0, std::string("JFIF\0\1\1\0\0\1\0\1\0\0", 14)); // what stands before the head
	std::string Often = std::string(4, '\x11');                                         // how often each value is there across and down
	std::string Measures = '\0' + std::string(64, '\1');
	std::string Codes = CodesFor('\0') + CodesFor('\x10');
	std::string Scan = {}; // which values the points are of; none said: all
	std::string Points = "\x03", After = "\xFF\xD9";

	// One code of one bit, which stands for nothing more to come.
	static std::string CodesFor(char Kind)
	{
		return Kind + std::string("\1") + std::string(16, '\0');
	}
	[[nodiscard]] std::string Head() const
	{
		std::string Out = Number(Bits, 1) + Number(Height, 2) + Number(Width, 2) + Number(Values, 1);
		for (uint32_t Value = 1; Value <= Values; ++Value)
		{
			Out += Number(Value, 1) + Often.at(Value - 1) + '\0';
		}
		return Out;
	}
	[[nodiscard]] std::string ScanOfAll() const
	{
		std::string Out = Number(Values, 1);
		for (uint32_t Value = 1; Value <= Values; ++Value)
		{
			Out += Number(Value, 1) + '\0';
		}
		return Out + (Mark == 0xFFC2 ? std::string(3, '\0') : std::string("\0\x3F\0", 3)); // the first scan of a picture that sharpens as it loads has the first of the 64 parts
	}
	[[nodiscard]] std::string File() const
	{
		return "\xFF\xD8" + Before + JpegPart(0xFFDB, Measures) + JpegPart(Mark, Head()) + JpegPart(0xFFC4, Codes) + JpegPart(0xFFDA, Scan.empty() ? ScanOfAll() : Scan) + Points + After;
	}
};
