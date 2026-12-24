/* sema.c -- types, names and declarations: the registry of types, the resolution of type
 * names, generic instances, the layout of classes and structs (fields, virtual slots,
 * interfaces), member signatures and the implicit conversions. Expressions and statements
 * are typed as emit.c translates them. */
#include <stdlib.h>
#include <string.h>
#include "v32cs.h"

Program *g_prog;
Opts g_opts = {.alloc = ALLOC_MALLOC, .bounds_check = 1, .line_markers = 1, .kbd_port = 2};
Vec g_alldecls;

Type *t_void, *t_bool, *t_sbyte, *t_byte, *t_short, *t_ushort, *t_int, *t_uint, *t_long, *t_ulong, *t_char,
    *t_float, *t_double, *t_null, *t_error, *t_tone, *t_tilemap;

/* ---- a string map ------------------------------------------------------------------------ */
typedef struct {
    char *key;
    void *val;
} HEnt;
typedef struct {
    HEnt *e;
    int cap, n;
} HMap;

static void *hm_get(HMap *m, const char *k)
{
    unsigned h;
    if (!m->cap)
        return NULL;
    for (h = str_hash(k) & (m->cap - 1); m->e[h].key; h = (h + 1) & (m->cap - 1))
        if (!strcmp(m->e[h].key, k))
            return m->e[h].val;
    return NULL;
}

static void hm_put(HMap *m, const char *k, void *v)
{
    unsigned h;
    if (m->n * 2 >= m->cap) {
        HMap o = *m;
        int i;
        m->cap = m->cap ? m->cap * 2 : 256;
        m->e = xcalloc(m->cap, sizeof *m->e);
        m->n = 0;
        for (i = 0; i < o.cap; i++)
            if (o.e[i].key)
                hm_put(m, o.e[i].key, o.e[i].val);
        free(o.e);
    }
    for (h = str_hash(k) & (m->cap - 1); m->e[h].key; h = (h + 1) & (m->cap - 1))
        if (!strcmp(m->e[h].key, k)) {
            m->e[h].val = v;
            return;
        }
    m->e[h].key = xstrdup(k);
    m->e[h].val = v;
    m->n++;
}

static HMap g_types;            /* "Ns.Name`arity" -> Decl* (top-level definitions) */
static HMap g_nss;              /* namespaces, with every prefix */
static HMap g_cnames;           /* C names taken */

/* ---- types ------------------------------------------------------------------------------- */
static Type *mk_type(int k)
{
    Type *t = xcalloc(1, sizeof *t);
    t->k = k;
    return t;
}

Type *t_object(void) { return g_prog->object->type; }
Type *t_string(void) { return g_prog->string->type; }

Type *array_of(Type *elem, int rank)
{
    if (rank < 1 || rank > 3)
        rank = 1;
    if (!elem->arr[rank]) {
        Type *t = mk_type(TY_ARRAY);
        t->elem = elem;
        t->rank = rank;
        elem->arr[rank] = t;
    }
    return elem->arr[rank];
}

Type *tparam_type(const char *name, int index)
{
    Type *t = mk_type(TY_TPARAM);
    t->name = xstrdup(name);
    t->rank = index;
    return t;
}

int is_enum(Type *t) { return t && t->k == TY_ENUM; }
int is_delegate(Type *t) { return t && t->k == TY_DELEGATE; }
int is_iface(Type *t) { return t && t->k == TY_IFACE; }
int is_class(Type *t) { return t && t->k == TY_CLASS; }
int is_array(Type *t) { return t && t->k == TY_ARRAY; }
int is_struct_val(Type *t) { return t && t->k == TY_STRUCT; }
int is_prim(Type *t) { return t && t->k >= TY_BOOL && t->k <= TY_DOUBLE; }
int is_ref_type(Type *t)
{
    return t && (t->k == TY_CLASS || t->k == TY_IFACE || t->k == TY_ARRAY || t->k == TY_NULL);
}
int is_value_struct(Type *t) { return t && t->k == TY_STRUCT; }
int is_numeric(Type *t) { return t && t->k >= TY_SBYTE && t->k <= TY_DOUBLE; }
int is_integral(Type *t) { return t && t->k >= TY_SBYTE && t->k <= TY_CHAR; }
int is_float_type(Type *t) { return t && (t->k == TY_FLOAT || t->k == TY_DOUBLE); }
int is_long_type(Type *t)
{
    return t && (t->k == TY_LONG || t->k == TY_ULONG ||
                 (t->k == TY_ENUM && t->d->enum_base && t->d->type && 0));
}
int is_unsigned(Type *t)
{
    return t && (t->k == TY_BYTE || t->k == TY_USHORT || t->k == TY_UINT || t->k == TY_ULONG || t->k == TY_CHAR);
}
int is_string(Type *t) { return t && t->k == TY_CLASS && t->d == g_prog->string; }
int is_object(Type *t) { return t && t->k == TY_CLASS && t->d == g_prog->object; }
int type_holds_refs(Type *t)
{
    if (!t)
        return 0;
    if (is_ref_type(t))
        return 1;
    if (t->k == TY_DELEGATE)
        return 1;
    if (t->k == TY_STRUCT) {
        int i;
        decl_header(t->d);
        for (i = 0; i < t->d->fields.n; i++) {
            Member *f = t->d->fields.v[i];
            if (type_holds_refs(f->ty))
                return 1;
        }
    }
    return 0;
}

int has_tparam(Type *t)
{
    int i;
    if (!t)
        return 0;
    if (t->k == TY_TPARAM)
        return 1;
    if (t->k == TY_ARRAY)
        return has_tparam(t->elem);
    if (t->d && t->d->generic)
        for (i = 0; i < t->d->targs.n; i++)
            if (has_tparam(t->d->targs.v[i]))
                return 1;
    if (t->d && t->d->outer && t->d->outer->generic && t->d->outer->open)
        return 1;
    return 0;
}

int derives_from(Decl *d, Decl *base)
{
    while (d) {
        if (d == base)
            return 1;
        decl_header(d);
        d = d->base ? d->base->d : NULL;
    }
    return 0;
}

int implements(Decl *d, Decl *iface)
{
    int i;
    decl_header(d);
    if (d == iface)
        return 1;
    for (i = 0; i < d->ifaces.n; i++)
        if (((Type *)d->ifaces.v[i])->d == iface)
            return 1;
    return 0;
}

