/* emit_int.h -- what emit.c (statements, methods, the program) and expr.c (expressions)
 * share. Expressions are typed as they are translated to C. */
#ifndef EMIT_INT_H
#define EMIT_INT_H
#include "v32cs.h"

typedef struct Scope Scope;
struct Scope {
    Vec locals;                 /* Local* */
    Scope *up;
};

/* what a break, continue or return leaves on its way out */
enum { J_LOOP, J_CSWITCH, J_IFSWITCH, J_TRY };
typedef struct {
    int kind;
    int brk;                    /* J_IFSWITCH: the label number a break goes to */
    char *handler;              /* J_TRY: the handler variable to pop, or NULL */
    Node *fin;                  /* J_TRY: the finally block to run on the way out */
    char *usevar;               /* J_TRY of a using: the variable to Dispose */
    Type *usetype;
    Node *sw;                   /* J_CSWITCH, J_IFSWITCH: the switch */
    int swno;                   /* its labels' number */
    char *swvar;                /* J_IFSWITCH: the subject's C */
    Type *swt;
} Jump;

typedef struct Fn Fn;
struct Fn {
    Decl *d;
    Member *m;
    Ctx cx;
    int is_static;              /* no self */
    int struct_self;            /* self is a pointer to a struct */
    Type *ret;
    Buf *out;
    int ind;
    Scope *sc;
    int ntmp;
    Vec jumps;                  /* Jump* */
    int lastline;
    Vec cnames;                 /* char*: C names of locals, unique in the function */
    Fn *parent;                 /* a lambda's enclosing function */
    int uses_this;
    char *catch_var;            /* in a catch clause: the C variable of the exception */
    Buf hoist;                  /* declarations of pattern variables, at the top */
    int nlam;
    int is_ctor;
    Vec boxnames;               /* char*: names the lambdas in this function use from it */
    Vec caps;                   /* a lambda's Local*: what it uses from the functions around it */
    int infer;                  /* a probe for the lambda's result type: nothing is kept */
    Type *infer_ret;            /* what its first return gives */
    Buf *frame;                 /* an iterator's body: its locals, which live in the iterator's
                                   object (fr->...) from one step to the next */
    int nyield;
    Type *yield_t;              /* what it yields */
    char *it_state, *it_current; /* Iterator<T>'s fields in C */
};
extern int g_probe;             /* > 0: errors and warnings are a probe's, not shown */
extern int g_probe_errs;
char *decl_local(Local *l, const char *ct, const char *init);
char *hoist_local(Local *l, const char *ct);
void box_scan(Node *body, Vec *names);

enum { XV, XL, XP, XI, XM, XT, XN, XLAM, XTONE, XMAP, XNONE };
typedef struct X {
    int k;
    Type *t;
    char *c;                    /* XV, XL: the C; XP, XI, XM: the receiver's C (NULL: static) */
    int cst;                    /* 1 an integral, bool or char constant, 2 a float, 3 a string */
    long long iv;
    double fv;
    int *sv, slen;
    int hex;                    /* an integer literal written in hex */
    Member *mem;                /* XP the property, XI the indexer */
    Type *rt;                   /* the receiver's type */
    int rbase;                  /* the receiver is base: no virtual call */
    Vec cands;                  /* XM: Member* */
    Vec targs;                  /* XM: Type*, explicit type arguments */
    Vec idx;                    /* XI: Node* index arguments */
    Node *n;                    /* XLAM: the lambda */
    char *ns;                   /* XN */
    int line;
    int allocs;                 /* a string built here, which nothing frees with --alloc=malloc */
} X;

/* emit.c */
extern Buf o_types, o_structs, o_protos, o_desc, o_data, o_funcs;
void need_decl(Decl *d);
void need_method(Member *m);
void need_desc(Decl *d);
void need_box(Type *t);
char *lit_string(const int *s, int n);
char *lit_cstr(const char *s);
Local *add_local(Fn *f, const char *name, Type *t, int line);
Local *find_local(Fn *f, const char *name, Fn **owner);
char *new_tmp(Fn *f);
char *loop_tmp(Fn *f, const char *ct, const char *init);
int  new_label(Fn *f);
void emitf(Fn *f, const char *fmt, ...);
void emit_line(Fn *f, int line);
void stmt(Fn *f, Node *n);
void block_stmts(Fn *f, Node *n);
char *boxed_const(Fn *f, const char *lname, Type *t, Node *c);
void check_returns(Node *body, Type *ret, int line, const char *name);
char *desc_ref(Decl *d);
char *new_fn_name(Decl *d);
char *ctor_new_name(Member *ctor);
Member *default_ctor(Decl *d);
char *enum_names_fn(Decl *d);
char *box_fn(Type *t);
char *unbox_fn(Type *t);
char *thunk_of(Member *m);
void emit_lambda_fn(Fn *parent, Member *lam, Buf *body);
extern int g_lambda_count;

/* expr.c */
X ex(Fn *f, Node *n, Type *want);
char *val(Fn *f, X *x);
char *cvt(Fn *f, X *x, Type *to, int line, int expl);
char *exv(Fn *f, Node *n, Type *to);
char *exb(Fn *f, Node *n);
char *pat_test(Fn *f, Node *p, const char *lname, Type *t);
Node *name_node(const char *name, int line);
void push_scope(Fn *f, Scope *s);
void pop_scope(Fn *f);
int  is_simple(const char *c);
char *call_method(Fn *f, Member *m, X *recv, Vec *args, int line, Type **rt, int nonvirt);
Member *find_member_in(Decl *d, const char *name, Vec *methods);
int  const_value(Member *m, X *out);
char *to_string_c(Fn *f, X *x, int tmp);
char *narrow(Type *t, char *c);
char *zero_value(Type *t);
char *self_c(Fn *f);
char *dispose_call(Fn *f, char *var, Type *t, int line);
char *recv_ptr(Fn *f, X *x);
char *ctor_call(Fn *f, Decl *d, Vec *argnodes, int line, char *self);
char *box_value(Fn *f, Type *t, char *c);

#endif
