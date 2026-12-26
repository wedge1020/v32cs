/* v32cs.h -- shared declarations of v32cs, the C# for Vircon32 compiler.
 *
 * v32cs reads a subset of C# ("C# for Vircon32", docs/SUBSET.md) and writes C99 for
 * v32cc --hosted. The pipeline is lex.c (tokens, the preprocessor and the cartridge
 * hints) -> parse.c (a tree per file) -> sema.c (types, names, overloads, generics by
 * instantiation, checks) -> emit.c (C). The library the language needs (System.Object,
 * System.String, List<T>, Dictionary<K,V>, the exceptions, Console, Math, and the
 * Vircon32 namespace) is C# source in lib/v32cs/ *.cs, compiled with every program, plus
 * the C run time lib/v32cs/csrt.h and csrt.c. main.c is the command line and runs v32cc
 * and v32as when asked. */
#ifndef V32CS_H
#define V32CS_H

#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>

#define V32CS_VERSION "20261226-dev"

/* ---- util.c --------------------------------------------------------------------------- */
typedef struct {
    char *s;
    int len, cap;
} Buf;

void  buf_putc(Buf *b, int c);
void  buf_puts(Buf *b, const char *s);
void  buf_printf(Buf *b, const char *fmt, ...);
char *xstrdup(const char *s);
char *xstrndup(const char *s, int n);
char *xprintf(const char *fmt, ...);
void *xcalloc(size_t n, size_t sz);
void *xrealloc(void *p, size_t sz);

typedef struct {
    void **v;
    int n, cap;
} Vec;
void vec_push(Vec *v, void *p);
void *vec_last(Vec *v);
#define VEC_EACH(vec, i) for ((i) = 0; (i) < (vec).n; (i)++)

/* A position: the file's index times LINE_FILE, plus the line. */
#define LINE_FILE 0x100000
#define MAX_FILES 256
extern const char *g_files[MAX_FILES];
extern int g_nfiles;
extern int g_nlib;                     /* files [0, g_nlib) are the library (lib/v32cs/ *.cs) */
int  add_file(const char *path);
const char *line_file(int line);
int  line_no(int line);
extern int g_errors;
extern int g_warn_error;
extern int g_warnings_off;             /* -w */
extern int g_warn_alloc;               /* -Wno-alloc clears it */
void error_at(int line, const char *fmt, ...);
void warn_at(int line, const char *fmt, ...);
void note_at(int line, const char *fmt, ...);
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noreturn))
#endif
void fatal(const char *fmt, ...);
char *read_file(const char *path, long *len);
unsigned str_hash(const char *s);

/* ---- lex.c ------------------------------------------------------------------------------ */
enum {
    TK_EOF, TK_ID, TK_KW, TK_INT, TK_FLOAT, TK_CHAR, TK_STR, TK_ISTR, TK_OP
};

#define KEYWORDS(X) \
    X(abstract) X(as) X(base) X(bool) X(break) X(byte) X(case) X(catch) X(char) X(checked) \
    X(class) X(const) X(continue) X(decimal) X(default) X(delegate) X(do) X(double) X(else) \
    X(enum) X(event) X(explicit) X(extern) X(false) X(finally) X(fixed) X(float) X(for) \
    X(foreach) X(goto) X(if) X(implicit) X(in) X(int) X(interface) X(internal) X(is) X(lock) \
    X(long) X(namespace) X(new) X(null) X(object) X(operator) X(out) X(override) X(params) \
    X(private) X(protected) X(public) X(readonly) X(ref) X(return) X(sbyte) X(sealed) X(short) \
    X(sizeof) X(stackalloc) X(static) X(string) X(struct) X(switch) X(this) X(throw) X(true) \
    X(try) X(typeof) X(uint) X(ulong) X(unchecked) X(unsafe) X(ushort) X(using) X(virtual) \
    X(void) X(volatile) X(while)

enum {
#define KWENUM(n) KW_##n,
    KEYWORDS(KWENUM)
#undef KWENUM
    KW_COUNT
};
extern const char *kw_names[];

