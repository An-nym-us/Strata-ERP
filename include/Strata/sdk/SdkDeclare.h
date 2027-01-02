// Strata/SdkDeclare.h
//
// Declaring fields, models and apps (part of Strata/Sdk.h).
#pragma once

#include "SdkBoundary.h"
#include "SdkRoutes.h"

#include <atomic>
#include <memory>

namespace Strata
{

	// ---- declaring fields ------------------------------------------------------

	// Names as one text with commas between them, the way the host takes a list of names.
	template <class FNames>
	std::string InOneText(const FNames& Names)
	{
		std::string Joined;
		for (const std::string_view Name : Names)
		{
			Joined.append(Joined.empty() ? "" : ",").append(Name);
		}
		return Joined;
	}

	class FFieldSpec
	{
	public:
		uint32_t Type;
		std::vector<std::pair<std::string, FValue>> Attributes{};
		std::vector<std::unique_ptr<std::string>> Owned{}; // each stays where it is as others come: the attributes point at them

		explicit FFieldSpec(uint32_t Kind) noexcept
			: Type(Kind)
		{
		}
		FFieldSpec(FFieldSpec&&) = default;
		FFieldSpec(const FFieldSpec&) = delete;
		FFieldSpec& operator=(const FFieldSpec&) = delete;
		FFieldSpec& operator=(FFieldSpec&&) = delete;
		~FFieldSpec() = default;

