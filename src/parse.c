/* parse.c -- recursive descent over C# tokens into Decl, Member and Node trees, and the
 * deep copies sema makes of a generic type for each instance. */
#include <stdlib.h>
#include <string.h>
#include "v32cs.h"

typedef struct {
    TokList *tl;
    int i;
    int is_lib;
    char *ns;                   /* the current namespace */
    Vec usings;                 /* char* in force */
    Vec alias_names, alias_refs;
    Vec using_static;
    Vec *out;                   /* top-level declarations */
    int nodes;
} Parser;

static Parser *P;

#define T (&P->tl->t[P->i])
#define TK(k) (&P->tl->t[P->i + (k)])

Node *new_node(int kind, int line)
{
    Node *n = xcalloc(1, sizeof *n);
    n->kind = kind;
    n->line = line;
    return n;
}

TypeRef *new_tref(int line)
{
    TypeRef *t = xcalloc(1, sizeof *t);
    t->kw = -1;
    t->line = line;
    return t;
}

static Token *peekk(int k)
{
    int j = P->i + k;
    if (j >= P->tl->n)
        j = P->tl->n - 1;
    return &P->tl->t[j];
}

static int is_op(Token *t, int op) { return t->kind == TK_OP && t->op == op; }
static int is_kw(Token *t, int kw) { return t->kind == TK_KW && t->kw == kw; }
static int is_id(Token *t, const char *s) { return t->kind == TK_ID && !strcmp(t->text, s); }
static int at_op(int op) { return is_op(T, op); }
static int at_kw(int kw) { return is_kw(T, kw); }

static void next(void)
{
    if (T->kind != TK_EOF)
        P->i++;
}

static int accept_op(int op)
{
    if (at_op(op)) {
        next();
        return 1;
    }
    return 0;
}

static int accept_kw(int kw)
{
    if (at_kw(kw)) {
        next();
        return 1;
    }
    return 0;
}

static const char *tok_desc(Token *t)
{
    static char b[64];
    switch (t->kind) {
    case TK_EOF: return "the end of the file";
    case TK_ID: snprintf(b, sizeof b, "'%s'", t->text); return b;
    case TK_KW: snprintf(b, sizeof b, "'%s'", kw_names[t->kw]); return b;
    case TK_INT: case TK_FLOAT: return "a number";
    case TK_STR: case TK_ISTR: return "a string";
    case TK_CHAR: return "a character";
    default:
        if (t->op < 256)
            snprintf(b, sizeof b, "'%c'", t->op);
        else {
            static const char *names[] = {"==", "!=", "<=", ">=", "&&", "||", "++", "--", "<<", "+=", "-=",
                                          "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>=", "=>", "??",
                                          "?\?=", "?.", "::", ">>"};
            snprintf(b, sizeof b, "'%s'", names[t->op - 256]);
        }
        return b;
    }
}

static void expect_op(int op)
{
    if (!accept_op(op)) {
        char want[8];
        if (op < 256)
            snprintf(want, sizeof want, "%c", op);
        else
            snprintf(want, sizeof want, "%s", op == OP_ARROW ? "=>" : "?");
        error_at(T->line, "expected '%s', found %s", want, tok_desc(T));
        /* skip to something sensible */
        if (op == ';')
            while (T->kind != TK_EOF && !at_op(';') && !at_op('}'))
                next();
        if (op == ';' && at_op(';'))
            next();
    }
}

static char *expect_id(void)
{
    if (T->kind == TK_ID) {
        char *s = T->text;
        next();
        return s;
    }
    error_at(T->line, "expected a name, found %s", tok_desc(T));
    if (T->kind != TK_EOF && !at_op(';') && !at_op('}') && !at_op('{'))
        next();
    return xstrdup("<error>");
}

/* ---- types -------------------------------------------------------------------------------- */
static int is_type_kw(int kw)
{
    switch (kw) {
    case KW_bool: case KW_byte: case KW_sbyte: case KW_short: case KW_ushort: case KW_int: case KW_uint:
    case KW_long: case KW_ulong: case KW_char: case KW_float: case KW_double: case KW_decimal:
    case KW_object: case KW_string: case KW_void:
        return 1;
    }
    return 0;
}

/* a type at the current token; quiet: return NULL (and restore) instead of reporting */
static TypeRef *parse_type_q(int quiet);

static int parse_targs(Vec *out, int quiet)
{
    /* at '<' */
    int save = P->i;
    next();
    for (;;) {
        TypeRef *a = parse_type_q(quiet);
        if (!a) {
            P->i = save;
            return 0;
        }
        vec_push(out, a);
        if (accept_op(','))
            continue;
        if (accept_op('>'))
            return 1;
        if (quiet) {
            P->i = save;
            return 0;
        }
        error_at(T->line, "expected '>' after the type arguments, found %s", tok_desc(T));
        return 0;
    }
}

/* set for the type after `is` or `as` (and not for the types inside it): there `T ? a : b` is a
   conditional, and `T?` a nullable type only when no operand follows the question mark */
static int after_is;

static int operand_at(Token *t)
{
    switch (t->kind) {
    case TK_ID: case TK_INT: case TK_FLOAT: case TK_STR: case TK_ISTR: case TK_CHAR:
        return 1;
    case TK_KW:
        return t->kw == KW_this || t->kw == KW_base || t->kw == KW_new || t->kw == KW_typeof ||
               t->kw == KW_default || t->kw == KW_true || t->kw == KW_false || t->kw == KW_null || t->kw == KW_throw ||
               t->kw == KW_checked || t->kw == KW_unchecked || t->kw == KW_sizeof || is_type_kw(t->kw);
    case TK_OP:
        return t->op == '(' || t->op == '!' || t->op == '~' || t->op == '-' || t->op == '+' ||
               t->op == OP_INC || t->op == OP_DEC;
    }
    return 0;
}

static TypeRef *parse_type_q(int quiet)
{
    TypeRef *t = new_tref(T->line);
    int save = P->i, cond = after_is;
    after_is = 0;
    if (T->kind == TK_KW && is_type_kw(T->kw)) {
        t->kw = T->kw;
        next();
    } else if (T->kind == TK_ID) {
        if (!T->at_id && is_id(T, "var") && !is_op(peekk(1), '.') && !is_op(peekk(1), '<'))
            t->is_var = 1;
        vec_push(&t->parts, T->text);
        next();
        if (at_op(OP_COLCOL)) {       /* global::A */
            next();
            t->parts.n = 0;
            vec_push(&t->parts, expect_id());
        }
        for (;;) {
            if (at_op('<')) {
                Vec args = {0};
                if (!parse_targs(&args, quiet)) {
                    if (quiet) {
                        P->i = save;
                        return NULL;
                    }
                    break;
                }
                t->args = args;
                if (at_op('.') && TK(1)->kind == TK_ID) {
                    /* Outer<T>.Inner: not supported; keep the last part's arguments */
                    if (!quiet)
                        error_at(T->line, "a type nested in a generic type is not supported");
                }
            }
            if (at_op('.') && TK(1)->kind == TK_ID && !t->args.n) {
                next();
                vec_push(&t->parts, T->text);
                next();
                continue;
            }
            break;
        }
    } else {
        if (!quiet)
            error_at(T->line, "expected a type, found %s", tok_desc(T));
        return NULL;
    }
    if (at_op('?') && !t->is_var && !(cond && operand_at(peekk(1)))) {
        /* T? in a type position; a?b:c is not ours: the caller checks what follows */
        Token *n1 = peekk(1);
        if (!(n1->kind == TK_ID || n1->kind == TK_INT || n1->kind == TK_STR || is_op(n1, '(') ||
              (n1->kind == TK_KW && !is_type_kw(n1->kw))) || !quiet) {
            t->nullable = 1;
            next();
        }
    }
    while (at_op('[') && (is_op(TK(1), ']') || is_op(TK(1), ','))) {
        int rank = 1;
        next();
        while (accept_op(','))
            rank++;
        if (!accept_op(']')) {
            if (quiet) {
                P->i = save;
                return NULL;
            }
            error_at(T->line, "expected ']'");
        }
        vec_push(&t->ranks, (void *)(intptr_t)rank);
    }
    return t;
}

static TypeRef *parse_type(void)
{
    TypeRef *t = parse_type_q(0);
    return t ? t : new_tref(T->line);
}

/* the type after `is` or `as` */
static TypeRef *parse_type_after_is(void)
{
    after_is = 1;
    return parse_type();
}

/* ---- expressions -------------------------------------------------------------------------- */
static Node *expr(void);
static void skip_statement(void);
static Node *stmt(void);
static Node *block(void);
static Node *unary(void);
static Node *non_assign(void);

static Node *parse_args(Node *call, int close)
{
    /* after ( or [ */
    if (accept_op(close))
        return call;
    for (;;) {
        Node *a;
        int fl = 0;
        char *argname = NULL;
        if (T->kind == TK_ID && is_op(TK(1), ':') && !is_op(TK(2), ':')) {
            argname = T->text;
            next();
            next();
        }
        if (accept_kw(KW_ref))
            fl = NF_REF;
        else if (accept_kw(KW_out))
            fl = NF_OUT;
        else if (accept_kw(KW_in))
            fl = NF_IN;
        if (fl == NF_OUT && (at_kw(KW_int) || is_id(T, "var") || T->kind == TK_KW) &&
            (TK(1)->kind == TK_ID || is_op(TK(1), '<') || is_op(TK(1), '['))) {
            /* out var x / out int x */
            int line = T->line;
            TypeRef *t = parse_type();
            a = new_node(E_NAME, line);
            a->name = expect_id();
            a->tref = t;
            fl |= NF_OUTVAR;
        } else if (fl == NF_OUT && T->kind == TK_ID && TK(1)->kind == TK_ID) {
            int line = T->line;
            TypeRef *t = parse_type();
            a = new_node(E_NAME, line);
            a->name = expect_id();
            a->tref = t;
            fl |= NF_OUTVAR;
        } else
            a = expr();
        a->flags |= fl;
        a->argname = argname;
        vec_push(&call->list, a);
        if (accept_op(','))
            continue;
        if (!accept_op(close))
            error_at(T->line, "expected ',' or '%c' in the arguments, found %s", close, tok_desc(T));
        return call;
    }
}

