// What a document is drawn on: pages that take words, lines, coloured boxes and pictures. FPdfPaper makes a PDF of them
// (libHaru writes the file); the tests have one that writes down what was asked of it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Documents
{

	// Parts of 1.
	struct FColor
	{
		float Red = 0, Green = 0, Blue = 0;

		// "#1f4e79", as a company keeps it; nothing for anything else.
		static std::optional<FColor> Read(std::string_view Text);
		// This colour with so much white in it: 0 is the colour, 1 is white.
		[[nodiscard]] FColor Lighter(float White) const noexcept;
		// Whether white can be read on it better than black.
		[[nodiscard]] bool IsDark() const noexcept;
	};

	struct FTextStyle
	{
		double Size = 9.5; // in points, as everything here; 72 to the inch
		bool bBold = false;
		FColor Color{};
		bool bItalic = false; // the same letters, leaning
	};

	// A picture as a page takes it: its points, three bytes each, and how much of each is there when it can be seen through;
	// or a whole JPEG, written again for the file (JpegPicture.cpp).
	struct FPicture
	{
		uint32_t Width = 0, Height = 0;
		std::string Colors{}, Cover{}, Jpeg{};
	};

	// Rows of points a logo has in the file: on paper it is 46 points of 72 to the inch high at the most.
	inline constexpr uint32_t RowsOfLogo = 400;
	// A PNG or a JPEG, as far as they are read here; nothing for anything else, or one that is broken or too large. A PNG of more
	// than `MostRows` is made smaller.
	std::optional<FPicture> ReadPicture(std::string_view Bytes, uint32_t MostRows = RowsOfLogo);
	// Whether a file with these first eight bytes may be one of them.
	bool BeginsAsPicture(std::string_view Bytes) noexcept;

	enum class ELetters : uint8_t
	{
		Sans,
		Serif
	};

	// How many bytes the end of a line takes with which a text begins: "\r\n" is one end, and so is each of the two alone.
	size_t SizeOfLineEnd(std::string_view Text) noexcept;

	struct IPaper
	{
		IPaper() = default;
		virtual ~IPaper();
		IPaper(const IPaper&) = delete;
		IPaper& operator=(const IPaper&) = delete;
		IPaper(IPaper&&) = delete;
		IPaper& operator=(IPaper&&) = delete;

		double Width = 595, Height = 842;
		// The letters of the pages written from here on.
		virtual void SetLetters(ELetters Letters) = 0;

		// Places are counted from the top left corner; a text's is where its line of writing is.
		virtual void AddPage() = 0;
		[[nodiscard]] virtual size_t Pages() const = 0;
		virtual void GoToPage(size_t Page) = 0; // one that is there already, counted from 0: what is drawn from here on is on it
		virtual double WidthOf(std::string_view Text, const FTextStyle& Style) = 0;
		virtual void Write(std::string_view Text, double FromLeft, double FromTop, const FTextStyle& Style) = 0;
		virtual void FillBox(double FromLeft, double FromTop, double BoxWidth, double BoxHeight, const FColor& Color) = 0;
		virtual void DrawLine(double FromLeft, double FromTop, double EndFromLeft, double EndFromTop, double Thick, const FColor& Color) = 0;
		virtual void DrawPicture(const FPicture& Picture, double FromLeft, double FromTop, double BoxWidth, double BoxHeight) = 0;

		// As much of a text's beginning as fits on a line, one letter at the least: how many bytes that is, and how wide. No
		// more of the text is looked at than that, however long it is.
		struct FBeginning
		{
			size_t Size = 0;
			double Width = 0;
		};
		FBeginning BeginningOf(std::string_view Text, const FTextStyle& Style, double Most);

		// The lines a text takes in this width: at its own line breaks, between words, and inside a word that is wider. No
		// line after the first `MostLines` is looked for.
		std::vector<std::string> LinesOf(std::string_view Text, const FTextStyle& Style, double Most, size_t MostLines = SIZE_MAX);
	};

	// The pages as a PDF file.
	class FPdfPaper final : public IPaper
	{
	public:
		FPdfPaper(double InWidth, double InHeight, ELetters Letters);
		~FPdfPaper() override;
		FPdfPaper(const FPdfPaper&) = delete;
		FPdfPaper& operator=(const FPdfPaper&) = delete;
		FPdfPaper(FPdfPaper&&) = delete;
		FPdfPaper& operator=(FPdfPaper&&) = delete;

		void AddPage() override;
		[[nodiscard]] size_t Pages() const noexcept override;
		void GoToPage(size_t Page) override;
		void SetLetters(ELetters Letters) override;
		double WidthOf(std::string_view Text, const FTextStyle& Style) override;
		void Write(std::string_view Text, double FromLeft, double FromTop, const FTextStyle& Style) override;
		void FillBox(double FromLeft, double FromTop, double BoxWidth, double BoxHeight, const FColor& Color) override;
		void DrawLine(double FromLeft, double FromTop, double EndFromLeft, double EndFromTop, double Thick, const FColor& Color) override;
		void DrawPicture(const FPicture& Picture, double FromLeft, double FromTop, double BoxWidth, double BoxHeight) override;

		// The whole file. `Title` is what a reader shows above it.
		std::string Finish(const std::string& Title);

	private:
		struct FHaru;
		std::unique_ptr<FHaru> Haru;
	};

} // namespace Strata::Documents