		FFieldSpec& Attr(std::string_view Key, FValue Value)
		{
			if (Value.Raw.type == ST_STR)
			{
				Value = FValue(std::string_view(*Owned.emplace_back(std::make_unique<std::string>(Value.AsStr()))));
			}
			Attributes.emplace_back(std::string(Key), Value);
			return *this;
		}
		FFieldSpec& Required(bool bOn = true)
		{
			return Attr("required", FValue(bOn));
		}
		FFieldSpec& Readonly(bool bOn = true)
		{
			return Attr("readonly", FValue(bOn));
		}
		FFieldSpec& Label(std::string_view Text)
		{
			return Attr("label", FValue(Text));
		}
		FFieldSpec& Help(std::string_view Text)
		{
			return Attr("help", FValue(Text));
		}
		FFieldSpec& Default(FValue Value)
		{
			return Attr("default", Value);
		}
		// A method that gives the default when a record is created: one that takes
		// nothing and returns a value, so other apps can override it.
		FFieldSpec& DefaultFrom(std::string_view Method)
		{
			return Attr("default_method", FValue(Method));
		}
		// The columns of a board (a kanban view) grouped by this link, empty ones too, as Odoo's
		// group_expand: a method that takes the board's conditions and gives the records that have a
		// column whether or not anything is in it. They come in those records' own order.
		FFieldSpec& GroupExpand(std::string_view Method)
		{
			return Attr("group_expand", FValue(Method));
		}
		// How many decimals a Float keeps: values are rounded to it, and the database stores them exactly.
		FFieldSpec& Digits(int Decimals)
		{
			return Attr("digits", FValue(Decimals));
		}
		// The most characters a Char holds; longer text is cut to it, as in Odoo.
		FFieldSpec& Size(int Characters)
		{
			return Attr("size", FValue(Characters));
		}
		// Asks the database for an index on the field, for tables that are searched by it.
		FFieldSpec& Index(bool bOn = true)
		{
			return Attr("index", FValue(bOn));
		}
		// Asks the database for an index that finds any part of the text ("ada" in "Canada"), for a field people type
		// in the search box of tables that grow long. Odoo: index='trigram'.
		FFieldSpec& TextIndex(bool bOn = true)
		{
			return Attr("text_index", FValue(bOn));
		}
		// Whether duplicating a record carries the field over (it does unless told otherwise).
		FFieldSpec& Copy(bool bOn = true)
		{
			return Attr("copy", FValue(bOn));
		}
		// Monetary only: the many2one field naming the currency of the amount ("currency_id" if not said).
		FFieldSpec& CurrencyField(std::string_view Field)
		{
			return Attr("currency_field", FValue(Field));
		}
		// For links: which records a client offers to choose from, written as Odoo writes a domain.
		FFieldSpec& Domain(std::string_view Text)
		{
			return Attr("domain", FValue(Text));
		}
		// Many2one only: what happens to records pointing at a record that is deleted.
		// Without it the link is cleared, or the delete is refused if the link is required or leads to a company: what was one
		// company's alone would be every company's without it.
		FFieldSpec& OnDelete(st_ondelete What)
		{
			return Attr("ondelete", FValue(static_cast<int>(What)));
		}
		// A computed field: `Method` sets it, with Records.Set(Field, Value), for every
		// record it is called on. It is worked out again whenever a field named in
		// Depends() changes; a path such as "line_ids.price" follows links.
		FFieldSpec& Compute(const TMethod<void()>& Method)
		{
			return Attr("compute", FValue(std::string_view(Method.Text)));
		}
		// For a computed field that may also be set: the method that carries a value
		// given for it over to the fields it is worked out from. It takes nothing
		// and reads the new value from its records.
		FFieldSpec& Inverse(std::string_view Method)
		{
			return Attr("inverse_method", FValue(Method));
		}
		// For a computed field that is not stored: the method that says what to look for when someone
		// searches on it (Odoo's search=). It gets the comparison (an st_op) and the value asked for, as
		// (int64_t, FValue), and gives conditions on other fields: return Self.Env().Hold(FDomain{...}).
		FFieldSpec& Search(std::string_view Method)
		{
			return Attr("search_method", FValue(Method));
		}
		// For a computed field that is not stored: context values it is worked out
		// from, so it is worked out again when one of them changes.
		FFieldSpec& DependsContext(std::initializer_list<std::string_view> Keys)
		{
			return Attr("depends_context", FValue(InOneText(Keys)));
		}
		// For a computed field that is not stored and adds up records no field of its own leads to (how much of a product
		// is in stock): the models of those records. It is worked out again when one of them is made, changed or deleted.
		FFieldSpec& DependsOnModels(std::initializer_list<std::string_view> Models) // since 19
		{
			return Attr("depends_on_models", FValue(InOneText(Models)));
		}
		// What the field was called in older versions of its app, the latest name first: an upgrade moves the
		// values kept under that name to this one. The field has to be of the same type as it was then.
		FFieldSpec& RenamedFrom(std::initializer_list<std::string_view> Names)
		{
			return Attr("renamed_from", FValue(InOneText(Names)));
		}
		FFieldSpec& Depends(std::initializer_list<std::string_view> Paths)
		{
			return Attr("depends", FValue(InOneText(Paths)));
		}
		// The same of a list that is known only while the app runs (FApp::DeclareFromRecords).
		FFieldSpec& Depends(TListView<const std::string> Paths) // since 19
		{
			return Attr("depends", FValue(InOneText(Paths)));
		}
		// Of a computed field declared out of records (FApp::DeclareFromRecords): the rule its method goes by, in any words. When it
		// changes, the field is worked out again for every record, as when Depends() does.
		FFieldSpec& RuleText(std::string_view Rule) // since 19
		{
			return Attr("rule_text", FValue(Rule));
		}
		// The total of a number on the record's children, worked out each time it is read, in one statement for all the
		// records read, from the children the reader may see: SumOf("order_ids", "amount_total"). Use it, not a stored
		// compute, for what adds up records other people change at the same time (a customer's orders): a stored one
		// would make each of them rewrite this record and wait for the others.
		FFieldSpec& SumOf(std::string_view Children, std::string_view Number)
		{
			return Attr("sum_of", FValue(std::string(Children) + "." + std::string(Number)));
		}
		// How many children the record has that the reader may see, worked out as SumOf() is: CountOf("order_ids").
		FFieldSpec& CountOf(std::string_view Children)
		{
			return Attr("sum_of", FValue(Children));
		}
		// A password, a key or a token's hash: never sent to a client, searched, ordered, grouped
		// or written from outside, an administrator's request included. Code still reads and writes it.
		FFieldSpec& Secret(bool bOn = true)
		{
			return Attr("secret", FValue(bOn));
		}
		// Odoo's groups=: the roles that see the field, by external id, separated by commas
		// ("sale.group_sale_manager,base.group_system"); a name with "!" before it keeps the field
		// from that role's holders ("base.group_user,!sale.group_sale_manager": the staff, but no
		// sales administrator). For everyone else the field is not there:
		// not described, not in a view, not sent, and a request that names it is answered as for a
		// field that does not exist. Code still reads and writes it.
		FFieldSpec& Groups(std::string_view Roles)
		{
			return Attr("groups", FValue(Roles));
		}
		// Odoo's check_company=True, on a link: the record may link only to records that every one
		// of its companies shares. A model's companies are its company_ids (several; none: every
		// company) or its one company_id; a save that links to a record of other companies is
		// refused, naming the field.
		FFieldSpec& CheckCompany(bool bOn = true)
		{
			return Attr("check_company", FValue(bOn));
		}
		// A mixin's One2many whose comodel is abstract: every model that takes the mixin gets a model of
		// that shape for itself ("project.task" and "mail.message" make "project.task.message"), with a
		// table of its own and a real link to the record, res_id. Who may read or change the record may
		// read or change those, and they go with it.
		FFieldSpec& OwnTable(bool bOn = true)
		{
			return Attr("own_table", FValue(bOn));
		}
		// On a Reference without a list, or on a Selection of models: every model that takes this mixin is one of the
		// choices, those of apps installed later too. Who may not read a model is not offered it.
		FFieldSpec& ModelsWith(std::string_view Mixin)
		{
			return Attr("models_with", FValue(Mixin));
		}
		// Odoo's tracking=True: the chatter of the record tells every change of the field (app "mail").
		FFieldSpec& Tracking(bool bOn = true)
		{
			return Attr("tracking", FValue(bOn));
		}
		// On a link to res.users: the people it names are the record's, so they follow it, and whoever
		// is newly named is told (app "mail").
		FFieldSpec& Assigns(bool bOn = true)
		{
			return Attr("assigns", FValue(bOn));
		}
		// Kept beside the record, not part of it (who follows it): writing nothing else leaves the
		// record's write_date and write_uid as they are.
		FFieldSpec& Aside(bool bOn = true)
		{
			return Attr("aside", FValue(bOn));
		}
		// The next three are for a setting: a field of res.config.settings or res.users.settings.
		// One value for the whole database, not one per company.
		FFieldSpec& ForDatabase(bool bOn = true)
		{
			return Attr("for_database", FValue(bOn));
		}
		// The ir.config_parameter key Odoo keeps it under: when the app is installed, a value found
		// there becomes the setting's.
		FFieldSpec& Replaces(std::string_view Key)
		{
			return Attr("replaces", FValue(Key));
		}
		// Odoo's implied_group, on a yes-or-no setting of the whole database: a role name
		// ("base.group_multi_company") that views and fields list in groups=, and that everyone
		// passes while the setting is on. No role is made and nobody is given one.
		FFieldSpec& ImpliedGroup(std::string_view Role)
		{
			return Attr("implied_group", FValue(Role));
		}
		// Keeps a computed or related field in the database as well, so it can be
		// searched. Without it the value is worked out when it is read.
		FFieldSpec& Stored(bool bOn = true)
		{
			return Attr("store", FValue(bOn));
		}
		// The table holding a many2many's links, when the default name will not do (in a mixin a "%"
		// in it stands for the table of the model that takes the mixin), and
		// optionally its two columns, as Odoo's relation, column1 and column2: Column1
		// holds this model's record, Column2 the linked one.
		//   Many2many("res.groups").Relation("res_groups_users_rel", "uid", "gid")
		FFieldSpec& Relation(std::string_view Table, std::string_view Column1 = {}, std::string_view Column2 = {})
		{
			Attr("relation", FValue(Table));
			if (!Column1.empty() || !Column2.empty())
			{
				Attr("column1", FValue(Column1));
				Attr("column2", FValue(Column2));
			}
			return *this;
		}
		FFieldSpec& Selection(std::initializer_list<std::pair<std::string_view, std::string_view>> Items)
		{
			return Attr("selection", FValue(Encode(Items)));
		}
		// Adds choices to a selection defined by another app.
		FFieldSpec& SelectionAdd(std::initializer_list<std::pair<std::string_view, std::string_view>> Items)
		{
			return Attr("selection_add", FValue(Encode(Items)));
		}