/* is the '<' at the current token the start of type arguments? (C#'s disambiguation rule) */
static int targs_follow(Vec *out)
{
    int save = P->i;
    Vec args = {0};
    Token *n;
    if (!parse_targs(&args, 1))
        return 0;
    n = T;
    if (n->kind == TK_OP && strchr("()]}:;,.?[|^&", n->op) && n->op < 256)
        goto yes;
    if (n->kind == TK_OP && (n->op == OP_EQ || n->op == OP_NE || n->op == OP_ANDAND || n->op == OP_OROR ||
                             n->op == OP_QDOT || n->op == OP_QQ))
        goto yes;
    if (n->kind == TK_OP && n->op == '>')
        goto yes;
    P->i = save;
    return 0;
yes:
    *out = args;
    return 1;
}

static Node *array_init(void)
{
    /* at { */
    Node *n = new_node(E_ARRAYINIT, T->line);
    next();
    while (!at_op('}') && T->kind != TK_EOF) {
        if (at_op('{'))
            vec_push(&n->list, array_init());
        else
            vec_push(&n->list, expr());
        if (!accept_op(','))
            break;
    }
    expect_op('}');
    return n;
}

/* object and collection initializers: new T { X = 1, Y = 2 } / new List<int> { 1, 2 } */
static void obj_init(Node *n)
{
    Node *init = new_node(E_ARRAYINIT, T->line);
    next();
    while (!at_op('}') && T->kind != TK_EOF) {
        if (T->kind == TK_ID && is_op(TK(1), '=')) {
            Node *as = new_node(E_ASSIGN, T->line);
            as->op = '=';
            as->a = new_node(E_NAME, T->line);
            as->a->name = T->text;
            next();
            next();
            as->b = at_op('{') ? array_init() : expr();
            vec_push(&init->list, as);
        } else if (at_op('{')) {
            vec_push(&init->list, array_init());   /* { k, v } for Add(k, v) */
        } else if (at_op('[')) {
            Node *as = new_node(E_ASSIGN, T->line), *ix = new_node(E_INDEX, T->line);
            next();
            parse_args(ix, ']');
            expect_op('=');
            as->op = '=';
            as->a = ix;
            as->b = expr();
            vec_push(&init->list, as);
        } else
            vec_push(&init->list, expr());
        if (!accept_op(','))
            break;
    }
    expect_op('}');
    n->c = init;
}

static Node *interp_node(Token *t)
{
    Node *n = new_node(E_INTERP, t->line);
    int i;
    n->parts = t->parts;
    for (i = 0; i < t->parts.n; i++) {
        IPart *p = t->parts.v[i];
        if (p->hole)
            vec_push(&n->list, parse_hole(p->hole, p->line ? p->line : t->line));
        else
            vec_push(&n->list, NULL);
    }
    return n;
}

static int lambda_ahead(void)
{
    /* ( ... ) => */
    int depth = 0, j = P->i;
    for (;; j++) {
        Token *t = &P->tl->t[j];
        if (t->kind == TK_EOF)
            return 0;
        if (t->kind == TK_OP && t->op == '(')
            depth++;
        else if (t->kind == TK_OP && t->op == ')') {
            if (--depth == 0)
                return is_op(&P->tl->t[j + 1], OP_ARROW);
        } else if (t->kind == TK_OP && (t->op == ';' || t->op == '{' || t->op == '}'))
            return 0;
    }
}

static Node *lambda(void)
{
    Node *n = new_node(E_LAMBDA, T->line);
    if (T->kind == TK_ID) {
        Param *p = xcalloc(1, sizeof *p);
        p->name = T->text;
        p->line = T->line;
        vec_push(&n->list2, p);
        next();
    } else {
        expect_op('(');
        while (!at_op(')') && T->kind != TK_EOF) {
            Param *p = xcalloc(1, sizeof *p);
            p->line = T->line;
            if (accept_kw(KW_ref))
                p->mod = KW_ref;
            else if (accept_kw(KW_out))
                p->mod = KW_out;
            if (T->kind == TK_ID && (is_op(TK(1), ',') || is_op(TK(1), ')')))
                p->name = expect_id();
            else {
                p->tref = parse_type();
                p->name = expect_id();
            }
            vec_push(&n->list2, p);
            if (!accept_op(','))
                break;
        }
        expect_op(')');
    }
    expect_op(OP_ARROW);
    if (at_op('{'))
        n->a = block();
    else {
        n->a = expr();
        n->flags |= NF_EXPRBODY;
    }
    return n;
}

static int cast_follows(void)
{
    /* after a parenthesized type: does an operand follow? */
    Token *t = T;
    switch (t->kind) {
    case TK_ID: case TK_INT: case TK_FLOAT: case TK_STR: case TK_ISTR: case TK_CHAR:
        return 1;
    case TK_KW:
        return t->kw == KW_this || t->kw == KW_base || t->kw == KW_new || t->kw == KW_typeof ||
               t->kw == KW_default || t->kw == KW_true || t->kw == KW_false || t->kw == KW_null ||
               t->kw == KW_checked || t->kw == KW_unchecked || t->kw == KW_sizeof || is_type_kw(t->kw);
    case TK_OP:
        return t->op == '(' || t->op == '!' || t->op == '~';
    }
    return 0;
}