/* operators of more than one character */
enum {
    OP_EQ = 256, OP_NE, OP_LE, OP_GE, OP_ANDAND, OP_OROR, OP_INC, OP_DEC, OP_SHL,
    OP_ADDEQ, OP_SUBEQ, OP_MULEQ, OP_DIVEQ, OP_MODEQ, OP_ANDEQ, OP_OREQ, OP_XOREQ, OP_SHLEQ,
    OP_SHREQ, OP_ARROW, OP_QQ, OP_QQEQ, OP_QDOT, OP_COLCOL, OP_SHR /* made by the parser */
};

/* a piece of an interpolated string: text (hole == NULL) or a hole */
typedef struct {
    int *text, len;             /* literal text (code points) */
    char *hole;                 /* the expression's source */
    char *align;                /* ",N" (without the comma) or NULL */
    char *format;               /* ":F2" (without the colon) or NULL */
    int line;
} IPart;

typedef struct {
    int kind;
    int kw;                     /* TK_KW */
    int op;                     /* TK_OP: a character or OP_* */
    char *text;                 /* TK_ID; number text */
    int *str, slen;             /* TK_STR, TK_CHAR (one code point): code points */
    Vec parts;                  /* TK_ISTR: IPart* */
    unsigned long long ival;    /* TK_INT */
    int isuffix;                /* TK_INT: 'u', 'l', 'U' (ul) or 0 */
    double fval;                /* TK_FLOAT */
    int fsuffix;                /* 'f', 'd', 'm' or 0 */
    int line;
    int pos;                    /* offset in its file: adjacency of > > */
    int end;
    int at_id;                  /* @identifier */
} Token;

typedef struct {
    Token *t;
    int n, cap;
} TokList;

/* cartridge hints: #title "...", #version "...", #texture NAME "file", #sound NAME "file",
 * #tone NAME "file", #tilemap NAME "file.tmx" ["Layer"] */
typedef struct {
    int kind;                   /* 't' texture, 's' sound, 'n' tone, 'm' tile map */
    char *name, *file;          /* file: as written, relative to the source's folder */
    char *path;                 /* resolved */
    int line;
    char *layer;                /* 'm': the layer asked for, or NULL: the first */
    int width, height, tile_width, tile_height;     /* 'm': read from the file */
} Hint;
extern char *g_title, *g_romversion, *g_saveid;
extern Vec g_hints;            /* Hint* */
extern Vec g_defines;          /* char*: preprocessor symbols */

void lex_file(const char *src, int file, TokList *out, int is_lib);
void lex_string(const char *src, int line, TokList *out);   /* an interpolation hole */

/* ---- syntax: types as written --------------------------------------------------------- */
typedef struct Type Type;
typedef struct Decl Decl;
typedef struct Member Member;
typedef struct Node Node;

typedef struct TypeRef TypeRef;
struct TypeRef {
    int kw;                     /* a predefined type keyword (KW_int ...), or -1 */
    Vec parts;                  /* char*: A.B.C */
    Vec args;                   /* TypeRef*: type arguments of the last part */
    Vec ranks;                  /* intptr_t: array ranks, outermost first (int[][,] = 1, 2) */
    int nullable;               /* T? */
    int is_var;                 /* var */
    int line;
    Type *resolved;             /* sema: in this copy of the tree */
};

typedef struct {
    char *name;
    TypeRef *tref;
    int mod;                    /* 0, KW_ref, KW_out, KW_in, KW_params, KW_this */
    Node *def;                  /* default value */
    int line;
    Type *ty;                   /* sema */
} Param;