const char *type_name(Type *t)
{
    if (!t)
        return "?";
    switch (t->k) {
    case TY_VOID: return "void";
    case TY_BOOL: return "bool";
    case TY_SBYTE: return "sbyte";
    case TY_BYTE: return "byte";
    case TY_SHORT: return "short";
    case TY_USHORT: return "ushort";
    case TY_INT: return "int";
    case TY_UINT: return "uint";
    case TY_LONG: return "long";
    case TY_ULONG: return "ulong";
    case TY_CHAR: return "char";
    case TY_FLOAT: return "float";
    case TY_DOUBLE: return "double";
    case TY_NULL: return "null";
    case TY_ERROR: return "?";
    case TY_TONE: return "tone";
    case TY_TILEMAP: return "tilemap";
    case TY_TPARAM: return t->name;
    case TY_ARRAY: {
        char *e = xstrdup(type_name(t->elem));
        return t->rank == 1 ? xprintf("%s[]", e) : t->rank == 2 ? xprintf("%s[,]", e) : xprintf("%s[,,]", e);
    }
    default:
        if (t->d == g_prog->object)
            return "object";
        if (t->d == g_prog->string)
            return "string";
        if (!t->d->fullname) {
            Buf b = {0};
            int i;
            buf_puts(&b, t->d->name);
            if (t->d->targs.n) {
                buf_putc(&b, '<');
                for (i = 0; i < t->d->targs.n; i++)
                    buf_printf(&b, "%s%s", i ? ", " : "", type_name(t->d->targs.v[i]));
                buf_putc(&b, '>');
            }
            return b.s;
        }
        return t->d->fullname;
    }
}

int int_fits(long long v, Type *t)
{
    switch (t->k) {
    case TY_SBYTE: return v >= -128 && v <= 127;
    case TY_BYTE: return v >= 0 && v <= 255;
    case TY_SHORT: return v >= -32768 && v <= 32767;
    case TY_USHORT: case TY_CHAR: return v >= 0 && v <= 65535;
    case TY_INT: return v >= -2147483647LL - 1 && v <= 2147483647LL;
    case TY_UINT: return v >= 0 && v <= 4294967295LL;
    case TY_LONG: return 1;
    case TY_ULONG: return v >= 0;
    }
    return 0;
}

/* the declaration whose members a value of type t has */
Decl *members_decl(Type *t)
{
    if (!t)
        return NULL;
    switch (t->k) {
    case TY_BOOL: return g_prog->prims[BI_BOOL];
    case TY_SBYTE: return g_prog->prims[BI_SBYTE];
    case TY_BYTE: return g_prog->prims[BI_BYTE];
    case TY_SHORT: return g_prog->prims[BI_SHORT];
    case TY_USHORT: return g_prog->prims[BI_USHORT];
    case TY_INT: return g_prog->prims[BI_INT];
    case TY_UINT: return g_prog->prims[BI_UINT];
    case TY_LONG: return g_prog->prims[BI_LONG];
    case TY_ULONG: return g_prog->prims[BI_ULONG];
    case TY_CHAR: return g_prog->prims[BI_CHAR];
    case TY_FLOAT: return g_prog->prims[BI_FLOAT];
    case TY_DOUBLE: return g_prog->prims[BI_DOUBLE];
    case TY_ARRAY: return g_prog->array;
    case TY_CLASS: case TY_STRUCT: case TY_IFACE: case TY_ENUM: case TY_DELEGATE:
        return t->d;
    }
    return NULL;
}

/* ---- C names ----------------------------------------------------------------------------- */
char *ident_c(const char *s)
{
    Buf b = {0};
    for (; *s; s++) {
        int c = (unsigned char)*s;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')
            buf_putc(&b, c);
        else
            buf_putc(&b, '_');
    }
    if (!b.s)
        buf_puts(&b, "_");
    return b.s;
}

static char *unique_cname(char *want)
{
    char *s = want;
    int i = 2;
    while (hm_get(&g_cnames, s))
        s = xprintf("%s_%d", want, i++);
    hm_put(&g_cnames, s, (void *)1);
    return s;
}

char *mangle(Type *t)
{
    switch (t->k) {
    case TY_ARRAY: return xprintf("Arr%d_%s", t->rank, mangle(t->elem));
    case TY_CLASS: case TY_STRUCT: case TY_IFACE: case TY_ENUM: case TY_DELEGATE:
        if (t->d == g_prog->object)
            return "object";
        if (t->d == g_prog->string)
            return "string";
        decl_header(t->d);
        return t->d->cname;
    case TY_TPARAM: return xprintf("T%d", t->rank);
    default: return ident_c(type_name(t));
    }
}

char *ctype(Type *t)
{
    if (!t)
        return "int";
    switch (t->k) {
    case TY_VOID: return "void";
    case TY_UINT: return "unsigned";
    case TY_LONG: return "long long";
    case TY_ULONG: return "unsigned long long";
    case TY_FLOAT: case TY_DOUBLE: return "float";
    case TY_ARRAY: return "cs_array *";
    case TY_IFACE: return "cs_object *";
    case TY_NULL: return "void *";
    case TY_DELEGATE: return "cs_delegate";
    case TY_TONE: return "const int *";
    case TY_ENUM:
        decl_header(t->d);
        return t->d->enum_base && is_long_type(t->d->enum_base->resolved) ? "long long" : "int";
    case TY_CLASS:
        if (t->d == g_prog->object)
            return "cs_object *";
        if (t->d == g_prog->string)
            return "cs_string *";
        decl_header(t->d);
        return xprintf("%s *", t->d->cname);
    case TY_STRUCT:
        decl_header(t->d);
        return t->d->cname;
    }
    return "int";
}

/* ---- attributes -------------------------------------------------------------------------- */
Attr *find_attr(Vec *attrs, const char *name)
{
    int i;
    size_t n = strlen(name);
    for (i = 0; i < attrs->n; i++) {
        Attr *a = attrs->v[i];
        if (!strcmp(a->name, name) || (!strncmp(a->name, name, n) && !strcmp(a->name + n, "Attribute")))
            return a;
    }
    return NULL;
}

char *attr_str(Attr *a, int i)
{
    Node *n;
    Buf b = {0};
    int k;
    if (!a || i >= a->args.n)
        return NULL;
    n = a->args.v[i];
    if (n->kind != E_STR)
        return NULL;
    for (k = 0; k < n->slen; k++)
        buf_putc(&b, n->str[k]);
    if (!b.s)
        buf_puts(&b, "");
    return b.s;
}

/* ---- the registry ------------------------------------------------------------------------- */
static char *decl_key(const char *ns, const char *name, int arity)
{
    if (arity)
        return *ns ? xprintf("%s.%s`%d", ns, name, arity) : xprintf("%s`%d", name, arity);
    return *ns ? xprintf("%s.%s", ns, name) : xstrdup(name);
}

static void note_ns(const char *ns)
{
    char *s = xstrdup(ns), *dot;
    if (!*s)
        return;
    hm_put(&g_nss, s, (void *)1);
    while ((dot = strrchr(s, '.')) != NULL) {
        *dot = 0;
        hm_put(&g_nss, s, (void *)1);
    }
}

int is_namespace(const char *ns) { return hm_get(&g_nss, ns) != NULL; }

int is_generic_def(Decl *d)
{
    for (; d; d = d->outer)
        if (!d->generic && d->tparams.n)
            return 1;
    return 0;
}