static Node *primary(void)
{
    Node *n = NULL;
    Token *t = T;
    int line = t->line;
    switch (t->kind) {
    case TK_INT:
        n = new_node(E_INT, line);
        n->ival = t->ival;
        n->op = t->isuffix;
        next();
        break;
    case TK_FLOAT:
        n = new_node(E_FLOAT, line);
        n->fval = t->fval;
        n->op = t->fsuffix;
        if (t->fsuffix == 'm')
            error_at(line, "decimal is not supported (use float or double)");
        next();
        break;
    case TK_STR:
        n = new_node(E_STR, line);
        n->str = t->str;
        n->slen = t->slen;
        next();
        /* adjacent literals are not C#, but "a" + "b" folds in sema */
        break;
    case TK_ISTR:
        n = interp_node(t);
        next();
        break;
    case TK_CHAR:
        n = new_node(E_CHAR, line);
        n->ival = t->ival;
        next();
        break;
    case TK_ID:
        if (is_op(TK(1), OP_ARROW))
            return lambda();
        if (is_id(t, "from") && TK(1)->kind == TK_ID && TK(2)->kind == TK_KW && TK(2)->kw == KW_in) {
            error_at(line, "query expressions (LINQ) are not supported: use a loop, or List's Find, FindAll, ConvertAll and Sort");
            skip_statement();
            return new_node(E_NULL, line);
        }
        if (is_id(t, "nameof") && is_op(TK(1), '(')) {
            n = new_node(E_NAMEOF, line);
            next();
            next();
            n->a = expr();
            expect_op(')');
            break;
        }
        n = new_node(E_NAME, line);
        n->name = t->text;
        next();
        if (at_op('<')) {
            Vec args = {0};
            if (targs_follow(&args))
                n->targs = args;
        }
        break;
    case TK_KW:
        switch (t->kw) {
        case KW_true: case KW_false:
            n = new_node(E_BOOL, line);
            n->ival = t->kw == KW_true;
            next();
            break;
        case KW_null:
            n = new_node(E_NULL, line);
            next();
            break;
        case KW_this:
            n = new_node(E_THIS, line);
            next();
            break;
        case KW_base:
            n = new_node(E_BASE, line);
            next();
            break;
        case KW_default:
            n = new_node(E_DEFAULT, line);
            next();
            if (accept_op('(')) {
                n->tref = parse_type();
                expect_op(')');
            }
            break;
        case KW_typeof:
            n = new_node(E_TYPEOF, line);
            next();
            expect_op('(');
            n->tref = parse_type();
            expect_op(')');
            break;
        case KW_sizeof:
            n = new_node(E_SIZEOF, line);
            next();
            expect_op('(');
            n->tref = parse_type();
            expect_op(')');
            break;
        case KW_checked: case KW_unchecked:
            n = new_node(E_CHECKED, line);
            n->op = t->kw;
            next();
            expect_op('(');
            n->a = expr();
            expect_op(')');
            break;
        case KW_delegate:
            error_at(line, "anonymous methods (delegate { }) are not supported: use a lambda (x => ...)");
            next();
            n = new_node(E_NULL, line);
            break;
        case KW_new:
            next();
            if (at_op('[')) {
                /* new[] { ... } */
                n = new_node(E_NEWARRAY, line);
                next();
                expect_op(']');
                if (!at_op('{'))
                    error_at(T->line, "new[] needs an initializer: new[] { 1, 2 }");
                else
                    n->c = array_init();
                break;
            }
            if (at_op('{')) {
                error_at(line, "anonymous types (new { ... }) are not supported");
                n = array_init();
                break;
            }
            {
                TypeRef *ty = new_tref(T->line);
                /* the type without its array part: new int[n][] */
                if (T->kind == TK_KW && is_type_kw(T->kw)) {
                    ty->kw = T->kw;
                    next();
                } else {
                    vec_push(&ty->parts, expect_id());
                    for (;;) {
                        if (at_op('<')) {
                            Vec a = {0};
                            parse_targs(&a, 0);
                            ty->args = a;
                        }
                        if (at_op('.') && TK(1)->kind == TK_ID && !ty->args.n) {
                            next();
                            vec_push(&ty->parts, T->text);
                            next();
                            continue;
                        }
                        break;
                    }
                }
                if (at_op('?'))
                    next();
                if (at_op('[')) {
                    n = new_node(E_NEWARRAY, line);
                    n->tref = ty;
                    next();
                    if (at_op(']') || at_op(',')) {
                        int rank = 1;
                        while (accept_op(','))
                            rank++;
                        expect_op(']');
                        vec_push(&ty->ranks, (void *)(intptr_t)rank);
                    } else {
                        do
                            vec_push(&n->list, expr());
                        while (accept_op(','));
                        expect_op(']');
                        n->ival = n->list.n;      /* the rank of the outer array */
                    }
                    /* trailing [] [,]: element is itself an array */
                    while (at_op('[') && (is_op(TK(1), ']') || is_op(TK(1), ','))) {
                        int rank = 1;
                        next();
                        while (accept_op(','))
                            rank++;
                        expect_op(']');
                        vec_push(&ty->ranks, (void *)(intptr_t)rank);
                    }
                    if (at_op('{'))
                        n->c = array_init();
                    if (!n->list.n && !n->c)
                        error_at(line, "an array needs a size or an initializer");
                } else {
                    n = new_node(E_NEW, line);
                    n->tref = ty;
                    if (accept_op('('))
                        parse_args(n, ')');
                    if (at_op('{'))
                        obj_init(n);
                    else if (!n->list.n && !is_op(&P->tl->t[P->i - 1], ')'))
                        error_at(T->line, "expected '(' after new %s", ty->parts.n ? (char *)ty->parts.v[0] : "type");
                }
            }
            break;
        default:
            if (is_type_kw(t->kw)) {
                n = new_node(E_PREDEF, line);
                n->tref = new_tref(line);
                n->tref->kw = t->kw;
                next();
                break;
            }
            error_at(line, "unexpected %s in an expression", tok_desc(t));
            next();
            n = new_node(E_NULL, line);
        }
        break;
    case TK_OP:
        if (t->op == '(') {
            if (lambda_ahead())
                return lambda();
            /* a cast? */
            {
                int save = P->i;
                TypeRef *ty;
                next();
                ty = parse_type_q(1);
                if (ty && at_op(')')) {
                    next();
                    if ((ty->kw >= 0 && !at_op('.')) ||
                        (ty->ranks.n || ty->args.n || ty->nullable ? cast_follows() : cast_follows())) {
                        if (ty->kw >= 0 || cast_follows()) {
                            n = new_node(E_CAST, line);
                            n->tref = ty;
                            n->a = unary();
                            return n;
                        }
                    }
                }
                P->i = save;
            }
            next();
            n = new_node(E_PAREN, line);
            n->a = expr();
            if (at_op(',')) {
                int depth = 0;
                error_at(line, "tuples are not supported: use a struct, or out parameters");
                while (T->kind != TK_EOF && !(depth == 0 && at_op(')'))) {
                    if (at_op('(')) depth++;
                    else if (at_op(')')) depth--;
                    next();
                }
            }
            expect_op(')');
            break;
        }
        /* fallthrough */
    default:
        error_at(line, "unexpected %s in an expression", tok_desc(t));
        if (T->kind != TK_EOF && !at_op(';') && !at_op('}'))
            next();
        return new_node(E_NULL, line);
    }
    /* postfix */
    for (;;) {
        line = T->line;
        if (at_op('.') || at_op(OP_QDOT)) {
            Node *m = new_node(E_MEMBER, line);
            if (at_op(OP_QDOT))
                m->flags |= NF_CONDACC;
            next();
            m->a = n;
            if (T->kind == TK_KW && is_type_kw(T->kw)) {
                m->name = xstrdup(kw_names[T->kw]);
                next();
            } else
                m->name = expect_id();
            if (at_op('<')) {
                Vec args = {0};
                if (targs_follow(&args))
                    m->targs = args;
            }
            n = m;
        } else if (at_op('(')) {
            Node *c = new_node(E_CALL, line);
            next();
            c->a = n;
            parse_args(c, ')');
            n = c;
        } else if (at_op('[') || (at_op('?') && is_op(TK(1), '[') && 0)) {
            Node *c = new_node(E_INDEX, line);
            next();
            c->a = n;
            parse_args(c, ']');
            n = c;
        } else if (at_op(OP_INC) || at_op(OP_DEC)) {
            Node *c = new_node(E_POSTINC, line);
            c->op = T->op;
            next();
            c->a = n;
            n = c;
        } else if (at_op('!') && !is_op(TK(1), '=') && 0) {
            next();                 /* null-forgiving x! */
        } else
            break;
    }
    return n;
}

static Node *unary(void)
{
    int line = T->line;
    if (at_op('-') || at_op('+') || at_op('!') || at_op('~')) {
        Node *n = new_node(E_UNARY, line);
        n->op = T->op;
        next();
        n->a = unary();
        return n;
    }
    if (at_op(OP_INC) || at_op(OP_DEC)) {
        Node *n = new_node(E_PREINC, line);
        n->op = T->op;
        next();
        n->a = unary();
        return n;
    }
    if (at_kw(KW_throw)) {
        Node *n = new_node(E_THROW, line);
        next();
        n->a = non_assign();
        return n;
    }
    return primary();
}

static int binprec(Token *t, int *op)
{
    if (t->kind != TK_OP) {
        if (t->kind == TK_KW && (t->kw == KW_is || t->kw == KW_as)) {
            *op = t->kw == KW_is ? 1000 : 1001;
            return 7;
        }
        return -1;
    }
    *op = t->op;
    switch (t->op) {
    case OP_QQ: return 1;
    case OP_OROR: return 2;
    case OP_ANDAND: return 3;
    case '|': return 4;
    case '^': return 5;
    case '&': return 6;
    case OP_EQ: case OP_NE: return 7 - 0 + 0 == 7 ? 65 : 65;  /* equality: below relational */
    case '<': case '>': case OP_LE: case OP_GE: return 7;
    case OP_SHL: return 8;
    case '+': case '-': return 9;
    case '*': case '/': case '%': return 10;
    }
    return -1;
}

static int prec_of(Token *t, int *op)
{
    int p = binprec(t, op);
    /* `>` `>` adjacent is >> ; `>` `>=` adjacent is >>= (an assignment, not here) */
    if (p == 7 && *op == '>' && is_op(TK(1), '>') && TK(1)->pos == t->end) {
        *op = OP_SHR;
        return 8;
    }
    if (p == 65)
        return 6 + 1;           /* placeholder, fixed below */
    return p;
}

/* precedence levels: ?? 1, || 2, && 3, | 4, ^ 5, & 6, == != 7, relational/is/as 8, shift 9,
 * additive 10, multiplicative 11 */
static int level(Token *t, int *op)
{
    int p = binprec(t, op);
    if (p < 0)
        return -1;
    if (t->kind == TK_OP && *op == '>' && is_op(TK(1), '>') && TK(1)->pos == t->end) {
        if (is_op(TK(1), '>') && 1) {
            *op = OP_SHR;
            return 9;
        }
    }
    if (t->kind == TK_OP && (t->op == OP_EQ || t->op == OP_NE))
        return 7;
    if (p == 7)
        return 8;
    if (p >= 8)
        return p + 1;
    (void)prec_of;
    return p;
}

/* patterns: or, and, not, ( ), null, _, var x, < > <= >= constant, a constant, Type [x].
   E_PAT.op: 'c' constant (b), 't' type (tref, name), 'q' a type or a constant (tref and b: sema
   decides), 'n' null, '_' anything, 'v' var x, 'r' relational (ival the operator, b), '&' '|' (a, b),
   '!' (a). A switch arm's when goes in c. */
static Node *pat_or(void);
static Node *pattern_after_is1(Node *lhs, int line);

static int at_relop(void)
{
    return at_op('<') || at_op('>') || at_op(OP_LE) || at_op(OP_GE);
}