/* expressions and statements */
enum {
    /* expressions */
    E_INT, E_FLOAT, E_STR, E_CHAR, E_BOOL, E_NULL, E_NAME, E_MEMBER, E_CALL, E_INDEX, E_NEW,
    E_NEWARRAY, E_ARRAYINIT, E_UNARY, E_BINARY, E_ASSIGN, E_COND, E_CAST, E_IS, E_AS, E_THIS,
    E_BASE, E_DEFAULT, E_LAMBDA, E_INTERP, E_POSTINC, E_PREINC, E_NAMEOF, E_TYPEOF, E_PREDEF,
    E_SIZEOF, E_THROW, E_CHECKED, E_PAREN, E_PAT, E_SWITCHX, E_SWARM,
    /* statements */
    S_BLOCK, S_EXPR, S_VAR, S_IF, S_WHILE, S_DO, S_FOR, S_FOREACH, S_SWITCH, S_BREAK, S_CONTINUE,
    S_RETURN, S_THROW, S_TRY, S_USING, S_GOTO, S_LABEL, S_EMPTY, S_GOTOCASE, S_CONST, S_YIELD
};

/* how sema resolved a name or member access (Node.rk) */
enum {
    R_NONE, R_LOCAL, R_FIELD, R_SFIELD, R_PROP, R_SPROP, R_METHODS, R_TYPE, R_NAMESPACE,
    R_CONST, R_ENUMVAL, R_ARRAYLEN, R_HINT, R_TONENAME, R_INDEXER
};

typedef struct Local Local;
struct Local {
    char *name;
    Type *ty;
    char *cname;
    int byref;                  /* a ref/out parameter: a pointer in C */
    int is_param;
    int line;
    int assigned;
    int captured;               /* a lambda uses it: it lives in a heap cell, cname is (*cell) */
    char *cell;
    void *owner_fn;               /* the Fn that declared it */
    int is_const;
    Node *cval;
};

/* a switch section */
typedef struct {
    Vec labels;                 /* Node*: case expressions; NULL for default */
    Vec stmts;
    int line;
} Case;

/* a catch clause */
typedef struct {
    TypeRef *tref;              /* NULL: catch everything */
    char *name;
    Node *when;
    Node *body;
    Type *ty;
    Local *var;
    int line;
} Catch;

struct Node {
    int kind;
    int line;
    int op;                     /* operator; E_ASSIGN: '=' or OP_ADDEQ...; E_UNARY: '-', '!', '~', '+', OP_INC... */
    Node *a, *b, *c, *d;
    Vec list;                   /* call arguments, statements, declarators, initializer items */
    Vec list2;                  /* switch: Case*; try: Catch*; for: iterators; lambda: Param* */
    char *name;
    TypeRef *tref;
    Vec targs;                  /* TypeRef*: explicit type arguments of a name or member */
    unsigned long long ival;
    double fval;
    int *str, slen;
    Vec parts;                  /* E_INTERP: IPart*, and in list the hole expressions */
    int flags;                  /* NF_* */
    int argmods;                /* E_CALL: unused; arguments keep their ref/out in their own flags */
    /* sema annotations */
    Type *ty;                   /* the expression's type */
    int rk;                     /* R_* */
    Local *local;
    Member *mem;                /* field, property, method chosen, constructor */
    Decl *decl;                 /* R_TYPE: the type; E_NEW: the class */
    Type *rtype;                /* R_TYPE: the type */
    Vec cands;                  /* R_METHODS: candidate methods */
    Node *recv;                 /* R_METHODS: the receiver (or NULL) */
    Type *convto;               /* an implicit conversion sema inserted (boxing, delegate) */
    Local *patvar;              /* E_IS with a declaration pattern; foreach variable; catch */
    char *argname;              /* a call's argument: its name (f(times: 2)) */
    Local *tmp;                 /* a temporary the emitter uses */
    int labelno;
    Member *lambda_fn;          /* E_LAMBDA: the function it became */
    Vec captures;
    int ival2;
};

#define NF_REF       0x0001     /* argument passed with ref */
#define NF_OUT       0x0002     /* argument passed with out */
#define NF_OUTVAR    0x0004     /* out var x */
#define NF_VERBATIM  0x0008
#define NF_CONDACC   0x0010     /* a?.b */
#define NF_STATICCTX 0x0020
#define NF_EXPRBODY  0x0040     /* lambda with an expression body */
#define NF_NOVALUE   0x0080     /* the value is not used (statement expression) */
#define NF_IMPLICIT  0x0100     /* var */
#define NF_CONSTRAINED 0x0200
#define NF_BASECALL  0x0400     /* a call through base.: not virtual */
#define NF_IN        0x0800