	private:
		static std::string Encode(std::initializer_list<std::pair<std::string_view, std::string_view>> Items)
		{
			std::string Text;
			for (const auto& NameAndValue : Items)
			{
				if (!Text.empty())
				{
					Text += '\n';
				}
				Text.append(NameAndValue.first).append("=").append(NameAndValue.second);
			}
			return Text;
		}
	};
	// Choices as they are known only while the app runs: value and words.
	using FChoiceList = std::vector<std::pair<std::string, std::string>>; // since 19

	namespace Detail
	{
		// The same text as FFieldSpec::Selection makes of a list written in the code. These come from records, so they are looked
		// at: a line break or a "=" in a value would make other choices of them.
		inline std::string ChoicesInOneText(const FChoiceList& Choices)
		{
			std::string Text;
			for (const auto& [Value, Words] : Choices)
			{
				if (Value.empty() || Value.find_first_of("=\r\n") != std::string::npos || Words.find_first_of("\r\n") != std::string::npos)
				{
					throw FError("the choice '" + Words + "' has no value, a value with '=' in it, or more than one line");
				}
				Text.append(Text.empty() ? "" : "\n").append(Value).append("=").append(Words);
			}
			return Text;
		}
	} // namespace Detail

	inline FFieldSpec Boolean() noexcept
	{
		return FFieldSpec(ST_F_BOOL);
	}
	inline FFieldSpec Integer() noexcept
	{
		return FFieldSpec(ST_F_INT);
	}
	inline FFieldSpec Float() noexcept
	{
		return FFieldSpec(ST_F_FLOAT);
	}
	inline FFieldSpec Char() noexcept
	{
		return FFieldSpec(ST_F_CHAR);
	}
	inline FFieldSpec Text() noexcept
	{
		return FFieldSpec(ST_F_TEXT);
	}
	inline FFieldSpec Date() noexcept
	{
		return FFieldSpec(ST_F_DATE);
	}
	inline FFieldSpec Datetime() noexcept
	{
		return FFieldSpec(ST_F_DATETIME);
	}
	// An amount of money. Its currency is the record's "currency_id" unless CurrencyField() names another field.
	inline FFieldSpec Monetary() noexcept
	{
		return FFieldSpec(ST_F_MONETARY);
	}
	inline FFieldSpec Html() noexcept
	{
		return FFieldSpec(ST_F_HTML);
	}
	// Any bytes: a file, a picture.
	inline FFieldSpec Binary() noexcept
	{
		return FFieldSpec(ST_F_BINARY);
	}
	// A JSON document, read and written as its text.
	inline FFieldSpec Json() noexcept
	{
		return FFieldSpec(ST_F_JSON);
	}
	inline FFieldSpec Many2one(std::string_view Comodel)
	{
		FFieldSpec Spec(ST_F_MANY2ONE);
		Spec.Attr("comodel", FValue(Comodel));
		return Spec;
	}
	inline FFieldSpec Selection(std::initializer_list<std::pair<std::string_view, std::string_view>> Items)
	{
		FFieldSpec Spec(ST_F_SELECTION);
		Spec.Selection(Items);
		return Spec;
	}
	// The same of a list that is known only while the app runs (FApp::DeclareFromRecords). Throws for a choice that cannot be one.
	inline FFieldSpec SelectionOf(const FChoiceList& Choices) // since 19
	{
		FFieldSpec Spec(ST_F_SELECTION);
		Spec.Attr("selection", FValue(Detail::ChoicesInOneText(Choices)));
		return Spec;
	}
	// A link to one record of any of these models, each with the words a screen shows for it:
	// Reference({{"res.partner", "Contact"}, {"sale.order", "Order"}}). Kept as "res.partner,5".
	inline FFieldSpec Reference(std::initializer_list<std::pair<std::string_view, std::string_view>> Models)
	{
		FFieldSpec Spec(ST_F_REFERENCE);
		Spec.Selection(Models);
		Spec.Attr("reference", FValue(true)); // FieldsWith("reference") names them
		return Spec;
	}
	// The records of `Comodel` whose many2one field `Inverse` points at this record.
	inline FFieldSpec One2many(std::string_view Comodel, std::string_view Inverse = {})
	{
		FFieldSpec Spec(ST_F_ONE2MANY);
		Spec.Attr("comodel", FValue(Comodel));
		if (!Inverse.empty())
		{ // without it the list is one a compute method gives
			Spec.Attr("inverse", FValue(Inverse));
		}
		return Spec;
	}
	// Links to any number of `Comodel` records, kept in a relation table. Declaring
	// a Many2many back from `Comodel` gives the same links seen from the other side.
	inline FFieldSpec Many2many(std::string_view Comodel)
	{
		FFieldSpec Spec(ST_F_MANY2MANY);
		Spec.Attr("comodel", FValue(Comodel));
		return Spec;
	}
	// Files: links to their rows in ir.attachment (base/models/ir_attachment.h). A copy of a record gets files of its own of the same
	// bytes, those its maker may see, unless the field says Copy(false).
	inline FFieldSpec File()
	{
		return Many2one("ir.attachment");
	}
	inline FFieldSpec Files()
	{
		return Many2many("ir.attachment");
	}
	// A picture, shown as one.
	inline FFieldSpec Image()
	{
		FFieldSpec Spec = File();
		Spec.Attr("image", FValue(true));
		return Spec;
	}