static Node *pat_prim(void)
{
    int line = T->line;
    Node *p = new_node(E_PAT, line);
    if (at_op('(')) {
        Node *in;
        next();
        in = pat_or();
        expect_op(')');
        return in;
    }
    if (at_kw(KW_null)) {
        next();
        p->op = 'n';
        return p;
    }
    if (is_id(T, "_") && TK(1)->kind != TK_ID) {
        next();
        p->op = '_';
        return p;
    }
    if (is_id(T, "var") && TK(1)->kind == TK_ID) {
        next();
        p->op = 'v';
        p->name = expect_id();
        return p;
    }
    if (at_relop()) {
        p->op = 'r';
        p->ival = T->op;
        next();
        p->b = unary();
        return p;
    }
    if (T->kind == TK_INT || T->kind == TK_FLOAT || T->kind == TK_STR || T->kind == TK_CHAR || at_op('-') ||
        at_kw(KW_true) || at_kw(KW_false)) {
        p->op = 'c';
        p->b = unary();
        return p;
    }
    if (T->kind == TK_ID || (T->kind == TK_KW && is_type_kw(T->kw))) {
        int save = P->i;
        TypeRef *tr = parse_type_q(1);
        if (tr && T->kind == TK_ID && !is_id(T, "when") && !is_id(T, "and") && !is_id(T, "or")) {
            p->op = 't';
            p->tref = tr;
            p->name = T->text;
            next();
            return p;
        }
        if (tr && (tr->kw >= 0 || tr->args.n || tr->ranks.n || tr->nullable)) {
            p->op = 't';
            p->tref = tr;
            return p;
        }
        /* a type or a constant (Color.Red): sema decides */
        P->i = save;
        p->op = 'q';
        p->tref = tr;
        if (T->kind == TK_ID && is_op(TK(1), OP_ARROW)) {       /* Name => value: an arm, not a lambda */
            p->b = new_node(E_NAME, T->line);
            p->b->name = T->text;
            next();
        } else
            p->b = unary();
        return p;
    }
    error_at(line, "expected a pattern, found %s", tok_desc(T));
    next();
    p->op = '_';
    return p;
}

static Node *pat_not(void)
{
    if (is_id(T, "not") && TK(1)->kind != TK_OP) {
        Node *p = new_node(E_PAT, T->line);
        next();
        p->op = '!';
        p->a = pat_not();
        return p;
    }
    if (is_id(T, "not") && (at_op('(') || is_op(TK(1), '(') || is_op(TK(1), '<') || is_op(TK(1), '>') ||
                            is_op(TK(1), OP_LE) || is_op(TK(1), OP_GE) || is_op(TK(1), '-'))) {
        Node *p = new_node(E_PAT, T->line);
        next();
        p->op = '!';
        p->a = pat_not();
        return p;
    }
    return pat_prim();
}

static Node *pat_and(void)
{
    Node *l = pat_not();
    while (is_id(T, "and")) {
        Node *p = new_node(E_PAT, T->line);
        next();
        p->op = '&';
        p->a = l;
        p->b = pat_not();
        l = p;
    }
    return l;
}

static Node *pat_or(void)
{
    Node *l = pat_and();
    while (is_id(T, "or")) {
        Node *p = new_node(E_PAT, T->line);
        next();
        p->op = '|';
        p->a = l;
        p->b = pat_and();
        l = p;
    }
    return l;
}

/* a pattern that began as an expression (a case label): and, or go on from it */
static Node *pat_more(Node *e)
{
    Node *l = e;
    if (!is_id(T, "and") && !is_id(T, "or"))
        return e;
    if (l->kind != E_PAT) {
        Node *c = new_node(E_PAT, e->line);
        c->op = 'c';
        c->b = e;
        l = c;
    }
    while (is_id(T, "and") || is_id(T, "or")) {
        Node *p = new_node(E_PAT, T->line);
        p->op = is_id(T, "and") ? '&' : '|';
        next();
        p->a = l;
        p->b = p->op == '&' ? pat_not() : pat_and();
        l = p;
    }
    return l;
}

/* x switch { pattern [when cond] => value, ... } */
static Node *switch_expr(Node *subj)
{
    Node *n = new_node(E_SWITCHX, T->line);
    n->a = subj;
    next();                     /* switch */
    expect_op('{');
    while (!at_op('}') && T->kind != TK_EOF) {
        Node *arm = new_node(E_SWARM, T->line);
        arm->a = pat_or();
        if (is_id(T, "when")) {
            next();
            arm->b = expr();
        }
        expect_op(OP_ARROW);
        arm->c = expr();
        vec_push(&n->list, arm);
        if (!accept_op(','))
            break;
    }
    expect_op('}');
    return n;
}

static Node *pattern_after_is(Node *lhs, int line)
{
    if (at_relop() || is_id(T, "var") || at_op('(') || (is_id(T, "not") && !is_kw(TK(1), KW_null)) ||
        (is_id(T, "_") && TK(1)->kind != TK_ID)) {
        Node *n = new_node(E_IS, line);
        n->a = lhs;
        n->d = pat_or();
        return n;
    }
    {
        int save = P->i;
        Node *n = pattern_after_is1(lhs, line);
        if (is_id(T, "and") || is_id(T, "or")) {
            /* a longer pattern: parse it again as one */
            P->i = save;
            n = new_node(E_IS, line);
            n->a = lhs;
            n->d = pat_or();
        }
        return n;
    }
}

static Node *pattern_after_is1(Node *lhs, int line)
{
    Node *n = new_node(E_IS, line);
    n->a = lhs;
    if (is_id(T, "not") && (is_kw(TK(1), KW_null))) {
        next();
        next();
        n->op = '!';
        n->b = new_node(E_NULL, line);
        return n;
    }
    if (at_kw(KW_null)) {
        next();
        n->b = new_node(E_NULL, line);
        return n;
    }
    if (T->kind == TK_INT || T->kind == TK_STR || T->kind == TK_CHAR || at_op('-') || at_kw(KW_true) ||
        at_kw(KW_false)) {
        n->b = unary();             /* a constant pattern */
        return n;
    }
    {
        int from = P->i, to;
        n->tref = parse_type_after_is();
        if (T->kind == TK_ID && !is_id(T, "when") && !is_id(T, "and") && !is_id(T, "or")) {
            n->name = T->text;
            next();
        } else if (n->tref && n->tref->kw < 0 && !n->tref->args.n && !n->tref->ranks.n && !n->tref->nullable) {
            /* Dir.Up, or a const: a constant when there is no such type (is_x) */
            Node *e = NULL;
            to = P->i;
            P->i = from;
            while (P->i < to) {
                if (T->kind == TK_ID) {
                    Node *m = new_node(e ? E_MEMBER : E_NAME, line);
                    m->name = T->text;
                    m->a = e;
                    e = m;
                } else if (!at_op('.'))
                    break;
                next();
            }
            if (P->i == to && e)
                vec_push(&n->list, e);
            P->i = to;
        }
    }
    return n;
}

static Node *binary(int minlev)
{
    Node *lhs = unary();
    while (at_kw(KW_switch) && is_op(TK(1), '{'))
        lhs = switch_expr(lhs);
    for (;;) {
        int op, lev = level(T, &op), line = T->line;
        Node *n;
        if (lev < 0 || lev < minlev)
            return lhs;
        /* a > that is part of >>= is an assignment: stop */
        if (op == OP_SHR && is_op(TK(1), '>') && is_op(TK(2), '='))
            return lhs;
        if (op == OP_SHR && TK(1)->kind == TK_OP && TK(1)->op == OP_GE && TK(1)->pos == T->end)
            return lhs;
        next();
        if (op == OP_SHR)
            next();
        if (op == 1000) {
            lhs = pattern_after_is(lhs, line);
            continue;
        }
        if (op == 1001) {
            n = new_node(E_AS, line);
            n->a = lhs;
            n->tref = parse_type_after_is();
            lhs = n;
            continue;
        }
        n = new_node(E_BINARY, line);
        n->op = op;
        n->a = lhs;
        /* ?? is right associative */
        n->b = binary(op == OP_QQ ? lev : lev + 1);
        lhs = n;
    }
}

static Node *non_assign(void)
{
    Node *c = binary(1);
    if (at_op('?')) {
        Node *n = new_node(E_COND, T->line);
        next();
        n->a = c;
        n->b = expr();
        expect_op(':');
        n->c = expr();
        return n;
    }
    return c;
}

static Node *expr(void)
{
    Node *lhs;
    int op;
    lhs = non_assign();
    op = T->kind == TK_OP ? T->op : 0;
    /* >>= arrives as > >= or > > = */
    if (op == '>' && TK(1)->kind == TK_OP && TK(1)->op == OP_GE && TK(1)->pos == T->end) {
        next();
        op = OP_SHREQ;
    }
    if (op == '=' || op == OP_ADDEQ || op == OP_SUBEQ || op == OP_MULEQ || op == OP_DIVEQ || op == OP_MODEQ ||
        op == OP_ANDEQ || op == OP_OREQ || op == OP_XOREQ || op == OP_SHLEQ || op == OP_SHREQ || op == OP_QQEQ) {
        Node *n = new_node(E_ASSIGN, T->line);
        next();
        n->op = op;
        n->a = lhs;
        if (op == '=' && accept_kw(KW_ref))
            n->flags |= NF_REF;
        n->b = expr();
        return n;
    }
    return lhs;
}

Node *parse_hole(const char *src, int line)
{
    Parser *save = P, sub;
    TokList tl = {0};
    Node *n;
    lex_string(src, line, &tl);
    memset(&sub, 0, sizeof sub);
    sub.tl = &tl;
    P = &sub;
    n = expr();
    if (T->kind != TK_EOF)
        error_at(T->line, "unexpected %s in an interpolation hole", tok_desc(T));
    P = save;
    return n;
}

/* ---- statements -------------------------------------------------------------------------- */
static Node *var_decl(TypeRef *ty, int line, int is_const)
{
    Node *n = new_node(is_const ? S_CONST : S_VAR, line);
    n->tref = ty;
    do {
        Node *d = new_node(E_NAME, T->line);
        d->name = expect_id();
        if (accept_op('=')) {
            if (at_op('{'))
                d->a = array_init();
            else {
                if (accept_kw(KW_ref))
                    d->flags |= NF_REF;
                d->a = expr();
            }
        }
        vec_push(&n->list, d);
    } while (accept_op(','));
    return n;
}