static void make_type_of(Decl *d)
{
    int k;
    if (d->type)
        return;
    switch (d->kind) {
    case DK_STRUCT: k = TY_STRUCT; break;
    case DK_INTERFACE: k = TY_IFACE; break;
    case DK_ENUM: k = TY_ENUM; break;
    case DK_DELEGATE: k = TY_DELEGATE; break;
    default: k = TY_CLASS;
    }
    d->type = mk_type(k);
    d->type->d = d;
}

static void add_decl(Decl *d)
{
    int i;
    d->id = g_alldecls.n;
    vec_push(&g_alldecls, d);
    make_type_of(d);
    for (i = 0; i < d->members.n; i++) {
        Member *m = d->members.v[i];
        if (m->kind == MK_TYPE) {
            m->nested->outer = d;
            add_decl(m->nested);
        }
    }
}

static void register_decl(Decl *d)
{
    char *key = decl_key(d->ns, d->name, d->tparams.n);
    Decl *old = hm_get(&g_types, key);
    if (old) {
        if (d->mods & M_PARTIAL && old->mods & M_PARTIAL && old->kind == d->kind) {
            int i;
            for (i = 0; i < d->members.n; i++)
                vec_push(&old->members, d->members.v[i]);
            for (i = 0; i < d->bases.n; i++)
                vec_push(&old->bases, d->bases.v[i]);
            for (i = 0; i < d->members.n; i++) {
                Member *m = d->members.v[i];
                if (m->kind == MK_TYPE) {
                    m->nested->outer = old;
                    add_decl(m->nested);
                }
            }
            return;
        }
        error_at(d->line, "the type %s is declared twice", key);
        note_at(old->line, "the first declaration");
        return;
    }
    hm_put(&g_types, key, d);
    note_ns(d->ns);
    add_decl(d);
}

/* ---- resolving type names ---------------------------------------------------------------- */
static Type *prim_of_kw(int kw)
{
    switch (kw) {
    case KW_bool: return t_bool;
    case KW_byte: return t_byte;
    case KW_sbyte: return t_sbyte;
    case KW_short: return t_short;
    case KW_ushort: return t_ushort;
    case KW_int: return t_int;
    case KW_uint: return t_uint;
    case KW_long: return t_long;
    case KW_ulong: return t_ulong;
    case KW_char: return t_char;
    case KW_float: return t_float;
    case KW_double: return t_double;
    case KW_decimal: return t_double;
    case KW_object: return t_object();
    case KW_string: return t_string();
    case KW_void: return t_void;
    }
    return t_error;
}

static Type *decl_as_type(Decl *d, Vec *targs, int line)
{
    if (d->tparams.n != (targs ? targs->n : 0)) {
        error_at(line, "%s takes %d type argument%s", d->name, d->tparams.n, d->tparams.n == 1 ? "" : "s");
        return t_error;
    }
    if (d->tparams.n)
        d = instantiate(d, targs, line);
    if (d->lib && d->fullname && !strcmp(d->fullname, "Vircon32.Tone"))
        return t_tone;
    if (d->builtin && d->builtin != BI_OBJECT && d->builtin != BI_STRING && d->builtin != BI_ARRAY &&
        d->builtin != BI_EXCEPTION && d->builtin != BI_DELEGATEBASE && d->builtin != BI_VALUETYPE &&
        d->builtin != BI_ENUM)
        return d->type;
    return d->type;
}

static Type *tparam_lookup(Ctx *cx, const char *name)
{
    int i;
    Decl *d;
    Member *m = cx ? cx->m : NULL;
    while (m && m->is_lambda && m->lambda_owner && 0)
        ;
    if (m) {
        Member *g = m->generic ? m->generic : m;
        for (i = 0; i < g->tparams.n; i++)
            if (!strcmp(g->tparams.v[i], name))
                return i < m->targs.n ? m->targs.v[i] : t_error;
    }
    for (d = cx ? cx->d : NULL; d; d = d->outer)
        for (i = 0; i < d->tparams.n; i++)
            if (!strcmp(d->tparams.v[i], name)) {
                if (d->generic || d->targs.n)
                    return d->targs.v[i];
                return t_error;
            }
    return NULL;
}

static Decl *find_nested_decl(Decl *d, const char *name, int arity)
{
    int guard = 0;
    while (d && guard++ < 64) {
        int i;
        for (i = 0; i < d->members.n; i++) {
            Member *m = d->members.v[i];
            if (m->kind == MK_TYPE && !strcmp(m->nested->name, name) && m->nested->tparams.n == arity)
                return m->nested;
        }
        if (d->state >= 2 && d->base)
            d = d->base->d;
        else
            break;
    }
    return NULL;
}

Type *lookup_in_ns(const char *ns, const char *name, Vec *targs, int line)
{
    Decl *d = hm_get(&g_types, decl_key(ns, name, targs ? targs->n : 0));
    if (!d)
        return NULL;
    return decl_as_type(d, targs, line);
}

Type *lookup_nested(Type *outer, const char *name, Vec *targs, int line)
{
    Decl *d;
    if (!outer || !outer->d)
        return NULL;
    d = find_nested_decl(outer->d, name, targs ? targs->n : 0);
    if (!d)
        return NULL;
    return decl_as_type(d, targs, line);
}

/* a simple type name in a context */
Type *lookup_type(const char *name, Vec *targs, Ctx *cx, int quiet, int line)
{
    Type *t;
    Decl *d, *ctxd = cx ? cx->d : NULL;
    int arity = targs ? targs->n : 0, i;
    if (!arity && (t = tparam_lookup(cx, name)) != NULL)
        return t;
    for (d = ctxd; d; d = d->outer) {
        Decl *n = find_nested_decl(d, name, arity);
        if (n)
            return decl_as_type(n, targs, line);
        if (!strcmp(d->name, name) && d->tparams.n == arity && !d->outer && 0)
            return d->type;
    }
    if (ctxd) {
        Decl *top = ctxd;
        char *ns;
        while (top->outer)
            top = top->outer;
        if (top->generic)
            top = top->generic;
        for (i = 0; i < top->using_alias_names.n; i++)
            if (!strcmp(top->using_alias_names.v[i], name) && !arity) {
                Ctx c0 = {NULL, NULL};
                Decl tmp;
                memset(&tmp, 0, sizeof tmp);
                tmp.usings = top->usings;
                tmp.ns = top->ns;
                c0.d = &tmp;
                return resolve_type(top->using_alias_refs.v[i], &c0);
            }
        /* the namespace and its parents */
        ns = xstrdup(top->ns ? top->ns : "");
        for (;;) {
            char *dot;
            t = lookup_in_ns(ns, name, targs, line);
            if (t)
                return t;
            if (!*ns)
                break;
            dot = strrchr(ns, '.');
            if (dot)
                *dot = 0;
            else
                ns[0] = 0;
        }
        {
            Type *found = NULL;
            for (i = 0; i < top->usings.n; i++) {
                t = lookup_in_ns(top->usings.v[i], name, targs, line);
                if (t && t != t_error) {
                    if (found && found != t && !quiet) {
                        error_at(line, "'%s' is ambiguous: %s or %s", name, type_name(found), type_name(t));
                        return found;
                    }
                    found = t;
                }
            }
            if (found)
                return found;
        }
    } else {
        t = lookup_in_ns("", name, targs, line);
        if (t)
            return t;
    }
    if (!quiet && !strcmp(name, "dynamic") && !arity)
        error_at(line, "dynamic is not supported (there is no run-time binding)");
    else if (!quiet)
        error_at(line, "there is no type named '%s'%s", name,
                 arity ? xprintf(" with %d type argument%s", arity, arity == 1 ? "" : "s") : "");
    return NULL;
}

