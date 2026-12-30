// Finding the element of a view that a change names (ElementSearch.h): which XPath is run at all, what it may go through, and
// how it is run.
#include "views/ElementSearch.h"
#include "Strata/Sdk.h"
#include "views/ViewMarks.h"
#include "views/WholeXml.h"
#include "views/XmlShape.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Strata::Core
{
	const char* FWorkSpent::what() const noexcept
	{
		return FError::what();
	}

	namespace
	{
		constexpr size_t NodeCost = 32, AttributeCost = 16; // in characters
		constexpr size_t MostViewWork = 1000000000;

		// What going through a view, or a part of it, once costs.
		size_t LookCost(const FXmlShape& Shape) noexcept
		{
			return (NodeCost * static_cast<size_t>(Shape.Nodes)) + (AttributeCost * Shape.Attributes) + Shape.Characters;
		}

		[[noreturn]] void RefuseXPath(std::string_view Expression, const std::string& Why)
		{
			throw FError(std::string("'") + std::string(Expression) + "' is an XPath expression this host does not run: " + Why);
		}

		// Where a text in quotes that begins at `At` ends: a text is only text.
		constexpr size_t EndOfQuoted(std::string_view Expression, size_t At)
		{
			const size_t End = Expression.find(Expression.at(At), At + 1);
			return End == std::string_view::npos ? Expression.size() : End;
		}

		// Whether a text is the name of a class: what Odoo's views use (o_form_label, oe-title), nothing that could end a quote.
		constexpr bool IsClassName(std::string_view Name)
		{
			return !Name.empty() && Ascii::AreLettersDigitsOr(Name, "_-");
		}

		// The classes of one hasclass('a', 'b') whose names begin at `At`; `At` is moved past its ")". Anything else is refused.
		std::vector<std::string_view> ClassesAt(std::string_view Expression, size_t& At)
		{
			std::vector<std::string_view> Classes;
			for (;;)
			{
				At = std::min(Expression.size(), Expression.find_first_not_of(' ', At));
				const size_t Close = At < Expression.size() && (Expression.at(At) == '\'' || Expression.at(At) == '"') ? Expression.find(Expression.at(At), At + 1) : std::string_view::npos;
				if (Close == std::string_view::npos || !IsClassName(Expression.substr(At + 1, Close - At - 1)))
				{
					RefuseXPath(Expression, "hasclass() takes names of classes in quotes, of letters, digits, _ and - only");
				}
				Classes.push_back(Expression.substr(At + 1, Close - At - 1));
				At = std::min(Expression.size(), Expression.find_first_not_of(' ', Close + 1));
				if (At < Expression.size() && Expression.at(At) == ')')
				{
					++At;
					return Classes;
				}
				if (At == Expression.size() || Expression.at(At) != ',')
				{
					RefuseXPath(Expression, "hasclass() takes names of classes in quotes, of letters, digits, _ and - only");
				}
				++At;
			}
		}

		// Odoo's hasclass('a', 'b') is not XPath; this is what it stands for: an element that has every class named. A text in
		// quotes is only text.
		std::string PlainXPath(std::string_view Expression)
		{
			static constexpr std::string_view Call = "hasclass(";
			std::string Out;
			for (size_t At = 0; At < Expression.size();)
			{
				if (Expression.at(At) == '\'' || Expression.at(At) == '"')
				{
					const size_t End = std::min(Expression.size(), EndOfQuoted(Expression, At) + 1);
					Out.append(Expression.substr(At, End - At));
					At = End;
				}
				else if (Expression.substr(At).starts_with(Call))
				{
					At += Call.size();
					std::string Each;
					for (const std::string_view Class : ClassesAt(Expression, At))
					{
						Each += std::string(Each.empty() ? "" : " and ") + "contains(concat(' ', normalize-space(@class), ' '), ' " + std::string(Class) + " ')";
					}
					Out += "(" + Each + ")";
				}
				else
				{
					Out += Expression.at(At++);
				}
			}
			return Out;
		}

		// What an XPath expression FXPathCheck takes reads: how many conditions in [ ] it has, or how many attributes and
		// functions those ask for where that is more ([@name='a' or @name='b'] looks each up on every element, and a function goes
		// through all of what it is given, which may be a function's answer again); how long the texts are that one
		// searches for within others (contains); how often one asks which number is larger (<, >) where it reads several, whose
		// texts pugixml reads as numbers again for each it compares them with; and whether one reads children, whose whole text it
		// may compare ([field='x']).
		struct FXPathReads
		{
			size_t Conditions = 0, Searched = 0, Ordered = 0;
			bool bText = false;
		};

		// pugixml runs any XPath it is given, and some cost the square or the cube of a view's size
		// (//*[count(//*[count(//*) > 0]) > 0] kept a server thread for minutes on 3,000 elements).
		// A change may write what costs about the view's size (LargestView, WidestView) per step:
		// - // at most 3 times;
		// - paths, . and .. only outside conditions in [ ]: there, text is read from attributes,
		//   text() and children, not from whole elements;
		// - conditions at most two deep and 8 in all, each reading children or every attribute (@*)
		//   once (two such sets compared cost the product of their sizes), none with a |, whose
		//   parts pugixml puts in order (FXPathRun);
		// - what a text is searched for is written in quotes: two attributes, each as long as the view
		//   may be, would cost the product of their lengths;
		// - siblings or ancestors once, and parent::, ancestor:: and the siblings, which reach one
		//   element from many (and pugixml checks the conditions once for each), with conditions
		//   on attributes alone;
		// - not following::, preceding:: (all that comes before or after) nor descendant::, nor lang() and
		//   namespace-uri(), which go through the attributes of all that is around each element.
		// This goes through an expression once, from its first character to its last.
		class FXPathCheck
		{
		public:
			explicit FXPathCheck(std::string_view InExpression) noexcept
				: Expression(InExpression)
			{
			}

			FXPathReads Read()
			{
				if (Expression.size() > 500)
				{
					Refuse("it is longer than 500 characters");
				}
				for (size_t At = 0; At < Expression.size(); ++At)
				{
					const char Character = Expression.at(At);
					if (Character == '\'' || Character == '"')
					{
						At = EndOfQuoted(Expression, At);
					}
					else if ((std::isalpha(NumberCutTo<unsigned char>(Character)) != 0) || Character == '_')
					{
						At = ReadName(At) - 1;
					}
					else
					{
						ReadSign(At);
					}
				}
				return {.Conditions = std::max(AllConditions, Attributes), .Searched = Searched, .Ordered = bSeveral ? Larger : 0, .bText = bText};
			}

		private:
			std::string_view Expression;
			size_t Conditions = 0, AllConditions = 0;
			size_t Down = 0, Far = 0;
			size_t Attributes = 0;         // those the conditions ask for, and the functions they are given to
			size_t Searched = 0;           // the length of all that is searched for within a text
			size_t Larger = 0;             // how often it says < or >
			bool bSeveral = false;         // a condition reads children, or every attribute
			std::array<size_t, 3> Reads{}; // the children each open condition reads
			bool bManyReach = false;       // the last step reaches an element from many
			bool bOnlyAttributes = false;  // in a condition on such a step
			bool bAttribute = false;       // the name that comes next is an attribute's
			bool bText = false;

			[[noreturn]] void Refuse(const std::string& Why) const
			{
				RefuseXPath(Expression, Why);
			}
			[[nodiscard]] size_t Skip(size_t From) const noexcept
			{
				return std::min(Expression.size(), Expression.find_first_not_of(" \t\r\n", From));
			}
			[[nodiscard]] bool IsDigitAt(size_t At) const
			{
				return At < Expression.size() && (std::isdigit(NumberCutTo<unsigned char>(Expression.at(At))) != 0);
			}

			void ReadsSeveral()
			{ // two in one condition could be compared with each other: every pair, on every element
				bSeveral = true;
				if (++Reads.at(Conditions) > 1)
				{
					Refuse("a condition in [ ] reads children once (field[@name='x'], text()='x'), or every attribute (@*) in their place");
				}
			}

			void ReadsChildren()
			{
				bText = true;
				if (bOnlyAttributes)
				{
					Refuse("a condition on parent::, ancestor:: or the siblings reads attributes only");
				}
				ReadsSeveral();
			}

			void BeginCondition()
			{
				if (++Conditions > 2 || ++AllConditions > 8)
				{
					Refuse("its conditions in [ ] go more than two deep, or are more than 8");
				}
				bOnlyAttributes = bOnlyAttributes || bManyReach;
				Reads.at(Conditions) = 0;
			}

			// `*`: every attribute or every child, where a condition asks for it.
			void ReadStar()
			{
				if (Conditions > 0)
				{
					bAttribute ? ReadsSeveral() : ReadsChildren();
				}
				bAttribute = false;
			}

			void ReadSign(size_t At)
			{
				const char Character = Expression.at(At);
				if (Character == '[')
				{
					BeginCondition();
				}
				else if (Character == ']')
				{
					Conditions -= Conditions > 0 ? 1 : 0;
					bOnlyAttributes = bOnlyAttributes && Conditions > 0;
				}
				else if (Character == '/' && Conditions > 0)
				{
					Refuse("a condition in [ ] holds a path; write it with [ ] (//page[field[@name='x']])");
				}
				else if (Character == '|' && Conditions > 0)
				{
					Refuse("a condition in [ ] holds a |; write it with or (@name='x' or @name='y')");
				}
				else if (Character == '/' || Character == '|' || Character == '(' || Character == ')')
				{
					bManyReach = false;
					if (Character == '/' && At + 1 < Expression.size() && Expression.at(At + 1) == '/' && ++Down > 3)
					{
						Refuse("it goes down (//) more than 3 times");
					}
				}
				else if (Character == '.' && Conditions > 0 && !IsDigitAt(At - 1) && !IsDigitAt(At + 1))
				{ // . and .. stand for all the text of an element, which every element of the view would copy
					Refuse("a condition in [ ] holds . or ..; name what to compare (@name, text())");
				}
				else if (Character == '@')
				{
					bAttribute = true;
				}
				else if (Character == '<' || Character == '>')
				{
					++Larger;
				}
				else if (Character == '*')
				{
					ReadStar();
				}
			}

			// Reads the name that begins at `At`, with the :: of an axis. Answers where it ends.
			size_t ReadName(size_t At)
			{
				size_t End = At;
				while (End < Expression.size() && ((std::isalnum(NumberCutTo<unsigned char>(Expression.at(End))) != 0) || Expression.at(End) == '_' || Expression.at(End) == '-' || Expression.at(End) == '.'))
				{
					++End;
				}
				const std::string_view Name = Expression.substr(At, End - At);
				const size_t Next = Skip(End);
				if (Next + 1 < Expression.size() && Expression.at(Next) == ':' && Expression.at(Next + 1) == ':')
				{
					ReadAxis(Name);
					return Next + 2;
				}
				if (Next < Expression.size() && Expression.at(Next) == '(')
				{
					ReadFunction(Name, Next);
				}
				else if (Conditions > 0 && !bAttribute && Name != "and" && Name != "or" && Name != "div" && Name != "mod")
				{
					ReadsChildren();
				}
				else
				{
					if (Conditions > 0 && bAttribute)
					{
						++Attributes;
					}
					bAttribute = false;
				}
				return End;
			}

			void ReadAxis(std::string_view Name)
			{
				const bool bFar = Name == "following-sibling" || Name == "preceding-sibling" || Name == "ancestor";
				if (Name != "child" && Name != "attribute" && ((!bFar && Name != "self" && Name != "parent") || Conditions != 0))
				{
					Refuse("the axis '" + std::string(Name) + "::' is not taken" + (Conditions > 0 ? " inside a condition in [ ]" : ""));
				}
				if (bFar && ++Far > 1)
				{
					Refuse("it takes siblings or ancestors more than once");
				}
				bManyReach = bFar || Name == "parent";
				bAttribute = Name == "attribute";
			}

			// The arguments after the first of a function whose ( stands at `Open`, which searches the first for them.
			void ReadSearched(std::string_view Name, size_t Open)
			{
				int Inner = 0; // brackets open within the first argument
				bool bFirst = true;
				for (size_t At = Skip(Open + 1); At < Expression.size() && (Inner > 0 || Expression.at(At) != ')'); At = Skip(At + 1))
				{
					const char Character = Expression.at(At);
					const bool bQuoted = Character == '\'' || Character == '"';
					const size_t End = bQuoted ? EndOfQuoted(Expression, At) : At;
					Searched += bFirst ? 0 : End - At;
					if (Character == ',' && Inner == 0)
					{
						bFirst = false;
					}
					else if (!bFirst && !bQuoted)
					{
						Refuse(std::string(Name) + "() is taken only with what it looks for written in quotes");
					}
					Inner += Character == '(' ? 1 : 0;
					Inner -= Character == ')' ? 1 : 0;
					At = End;
				}
			}

			// A function, or a test like text(), whose ( stands at `Open`.
			void ReadFunction(std::string_view Name, size_t Open)
			{
				const size_t First = Skip(Open + 1);
				const bool bEmpty = First < Expression.size() && Expression.at(First) == ')';
				const bool bReadsElement = Name == "text" || Name == "node" || Name == "comment";
				if (bEmpty && !bReadsElement && Name != "last" && Name != "position" && Name != "true" && Name != "false")
				{ // string(), string-length() and the like read the same text as .
					Refuse(std::string(Name) + "() is not taken without what it works on");
				}
				if (Name == "lang" || Name == "namespace-uri")
				{
					Refuse(std::string(Name) + "() is not taken: it asks everything around an element");
				}
				if (Conditions > 0 && bReadsElement)
				{
					ReadsChildren();
				}
				else if (Conditions > 0)
				{
					++Attributes;
				}
				if (Name == "hasclass") // reads class once for each it names
				{
					const std::string_view Classes = Expression.substr(Open, Expression.find(')', Open) - Open);
					for (const char Letter : Classes)
					{
						Attributes += Letter == ',' ? 1U : 0U;
					}
					Searched += Classes.size();
				}
				if (Name == "contains" || Name == "translate" || Name == "substring-before" || Name == "substring-after")
				{
					ReadSearched(Name, Open);
				}
				bAttribute = false; // attribute::node() was all of the axis
			}
		};

		// Whether the step that comes next, after the blanks XPath allows before it, reaches an element from many.
		constexpr bool ReachesFromMany(std::string_view Step) noexcept
		{
			Step.remove_prefix(std::min(Step.size(), Step.find_first_not_of(" \t\r\n")));
			return Step.starts_with("..") || Step.starts_with("parent") || Step.starts_with("ancestor") || Step.starts_with("following-sibling") || Step.starts_with("preceding-sibling");
		}

		// Goes through a document for what an XPath found in it, in no order, and has it in the order of the document.
		struct FInOrder : pugi::xml_tree_walker
		{
			std::vector<const void*> Wanted{}; // what pugixml keeps elements and attributes as, sorted
			std::vector<pugi::xpath_node> Found{};

			explicit FInOrder(const pugi::xpath_node_set& Unordered)
			{
				Wanted.reserve(Unordered.size());
				Found.reserve(Unordered.size());
				for (const pugi::xpath_node& One : Unordered)
				{
					const void* const Attribute = One.attribute().internal_object();
					Wanted.push_back((Attribute != nullptr) ? Attribute : One.node().internal_object());
				}
				std::ranges::stable_sort(Wanted);
			}
			FInOrder(const FInOrder&) = delete;
			FInOrder& operator=(const FInOrder&) = delete;
			FInOrder(FInOrder&&) = delete;
			FInOrder& operator=(FInOrder&&) = delete;
			~FInOrder() override = default;

			bool for_each(pugi::xml_node& Node) override
			{
				if (IsWanted(Node.internal_object()))
				{
					Found.emplace_back(Node);
				}
				for (const pugi::xml_attribute& Attribute : Node.attributes())
				{
					if (IsWanted(Attribute.internal_object()))
					{
						Found.emplace_back(Attribute, Node);
					}
				}
				return true;
			}
			bool IsWanted(const void* One) const
			{
				return std::ranges::binary_search(Wanted, One);
			}
		};

		// Runs an XPath expression FXPathCheck takes. What a step costs is its starting elements times what each reaches, and
		// those can be the whole view (//*/following-sibling::* goes through every element's siblings). So before a
		// step that goes down (//) or reaches an element from many (parent:: or .., ancestor::, siblings),
		// the path so far is run, and it may have reached at most FewStarts elements. A path Odoo's
		// views write starts from one named element (//field[@name='x']//...), so it does. A path in
		// brackets is looked at as one of its own, and what follows it starts from what it reaches.
		//
		// pugixml never puts what it finds in order here: in a view that was changed it goes from sibling to sibling for every
		// two elements or attributes it compares, so that one short expression with a | cost hundreds of times what it was
		// counted as. What stands in brackets is run by itself, put in order by going through the view once (Ordered), and is
		// a variable ($f1) in what is run after it; of the whole, the first is found the same way.
		// review: that no other form pugixml takes sorts, or compares two sets, uncounted: a filter behind brackets, a | in a condition, first() of what has no order
		class FXPathRun
		{
		public:
			// `InLook`: what going through the view once costs.
			FXPathRun(const pugi::xml_document& InDocument, const FXmlShape& InShape, size_t InLook, std::string_view InExpression, FViewWork& InWork)
				: Document(InDocument), Shape(InShape), Look(InLook), Expression(InExpression), Work(InWork)
			{
			}
			FXPathRun(const FXPathRun&) = delete;
			FXPathRun& operator=(const FXPathRun&) = delete;
			FXPathRun(FXPathRun&&) = delete;
			FXPathRun& operator=(FXPathRun&&) = delete;
			~FXPathRun() = default;

			// The first element or text of the view it finds, if any.
			pugi::xml_node First()
			{
				int Conditions = 0; // the [ ] open here: no path is taken in one (FXPathCheck)
				for (size_t At = 0; At < Expression.size();)
				{
					const char Character = Expression.at(At);
					size_t End = At + 1;
					if (Character == '\'' || Character == '"')
					{
						End = std::min(Expression.size(), EndOfQuoted(Expression, At) + 1);
					}
					else if (Character == '$')
					{
						RefuseXPath(Expression, "it names a variable ($), and there are none");
					}
					else if (Character == '[')
					{
						++Conditions;
					}
					else if (Character == ']')
					{
						--Conditions;
					}
					if (Conditions == 0 && (Character == '/' || Character == '|'))
					{
						End = ReadStep(At);
					}
					else if (Conditions == 0 && Character == '(')
					{
						Open.push_back({.Path = Path, .At = Rewritten.size(), .bGroups = !FollowsName()});
						Path = {.Written = End, .Rewritten = Rewritten.size() + 1};
					}
					Rewritten += Expression.substr(At, End - At);
					if (Conditions == 0 && Character == ')' && !Open.empty()) // untested (without "!Open.empty()"): one too many is no XPath
					{
						Close();
					}
					At = End;
				}
				return Ordered(Run(Rewritten)).first().node();
			}

		private:
			static constexpr size_t FewStarts = 8;

			// Where something begins: in the expression as it was written, and in what is run in its place.
			struct FStart
			{
				size_t Written = 0, Rewritten = 0;
			};
			struct FBracket
			{
				FStart Path;          // where the path around it began
				size_t At = 0;        // where it stands in what is run
				bool bGroups = false; // it is no function's, nor of a test like text()
			};

			const pugi::xml_document& Document;
			const FXmlShape& Shape;
			const size_t Look;
			const std::string_view Expression;
			FViewWork& Work;
			std::string Rewritten{}; // the expression so far, a variable for each path in brackets
			FStart Path{};           // where the path that a | or a ( began starts
			std::vector<FBracket> Open{};
			pugi::xpath_variable_set Variables{};
			int VariablesMade = 0;

			static constexpr bool IsBlank(std::string_view Text) noexcept
			{
				return Text.find_first_not_of(" \t\r\n") == std::string_view::npos;
			}

			// Whether a name is the last that was read.
			[[nodiscard]] bool FollowsName() const
			{
				const size_t Last = Rewritten.find_last_not_of(" \t\r\n");
				const std::string_view Letter = Last == std::string::npos ? std::string_view() : std::string_view(Rewritten).substr(Last, 1);
				return IsClassName(Letter) || Letter == "."; // the same letters, but for the point
			}

			// The / or // of a step, or a |, that stands at `At`. Answers where it ends.
			size_t ReadStep(size_t At)
			{
				const bool bDown = Expression.substr(At).starts_with("//");
				const std::string_view Before = Expression.substr(Path.Written, At - Path.Written);
				if (Expression.at(At) == '|')
				{
					Path = {.Written = At + 1, .Rewritten = Rewritten.size() + 1};
				}
				else if (!IsBlank(Before) && (bDown || ReachesFromMany(Expression.substr(At + 1))))
				{
					const size_t Reached = Run(std::string_view(Rewritten).substr(Path.Rewritten)).size();
					if (Reached > FewStarts)
					{
						RefuseXPath(Expression, "'" + std::string(Before) + "' reaches " + std::to_string(Reached) + " elements, and what comes after it would go through what each of them reaches; name the element it starts from (//field[@name='x'])");
					}
				}
				return At + (bDown ? size_t{2} : size_t{1});
			}

			// A ) was read: what stands in the brackets, unless they are a function's, is run, and a variable stands for it.
			void Close()
			{
				const FBracket Closed = Open.back();
				Open.pop_back();
				Path = Closed.Path;
				if (Closed.bGroups)
				{
					const std::string Inside = Rewritten.substr(Closed.At + 1, Rewritten.size() - Closed.At - 2);
					const std::string Name = "f" + std::to_string(++VariablesMade);
					RequireWritten(Variables.set(Name.c_str(), Ordered(Run(Inside))));
					Rewritten.resize(Closed.At);
					Rewritten += "$" + Name + " "; // the space keeps a letter behind the bracket out of the name
				}
			}

			pugi::xpath_node_set Run(std::string_view Piece)
			{
				const FXPathReads Reads = FXPathCheck(Piece).Read();
				// A text is searched for others letter by letter, a few at a time.
				Work.CountWork((1 + Reads.Conditions + (Reads.Searched / 4)) * (Look + (Reads.bText ? Shape.DeepText : 0)));
				// Each of an element's children compared with one attribute reads all of that attribute again.
				Work.CountWork(Reads.Ordered * static_cast<size_t>(Shape.Widest) * Shape.Characters);
				const pugi::xpath_node_set Found = Document.select_nodes(PlainXPath(Piece).c_str(), &Variables);
				Work.CountWork(NodeCost * Found.size()); // attributes too, of which a view has many more than elements
				return Found;
			}

			// What was found, in the order of the view. Most is in order as it is found.
			pugi::xpath_node_set Ordered(const pugi::xpath_node_set& Found)
			{
				if (Found.size() < 2 || Found.type() != pugi::xpath_node_set::type_unsorted) // untested (always so): only how long it takes differs
				{
					return Found;
				}
				Work.CountWork(Look);
				FInOrder Walk(Found);
				pugi::xml_node Top = Document.root();
				Walk.for_each(Top); // the document itself, which the walk leaves out
				Top.traverse(Walk);
				return {std::to_address(Walk.Found.begin()), std::to_address(Walk.Found.end()), pugi::xpath_node_set::type_sorted};
			}
		};

		// The first element of the kind `Spec` is that has every attribute it has.
		struct FFirstLike : pugi::xml_tree_walker
		{
			const pugi::xml_node Spec;
			pugi::xml_node Found{};

			explicit FFirstLike(const pugi::xml_node& InSpec)
				: Spec(InSpec)
			{
			}
			FFirstLike(const FFirstLike&) = delete;
			FFirstLike& operator=(const FFirstLike&) = delete;
			FFirstLike(FFirstLike&&) = delete;
			FFirstLike& operator=(FFirstLike&&) = delete;
			~FFirstLike() override = default;

			bool for_each(pugi::xml_node& Node) override
			{
				if (Node.type() != pugi::node_element || std::string_view(Node.name()) != Spec.name())
				{
					return true;
				}
				for (const pugi::xml_attribute& Wanted : Spec.attributes())
				{
					if (!IsAboutTheChange(Wanted) && std::string_view(Node.attribute(Wanted.name()).value()) != Wanted.value())
					{
						return true;
					}
				}
				Found = Node;
				return false;
			}
		};

	} // namespace

	bool IsOptional(const pugi::xml_node& Change)
	{
		return std::string_view(Change.attribute("optional").value()) == "1";
	}

	bool IsAboutTheChange(const pugi::xml_attribute& Attribute)
	{
		const std::string_view Name = Attribute.name();
		return Name == "position" || Name == "version" || IsMark(Name) || (Name == "optional" && std::string_view(Attribute.value()) == "1");
	}

	void FViewWork::CountWork(size_t Cost)
	{
		Spent += Cost;
		if (Spent > MostViewWork)
		{
			throw FWorkSpent("the changes made to the view, with those of every view that changes it, go through more than " + std::to_string(MostViewWork) +
			                 " elements' and characters' worth of it; write fewer changes, or ones with fewer conditions");
		}
	}

	void FViewWork::CountLook(const FXmlShape& Shape)
	{
		CountWork(LookCost(Shape));
	}

	// A word can be one letter, and each is kept and compared like an element.
	void FViewWork::CountWords(size_t Characters)
	{
		CountWork(NodeCost * Characters);
	}

	// A copy of an element costs what looking through the view costs: every node and character it has.
	void FViewWork::CountCopy(const pugi::xml_node& Node)
	{
		CountLook(XmlShape(Node));
	}

	pugi::xml_node FindElement(const pugi::xml_document& Document, const FXmlShape& Shape, const pugi::xml_node& Spec, FViewWork& Work)
	{
		const size_t Look = LookCost(Shape);
		if (std::string_view(Spec.name()) == "xpath")
		{
			Work.CountWork(Look);
			const std::string_view Expression = Spec.attribute("expr").value();
			FXPathCheck(Expression).Read(); // all of it, before any part of it is run
			try
			{
				return FXPathRun(Document, Shape, Look, Expression, Work).First();
			}
			catch (const pugi::xpath_exception& Problem)
			{
				throw FError(std::string("'") + std::string(Expression) + "' is not an XPath expression: " + Problem.what());
			}
		}
		// Each attribute the element is written with is looked for on every element of its kind.
		const auto Wanted = std::ranges::count_if(Spec.attributes(), [](const pugi::xml_attribute& Attribute)
		{ return !IsAboutTheChange(Attribute); });
		Work.CountWork(Look * std::max<size_t>(static_cast<size_t>(Wanted), 1));
		FFirstLike Finder(Spec);
		Document.root().traverse(Finder);
		return Finder.Found;
	}

} // namespace Strata::Core