	// The value of a field on a linked record: Related("partner_id.email"). Every
	// step but the last is a many2one field.
	inline FFieldSpec Related(std::string_view Path)
	{
		FFieldSpec Spec(ST_F_RELATED);
		Spec.Attr("related", FValue(Path));
		return Spec;
	}
	// Changes attributes of a field another app defined, leaving the rest alone.
	inline FFieldSpec Override() noexcept
	{
		return FFieldSpec(ST_F_KEEP);
	}

	inline constexpr st_ondelete SetNull = ST_OD_SET_NULL, Restrict = ST_OD_RESTRICT, Cascade = ST_OD_CASCADE;

	// ---- declaring models and apps ---------------------------------------------

	// What a model class gives its `_insiders_only`: FInsidersOnly{"kind=note"}. Headers pass over an option of a class they do not
	// know. This has a type of its own, so that a class with it does not build at all with those of 18: its records would be shown.
	struct FInsidersOnly // since 19
	{
		std::string_view Which;
	};

	class FModelBuilder
	{
		st_modeldef* Definition;

		// A rule or an index over some fields, as an app declares it; or, for a reason of st_constraint that runs a method,
		// has the method `Name` run when `Fields` change.
		template <class FNames>
		FModelBuilder& OverFields(st_constraint Kind, std::string_view Name, const FNames& Fields, const st_domain* Among, std::string_view Message)
		{
			std::vector<st_name> Names;
			for (const std::string_view Field : Fields)
			{
				Names.push_back(Detail::MakePermanentName(Field));
			}
			GApi->def_constraint(Definition, Kind, Detail::MakePermanentName(Name), Names.data(), NumberAs<uint32_t>(Names.size()), Among, Message.data(), Message.size());
			return *this;
		}

	public:
		explicit FModelBuilder(st_modeldef* ModelDef) noexcept
			: Definition(ModelDef)
		{
		}