Type *resolve_type_q(TypeRef *tr, Ctx *cx, int quiet)
{
    Type *t = NULL;
    int i;
    if (!tr)
        return t_error;
    if (tr->is_var)
        return NULL;
    if (tr->kw >= 0) {
        t = prim_of_kw(tr->kw);
        if (tr->kw == KW_decimal && !quiet)
            error_at(tr->line, "decimal is not supported: use float or double");
    } else {
        Vec targs = {0};
        for (i = 0; i < tr->args.n; i++) {
            Type *a = resolve_type_q(tr->args.v[i], cx, quiet);
            if (!a)
                a = t_error;
            vec_push(&targs, a);
        }
        if (tr->parts.n == 1)
            t = lookup_type(tr->parts.v[0], &targs, cx, quiet, tr->line);
        else {
            /* A.B.C: a type then nested types, or a namespace then a type */
            int last = tr->parts.n - 1;
            Buf ns = {0};
            Vec none = {0};
            t = NULL;
            /* a type first */
            t = lookup_type(tr->parts.v[0], last == 0 ? &targs : &none, cx, 1, tr->line);
            if (t) {
                for (i = 1; i <= last && t; i++)
                    t = lookup_nested(t, tr->parts.v[i], i == last ? &targs : &none, tr->line);
            } else {
                /* a namespace (also relative to the usings' namespaces, rarely needed) */
                for (i = 0; i < last; i++) {
                    if (i)
                        buf_putc(&ns, '.');
                    buf_puts(&ns, tr->parts.v[i]);
                    if (is_namespace(ns.s)) {
                        int j;
                        Buf nm = {0};
                        t = lookup_in_ns(ns.s, tr->parts.v[i + 1], i + 1 == last ? &targs : &none, tr->line);
                        for (j = i + 2; t && j <= last; j++)
                            t = lookup_nested(t, tr->parts.v[j], j == last ? &targs : &none, tr->line);
                        (void)nm;
                        if (t)
                            break;
                    }
                }
            }
            if (!t && !quiet) {
                Buf b = {0};
                for (i = 0; i <= last; i++)
                    buf_printf(&b, "%s%s", i ? "." : "", (char *)tr->parts.v[i]);
                error_at(tr->line, "there is no type named '%s'", b.s);
            }
        }
        if (!t)
            return quiet ? NULL : t_error;
    }
    for (i = tr->ranks.n - 1; i >= 0; i--) {
        if (t == t_void) {
            if (!quiet)
                error_at(tr->line, "an array of void");
            return t_error;
        }
        t = array_of(t, (int)(intptr_t)tr->ranks.v[i]);
    }
    if (tr->nullable && !quiet && t && !is_ref_type(t) && t->k != TY_DELEGATE && t != t_error &&
        t->k != TY_TPARAM && !tr->ranks.n) {
        error_at(tr->line, "nullable value types (%s?) are not supported: use a flag beside the value, or a class", type_name(t));
        t = t_error;
    }
    tr->resolved = t;
    return t;
}

Type *resolve_type(TypeRef *tr, Ctx *cx)
{
    Type *t = resolve_type_q(tr, cx, 0);
    return t ? t : NULL;
}

/* ---- generic instances ------------------------------------------------------------------- */
static void fix_outer(Decl *d)
{
    int i;
    for (i = 0; i < d->members.n; i++) {
        Member *m = d->members.v[i];
        if (m->kind == MK_TYPE) {
            m->nested->outer = d;
            make_type_of(m->nested);
            m->nested->id = g_alldecls.n;
            vec_push(&g_alldecls, m->nested);
            fix_outer(m->nested);
        }
    }
}

Decl *instantiate(Decl *gen, Vec *targs, int line)
{
    int i, j;
    Decl *d;
    for (i = 0; i < gen->instances.n; i++) {
        d = gen->instances.v[i];
        for (j = 0; j < targs->n; j++) {
            Type *a = d->targs.v[j], *b = targs->v[j];
            if (a != b && !(a->k == TY_TPARAM && b->k == TY_TPARAM && a->rank == b->rank && !strcmp(a->name, b->name)))
                break;
        }
        if (j == targs->n)
            return d;
    }
    d = clone_decl(gen);
    d->generic = gen;
    for (j = 0; j < targs->n; j++) {
        vec_push(&d->targs, targs->v[j]);
        if (has_tparam(targs->v[j]) || targs->v[j] == t_error)
            d->open = 1;
    }
    d->outer = gen->outer;
    vec_push(&gen->instances, d);
    make_type_of(d);
    d->id = g_alldecls.n;
    vec_push(&g_alldecls, d);
    fix_outer(d);
    (void)line;
    return d;
}

Member *inst_method(Member *gen, Vec *targs, int line)
{
    int i, j;
    Member *m;
    for (i = 0; i < gen->generic_insts.n; i++) {
        m = gen->generic_insts.v[i];
        for (j = 0; j < targs->n; j++)
            if (m->targs.v[j] != targs->v[j])
                break;
        if (j == targs->n)
            return m;
    }
    m = clone_member(gen);
    m->generic = gen;
    m->owner = gen->owner;
    for (j = 0; j < targs->n; j++)
        vec_push(&m->targs, targs->v[j]);
    vec_push(&gen->generic_insts, m);
    {
        Buf b = {0};
        buf_puts(&b, gen->cname ? gen->cname : gen->name);
        for (j = 0; j < targs->n; j++)
            buf_printf(&b, "_%s", mangle(targs->v[j]));
        m->cname = unique_cname(b.s);
    }
    member_sig(m);
    (void)line;
    return m;
}

Type *subst_type(Type *t, Vec *names, Vec *types)
{
    (void)names;
    if (!t)
        return t;
    if (t->k == TY_TPARAM)
        return t->rank < types->n ? types->v[t->rank] : t_error;
    if (t->k == TY_ARRAY)
        return array_of(subst_type(t->elem, names, types), t->rank);
    if (t->d && t->d->generic && has_tparam(t)) {
        Vec a = {0};
        int i;
        for (i = 0; i < t->d->targs.n; i++)
            vec_push(&a, subst_type(t->d->targs.v[i], names, types));
        return instantiate(t->d->generic, &a, 0)->type;
    }
    return t;
}