/* does a local declaration start here? type then a name then = ; , in */
/* TYPE NAME ( at a statement: a local function */
static int local_fn_ahead(void)
{
    int save = P->i, ok = 0;
    TypeRef *t;
    if (T->kind != TK_ID && !(T->kind == TK_KW && is_type_kw(T->kw)))
        return 0;
    t = parse_type_q(1);
    ok = t && !t->is_var && T->kind == TK_ID && is_op(TK(1), '(');
    P->i = save;
    return ok;
}

static int decl_ahead(void)
{
    int save = P->i, ok = 0;
    TypeRef *t;
    if (T->kind != TK_ID && !(T->kind == TK_KW && is_type_kw(T->kw)))
        return 0;
    t = parse_type_q(1);
    if (t && at_op('?') && TK(1)->kind == TK_ID &&
        (is_op(TK(2), '=') || is_op(TK(2), ';') || is_op(TK(2), ','))) {
        P->i = save;            /* T? name = ...: a declaration (a nullable type) */
        return 1;
    }
    if (t && T->kind == TK_ID) {
        Token *n1 = TK(1);
        if (is_op(n1, '=') || is_op(n1, ';') || is_op(n1, ',') || is_kw(n1, KW_in) || is_op(n1, ')'))
            ok = 1;
    }
    P->i = save;
    return ok;
}

static Node *embedded(void)
{
    return stmt();
}

static Node *block(void)
{
    Node *n = new_node(S_BLOCK, T->line);
    expect_op('{');
    while (!at_op('}') && T->kind != TK_EOF) {
        int before = P->i;
        vec_push(&n->list, stmt());
        if (P->i == before)
            next();
    }
    expect_op('}');
    return n;
}

/* case int n:, case List<int> l:, case A.B x when ...: NULL when it is none of these */
static Node *case_type(void)
{
    int save = P->i;
    if (T->kind == TK_ID || (T->kind == TK_KW && is_type_kw(T->kw))) {
        TypeRef *tr = parse_type_q(1);
        if (tr && T->kind == TK_ID && !is_id(T, "when") && (is_op(TK(1), ':') || is_id(TK(1), "when"))) {
            Node *e = new_node(E_IS, T->line);
            e->tref = tr;
            e->name = expect_id();
            return e;
        }
        P->i = save;
    }
    return NULL;
}

static Node *switch_stmt(int line)
{
    Node *n = new_node(S_SWITCH, line);
    next();
    expect_op('(');
    n->a = expr();
    expect_op(')');
    expect_op('{');
    while (!at_op('}') && T->kind != TK_EOF) {
        Case *c = xcalloc(1, sizeof *c);
        c->line = T->line;
        while (at_kw(KW_case) || at_kw(KW_default)) {
            if (accept_kw(KW_default)) {
                vec_push(&c->labels, NULL);
            } else {
                Node *e;
                next();
                /* case Type name: (type pattern) */
                if (at_relop() || is_id(T, "not") || (is_id(T, "var") && TK(1)->kind == TK_ID) ||
                    (is_id(T, "_") && TK(1)->kind != TK_ID) || at_kw(KW_null)) {
                    e = pat_or();
                } else if (T->kind == TK_ID && TK(1)->kind == TK_ID && is_op(TK(2), ':')) {
                    e = new_node(E_IS, T->line);
                    e->tref = parse_type();
                    e->name = expect_id();
                } else if (T->kind == TK_ID && TK(1)->kind == TK_ID && is_id(TK(2), "when")) {
                    e = new_node(E_IS, T->line);
                    e->tref = parse_type();
                    e->name = expect_id();
                } else if ((e = case_type()) == NULL)
                    e = pat_more(expr());
                if (is_id(T, "when") && e->kind == E_PAT) {
                    next();
                    e->c = expr();
                } else if (is_id(T, "when")) {
                    next();
                    e = (Node *)e;
                    {
                        Node *w = new_node(E_IS, e->line);
                        if (e->kind == E_IS) {
                            e->c = expr();
                        } else {
                            w->b = e;
                            w->c = expr();
                            e = w;
                            e->op = 'w';
                        }
                    }
                }
                vec_push(&c->labels, e);
            }
            expect_op(':');
        }
        if (!c->labels.n) {
            error_at(T->line, "expected 'case' or 'default' in the switch, found %s", tok_desc(T));
            next();
            continue;
        }
        while (!at_kw(KW_case) && !at_kw(KW_default) && !at_op('}') && T->kind != TK_EOF)
            vec_push(&c->stmts, stmt());
        vec_push(&n->list2, c);
    }
    expect_op('}');
    return n;
}

/* skip to the ';' that ends the statement (not past it), across brackets */
static void skip_statement(void)
{
    int depth = 0;
    while (T->kind != TK_EOF) {
        if (depth == 0 && (at_op(';') || at_op('}')))
            break;
        if (at_op('(') || at_op('[') || at_op('{'))
            depth++;
        else if (at_op(')') || at_op(']') || at_op('}'))
            depth--;
        next();
    }
}

static Node *stmt(void)
{
    int line = T->line;
    Node *n;
    if (at_op('{'))
        return block();
    if (accept_op(';'))
        return new_node(S_EMPTY, line);
    if (local_fn_ahead() || (T->kind == TK_KW && T->kw == KW_static && (next(), local_fn_ahead()))) {
        int depth = 0;
        error_at(line, "local functions are not supported yet: use a private static method, or a lambda (Func<...>)");
        while (T->kind != TK_EOF) {
            if (at_op('{'))
                depth++;
            else if (at_op('}') && --depth == 0) {
                next();
                break;
            } else if (at_op(';') && depth == 0) {
                next();
                break;
            }
            next();
        }
        return new_node(S_EMPTY, line);
    }
    if (is_id(T, "yield") && (TK(1)->kind == TK_KW && (TK(1)->kw == KW_return || TK(1)->kw == KW_break))) {
        /* a: the value; NULL: yield break */
        n = new_node(S_YIELD, line);
        next();
        if (T->kw == KW_return) {
            next();
            n->a = expr();
        } else
            next();
        expect_op(';');
        return n;
    }
    if (T->kind == TK_ID && is_op(TK(1), ':') && !is_op(TK(2), ':')) {
        n = new_node(S_LABEL, line);
        n->name = T->text;
        next();
        next();
        n->a = at_op('}') ? new_node(S_EMPTY, line) : stmt();
        return n;
    }
    if (T->kind == TK_KW) {
        switch (T->kw) {
        case KW_if:
            n = new_node(S_IF, line);
            next();
            expect_op('(');
            n->a = expr();
            expect_op(')');
            n->b = embedded();
            if (accept_kw(KW_else))
                n->c = embedded();
            return n;
        case KW_while:
            n = new_node(S_WHILE, line);
            next();
            expect_op('(');
            n->a = expr();
            expect_op(')');
            n->b = embedded();
            return n;
        case KW_do:
            n = new_node(S_DO, line);
            next();
            n->b = embedded();
            if (!accept_kw(KW_while))
                error_at(T->line, "expected 'while' after the body of do");
            expect_op('(');
            n->a = expr();
            expect_op(')');
            expect_op(';');
            return n;
        case KW_for:
            n = new_node(S_FOR, line);
            next();
            expect_op('(');
            if (!at_op(';')) {
                if (decl_ahead())
                    n->a = var_decl(parse_type(), line, 0);
                else {
                    Node *s = new_node(S_BLOCK, line);
                    do {
                        Node *e = new_node(S_EXPR, T->line);
                        e->a = expr();
                        vec_push(&s->list, e);
                    } while (accept_op(','));
                    n->a = s;
                }
            }
            expect_op(';');
            if (!at_op(';'))
                n->b = expr();
            expect_op(';');
            while (!at_op(')') && T->kind != TK_EOF) {
                vec_push(&n->list2, expr());
                if (!accept_op(','))
                    break;
            }
            expect_op(')');
            n->c = embedded();
            return n;
        case KW_foreach:
            n = new_node(S_FOREACH, line);
            next();
            expect_op('(');
            if (accept_kw(KW_ref))
                n->flags |= NF_REF;
            n->tref = parse_type();
            n->name = expect_id();
            if (!accept_kw(KW_in))
                error_at(T->line, "expected 'in' in foreach");
            n->a = expr();
            expect_op(')');
            n->b = embedded();
            return n;
        case KW_switch:
            return switch_stmt(line);
        case KW_break:
            next();
            expect_op(';');
            return new_node(S_BREAK, line);
        case KW_continue:
            next();
            expect_op(';');
            return new_node(S_CONTINUE, line);
        case KW_return:
            n = new_node(S_RETURN, line);
            next();
            if (!at_op(';'))
                n->a = expr();
            expect_op(';');
            return n;
        case KW_throw:
            n = new_node(S_THROW, line);
            next();
            if (!at_op(';'))
                n->a = expr();
            expect_op(';');
            return n;
        case KW_goto:
            next();
            if (accept_kw(KW_case)) {
                n = new_node(S_GOTOCASE, line);
                n->a = expr();
            } else if (accept_kw(KW_default)) {
                n = new_node(S_GOTOCASE, line);
            } else {
                n = new_node(S_GOTO, line);
                n->name = expect_id();
            }
            expect_op(';');
            return n;
        case KW_try: {
            n = new_node(S_TRY, line);
            next();
            n->a = block();
            while (at_kw(KW_catch)) {
                Catch *c = xcalloc(1, sizeof *c);
                c->line = T->line;
                next();
                if (accept_op('(')) {
                    c->tref = parse_type();
                    if (T->kind == TK_ID)
                        c->name = expect_id();
                    expect_op(')');
                }
                if (is_id(T, "when")) {
                    next();
                    expect_op('(');
                    c->when = expr();
                    expect_op(')');
                }
                c->body = block();
                vec_push(&n->list2, c);
            }
            if (accept_kw(KW_finally))
                n->b = block();
            if (!n->list2.n && !n->b)
                error_at(line, "try needs a catch or a finally");
            return n;
        }
        case KW_using:
            n = new_node(S_USING, line);
            next();
            if (accept_op('(')) {
                if (decl_ahead())
                    n->a = var_decl(parse_type(), line, 0);
                else
                    n->c = expr();
                expect_op(')');
                n->b = embedded();
            } else {
                /* using var x = ...; covers the rest of the block */
                n->a = var_decl(parse_type(), line, 0);
                expect_op(';');
                n->flags |= NF_IMPLICIT;
            }
            return n;
        case KW_const:
            next();
            n = var_decl(parse_type(), line, 1);
            expect_op(';');
            return n;
        case KW_lock: case KW_unsafe: case KW_fixed:
            error_at(line, "'%s' is not supported", kw_names[T->kw]);
            next();
            if (accept_op('(')) {
                expr();
                expect_op(')');
            }
            return embedded();
        case KW_checked: case KW_unchecked:
            if (is_op(TK(1), '{')) {
                next();
                return block();
            }
            break;
        case KW_static:
            if (TK(1)->kind == TK_ID || (TK(1)->kind == TK_KW && is_type_kw(TK(1)->kw))) {
                error_at(line, "local functions are not supported: make it a method of the class");
                next();
            }
            break;
        }
    }
    if (decl_ahead()) {
        TypeRef *ty = parse_type();
        if (at_op('(') || (T->kind == TK_ID && is_op(TK(1), '('))) {
            error_at(line, "local functions are not supported: make it a method of the class");
            while (T->kind != TK_EOF && !at_op('}'))
                next();
            return new_node(S_EMPTY, line);
        }
        n = var_decl(ty, line, 0);
        expect_op(';');
        return n;
    }
    n = new_node(S_EXPR, line);
    n->a = expr();
    expect_op(';');
    return n;
}