		// Take another model's fields and methods (a mixin, or a copy under a new name).
		FModelBuilder& Inherit(std::string_view Parent)
		{
			GApi->def_inherit(Definition, Detail::MakePermanentName(Parent));
			return *this;
		}
		// Store part of each record in a parent model, reached through a link field.
		FModelBuilder& Delegate(std::string_view Parent, std::string_view LinkField)
		{
			GApi->def_delegate(Definition, Detail::MakePermanentName(Parent), Detail::MakePermanentName(LinkField));
			return *this;
		}
		FModelBuilder& Attr(std::string_view Key, const FValue& Value)
		{
			GApi->def_attr(Definition, Detail::MakePermanentName(Key), Value.Raw);
			return *this;
		}
		FModelBuilder& Description(std::string_view Text)
		{
			return Attr("description", FValue(Text));
		}
		FModelBuilder& Table(std::string_view Text)
		{
			return Attr("table", FValue(Text));
		}
		FModelBuilder& RecName(std::string_view Text)
		{
			return Attr("rec_name", FValue(Text));
		}
		// The order searches return records in when they do not ask for one: "name, id desc".
		FModelBuilder& Order(std::string_view Spec)
		{
			return Attr("order", FValue(Spec));
		}
		// A model for wizards: its records are thrown away some time after they are made.
		FModelBuilder& Transient(bool bOn = true)
		{
			return Attr("transient", FValue(bOn));
		}
		FModelBuilder& Abstract(bool bOn = true)
		{
			return Attr("abstract", FValue(bOn));
		}
		// No two records may have the same values in these fields. The database keeps
		// the rule; breaking it gives `Message`. `Name` is the rule's own, as in Odoo: "name_uniq".
		FModelBuilder& Unique(std::string_view Name, std::initializer_list<std::string_view> Fields, std::string_view Message)
		{
			return OverFields(ST_C_UNIQUE, Name, Fields, nullptr, Message);
		}
		// As Unique, an empty value counting as a value: two records both without a lot, say, are alike there.
		FModelBuilder& UniqueKey(std::string_view Name, std::initializer_list<std::string_view> Fields, std::string_view Message)
		{
			return OverFields(ST_C_UNIQUE_KEY, Name, Fields, nullptr, Message);
		}
		// An index over these fields, in this order, of the records meeting `Among` (all when it is empty): records found by
		// those fields together, or only among a few, are found faster. It refuses nothing. A field may say " desc" behind its
		// name: an index in just the order of a list, such as {"priority desc", "date", "id desc"}, gives its first page at once.
		FModelBuilder& Index(std::string_view Name, std::initializer_list<std::string_view> Fields, const FDomain& Among = FDomain())
		{
			const st_domain Raw = Among.Raw();
			return OverFields(ST_C_INDEX, Name, Fields, (Raw.n != 0U) ? &Raw : nullptr, {});
		}
		// Every record must meet these conditions (on its own fields). The database keeps the rule.
		FModelBuilder& Check(std::string_view Name, const FDomain& MustHold, std::string_view Message);
		// Runs `Method` (it takes and returns nothing) on records when one of
		// `Fields` is written; it throws to refuse the change.
		FModelBuilder& Constrains(std::string_view Method, std::initializer_list<std::string_view> Fields)
		{
			return OverFields(ST_C_METHOD, Method, Fields, nullptr, {});
		}
		// The same of a list that is known only while the app runs (FApp::DeclareFromRecords).
		FModelBuilder& Constrains(std::string_view Method, TListView<const std::string> Fields) // since 19
		{
			return OverFields(ST_C_METHOD, Method, Fields, nullptr, {});
		}
		// Runs `Method` on the record a form is showing when the user changes one of `Fields`, before
		// anything is saved. It takes and returns nothing, or returns FVals with a warning (title,
		// message and, optionally, type "dialog" or "notification"): what it set still applies.
		FModelBuilder& Onchange(std::string_view Method, std::initializer_list<std::string_view> Fields)
		{
			return OverFields(ST_C_ONCHANGE, Method, Fields, nullptr, {});
		}
		// Tells `Method` (it takes and returns nothing) of every record on which one of `Fields` has changed,
		// whoever changed it and however: by a write, a create (the values were empty before) or a compute
		// method. It runs once for all of them, at the latest before the next search or commit, and can
		// read what a field was with Before("field"). A value that ends up as it was is no change.
		// "@tracking" among the fields stands for every worked-out, stored field declared with that attribute.
		FModelBuilder& AfterChange(std::string_view Method, std::initializer_list<std::string_view> Fields)
		{
			return OverFields(ST_C_CHANGED, Method, Fields, nullptr, {});
		}
		// A record rule of this model (Odoo's ir.rule), kept as "<app>.<Key>": the records of the
		// model that meet `Domain` are the ones it lets through, for the operations in `Perms`.
		// A global rule holds for everyone; any other holds where a role switches it on (RuleOn,
		// or an administrator). `Sentence` is what administrators read and switch rules on by.
		FModelBuilder& Rule(std::string_view Key, const FLocText& Sentence, const FDomain& Domain, EPerm Perms = EPerm::All, bool bGlobal = false);
		// Switches the rule `Key` (this app's, or "<app>.<key>") on for the role with the external id `Role`:
		// ST_RULE_ALLOW lets its users see what the rule lets through; ST_RULE_FORBID hides that from
		// them and from every role built on it.
		FModelBuilder& RuleOn(std::string_view Key, std::string_view Role, st_rule_mode Mode = ST_RULE_ALLOW)
		{
			GApi->def_rule_on(Definition, Detail::MakePermanentName(Key), Detail::MakePermanentName(Role), Mode);
			return *this;
		}
		// The rule `Key` of this app was `Formerly` ("<app>.<key>") until now: another app's, with the model it is about, or this
		// one's under another key. The database's rule goes on as this one, for every role that has it. More than one may be named.
		FModelBuilder& RuleFormerly(std::string_view Key, std::string_view Formerly) // since 19
		{
			return Attr("rule_formerly", FValue(std::string(Key) + "=" + std::string(Formerly)));
		}
		// Each of its records is about one field of the record it belongs to, named in `Field` (a
		// change in a record's history): who may not see that field is not shown the record either.
		FModelBuilder& AboutField(std::string_view Field)
		{
			return Attr("about_field", FValue(Field));
		}
		// Some of its records are for people inside the company alone, whatever else of the record they belong to somebody may
		// see: `Which` is a selection field and one of its choices, like "kind=note". Whoever does not hold base.group_user
		// does not find, count or read them.
		FModelBuilder& InsidersOnly(std::string_view Which) // since 19
		{
			return Attr("insiders_only", FValue(Which));
		}
		// Its records are made, changed and deleted by code alone, under Sudo(); a request only reads them.
		FModelBuilder& ByCode(bool bOn = true)
		{
			return Attr("by_code", FValue(bOn));
		}
		// The methods that only code calls, their names with commas between: a request, a button or an action that names one is
		// refused, as for a name that starts with '_'. For a method others know by its name, which cannot take the '_' any more.
		FModelBuilder& CodeMethods(std::string_view Methods) // since 18
		{
			return Attr("code_methods", FValue(Methods));
		}
		// Of a class that adds to a model another app has, which may not be installed: the whole class is then left out
		// instead of refusing the app, and comes with the model. Ask FEnv::HasModel before working with its records.
		FModelBuilder& Optional(bool bOn = true) // since 18
		{
			return Attr("optional", FValue(bOn));
		}
		// The field whose records stand above, for child_of, parent_of and _parent_store, when it is not parent_id (Odoo's
		// _parent_name): stock.location's location_id.
		FModelBuilder& ParentName(std::string_view Field)
		{
			return Attr("parent_name", FValue(Field));
		}
		// The model keeps parent_path, each record's place in the tree its parent_id makes, so that child_of and parent_of
		// read it instead of going a level at a time (Odoo's _parent_store).
		FModelBuilder& ParentStore(bool bOn = true)
		{
			return Attr("parent_store", FValue(bOn));
		}
		// Off: the model does not keep create_date and write_date for its records.
		FModelBuilder& LogAccess(bool bOn)
		{
			return Attr("log_access", FValue(bOn));
		}

		FModelBuilder& Field(std::string_view Name, const FFieldSpec& Spec)
		{
			const st_name NameId = Detail::MakePermanentName(Name);
			GApi->def_field(Definition, NameId, Spec.Type);
			for (const auto& NameAndValue : Spec.Attributes)
			{
				GApi->def_field_attr(Definition, NameId, Detail::MakePermanentName(NameAndValue.first), NameAndValue.second.Raw);
			}
			return *this;
		}