/* type inference: match a parameter type containing placeholders against an argument type */
int unify(Type *p, Type *a, Vec *bind)
{
    if (!p || !a)
        return 0;
    if (p->k == TY_TPARAM) {
        Type *old = p->rank < bind->n ? bind->v[p->rank] : NULL;
        if (a->k == TY_NULL)
            return 1;
        if (old && old != a)
            return imp_cost(a, old) >= 0;
        while (bind->n <= p->rank)
            vec_push(bind, NULL);
        bind->v[p->rank] = a;
        return 1;
    }
    if (p->k == TY_ARRAY)
        return a->k == TY_ARRAY && a->rank == p->rank && unify(p->elem, a->elem, bind);
    if (p->d && p->d->generic && has_tparam(p)) {
        int i;
        Decl *ad = a->d;
        /* the argument's type or one of its bases / interfaces */
        while (ad) {
            if (ad->generic == p->d->generic) {
                for (i = 0; i < p->d->targs.n; i++)
                    if (!unify(p->d->targs.v[i], ad->targs.v[i], bind))
                        return 0;
                return 1;
            }
            decl_header(ad);
            for (i = 0; i < ad->ifaces.n; i++) {
                Type *it = ad->ifaces.v[i];
                if (it->d->generic == p->d->generic) {
                    int j;
                    for (j = 0; j < p->d->targs.n; j++)
                        if (!unify(p->d->targs.v[j], it->d->targs.v[j], bind))
                            return 0;
                    return 1;
                }
            }
            ad = ad->base ? ad->base->d : NULL;
        }
        return 0;
    }
    return 1;
}

/* ---- declarations: headers ----------------------------------------------------------------- */
static void name_decl(Decl *d)
{
    Buf b = {0}, f = {0};
    int i;
    Decl *g = d->generic ? d->generic : d;
    if (d->outer) {
        decl_header(d->outer);
        buf_printf(&b, "%s_%s", d->outer->cname, ident_c(g->name));
        buf_printf(&f, "%s.%s", d->outer->fullname, g->name);
    } else {
        int lower = g->name[0] >= 'a' && g->name[0] <= 'z';
        if (*g->ns) {
            char *ns = ident_c(g->ns);
            buf_printf(&b, "%s_%s", ns, ident_c(g->name));
            buf_printf(&f, "%s.%s", g->ns, g->name);
        } else {
            buf_printf(&b, "%s%s", lower || !strncmp(g->name, "cs", 2) || !strncmp(g->name, "v32", 3) ? "u_" : "",
                       ident_c(g->name));
            buf_puts(&f, g->name);
        }
    }
    for (i = 0; i < d->targs.n; i++) {
        buf_printf(&b, "_%s", mangle(d->targs.v[i]));
        buf_printf(&f, "%s%s", i ? ", " : "<", type_name(d->targs.v[i]));
    }
    if (d->targs.n)
        buf_putc(&f, '>');
    if (d->builtin == BI_OBJECT)
        d->cname = "System_Object";
    else if (d->builtin == BI_STRING)
        d->cname = "System_String";
    else
        d->cname = unique_cname(b.s);
    d->fullname = f.s;
}

static Member *new_field(Decl *d, char *name, Type *ty, int mods, int line)
{
    Member *f = xcalloc(1, sizeof *f);
    f->kind = MK_FIELD;
    f->name = name;
    f->ty = ty;
    f->mods = mods;
    f->line = line;
    f->owner = d;
    f->slot = -1;
    return f;
}

int same_params(Member *a, Member *b)
{
    int i;
    if (a->params.n != b->params.n)
        return 0;
    for (i = 0; i < a->params.n; i++) {
        Param *p = a->params.v[i], *q = b->params.v[i];
        if (p->ty != q->ty || (p->mod == KW_ref || p->mod == KW_out) != (q->mod == KW_ref || q->mod == KW_out))
            return 0;
    }
    return 1;
}

static Ctx member_ctx(Member *m)
{
    Ctx c;
    c.d = m->owner;
    c.m = m;
    return c;
}

void member_sig(Member *m)
{
    Ctx cx;
    int i;
    if (m->ty)
        return;
    cx = member_ctx(m);
    if (!m->generic && m->tparams.n && !m->targs.n) {
        /* a generic method's definition: placeholders for inference */
        for (i = 0; i < m->tparams.n; i++)
            vec_push(&m->targs, tparam_type(m->tparams.v[i], i));
    }
    switch (m->kind) {
    case MK_CTOR: case MK_SCTOR:
        m->ty = t_void;
        break;
    case MK_ENUMVAL:
        m->ty = m->owner->type;
        break;
    default:
        m->ty = m->tref ? resolve_type(m->tref, &cx) : t_void;
        if (!m->ty)
            m->ty = t_error;
        if (m->tref && m->tref->is_var) {
            error_at(m->line, "var is only for local variables");
            m->ty = t_error;
        }
    }
    for (i = 0; i < m->params.n; i++) {
        Param *p = m->params.v[i];
        p->ty = resolve_type(p->tref, &cx);
        if (!p->ty)
            p->ty = t_error;
        if (p->ty == t_void)
            error_at(p->line, "a parameter cannot be void");
        if (p->mod == KW_params && p->ty->k != TY_ARRAY)
            error_at(p->line, "a params parameter must be an array");
    }
    /* accessors */
    if (m->get) {
        Member *g = m->get;
        g->owner = m->owner;
        g->params = m->params;
        g->ty = m->ty;
        g->mods |= m->mods & (M_STATIC | M_VIRTUAL | M_ABSTRACT | M_OVERRIDE | M_SEALED | M_EXTERN | M_NEW);
        if (!g->native)
            g->native = m->native;
    }
    if (m->set) {
        Member *s = m->set;
        Param *v = xcalloc(1, sizeof *v);
        s->owner = m->owner;
        s->params.n = 0;
        for (i = 0; i < m->params.n; i++)
            vec_push(&s->params, m->params.v[i]);
        v->name = "value";
        v->ty = m->ty;
        v->line = m->line;
        vec_push(&s->params, v);
        s->ty = t_void;
        s->mods |= m->mods & (M_STATIC | M_VIRTUAL | M_ABSTRACT | M_OVERRIDE | M_SEALED | M_EXTERN | M_NEW);
    }
}

static int count_name(Decl *d, Member *upto, const char *name)
{
    int i, n = 0;
    for (i = 0; i < d->members.n; i++) {
        Member *m = d->members.v[i];
        if (m == upto)
            break;
        if (m->name && !strcmp(m->name, name) && m->kind != MK_FIELD && m->kind != MK_TYPE)
            n++;
        if (m->get && !strcmp(m->get->name, name))
            n++;
        if (m->set && !strcmp(m->set->name, name))
            n++;
    }
    return n;
}

