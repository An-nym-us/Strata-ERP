// Reads the parts of a printed layout that are writing (docs/DOCUMENTS.md): paragraphs, headings, lists, notes, lines, pictures and
// columns, with the words, looks and values in them.
#pragma once

#include "Strata/Sdk.h"
#include "documents/Document.h"
#include "documents/StoredPictures.h"
#include "documents/ValueWords.h"

#include <pugixml.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>

namespace Strata::Documents
{

	// Whether an element is one of those that stand in a column or a note.
	bool IsWriting(const pugi::xml_node& Node);

	class FWordsReading
	{
	public:
		FWordsReading(const FRecordset& InRecord, const FValueWords& InValues, FPictureShelf& InShelf) noexcept
			: Record(InRecord), Values(InValues), Shelf(InShelf)
		{
		}
		FWordsReading(const FWordsReading&) = delete;
		FWordsReading& operator=(const FWordsReading&) = delete;
		FWordsReading(FWordsReading&&) = delete;
		FWordsReading& operator=(FWordsReading&&) = delete;
		~FWordsReading() = default;

		// The words in an element, with how it says they look.
		[[nodiscard]] FSentence SentenceOf(const pugi::xml_node& Node) const;

		// Writes down one element (IsWriting, <note>); nothing where it says nothing.
		void AddWriting(const pugi::xml_node& Node, FBlocks& Out);

		// Two to four <column> beside each other.
		FPart ColumnsOf(const pugi::xml_node& Node);

	private:
		const FRecordset Record;
		const FValueWords& Values;
		FPictureShelf& Shelf;
		size_t Blocks = 0; // so far, in the whole document

		void AddRuns(const pugi::xml_node& Node, const FRun& Look, uint32_t Deep, FSentence& Out) const;
		void AddBlock(FBlock&& Block, FBlocks& Out);
		void AddWords(const pugi::xml_node& Node, uint32_t Heading, FBlocks& Out);
		void AddList(const pugi::xml_node& Node, uint32_t Deep, FBlocks& Out);
		void AddNote(const pugi::xml_node& Node, FBlocks& Out);
		void AddPicture(const pugi::xml_node& Node, const FRecordset& File, FBlocks& Out);
		void AddField(const pugi::xml_node& Node, FBlocks& Out);
	};

} // namespace Strata::Documents