/* ---- declarations ------------------------------------------------------------------------ */
static void attributes(Vec *out)
{
    while (at_op('[')) {
        next();
        /* [assembly: ...] and the like */
        if ((T->kind == TK_ID || T->kind == TK_KW) && is_op(TK(1), ':')) {
            next();
            next();
        }
        do {
            Attr *a = xcalloc(1, sizeof *a);
            a->line = T->line;
            a->name = expect_id();
            while (accept_op('.'))
                a->name = expect_id();
            if (accept_op('(')) {
                Node tmp;
                memset(&tmp, 0, sizeof tmp);
                parse_args(&tmp, ')');
                a->args = tmp.list;
            }
            vec_push(out, a);
        } while (accept_op(','));
        expect_op(']');
    }
}

static int modifiers(void)
{
    int m = 0;
    for (;;) {
        int f = 0;
        if (T->kind == TK_KW)
            switch (T->kw) {
            case KW_public: f = M_PUBLIC; break;
            case KW_private: f = M_PRIVATE; break;
            case KW_protected: f = M_PROTECTED; break;
            case KW_internal: f = M_INTERNAL; break;
            case KW_static: f = M_STATIC; break;
            case KW_abstract: f = M_ABSTRACT; break;
            case KW_virtual: f = M_VIRTUAL; break;
            case KW_override: f = M_OVERRIDE; break;
            case KW_sealed: f = M_SEALED; break;
            case KW_readonly: f = M_READONLY; break;
            case KW_extern: f = M_EXTERN; break;
            case KW_new: f = M_NEW; break;
            case KW_volatile: f = M_VOLATILE; break;
            case KW_unsafe: f = M_UNSAFE; break;
            case KW_implicit: case KW_explicit: return m;
            }
        else if (T->kind == TK_ID && (is_id(T, "partial") || is_id(T, "async")) &&
                 (TK(1)->kind == TK_KW || TK(1)->kind == TK_ID)) {
            if (is_id(T, "async"))
                error_at(T->line, "async is not supported (Vircon32 has one thread: do the work a little each frame)");
            f = M_PARTIAL;
        }
        if (!f)
            return m;
        if (f == M_NEW && is_op(TK(1), '('))
            return m;
        m |= f;
        next();
    }
}

static void params(Vec *out, int close)
{
    if (accept_op(close))
        return;
    for (;;) {
        Param *p = xcalloc(1, sizeof *p);
        Vec attrs = {0};
        attributes(&attrs);
        p->line = T->line;
        if (accept_kw(KW_ref))
            p->mod = KW_ref;
        else if (accept_kw(KW_out))
            p->mod = KW_out;
        else if (accept_kw(KW_in))
            p->mod = KW_in;
        else if (accept_kw(KW_params))
            p->mod = KW_params;
        else if (accept_kw(KW_this))
            p->mod = KW_this;
        p->tref = parse_type();
        p->name = expect_id();
        if (accept_op('='))
            p->def = expr();
        vec_push(out, p);
        if (accept_op(','))
            continue;
        if (!accept_op(close))
            error_at(T->line, "expected ',' or '%c' in the parameters, found %s", close, tok_desc(T));
        return;
    }
}

static void tparams(Vec *out)
{
    if (!accept_op('<'))
        return;
    do {
        Vec attrs = {0};
        attributes(&attrs);
        if (is_id(T, "in") || at_kw(KW_in) || at_kw(KW_out))
            next();
        vec_push(out, expect_id());
    } while (accept_op(','));
    expect_op('>');
}

static void constraints(void)
{
    /* where T : class, new(), IFoo -- read and ignored (generics are instantiated) */
    while (is_id(T, "where")) {
        next();
        expect_id();
        expect_op(':');
        for (;;) {
            if (accept_kw(KW_new)) {
                expect_op('(');
                expect_op(')');
            } else if (at_kw(KW_class) || at_kw(KW_struct))
                next();
            else
                parse_type();
            if (!accept_op(','))
                break;
        }
    }
}

static Decl *type_decl(int mods, Vec *attrs, Decl *outer);

static Member *new_member(int kind, int line, int mods, Vec *attrs)
{
    Member *m = xcalloc(1, sizeof *m);
    m->kind = kind;
    m->line = line;
    m->mods = mods;
    if (attrs)
        m->attrs = *attrs;
    m->slot = -1;
    return m;
}

static void method_body(Member *m)
{
    if (accept_op(';'))
        return;
    if (accept_op(OP_ARROW)) {
        m->body = expr();
        m->exprbody = 1;
        expect_op(';');
        return;
    }
    m->body = block();
}

static void accessors(Member *prop, Decl *d)
{
    /* at { */
    next();
    while (!at_op('}') && T->kind != TK_EOF) {
        Vec attrs = {0};
        int mods, line;
        Member *acc;
        attributes(&attrs);
        mods = modifiers();
        line = T->line;
        if (is_id(T, "get") || is_id(T, "set") || is_id(T, "init")) {
            int is_get = is_id(T, "get");
            next();
            acc = new_member(MK_METHOD, line, (prop->mods & ~(M_PUBLIC | M_PRIVATE | M_PROTECTED | M_INTERNAL)) |
                                                  (mods ? mods : prop->mods & (M_PUBLIC | M_PRIVATE | M_PROTECTED | M_INTERNAL)),
                             &attrs);
            acc->prop = prop;
            acc->name = xprintf("%s_%s", is_get ? "get" : "set", prop->name);
            method_body(acc);
            if (is_get)
                prop->get = acc;
            else
                prop->set = acc;
        } else if (is_id(T, "add") || is_id(T, "remove")) {
            error_at(line, "custom event accessors are not supported");
            next();
            block();
        } else {
            error_at(line, "expected 'get' or 'set', found %s", tok_desc(T));
            next();
        }
    }
    expect_op('}');
    (void)d;
}