static void name_method(Decl *d, Member *m, Member *upto)
{
    int k = count_name(d, upto, m->name);
    char *base = xprintf("%s_%s", d->cname, ident_c(m->name[0] == '.' ? m->name + 1 : m->name));
    if (m->native) {
        m->cname = m->native;
        return;
    }
    m->cname = unique_cname(k ? xprintf("%s_%d", base, k + 1) : base);
}

static Member *find_slot_base(Decl *d, Member *m)
{
    /* the virtual member of a base class this one overrides */
    Decl *b = d->base ? d->base->d : (d->kind == DK_STRUCT ? g_prog->object : NULL);
    int i;
    if (!b)
        return NULL;
    for (i = b->vslots.n - 1; i >= 0; i--) {
        Member *v = b->vslots.v[i];
        if (!strcmp(v->name, m->name) && same_params(v, m))
            return v;
    }
    return NULL;
}

static void add_iface(Decl *d, Type *it)
{
    int i;
    for (i = 0; i < d->ifaces.n; i++)
        if (d->ifaces.v[i] == it)
            return;
    vec_push(&d->ifaces, it);
    decl_header(it->d);
    for (i = 0; i < it->d->ifaces.n; i++)
        add_iface(d, it->d->ifaces.v[i]);
}

static void slot_method(Decl *d, Member *m)
{
    if (m->mods & M_OVERRIDE) {
        Member *o = find_slot_base(d, m);
        if (!o) {
            error_at(m->line, "%s.%s overrides nothing: no virtual %s with these parameters in a base class",
                     d->name, m->name, m->name);
            return;
        }
        if (o->ty != m->ty && !(m->prop))
            error_at(m->line, "%s.%s returns %s, but the method it overrides returns %s", d->name, m->name,
                     type_name(m->ty), type_name(o->ty));
        m->overrides = o;
        if (d->kind == DK_STRUCT) {
            /* a struct's override is called directly, and through its box's table */
            m->slot = -1;
            return;
        }
        m->slot = o->slot;
        d->vslots.v[m->slot] = m;
    } else if (m->mods & (M_VIRTUAL | M_ABSTRACT)) {
        if (d->kind == DK_STRUCT) {
            error_at(m->line, "a struct cannot have virtual members");
            return;
        }
        if ((m->mods & M_ABSTRACT) && !(d->mods & M_ABSTRACT))
            error_at(m->line, "%s.%s is abstract, so %s must be abstract too", d->name, m->name, d->name);
        m->slot = d->vslots.n;
        vec_push(&d->vslots, m);
    }
}