		// Implement or override a method. `F` is a lambda without captures taking (TCall<R(A...)>& Self, A...);
		// Self.Super(...) runs the next implementation. A named function is called from one: only the lambda's type is kept,
		// so a function pointer would be called as a null one.
		template <class ResultType, class... ArgumentTypes, class F>
		FModelBuilder& Method(const TMethod<ResultType(ArgumentTypes...)>& Key, F /*unused*/)
		{
			// untested: checked when compiled; a test that broke it would not build
			static_assert(Detail::IsLambdaWithoutCaptures<F>,
			              "a method is given as a lambda without captures: [](TCall<void()>& Self) { ... }. To use a named function, "
			              "call it from one: [](TCall<void()>& Self) { CountSeen(Self); }");
			GApi->def_method(Definition, Key.Numbers().Method, Detail::AddressOfFunction(&Detail::TTramp<F, ResultType, ArgumentTypes...>::FunctionPointer), &Detail::TThunk<ResultType, ArgumentTypes...>::FunctionPointer);
			return *this;
		}
	};

	// What FApp::DeclareFromRecords gives an app to put its models and fields into. Good until the function returns, on the
	// thread it is called on; a hook, a route or a data file of an app is not declared here. A method may come with them, to work
	// a field out (stored, with Depends()), to give its default or its board's columns, or to check records (Constrains): its
	// name begins with _ and is no method's yet on any model it comes to.
	class FDeclaring // since 19
	{
		st_appdef* Definition;

	public:
		explicit FDeclaring(st_appdef* Made) noexcept
			: Definition(Made)
		{
		}

		// A model of this database alone. Its name begins with x_ and has at the most 36 small letters, digits and _.
		FModelBuilder Model(std::string_view Name)
		{
			return FModelBuilder(GApi->def_model(Definition, Detail::MakePermanentName(Name), 0));
		}
		// Fields for a model an app ships. Their names begin with x_ and have at the most 40 letters.
		FModelBuilder Extend(std::string_view Name)
		{
			return FModelBuilder(GApi->def_model(Definition, Detail::MakePermanentName(Name), 1));
		}
		// This field, or without one this whole model, is declared but cannot be now. What it holds is kept, and its name: one
		// that is passed over without a word counts as taken away, and administrators are offered to delete what it left.
		FDeclaring& LeaveOut(std::string_view Model, std::string_view Field, std::string_view Why) // since 19
		{
			GApi->def_leave_out(Definition, Detail::MakePermanentName(Model), Field.empty() ? 0 : Detail::MakePermanentName(Field), Why.data(), Why.size());
			return *this;
		}
	};

	namespace Detail
	{
		template <class F>
		struct TDeclareTramp
		{
			// untested: checked when compiled; a test that broke it would not build
			static_assert(IsLambdaWithoutCaptures<F>, "what an app declares out of records is given as a lambda without captures: [](FEnv Env, FDeclaring& Made) { ... }. To use a named function, call it from one");
			static void STRATA_CALL FunctionPointer(st_env* Env, st_appdef* Made) noexcept
			{
				try
				{
					FDeclaring Declared(Made);
					F{}(FEnv(Env), Declared);
				}
				catch (const std::exception& CaughtError)
				{
					Fail(Env, &CaughtError);
				}
				catch (...)
				{
					Fail(Env, nullptr);
				}
			}
		};
	} // namespace Detail

	class FApp
	{
		st_appdef* Definition;

	public:
		explicit FApp(st_appdef* AppDef) noexcept
			: Definition(AppDef)
		{
		}

		FModelBuilder Model(std::string_view Name)
		{
			return FModelBuilder(GApi->def_model(Definition, Detail::MakePermanentName(Name), 0));
		}
		FModelBuilder Extend(std::string_view Name)
		{
			return FModelBuilder(GApi->def_model(Definition, Detail::MakePermanentName(Name), 1));
		}