/* ---- declarations --------------------------------------------------------------------- */
enum { DK_CLASS, DK_STRUCT, DK_INTERFACE, DK_ENUM, DK_DELEGATE };

/* modifiers */
#define M_PUBLIC    0x0001
#define M_PRIVATE   0x0002
#define M_PROTECTED 0x0004
#define M_INTERNAL  0x0008
#define M_STATIC    0x0010
#define M_ABSTRACT  0x0020
#define M_VIRTUAL   0x0040
#define M_OVERRIDE  0x0080
#define M_SEALED    0x0100
#define M_READONLY  0x0200
#define M_CONST     0x0400
#define M_EXTERN    0x0800
#define M_NEW       0x1000
#define M_PARTIAL   0x2000
#define M_IMPLICIT  0x4000
#define M_EXPLICIT  0x8000
#define M_VOLATILE  0x10000
#define M_UNSAFE    0x20000
#define M_EVENT     0x40000
#define M_REF       0x80000

enum {
    MK_FIELD, MK_METHOD, MK_CTOR, MK_PROP, MK_INDEXER, MK_OPERATOR, MK_CONVERSION,
    MK_ENUMVAL, MK_SCTOR, MK_TYPE /* a nested type */
};

typedef struct {
    char *name;                 /* Native, Builtin, ... */
    Vec args;                   /* Node* */
    int line;
} Attr;

struct Member {
    int kind;
    char *name;                 /* operators: op_Addition ...; accessors: get_X / set_X */
    int line;
    int mods;
    TypeRef *tref;              /* field / property type; method return; conversion target */
    Vec params;                 /* Param* */
    Vec tparams;                /* char*: generic method parameters */
    Node *body;                 /* S_BLOCK, or an expression (expression body) */
    int exprbody;
    Node *init;                 /* field initializer, enum value; ctor: E_CALL of base(...)/this(...) */
    int ctor_init;              /* 0, KW_base, KW_this */
    Member *get, *set;          /* property and indexer accessors (MK_METHOD) */
    Member *prop;               /* an accessor's property */
    char *native;               /* [Native("c_name")] */
    Vec attrs;                  /* Attr* */
    Decl *nested;               /* MK_TYPE */
    /* sema */
    Decl *owner;
    Type *ty;                   /* field / property type, method return type */
    char *cname;
    int slot;                   /* virtual slot, or -1 */
    int islot;                  /* the slot in its interface (interface members) */
    Member *overrides;
    Member *backing;            /* auto-property: the field */
    int is_auto;
    int checked;                /* body checked */
    int used;
    int has_cval;
    long long cval;
    double cfval;
    int cval_str;               /* a const string: cstr */
    int *cstr, cslen;
    int cstate;                 /* const evaluation: 1 in progress, 2 done */
    Vec locals;                 /* Local*: every local of the body (sema) */
    int nlambda;
    int is_lambda;              /* a lifted lambda (static or with `this`) */
    int has_this;               /* a lifted lambda that uses this */
    Decl *lambda_owner;
    int thunk;                  /* needs a delegate thunk (static method) */
    int inst_native_value;      /* native on a primitive: self by value */
    Vec generic_insts;          /* generic method: Member* instances */
    Member *generic;            /* an instance's definition */
    Vec targs;                  /* an instance's type arguments */
    int uses_long;
};