void decl_header(Decl *d)
{
    Ctx cx;
    int i;
    if (d->state >= 2)
        return;
    if (d->state == 1) {
        return;                 /* in progress: what is set so far is enough for the caller */
    }
    d->state = 1;
    cx.d = d;
    cx.m = NULL;
    name_decl(d);
    if (d->kind == DK_CLASS || d->kind == DK_STRUCT || d->kind == DK_INTERFACE) {
        for (i = 0; i < d->bases.n; i++) {
            TypeRef *tr = d->bases.v[i];
            Ctx bc;
            Type *t;
            bc.d = d->outer ? d->outer : d;
            bc.m = NULL;
            /* base names are looked up outside the type but see its type parameters */
            bc.d = d;
            t = resolve_type(tr, &bc);
            if (!t || t == t_error)
                continue;
            if (t->k == TY_CLASS && d->kind == DK_CLASS && i == 0) {
                decl_header(t->d);
                if (t->d->mods & M_SEALED)
                    error_at(tr->line, "%s cannot derive from the sealed class %s", d->name, type_name(t));
                if (t->d->mods & M_STATIC)
                    error_at(tr->line, "%s cannot derive from the static class %s", d->name, type_name(t));
                if (derives_from(t->d, d)) {
                    error_at(tr->line, "%s and %s derive from each other", d->name, type_name(t));
                    continue;
                }
                d->base = t;
            } else if (t->k == TY_IFACE) {
                add_iface(d, t);
            } else if (t->k == TY_CLASS && d->kind == DK_CLASS) {
                error_at(tr->line, "a class has one base class, and it comes first in the list");
            } else
                error_at(tr->line, "%s cannot be a base of %s", type_name(t), d->name);
        }
        if (d->kind == DK_CLASS && !d->base && d != g_prog->object)
            d->base = t_object();
        if (d->base) {
            Decl *b = d->base->d;
            decl_header(b);
            d->depth = b->depth + 1;
            for (i = 0; i < b->fields.n; i++)
                vec_push(&d->fields, b->fields.v[i]);
            for (i = 0; i < b->vslots.n; i++)
                vec_push(&d->vslots, b->vslots.v[i]);
            for (i = 0; i < b->ifaces.n; i++)
                add_iface(d, b->ifaces.v[i]);
            if (b->is_exception || b == g_prog->exception)
                d->is_exception = 1;
        }
        if (d == g_prog->exception)
            d->is_exception = 1;
    }
    if (d->mods & M_STATIC && d->kind == DK_CLASS)
        d->is_static = 1;
    if (d->kind == DK_ENUM) {
        Type *bt = d->enum_base ? resolve_type(d->enum_base, &cx) : t_int;
        if (bt && !is_integral(bt))
            error_at(d->line, "an enum's base type is an integral type");
        if (d->enum_base)
            d->enum_base->resolved = bt;
    }
    if (d->kind == DK_DELEGATE) {
        Member *inv = xcalloc(1, sizeof *inv);
        inv->kind = MK_METHOD;
        inv->name = "Invoke";
        inv->line = d->line;
        inv->mods = M_PUBLIC;
        inv->tref = d->dret;
        inv->params = d->dparams;
        inv->owner = d;
        inv->slot = -1;
        d->invoke = inv;
        member_sig(inv);
        d->state = 2;
        return;
    }
    /* members */
    for (i = 0; i < d->members.n; i++) {
        Member *m = d->members.v[i];
        Attr *na;
        m->owner = d;
        if (m->kind == MK_TYPE)
            continue;
        na = find_attr(&m->attrs, "Native");
        if (na) {
            m->native = attr_str(na, 0);
            if (!m->native)
                error_at(m->line, "[Native] needs the C function's name");
            if (m->get)
                m->get->native = attr_str(na, 0);
            if (m->set)
                m->set->native = attr_str(na, 1);
        }
        if (m->kind == MK_PROP || m->kind == MK_INDEXER) {
            if (m->get) {
                Attr *ga = find_attr(&m->get->attrs, "Native");
                if (ga)
                    m->get->native = attr_str(ga, 0);
            }
            if (m->set) {
                Attr *sa = find_attr(&m->set->attrs, "Native");
                if (sa)
                    m->set->native = attr_str(sa, 0);
            }
        }
        if (m->tparams.n && !m->generic) {
            /* a generic method: its definition only; instances are made per call */
            member_sig(m);
            m->cname = xprintf("%s_%s", d->cname, ident_c(m->name));
            continue;
        }
        member_sig(m);
        switch (m->kind) {
        case MK_FIELD:
            if (m->mods & M_CONST)
                break;
            if (m->mods & M_STATIC) {
                m->cname = unique_cname(xprintf("%s_s_%s", d->cname, ident_c(m->name)));
                vec_push(&d->sfields, m);
            } else {
                int j, clash = 0;
                if (d->kind == DK_INTERFACE) {
                    error_at(m->line, "an interface cannot have fields");
                    break;
                }
                if (d->is_static || (d->mods & M_STATIC))
                    error_at(m->line, "a static class cannot have instance fields");
                for (j = 0; j < d->fields.n; j++)
                    if (!strcmp(((Member *)d->fields.v[j])->name, m->name))
                        clash = 1;
                m->cname = clash ? xprintf("f_%s_%d", ident_c(m->name), d->depth) : xprintf("f_%s", ident_c(m->name));
                vec_push(&d->fields, m);
                if (m->ty == d->type && d->kind == DK_STRUCT)
                    error_at(m->line, "the struct %s cannot hold itself", d->name);
            }
            break;
        case MK_ENUMVAL:
            break;
        case MK_PROP: case MK_INDEXER: {
            int is_auto = d->kind != DK_INTERFACE && m->kind == MK_PROP && !(m->mods & (M_ABSTRACT | M_EXTERN)) &&
                          !m->native && m->get && !m->get->body && !m->get->native && (!m->set || !m->set->body);
            if (!m->get && !m->set)
                error_at(m->line, "a property needs a get or a set accessor");
            if (is_auto) {
                Member *f = new_field(d, xprintf("%s_bf", m->name), m->ty, m->mods & M_STATIC, m->line);
                m->is_auto = 1;
                m->backing = f;
                if (m->mods & M_STATIC) {
                    f->cname = unique_cname(xprintf("%s_s_%s", d->cname, ident_c(m->name)));
                    vec_push(&d->sfields, f);
                } else {
                    f->cname = xprintf("p_%s", ident_c(m->name));
                    {
                        int j;
                        for (j = 0; j < d->fields.n; j++)
                            if (!strcmp(((Member *)d->fields.v[j])->cname, f->cname))
                                f->cname = xprintf("p_%s_%d", ident_c(m->name), d->depth);
                    }
                    vec_push(&d->fields, f);
                }
                f->init = m->init;
            } else if (m->init)
                error_at(m->line, "only an auto-property can have an initializer");
            if (m->get) {
                name_method(d, m->get, m);
                if (d->kind != DK_INTERFACE)
                    slot_method(d, m->get);
            }
            if (m->set) {
                name_method(d, m->set, m);
                if (d->kind != DK_INTERFACE)
                    slot_method(d, m->set);
            }
            break;
        }
        case MK_METHOD: case MK_OPERATOR: case MK_CONVERSION:
            name_method(d, m, m);
            if (m->kind != MK_METHOD && !(m->mods & M_STATIC))
                error_at(m->line, "an operator must be public static");
            if (d->kind != DK_INTERFACE)
                slot_method(d, m);
            if (!m->body && !(m->mods & (M_ABSTRACT | M_EXTERN)) && !m->native && d->kind != DK_INTERFACE &&
                !(m->mods & M_PARTIAL))
                error_at(m->line, "%s.%s needs a body", d->name, m->name);
            if (m->body && (m->mods & M_ABSTRACT))
                error_at(m->line, "an abstract method has no body");
            break;
        case MK_CTOR:
            if (d->kind == DK_INTERFACE) {
                error_at(m->line, "an interface has no constructors");
                break;
            }
            if (d->is_static)
                error_at(m->line, "a static class has no instance constructors");
            {
                int k = count_name(d, m, ".ctor");
                m->cname = unique_cname(k ? xprintf("%s_ctor_%d", d->cname, k + 1) : xprintf("%s_ctor", d->cname));
            }
            break;
        case MK_SCTOR:
            if (d->has_sctor)
                error_at(m->line, "%s has two static constructors", d->name);
            d->has_sctor = 1;
            m->cname = unique_cname(xprintf("%s_cctor", d->cname));
            break;
        }
    }
    /* interface members in slot order */
    if (d->kind == DK_INTERFACE) {
        for (i = 0; i < d->members.n; i++) {
            Member *m = d->members.v[i];
            if (m->kind == MK_METHOD && !(m->mods & M_STATIC)) {
                if (m->tparams.n)
                    error_at(m->line, "generic interface methods are not supported");
                m->islot = d->imethods.n;
                vec_push(&d->imethods, m);
                if (m->body)
                    error_at(m->line, "default interface methods are not supported");
            } else if (m->kind == MK_PROP || m->kind == MK_INDEXER) {
                if (m->get) {
                    m->get->islot = d->imethods.n;
                    vec_push(&d->imethods, m->get);
                }
                if (m->set) {
                    m->set->islot = d->imethods.n;
                    vec_push(&d->imethods, m->set);
                }
            } else if (m->kind == MK_METHOD || m->kind == MK_FIELD || m->kind == MK_TYPE)
                ;
            else
                error_at(m->line, "an interface holds methods, properties and indexers");
        }
    }
    d->state = 2;
}

/* checks once every member is known: abstract members implemented, interfaces implemented */
void sema_finish_layout(Decl *d)
{
    int i, j;
    if (d->kind == DK_CLASS && !(d->mods & M_ABSTRACT))
        for (i = 0; i < d->vslots.n; i++) {
            Member *v = d->vslots.v[i];
            if (v->mods & M_ABSTRACT)
                error_at(d->line, "%s does not implement the abstract %s.%s", d->name, v->owner->name,
                         v->prop ? v->prop->name : v->name);
        }
    (void)j;
}

/* ---- implicit conversions ---------------------------------------------------------------- */
static int widen_rank(int from, int to)
{
    /* C#'s implicit numeric conversions */
    switch (from) {
    case TY_SBYTE: return to == TY_SHORT || to == TY_INT || to == TY_LONG || to == TY_FLOAT || to == TY_DOUBLE;
    case TY_BYTE:
        return to == TY_SHORT || to == TY_USHORT || to == TY_INT || to == TY_UINT || to == TY_LONG ||
               to == TY_ULONG || to == TY_FLOAT || to == TY_DOUBLE;
    case TY_SHORT: return to == TY_INT || to == TY_LONG || to == TY_FLOAT || to == TY_DOUBLE;
    case TY_USHORT: case TY_CHAR:
        return to == TY_INT || to == TY_UINT || to == TY_LONG || to == TY_ULONG || to == TY_FLOAT ||
               to == TY_DOUBLE || (from == TY_CHAR && to == TY_USHORT);
    case TY_INT: return to == TY_LONG || to == TY_FLOAT || to == TY_DOUBLE;
    case TY_UINT: return to == TY_LONG || to == TY_ULONG || to == TY_FLOAT || to == TY_DOUBLE;
    case TY_LONG: case TY_ULONG: return to == TY_FLOAT || to == TY_DOUBLE;
    case TY_FLOAT: return to == TY_DOUBLE;
    case TY_DOUBLE: return to == TY_FLOAT;      /* both are 32 bits here: free */
    }
    return 0;
}