		// A service object the host creates on demand, one per scope.
		template <class ServiceType>
		FApp& Service(std::string_view Name, st_scope Scope = ST_SCOPE_DATABASE)
		{
			GApi->def_service(Definition, Detail::MakePermanentName(Name), Scope, &Detail::TServiceTramp<ServiceType>::Make, &Detail::TServiceTramp<ServiceType>::Free);
			return *this;
		}
		template <class F>
		FApp& OnInstall(F /*unused*/)
		{
			GApi->def_hook(Definition, ST_HOOK_INSTALL, &Detail::THookTramp<F>::FunctionPointer);
			return *this;
		}
		// Runs after apps are installed or upgraded, with every installed app's models there; not when a server starts
		// and opens the database as it is.
		template <class F>
		FApp& OnReady(F /*unused*/)
		{
			GApi->def_hook(Definition, ST_HOOK_READY, &Detail::THookTramp<F>::FunctionPointer);
			return *this;
		}
		template <class F>
		FApp& OnUninstall(F /*unused*/)
		{
			GApi->def_hook(Definition, ST_HOOK_UNINSTALL, &Detail::THookTramp<F>::FunctionPointer);
			return *this;
		}
		// Models and fields that people made in a database: [](FEnv Env, FDeclaring& Made) { ... } reads the app's records and
		// declares what they say. It is asked when a database is opened and when its apps change, so a row that is written takes
		// effect then. It works as the system, sees this app's own models and all others an app ships, saves nothing, and has a
		// minute. What does not fit is left out alone (FEnv::LeftOutOf); when it throws, nothing it said counts, and nothing that
		// was declared before is taken for gone. Give the rows that declare parts of an app's model a field "model" or
		// "res_model" with that model's name: they are deleted when that app is uninstalled, as all that is about its models.
		template <class F>
		FApp& DeclareFromRecords(F /*unused*/) // since 19
		{
			GApi->def_from_records(Definition, &Detail::TDeclareTramp<F>::FunctionPointer);
			return *this;
		}
		// Handler(FEnv Env, const FValue* Args, uint32_t ArgCount), called while this app is installed.
		template <class F>
		FApp& Subscribe(std::string_view Event, F /*unused*/)
		{
			GApi->def_subscribe(Definition, Detail::MakePermanentName(Event), &Detail::TEventTramp<F>::FunctionPointer, nullptr);
			return *this;
		}
		// A step that runs once when a database that has this app at an older version
		// meets this one: App.Migrate("1.2", [](FEnv Env) { ... }). Steps run oldest first,
		// after the tables have their new columns and before the data files are loaded again.
		template <class F>
		FApp& Migrate(std::string_view Version, F /*unused*/)
		{
			GApi->def_migration(Definition, Version.data(), Version.size(), &Detail::THookTramp<F>::FunctionPointer);
			return *this;
		}
		// An HTTP route this app answers under `Prefix` (starting with "/"). `Access` is ST_ROUTE_USER or
		// ST_ROUTE_PUBLIC. The handler is a stateless (captureless) callable: (FEnv, const FRouteRequest&, FRouteReply&).
		template <class F>
		FApp& Route(std::string_view Prefix, uint32_t Access, F /*unused*/)
		{
			GApi->def_route(Definition, Prefix.data(), Prefix.size(), Access, &Detail::TRouteTramp<F>::FunctionPointer);
			return *this;
		}
		// A route that publishes: Before writes the rows that DeclareFromRecords reads, the models and fields they declare come to
		// be, and After works with them, all in one transaction, on every server and without a restart. For POST and administrators
		// alone: nobody else finds it. Both are handlers as Route() takes them.
		// Before runs more than once for one request, first as a rehearsal that is taken back: it does nothing outside the
		// database. It has to set a status below 400, as a reply begins at 404. After's reply is the answer, and 400 or more
		// takes everything back. Neither may commit.
		template <class BeforeType, class AfterType>
		FApp& RouteThatChangesClasses(std::string_view Prefix, BeforeType /*unused*/, AfterType /*unused*/) // since 20
		{
			GApi->def_class_route(Definition, Prefix.data(), Prefix.size(), &Detail::TRouteTramp<BeforeType>::FunctionPointer, &Detail::TRouteTramp<AfterType>::FunctionPointer);
			return *this;
		}
		// The same with nothing to do afterwards: Before's reply is the answer.
		template <class F>
		FApp& RouteThatChangesClasses(std::string_view Prefix, F /*unused*/) // since 20
		{
			GApi->def_class_route(Definition, Prefix.data(), Prefix.size(), &Detail::TRouteTramp<F>::FunctionPointer, nullptr);
			return *this;
		}
		// Route() for one that anybody may call and that says more of itself: that it may be the front page, takes forms, or
		// how often one sender may ask (SdkRoutes.h).
		template <class F>
		FApp& PublicRoute(std::string_view Prefix, const FPublicRoute& Says, F /*unused*/)
		{
			GApi->def_public_route(Definition, Prefix.data(), Prefix.size(), Says.Flags, Says.FormBytes, Says.MostRequests, Says.WithinSeconds, &Detail::TRouteTramp<F>::FunctionPointer);
			return *this;
		}
		// A file of records to load when the app is installed or upgraded. The build
		// does this for the files app.json lists under "data"; an app compiled into
		// the host gives the text itself. `Bytes` must outlive the app.
		FApp& Data(std::string_view Name, std::string_view Bytes) noexcept
		{
			GApi->def_data(Definition, Name.data(), Name.size(), Bytes.data(), Bytes.size());
			return *this;
		}
		// One language's texts, as a .po file. The build does this for i18n/*.po.
		FApp& Texts(std::string_view Lang, std::string_view Bytes) noexcept
		{
			GApi->def_texts(Definition, Lang.data(), Lang.size(), Bytes.data(), Bytes.size());
			return *this;
		}
		// Model classes (see Model.h): App.Register<FSaleOrder, FSaleOrderLine>();
		template <class... ModelType>
		FApp& Register();
	};

	namespace Detail
	{

		template <auto DefineFn>
		struct TDefineTramp
		{
			static int STRATA_CALL FunctionPointer(const st_host_api* Api, st_appdef* AppDef) noexcept
			{
				GApi = Api;
				try
				{
					FApp App(AppDef);
					DefineFn(App);
					return 1;
				}
				catch (const std::exception& Exception)
				{
					const std::string_view Reason = WordsOf(Exception);
					GApi->def_fail(AppDef, Reason.data(), Reason.size());
				}
				catch (...)
				{
					GApi->def_fail(AppDef, "unknown error", 13);
				}
				return 0;
			}
		};

		inline st_app_info MakeInfo(const char* Name, const char* Version, const char* Depends, const char* Summary,
		                            int(STRATA_CALL* Define)(const st_host_api*, st_appdef*)) noexcept
		{
			st_app_info Info{};
			Info.abi_version = STRATA_ABI_VERSION;
			Info.struct_size = sizeof(st_app_info);
			Info.layout_hash = STRATA_LAYOUT_HASH;
			Info.name = Name;
			Info.version = Version;
			Info.depends = Depends;
			Info.summary = Summary;
			Info.define = Define;
			return Info;
		}

	} // namespace Detail
	inline FModelBuilder& FModelBuilder::Check(std::string_view Name, const FDomain& MustHold, std::string_view Message)
	{
		const st_domain Raw = MustHold.Raw();
		GApi->def_constraint(Definition, ST_C_CHECK, Detail::MakePermanentName(Name), nullptr, 0, &Raw, Message.data(), Message.size());
		return *this;
	}
	inline FModelBuilder& FModelBuilder::Rule(std::string_view Key, const FLocText& Sentence, const FDomain& Domain, EPerm Perms, bool bGlobal)
	{
		const st_domain Raw = Domain.Raw();
		const std::string TextKey = std::string(Sentence.GetNamespace()) + "," + Sentence.GetKey();
		GApi->def_rule(Definition, Detail::MakePermanentName(Key), Detail::MakePermanentName(TextKey), Sentence.GetSource(), std::string_view(Sentence.GetSource()).size(), &Raw, static_cast<uint32_t>(Perms),
		               bGlobal ? uint32_t{ST_RULE_GLOBAL} : 0U);
		return *this;
	}

} // namespace Strata

