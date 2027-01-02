/* Strata/Abi.h
 *
 * The complete binary contract between the Strata host and an app library.
 * Plain C only: fixed-size integers, doubles, pointers, fixed-layout structs
 * and function pointers. Nothing from the C++ standard library, no exceptions
 * and no memory ownership ever crosses this boundary, so an app can be built
 * with a different compiler (or compiler version, or build mode) than the host.
 */
#ifndef STRATA_ABI_H
#define STRATA_ABI_H

#include <stddef.h>
#include <stdint.h>

/* A size as 64 bits, and the null pointer, in the words of either language. */
#ifdef __cplusplus
#	define STRATA_SIZE64(T) (uint64_t{sizeof(T)})
#	define STRATA_NULL nullptr
#	define STRATA_FLAGS : uint32_t /* what an enum of flags is made of: C lets no enum say it */
#	define STRATA_FUNCTION(Result, Name, Given) using Name = Result(STRATA_CALL*) Given
#else
#	define STRATA_SIZE64(T) ((uint64_t)sizeof(T))
#	define STRATA_NULL 0
#	define STRATA_FLAGS
#	define STRATA_FUNCTION(Result, Name, Given) typedef Result(STRATA_CALL* Name) Given
#endif
#ifdef __cplusplus
#	include <iterator>
extern "C"
{
#endif

/* What an app library was built for, and the oldest this host still takes. A library built once, for 18 or later, works
 * with every later Strata: from the release of 18 on this file is only ever added to. A new function goes at the end of
 * st_host_api, a new field at the end of st_app_info, a new value at the end of its enum, and the version goes up by one;
 * every other struct stays as it is. The check "interface" refuses anything else. The oldest goes up only with a new major
 * release of Strata, announced a year ahead (README.md, "What stays as it is"). */
#define STRATA_ABI_VERSION 20U
#define STRATA_ABI_OLDEST 18U

#ifdef _WIN32
#	define STRATA_EXPORT __declspec(dllexport)
#	define STRATA_CALL __cdecl
#else
#	define STRATA_EXPORT __attribute__((visibility("default")))
#	define STRATA_CALL
#endif

	/* st_name: the number a text of the code goes by: equal numbers <=> equal texts. st_id: a database record's id. */
#ifdef __cplusplus
	using st_name = uint32_t;
	using st_id = int64_t;
#else
typedef uint32_t st_name;
typedef int64_t st_id;
/* What C++ knows a structure by, its name alone, C is told here. */
typedef struct st_vals st_vals;
typedef struct st_appdef st_appdef;
typedef struct st_modeldef st_modeldef;
typedef struct st_str st_str;
typedef struct st_value st_value;
typedef struct st_command st_command;
typedef struct st_blob st_blob;
typedef union st_cell st_cell;
typedef struct st_column st_column;
typedef struct st_field_slot st_field_slot;
typedef struct st_chain st_chain;
typedef struct st_model st_model;
typedef struct st_cache st_cache;
typedef struct st_env st_env;
typedef struct st_rs st_rs;
typedef struct st_call st_call;
typedef struct st_term st_term;
typedef struct st_order st_order;
typedef struct st_domain st_domain;
typedef struct st_route_request st_route_request;
typedef struct st_route_header st_route_header;
typedef struct st_route_reply st_route_reply;
typedef struct st_form_field st_form_field;
typedef struct st_declared_field st_declared_field;
typedef struct st_declared_model st_declared_model;
typedef struct st_left_out st_left_out;
typedef struct st_host_api st_host_api;
typedef struct st_app_info st_app_info;
#endif

	struct st_vals;     /* opaque: field -> value map */
	struct st_appdef;   /* opaque: an app being defined */
	struct st_modeldef; /* opaque: a model definition */

	struct st_str
	{
		const char* ptr;
		uint64_t len;
	};

	/* ---- dynamic values (used at the edges: vals, domains, name-based calls) ---- */

	enum st_type
	{
		ST_NULL = 0,
		ST_BOOL = 1,
		ST_INT = 2,
		ST_FLOAT = 3,
		ST_STR = 4,
		ST_REF = 5,
		ST_IDS = 6, /* a list of record ids; written to a to-many field it replaces the links */
		ST_PTR = 7,
		ST_IDS_ADD = 8,    /* written to a to-many field: add these links */
		ST_IDS_REMOVE = 9, /* written to a to-many field: remove these links */
		ST_DATE = 10,      /* u.i: days since 1970-01-01 */
		ST_DATETIME = 11,  /* u.i: microseconds since 1970-01-01 00:00:00 UTC */
		ST_BYTES = 12,     /* like ST_STR, but any bytes rather than text */
		ST_COMMANDS = 13,  /* written to a to-many field: a list of st_command, applied in order */
		ST_ENVREF = 14     /* in a record rule's conditions only: who the rule is read for (u.i: an st_envref) */
	};

	/* What an ST_ENVREF stands for, worked out for the environment a rule is applied in. */
	enum st_envref
	{
		ST_ENVREF_USER = 1,     /* the user's id (Odoo's user.id) */
		ST_ENVREF_PARTNER = 2,  /* the user's contact (user.partner_id.id) */
		ST_ENVREF_COMPANY = 3,  /* the company the work is done for (company_id) */
		ST_ENVREF_COMPANIES = 4 /* the companies the work may touch, a list of ids (company_ids) */
	};

	struct st_value
	{
		uint32_t type;
		uint32_t len; /* bytes for ST_STR, count for ST_IDS */
		union
		{
			int64_t i;
			double f;
			const char* s;
			const st_id* ids;
			const void* p;
		} u;
	};

	/* One change to the records of a to-many field. The numbers are Odoo's. */
	enum st_command_op
	{
		ST_CMD_CREATE = 0, /* a new record with `vals`, linked */
		ST_CMD_UPDATE = 1, /* `vals` written to record `id` */
		ST_CMD_DELETE = 2, /* record `id` deleted */
		ST_CMD_UNLINK = 3, /* record `id` taken out of the list */
		ST_CMD_LINK = 4,   /* record `id` put in the list */
		ST_CMD_CLEAR = 5,  /* the list emptied */
		ST_CMD_SET = 6     /* the list becomes `ids` */
	};
	struct st_command
	{
		uint32_t op;
		uint32_t n; /* how many `ids` */
		st_id id;
		st_vals* vals;
		const st_id* ids;
	};

	/* A method's signature, as given to method_id: 4 bits per type, the return type
 * in the lowest bits, then each argument in order (at most 15 arguments). The
 * host reads it to check and convert the arguments of a remote call. */
	enum st_sig STRATA_FLAGS
	{
		ST_SIG_NOTHING = 1,
		ST_SIG_BOOL = 2,
		ST_SIG_INT = 3,
		ST_SIG_FLOAT = 4,
		ST_SIG_TEXT = 5,
		ST_SIG_VALUE = 6, /* any st_value */
		ST_SIG_VALS = 7,  /* field values, as for create and write */
		ST_SIG_RECORDS = 8,
		ST_SIG_DOMAIN = 9 /* search conditions */
	};

	/* ---- fields and column storage ---- */

	enum st_ftype
	{
		ST_F_KEEP = 0, /* an override that keeps the existing type */
		ST_F_BOOL = 1,
		ST_F_INT = 2,
		ST_F_FLOAT = 3,
		ST_F_CHAR = 4,
		ST_F_TEXT = 5,
		ST_F_SELECTION = 6,
		ST_F_MANY2ONE = 7,
		ST_F_ONE2MANY = 8,  /* the records of another model whose link field points here */
		ST_F_MANY2MANY = 9, /* links kept in a relation table */
		ST_F_RELATED = 10,  /* in a definition only: the field takes the type of the field its path ends at */
		ST_F_DATE = 11,     /* a calendar date; its cell holds days since 1970-01-01 */
		ST_F_DATETIME = 12, /* a point in time; its cell holds microseconds since 1970-01-01 00:00:00 UTC */
		ST_F_MONETARY = 13, /* an amount of money, in the currency another field of the record names */
		ST_F_HTML = 14,
		ST_F_BINARY = 15,
		ST_F_JSON = 16,     /* a JSON document, held as its text */
		ST_F_REFERENCE = 17 /* a link to one record of any of the models it names, held as "model,id" */
	};

	enum st_fflags STRATA_FLAGS
	{
		ST_FF_INDIRECT = 1,
		ST_FF_REQUIRED = 2,
		ST_FF_READONLY = 4,
		ST_FF_STORED = 8,
		ST_FF_COMPUTED = 16,
		ST_FF_SECRET = 32 /* a password, a key or a token's hash: never sent, searched, ordered or written from outside */
	};

	/* What happens to records whose many2one points at a record being deleted. */
	enum st_ondelete
	{
		ST_OD_SET_NULL = 1, /* their link is cleared */
		ST_OD_RESTRICT = 2, /* the delete is refused */
		ST_OD_CASCADE = 3   /* they are deleted too, through their own unlink */
	};

	struct st_blob
	{
		uint32_t len;
		char data[1];
	};

	union st_cell
	{
		int64_t i;
		double f;
		const st_blob* p;
	};

	/* state: 0 = not loaded, 1 = has a value, 2 = null, 3 = hidden from this environment's
 * user (cell_get then says why, as an error).
 * Cells of to-many fields belong to the host: read them with cell_get or rel_get. */
	struct st_column
	{
		st_cell* cells;
		uint8_t* state;
	};

	struct st_field_slot
	{
		st_name name; /* 0 = empty hash slot */
		uint32_t slot;
		uint32_t type;
		uint32_t flags;
	};

	/* ---- model classes (one per model, rebuilt when the installed apps change) ---- */

	struct st_chain
	{
		void* const* fns; /* implementations, newest override first */
		uint32_t len;
		uint32_t reserved;
	};

	enum st_mflags STRATA_FLAGS
	{
		ST_MF_ABSTRACT = 1
	};

	struct st_model
	{
		st_name name;
		uint32_t index;         /* dense index within its registry */
		const st_chain* chains; /* indexed by method id */
		uint32_t nchains;
		uint32_t fmask; /* field hash table size - 1 */
		const st_field_slot* ftab;
		uint32_t nfields;
		uint32_t flags;
	};

	static inline uint32_t st_slot_hash(st_name n)
	{
		const uint32_t h = n * 2654435761U;
		return h ^ (h >> 15U);
	}

#ifndef __cplusplus
	static inline const st_field_slot* st_find_slot(const st_model* m, st_name name)
	{
		uint32_t i;
		if (!name)
		{
			return STRATA_NULL;
		}
		i = st_slot_hash(name) & m->fmask;
		for (;;)
		{
			const st_field_slot* s = &m->ftab[i];
			if (s->name == name)
			{
				return s;
			}
			if (s->name == 0)
			{
				return STRATA_NULL;
			}
			i = (i + 1) & m->fmask;
		}
	}
#else
#	include "sdk/SdkSlot.h" /* the same, as C++ writes it */
#endif

	/* ---- per-request state ---- */

	struct st_cache
	{ /* the records of one model held by one environment */
		const st_model* model;
		st_column* cols; /* by field slot */
		st_id* ids;      /* by row */
		uint32_t nrows;
		uint32_t reserved;
		/* While a compute method runs: by field slot, 1 for a field that it has not declared to depend on.
		 * Such a value is read with cell_get, which says so as an error. Null: nothing is kept back. */
		const uint8_t* undeclared;
	};

	/* The kind of an error pending on an environment (st_env.error). */
	enum st_error_kind
	{
		ST_ERROR_REFUSAL = 1, /* the input refused (an FError): a missing value, a delete rule, an app's own check */
		ST_ERROR_ACCESS = 2,  /* Odoo's AccessError (an FAccessError): the user may not do this (rights of their roles) */
		ST_ERROR_FAULT = 3,   /* a bug (an FFault): any exception that is not an FError */
		ST_ERROR_INVALID = 4, /* Odoo's ValidationError (an FValidationError): a refusal, of values that break a rule of the model */
		ST_ERROR_MISSING = 5  /* Odoo's MissingError (an FMissingError): a refusal, as the record is no longer there */
	};

	enum st_env_flags STRATA_FLAGS
	{
		ST_ENV_SU = 1 /* checks of rights and record rules are skipped: a sudo twin, or the system's environment */
	};

	/* An environment as an app sees it. Each has a twin for sudo(): the same caches,
	 * the same user, the flag set, and `main` pointing back at the plain one. Records
	 * carry the pointer they were reached through, so sudo travels with them (Odoo's env.su).
	 * The host reads who the user is and whether checks apply from its own copy, never
	 * from these fields; they are here for apps to read. */
	struct st_env
	{
		uint32_t error;          /* the st_error_kind of the pending error, 0 when none; only meaningful on `main` */
		uint32_t flags;          /* st_env_flags */
		st_id uid;               /* the user the work is done for (res.users id) */
		st_cache* const* caches; /* by model index, null until first used */
		uint32_t ncaches;
		uint32_t reserved;
		struct st_env* main; /* the environment itself, or for a sudo twin the plain one */
	};

	struct st_rs
	{ /* a recordset: rows of one model's cache */
		st_cache* cache;
		const uint32_t* rows;
		uint32_t n;
		uint32_t reserved;
	};

	struct st_call
	{ /* the frame every method implementation receives */
		st_env* env;
		st_rs self;
		const st_chain* chain;
		uint32_t pos; /* position of the running implementation in the chain; an
                     implementation advances it while it calls the next one
                     and restores it afterwards */
		uint32_t method;
	};

	/* ---- search domains ---- */

	enum st_op
	{
		ST_EQ = 1,
		ST_NE = 2,
		ST_LT = 3,
		ST_LE = 4,
		ST_GT = 5,
		ST_GE = 6,
		ST_LIKE = 7,
		ST_ILIKE = 8,
		ST_IN = 9, /* the value is an ST_IDS list */
		ST_NOT_IN = 10,
		ST_NOT_LIKE = 11,  /* the text is not in the value; a record without a value passes */
		ST_NOT_ILIKE = 12, /* the same, whatever the case of the letters */
		ST_EQ_LIKE = 13,   /* "=like": the value matches a pattern, where % is any text and _ any one character */
		ST_EQ_ILIKE = 14,  /* the same, whatever the case of the letters */
		ST_CHILD_OF = 15,  /* the record (for "id") or the one a link leads to is one of these, or below one through "parent_id" */
		ST_PARENT_OF = 16, /* ... or above one */
		ST_ANY = 17,       /* the field leads to other records, and one of them meets the next condition, which names their fields */
		ST_NOT_ANY = 18,   /* ... and none of them does; a link that leads nowhere has none */
		/* Terms that combine other conditions instead of comparing a field. They
       come before what they apply to, as Odoo writes domains. */
		ST_AND = 100,          /* the next two conditions must both hold */
		ST_OR = 101,           /* one of the next two conditions must hold */
		ST_NOT = 102,          /* the next condition must not hold */
		ST_TRUE = 103,         /* a condition every record meets */
		ST_WITH_ARCHIVED = 104 /* the same, and it also lets a search find archived records (those whose "active" is off) */
	};

	struct st_term
	{
		st_name field; /* a field name, "id", or a path through relational fields: "line_ids.price" */
		uint32_t op;
		st_value value;
	};

	struct st_order
	{
		st_name field; /* a stored field of the model, or "id" */
		uint32_t desc; /* 0: smallest first; 1: largest first */
	};

	struct st_domain
	{
		const st_term* terms; /* conditions left side by side must all hold */
		uint32_t n;
		uint32_t limit;  /* 0 = no limit */
		uint32_t offset; /* how many records to skip from the start of the result */
		uint32_t norder;
		const st_order* order; /* none: the model's own order, which is "id" unless it says otherwise */
	};

	/* What may be done to records: the operations of rights and record rules (Odoo's perm_*). */
	enum st_perm STRATA_FLAGS
	{
		ST_PERM_READ = 1,
		ST_PERM_WRITE = 2,
		ST_PERM_CREATE = 4,
		ST_PERM_UNLINK = 8,
		ST_PERM_ALL = 15
	};

	/* A record rule (Odoo's ir.rule), as an app declares it with def_rule. */
	enum st_rule_flags STRATA_FLAGS
	{
		ST_RULE_GLOBAL = 1 /* holds for every user; without it the rule holds only where a role switches it on */
	};
	/* How a role switches a rule on, with def_rule_on. */
	enum st_rule_mode
	{
		ST_RULE_ALLOW = 1, /* the role's users see the records the rule lets through (rules switched on as allow are or-ed) */
		ST_RULE_FORBID = 2 /* the role's users, and those of every role built on it, never see what the rule lets through */
	};

	/* Rules a model's records must keep. */
	enum st_constraint
	{
		ST_C_UNIQUE = 1,    /* no two records have the same values in `fields`; kept by the database */
		ST_C_CHECK = 2,     /* every record meets the conditions in `check`; kept by the database */
		ST_C_METHOD = 3,    /* the method called `name` is run when one of `fields` is written; it raises an error to refuse */
		ST_C_ONCHANGE = 4,  /* the method called `name` is run when a form changes one of `fields` */
		ST_C_CHANGED = 5,   /* the method called `name` is told, after the change, of the records on which one of `fields` changed */
		ST_C_INDEX = 6,     /* an index over `fields`, in that order, of the records meeting `check` (all when there is none): it
		                      makes finding them faster and refuses nothing. " desc" behind a field's name: from the highest down */
		ST_C_UNIQUE_KEY = 7 /* as ST_C_UNIQUE, an empty value counting as a value: two records both without one clash */
	};

	/* ---- callbacks an app can register ---- */

	/* Calls a typed implementation with dynamically typed arguments. */
	STRATA_FUNCTION(int, st_thunk, (void* fn, st_call* call, const st_value* args, uint32_t nargs, st_value* ret));

	enum st_scope
	{
		ST_SCOPE_PROCESS = 0,
		ST_SCOPE_DATABASE = 1,
		ST_SCOPE_REQUEST = 2
	};
	STRATA_FUNCTION(void*, st_service_new, (void));
	STRATA_FUNCTION(void, st_service_free, (void*));

	enum st_hook
	{
		ST_HOOK_INSTALL = 1,
		ST_HOOK_UNINSTALL = 2,
		ST_HOOK_READY = 3
	};
	STRATA_FUNCTION(void, st_hook_fn, (st_env*));
	/* Declares models and fields out of the records of a database, with def_model and the like on `made` (def_from_records). (v19) */
	STRATA_FUNCTION(void, st_declare_fn, (st_env * env, st_appdef* made));

	STRATA_FUNCTION(void, st_event_fn, (st_env*, void* user, const st_value* args, uint32_t nargs));

	/* ---- HTTP routes an app answers itself ---- */

	enum st_route_access
	{
		ST_ROUTE_USER = 1,  /* a signed-in user; the environment works for that user */
		ST_ROUTE_PUBLIC = 2 /* anyone; the environment is the public user's (base.user_public): what is published */
	};

	/* What was asked for. All texts live while the handler runs. */
	struct st_route_request
	{
		const char* method;
		uint64_t method_len;
		const char* path; /* the path, decoded, with '%', '?', '#', space, control bytes and DEL of its own as %XX, then "?" and the query string, if any */
		uint64_t path_len;
		const char* body;
		uint64_t body_len;
	};

	struct st_route_header
	{
		const char* name;
		uint64_t name_len;
		const char* value;
		uint64_t value_len;
	};

	/* What the handler answers. The host copies every text before the environment is closed. */
	struct st_route_reply
	{
		int status;
		const char* content_type;
		uint64_t content_type_len;
		const char* body;
		uint64_t body_len;
		const st_route_header* headers;
		uint32_t header_count;
	};

	STRATA_FUNCTION(void, st_route_fn, (st_env * env, const st_route_request* request, st_route_reply* reply));

	/* What a public route says of itself beyond its prefix (def_public_route). (v18) */
	enum st_public_route_flag STRATA_FLAGS
	{
		ST_ROUTE_FRONT_PAGE = 1, /* it answers "/" as well, once an administrator chose its app for that in Settings */
		ST_ROUTE_FORMS = 2       /* it takes what a browser sends of a <form>, files too */
	};

	/* What is said of a field as it is declared (declared_field). (v19) */
	enum st_declared_flag STRATA_FLAGS
	{
		ST_DF_REQUIRED = 1,
		ST_DF_READONLY = 2,
		ST_DF_STORED = 4,
		ST_DF_COMPUTED = 8,
		ST_DF_SECRET = 16,    /* only the system is ever told of such a field, unless it is a setting */
		ST_DF_INDEXED = 32,   /* a search by it alone finds its records by an index */
		ST_DF_INHERITED = 64, /* kept on a record this one delegates to */
		ST_DF_FOR_ROLES = 128 /* kept for some roles; which ones, only the system is told */
	};
	struct st_declared_field
	{
		uint32_t type;          /* st_ftype */
		uint32_t flags;         /* st_declared_flag */
		int32_t digits;         /* -1: as many as the number has */
		uint32_t size;          /* 0: any length */
		st_name linked_model;   /* 0: none */
		st_name currency_field; /* 0: none, or not there for whoever asks */
		st_str label;
		const st_str* choices; /* value and label in turn: twice nchoices texts */
		const st_str* roles;
		uint32_t nchoices;
		uint32_t nroles;
	};
	/* What is said of a model as it is declared (declared_model). (v19) */
	enum st_declared_model_flag STRATA_FLAGS
	{
		ST_DM_ABSTRACT = 1, /* it has no records of its own */
		ST_DM_PASSING = 2,  /* a wizard: its records go after a while */
		ST_DM_BY_CODE = 4,  /* its records are changed by code alone */
		ST_DM_ACCESS = 8,   /* it says who may do what */
		ST_DM_THROUGH = 16  /* who may reach a record is said by the one it belongs to */
	};
	struct st_declared_model
	{
		uint32_t flags; /* st_declared_model_flag */
		uint32_t may;   /* the st_perm whoever asks may do, by their roles alone */
		st_str label;
	};
	/* A part an app declared out of records that is not in the classes now (left_out). (v19) */
	struct st_left_out
	{
		st_str model; /* empty: all the app declares, which could not be read */
		st_str field; /* empty: the whole model */
		st_str why;
	};

	/* One field of a form that was sent (route_form). The texts live while the handler runs. (v18) */
	struct st_form_field
	{
		const char* name;
		uint64_t name_len;
		const char* value; /* the text typed, or the bytes of a file */
		uint64_t value_len;
		const char* file_name; /* null: no file. Without a folder and without control characters */
		uint64_t file_name_len;
		const char* content_type; /* what the sender says the file is, which may be anything */
		uint64_t content_type_len;
	};

	/* ---- the host's function table, handed to every app ---- */

	struct st_host_api
	{
		uint32_t abi_version;
		uint32_t struct_size;

		/* names and methods */
		st_name(STRATA_CALL* make_permanent_name)(const char* s, uint64_t len);
		st_str(STRATA_CALL* name_str)(st_name n);
		uint32_t(STRATA_CALL* method_id)(st_name name, uint64_t signature); /* signature: see st_sig; 0 = signature conflict */

		/* definitions */
		st_modeldef*(STRATA_CALL* def_model)(st_appdef* app, st_name name, int extends);
		void(STRATA_CALL* def_inherit)(st_modeldef* m, st_name parent);
		void(STRATA_CALL* def_delegate)(st_modeldef* m, st_name parent, st_name link_field);
		void(STRATA_CALL* def_attr)(st_modeldef* m, st_name key, st_value v);
		void(STRATA_CALL* def_field)(st_modeldef* m, st_name field, uint32_t type);
		void(STRATA_CALL* def_field_attr)(st_modeldef* m, st_name field, st_name key, st_value v);
		void(STRATA_CALL* def_method)(st_modeldef* m, uint32_t method, void* fn, st_thunk thunk);
		void(STRATA_CALL* def_service)(st_appdef* app, st_name name, uint32_t scope, st_service_new make, st_service_free free_);
		void(STRATA_CALL* def_hook)(st_appdef* app, uint32_t kind, st_hook_fn fn);
		void(STRATA_CALL* def_subscribe)(st_appdef* app, st_name event, st_event_fn fn, void* user);
		void(STRATA_CALL* def_fail)(st_appdef* app, const char* msg, uint64_t len);

		/* records */
		st_cache*(STRATA_CALL* env_cache)(st_env* env, st_name model);
		st_rs(STRATA_CALL* browse)(st_env* env, st_cache* cache, const st_id* ids, uint32_t n);
		int(STRATA_CALL* cell_get)(st_env* env, st_cache* cache, uint32_t row, uint32_t slot, st_value* out);
		int(STRATA_CALL* ensure_loaded)(st_env* env, st_cache* cache, uint32_t slot);
		/* Inside a method told of changes (ST_C_CHANGED): the value the field had before. */
		int(STRATA_CALL* value_before)(st_env* env, st_cache* cache, uint32_t row, uint32_t slot, st_value* out);
		/* Whether the transaction going on made the record; known only of models whose changes some method is told of. */
		int(STRATA_CALL* made_now)(st_env* env, st_cache* cache, uint32_t row);
		void*(STRATA_CALL* alloc)(st_env* env, uint64_t bytes); /* freed with the environment */

		/* vals */
		st_vals*(STRATA_CALL* vals_new)(st_env* env);
		void(STRATA_CALL* vals_set)(st_vals* v, st_name field, st_value value);
		int(STRATA_CALL* vals_get)(const st_vals* v, st_name field, st_value* out);
		uint32_t(STRATA_CALL* vals_count)(const st_vals* v);
		void(STRATA_CALL* vals_at)(const st_vals* v, uint32_t i, st_name* field, st_value* value);

		/* errors */
		void(STRATA_CALL* set_error)(st_env* env, uint32_t kind, const char* msg, uint64_t len); /* kind: st_error_kind */
		st_str(STRATA_CALL* get_error)(st_env* env);
		void(STRATA_CALL* clear_error)(st_env* env);

		/* name-based call, services, events, settings, logging */
		int(STRATA_CALL* call_dynamic)(st_env* env, st_rs self, st_name method, const st_value* args, uint32_t nargs, st_value* ret);
		void*(STRATA_CALL* service)(st_env* env, st_name name);
		void(STRATA_CALL* emit)(st_env* env, st_name event, const st_value* args, uint32_t nargs);
		int(STRATA_CALL* setting_get)(st_env* env, st_name key, st_value* out);  /* 0: refused, see get_error */
		int(STRATA_CALL* setting_set)(st_env* env, st_name key, st_value value); /* 0: refused, see get_error */
		void(STRATA_CALL* log)(int level, const char* msg, uint64_t len);

		/* the records a many2one, one2many or many2many field of one record refers to */
		st_rs(STRATA_CALL* rel_get)(st_env* env, st_cache* cache, uint32_t row, uint32_t slot);

		/* Sets one field of one record. Inside the field's compute method this
     * assigns the computed value; anywhere else it is a write of that field. */
		int(STRATA_CALL* cell_set)(st_env* env, st_cache* cache, uint32_t row, uint32_t slot, st_value value);

		/* The environment's transaction. Changes are kept only once commit succeeds. */
		int(STRATA_CALL* commit)(st_env* env);
		int(STRATA_CALL* rollback)(st_env* env);
		uint32_t(STRATA_CALL* savepoint)(st_env* env);                              /* 0 = failed */
		int(STRATA_CALL* savepoint_end)(st_env* env, uint32_t savepoint, int keep); /* keep = 0 undoes everything since */
		int(STRATA_CALL* flush)(st_env* env);                                       /* brings stored computed fields up to date */

		/* What travels with the work being done: the company, the language, whether
     * archived records show. A value pushed here holds until it is popped. */
		int(STRATA_CALL* context_get)(st_env* env, st_name key, st_value* out);  /* 1 = it has a value */
		uint32_t(STRATA_CALL* context_push)(st_env* env, const st_vals* values); /* gives what context_pop takes */
		void(STRATA_CALL* context_pop)(st_env* env, uint32_t pushed);

		void(STRATA_CALL* def_constraint)(st_modeldef* m, uint32_t kind, st_name name, const st_name* fields, uint32_t nfields, const st_domain* check,
		                                  const char* message, uint64_t len);

		/* Many records in one go: the same as create for each set of values, with the rows sent to storage together. */
		st_rs(STRATA_CALL* create_many)(st_env* env, st_rs model, st_vals* const* values, uint32_t n);
		/* Totals worked out by storage. `groupby` are field names; a date field may be
       followed by ":day", ":week", ":month", ":quarter" or ":year". `aggregates` are
       "field:sum" (or avg, min, max, count, count_distinct) or "__count". `cells`
       gets `rows` rows of (groupby values..., aggregate values...), kept by the environment. */
		int(STRATA_CALL* read_group)(st_env* env, st_rs model, const st_domain* domain, const st_name* groupby, uint32_t ngroupby, const st_name* aggregates,
		                             uint32_t naggregates, const st_value** cells, uint32_t* rows);
		/* Calls `fn` with the records a search finds, `batch` at a time in id order. Each
       batch lives in an environment of its own, inside the same transaction, that is
       let go when `fn` returns: memory stays flat however many records there are.
       When `fn` fails for one batch, what all of them changed is undone and the call fails. */
		int(STRATA_CALL* for_each_batch)(st_env* env, st_rs model, const st_domain* domain, uint32_t batch,
		                                 int(STRATA_CALL* fn)(st_env* env, st_rs records, void* user), void* user);

		/* What an app ships besides code. A data file holds records to load when the
       app is installed or upgraded ("data/sequences.xml", "data/res.partner.tag.csv"),
       in the order they are given; `bytes` must stay valid while the app is mounted. */
		void(STRATA_CALL* def_data)(st_appdef* app, const char* name, uint64_t name_len, const char* bytes, uint64_t len);
		/* One language's texts for the app, as a .po file ("fr", "fr_BE"). */
		void(STRATA_CALL* def_texts)(st_appdef* app, const char* lang, uint64_t lang_len, const char* bytes, uint64_t len);
		/* A step that runs once when a database that has the app at an older version meets this one. */
		void(STRATA_CALL* def_migration)(st_appdef* app, const char* version, uint64_t len, st_hook_fn fn);
		/* Adds to a whole-number field of one record in a single step, safe when several
       do it at once (a sequence, a counter). `before` gets the value it had. */
		int(STRATA_CALL* increment)(st_env* env, st_rs record, st_name field, int64_t by, int64_t* before);
		/* A text in the language of the work being done (the context value "lang"):
       the translation kept for (namespace, key) if its source is still `source`,
       or else `source` itself. `env` may be null: the language last set on this thread. */
		st_str(STRATA_CALL* translate)(st_env* env, const char* ns, uint64_t ns_len, const char* key, uint64_t key_len, const char* source, uint64_t source_len);

		/* The environment with checks of rights and rules skipped (on = 1) or applied (on = 0):
		   its sudo twin, or the plain one. The user stays the same (Odoo's sudo()). */
		st_env*(STRATA_CALL* env_sudo)(st_env* env, int on);
		/* 1 when the environment's user holds the role with this external id ("base.group_system"),
		   directly or through roles built on it; 0 when not, or when there is no such role. */
		int(STRATA_CALL* has_group)(st_env* env, st_name xmlid);
		/* 1 when the environment may do `perm` (one st_perm) to these records; 0 with the error set when not
		   (ST_ERROR_ACCESS when the user may not). */
		int(STRATA_CALL* check_access)(st_env* env, st_rs records, uint32_t perm);
		/* A record rule of the model, kept as the ir.rule "<app>.<key>": `sentence` is what
		   administrators read (translated under `text_key`, "Namespace,Key"), `domain` the records
		   it lets through, `perms` the st_perm it applies to, `flags` st_rule_flags. */
		void(STRATA_CALL* def_rule)(st_modeldef* m, st_name key, st_name text_key, const char* sentence, uint64_t len, const st_domain* domain, uint32_t perms,
		                            uint32_t flags);
		/* Switches the rule `key` (this app's, or "<app>.<key>") on for the role with this external id; `mode` is an st_rule_mode. */
		void(STRATA_CALL* def_rule_on)(st_modeldef* m, st_name key, st_name role_xmlid, uint32_t mode);

		/* The names of the model's fields declared with the attribute `attr` switched on (an app's own
		   attribute, or one of the framework's), of those the environment's user may see. 0: see get_error. */
		int(STRATA_CALL* fields_with)(st_env* env, st_rs model, st_name attr, const st_name** names, uint32_t* count);
		/* The ids of those of `records` that the user `uid` may do `perm` (one st_perm) to, by that user's
		   own rights and record rules, whoever the environment works for. 0: see get_error. */
		int(STRATA_CALL* user_may)(st_env* env, st_id uid, st_rs records, uint32_t perm, const st_id** ids, uint32_t* count);

		/* Registers a route of this app: `prefix` (starting with "/") covers the request paths that begin with it as
		   whole segments. Of an app's routes the first declared that covers a path answers it; a path two installed
		   apps cover is answered by neither. A user route lies under /api/ beside the server's own paths and is only
		   reached after a login; a public route lies outside /api and /open, is called before one, and works as the
		   public user. The handler must not commit: the host commits when it answers below 400, and rolls back otherwise. */
		void(STRATA_CALL* def_route)(st_appdef* app, const char* prefix, uint64_t prefix_len, uint32_t access, st_route_fn fn);

		/* SHA-256 of the bytes as 64 lower-case hexadecimal characters; the text lives until the next call on
		   this thread. A generic tool for apps that need a stable digest (never for passwords or secrets). */
		st_str(STRATA_CALL* sha256_hex)(const char* text, uint64_t len);

		/* As increment, only while the number stays at `lowest` or above, which the database decides in the step it adds in:
		   of several who take the last ones at once, nobody takes what is not there. `added` gets 1, or 0 when it would
		   have gone below (nothing is changed then, and `before` is 0). */
		int(STRATA_CALL* increment_down_to)(st_env* env, st_rs record, st_name field, int64_t by, int64_t lowest, int64_t* before, int* added);
		/* Keeps the records to this transaction until it ends: it waits for whoever has them now, and whoever else locks or
		   changes them waits for it. What the environment had read of them is read again, as they are then. For work that
		   decides from records many change at once (stock, a queue). Needs the right to change them. 0: see get_error. */
		int(STRATA_CALL* lock_records)(st_env* env, st_rs records);
		/* The records of `model` a search with `domain` finds (its order, and `limit` at most), kept to this transaction as
		   lock_records keeps them, those somebody else keeps now passed over instead of waited for: of several who take free
		   stock at once, each gets other records and none waits for another. From the start: no offset. Needs the right to
		   change them; one found that the user may read and not change refuses the whole. See get_error. */
		st_rs(STRATA_CALL* take_free)(st_env* env, st_rs model, st_domain domain);
		/* Adds to a stored decimal field of the records, `amounts[i]` to the i-th (`count` is records.n; a record twice gets
		   both), in one step of the database that takes the rows in the order of their ids: of several who add to the same
		   records at once, every amount counts and none waits for another in a circle. Kept rounded to the field's digits.
		   Needs the right to change them. 0: see get_error. */
		int(STRATA_CALL* add_to)(st_env* env, st_rs records, st_name field, const double* amounts, uint32_t count);
		/* Keeps a name (1 to 1000 bytes, no zero byte) to this transaction until it ends, on every server of the database:
		   another that keeps the same name waits until then. For what has no record yet to lock, such as "one open transfer
		   for this group". Take several in a fixed order. 0: see get_error. */
		int(STRATA_CALL* lock_key)(st_env* env, const char* key, uint64_t key_len);
		/* A number from a counter kept beside a stored whole-number field of one record, apart from every transaction: nobody
		   waits for another to take one, and one a transaction took is not given again when it is taken back (an ir.sequence
		   of the standard kind). Each number is the field's value plus `by` for every one taken before it. `what` 0 takes the
		   next number, 1 says which that would be, 2 counts from the field's value again from the commit, 3 (since 18) keeps the
		   counter to this transaction until it ends, so that nobody takes from it between a look at it and a new start. 0 and 1
		   need the right to read the record, 2 and 3 to change it. A record that somebody else changed since it was read here
		   gives none: the work is done again, as after any clash. 0: see get_error. */
		int(STRATA_CALL* number_beside)(st_env* env, st_rs record, st_name field, int64_t by, int what, int64_t* number);
		/* The records of the model a many2one, one2many or many2many field of the cache's model leads to: what an empty set
		   reaches through that field, none of them, but of that model. Null for any other field (see get_error). (v17) */
		st_cache*(STRATA_CALL* linked_cache)(st_env* env, st_cache* cache, uint32_t slot);
		/* def_route for a public route with more to say. `flags`: st_public_route_flag. `most_form_bytes`: the largest form
		   it takes, files included, 1 byte to 10 MB; 0 without ST_ROUTE_FORMS. `most_requests`: how many one sender may make
		   within `seconds` (1 to 86400) of their first, before the host refuses the next with 429 and the handler is not
		   called; both 0: no limit. Each server counts by itself. (v18) */
		void(STRATA_CALL* def_public_route)(st_appdef* app, const char* prefix, uint64_t prefix_len, uint32_t flags, uint64_t most_form_bytes,
		                                    uint32_t most_requests, uint32_t seconds, st_route_fn fn);
		/* Who sent the request a public route's handler answers: 32 hexadecimal characters, the same on every server of the
		   database for whoever comes from the same network, until the day (UTC) ends; they say nothing else of the sender.
		   Empty where that is not known, and outside such a handler. Lives as long as the environment. 0: see get_error. (v18) */
		int(STRATA_CALL* route_sender)(st_env* env, st_str* name);
		/* The fields of the form a public route's handler answers, in the order they were sent; none when it was no form. 0: see
		   get_error. (v18) */
		int(STRATA_CALL* route_form)(st_env* env, const st_form_field** fields, uint32_t* count);
		/* How a field is declared, as whoever env works for may know it. 1: answered, and *there says whether there is one for them: one
		   that is kept from them is not there, exactly as one that was never declared. 0: see get_error. The texts live as long as env. (v19) */
		int(STRATA_CALL* declared_field)(st_env* env, const char* model, uint64_t model_len, const char* field, uint64_t field_len, st_declared_field* out, int* there);
		/* The same of a model, with what they may do to its records. (v19) */
		int(STRATA_CALL* declared_model)(st_env* env, const char* model, uint64_t model_len, st_declared_model* out, int* there);
		/* Has fn asked, each time the classes of a database are made, what the app declares out of its records. It works as the
		   system, reads and saves nothing, and has a minute. `made` takes models and fields and nothing else; it and what def_model
		   gives for it are good on that thread until fn returns. A set_error or def_fail refuses all of it: the database then goes
		   on with what was declared before, or opens without it, and keeps what it holds. (v19) */
		void(STRATA_CALL* def_from_records)(st_appdef* app, st_declare_fn fn);
		/* On `made` alone: this model, or its field (0: the whole model), is declared and cannot be now, for this reason. What it
		   holds is kept, and its name; one that is not said at all counts as taken away. (v19) */
		void(STRATA_CALL* def_leave_out)(st_appdef* made, st_name model, st_name field, const char* why, uint64_t len);
		/* What the app declared out of records and is not in the classes. For the system and administrators; the texts live as
		   long as env. 0: see get_error. (v19) */
		int(STRATA_CALL* left_out)(st_env* env, const char* app, uint64_t app_len, const st_left_out** parts, uint32_t* count);
		/* def_route for a route that changes the classes of the database: the apps are asked anew what they declare out of their
		   records (def_from_records) once it has written some, and both are saved or neither. It is for POST, signed-in users and
		   administrators alone: for everybody else, and for an agent, there is no such route. What the app asks for beside that it
		   asks itself.
		   `before` works with the classes of now and writes what is to be declared. It runs more than once for one request, first as
		   a rehearsal that is taken back, so it does nothing outside the database. It has to set a status below 400, as a reply
		   begins at 404: with any other all is taken back, and its reply is the answer.
		   `after` (may be null) works in the same transaction with the new classes, whose columns are there and filled. Its reply is
		   the answer then, and 400 or more takes everything back. Without it the reply of `before` is the answer.
		   Neither may commit, take the transaction back, or work in another one. (v20) */
		void(STRATA_CALL* def_class_route)(st_appdef* app, const char* prefix, uint64_t prefix_len, st_route_fn before, st_route_fn after);
		/* Has such a route called by a background job with this path and body, for whoever env works for and in their companies: for
		   more rows than a request may fill, or for later. The job is there once the caller's transaction is saved and not otherwise,
		   and what it does is saved once. Refused to the system, to an agent and to whoever is no administrator, which is asked
		   again when it runs. 0: see get_error. (v20) */
		int(STRATA_CALL* change_classes_after)(st_env* env, const char* path, uint64_t path_len, const char* body, uint64_t body_len);
	};

	/* ---- what an app library exposes ---- */

	struct st_app_info
	{
		uint32_t abi_version;
		uint32_t struct_size;
		uint64_t layout_hash;
		const char* name;
		const char* version;
		/* Comma separated entries, each one of:
		 *   "contacts"                    an app this one depends on
		 *   "contacts 1.2"                ... at 1.2 or newer, below 2.0
		 *   "contacts 1.2 @1.4:<hex>"     ... and the build saw contacts 1.4, whose headers have that fingerprint
		 *   "after hr"                    set up after hr when hr is installed too; hr is not needed
		 *   "=<hex>"                      the fingerprint of this app's own headers
		 * Names are lowercase letters, digits and '_' ("after" is not one); versions are numbers
		 * and dots; fingerprints lowercase hexadecimal.
		 * cmake/StrataApp.cmake writes it from app.json. */
		const char* depends;
		const char* summary;
		int(STRATA_CALL* define)(const st_host_api* api, st_appdef* app); /* 1 = ok */
	};

/* Fingerprint of the struct layouts above, compared during the handshake. The highest 16 bits are the size of the
 * function table the library was built with: the host's own may be longer, the rest has to be the same. */
#define STRATA_LAYOUT_TABLE_BITS 48u
#define STRATA_LAYOUT_HASH                                                                               \
	(STRATA_SIZE64(st_value) | (STRATA_SIZE64(st_call) << 8u) | (STRATA_SIZE64(st_model) << 16u) |       \
	 (STRATA_SIZE64(st_rs) << 24u) | (STRATA_SIZE64(st_cache) << 32u) | (STRATA_SIZE64(st_env) << 40u) | \
	 (STRATA_SIZE64(st_host_api) << 48u))

/* The one symbol the host looks for in a mounted library. */
#define STRATA_ENTRY_SYMBOL "strata_app_entry"
	STRATA_FUNCTION(const st_app_info*, st_entry_fn, (void));

#ifdef __cplusplus
}
#endif
#endif