static void member_decl(Decl *d)
{
    Vec attrs = {0};
    int mods, line;
    TypeRef *ty;
    Member *m;
    attributes(&attrs);
    line = T->line;
    mods = modifiers();
    if (at_kw(KW_class) || at_kw(KW_struct) || at_kw(KW_interface) || at_kw(KW_enum) || at_kw(KW_delegate) ||
        is_id(T, "record")) {
        Decl *nd = type_decl(mods, &attrs, d);
        if (nd) {
            m = new_member(MK_TYPE, line, mods, &attrs);
            m->name = nd->name;
            m->nested = nd;
            vec_push(&d->members, m);
        }
        return;
    }
    if (at_op('~')) {
        error_at(line, "finalizers (~%s) are not supported", d->name);
        next();
        expect_id();
        expect_op('(');
        expect_op(')');
        block();
        return;
    }
    if (at_kw(KW_implicit) || at_kw(KW_explicit)) {
        m = new_member(MK_CONVERSION, line, mods | (T->kw == KW_implicit ? M_IMPLICIT : M_EXPLICIT), &attrs);
        next();
        if (!accept_kw(KW_operator))
            error_at(T->line, "expected 'operator'");
        m->tref = parse_type();
        m->name = xstrdup(m->mods & M_IMPLICIT ? "op_Implicit" : "op_Explicit");
        expect_op('(');
        params(&m->params, ')');
        method_body(m);
        vec_push(&d->members, m);
        return;
    }
    if (at_kw(KW_event)) {
        next();
        mods |= M_EVENT;
    }
    if (at_kw(KW_const)) {
        next();
        ty = parse_type();
        do {
            m = new_member(MK_FIELD, T->line, mods | M_CONST | M_STATIC, &attrs);
            m->tref = ty;
            m->name = expect_id();
            expect_op('=');
            m->init = expr();
            vec_push(&d->members, m);
        } while (accept_op(','));
        expect_op(';');
        return;
    }
    /* a constructor: Name( */
    if (T->kind == TK_ID && !strcmp(T->text, d->name) && is_op(TK(1), '(')) {
        m = new_member((mods & M_STATIC) ? MK_SCTOR : MK_CTOR, line, mods, &attrs);
        m->name = xstrdup((mods & M_STATIC) ? ".cctor" : ".ctor");
        next();
        next();
        params(&m->params, ')');
        if (accept_op(':')) {
            if (at_kw(KW_base) || at_kw(KW_this)) {
                Node *c = new_node(E_CALL, T->line);
                m->ctor_init = T->kw;
                next();
                expect_op('(');
                parse_args(c, ')');
                m->init = c;
            } else
                error_at(T->line, "expected base(...) or this(...)");
        }
        method_body(m);
        vec_push(&d->members, m);
        return;
    }
    ty = parse_type();
    if (at_kw(KW_operator)) {
        static const struct { int op; const char *name; int un; } ops[] = {
            {'+', "op_Addition", 0}, {'-', "op_Subtraction", 0}, {'*', "op_Multiply", 0},
            {'/', "op_Division", 0}, {'%', "op_Modulus", 0}, {'&', "op_BitwiseAnd", 0},
            {'|', "op_BitwiseOr", 0}, {'^', "op_ExclusiveOr", 0}, {OP_EQ, "op_Equality", 0},
            {OP_NE, "op_Inequality", 0}, {'<', "op_LessThan", 0}, {'>', "op_GreaterThan", 0},
            {OP_LE, "op_LessThanOrEqual", 0}, {OP_GE, "op_GreaterThanOrEqual", 0},
            {OP_SHL, "op_LeftShift", 0}, {'!', "op_LogicalNot", 1}, {'~', "op_OnesComplement", 1},
            {OP_INC, "op_Increment", 1}, {OP_DEC, "op_Decrement", 1}, {0, NULL, 0}
        };
        int i, op;
        next();
        m = new_member(MK_OPERATOR, line, mods, &attrs);
        m->tref = ty;
        op = T->kind == TK_OP ? T->op : at_kw(KW_true) ? 't' : at_kw(KW_false) ? 'f' : 0;
        if (op == '>' && is_op(TK(1), '>') && TK(1)->pos == T->end) {
            next();
            op = OP_SHR;
        }
        next();
        expect_op('(');
        params(&m->params, ')');
        for (i = 0; ops[i].name; i++)
            if (ops[i].op == op)
                break;
        if (op == OP_SHR)
            m->name = xstrdup("op_RightShift");
        else if ((op == '+' || op == '-') && m->params.n == 1)
            m->name = xstrdup(op == '+' ? "op_UnaryPlus" : "op_UnaryNegation");
        else if (ops[i].name)
            m->name = xstrdup(ops[i].name);
        else {
            error_at(line, "this operator cannot be overloaded here");
            m->name = xstrdup("op_Unknown");
        }
        method_body(m);
        vec_push(&d->members, m);
        return;
    }
    if (at_kw(KW_this)) {
        /* an indexer */
        m = new_member(MK_INDEXER, line, mods, &attrs);
        m->name = xstrdup("Item");
        m->tref = ty;
        next();
        expect_op('[');
        params(&m->params, ']');
        if (at_op(OP_ARROW)) {
            Member *g = new_member(MK_METHOD, line, mods, NULL);
            g->name = xstrdup("get_Item");
            g->prop = m;
            method_body(g);
            m->get = g;
        } else
            accessors(m, d);
        vec_push(&d->members, m);
        return;
    }
    {
        char *name = expect_id();
        if (at_op('.')) {
            /* explicit interface implementation: IFoo.Bar */
            while (accept_op('.'))
                name = expect_id();
        }
        if (at_op('(') || at_op('<')) {
            m = new_member(MK_METHOD, line, mods, &attrs);
            m->name = name;
            m->tref = ty;
            tparams(&m->tparams);
            expect_op('(');
            params(&m->params, ')');
            constraints();
            method_body(m);
            vec_push(&d->members, m);
            return;
        }
        if (at_op('{') || (at_op(OP_ARROW) && !(mods & M_EVENT))) {
            m = new_member(MK_PROP, line, mods, &attrs);
            m->name = name;
            m->tref = ty;
            if (at_op(OP_ARROW)) {
                Member *g = new_member(MK_METHOD, line, mods, NULL);
                g->name = xprintf("get_%s", name);
                g->prop = m;
                method_body(g);
                m->get = g;
            } else {
                accessors(m, d);
                if (accept_op('=')) {
                    m->init = at_op('{') ? array_init() : expr();
                    expect_op(';');
                }
            }
            vec_push(&d->members, m);
            return;
        }
        /* fields: T a = x, b; */
        for (;;) {
            m = new_member(MK_FIELD, line, mods, &attrs);
            m->name = name;
            m->tref = ty;
            if (accept_op('='))
                m->init = at_op('{') ? array_init() : expr();
            vec_push(&d->members, m);
            if (!accept_op(','))
                break;
            line = T->line;
            name = expect_id();
        }
        expect_op(';');
    }
}

static Decl *new_decl(int kind, int line, int mods, Vec *attrs, Decl *outer)
{
    Decl *d = xcalloc(1, sizeof *d);
    int i;
    d->kind = kind;
    d->line = line;
    d->mods = mods;
    d->ns = P->ns;
    d->outer = outer;
    d->lib = P->is_lib;
    if (attrs)
        d->attrs = *attrs;
    for (i = 0; i < P->usings.n; i++)
        vec_push(&d->usings, P->usings.v[i]);
    for (i = 0; i < P->alias_names.n; i++) {
        vec_push(&d->using_alias_names, P->alias_names.v[i]);
        vec_push(&d->using_alias_refs, P->alias_refs.v[i]);
    }
    for (i = 0; i < P->using_static.n; i++)
        vec_push(&d->using_static, P->using_static.v[i]);
    return d;
}

static Decl *type_decl(int mods, Vec *attrs, Decl *outer)
{
    int line = T->line;
    Decl *d;
    if (accept_kw(KW_enum)) {
        d = new_decl(DK_ENUM, line, mods, attrs, outer);
        d->name = expect_id();
        if (accept_op(':'))
            d->enum_base = parse_type();
        expect_op('{');
        while (!at_op('}') && T->kind != TK_EOF) {
            Vec a = {0};
            Member *m;
            attributes(&a);
            m = new_member(MK_ENUMVAL, T->line, M_PUBLIC | M_STATIC | M_CONST, &a);
            m->name = expect_id();
            if (accept_op('='))
                m->init = expr();
            vec_push(&d->members, m);
            if (!accept_op(','))
                break;
        }
        expect_op('}');
        accept_op(';');
        return d;
    }
    if (accept_kw(KW_delegate)) {
        d = new_decl(DK_DELEGATE, line, mods, attrs, outer);
        d->dret = parse_type();
        d->name = expect_id();
        tparams(&d->tparams);
        expect_op('(');
        params(&d->dparams, ')');
        constraints();
        expect_op(';');
        return d;
    }
    int is_record = 0;
    if (is_id(T, "record")) {
        error_at(line, "records are not supported: use a class or a struct");
        next();
        is_record = 1;
    }
    if (at_kw(KW_class) || at_kw(KW_struct) || at_kw(KW_interface) || (is_record && T->kind == TK_ID)) {
        int kind = at_kw(KW_struct) ? DK_STRUCT : at_kw(KW_interface) ? DK_INTERFACE : DK_CLASS;
        if (T->kind == TK_KW)
            next();
        d = new_decl(kind, line, mods, attrs, outer);
        d->name = expect_id();
        tparams(&d->tparams);
        if (at_op('(')) {
            if (!is_record)
                error_at(T->line, "primary constructors are not supported");
            next();
            while (!at_op(')') && T->kind != TK_EOF)
                next();
            next();
        }
        if (accept_op(':')) {
            do
                vec_push(&d->bases, parse_type());
            while (accept_op(','));
        }
        if (is_record && accept_op(';'))
            return d;
        constraints();
        expect_op('{');
        while (!at_op('}') && T->kind != TK_EOF) {
            int before = P->i;
            member_decl(d);
            if (P->i == before)
                next();
        }
        expect_op('}');
        accept_op(';');
        return d;
    }
    error_at(line, "expected a class, struct, interface, enum or delegate, found %s", tok_desc(T));
    next();
    return NULL;
}

static void namespace_body(int braced);