// An app compiled into the host executable. `Ident` becomes its entry function.
#define STRATA_STATIC_APP(Ident, Name, Version, Depends)                                                                \
	namespace                                                                                                           \
	{                                                                                                                   \
		struct F##Ident##Made                                                                                           \
		{                                                                                                               \
			static void Define(::Strata::FApp& App) noexcept(false); /* an app may have nothing to say */               \
		};                                                                                                              \
		const st_app_info* STRATA_CALL Ident() noexcept                                                                 \
		{                                                                                                               \
			static const st_app_info Info = ::Strata::Detail::MakeInfo(                                                 \
				Name, Version, Depends, "", &::Strata::Detail::TDefineTramp<&F##Ident##Made::Define>::FunctionPointer); \
			return &Info;                                                                                               \
		}                                                                                                               \
	}                                                                                                                   \
	void F##Ident##Made::Define([[maybe_unused]] ::Strata::FApp& App) noexcept(false)

namespace Strata::Detail
{
	struct FClassInfo;
	struct FClassesOfLibrary;
	// How the next model object comes to life. A model class has no
	// constructor of its own, so its base reads this instead. Its members begin as nothing by FBirth{}, not each by itself:
	// Visual Studio 2022 takes a thread's own object as constinit only so.
	struct FBirth
	{
		st_env* Env;
		st_rs RawRecords;
		FModelBuilder* Builder; // where declarations go
		FClassInfo* DeclareFor; // set: the object is read for what this class declares
		FClassInfo* CollectFor; // set: the object is the one that names this class's fields
		bool bSet;              // unset: the next object starts out empty
	};
	extern constinit thread_local FBirth GBirth;
	extern constinit std::atomic<FClassesOfLibrary*> GClasses;
} // namespace Strata::Detail

// What the SDK keeps once for a library or a program: which host it talks to, its keys, what its model classes left, what the
// next model object is told as it is made, and what belongs to the classes of its errors (FError and those made from it). STRATA_APP() has
// it, and so has the host, for every program linked with it (Strata/Host.h). A program or library with neither that works with the SDK (a
// small tool, a second library beside an app, one with an entry function of its own) writes STRATA_KEEPS once, in one of its files,
// outside of any namespace: without it the linker misses Strata::GApi.
#define STRATA_KEEPS                                                                               \
	namespace Strata                                                                               \
	{                                                                                              \
		constinit const st_host_api* GApi = nullptr;                                               \
		namespace Detail                                                                           \
		{                                                                                          \
			constinit std::atomic<FClassesOfLibrary*> GClasses{};                                  \
			constinit thread_local FBirth GBirth{};                                                \
		}                                                                                          \
		const char* FError::what() const noexcept                                                  \
		{                                                                                          \
			try                                                                                    \
			{                                                                                      \
				return std::runtime_error::what();                                                 \
			}                                                                                      \
			catch (...) /* the library of Visual Studio does not promise that it throws nothing */ \
			{                                                                                      \
				return "";                                                                         \
			}                                                                                      \
		}                                                                                          \
		const char* FValidationError::what() const noexcept                                        \
		{                                                                                          \
			return FError::what();                                                                 \
		}                                                                                          \
		const char* FMissingError::what() const noexcept                                           \
		{                                                                                          \
			return FError::what();                                                                 \
		}                                                                                          \
		const char* FAccessError::what() const noexcept                                            \
		{                                                                                          \
			return FError::what();                                                                 \
		}                                                                                          \
		const char* FFault::what() const noexcept                                                  \
		{                                                                                          \
			return FError::what();                                                                 \
		}                                                                                          \
	}

// An app built as its own library. Name, version and dependencies come from
// app.json through the build (see cmake/StrataApp.cmake).
#define STRATA_APP()                                                                     \
	STRATA_KEEPS                                                                         \
	namespace                                                                            \
	{                                                                                    \
		struct FAppMade                                                                  \
		{                                                                                \
			static void Define(::Strata::FApp& App) noexcept(false); /* may be empty */  \
			static void DefineAll(::Strata::FApp& App);                                  \
		};                                                                               \
	}                                                                                    \
	void StrataAppFiles(::Strata::FApp& App); /* written by the build: data and i18n */  \
	void FAppMade::DefineAll(::Strata::FApp& App)                                        \
	{                                                                                    \
		Define(App);                                                                     \
		StrataAppFiles(App);                                                             \
	}                                                                                    \
	extern "C" STRATA_EXPORT const st_app_info* STRATA_CALL strata_app_entry(void);      \
	extern "C" STRATA_EXPORT const st_app_info* STRATA_CALL strata_app_entry(void)       \
	{                                                                                    \
		static const st_app_info Info = ::Strata::Detail::MakeInfo(                      \
			STRATA_APP_NAME, STRATA_APP_VERSION, STRATA_APP_DEPENDS, STRATA_APP_SUMMARY, \
			&::Strata::Detail::TDefineTramp<&FAppMade::DefineAll>::FunctionPointer);     \
		return &Info;                                                                    \
	}                                                                                    \
	void FAppMade::Define([[maybe_unused]] ::Strata::FApp& App) noexcept(false)