struct Decl {
    int kind;                   /* DK_* */
    char *name;
    int line;
    int mods;
    char *ns;                   /* namespace, "" for the global one */
    Decl *outer;                /* the type it is nested in */
    Vec usings;                 /* char*: namespaces in scope (from the file and its namespaces) */
    Vec using_alias_names, using_alias_refs;
    Vec using_static;           /* TypeRef* */
    Vec tparams;                /* char* */
    Vec bases;                  /* TypeRef* */
    Vec members;                /* Member* */
    TypeRef *dret;              /* delegate: return type */
    Vec dparams;                /* delegate: Param* */
    Vec attrs;
    TypeRef *enum_base;
    /* sema */
    Vec targs;                  /* Type*: an instance's type arguments */
    Decl *generic;              /* an instance's definition */
    Vec instances;              /* a definition's instances */
    Type *type;
    char *cname;                /* C identifier stem: Ns_Name or Name_T1_T2 */
    char *fullname;             /* Ns.Name<int> for messages and ToString */
    int state;                  /* 0 new, 1 header in progress, 2 header done, 3 bodies queued */
    Type *base;                 /* class: base class (NULL for System.Object) */
    Vec ifaces;                 /* Type*: every interface it implements, inherited ones too */
    Vec fields;                 /* Member*: instance fields in layout order, inherited first */
    Vec sfields;                /* Member*: static fields */
    Vec vslots;                 /* Member*: the method in each virtual slot */
    Vec imethods;               /* interface: Member* in slot order */
    int builtin;                /* BI_* (a predefined type) */
    int is_static;
    int has_sctor;
    int uses_gc_refs;
    int emitted;
    int reachable;
    int needs_box;              /* struct: boxed somewhere */
    int depth;                  /* class: depth below Object */
    int is_exception;
    int has_finalize;
    int id;
    int lib;                    /* declared in the library */
    int nlambda;
    int open;                   /* an instance whose arguments name a method's type parameter */
    int needed;                 /* emit: the C struct and descriptor are written */
    int sdone;                  /* emit: the struct definition is written */
    Member *invoke;             /* delegate: its signature as a method */
    int ctype_value;            /* struct or delegate: held by value */
};

/* predefined types (Decl.builtin): the library's System types that are spelled by keyword */
enum {
    BI_NONE, BI_OBJECT, BI_STRING, BI_BOOL, BI_SBYTE, BI_BYTE, BI_SHORT, BI_USHORT, BI_INT, BI_UINT,
    BI_LONG, BI_ULONG, BI_CHAR, BI_FLOAT, BI_DOUBLE, BI_VOID, BI_ARRAY, BI_EXCEPTION, BI_DELEGATEBASE,
    BI_VALUETYPE, BI_ENUM, BI_TYPE, BI_COUNT
};

/* ---- semantic types --------------------------------------------------------------------- */
enum {
    TY_VOID, TY_BOOL, TY_SBYTE, TY_BYTE, TY_SHORT, TY_USHORT, TY_INT, TY_UINT, TY_LONG, TY_ULONG,
    TY_CHAR, TY_FLOAT, TY_DOUBLE, TY_NULL, TY_CLASS, TY_STRUCT, TY_IFACE, TY_ENUM, TY_DELEGATE,
    TY_ARRAY, TY_TPARAM, TY_TONE, TY_TILEMAP, TY_ERROR
};

struct Type {
    int k;
    Decl *d;                    /* class (string and object too), struct, interface, enum, delegate;
                                   the primitive's struct for the predefined types */
    Type *elem;                 /* array */
    int rank;
    char *name;                 /* type parameter */
    Type *arr[4];               /* the array types of this element type, by rank */
};

/* ---- sema.c ---------------------------------------------------------------------------- */
typedef struct {
    Vec decls;                  /* Decl*: every type, nested and instances included */
    Vec files;                  /* per file: its top-level declarations */
    Member *main;               /* the entry point */
    Decl *object, *string, *exception, *array;
    Decl *prims[BI_COUNT];
    int uses_long;
    int uses_exceptions;
    int uses_tones;
    Vec lambdas;                /* Member*: lifted lambdas */
    Vec thunks;                 /* Member*: static methods used as delegates */
} Program;

extern Program *g_prog;
extern Type *t_void, *t_bool, *t_sbyte, *t_byte, *t_short, *t_ushort, *t_int, *t_uint, *t_long,
    *t_ulong, *t_char, *t_float, *t_double, *t_null, *t_error, *t_tone, *t_tilemap;
