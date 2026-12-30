// Which view each element of a finished view was written in, and on which line: asked by who edits a view, never sent with a
// screen people use.
#pragma once

#include <Strata/Sdk.h>

#include <cstddef>
#include <string>
#include <string_view>

namespace pugi
{
	class xml_document;
	class xml_node;
} // namespace pugi

namespace Strata::Core
{

	// The attributes the marks are kept in while a view is put together. `WrittenIn` holds "<view id>:<line>", or "own:<line>"
	// for the changes being edited; `ChangedBy` the same of every change made to the element since, parted by spaces.
	inline constexpr const char* WrittenIn = "strata-from";
	inline constexpr const char* ChangedBy = "strata-changed";
	inline constexpr const char* OwnMark = "own"; // the view of a mark that stands for the changes being edited

	// The line and column, from 1, of places in a text. They are asked from the first to the last.
	class FLineCounter
	{
	public:
		explicit FLineCounter(std::string_view InText) noexcept
			: Text(InText)
		{
		}
		// Goes on to this place, or to the text's end.
		void GoTo(size_t Place);
		[[nodiscard]] int Line() const noexcept
		{
			return LineNow;
		}
		[[nodiscard]] int Column() const
		{
			return NumberAs<int>(At - LineBegan) + 1;
		}

	private:
		std::string_view Text;
		size_t At = 0, LineBegan = 0;
		int LineNow = 1;
	};

	// Marks every element of a view just read from `Text` as written in `Whose`.
	void MarkElements(pugi::xml_document& Document, std::string_view Text, const std::string& Whose);
	// Notes on an element that a change was made to it, when the change is marked.
	void NoteChange(const pugi::xml_node& Target, const pugi::xml_node& Change);
	bool IsMark(std::string_view Attribute) noexcept;
	// All marks of an element, or nothing.
	std::string MarksOf(const pugi::xml_node& Node);
	// The line of the changes being edited that last had to do with what is marked so; 0: none had.
	int OwnLineIn(std::string_view Marks);
	// Takes the marks off again.
	void ForgetMarks(const pugi::xml_node& Top);

} // namespace Strata::Core