static void using_directive(void)
{
    /* after 'using' */
    if (accept_kw(KW_static)) {
        vec_push(&P->using_static, parse_type());
        expect_op(';');
        return;
    }
    if (T->kind == TK_ID && is_op(TK(1), '=')) {
        char *name = T->text;
        next();
        next();
        vec_push(&P->alias_names, name);
        vec_push(&P->alias_refs, parse_type());
        expect_op(';');
        return;
    }
    {
        Buf b = {0};
        buf_puts(&b, expect_id());
        while (accept_op('.')) {
            buf_putc(&b, '.');
            buf_puts(&b, expect_id());
        }
        if (!strcmp(b.s, "System.Linq"))
            error_at(T->line, "System.Linq (LINQ) is not supported: use loops, or List's Find, FindAll, ConvertAll and Sort");
        else if (!strcmp(b.s, "System.Threading") || !strcmp(b.s, "System.Threading.Tasks"))
            error_at(T->line, "%s is not supported (Vircon32 has one thread)", b.s);
        else if (!strcmp(b.s, "System.Reflection"))
            error_at(T->line, "System.Reflection is not supported (there is no reflection)");
        vec_push(&P->usings, b.s);
        expect_op(';');
    }
}

static void namespace_decl(void)
{
    Buf b = {0};
    char *saved_ns = P->ns;
    int nu = P->usings.n, na = P->alias_names.n, nst = P->using_static.n;
    next();
    if (*P->ns) {
        buf_puts(&b, P->ns);
        buf_putc(&b, '.');
    }
    buf_puts(&b, expect_id());
    while (accept_op('.')) {
        buf_putc(&b, '.');
        buf_puts(&b, expect_id());
    }
    P->ns = b.s;
    /* the namespace itself and its parents are in scope */
    {
        char *s = xstrdup(b.s), *dot;
        vec_push(&P->usings, xstrdup(s));
        while ((dot = strrchr(s, '.')) != NULL) {
            *dot = 0;
            vec_push(&P->usings, xstrdup(s));
        }
    }
    if (accept_op(';')) {
        namespace_body(0);
        return;
    }
    expect_op('{');
    namespace_body(1);
    expect_op('}');
    P->ns = saved_ns;
    P->usings.n = nu;
    P->alias_names.n = na;
    P->using_static.n = nst;
}

static void namespace_body(int braced)
{
    while (T->kind != TK_EOF && !(braced && at_op('}'))) {
        Vec attrs = {0};
        int mods;
        Decl *d;
        if (accept_kw(KW_using)) {
            using_directive();
            continue;
        }
        if (at_kw(KW_namespace)) {
            namespace_decl();
            continue;
        }
        attributes(&attrs);
        if (T->kind == TK_EOF || (braced && at_op('}')))
            break;
        mods = modifiers();
        if (!(at_kw(KW_class) || at_kw(KW_struct) || at_kw(KW_interface) || at_kw(KW_enum) ||
              at_kw(KW_delegate) || is_id(T, "record"))) {
            error_at(T->line, "expected a class, struct, interface, enum or delegate, found %s%s", tok_desc(T),
                     P->is_lib ? "" : " (top-level statements are not supported: put them in static void Main())");
            /* skip a statement or a member */
            while (T->kind != TK_EOF && !at_op(';') && !at_op('}') && !at_op('{'))
                next();
            if (at_op('{')) {
                int depth = 0;
                do {
                    if (at_op('{'))
                        depth++;
                    else if (at_op('}'))
                        depth--;
                    next();
                } while (depth > 0 && T->kind != TK_EOF);
            } else
                next();
            continue;
        }
        d = type_decl(mods, &attrs, NULL);
        if (d)
            vec_push(P->out, d);
    }
}

FileAst *parse_file(TokList *toks, int is_lib)
{
    Parser p;
    FileAst *f = xcalloc(1, sizeof *f);
    Parser *save = P;
    memset(&p, 0, sizeof p);
    p.tl = toks;
    p.is_lib = is_lib;
    p.ns = "";
    p.out = &f->decls;
    vec_push(&p.usings, "");
    if (!is_lib) {
        /* System is always visible to programs? No: C# needs `using System;`. Only the
           global namespace is implicit. */
    }
    P = &p;
    namespace_body(0);
    P = save;
    return f;
}

/* ---- deep copies (generic instances) ---------------------------------------------------- */
static Vec clone_vec_tref(Vec *v)
{
    Vec o = {0};
    int i;
    for (i = 0; i < v->n; i++)
        vec_push(&o, clone_tref(v->v[i]));
    return o;
}

static Vec clone_vec_str(Vec *v)
{
    Vec o = {0};
    int i;
    for (i = 0; i < v->n; i++)
        vec_push(&o, v->v[i]);
    return o;
}

TypeRef *clone_tref(TypeRef *t)
{
    TypeRef *c;
    if (!t)
        return NULL;
    c = xcalloc(1, sizeof *c);
    *c = *t;
    c->parts = clone_vec_str(&t->parts);
    c->args = clone_vec_tref(&t->args);
    c->ranks = clone_vec_str(&t->ranks);
    c->resolved = NULL;
    return c;
}

static Param *clone_param(Param *p)
{
    Param *c = xcalloc(1, sizeof *c);
    *c = *p;
    c->tref = clone_tref(p->tref);
    c->def = clone_node(p->def);
    c->ty = NULL;
    return c;
}

static Vec clone_params(Vec *v)
{
    Vec o = {0};
    int i;
    for (i = 0; i < v->n; i++)
        vec_push(&o, clone_param(v->v[i]));
    return o;
}

Node *clone_node(Node *n)
{
    Node *c;
    int i;
    if (!n)
        return NULL;
    c = xcalloc(1, sizeof *c);
    c->kind = n->kind;
    c->line = n->line;
    c->op = n->op;
    c->a = clone_node(n->a);
    c->b = clone_node(n->b);
    c->c = clone_node(n->c);
    c->d = clone_node(n->d);
    for (i = 0; i < n->list.n; i++)
        vec_push(&c->list, clone_node(n->list.v[i]));
    if (n->kind == S_SWITCH) {
        for (i = 0; i < n->list2.n; i++) {
            Case *k = n->list2.v[i], *kc = xcalloc(1, sizeof *kc);
            int j;
            kc->line = k->line;
            for (j = 0; j < k->labels.n; j++)
                vec_push(&kc->labels, clone_node(k->labels.v[j]));
            for (j = 0; j < k->stmts.n; j++)
                vec_push(&kc->stmts, clone_node(k->stmts.v[j]));
            vec_push(&c->list2, kc);
        }
    } else if (n->kind == S_TRY) {
        for (i = 0; i < n->list2.n; i++) {
            Catch *k = n->list2.v[i], *kc = xcalloc(1, sizeof *kc);
            kc->line = k->line;
            kc->tref = clone_tref(k->tref);
            kc->name = k->name;
            kc->when = clone_node(k->when);
            kc->body = clone_node(k->body);
            vec_push(&c->list2, kc);
        }
    } else if (n->kind == E_LAMBDA) {
        c->list2 = clone_params(&n->list2);
    } else {
        for (i = 0; i < n->list2.n; i++)
            vec_push(&c->list2, clone_node(n->list2.v[i]));
    }
    c->name = n->name;
    c->tref = clone_tref(n->tref);
    c->targs = clone_vec_tref(&n->targs);
    c->ival = n->ival;
    c->fval = n->fval;
    c->str = n->str;
    c->slen = n->slen;
    c->parts = n->parts;
    c->flags = n->flags;
    return c;
}

static Attr *clone_attr(Attr *a)
{
    Attr *c = xcalloc(1, sizeof *c);
    int i;
    *c = *a;
    memset(&c->args, 0, sizeof c->args);
    for (i = 0; i < a->args.n; i++)
        vec_push(&c->args, clone_node(a->args.v[i]));
    return c;
}

Member *clone_member(Member *m)
{
    Member *c;
    int i;
    if (!m)
        return NULL;
    c = xcalloc(1, sizeof *c);
    c->kind = m->kind;
    c->name = m->name;
    c->line = m->line;
    c->mods = m->mods;
    c->tref = clone_tref(m->tref);
    c->params = clone_params(&m->params);
    c->tparams = clone_vec_str(&m->tparams);
    c->body = clone_node(m->body);
    c->exprbody = m->exprbody;
    c->init = clone_node(m->init);
    c->ctor_init = m->ctor_init;
    c->get = clone_member(m->get);
    c->set = clone_member(m->set);
    if (c->get)
        c->get->prop = c;
    if (c->set)
        c->set->prop = c;
    c->native = m->native;
    for (i = 0; i < m->attrs.n; i++)
        vec_push(&c->attrs, clone_attr(m->attrs.v[i]));
    c->nested = m->nested ? clone_decl(m->nested) : NULL;
    c->slot = -1;
    return c;
}

Decl *clone_decl(Decl *d)
{
    Decl *c = xcalloc(1, sizeof *c);
    int i;
    c->kind = d->kind;
    c->name = d->name;
    c->line = d->line;
    c->mods = d->mods;
    c->ns = d->ns;
    c->outer = d->outer;
    c->usings = d->usings;
    c->using_alias_names = d->using_alias_names;
    c->using_alias_refs = d->using_alias_refs;
    c->using_static = d->using_static;
    c->tparams = d->tparams;
    c->bases = clone_vec_tref(&d->bases);
    for (i = 0; i < d->members.n; i++)
        vec_push(&c->members, clone_member(d->members.v[i]));
    c->dret = clone_tref(d->dret);
    c->dparams = clone_params(&d->dparams);
    for (i = 0; i < d->attrs.n; i++)
        vec_push(&c->attrs, clone_attr(d->attrs.v[i]));
    c->enum_base = clone_tref(d->enum_base);
    c->lib = d->lib;
    return c;
}