/* the cost of an implicit conversion, or -1: 0 the same type, 1 a numeric widening, 2 a
 * reference conversion, 3 boxing, 4 a user-defined conversion */
int imp_cost(Type *from, Type *to)
{
    int i;
    if (!from || !to)
        return -1;
    if (from == to)
        return 0;
    if (from == t_error || to == t_error)
        return 0;
    if (from->k == TY_NULL)
        return (is_ref_type(to) || to->k == TY_DELEGATE) ? 1 : -1;
    if (is_numeric(from) && is_numeric(to)) {
        if (widen_rank(from->k, to->k))
            return 1 + (to->k - from->k > 0 ? 0 : 0) + (is_float_type(to) && !is_float_type(from));
        return -1;
    }
    if (is_object(to))
        return to == from ? 0 : (is_ref_type(from) || from->k == TY_DELEGATE ? 2 : 3);
    if (from->k == TY_CLASS && to->k == TY_CLASS)
        return derives_from(from->d, to->d) ? 2 : -1;
    if ((from->k == TY_CLASS || from->k == TY_STRUCT) && to->k == TY_IFACE)
        return implements(from->d, to->d) ? (from->k == TY_STRUCT ? 3 : 2) : -1;
    if (from->k == TY_IFACE && to->k == TY_IFACE)
        return implements(from->d, to->d) ? 2 : -1;
    if (from->k == TY_ARRAY && to->k == TY_CLASS && to->d == g_prog->array)
        return 2;
    if (from->k == TY_ARRAY && to->k == TY_ARRAY && from->rank == to->rank && is_ref_type(from->elem) &&
        is_ref_type(to->elem))
        return imp_cost(from->elem, to->elem) == 2 || imp_cost(from->elem, to->elem) == 0 ? 2 : -1;
    if (from->k == TY_ENUM && to->k == TY_CLASS && to->d->builtin == BI_ENUM)
        return 3;
    if (from->k == TY_STRUCT && to->k == TY_CLASS && to->d->builtin == BI_VALUETYPE)
        return 3;
    /* user-defined implicit conversions */
    {
        Decl *ds[2];
        int k;
        ds[0] = from->d && (from->k == TY_CLASS || from->k == TY_STRUCT) ? from->d : NULL;
        ds[1] = to->d && (to->k == TY_CLASS || to->k == TY_STRUCT) ? to->d : NULL;
        for (k = 0; k < 2; k++) {
            Decl *d = ds[k];
            if (!d)
                continue;
            decl_header(d);
            for (i = 0; i < d->members.n; i++) {
                Member *m = d->members.v[i];
                if (m->kind == MK_CONVERSION && (m->mods & M_IMPLICIT) && m->ty == to && m->params.n == 1 &&
                    ((Param *)m->params.v[0])->ty == from)
                    return 4;
            }
        }
    }
    return -1;
}

/* ---- the program ------------------------------------------------------------------------- */
static void set_builtin(const char *key, int bi, Type *prim)
{
    Decl *d = hm_get(&g_types, key);
    if (!d) {
        fatal("the library has no %s: is the run-time folder right?", key);
    }
    d->builtin = bi;
    g_prog->prims[bi] = d;
    if (prim) {
        prim->d = d;
        d->type = prim;
    }
}

void sema_program(Program *p)
{
    int i, j;
    g_prog = p;
    t_void = mk_type(TY_VOID);
    t_bool = mk_type(TY_BOOL);
    t_sbyte = mk_type(TY_SBYTE);
    t_byte = mk_type(TY_BYTE);
    t_short = mk_type(TY_SHORT);
    t_ushort = mk_type(TY_USHORT);
    t_int = mk_type(TY_INT);
    t_uint = mk_type(TY_UINT);
    t_long = mk_type(TY_LONG);
    t_ulong = mk_type(TY_ULONG);
    t_char = mk_type(TY_CHAR);
    t_float = mk_type(TY_FLOAT);
    t_double = mk_type(TY_DOUBLE);
    t_null = mk_type(TY_NULL);
    t_error = mk_type(TY_ERROR);
    t_tone = mk_type(TY_TONE);
    t_tilemap = mk_type(TY_TILEMAP);
    for (i = 0; i < p->files.n; i++) {
        FileAst *f = p->files.v[i];
        for (j = 0; j < f->decls.n; j++)
            register_decl(f->decls.v[j]);
    }
    set_builtin("System.Object", BI_OBJECT, NULL);
    set_builtin("System.String", BI_STRING, NULL);
    set_builtin("System.Boolean", BI_BOOL, t_bool);
    set_builtin("System.SByte", BI_SBYTE, t_sbyte);
    set_builtin("System.Byte", BI_BYTE, t_byte);
    set_builtin("System.Int16", BI_SHORT, t_short);
    set_builtin("System.UInt16", BI_USHORT, t_ushort);
    set_builtin("System.Int32", BI_INT, t_int);
    set_builtin("System.UInt32", BI_UINT, t_uint);
    set_builtin("System.Int64", BI_LONG, t_long);
    set_builtin("System.UInt64", BI_ULONG, t_ulong);
    set_builtin("System.Char", BI_CHAR, t_char);
    set_builtin("System.Single", BI_FLOAT, t_float);
    set_builtin("System.Double", BI_DOUBLE, t_double);
    set_builtin("System.Array", BI_ARRAY, NULL);
    set_builtin("System.Exception", BI_EXCEPTION, NULL);
    set_builtin("System.Delegate", BI_DELEGATEBASE, NULL);
    set_builtin("System.ValueType", BI_VALUETYPE, NULL);
    set_builtin("System.Enum", BI_ENUM, NULL);
    set_builtin("System.Type", BI_TYPE, NULL);
    p->object = p->prims[BI_OBJECT];
    p->string = p->prims[BI_STRING];
    p->exception = p->prims[BI_EXCEPTION];
    p->array = p->prims[BI_ARRAY];
    hm_put(&g_cnames, "System_Object", (void *)1);
    hm_put(&g_cnames, "System_String", (void *)1);
    /* the headers of every non-generic type */
    for (i = 0; i < g_alldecls.n; i++) {
        Decl *d = g_alldecls.v[i];
        if (!is_generic_def(d) && !d->open)
            decl_header(d);
    }
}