Type *t_object(void);
Type *t_string(void);
Type *array_of(Type *elem, int rank);
const char *type_name(Type *t);
int is_ref_type(Type *t);       /* class, interface, array, string, object, null */
int is_value_struct(Type *t);   /* a user struct (not a primitive) */
int is_numeric(Type *t);
int is_integral(Type *t);
int is_float_type(Type *t);
int is_long_type(Type *t);
int is_unsigned(Type *t);
int is_string(Type *t);
int is_object(Type *t);
int type_holds_refs(Type *t);  /* a GC root candidate */
int derives_from(Decl *d, Decl *base);
int implements(Decl *d, Decl *iface);
Member *find_member(Decl *d, const char *name, int inherited);

typedef struct {
    int alloc;                  /* ALLOC_* */
    int exceptions;
    int bounds_check;
    int inline_checks;          /* -O2, -O3: the array check in the code itself, not a call of cs_ck */
    int null_checks;
    int line_markers;
    int heap_words;
    int gc_threshold;
    int kbd_port;
    const char *src_name;
} Opts;
enum { ALLOC_MALLOC, ALLOC_ARENA, ALLOC_GC };
extern Opts g_opts;

void sema_program(Program *p);

/* the context names are resolved in */
typedef struct {
    Decl *d;
    Member *m;
} Ctx;
extern Vec g_alldecls;          /* Decl*: definitions and instances, in the order they appear */
Type *resolve_type(TypeRef *tr, Ctx *cx);
Type *resolve_type_q(TypeRef *tr, Ctx *cx, int quiet);
Type *lookup_type(const char *name, Vec *targs, Ctx *cx, int quiet, int line);
int  is_namespace(const char *ns);
Type *lookup_in_ns(const char *ns, const char *name, Vec *targs, int line);
Type *lookup_nested(Type *outer, const char *name, Vec *targs, int line);
void decl_header(Decl *d);
Decl *instantiate(Decl *gen, Vec *targs, int line);
Member *inst_method(Member *gen, Vec *targs, int line);
void member_sig(Member *m);
int  same_params(Member *a, Member *b);
int  imp_cost(Type *from, Type *to);
char *ctype(Type *t);
char *mangle(Type *t);
Decl *members_decl(Type *t);
int  is_generic_def(Decl *d);
int  has_tparam(Type *t);
Attr *find_attr(Vec *attrs, const char *name);
char *attr_str(Attr *a, int i);
Type *tparam_type(const char *name, int index);
Type *subst_type(Type *t, Vec *names, Vec *types);
int  unify(Type *p, Type *a, Vec *bind);
int  is_enum(Type *t);
int  is_delegate(Type *t);
int  is_iface(Type *t);
int  is_class(Type *t);
int  is_array(Type *t);
int  is_struct_val(Type *t);
int  is_prim(Type *t);
int  int_fits(long long v, Type *t);
char *ident_c(const char *s);
void sema_finish_layout(Decl *d);

/* ---- parse.c ---------------------------------------------------------------------------- */
typedef struct {
    Vec decls;                  /* Decl*: top-level (nested ones are MK_TYPE members) */
} FileAst;
FileAst *parse_file(TokList *toks, int is_lib);
Node *parse_hole(const char *src, int line);
Node *new_node(int kind, int line);
TypeRef *new_tref(int line);
Node *clone_node(Node *n);
TypeRef *clone_tref(TypeRef *t);
Decl *clone_decl(Decl *d);
Member *clone_member(Member *m);

/* ---- emit.c ----------------------------------------------------------------------------- */
void emit_program(Program *p, FILE *out);

/* ---- scripts.c -------------------------------------------------------------------------- */
int tone_has(Hint *h, const char *name);
char *script_file(Hint *h, const char *first);
void write_build_scripts(const char *cs, Vec *sources, Vec *opts, Vec *textures, Vec *sounds,
                         const char *romxml, int debug);

#endif
