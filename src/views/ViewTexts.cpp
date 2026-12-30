// Finding the texts people read in the XML of a view (ViewTexts.h): some attributes, and the words between tags.
#include "views/ViewTexts.h"
#include "Strata/Base.h"
#include "basics/Text.h"
#include "basics/Texts.h"
#include "records/Database.h"
#include "records/Environment.h"
#include "views/InheritedViews.h"
#include "views/WholeXml.h"
#include "views/XmlShape.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <pugixml.hpp>

namespace Strata::Core
{
	namespace
	{
		// The attributes of a view that hold texts people read.
		constexpr auto ShownTexts = std::to_array<const char*>({"string", "title", "placeholder", "help", "confirm"});

		// The words a view has between its tags (<a type="open">Settings</a>), without the space
		// around them; none where the node is an element or only lays the file out.
		std::string_view WordsOf(const pugi::xml_node& Node)
		{
			return Node.type() == pugi::node_pcdata ? Trimmed(Node.value()) : std::string_view();
		}

		using FTexts = std::vector<std::array<std::string, 3>>;

		// Adds the texts of a node of a view of `Model`, and of all that is inside it.
		void AddTexts(const pugi::xml_node& Node, const std::string& Model, FTexts& Out)
		{
			for (const char* Name : ShownTexts)
			{
				if (const pugi::xml_attribute Shown = Node.attribute(Name))
				{
					Out.push_back({{Model, std::string("view.") + Shown.value(), Shown.value()}});
				}
			}
			if (const std::string Words(WordsOf(Node)); !Words.empty())
			{
				Out.push_back({{Model, "view." + Words, Words}});
			}
			for (const pugi::xml_node& Child : Node.children())
			{
				AddTexts(Child, Model, Out);
			}
		}

	} // namespace

	void TranslateNode(pugi::xml_node Node, const FModelClass* Model)
	{
		// untested (without "!Words.empty()"; without "!GLang.IsEmpty()"): no text is kept for no words or for no language, so looking for one only takes longer
		if (const std::string Words(WordsOf(Node)); !Words.empty() && !GLang.IsEmpty())
		{
			if (const std::string* Text = TextFor(GLang, Model->NameText, "view." + Words, Words))
			{ // the space around them stays: it keeps them apart from what stands beside them
				std::string Whole = Node.value();
				Whole.replace(Whole.find(Words), Words.size(), *Text);
				RequireWritten(Node.set_value(Whole.c_str()));
			}
		}
		if (!GLang.IsEmpty())
		{
			for (const char* Name : ShownTexts)
			{
				pugi::xml_attribute Shown = Node.attribute(Name);
				const std::string* Text = (Shown != nullptr) ? TextFor(GLang, Model->NameText, std::string("view.") + Shown.value(), Shown.value()) : nullptr;
				if (Text != nullptr)
				{
					RequireWritten(Shown.set_value(Text->c_str()));
				}
			}
		}
	}

	void ScreenTexts(FDatabase& Database, const std::string& App, std::vector<std::array<std::string, 3>>& Out)
	{
		FEnv Core(&Database);
		const Strata::FEnv Env(&Core.Abi);
		const FRecordset Rows = Base::Search(Env["ir.model.data"], FDomain{{.Field = "module", .OperatorCode = ST_EQ, .Value = App}}.OrderBy("id"));
		for (uint32_t Index = 0; Index < Rows.Num(); ++Index)
		{
			const std::string Model(Rows[Index].Get("model").AsStr());
			const std::string Key = App + "." + std::string(Rows[Index].Get("name").AsStr());
			if (Model != "ir.ui.menu" && Model != "ir.actions.act_window" && Model != "ir.client.screen" && Model != "ir.ui.view")
			{
				continue;
			}
			const FRecordset Record = Env[Model].Browse({Rows[Index].Get("res_id").AsInt()}).Exists();
			if (Record.IsEmpty())
			{
				continue;
			}
			if (Model != "ir.ui.view")
			{
				Out.push_back({{Model, Key, std::string(Record.Get("name").AsStr())}});
				continue;
			}
			pugi::xml_document Document;
			const std::string Xml = Record.Get("arch_db").IsNull() ? std::string() : std::string(Record.Get("arch_db").AsStr());
			const FRecordset Root = RootOf(Record);
			// not fuzzed here: an app's own views as kept, each checked when saved as the View target checks it
			if (ReadXml(Document, Xml) && XmlShape(Document).Depth <= DeepestXml && !Root.Get("model").IsNull())
			{
				for (const pugi::xml_node& Top : Document.children()) // changes may stand side by side
				{
					AddTexts(Top, std::string(Root.Get("model").AsStr()), Out);
				}
			}
		}
	}

} // namespace Strata::Core
