// strata gather: collects the texts of an app into i18n/<app>.pot, and brings the file of each language in line with it.
#include <Strata/TextPatterns.h>

#include "Strata/Sdk.h"
#include "Strata/Host.h"
#include "Strata/Json.h"
#include "basics/Text.h"
#include "basics/Texts.h"
#include "commands/Commands.h"
#include "server/ServerSettings.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace Strata::Commands
{

	namespace
	{

		std::string ReadFile(const FileSystem::path& Path)
		{
			std::ifstream const In(Path, std::ios::binary);
			std::ostringstream Text;
			Text << In.rdbuf();
			return Text.str();
		}

		// A text as a .po file writes it.
		std::string PoQuote(const std::string& Text)
		{
			std::string Out = "\"";
			for (const char Character : Text)
			{
				if (Character == '"' || Character == '\\')
				{
					Out += '\\';
					Out += Character;
				}
				else if (Character == '\n')
				{
					Out += "\\n";
				}
				else
				{
					Out += Character;
				}
			}
			return Out + "\"";
		}

		// What a letter behind a backslash stands for in such a literal.
		char MeantBehindBackslash(char Letter) noexcept
		{
			if (Letter == 'n')
			{
				return '\n';
			}
			return Letter == 't' ? '\t' : Letter;
		}

		// Where something else than space begins, from `At` on.
		size_t BehindSpaces(std::string_view Code, size_t At) noexcept
		{
			return std::min(Code.find_first_not_of(" \t\r\n\v\f", At), Code.size());
		}

		// The text between quotes that begins at `At`, as C++ means it, and `At` behind it; nothing where none begins or none ends.
		// It is no pattern: Microsoft's std::regex goes one step deeper for every sign (14.50 and older) and gives up at 600.
		std::optional<std::string> TextBetweenQuotes(std::string_view Code, size_t& At)
		{
			if (!Code.substr(At).starts_with('"'))
			{
				return std::nullopt;
			}
			std::string Out;
			for (++At; At < Code.size(); ++At)
			{
				if (Code.at(At) == '"')
				{
					++At;
					return Out;
				}
				if (Code.at(At) == '\\' && At + 1 < Code.size())
				{
					Out += MeantBehindBackslash(Code.at(++At));
				}
				else
				{
					Out += Code.at(At);
				}
			}
			return std::nullopt;
		}

		// The texts given from `At` on: `Count` of them, a comma between each two, and the bracket that ends a call where it is one.
		// None when anything else stands there, as in the definition of the macro itself.
		std::vector<std::string> TextsGiven(std::string_view Code, size_t At, size_t Count, bool bCall)
		{
			std::vector<std::string> Out;
			while (Out.size() < Count)
			{
				if (!Out.empty())
				{
					At = BehindSpaces(Code, At);
					if (!Code.substr(At).starts_with(','))
					{
						return {};
					}
					At = BehindSpaces(Code, At + 1);
				}
				const std::optional<std::string> Text = TextBetweenQuotes(Code, At);
				if (!Text)
				{
					return {};
				}
				Out.push_back(*Text);
			}
			const bool bEnds = !bCall || Code.substr(BehindSpaces(Code, At)).starts_with(')');
			return bEnds ? Out : std::vector<std::string>();
		}

		struct FGathered
		{
			std::string Context, Source, Where;
		};

		// The texts of an app in the order they are found, each once.
		class FGatheredTexts
		{
		public:
			// Takes a text. One that is there already stays as it was first found.
			void Add(const std::string& Namespace, const std::string& Key, const std::string& Source, const std::string& Where)
			{
				const std::string Context = Namespace + "," + Key;
				const auto [Place, bNew] = Places.emplace(Context, Texts.size());
				if (bNew)
				{
					Texts.push_back({.Context = Context, .Source = Source, .Where = Where});
				}
				else if (const FGathered& First = Texts.at(Place->second); First.Source != Source)
				{
					std::cerr << "warning: " << Context << " has two different texts (" << First.Where << " and " << Where << "); the first is kept\n";
				}
			}
			[[nodiscard]] const std::vector<FGathered>& All() const noexcept
			{
				return Texts;
			}

		private:
			std::vector<FGathered> Texts{};
			std::map<std::string, size_t> Places{}; // of each text by its context
		};

		// The C++ files of a folder and those below it, by name; false, with what was wrong on the error stream, when the folder cannot be read.
		bool SourcesIn(const FileSystem::path& FolderPath, std::vector<FileSystem::path>& Sources)
		{
			Sources.clear();
			std::error_code FileError;
			FileSystem::recursive_directory_iterator Entry(FolderPath, FileError);
			FileSystem::recursive_directory_iterator const End;
			while (!FileError && Entry != End)
			{
				const std::string Extension = Entry->path().extension().string();
				if (Extension == ".cpp" || Extension == ".h" || Extension == ".hpp")
				{
					Sources.push_back(Entry->path());
				}
				Entry.increment(FileError);
			}
			if (FileError)
			{
				std::cerr << "cannot read the code folder " << FolderPath.string() << ": " << FileError.message() << "\n";
				return false;
			}
			std::ranges::stable_sort(Sources);
			return true;
		}

		// What one source file gives LOCTEXT and NSLOCTEXT.
		void GatherFromCode(const std::string& Code, const std::string& FileName, FGatheredTexts& Texts)
		{
			const std::regex Opening(R"(#\s*define\s+LOCTEXT_NAMESPACE\s+|\bNSLOCTEXT\s*\(\s*|\bLOCTEXT\s*\(\s*)");
			std::string Namespace;
			for (std::sregex_iterator Match(Code.begin(), Code.end(), Opening), End; Match != End; ++Match)
			{
				const std::string Opens = Match->str();
				const auto Behind = NumberAs<size_t>(Match->position() + Match->length());
				if (Opens.starts_with('#'))
				{
					const std::vector<std::string> Given = TextsGiven(Code, Behind, 1, false);
					Namespace = Given.empty() ? Namespace : Given.front();
				}
				else if (Opens.starts_with('N'))
				{
					if (const std::vector<std::string> Given = TextsGiven(Code, Behind, 3, true); !Given.empty())
					{
						Texts.Add(Given.at(0), Given.at(1), Given.at(2), FileName);
					}
				}
				else if (const std::vector<std::string> Given = TextsGiven(Code, Behind, 2, true); !Given.empty() && Namespace.empty())
				{
					std::cerr << "warning: " << FileName << " uses LOCTEXT before #define LOCTEXT_NAMESPACE\n";
				}
				else if (!Given.empty())
				{
					Texts.Add(Namespace, Given.at(0), Given.at(1), FileName);
				}
			}
		}

		// What the app's models show: labels, help, choices. That needs the built app.
		bool GatherFromModels(const std::string& App, FGatheredTexts& Texts)
		{
			std::string ErrorText;
			if (!Host::Open("memory", ErrorText) || !Host::Install({App}, ErrorText)) // for this alone, gone at the end of it
			{
				std::cerr << "could not install '" << App << "' to read its models: " << ErrorText << "\n";
				return false;
			}
			for (const Host::FTextInfo& Text : Host::ModelTexts(App))
			{
				Texts.Add(Text.Namespace, Text.Key, Text.Source, "model " + Text.Namespace);
			}
			return true;
		}

		constexpr const char* FileHead = "msgid \"\"\nmsgstr \"\"\n\"Content-Type: text/plain; charset=UTF-8\\n\"\n";

		// One entry of a language file as it was written: its text, the comments it keeps, and its lines.
		struct FWrittenEntry
		{
			std::string Context{}, Source{}, Text{};
			std::vector<std::string> Comments{}; // translator and extracted comments, flags and previous-message markers
			std::vector<std::string> Lines{};    // as it was written, for when it becomes obsolete
		};

		// What a language file held before it is brought in line: its header, entries and obsolete entries.
		struct FReadPo
		{
			std::vector<FWrittenEntry> Entries{};
			std::vector<std::vector<std::string>> Obsolete{};
			std::string Header{};
			std::vector<std::string> HeaderComments{};
		};

		// Turns one block of a language file into an entry, reading its values with the shared .po reader.
		FWrittenEntry ReadPoBlock(const std::vector<std::string>& Lines)
		{
			FWrittenEntry Entry;
			Entry.Lines = Lines;
			std::string Text;
			for (const std::string& Line : Lines)
			{
				Text += Line;
				Text += '\n';
				const std::string_view Said = Core::Trimmed(Line);
				if (Said.starts_with('#') && !Said.starts_with("#:") && !Said.starts_with("#~"))
				{
					Entry.Comments.emplace_back(Said);
				}
			}
			for (const Core::FPoEntry& Read : Core::ReadPoEntries(Text))
			{
				if (!Read.Context.empty() || !Read.Source.empty() || !Read.Text.empty())
				{
					Entry.Context = Read.Context;
					Entry.Source = Read.Source;
					Entry.Text = Read.Text;
					break;
				}
			}
			return Entry;
		}

		// Adds the lines of one finished block of a language file to what was read.
		void AddPoBlock(FReadPo& Read, const std::vector<std::string>& Lines, bool bHasFields)
		{
			if (Lines.empty())
			{
				return;
			}
			const bool bObsolete = std::ranges::any_of(Lines, [](const std::string& Line) noexcept
			{ return Core::Trimmed(Line).starts_with("#~"); });
			if (bObsolete)
			{
				Read.Obsolete.push_back(Lines);
			}
			else if (bHasFields)
			{
				FWrittenEntry Entry = ReadPoBlock(Lines);
				if (Entry.Context.empty() && Entry.Source.empty())
				{
					Read.Header = std::move(Entry.Text);
					Read.HeaderComments = std::move(Entry.Comments);
				}
				else
				{
					Read.Entries.push_back(std::move(Entry));
				}
			}
		}

		// Reads a language file line by line, keeping the comments before each entry with it and obsolete lines together.
		struct FPoReader
		{
			FReadPo Read{};
			std::vector<std::string> Lines{};
			bool bHasFields = false, bHasText = false, bObsolete = false;

			// Gives the block of lines just finished to what was read, and starts the next entry.
			void Flush()
			{
				AddPoBlock(Read, Lines, bHasFields);
				Lines.clear();
				bHasFields = bHasText = bObsolete = false;
			}

			// Takes one line of the file.
			void ReadLine(const std::string& Line)
			{
				const std::string_view Said = Core::Trimmed(Line);
				if (bObsolete && !Said.starts_with("#~"))
				{
					Flush();
				}
				if (Said.empty())
				{
					if (bHasFields || bObsolete)
					{
						Flush();
					}
				}
				else if (Said.starts_with("#~"))
				{
					if (bHasFields || bHasText)
					{
						Flush();
					}
					Lines.push_back(Line);
					bObsolete = true;
				}
				else if (Said.starts_with('#'))
				{
					if (bHasText)
					{
						Flush();
					}
					Lines.push_back(Line);
				}
				else if (Said.starts_with("msgctxt") || (Said.starts_with("msgid") && !Said.starts_with("msgid_plural")))
				{
					if (bHasText)
					{
						Flush();
					}
					Lines.push_back(Line);
					bHasFields = true;
				}
				else
				{
					Lines.push_back(Line);
					bHasText = bHasText || Said.starts_with("msgstr");
				}
			}
		};

		// Splits a language file into its entries: comments before an entry stay with it, obsolete lines stay together.
		FReadPo ReadPoFile(std::string_view Bytes)
		{
			FPoReader Reader;
			for (size_t At = 0; At < Bytes.size();)
			{
				const size_t End = Bytes.find('\n', At);
				const size_t Stop = End == std::string_view::npos ? Bytes.size() : End;
				std::string Line(Bytes.substr(At, Stop - At));
				if (!Line.empty() && Line.back() == '\r')
				{
					Line.pop_back();
				}
				At = End == std::string_view::npos ? Bytes.size() : End + 1;
				Reader.ReadLine(Line);
			}
			Reader.Flush();
			return Reader.Read;
		}

		// A comment gather itself wrote at the start of a language file, written again from the app and file.
		constexpr bool GeneratedPoComment(std::string_view Comment) noexcept
		{
			return Comment.starts_with("# Texts of the app '") || Comment.starts_with("# Copy it to <language>.po");
		}

		// An old entry as obsolete: every line gets the #~ mark so readers ignore it but keep it.
		void WriteObsolete(std::string& Out, const std::vector<std::string>& Lines)
		{
			Out += "\n";
			for (const std::string& Line : Lines)
			{
				if (Core::Trimmed(Line).starts_with("#~"))
				{
					Out += Line;
				}
				else
				{
					Out += "#~ " + Line;
				}
				Out += "\n";
			}
		}

		// The kept comments of an entry: translator comments before its location, flags and previous markers after it.
		void WriteKeptComments(std::string& Out, const std::vector<std::string>& Comments, bool bBeforeLocation)
		{
			for (const std::string& Comment : Comments)
			{
				const bool bAfterLocation = Comment.starts_with("#,") || Comment.starts_with("#|");
				if (bAfterLocation != bBeforeLocation)
				{
					Out += Comment + "\n";
				}
			}
		}

		// The file translators start a language from.
		std::string TemplateOf(const std::string& App, const FGatheredTexts& Texts)
		{
			std::string Template = "# Texts of the app '" + App + "'. Written by `strata gather`.\n# Copy it to <language>.po (fr.po, pt_BR.po) and fill in each msgstr.\n" + FileHead;
			for (const FGathered& Text : Texts.All())
			{
				Template += "\n#: " + Text.Where + "\nmsgctxt " + PoQuote(Text.Context) + "\nmsgid " + PoQuote(Text.Source) + "\nmsgstr \"\"\n";
			}
			return Template;
		}

		// Writes one gathered text's entry in a language file, keeping what the old entry had for translators.
		void WriteKeptEntry(std::string& Out, const FGathered& Text, const FWrittenEntry* OldEntry, size_t& Missing)
		{
			std::string Translation;
			if ((OldEntry != nullptr) && OldEntry->Source == Text.Source)
			{
				Translation = OldEntry->Text;
			}
			Out += "\n";
			if (OldEntry != nullptr)
			{
				WriteKeptComments(Out, OldEntry->Comments, true);
			}
			Out += "#: " + Text.Where + "\n";
			if ((OldEntry != nullptr) && OldEntry->Source != Text.Source && !OldEntry->Text.empty())
			{
				Out += "# the text changed; it was " + PoQuote(OldEntry->Source) + " = " + PoQuote(OldEntry->Text) + "\n";
			}
			Missing += static_cast<size_t>(Translation.empty());
			if (OldEntry != nullptr)
			{
				WriteKeptComments(Out, OldEntry->Comments, false);
			}
			Out += "msgctxt " + PoQuote(Text.Context) + "\nmsgid " + PoQuote(Text.Source) + "\nmsgstr " + PoQuote(Translation) + "\n";
		}

		// Keeps obsolete entries, and marks the entries no longer gathered as obsolete instead of deleting them.
		void WriteObsoleteEntries(std::string& Out, const FReadPo& Old, const std::set<std::string>& Current)
		{
			for (const std::vector<std::string>& Block : Old.Obsolete)
			{
				WriteObsolete(Out, Block);
			}
			for (const FWrittenEntry& Entry : Old.Entries)
			{
				if (Entry.Context.empty() || !Current.contains(Entry.Context))
				{
					WriteObsolete(Out, Entry.Lines);
				}
			}
		}

		// Brings one language file in line: what is translated stays with its comments and flags, new texts are added
		// empty, a text whose source changed is asked for again, and entries no longer in the code become obsolete.
		bool BringInLine(const FileSystem::path& File, const std::string& App, const FGatheredTexts& Texts)
		{
			const FReadPo Old = ReadPoFile(ReadFile(File));
			std::map<std::string, const FWrittenEntry*> Known;
			std::set<std::string> Current;
			for (const FWrittenEntry& Entry : Old.Entries)
			{
				if (!Entry.Context.empty())
				{
					Known[Entry.Context] = &Entry;
				}
			}
			for (const FGathered& Text : Texts.All())
			{
				Current.insert(Text.Context);
			}
			const std::string Generated = "# Texts of the app '" + App + "' in '" + File.stem().string() + "'. Kept in line by `strata gather`.";
			std::string Out = Generated + "\n";
			for (const std::string& Comment : Old.HeaderComments)
			{
				if (!GeneratedPoComment(Comment))
				{
					Out += Comment + "\n";
				}
			}
			std::string Header = Old.Header.empty() ? "Content-Type: text/plain; charset=UTF-8\n" : Old.Header;
			if (!Strata::HasPart(Header, "Content-Type:"))
			{
				Header = "Content-Type: text/plain; charset=UTF-8\n" + Header;
			}
			Out += "msgid \"\"\nmsgstr \"\"\n" + PoQuote(Header) + "\n";
			size_t Missing = 0;
			for (const FGathered& Text : Texts.All())
			{
				const auto Found = Known.find(Text.Context);
				WriteKeptEntry(Out, Text, Found == Known.end() ? nullptr : Found->second, Missing);
			}
			WriteObsoleteEntries(Out, Old, Current);
			if (!WriteFile(File, Out))
			{
				std::cerr << "could not write to " << File.string() << "\n";
				return false;
			}
			std::cout << "  " << File.filename().string() << ": " << Missing << " to translate\n";
			return true;
		}

		// Gathers the texts of the app's own code and of the other code folders; false when one cannot be read.
		bool GatherFromFolders(const std::vector<FileSystem::path>& CodeFolders, FGatheredTexts& Texts)
		{
			for (const FileSystem::path& CodeFolder : CodeFolders)
			{
				std::vector<FileSystem::path> Sources;
				if (!SourcesIn(CodeFolder, Sources))
				{
					return false;
				}
				for (const FileSystem::path& Source : Sources)
				{
					GatherFromCode(ReadFile(Source), Source.filename().string(), Texts);
				}
			}
			return true;
		}

		// Writes the app's template and brings every language file in line; false when one cannot be read or written.
		bool BringTextsInLine(const FileSystem::path& FolderPath, const std::string& App, const FGatheredTexts& Texts)
		{
			std::error_code FileError;
			const FileSystem::path TextsFolder = FolderPath / "i18n";
			const FileSystem::path TemplatePath = TextsFolder / (App + ".pot");
			FileSystem::create_directories(TextsFolder, FileError);
			if (!WriteFile(TemplatePath, TemplateOf(App, Texts)))
			{
				std::cerr << "could not write to " << TextsFolder.string() << "\n";
				return false;
			}
			std::cout << Texts.All().size() << " texts in " << TemplatePath.string() << "\n";
			bool bWrote = true;
			for (const auto& File : FileSystem::directory_iterator(TextsFolder, FileError))
			{
				if (File.path().extension() == ".po")
				{
					bWrote = BringInLine(File.path(), App, Texts) && bWrote;
				}
			}
			if (FileError)
			{
				std::cerr << "cannot read " << TextsFolder.string() << ": " << FileError.message() << "\n";
				return false;
			}
			return bWrote;
		}

	} // namespace

	int GatherTexts(const FArguments& Args)
	{
		std::vector<std::string> Folders;
		Server::FServerSettings Settings = ReadSettings(Args, Folders);
		if (Folders.size() < 2) // without the built apps the translated labels would be dropped from the language files
		{
			return Usage();
		}
		const FileSystem::path FolderPath = Folders.front();
		Settings.AppsFolders = {Folders.at(1)};
		const nlohmann::json Manifest = ReadJson(ReadFile(FolderPath / "app.json"));
		const auto Said = [&](const char* Name)
		{ return Manifest.contains(Name) && Manifest.at(Name).is_string() ? Manifest.at(Name).get<std::string>() : std::string(); };
		const std::string App = Said("name");
		if (App.empty())
		{
			std::cerr << FolderPath.string() << " has no app.json with a name\n";
			return 1;
		}
		FGatheredTexts Texts;
		if (const std::string Summary = Said("summary"); !Summary.empty())
		{
			Texts.Add("app." + App, "summary", Summary, "app.json");
		}
		// The app's code, then that of the folders named after the apps folder: the host's own, for base.
		std::vector<FileSystem::path> CodeFolders{FolderPath};
		CodeFolders.insert(CodeFolders.end(), Folders.begin() + 2, Folders.end());
		if (bool bAll = false; !GatherFromFolders(CodeFolders, Texts) || !MountTyped(Args, Settings, bAll) || !GatherFromModels(App, Texts))
		{
			return 1;
		}
		return BringTextsInLine(FolderPath, App, Texts) ? 0 : 1;
	}

} // namespace Strata::Commands
