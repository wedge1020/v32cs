/* expr.c -- expressions: each is typed and translated to C in one walk. A translated
 * expression is an X: a value, a C lvalue, a property or indexer still to be read or
 * written, a method group still to be called, a type or a namespace. */
#include <stdlib.h>
#include <string.h>
#include "emit_int.h"

static X xv(Type *t, char *c)
{
    X x;
    memset(&x, 0, sizeof x);
    x.k = XV;
    x.t = t;
    x.c = c;
    return x;
}

static X xl(Type *t, char *c)
{
    X x = xv(t, c);
    x.k = XL;
    return x;
}

static X xerr(void) { return xv(t_error, "0"); }

static X xconst_i(Type *t, long long v)
{
    X x;
    if (t->k == TY_LONG)
        x = xv(t, xprintf("%lldLL", v));
    else if (t->k == TY_ULONG)
        x = xv(t, xprintf("%lluULL", (unsigned long long)v));
    else if (t->k == TY_UINT)
        x = xv(t, xprintf("%lluu", (unsigned long long)(v & 0xFFFFFFFFLL)));
    else if (v == -2147483648LL)
        x = xv(t, "(-2147483647 - 1)");
    else
        x = xv(t, v < 0 ? xprintf("(%lld)", v) : xprintf("%lld", v));
    x.cst = 1;
    x.iv = v;
    return x;
}

static char *fmt_float(double v)
{
    char *s = xprintf("%.9g", v);
    if (v != v || v > 3.4028235677973366e38 || v < -3.4028235677973366e38)      /* C has no literal for these */
        return xprintf("cs_float_bits(%s)", v != v ? "0x7FC00000" : v > 0 ? "0x7F800000" : "(int)0xFF800000");
    if (!strchr(s, '.') && !strchr(s, 'e') && !strchr(s, 'n') && !strchr(s, 'i'))
        s = xprintf("%s.0", s);
    return xprintf("%sf", s);
}

static X xconst_f(Type *t, double v)
{
    X x = xv(t, v < 0 ? xprintf("(%s)", fmt_float(v)) : fmt_float(v));
    x.cst = 2;
    x.fv = v;
    return x;
}

static X xconst_s(int *s, int n)
{
    X x = xv(t_string(), lit_string(s, n));
    x.cst = 3;
    x.sv = s;
    x.slen = n;
    return x;
}

int is_simple(const char *c)
{
    const char *p = c;
    int depth = 0;
    if (!c || !*c)
        return 0;
    while (p[0] == '(' && p[1] == '*') {
        p += 2;
        depth++;
    }
    if (*p >= '0' && *p <= '9')
        return !strpbrk(p, "()+-*/");
    for (; *p; p++) {
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '_' ||
            *p == '.')
            continue;
        if (p[0] == '-' && p[1] == '>') {
            p++;
            continue;
        }
        if (*p == ')' && depth > 0) {
            depth--;
            continue;
        }
        return 0;
    }
    return depth == 0;
}

char *self_c(Fn *f)
{
    f->uses_this = 1;
    return "self";
}

char *zero_value(Type *t)
{
    if (!t)
        return "0";
    switch (t->k) {
    case TY_STRUCT: need_decl(t->d); return xprintf("((%s){0})", t->d->cname);
    case TY_DELEGATE: return "((cs_delegate){0, 0})";
    case TY_FLOAT: case TY_DOUBLE: return "0.0f";
    case TY_LONG: case TY_ULONG: return "0LL";
    default:
        if (is_ref_type(t))
            return xprintf("((%s)0)", ctype(t));
        return "0";
    }
}

char *narrow(Type *t, char *c)
{
    switch (t->k) {
    case TY_BYTE: return xprintf("((%s) & 255)", c);
    case TY_USHORT: case TY_CHAR: return xprintf("((%s) & 65535)", c);
    case TY_SBYTE: return xprintf("((int)((unsigned)(%s) << 24) >> 24)", c);
    case TY_SHORT: return xprintf("((int)((unsigned)(%s) << 16) >> 16)", c);
    case TY_BOOL: return xprintf("((%s) != 0)", c);
    }
    return c;
}

/* ---- member lookup ------------------------------------------------------------------------ */
static int overridden_by(Member *later, Member *m)
{
    Member *o;
    for (o = later->overrides; o; o = o->overrides)
        if (o == m)
            return 1;
    return 0;
}

static Decl *base_decl(Decl *d)
{
    decl_header(d);
    return d->base ? d->base->d : NULL;
}

static Member *scan_decl(Decl *c, const char *name, Vec *methods)
{
    int i, j;
    decl_header(c);
    for (i = 0; i < c->members.n; i++) {
        Member *m = c->members.v[i];
        if (m->kind == MK_TYPE) {
            if (!strcmp(m->nested->name, name) && !methods->n)
                return m;
            continue;
        }
        if (!m->name || strcmp(m->name, name))
            continue;
        if (m->kind == MK_METHOD) {
            int skip = 0;
            for (j = 0; j < methods->n; j++) {
                Member *x = methods->v[j];
                if (overridden_by(x, m) || (same_params(x, m) && x->tparams.n == m->tparams.n))
                    skip = 1;
            }
            if (!skip)
                vec_push(methods, m);
        } else if (m->kind == MK_FIELD || m->kind == MK_PROP || m->kind == MK_ENUMVAL) {
            if (!methods->n)
                return m;
        }
    }
    return NULL;
}

Member *find_member_in(Decl *d, const char *name, Vec *methods)
{
    Decl *c;
    Member *m;
    int guard = 0, i;
    for (c = d; c && guard++ < 100; c = base_decl(c)) {
        m = scan_decl(c, name, methods);
        if (m)
            return m;
    }
    decl_header(d);
    if (d->kind == DK_INTERFACE) {
        for (i = 0; i < d->ifaces.n; i++) {
            m = scan_decl(((Type *)d->ifaces.v[i])->d, name, methods);
            if (m)
                return m;
        }
        if (!methods->n)
            return scan_decl(g_prog->object, name, methods);
    }
    if ((d->kind == DK_STRUCT || d->kind == DK_ENUM || d->kind == DK_DELEGATE) && !methods->n && d != g_prog->object)
        return scan_decl(g_prog->object, name, methods);
    return NULL;
}

static Member *find_indexer(Decl *d)
{
    Decl *c;
    int i, guard = 0;
    for (c = d; c && guard++ < 100; c = base_decl(c))
        for (i = 0; i < c->members.n; i++) {
            Member *m = c->members.v[i];
            if (m->kind == MK_INDEXER)
                return m;
        }
    decl_header(d);
    if (d->kind == DK_INTERFACE)
        for (i = 0; i < d->ifaces.n; i++) {
            Member *m = find_indexer(((Type *)d->ifaces.v[i])->d);
            if (m)
                return m;
        }
    return NULL;
}

/* ---- constants ---------------------------------------------------------------------------- */
int const_value(Member *m, X *out)
{
    Fn cf;
    X x;
    if (m->cstate == 1) {
        error_at(m->line, "the constant %s depends on itself", m->name);
        return 0;
    }
    if (m->cstate == 2) {
        memset(out, 0, sizeof *out);
        if (m->cval_str)
            *out = xconst_s(m->cstr, m->cslen);
        else if (is_float_type(m->ty))
            *out = xconst_f(m->ty, m->cfval);
        else if (m->ty->k == TY_ENUM) {
            *out = xconst_i(t_int, m->cval);
            out->t = m->ty;
        } else if (is_ref_type(m->ty)) {
            *out = xv(m->ty, zero_value(m->ty));
            out->cst = 0;
        } else
            *out = xconst_i(m->ty, m->cval);
        return 1;
    }
    m->cstate = 1;
    memset(&cf, 0, sizeof cf);
    cf.d = m->owner;
    cf.cx.d = m->owner;
    cf.is_static = 1;
    member_sig(m);
    if (m->kind == MK_ENUMVAL) {
        Decl *d = m->owner;
        int i;
        long long v = 0;
        Type *bt = d->enum_base && d->enum_base->resolved ? d->enum_base->resolved : t_int;
        if (m->init) {
            x = ex(&cf, m->init, bt);
            if (x.cst == 1)
                v = x.iv;
            else if (x.t != t_error)
                error_at(m->line, "an enum value must be a constant");
        } else {
            /* the previous value plus one */
            Member *prev = NULL;
            for (i = 0; i < d->members.n; i++) {
                if (d->members.v[i] == m)
                    break;
                if (((Member *)d->members.v[i])->kind == MK_ENUMVAL)
                    prev = d->members.v[i];
            }
            if (prev) {
                X px;
                if (const_value(prev, &px))
                    v = px.iv + 1;
            }
        }
        m->cval = v;
    } else {
        if (!m->init) {
            error_at(m->line, "a constant needs a value");
            m->cstate = 2;
            return 0;
        }
        x = ex(&cf, m->init, m->ty);
        if (x.cst == 3 && is_string(m->ty)) {
            m->cval_str = 1;
            m->cstr = x.sv;
            m->cslen = x.slen;
        } else if (x.cst == 2 || (x.cst == 1 && is_float_type(m->ty))) {
            m->cfval = x.cst == 2 ? x.fv : (double)x.iv;
            if (!is_float_type(m->ty))
                error_at(m->line, "cannot convert %s to %s", type_name(x.t), type_name(m->ty));
        } else if (x.cst == 1) {
            m->cval = x.iv;
            if (is_integral(m->ty) && !int_fits(x.iv, m->ty) && !(x.hex && m->ty == t_int && int_fits(x.iv, t_uint)))
                error_at(m->line, "the value %lld does not fit in %s", x.iv, type_name(m->ty));
            if (x.hex && m->ty == t_int)
                m->cval = (int)x.iv;
        } else if (x.t->k == TY_NULL && is_ref_type(m->ty)) {
            m->cval = 0;
        } else if (x.t != t_error)
            error_at(m->line, "the value of a constant must be known when compiling");
    }
    m->cstate = 2;
    return const_value(m, out);
}

/* ---- conversions -------------------------------------------------------------------------- */
static char *cast_ref(Type *to, char *c)
{
    return xprintf("((%s)(%s))", ctype(to), c);
}

static Member *find_conversion(Type *from, Type *to, int expl)
{
    Decl *ds[2];
    int k, i;
    ds[0] = from && from->d && (from->k == TY_CLASS || from->k == TY_STRUCT) ? from->d : NULL;
    ds[1] = to && to->d && (to->k == TY_CLASS || to->k == TY_STRUCT) ? to->d : NULL;
    for (k = 0; k < 2; k++) {
        Decl *d = ds[k];
        if (!d)
            continue;
        decl_header(d);
        for (i = 0; i < d->members.n; i++) {
            Member *m = d->members.v[i];
            if (m->kind == MK_CONVERSION && (expl || (m->mods & M_IMPLICIT)) && m->ty == to && m->params.n == 1 &&
                ((Param *)m->params.v[0])->ty == from)
                return m;
        }
    }
    return NULL;
}

static char *method_to_delegate(Fn *f, X *x, Type *dt, int line);
static char *lambda_to_delegate(Fn *f, Node *n, Type *dt);
static int g_alloc_quiet;       /* arguments: warned about once the callee is known */
static void alloc_warning(Fn *f, int line);

char *box_value(Fn *f, Type *t, char *c)
{
    return xprintf("%s%s(%s)", box_fn(t), f && f->ntmp < 0 ? "" : "", c);
}

char *cvt(Fn *f, X *x, Type *to, int line, int expl)
{
    Type *from = x->t;
    char *c;
    if (!to || to == t_error || from == t_error)
        return x->k == XV || x->k == XL ? x->c : "0";
    if (x->k == XLAM) {
        if (to->k != TY_DELEGATE) {
            error_at(line, "a lambda converts only to a delegate type, not %s", type_name(to));
            return "0";
        }
        return lambda_to_delegate(f, x->n, to);
    }
    if (x->k == XM) {
        if (to->k != TY_DELEGATE) {
            error_at(line, "%s is a method: call it with ( )", ((Member *)x->cands.v[0])->name);
            return "0";
        }
        return method_to_delegate(f, x, to, line);
    }
    c = val(f, x);
    from = x->t;
    if (from == to || from == t_error)
        return c;
    if (to == t_void)
        return c;
    if (from->k == TY_NULL) {
        if (is_ref_type(to))
            return zero_value(to);
        if (to->k == TY_DELEGATE)
            return "((cs_delegate){0, 0})";
        error_at(line, "null cannot be a %s (only references can be null)", type_name(to));
        return zero_value(to);
    }
    /* constants: an int constant fits a smaller integral type; 0 converts to any enum */
    if (x->cst == 1 && is_integral(from) && is_integral(to) && !is_long_type(from)) {
        if (int_fits(x->iv, to) || expl)
            return expl ? narrow(to, xprintf("(%s)(%s)", ctype(to), c)) : xconst_i(to, x->iv).c;
        if (x->hex && to->k == TY_INT && int_fits(x->iv, t_uint))
            return xprintf("(int)%s", c);
    }
    if (x->cst == 1 && x->iv == 0 && to->k == TY_ENUM && is_integral(from))
        return "0";
    if (is_numeric(from) && is_numeric(to)) {
        int imp = imp_cost(from, to) >= 0;
        if (!imp && !expl) {
            error_at(line, "cannot convert %s to %s without a cast", type_name(from), type_name(to));
            return c;
        }
        if (is_float_type(from) && is_float_type(to))
            return c;
        if (imp)
            return xprintf("(%s)(%s)", ctype(to), c);
        if (is_float_type(from) && is_integral(to))
            return narrow(to, xprintf("(%s)(%s)", to->k == TY_UINT ? "unsigned" : ctype(to), c));
        return narrow(to, xprintf("(%s)(%s)", ctype(to), c));
    }
    if (from->k == TY_ENUM && (is_integral(to) || to->k == TY_ENUM)) {
        if (!expl) {
            error_at(line, "cannot convert %s to %s without a cast", type_name(from), type_name(to));
            return c;
        }
        return narrow(to, c);
    }
    if (is_numeric(from) && to->k == TY_ENUM) {
        if (!expl) {
            error_at(line, "cannot convert %s to %s without a cast", type_name(from), type_name(to));
            return c;
        }
        return xprintf("(%s)(%s)", ctype(to), c);
    }
    /* references */
    if (is_ref_type(from) && is_ref_type(to)) {
        int cost = imp_cost(from, to);
        if (cost >= 0)
            return cast_ref(to, c);
        if (!expl) {
            error_at(line, "cannot convert %s to %s without a cast", type_name(from), type_name(to));
            return c;
        }
        if (to->k == TY_CLASS || to->k == TY_IFACE) {
            if (is_object(to))
                return cast_ref(to, c);
            need_desc(to->d);
            return xprintf("((%s)cs_cast((cs_object *)(%s), %s))", ctype(to), c, desc_ref(to->d));
        }
        if (to->k == TY_ARRAY)
            return xprintf("((cs_array *)cs_cast((cs_object *)(%s), &cs_array_type))", c);
        error_at(line, "cannot convert %s to %s", type_name(from), type_name(to));
        return c;
    }
    /* boxing */
    if ((is_prim(from) || from->k == TY_STRUCT || from->k == TY_ENUM) &&
        (is_object(to) || to->k == TY_IFACE ||
         (to->k == TY_CLASS && (to->d->builtin == BI_VALUETYPE || to->d->builtin == BI_ENUM)))) {
        if (to->k == TY_IFACE && imp_cost(from, to) < 0) {
            error_at(line, "%s does not implement %s", type_name(from), type_name(to));
            return c;
        }
        need_box(from);
        return xprintf("((%s)%s(%s))", ctype(to), box_fn(from), c);
    }
    /* unboxing */
    if ((is_object(from) || from->k == TY_IFACE ||
         (from->k == TY_CLASS && (from->d->builtin == BI_VALUETYPE || from->d->builtin == BI_ENUM))) &&
        (is_prim(to) || to->k == TY_STRUCT || to->k == TY_ENUM)) {
        if (!expl) {
            error_at(line, "cannot convert %s to %s without a cast", type_name(from), type_name(to));
            return c;
        }
        need_box(to);
        return xprintf("%s((cs_object *)(%s))", unbox_fn(to), c);
    }
    if (from->k == TY_DELEGATE && to->k == TY_DELEGATE) {
        /* Action and a delegate type of the same shape: the same pair of words */
        Member *a, *b;
        decl_header(from->d);
        decl_header(to->d);
        a = from->d->invoke;
        b = to->d->invoke;
        if (a && b && a->ty == b->ty && same_params(a, b) && expl)
            return c;
        error_at(line, "cannot convert %s to %s", type_name(from), type_name(to));
        return c;
    }
    if (from->k == TY_DELEGATE && is_object(to)) {
        error_at(line, "a delegate cannot be used as an object here");
        return c;
    }
    {
        Member *conv = find_conversion(from, to, expl);
        if (conv) {
            need_method(conv);
            return xprintf("%s(%s)", conv->cname, c);
        }
    }
    if (from->k == TY_TONE)
        return c; /* reported where it was used */
    error_at(line, "cannot convert %s to %s", type_name(from), type_name(to));
    return c;
}

char *exv(Fn *f, Node *n, Type *to)
{
    X x = ex(f, n, to);
    if (!to)
        return val(f, &x);
    return cvt(f, &x, to, n->line, 0);
}

char *exb(Fn *f, Node *n)
{
    X x = ex(f, n, t_bool);
    if (x.t != t_bool && x.t != t_error) {
        error_at(n->line, "a condition must be a bool, not %s", type_name(x.t));
        return val(f, &x);
    }
    return val(f, &x);
}

/* ---- calls ------------------------------------------------------------------------------- */
typedef struct {
    Node *n;
    X x;
    int mod;                    /* NF_REF, NF_OUT or 0 */
    int outvar;                 /* out var x / out T x */
    char *name;                 /* a named argument */
    int dflt;                   /* a parameter skipped by named arguments: its default */
} Arg;

static char *fnptr_type(Member *m, int with_self)
{
    Buf b = {0};
    int i, first = 1;
    buf_printf(&b, "%s (*)(", ctype(m->ty));
    if (with_self) {
        buf_puts(&b, "void *");
        first = 0;
    }
    for (i = 0; i < m->params.n; i++) {
        Param *p = m->params.v[i];
        buf_printf(&b, "%s%s%s", first ? "" : ", ", ctype(p->ty), p->mod == KW_ref || p->mod == KW_out ? " *" : "");
        first = 0;
    }
    if (first)
        buf_puts(&b, "void");
    buf_putc(&b, ')');
    return b.s;
}

/* a pointer to a struct receiver */
char *recv_ptr(Fn *f, X *x)
{
    char *c = val(f, x);
    if (x->k == XL) {
        if (!strcmp(c, "(*self)"))
            return "self";
        return xprintf("&%s", c);
    }
    /* a value: a temporary copy */
    {
        char *t = new_tmp(f);
        return xprintf("({ static %s %s; %s = %s; &%s; })", ctype(x->t), t, t, c, t);
    }
}

static char *null_checked(char *c)
{
    if (!g_opts.null_checks)
        return c;
    return xprintf("((__typeof__(%s))cs_nn(%s))", c, c);
}

char *call_method(Fn *f, Member *m, X *recv, Vec *args, int line, Type **rt, int nonvirt)
{
    Buf b = {0};
    int i;
    Decl *d = m->owner;
    int is_static = (m->mods & M_STATIC) || m->kind == MK_OPERATOR || m->kind == MK_CONVERSION;
    char *self = NULL, *pre = NULL;
    *rt = m->ty;
    need_method(m);
    if (!is_static) {
        if (!recv) {
            error_at(line, "%s is an instance member: it needs an object", m->name);
            return "0";
        }
        if (d->builtin >= BI_BOOL && d->builtin <= BI_DOUBLE) {
            /* a primitive's native: the value itself */
            self = val(f, recv);
        } else if (d->kind == DK_STRUCT) {
            self = recv_ptr(f, recv);
        } else if (d->kind == DK_ENUM) {
            self = val(f, recv);
        } else if ((recv->t->k == TY_STRUCT || is_prim(recv->t) || recv->t->k == TY_ENUM) &&
                   (d == g_prog->object || d->kind == DK_INTERFACE)) {
            /* an object method on a value: box it */
            X bx = *recv;
            self = cvt(f, &bx, d == g_prog->object ? t_object() : d->type, line, 0);
        } else {
            self = val(f, recv);
            if (recv->t && recv->t->d != d && d != g_prog->object && d != g_prog->string)
                self = xprintf("((%s)(%s))", ctype(d->type), self);
        }
    }
    if (!is_static && d->kind == DK_INTERFACE) {
        char *t = self;
        if (!is_simple(t)) {
            t = new_tmp(f);
            pre = xprintf("cs_object *%s = (cs_object *)(%s); ", t, self);
        }
        need_desc(d);
        buf_printf(&b, "((%s)cs_itab(%s, %s)[%d])(%s", fnptr_type(m, 1), null_checked(t), desc_ref(d), m->islot, t);
    } else if (!is_static && m->slot >= 0 && !nonvirt && !(d->mods & M_SEALED) && d->kind == DK_CLASS) {
        char *t = self;
        if (!is_simple(t)) {
            t = new_tmp(f);
            pre = xprintf("cs_object *%s = (cs_object *)(%s); ", t, self);
        }
        buf_printf(&b, "((%s)CS_VT(%s)[%d])(%s", fnptr_type(m, 1), null_checked(t), m->slot, t);
    } else {
        if (m->mods & M_ABSTRACT) {
            error_at(line, "%s is abstract: it cannot be called through base", m->name);
        }
        buf_printf(&b, "%s(", m->cname);
        if (!is_static)
            buf_puts(&b, d->kind == DK_CLASS && !(d->builtin) ? null_checked(self) : self);
    }
    for (i = 0; i < args->n; i++) {
        int first = is_static && i == 0;
        buf_printf(&b, "%s%s", first ? "" : ", ", (char *)args->v[i]);
    }
    buf_putc(&b, ')');
    if (pre)
        return xprintf("({ %s%s; })", pre, b.s);
    return b.s;
}

static int lambda_nparams(Node *lam) { return lam->list2.n; }

static int method_matches_delegate(Member *m, Member *inv)
{
    int i;
    member_sig(m);
    if (m->params.n != inv->params.n || m->tparams.n)
        return 0;
    for (i = 0; i < m->params.n; i++) {
        Param *p = m->params.v[i], *q = inv->params.v[i];
        if (p->ty != q->ty || p->mod != q->mod)
            return 0;
    }
    return m->ty == inv->ty || (is_ref_type(m->ty) && imp_cost(m->ty, inv->ty) >= 0 && imp_cost(m->ty, inv->ty) <= 2);
}

static int arg_cost(Fn *f, Arg *a, Param *p, Type *pt)
{
    int c;
    if (p->mod == KW_ref || p->mod == KW_out) {
        if (a->mod != (p->mod == KW_ref ? NF_REF : NF_OUT))
            return -1;
        if (a->outvar && !a->x.t)
            return 0;
        return a->x.t == pt || a->x.t == t_error ? 0 : -1;
    }
    if (a->mod & (NF_REF | NF_OUT))
        return p->mod == KW_in ? 0 : -1;
    switch (a->x.k) {
    case XLAM:
        if (pt->k != TY_DELEGATE)
            return -1;
        decl_header(pt->d);
        return pt->d->invoke && pt->d->invoke->params.n == lambda_nparams(a->n) ? 0 : -1;
    case XM: {
        int i;
        if (pt->k != TY_DELEGATE)
            return -1;
        decl_header(pt->d);
        for (i = 0; i < a->x.cands.n; i++)
            if (method_matches_delegate(a->x.cands.v[i], pt->d->invoke))
                return 0;
        return -1;
    }
    case XT: case XN: case XNONE:
        return -1;
    }
    if (a->x.cst == 1 && is_integral(a->x.t) && is_integral(pt) && !is_long_type(a->x.t)) {
        if (a->x.t == pt)
            return 0;
        if (int_fits(a->x.iv, pt))
            return 1;
        if (a->x.hex && pt == t_int && int_fits(a->x.iv, t_uint))
            return 1;
    }
    if (a->x.cst == 1 && a->x.iv == 0 && pt->k == TY_ENUM && is_integral(a->x.t))
        return 2;
    c = imp_cost(a->x.t, pt);
    (void)f;
    return c;
}

/* what a lambda gives back when its parameters are the delegate's, with the type arguments known so far;
   the body is checked in a scratch function and nothing is kept */
static Type *lambda_result(Fn *f, Node *n, Member *inv, Vec *bind)
{
    Fn lf;
    Buf body = {0};
    Scope sc;
    Type *rt = NULL;
    int i, errs = g_probe_errs;
    if (inv->params.n != n->list2.n)
        return NULL;
    memset(&lf, 0, sizeof lf);
    memset(&sc, 0, sizeof sc);
    lf.d = f->d;
    lf.m = f->m;
    lf.cx = f->cx;
    lf.is_static = f->is_static || f->struct_self;
    lf.out = &body;
    lf.ind = 1;
    lf.parent = f;
    lf.sc = &sc;
    lf.lastline = -1;
    lf.infer = 1;
    lf.ret = t_error;
    for (i = 0; i < n->list2.n; i++) {
        Param *p = n->list2.v[i];
        Param *q = inv->params.v[i];
        Type *pt = has_tparam(q->ty) ? subst_type(q->ty, NULL, bind) : q->ty;
        Local *l;
        if (!pt || pt == t_error)
            return NULL;
        l = add_local(&lf, p->name, pt, p->line);
        l->is_param = 1;
        l->assigned = 1;
        if (q->mod == KW_ref || q->mod == KW_out) {
            l->byref = 1;
            l->cname = xprintf("(*%s)", l->cname);
        }
    }
    g_probe++;
    if (n->flags & NF_EXPRBODY) {
        X x = ex(&lf, n->a, NULL);
        if (x.k != XLAM && x.k != XM && x.k != XT && x.k != XN && x.t && x.t->k != TY_NULL)
            rt = x.t;
    } else {
        block_stmts(&lf, n->a);
        rt = lf.infer_ret;
    }
    g_probe--;
    if (g_probe_errs != errs)
        rt = NULL;
    return rt;
}

typedef struct {
    Member *m;
    int cost;
    int expanded;
    int defaults;
    Arg *args;                  /* with named arguments: the arguments in the parameters' order */
    int na;
} Pick;

/* named arguments: the arguments in m's parameter order, defaults for the ones skipped */
static int reorder_named(Member *m, Arg *args, int na, Arg **out, int *nout)
{
    int np, k, i, last = 0;
    Arg *r;
    member_sig(m);
    np = m->params.n;
    for (k = 0; k < na && !args[k].name; k++)
        ;
    if (k > np)
        return 0;
    r = xcalloc(np + 1, sizeof *r);
    for (i = 0; i < k; i++)
        r[i] = args[i];
    last = k;
    for (i = k; i < na; i++) {
        int j;
        if (!args[i].name)
            return 0;           /* a positional argument after a named one */
        for (j = 0; j < np; j++)
            if (!strcmp(((Param *)m->params.v[j])->name, args[i].name))
                break;
        if (j == np || j < k || r[j].n || r[j].outvar)
            return 0;
        r[j] = args[i];
        if (j + 1 > last)
            last = j + 1;
    }
    for (i = 0; i < last; i++)
        if (!r[i].n && !r[i].outvar) {
            if (!((Param *)m->params.v[i])->def)
                return 0;
            r[i].dflt = 1;
        }
    *out = r;
    *nout = last;
    return 1;
}

static int try_candidate(Fn *f, Member *m, Arg *args, int na, Vec *targs, Pick *out, int line)
{
    int np, i, cost = 0, expanded = 0, defaults = 0;
    member_sig(m);
    if (m->tparams.n && !m->generic) {
        Vec bind = {0};
        if (targs && targs->n) {
            if (targs->n != m->tparams.n)
                return 0;
            for (i = 0; i < targs->n; i++)
                vec_push(&bind, targs->v[i]);
        } else {
            for (i = 0; i < na && i < m->params.n; i++) {
                Param *p = m->params.v[i];
                Type *pt = p->ty;
                if (p->mod == KW_params && i == m->params.n - 1 && pt->k == TY_ARRAY &&
                    !(na == m->params.n && args[i].x.t && args[i].x.t->k == TY_ARRAY))
                    pt = pt->elem;
                if (args[i].x.k == XLAM || args[i].x.k == XM || !args[i].x.t || args[i].x.t->k == TY_NULL)
                    continue;
                if (!unify(pt, args[i].x.t, &bind))
                    return 0;
            }
            /* a lambda's result may bind the rest, from a delegate's Func<T, TResult> */
            for (i = 0; i < na && i < m->params.n; i++) {
                Param *p = m->params.v[i];
                Member *inv;
                Type *rt;
                if (args[i].x.k != XLAM || p->ty->k != TY_DELEGATE)
                    continue;
                decl_header(p->ty->d);
                inv = p->ty->d->invoke;
                if (!inv || !has_tparam(inv->ty))
                    continue;
                rt = lambda_result(f, args[i].x.n, inv, &bind);
                if (rt && !unify(inv->ty, rt, &bind))
                    return 0;
            }
            for (i = 0; i < m->tparams.n; i++)
                if (i >= bind.n || !bind.v[i])
                    return 0;
        }
        m = inst_method(m, &bind, line);
    }
    np = m->params.n;
    if (na > np) {
        Param *last = np ? m->params.v[np - 1] : NULL;
        if (!last || last->mod != KW_params)
            return 0;
        expanded = 1;
    }
    for (i = 0; i < np; i++) {
        Param *p = m->params.v[i];
        if (i < na && args[i].dflt) {
            defaults++;
            continue;
        }
        if (i >= na) {
            if (p->def) {
                defaults++;
                continue;
            }
            if (p->mod == KW_params && i == np - 1) {
                expanded = 1;
                continue;
            }
            return 0;
        }
        if (p->mod == KW_params && i == np - 1) {
            int c = (na == np) ? arg_cost(f, &args[i], p, p->ty) : -1;
            if (c >= 0 && !expanded) {
                cost += c;
            } else {
                int j;
                expanded = 1;
                for (j = i; j < na; j++) {
                    int cj = arg_cost(f, &args[j], p, p->ty->elem);
                    if (cj < 0)
                        return 0;
                    cost += cj;
                }
            }
            break;
        }
        {
            int c = arg_cost(f, &args[i], p, p->ty);
            if (c < 0)
                return 0;
            cost += c;
        }
    }
    out->m = m;
    out->cost = cost;
    out->expanded = expanded;
    out->defaults = defaults;
    return 1;
}

/* C#'s better conversion: of two parameters the one that converts to the other, and int before uint */
static int nearer(Pick *a, Pick *b)
{
    int i, win = 0;
    if (a->args || b->args || a->expanded || b->expanded)
        return 0;
    for (i = 0; i < a->m->params.n && i < b->m->params.n; i++) {
        Type *p = ((Param *)a->m->params.v[i])->ty, *q = ((Param *)b->m->params.v[i])->ty;
        int pq, qp;
        if (!p || !q || p == q || p->k == TY_TPARAM || q->k == TY_TPARAM)
            continue;
        pq = imp_cost(p, q) >= 0;
        qp = imp_cost(q, p) >= 0;
        if (pq == qp) {
            int ps = p->k == TY_SBYTE || p->k == TY_SHORT || p->k == TY_INT || p->k == TY_LONG;
            int qs = q->k == TY_SBYTE || q->k == TY_SHORT || q->k == TY_INT || q->k == TY_LONG;
            if (!is_integral(p) || !is_integral(q) || ps == qs)
                return 0;
            pq = ps;
        }
        if (!pq)
            return 0;
        win = 1;
    }
    return win;
}

static int better(Pick *a, Pick *b)
{
    if (a->cost != b->cost)
        return a->cost < b->cost;
    if (a->expanded != b->expanded)
        return !a->expanded;
    if (a->defaults != b->defaults)
        return a->defaults < b->defaults;
    if (!!a->m->generic != !!b->m->generic)
        return !a->m->generic;
    return nearer(a, b);
}

static char *describe_args(Arg *args, int na)
{
    Buf b = {0};
    int i;
    buf_putc(&b, '(');
    for (i = 0; i < na; i++) {
        const char *s = args[i].x.k == XLAM ? "lambda" : args[i].x.k == XM ? "method" : type_name(args[i].x.t);
        buf_printf(&b, "%s%s%s", i ? ", " : "", args[i].mod == NF_REF ? "ref " : args[i].mod == NF_OUT ? "out " : "",
                   s);
    }
    buf_putc(&b, ')');
    return b.s;
}

static Member *pick_overload(Fn *f, Vec *cands, Arg *args, int na, Vec *targs, int line, const char *what,
                             Pick *pk)
{
    Pick best, p;
    int i, have = 0, ambiguous = 0;
    int named = 0;
    memset(&best, 0, sizeof best);
    for (i = 0; i < na; i++)
        if (args[i].name)
            named = 1;
    for (i = 0; i < cands->n; i++) {
        Arg *ra = args;
        int rn = na;
        if (named && !reorder_named(cands->v[i], args, na, &ra, &rn))
            continue;
        if (!try_candidate(f, cands->v[i], ra, rn, targs, &p, line))
            continue;
        p.args = named ? ra : NULL;
        p.na = rn;
        if (!have || better(&p, &best)) {
            ambiguous = 0;
            best = p;
            have = 1;
        } else if (!better(&best, &p) && best.m->owner == p.m->owner)
            ambiguous = 1;
    }
    if (!have) {
        Member *m0 = cands->n ? cands->v[0] : NULL;
        if (cands->n == 1 && m0) {
            member_sig(m0);
            error_at(line, "%s takes %d argument%s, not these: %s", what, m0->params.n, m0->params.n == 1 ? "" : "s",
                     describe_args(args, na));
        } else
            error_at(line, "no overload of %s takes %s", what, describe_args(args, na));
        return NULL;
    }
    for (i = 0; ambiguous && i < na; i++)
        if (args[i].x.t == t_error)
            ambiguous = 0;
    if (ambiguous)
        warn_at(line, "the call to %s is ambiguous; using the first overload", what);
    *pk = best;
    return best.m;
}

static char *newarr_fn(Type *et, int rank);

static int borrows(Member *m)
{
    return find_attr(&m->attrs, "Borrow") != NULL;
}

/* x.ToString() or x.ToString("format") */
static int is_tostring(Node *n)
{
    return n->kind == E_CALL && n->a->kind == E_MEMBER && !(n->a->flags & NF_CONDACC) && !strcmp(n->a->name, "ToString") &&
           (!n->list.n || (n->list.n == 1 && ((Node *)n->list.v[0])->kind == E_STR));
}

static char *tostring_format(Node *s)
{
    Buf b = {0};
    int i;
    for (i = 0; i < s->slen; i++)
        buf_putc(&b, s->str[i] < 128 ? s->str[i] : '?');
    return b.s && *b.s ? b.s : NULL;
}

/* the C arguments for the chosen method, converted */
static void convert_args(Fn *f, Member *m, Arg *args, int na, Pick *pk, Vec *out, int line)
{
    int np = m->params.n, i;
    int borrow = borrows(m);
    if (pk && pk->args) {
        args = pk->args;
        na = pk->na;
    }
    for (i = 0; i < np; i++) {
        Param *p = m->params.v[i];
        if (p->mod == KW_params && i == np - 1 && pk->expanded) {
            /* params T[]: an array of the rest */
            Type *et = p->ty->elem;
            int n = na - i, j;
            char *t = new_tmp(f);
            Buf b = {0};
            need_decl(et->d ? et->d : NULL);
            buf_printf(&b, "({ cs_array *%s = %s(%d, sizeof(%s)); ", t, borrow ? "cs_tmp_array" : newarr_fn(et, 1), n < 0 ? 0 : n,
                       ctype(et));
            for (j = i; j < na; j++) {
                int save = f->ntmp;
                X ax = args[j].x;
                char *c;
                (void)save;
                if (borrow && (args[j].x.k == XV) && (is_prim(ax.t) || ax.t->k == TY_ENUM || ax.t->k == TY_STRUCT) &&
                    (is_object(et))) {
                    need_box(ax.t);
                    c = xprintf("((cs_object *)%s_tmp(%s))", box_fn(ax.t), val(f, &ax));
                } else
                    c = cvt(f, &ax, et, line, 0);
                buf_printf(&b, "((%s *)(%s + 1))[%d] = %s; ", ctype(et), t, j - i, c);
            }
            buf_printf(&b, "%s; })", t);
            vec_push(out, b.s);
            break;
        }
        if (i >= na || args[i].dflt) {
            if (p->def) {
                Fn df;
                X dx;
                memset(&df, 0, sizeof df);
                df.d = m->owner;
                df.cx.d = m->owner;
                df.cx.m = m;
                df.is_static = 1;
                dx = ex(&df, p->def, p->ty);
                vec_push(out, cvt(&df, &dx, p->ty, p->line, 0));
            } else
                vec_push(out, zero_value(p->ty));
            continue;
        }
        if (p->mod == KW_ref || p->mod == KW_out) {
            Arg *a = &args[i];
            if (a->outvar) {
                Type *t = a->x.t ? a->x.t : p->ty;
                Local *l = NULL, *o;
                int k;
                /* an argument can be translated twice (once to choose the overload): the variable is there then */
                for (k = 0; k < f->sc->locals.n && !l; k++)
                    if ((o = f->sc->locals.v[k]) == a->n->local && o->ty == t && !strcmp(o->name, a->n->name))
                        l = o;
                if (!l) {
                    l = add_local(f, a->n->name, t, a->n->line);
                    buf_puts(&f->hoist, hoist_local(l, ctype(t)));
                    a->n->local = l;
                }
                l->assigned = 1;
                vec_push(out, xprintf("&%s", l->cname));
            } else if (a->x.k == XL) {
                if (!strcmp(a->x.c, "(*self)"))
                    vec_push(out, "self");
                else
                    vec_push(out, xprintf("&%s", a->x.c));
            } else {
                error_at(line, "a ref or out argument must be a variable, a field or an array element");
                vec_push(out, "0");
            }
            continue;
        }
        if (borrow && args[i].n && is_string(p->ty) &&
            (args[i].n->kind == E_INTERP || is_tostring(args[i].n) || (args[i].n->kind == E_BINARY && args[i].n->op == '+'))) {
            /* a string the callee does not keep: built in the scratch ring */
            X bx;
            f->ntmp += 0;
            {
                extern int g_tmpstr;
                g_tmpstr = 1;
                bx = ex(f, args[i].n, p->ty);
                g_tmpstr = 0;
            }
            vec_push(out, cvt(f, &bx, p->ty, line, 0));
            continue;
        }
        if (borrow && is_object(p->ty) && (is_prim(args[i].x.t) || args[i].x.t->k == TY_ENUM) && args[i].x.k != XLAM &&
            args[i].x.k != XM) {
            X ax = args[i].x;
            need_box(ax.t);
            vec_push(out, xprintf("((cs_object *)%s_tmp(%s))", box_fn(ax.t), val(f, &ax)));
            continue;
        }
        if (args[i].x.allocs)
            alloc_warning(f, args[i].n ? args[i].n->line : line);
        vec_push(out, cvt(f, &args[i].x, p->ty, line, 0));
    }
}

static void prep_args(Fn *f, Vec *nodes, Arg **out, int *n)
{
    int i;
    Arg *a = xcalloc(nodes->n + 1, sizeof *a);
    for (i = 0; i < nodes->n; i++) {
        Node *an = nodes->v[i];
        a[i].n = an;
        a[i].name = an->argname;
        a[i].mod = an->flags & (NF_REF | NF_OUT);
        if (an->flags & NF_IN)
            a[i].mod = 0;
        /* out _ (and out var _): a place for a value nobody reads */
        if ((an->flags & NF_OUT) && an->name && !strcmp(an->name, "_") &&
            (an->flags & NF_OUTVAR || (an->kind == E_NAME && !find_local(f, "_", NULL)))) {
            an->flags |= NF_OUTVAR;
            an->name = "$discard";
        }
        if (an->flags & NF_OUTVAR) {
            a[i].outvar = 1;
            a[i].x.k = XV;
            a[i].x.t = an->tref && !an->tref->is_var ? resolve_type(an->tref, &f->cx) : NULL;
            continue;
        }
        if (an->kind == E_LAMBDA) {
            memset(&a[i].x, 0, sizeof a[i].x);
            a[i].x.k = XLAM;
            a[i].x.n = an;
            continue;
        }
        g_alloc_quiet++;
        a[i].x = ex(f, an, NULL);
        g_alloc_quiet--;
        if (a[i].x.k == XP || a[i].x.k == XI) {
            if (a[i].mod & (NF_REF | NF_OUT))
                error_at(an->line, "a property cannot be passed by ref or out");
            a[i].x = xv(a[i].x.t, val(f, &a[i].x));
        }
    }
    *out = a;
    *n = nodes->n;
}

/* a delegate type's multicast call: each delegate of the list in turn, the last one's result */
static char *multicast_fn(Type *t)
{
    static Vec done;
    Member *inv;
    Buf fn = {0}, params = {0}, args = {0};
    char *name = xprintf("%s_multi", t->d->cname);
    int i;
    for (i = 0; i < done.n; i++)
        if (done.v[i] == t->d)
            return name;
    vec_push(&done, t->d);
    decl_header(t->d);
    inv = t->d->invoke;
    buf_puts(&params, "void *l_");
    for (i = 0; i < inv->params.n; i++) {
        Param *p = inv->params.v[i];
        buf_printf(&params, ", %s%s a%d", ctype(p->ty), p->mod == KW_ref || p->mod == KW_out ? " *" : "", i);
        buf_printf(&args, ", a%d", i);
    }
    buf_printf(&o_protos, "static %s %s(%s);\n", ctype(inv->ty), name, params.s);
    buf_printf(&fn, "static %s %s(%s)\n{\n    cs_dlist *l = (cs_dlist *)l_;\n    int i;\n", ctype(inv->ty), name, params.s);
    if (inv->ty != t_void)
        buf_printf(&fn, "    %s r = %s;\n", ctype(inv->ty), zero_value(inv->ty));
    buf_printf(&fn, "    for (i = 0; i < l->n; i++)\n        %s((%s)l->d[i].fn)(l->d[i].target%s);\n",
               inv->ty != t_void ? "r = " : "", fnptr_type(inv, 1), args.s ? args.s : "");
    if (inv->ty != t_void)
        buf_puts(&fn, "    return r;\n");
    buf_puts(&fn, "}\n\n");
    buf_puts(&o_funcs, fn.s);
    return name;
}

static X invoke_delegate(Fn *f, X *dx, Vec *argnodes, int line)
{
    Member *inv;
    Arg *args;
    int na, i;
    Pick pk;
    Vec cands = {0}, cargs = {0};
    char *d, *t, *pre = "";
    Buf b = {0};
    decl_header(dx->t->d);
    inv = dx->t->d->invoke;
    prep_args(f, argnodes, &args, &na);
    vec_push(&cands, inv);
    if (!pick_overload(f, &cands, args, na, NULL, line, dx->t->d->name, &pk))
        return xerr();
    convert_args(f, inv, args, na, &pk, &cargs, line);
    d = val(f, dx);
    t = d;
    if (!is_simple(d)) {
        t = new_tmp(f);
        pre = xprintf("cs_delegate %s = %s; ", t, d);
    }
    buf_printf(&b, "((%s)%s%s.fn)(%s.target", fnptr_type(inv, 1), g_opts.null_checks ? "cs_dn" : "",
               g_opts.null_checks ? xprintf("(%s)", t) : t, t);
    for (i = 0; i < cargs.n; i++)
        buf_printf(&b, ", %s", (char *)cargs.v[i]);
    buf_putc(&b, ')');
    if (*pre)
        return xv(inv->ty, xprintf("({ %s%s; })", pre, b.s));
    return xv(inv->ty, b.s);
}

static X do_call(Fn *f, X *fx, Node *call)
{
    Arg *args;
    int na;
    Pick pk;
    Member *m;
    Vec cargs = {0};
    Type *rt;
    char *c;
    if (fx->k == XV || fx->k == XL || fx->k == XP || fx->k == XI) {
        if (fx->t && fx->t->k == TY_DELEGATE)
            return invoke_delegate(f, fx, &call->list, call->line);
        if (fx->t != t_error)
            error_at(call->line, "this is a %s, not a method: it cannot be called", type_name(fx->t));
        return xerr();
    }
    if (fx->k != XM) {
        if (fx->k == XT)
            error_at(call->line, "%s is a type: create one with new %s(...)", type_name(fx->t), type_name(fx->t));
        else
            error_at(call->line, "this cannot be called");
        return xerr();
    }
    prep_args(f, &call->list, &args, &na);
    m = pick_overload(f, &fx->cands, args, na, &fx->targs, call->line, ((Member *)fx->cands.v[0])->name, &pk);
    if (!m)
        return xerr();
    convert_args(f, m, args, na, &pk, &cargs, call->line);
    if ((m->mods & M_STATIC) || m->kind == MK_OPERATOR) {
        c = call_method(f, m, NULL, &cargs, call->line, &rt, 0);
    } else if (!fx->c) {
        /* an instance method called without an object: this */
        X self;
        if (f->is_static) {
            error_at(call->line, "%s is an instance method: a static method cannot call it without an object",
                     m->name);
            return xerr();
        }
        self = f->struct_self ? xl(f->d->type, "(*self)") : xv(f->d->type, self_c(f));
        c = call_method(f, m, &self, &cargs, call->line, &rt, 0);
    } else {
        X r = xv(fx->rt, fx->c);
        if (fx->rt && (fx->rt->k == TY_STRUCT) && fx->c && is_simple(fx->c))
            r.k = XL;
        if (fx->k == XM && fx->ns)
            r.k = XL;           /* the receiver was an lvalue */
        c = call_method(f, m, &r, &cargs, call->line, &rt, fx->rbase);
    }
    return xv(rt, c);
}

/* ---- delegates from methods and lambdas ---------------------------------------------------- */
static char *method_to_delegate(Fn *f, X *x, Type *dt, int line)
{
    Member *inv, *m = NULL;
    int i;
    decl_header(dt->d);
    inv = dt->d->invoke;
    for (i = 0; i < x->cands.n; i++)
        if (method_matches_delegate(x->cands.v[i], inv)) {
            m = x->cands.v[i];
            break;
        }
    if (!m) {
        error_at(line, "no overload of %s matches the delegate %s", ((Member *)x->cands.v[0])->name, type_name(dt));
        return "((cs_delegate){0, 0})";
    }
    need_method(m);
    if ((m->mods & M_STATIC) || m->native) {
        if (!(m->mods & M_STATIC)) {
            error_at(line, "a method of a built-in type cannot be a delegate");
            return "((cs_delegate){0, 0})";
        }
        return xprintf("((cs_delegate){0, (void *)%s})", thunk_of(m));
    }
    {
        char *self, *t;
        X r;
        if (!x->c) {
            if (f->is_static) {
                error_at(line, "%s is an instance method: it needs an object", m->name);
                return "((cs_delegate){0, 0})";
            }
            r = f->struct_self ? xl(f->d->type, "(*self)") : xv(f->d->type, self_c(f));
        } else
            r = xv(x->rt, x->c);
        if (m->owner->kind == DK_STRUCT) {
            /* a copy of the struct on the heap, as C# boxes it */
            char *v = val(f, &r);
            t = new_tmp(f);
            return xprintf("({ %s *%s = (%s *)cs_alloc(sizeof(%s)); *%s = %s; (cs_delegate){(void *)%s, (void *)%s}; })",
                           m->owner->cname, t, m->owner->cname, m->owner->cname, t, v, t, m->cname);
        }
        self = val(f, &r);
        t = self;
        if (m->owner->kind == DK_INTERFACE) {
            if (!is_simple(t))
                t = new_tmp(f);
            need_desc(m->owner);
            return xprintf("({ %s%s; (cs_delegate){(void *)%s, cs_itab((cs_object *)%s, %s)[%d]}; })",
                           t != self ? xprintf("cs_object *%s = (cs_object *)", t) : "(void)", self, t, t,
                           desc_ref(m->owner), m->islot);
        }
        if (m->slot >= 0 && !x->rbase && !(m->owner->mods & M_SEALED)) {
            if (!is_simple(t))
                t = new_tmp(f);
            return xprintf("({ %s%s; (cs_delegate){(void *)%s, CS_VT(%s)[%d]}; })",
                           t != self ? xprintf("cs_object *%s = (cs_object *)", t) : "(void)", self, t, t, m->slot);
        }
        return xprintf("((cs_delegate){(void *)(%s), (void *)%s})", self, m->cname);
    }
}

/* where a lambda finds a captured variable's cell: its own, or in its environment */
static char *cap_ptr(Fn *f, Local *l)
{
    int i;
    if (l->owner_fn == f)
        return l->cell;
    for (i = 0; i < f->caps.n; i++)
        if (f->caps.v[i] == l)
            return xprintf("env->c%d", i);
    vec_push(&f->caps, l);
    return xprintf("env->c%d", f->caps.n - 1);
}

static char *lambda_to_delegate(Fn *f, Node *n, Type *dt)
{
    Member *inv, *lam;
    Fn lf;
    Buf body = {0};
    int i;
    Scope sc;
    char *name;
    decl_header(dt->d);
    inv = dt->d->invoke;
    if (g_probe)
        return "((cs_delegate){0, 0})";
    if (inv->params.n != n->list2.n) {
        error_at(n->line, "the lambda takes %d parameter%s but %s takes %d", n->list2.n, n->list2.n == 1 ? "" : "s",
                 type_name(dt), inv->params.n);
        return "((cs_delegate){0, 0})";
    }
    lam = xcalloc(1, sizeof *lam);
    lam->kind = MK_METHOD;
    lam->is_lambda = 1;
    lam->owner = f->d;
    lam->lambda_owner = f->d;
    lam->line = n->line;
    lam->ty = inv->ty;
    lam->slot = -1;
    name = xprintf("%s_lambda%d", f->m && f->m->cname ? f->m->cname : f->d->cname, ++g_lambda_count);
    lam->cname = name;
    memset(&lf, 0, sizeof lf);
    lf.d = f->d;
    lf.m = f->m;
    lf.cx = f->cx;
    lf.is_static = f->is_static;
    lf.struct_self = 0;
    lf.ret = inv->ty;
    lf.out = &body;
    lf.ind = 1;
    lf.parent = f;
    memset(&sc, 0, sizeof sc);
    lf.sc = &sc;
    lf.lastline = -1;
    if (f->struct_self) {
        lf.is_static = 1;       /* a struct's this cannot be captured */
    }
    box_scan(n->a, &lf.boxnames);
    for (i = 0; i < n->list2.n; i++) {
        Param *p = n->list2.v[i];
        Param *q = inv->params.v[i];
        Type *pt = q->ty;
        Local *l;
        if (p->tref) {
            Type *et = resolve_type(p->tref, &f->cx);
            if (et && et != pt && et != t_error)
                error_at(p->line, "the lambda's parameter %s is %s, but the delegate passes %s", p->name, type_name(et),
                         type_name(pt));
        }
        l = add_local(&lf, p->name, pt, p->line);
        l->is_param = 1;
        l->assigned = 1;
        if (q->mod == KW_ref || q->mod == KW_out) {
            if (l->captured) {
                error_at(p->line, "a lambda cannot use the ref or out parameter %s", l->name);
                l->captured = 0;
                l->cname = l->cell + 1;
            }
            l->byref = 1;
            l->cname = xprintf("(*%s)", l->cname);
        } else if (l->captured) {
            char *ct = ctype(pt);
            buf_printf(&lf.hoist, "    %s *%s = (%s *)cs_alloc(sizeof(%s)); *%s = %s_in;\n", ct, l->cell, ct, ct, l->cell,
                       l->cell);
        }
    }
    if (n->flags & NF_EXPRBODY) {
        emit_line(&lf, n->a->line);
        if (inv->ty == t_void) {
            X x = ex(&lf, n->a, NULL);
            emitf(&lf, "%s;\n", x.k == XV || x.k == XL ? x.c : val(&lf, &x));
        } else
            emitf(&lf, "return %s;\n", exv(&lf, n->a, inv->ty));
    } else {
        block_stmts(&lf, n->a);
        check_returns(n->a, inv->ty, n->line, "this lambda");
    }
    lam->has_this = lf.uses_this;
    {
        Buf fn = {0};
        Buf params = {0};
        if (lf.caps.n)
            buf_puts(&params, "void *envp");
        else
            buf_printf(&params, "%s self", lam->has_this ? ctype(f->d->type) : "void *");
        for (i = 0; i < inv->params.n; i++) {
            Param *q = inv->params.v[i];
            Local *l = sc.locals.v[i];
            char *cn = l->cname;
            if (l->byref)
                cn = xstrndup(l->cname + 2, (int)strlen(l->cname) - 3);
            else if (l->captured)
                cn = xprintf("%s_in", l->cell);
            buf_printf(&params, ", %s%s %s", ctype(q->ty), l->byref ? " *" : "", cn);
        }
        if (lf.caps.n) {
            buf_printf(&o_protos, "struct %s_env {\n    %s self;\n", name, lam->has_this ? ctype(f->d->type) : "void *");
            for (i = 0; i < lf.caps.n; i++) {
                Local *l = lf.caps.v[i];
                buf_printf(&o_protos, "    %s *c%d;\n", ctype(l->ty), i);
            }
            buf_puts(&o_protos, "};\n");
        }
        buf_printf(&o_protos, "static %s %s(%s);\n", ctype(inv->ty), name, params.s);
        buf_printf(&fn, "static %s %s(%s)\n{\n", ctype(inv->ty), name, params.s);
        if (lf.caps.n) {
            buf_printf(&fn, "    struct %s_env *env = (struct %s_env *)envp;\n", name, name);
            if (lam->has_this)
                buf_printf(&fn, "    %s self = env->self;\n", ctype(f->d->type));
        }
        if (lf.hoist.s)
            buf_puts(&fn, lf.hoist.s);
        if (!lam->has_this && !lf.caps.n)
            buf_puts(&fn, "    (void)self;\n");
        if (body.s)
            buf_puts(&fn, body.s);
        buf_puts(&fn, "}\n\n");
        buf_puts(&o_funcs, fn.s);
    }
    if (lam->has_this && f->is_static) {
        error_at(n->line, "the lambda uses this in a static method");
        return "((cs_delegate){0, 0})";
    }
    if (lf.caps.n) {
        Buf e = {0};
        buf_printf(&e, "({ struct %s_env *e_ = (struct %s_env *)cs_alloc(sizeof(struct %s_env)); ", name, name, name);
        if (lam->has_this)
            buf_printf(&e, "e_->self = %s; ", self_c(f));
        for (i = 0; i < lf.caps.n; i++)
            buf_printf(&e, "e_->c%d = %s; ", i, cap_ptr(f, lf.caps.v[i]));
        buf_printf(&e, "(cs_delegate){(void *)e_, (void *)%s}; })", name);
        return e.s;
    }
    if (lam->has_this)
        return xprintf("((cs_delegate){(void *)%s, (void *)%s})", self_c(f), name);
    return xprintf("((cs_delegate){0, (void *)%s})", name);
}

/* ---- values: properties and indexers read ------------------------------------------------- */
static int direct_auto(Member *p, X *x)
{
    return p->is_auto && !(p->mods & (M_VIRTUAL | M_ABSTRACT | M_OVERRIDE)) && p->owner->kind != DK_INTERFACE &&
           !x->rbase;
}

static char *field_of(Fn *f, X *r, Member *fld)
{
    char *c;
    if (fld->mods & M_STATIC)
        return fld->cname;
    c = val(f, r);
    if (r->t && r->t->k == TY_STRUCT) {
        if (!strcmp(c, "(*self)"))
            return xprintf("self->%s", fld->cname);
        return xprintf("%s.%s", c, fld->cname);
    }
    return xprintf("%s->%s", null_checked(c), fld->cname);
}

char *val(Fn *f, X *x)
{
    switch (x->k) {
    case XV: case XL:
        return x->c;
    case XTONE:
        error_at(x->line, "%s is a #tone file: name a song, effect or instrument in it (%s.NAME)", x->c + 4, x->c + 4);
        return "0";
    case XMAP:
        error_at(x->line, "%s is a #tilemap: read a tile as %s[y, x]", x->ns, x->ns);
        return "0";
    case XP: {
        Member *p = x->mem;
        Type *rt;
        Vec none = {0};
        if (!p->get) {
            error_at(x->line, "the property %s has no get accessor", p->name);
            return "0";
        }
        if (direct_auto(p, x)) {
            X r = xv(x->rt, x->c);
            if (x->rt && x->rt->k == TY_STRUCT && x->c && is_simple(x->c))
                r.k = XL;
            if (!x->c && !(p->mods & M_STATIC)) {
                r = f->struct_self ? xl(f->d->type, "(*self)") : xv(f->d->type, self_c(f));
            }
            return field_of(f, &r, p->backing);
        }
        if (p->mods & M_STATIC)
            return call_method(f, p->get, NULL, &none, x->line, &rt, 0);
        {
            X r = x->c ? xv(x->rt, x->c) : (f->struct_self ? xl(f->d->type, "(*self)") : xv(f->d->type, self_c(f)));
            if (x->c && x->rt && x->rt->k == TY_STRUCT && is_simple(x->c))
                r.k = XL;
            if (!x->c && f->is_static) {
                error_at(x->line, "%s is an instance property: it needs an object", p->name);
                return "0";
            }
            return call_method(f, p->get, &r, &none, x->line, &rt, x->rbase);
        }
    }
    case XI: {
        Member *p = x->mem;
        Arg *args;
        int na;
        Pick pk;
        Vec cands = {0}, cargs = {0};
        Type *rt;
        X r = xv(x->rt, x->c);
        if (!p->get) {
            error_at(x->line, "this indexer has no get accessor");
            return "0";
        }
        if (x->rt && x->rt->k == TY_STRUCT && is_simple(x->c))
            r.k = XL;
        prep_args(f, &x->idx, &args, &na);
        vec_push(&cands, p->get);
        if (!pick_overload(f, &cands, args, na, NULL, x->line, "the indexer", &pk))
            return "0";
        convert_args(f, p->get, args, na, &pk, &cargs, x->line);
        return call_method(f, p->get, &r, &cargs, x->line, &rt, x->rbase);
    }
    case XM:
        error_at(x->line, "%s is a method: call it with ( )", ((Member *)x->cands.v[0])->name);
        return "0";
    case XT:
        error_at(x->line, "%s is a type, not a value", type_name(x->t));
        return "0";
    case XN:
        error_at(x->line, "%s is a namespace, not a value", x->ns);
        return "0";
    case XLAM:
        error_at(x->line, "a lambda needs a delegate type to become a value");
        return "0";
    }
    return "0";
}

/* ---- names --------------------------------------------------------------------------------- */
static X member_access(Fn *f, X *r, const char *name, Vec *targs, int line, int is_static_access);
static Type *color_color(Fn *f, Node *n);

static X local_x(Fn *f, Local *l)
{
    X x = xl(l->ty, l->cname);
    (void)f;
    if (l->is_const && l->cval) {
        X c = ex(f, l->cval, l->ty);
        return c;
    }
    return x;
}

static Type *hint_type(const char *name, char **cname)
{
    int i;
    for (i = 0; i < g_hints.n; i++) {
        Hint *h = g_hints.v[i];
        if (!strcmp(h->name, name)) {
            *cname = xprintf("CSH_%s", h->name);
            return h->kind == 'm' ? t_tilemap : h->kind == 'n' ? t_tone : t_int;
        }
    }
    return NULL;
}

/* NAME_WIDTH and the other sizes of a #tilemap: constants */
static int map_const(const char *name, int *value)
{
    static const char *const suffix[] = {"_WIDTH", "_HEIGHT", "_TILE_WIDTH", "_TILE_HEIGHT"};
    size_t len = strlen(name);
    int i, k;
    for (i = 0; i < g_hints.n; i++) {
        Hint *h = g_hints.v[i];
        size_t n = strlen(h->name);
        if (h->kind != 'm' || len <= n || strncmp(name, h->name, n))
            continue;
        for (k = 0; k < 4; k++)
            if (!strcmp(name + n, suffix[k])) {
                *value = k == 0 ? h->width : k == 1 ? h->height : k == 2 ? h->tile_width : h->tile_height;
                return 1;
            }
    }
    return 0;
}

static X type_x(Type *t, int line)
{
    X x;
    memset(&x, 0, sizeof x);
    x.k = XT;
    x.t = t;
    x.line = line;
    return x;
}

static X name_x(Fn *f, Node *n)
{
    Fn *owner = NULL;
    Local *l = find_local(f, n->name, &owner);
    Decl *c;
    Type *t;
    char *hc;
    if (l && !n->targs.n) {
        if (owner != f) {
            if (l->is_const && l->cval)
                return local_x(f, l);
            if (!l->captured) {
                error_at(n->line, "the lambda cannot use %s here", n->name);
                return xl(l->ty, l->cname);
            }
            return xl(l->ty, xprintf("(*%s)", cap_ptr(f, l)));
        }
        return local_x(f, l);
    }
    for (c = f->d; c; c = c->outer) {
        Vec ms = {0};
        Member *m = find_member_in(c, n->name, &ms);
        X self;
        int need_self;
        if (!m && !ms.n)
            continue;
        need_self = c == f->d || derives_from(f->d, c);
        if (!f->is_static && need_self)
            self = f->struct_self ? xl(f->d->type, "(*self)") : xv(f->d->type, self_c(f));
        else
            memset(&self, 0, sizeof self);
        if (ms.n) {
            X x;
            int i, any_inst = 0;
            memset(&x, 0, sizeof x);
            x.k = XM;
            x.cands = ms;
            x.line = n->line;
            for (i = 0; i < n->targs.n; i++)
                vec_push(&x.targs, resolve_type(n->targs.v[i], &f->cx));
            for (i = 0; i < ms.n; i++)
                if (!(((Member *)ms.v[i])->mods & M_STATIC))
                    any_inst = 1;
            if (any_inst && self.k) {
                x.c = self_c(f);
                if (f->struct_self) {
                    x.c = "(*self)";
                    x.ns = "lvalue";
                }
                x.rt = f->d->type;
            }
            return x;
        }
        if (m->kind == MK_TYPE) {
            decl_header(m->nested);
            if (m->nested->tparams.n) {
                Vec ta = {0};
                int i;
                for (i = 0; i < n->targs.n; i++)
                    vec_push(&ta, resolve_type(n->targs.v[i], &f->cx));
                t = lookup_type(n->name, &ta, &f->cx, 0, n->line);
                return type_x(t ? t : t_error, n->line);
            }
            return type_x(m->nested->type, n->line);
        }
        if (m->mods & (M_STATIC | M_CONST) || m->kind == MK_ENUMVAL) {
            /* found in the class around this one: that is where to look it up */
            X tx;
            if (c == f->d)
                return member_access(f, NULL, n->name, &n->targs, n->line, 1);
            tx = type_x(c->type, n->line);
            return member_access(f, &tx, n->name, &n->targs, n->line, 1);
        }
        if (f->is_static || !need_self) {
            error_at(n->line, "%s is an instance member: %s", n->name,
                     f->is_static ? "a static method has no this" : "it needs an object");
            return xerr();
        }
        if (!f->struct_self)
            self_c(f);
        return member_access(f, &self, n->name, &n->targs, n->line, 0);
    }
    /* a type */
    {
        Vec ta = {0};
        int i;
        for (i = 0; i < n->targs.n; i++)
            vec_push(&ta, resolve_type(n->targs.v[i], &f->cx));
        t = lookup_type(n->name, &ta, &f->cx, 1, n->line);
        if (t)
            return type_x(t, n->line);
    }
    /* using static */
    {
        Decl *top = f->d;
        int i;
        while (top && top->outer)
            top = top->outer;
        if (top && top->generic)
            top = top->generic;
        for (i = 0; top && i < top->using_static.n; i++) {
            Type *st = resolve_type(top->using_static.v[i], &f->cx);
            Vec ms = {0};
            if (st && st->d && (find_member_in(st->d, n->name, &ms) || ms.n)) {
                X tx = type_x(st, n->line);
                return member_access(f, &tx, n->name, &n->targs, n->line, 1);
            }
        }
    }
    if (is_namespace(n->name)) {
        X x;
        memset(&x, 0, sizeof x);
        x.k = XN;
        x.ns = n->name;
        x.line = n->line;
        return x;
    }
    if ((t = hint_type(n->name, &hc)) != NULL) {
        X x = xv(t, hc);
        x.line = n->line;
        if (t == t_tone || t == t_tilemap) {
            x.k = t == t_tone ? XTONE : XMAP;
            x.ns = n->name;
        }
        return x;
    }
    {
        int v;
        if (map_const(n->name, &v)) {
            X x = xconst_i(t_int, v);
            x.line = n->line;
            return x;
        }
    }
    error_at(n->line, "'%s' is not defined here", n->name);
    return xerr();
}

static X member_access(Fn *f, X *r, const char *name, Vec *targs_nodes, int line, int is_static_access)
{
    Decl *d;
    Type *rt;
    Vec ms = {0};
    Member *m;
    X x;
    memset(&x, 0, sizeof x);
    x.line = line;
    if (r && r->k == XN) {
        Buf ns = {0};
        Vec ta = {0};
        int i;
        Type *t;
        for (i = 0; targs_nodes && i < targs_nodes->n; i++)
            vec_push(&ta, resolve_type(targs_nodes->v[i], &f->cx));
        t = lookup_in_ns(r->ns, name, &ta, line);
        if (t)
            return type_x(t, line);
        buf_printf(&ns, "%s.%s", r->ns, name);
        if (is_namespace(ns.s)) {
            x.k = XN;
            x.ns = ns.s;
            return x;
        }
        error_at(line, "the namespace %s has no %s", r->ns, name);
        return xerr();
    }
    if (r && r->k == XTONE) {
        int i;
        for (i = 0; i < g_hints.n; i++)
            if (((Hint *)g_hints.v[i])->kind == 'n' && !strcmp(((Hint *)g_hints.v[i])->name, r->ns) &&
                !tone_has(g_hints.v[i], name)) {
                error_at(line, "\"%s\" has no song, effect or instrument called %s", ((Hint *)g_hints.v[i])->file, name);
                return xerr();
            }
        return xv(t_tone, xprintf("%s_%s", r->c, name)), (x = xv(t_tone, xprintf("%s_%s", r->c, name))), x.k = XV, x;
    }
    if (r && r->k == XT) {
        rt = r->t;
        is_static_access = 1;
    } else if (r) {
        if (r->k == XM || r->k == XLAM) {
            val(f, r);
            return xerr();
        }
        if (r->k == XP || r->k == XI) {
            X v = xv(r->t, val(f, r));
            *r = v;
        }
        rt = r->t;
    } else
        rt = f->d->type;
    if (!rt || rt == t_error)
        return xerr();
    if (rt->k == TY_ARRAY && !is_static_access) {
        if (!strcmp(name, "Length"))
            return xv(t_int, xprintf("%s->length", null_checked(val(f, r))));
        if (!strcmp(name, "Rank"))
            return xconst_i(t_int, rt->rank);
        if (!strcmp(name, "GetLength") || !strcmp(name, "GetUpperBound") || !strcmp(name, "GetLowerBound")) {
            x = xv(rt, null_checked(val(f, r)));
            x.ns = !strcmp(name, "GetLength") ? "dim0" : !strcmp(name, "GetUpperBound") ? "dim1" : "dim2";
            return x;                                   /* the call is made in builtin_call */
        }
    }
    if (rt->k == TY_ENUM && !is_static_access && !strcmp(name, "HasFlag")) {
        x = xv(rt, val(f, r));
        x.ns = "hasflag";
        return x;
    }
    d = members_decl(rt);
    if (!d) {
        error_at(line, "%s has no members", type_name(rt));
        return xerr();
    }
    decl_header(d);
    m = find_member_in(d, name, &ms);
    if (!m && !ms.n && rt->k == TY_ENUM && !is_static_access) {
        /* an enum value has the int's members */
        m = find_member_in(g_prog->prims[BI_INT], name, &ms);
    }
    if (!m && !ms.n && rt->k == TY_DELEGATE && !strcmp(name, "Invoke") && !is_static_access) {
        x = *r;
        x.ns = "invoke";
        return x;
    }
    if (!m && !ms.n) {
        error_at(line, "%s has no member named %s%s", type_name(rt), name,
                 rt->k == TY_ARRAY && !strcmp(name, "Count") ? " (an array has Length)" :
                 is_string(rt) && !strcmp(name, "Count") ? " (a string has Length)" : "");
        return xerr();
    }
    if (ms.n) {
        int i;
        x.k = XM;
        x.cands = ms;
        x.rt = rt;
        for (i = 0; targs_nodes && i < targs_nodes->n; i++)
            vec_push(&x.targs, resolve_type(targs_nodes->v[i], &f->cx));
        if (!is_static_access && r) {
            x.c = val(f, r);
            x.rbase = r->rbase;
            if (r->k == XL && rt->k == TY_STRUCT)
                x.ns = "lvalue";
        } else {
            /* static: keep only the static methods */
            Vec st = {0};
            for (i = 0; i < ms.n; i++)
                if (((Member *)ms.v[i])->mods & M_STATIC || ((Member *)ms.v[i])->kind == MK_OPERATOR)
                    vec_push(&st, ms.v[i]);
            if (!st.n && r) {
                error_at(line, "%s.%s is an instance method: call it on an object", type_name(rt), name);
                return xerr();
            }
            if (st.n)
                x.cands = st;
        }
        return x;
    }
    switch (m->kind) {
    case MK_TYPE: {
        Vec ta = {0};
        int i;
        decl_header(m->nested);
        for (i = 0; targs_nodes && i < targs_nodes->n; i++)
            vec_push(&ta, resolve_type(targs_nodes->v[i], &f->cx));
        if (m->nested->tparams.n)
            return type_x(lookup_nested(rt, name, &ta, line), line);
        return type_x(m->nested->type, line);
    }
    case MK_ENUMVAL: {
        X cv;
        if (const_value(m, &cv)) {
            cv.t = m->owner->type;
            cv.c = cv.iv < 0 ? xprintf("(%lld)", cv.iv) : xprintf("%lld", cv.iv);
            return cv;
        }
        return xerr();
    }
    case MK_FIELD:
        if (m->mods & M_CONST) {
            X cv;
            if (const_value(m, &cv))
                return cv;
            return xerr();
        }
        if (m->mods & M_STATIC) {
            need_decl(m->owner);
            if (r && r->k != XT && !is_static_access)
                error_at(line, "%s is static: use %s.%s", name, m->owner->name, name);
            return xl(m->ty, m->cname);
        }
        if (is_static_access) {
            error_at(line, "%s is an instance field: it needs an object", name);
            return xerr();
        }
        {
            char *c = field_of(f, r, m);
            int lv = r->k == XL || (rt->k != TY_STRUCT);
            if (!lv && rt->k == TY_STRUCT && f->d->kind == DK_STRUCT && !strcmp(r->c, "(*self)"))
                lv = 1;
            x = lv ? xl(m->ty, c) : xv(m->ty, c);
            return x;
        }
    case MK_PROP:
        if ((m->mods & M_STATIC) != 0 && !is_static_access && r && r->k != XT)
            error_at(line, "%s is static: use %s.%s", name, m->owner->name, name);
        if (!(m->mods & M_STATIC) && is_static_access) {
            error_at(line, "%s is an instance property: it needs an object", name);
            return xerr();
        }
        x.k = XP;
        x.t = m->ty;
        x.mem = m;
        x.rt = rt;
        x.line = line;
        if (!(m->mods & M_STATIC) && r) {
            x.c = r->k == XV || r->k == XL ? r->c : val(f, r);
            x.rbase = r->rbase;
        }
        if (m->mods & M_STATIC)
            need_decl(m->owner);
        return x;
    }
    error_at(line, "%s cannot be used here", name);
    return xerr();
}

/* ---- strings: concatenation and interpolation --------------------------------------------- */
int g_tmpstr;

static char *enum_name_c(Type *t, char *v)
{
    return xprintf("%s(%s)", enum_names_fn(t->d), v);
}

static void sb_append(Fn *f, Buf *b, const char *sb, X *x, const char *fmt, const char *align, int line)
{
    char *v;
    char *fq = fmt ? lit_cstr(fmt) : "0";
    char *al = "0";
    Type *t = x->t;
    if (align) {
        char *e;
        long v = strtol(align, &e, 10);
        while (*e == ' ')
            e++;
        if (*e || e == align)
            error_at(line, "the alignment ,%s must be a whole number", align);
        else
            al = xprintf("%ld", v);
    }
    if (x->k == XLAM || x->k == XM || x->k == XT || x->k == XN) {
        val(f, x);
        return;
    }
    if (x->cst == 3) {
        if (x->slen)
            buf_printf(b, "cs_sb_str(&%s, %s, %s); ", sb, x->c, al);
        return;
    }
    v = val(f, x);
    if (!t || t == t_error)
        return;
    switch (t->k) {
    case TY_NULL: return;
    case TY_BOOL: buf_printf(b, "cs_sb_bool(&%s, %s, %s); ", sb, v, al); return;
    case TY_CHAR: buf_printf(b, "cs_sb_char(&%s, %s, %s); ", sb, v, al); return;
    case TY_SBYTE: case TY_BYTE: case TY_SHORT: case TY_USHORT: case TY_INT:
        buf_printf(b, "cs_sb_int(&%s, %s, %s, %s); ", sb, v, fq, al);
        return;
    case TY_UINT: buf_printf(b, "cs_sb_uint(&%s, %s, %s, %s); ", sb, v, fq, al); return;
    case TY_LONG: case TY_ULONG:
        g_prog->uses_long = 1;
        buf_printf(b, "cs_sb_long(&%s, %s, %d, %s, %s); ", sb, v, t->k == TY_ULONG, fq, al);
        return;
    case TY_FLOAT: case TY_DOUBLE: buf_printf(b, "cs_sb_float(&%s, %s, %s, %s); ", sb, v, fq, al); return;
    case TY_ENUM: buf_printf(b, "cs_sb_cstr(&%s, %s, %s); ", sb, enum_name_c(t, v), al); return;
    case TY_DELEGATE: buf_printf(b, "cs_sb_cstr(&%s, \"%s\", %s); ", sb, type_name(t), al); return;
    case TY_TONE: buf_printf(b, "cs_sb_cstr(&%s, \"tone\", %s); ", sb, al); return;
    case TY_STRUCT: {
        Vec ms = {0};
        Member *ts;
        Type *rt;
        Vec none = {0};
        find_member_in(t->d, "ToString", &ms);
        ts = ms.n ? ms.v[0] : NULL;
        if (ts && ts->owner == t->d && !ts->params.n) {
            X r = *x;
            buf_printf(b, "cs_sb_str(&%s, %s, %s); ", sb, call_method(f, ts, &r, &none, line, &rt, 0), al);
        } else
            buf_printf(b, "cs_sb_cstr(&%s, \"%s\", %s); ", sb, t->d->fullname, al);
        return;
    }
    default:
        if (is_string(t))
            buf_printf(b, "cs_sb_str(&%s, %s, %s); ", sb, v, al);
        else
            buf_printf(b, "cs_sb_obj(&%s, (cs_object *)(%s), %s, %s); ", sb, v, fq, al);
    }
}

static void concat_parts(Node *n, Vec *out)
{
    if (n->kind == E_BINARY && n->op == '+' && n->ival2 == 1) {
        concat_parts(n->a, out);
        concat_parts(n->b, out);
    } else if (n->kind == E_PAREN && n->a->kind == E_BINARY && n->a->ival2 == 1)
        concat_parts(n->a, out);
    else
        vec_push(out, n);
}

static void alloc_warning(Fn *f, int line)
{
    static int noted;
    int i, in_loop = 0;
    if (g_alloc_quiet || g_opts.alloc != ALLOC_MALLOC || !g_warn_alloc || f->d->lib)
        return;
    for (i = 0; i < f->jumps.n; i++)
        if (((Jump *)f->jumps.v[i])->kind == J_LOOP)
            in_loop = 1;
    if (!in_loop)
        return;
    warn_at(line, "this string is allocated in a loop and never freed (-Wno-alloc)");
    if (!noted) {
        noted = 1;
        note_at(line, "with --alloc=malloc (the default) nothing frees it: pass it straight to Console.Write or "
                      "Video.Print (which use scratch space), free it with v32.Delete, or use --alloc=gc or --alloc=arena");
    }
}

static X string_build(Fn *f, Vec *pieces, Vec *fmts, Vec *aligns, int line)
{
    Buf b = {0};
    char *sb = new_tmp(f);
    int i, tmp = g_tmpstr;
    g_tmpstr = 0;
    buf_printf(&b, "({ cs_sb %s; cs_sb_begin(&%s, %d); ", sb, sb, tmp);
    for (i = 0; i < pieces->n; i++) {
        X *x = pieces->v[i];
        sb_append(f, &b, sb, x, fmts ? fmts->v[i] : NULL, aligns ? aligns->v[i] : NULL, line);
    }
    buf_printf(&b, "cs_sb_end(&%s); })", sb);
    if (!tmp)
        alloc_warning(f, line);
    g_tmpstr = tmp;
    {
        X r = xv(t_string(), b.s);
        r.allocs = !tmp;
        return r;
    }
}

static X concat(Fn *f, Node *n)
{
    Vec nodes = {0}, xs = {0}, fmts = {0}, aligns = {0};
    int i, all_const = 1, plain = 1, tmp = g_tmpstr;
    g_tmpstr = 0;
    concat_parts(n, &nodes);
    for (i = 0; i < nodes.n; i++) {
        X *x = xcalloc(1, sizeof *x);
        Node *in = nodes.v[i];
        if (in->kind == E_INTERP) {             /* its parts go straight into this string */
            int k;
            for (k = 0; k < in->parts.n; k++) {
                IPart *p = in->parts.v[k];
                X *y = xcalloc(1, sizeof *y);
                *y = p->hole ? ex(f, in->list.v[k], NULL) : xconst_s(p->text, p->len);
                if (p->hole)
                    all_const = 0;
                vec_push(&xs, y);
                vec_push(&fmts, p->hole ? p->format : NULL);
                vec_push(&aligns, p->hole ? p->align : NULL);
                plain = 0;
            }
            continue;
        }
        *x = ex(f, nodes.v[i], NULL);
        vec_push(&fmts, NULL);
        vec_push(&aligns, NULL);
        if (x->cst != 3 && !(x->cst == 1 && x->t == t_char))
            all_const = 0;
        vec_push(&xs, x);
    }
    g_tmpstr = tmp;
    if (all_const) {
        /* "a" + "b" folds */
        Vec cps = {0};
        int *s, k = 0;
        for (i = 0; i < xs.n; i++) {
            X *x = xs.v[i];
            if (x->cst == 3) {
                int j;
                for (j = 0; j < x->slen; j++)
                    vec_push(&cps, (void *)(intptr_t)x->sv[j]);
            } else
                vec_push(&cps, (void *)(intptr_t)x->iv);
        }
        s = xcalloc(cps.n + 1, sizeof *s);
        for (k = 0; k < cps.n; k++)
            s[k] = (int)(intptr_t)cps.v[k];
        return xconst_s(s, cps.n);
    }
    if (xs.n == 2 && !tmp && plain) {
        X *a = xs.v[0], *b = xs.v[1];
        if (is_string(a->t) && is_string(b->t))
        {
            X r = xv(t_string(), xprintf("cs_concat2(%s, %s)", val(f, a), val(f, b)));
            alloc_warning(f, n->line);
            r.allocs = 1;
            return r;
        }
    }
    return string_build(f, &xs, &fmts, &aligns, n->line);
}

static X interp(Fn *f, Node *n)
{
    Vec xs = {0}, fmts = {0}, aligns = {0};
    int i, tmp = g_tmpstr;
    g_tmpstr = 0;
    for (i = 0; i < n->parts.n; i++) {
        IPart *p = n->parts.v[i];
        X *x = xcalloc(1, sizeof *x);
        if (p->hole) {
            *x = ex(f, n->list.v[i], NULL);
            vec_push(&fmts, p->format);
            vec_push(&aligns, p->align);
        } else {
            *x = xconst_s(p->text, p->len);
            vec_push(&fmts, NULL);
            vec_push(&aligns, NULL);
        }
        vec_push(&xs, x);
    }
    g_tmpstr = tmp;
    if (xs.n == 1 && ((X *)xs.v[0])->cst == 3)
        return *(X *)xs.v[0];
    return string_build(f, &xs, &fmts, &aligns, n->line);
}

/* ---- operators ----------------------------------------------------------------------------- */
static Type *promote(Type *a, Type *b)
{
    if (a->k == TY_DOUBLE || b->k == TY_DOUBLE)
        return t_double;
    if (a->k == TY_FLOAT || b->k == TY_FLOAT)
        return t_float;
    if (a->k == TY_ULONG || b->k == TY_ULONG)
        return t_ulong;
    if (a->k == TY_LONG || b->k == TY_LONG)
        return t_long;
    if (a->k == TY_UINT || b->k == TY_UINT) {
        Type *o = a->k == TY_UINT ? b : a;
        if (o->k == TY_SBYTE || o->k == TY_SHORT || o->k == TY_INT)
            return t_long;
        return t_uint;
    }
    return t_int;
}

/* as promote, with C#'s constant conversions: a constant int that is not negative is a uint
 * (or a ulong) beside one, so u == 0 stays a uint compare */
static Type *promote_x(X *a, X *b)
{
    Type *ta = a->t, *tb = b->t;
    if (ta->k == TY_UINT && b->cst == 1 && is_integral(tb) && b->iv >= 0 && b->iv <= 0xFFFFFFFFLL)
        tb = t_uint;
    else if (tb->k == TY_UINT && a->cst == 1 && is_integral(ta) && a->iv >= 0 && a->iv <= 0xFFFFFFFFLL)
        ta = t_uint;
    else if (ta->k == TY_ULONG && b->cst == 1 && b->iv >= 0)
        tb = t_ulong;
    else if (tb->k == TY_ULONG && a->cst == 1 && a->iv >= 0)
        ta = t_ulong;
    return promote(ta, tb);
}

static Type *promote1(Type *a)
{
    if (a->k == TY_FLOAT || a->k == TY_DOUBLE || a->k == TY_LONG || a->k == TY_ULONG || a->k == TY_UINT)
        return a;
    return t_int;
}

static const char *op_str(int op)
{
    static char b[4];
    switch (op) {
    case OP_EQ: return "==";
    case OP_NE: return "!=";
    case OP_LE: return "<=";
    case OP_GE: return ">=";
    case OP_ANDAND: return "&&";
    case OP_OROR: return "||";
    case OP_SHL: return "<<";
    case OP_SHR: return ">>";
    case OP_ADDEQ: return "+";
    case OP_SUBEQ: return "-";
    case OP_MULEQ: return "*";
    case OP_DIVEQ: return "/";
    case OP_MODEQ: return "%";
    case OP_ANDEQ: return "&";
    case OP_OREQ: return "|";
    case OP_XOREQ: return "^";
    case OP_SHLEQ: return "<<";
    case OP_SHREQ: return ">>";
    case OP_INC: return "++";
    case OP_DEC: return "--";
    }
    b[0] = (char)op;
    b[1] = 0;
    return b;
}

static const char *op_method_name(int op, int unary)
{
    switch (op) {
    case '+': return unary ? "op_UnaryPlus" : "op_Addition";
    case '-': return unary ? "op_UnaryNegation" : "op_Subtraction";
    case '*': return "op_Multiply";
    case '/': return "op_Division";
    case '%': return "op_Modulus";
    case '&': return "op_BitwiseAnd";
    case '|': return "op_BitwiseOr";
    case '^': return "op_ExclusiveOr";
    case OP_EQ: return "op_Equality";
    case OP_NE: return "op_Inequality";
    case '<': return "op_LessThan";
    case '>': return "op_GreaterThan";
    case OP_LE: return "op_LessThanOrEqual";
    case OP_GE: return "op_GreaterThanOrEqual";
    case OP_SHL: return "op_LeftShift";
    case OP_SHR: return "op_RightShift";
    case '!': return "op_LogicalNot";
    case '~': return "op_OnesComplement";
    case OP_INC: return "op_Increment";
    case OP_DEC: return "op_Decrement";
    }
    return NULL;
}

/* a user-defined operator for these operands, or NULL */
static int user_op(Fn *f, int op, X *a, X *b, int line, X *out)
{
    const char *name = op_method_name(op, b == NULL);
    Vec cands = {0};
    Decl *ds[2];
    int k, i;
    Arg args[2];
    Pick pk;
    Member *m;
    Vec cargs = {0};
    Type *rt;
    if (!name)
        return 0;
    ds[0] = a->t && (a->t->k == TY_CLASS || a->t->k == TY_STRUCT) && !is_string(a->t) ? a->t->d : NULL;
    ds[1] = b && b->t && (b->t->k == TY_CLASS || b->t->k == TY_STRUCT) && !is_string(b->t) && b->t->d != (ds[0])
                ? b->t->d
                : NULL;
    for (k = 0; k < 2; k++) {
        Decl *c = ds[k];
        int guard = 0;
        for (; c && guard++ < 50; c = c->kind == DK_CLASS ? base_decl(c) : NULL) {
            decl_header(c);
            for (i = 0; i < c->members.n; i++) {
                Member *m2 = c->members.v[i];
                if (m2->kind == MK_OPERATOR && !strcmp(m2->name, name))
                    vec_push(&cands, m2);
            }
        }
    }
    if (!cands.n)
        return 0;
    memset(args, 0, sizeof args);
    args[0].x = *a;
    if (b)
        args[1].x = *b;
    m = pick_overload(f, &cands, args, b ? 2 : 1, NULL, line, name + 3, &pk);
    if (!m) {
        *out = xerr();
        return 1;
    }
    convert_args(f, m, args, b ? 2 : 1, &pk, &cargs, line);
    *out = xv(m->ty, call_method(f, m, NULL, &cargs, line, &rt, 0));
    return 1;
}

static X fold_int(int op, Type *t, long long a, long long b, int line)
{
    long long r = 0;
    int is_bool = 0;
    switch (op) {
    case '+': r = a + b; break;
    case '-': r = a - b; break;
    case '*': r = a * b; break;
    case '/': if (!b) { error_at(line, "division by the constant 0"); return xconst_i(t, 0); } r = a / b; break;
    case '%': if (!b) { error_at(line, "division by the constant 0"); return xconst_i(t, 0); } r = a % b; break;
    case '&': r = a & b; break;
    case '|': r = a | b; break;
    case '^': r = a ^ b; break;
    case OP_SHL: r = a << (b & (is_long_type(t) ? 63 : 31)); break;
    case OP_SHR: r = is_unsigned(t) ? (long long)((unsigned long long)(t->k == TY_UINT ? (a & 0xFFFFFFFFLL) : a) >> (b & 63)) : a >> (b & 63); break;
    case OP_EQ: r = a == b; is_bool = 1; break;
    case OP_NE: r = a != b; is_bool = 1; break;
    case '<': r = a < b; is_bool = 1; break;
    case '>': r = a > b; is_bool = 1; break;
    case OP_LE: r = a <= b; is_bool = 1; break;
    case OP_GE: r = a >= b; is_bool = 1; break;
    }
    if (is_bool)
        return xconst_i(t_bool, r);
    if (t->k == TY_INT)
        r = (int)r;
    else if (t->k == TY_UINT)
        r = (unsigned)r;
    return xconst_i(t, r);
}

static X arith(Fn *f, Node *n, X a, X b, int op)
{
    Type *t;
    X r;
    int line = n->line;
    if (a.t == t_error || b.t == t_error)
        return xerr();
    if (user_op(f, op, &a, &b, line, &r))
        return r;
    /* enums */
    if (a.t->k == TY_ENUM || b.t->k == TY_ENUM) {
        Type *et = a.t->k == TY_ENUM ? a.t : b.t;
        if ((op == '&' || op == '|' || op == '^') && a.t == b.t) {
            if (a.cst == 1 && b.cst == 1) {
                r = fold_int(op, t_int, a.iv, b.iv, line);
                r.t = et;
                return r;
            }
            return xv(et, xprintf("(%s %s %s)", val(f, &a), op_str(op), val(f, &b)));
        }
        if ((op == '+' || op == '-') && (is_integral(a.t) || is_integral(b.t)))
            return xv(et, xprintf("(%s %s %s)", val(f, &a), op_str(op), val(f, &b)));
        if (op == '-' && a.t == b.t)
            return xv(t_int, xprintf("(%s - %s)", val(f, &a), val(f, &b)));
        error_at(line, "%s cannot be used on %s and %s", op_str(op), type_name(a.t), type_name(b.t));
        return xerr();
    }
    if (a.t == t_bool && b.t == t_bool && (op == '&' || op == '|' || op == '^')) {
        if (a.cst == 1 && b.cst == 1)
            return xconst_i(t_bool, op == '&' ? (a.iv & b.iv) : op == '|' ? (a.iv | b.iv) : (a.iv ^ b.iv));
        return xv(t_bool, xprintf("(%s %s %s)", val(f, &a), op_str(op), val(f, &b)));
    }
    if (!is_numeric(a.t) || !is_numeric(b.t)) {
        error_at(line, "%s cannot be used on %s and %s", op_str(op), type_name(a.t), type_name(b.t));
        return xerr();
    }
    if (op == OP_SHL || op == OP_SHR) {
        t = promote1(a.t);
        if (!is_integral(t) && !is_long_type(t)) {
            error_at(line, "shifts need integers");
            return xerr();
        }
        if (a.cst == 1 && b.cst == 1)
            return fold_int(op, t, a.iv, b.iv, line);
        return xv(t, xprintf("(%s %s %s)", cvt(f, &a, t, line, 0), op_str(op), cvt(f, &b, t_int, line, 0)));
    }
    t = promote_x(&a, &b);
    if ((op == '&' || op == '|' || op == '^' || op == '%') && is_float_type(t) && op != '%') {
        error_at(line, "%s needs integers", op_str(op));
        return xerr();
    }
    if (is_long_type(t))
        g_prog->uses_long = 1;
    if (a.cst && b.cst && a.cst <= 2 && b.cst <= 2) {
        if (is_float_type(t)) {
            double x = a.cst == 2 ? a.fv : (double)a.iv, y = b.cst == 2 ? b.fv : (double)b.iv, v = 0;
            switch (op) {
            case '+': v = x + y; break;
            case '-': v = x - y; break;
            case '*': v = x * y; break;
            case '/': v = x / y; break;
            default: goto nofold;
            }
            return xconst_f(t, (float)v);
        }
        if (a.cst == 1 && b.cst == 1) {
            X fx = fold_int(op, t, a.iv, b.iv, line);
            fx.hex = a.hex || b.hex;
            return fx;
        }
    }
nofold:
    if (op == '%' && is_float_type(t))
        return xv(t, xprintf("fmodf(%s, %s)", cvt(f, &a, t, line, 0), cvt(f, &b, t, line, 0)));
    if ((op == '/' || op == '%') && !is_float_type(t) && !(b.cst == 1 && b.iv != 0)) {
        /* the CPU stops on a division by zero: C# throws DivideByZeroException */
        char *ac = cvt(f, &a, t, line, 0), *bc = cvt(f, &b, t, line, 0), *tb = new_tmp(f);
        const char *ct = ctype(t);
        if (!is_simple(ac) && !a.cst) {
            char *ta = new_tmp(f);
            return xv(t, xprintf("({ %s %s = %s; %s %s = %s; if (!%s) cs_divzero(); %s %s %s; })", ct, ta, ac, ct, tb, bc,
                                 tb, ta, op_str(op), tb));
        }
        return xv(t, xprintf("({ %s %s = %s; if (!%s) cs_divzero(); %s %s %s; })", ct, tb, bc, tb, ac, op_str(op), tb));
    }
    return xv(t, xprintf("(%s %s %s)", cvt(f, &a, t, line, 0), op_str(op), cvt(f, &b, t, line, 0)));
}

static X compare(Fn *f, Node *n, X a, X b, int op)
{
    int line = n->line;
    X r;
    Type *t;
    if (a.t == t_error || b.t == t_error)
        return xerr();
    if (user_op(f, op, &a, &b, line, &r))
        return r;
    if (op == OP_EQ || op == OP_NE) {
        const char *neg = op == OP_NE ? "!" : "";
        if (is_string(a.t) && (is_string(b.t) || b.t->k == TY_NULL)) {
            if (b.t->k == TY_NULL)
                return xv(t_bool, xprintf("(%s %s 0)", val(f, &a), op == OP_EQ ? "==" : "!="));
            if (a.cst == 3 && b.cst == 3)
                return xconst_i(t_bool, (a.slen == b.slen && !memcmp(a.sv, b.sv, a.slen * sizeof(int))) == (op == OP_EQ));
            return xv(t_bool, xprintf("%scs_str_eq(%s, %s)", neg, val(f, &a), val(f, &b)));
        }
        if (is_string(b.t) && a.t->k == TY_NULL)
            return xv(t_bool, xprintf("(0 %s %s)", op == OP_EQ ? "==" : "!=", val(f, &b)));
        if (a.t->k == TY_DELEGATE || b.t->k == TY_DELEGATE) {
            char *ac = a.t->k == TY_NULL ? "((cs_delegate){0, 0})" : val(f, &a);
            char *bc = b.t->k == TY_NULL ? "((cs_delegate){0, 0})" : val(f, &b);
            if (a.k == XM || b.k == XM) {
                error_at(line, "compare a delegate with a method through a variable");
                return xerr();
            }
            return xv(t_bool, xprintf("%scs_deleq(%s, %s)", neg, ac, bc));
        }
        if ((is_ref_type(a.t) || a.t->k == TY_NULL) && (is_ref_type(b.t) || b.t->k == TY_NULL)) {
            if (a.t->k != TY_NULL && b.t->k != TY_NULL && imp_cost(a.t, b.t) < 0 && imp_cost(b.t, a.t) < 0 &&
                a.t->k != TY_IFACE && b.t->k != TY_IFACE)
                error_at(line, "%s and %s cannot be compared", type_name(a.t), type_name(b.t));
            return xv(t_bool, xprintf("((void *)(%s) %s (void *)(%s))", val(f, &a), op_str(op), val(f, &b)));
        }
        if (a.t == t_bool && b.t == t_bool) {
            if (a.cst == 1 && b.cst == 1)
                return xconst_i(t_bool, (a.iv == b.iv) == (op == OP_EQ));
            return xv(t_bool, xprintf("(%s %s %s)", val(f, &a), op_str(op), val(f, &b)));
        }
        if (a.t->k == TY_STRUCT || b.t->k == TY_STRUCT) {
            error_at(line, "%s has no operator %s", type_name(a.t->k == TY_STRUCT ? a.t : b.t), op_str(op));
            return xerr();
        }
    }
    if (a.t->k == TY_ENUM || b.t->k == TY_ENUM) {
        if (a.cst == 1 && b.cst == 1)
            return fold_int(op, t_int, a.iv, b.iv, line);
        return xv(t_bool, xprintf("(%s %s %s)", val(f, &a), op_str(op), val(f, &b)));
    }
    if (!is_numeric(a.t) || !is_numeric(b.t)) {
        error_at(line, "%s cannot compare %s and %s", op_str(op), type_name(a.t), type_name(b.t));
        return xerr();
    }
    t = promote_x(&a, &b);
    if (a.cst == 1 && b.cst == 1 && !is_float_type(t))
        return fold_int(op, t, a.iv, b.iv, line);
    return xv(t_bool, xprintf("(%s %s %s)", cvt(f, &a, t, line, 0), op_str(op), cvt(f, &b, t, line, 0)));
}

static int is_string_concat(X *a, X *b)
{
    return (is_string(a->t) && a->k != XM) || (is_string(b->t) && b->k != XM);
}

static X binary(Fn *f, Node *n)
{
    X a, b;
    int op = n->op;
    if (op == OP_ANDAND || op == OP_OROR) {
        char *ac = exb(f, n->a), *bc = exb(f, n->b);
        return xv(t_bool, xprintf("(%s %s %s)", ac, op_str(op), bc));
    }
    if (op == OP_QQ) {
        X ax;
        if (n->a->kind == E_MEMBER && (n->a->flags & NF_CONDACC)) {
            /* a?.b ?? c, b a value: c when a is null */
            X r = ex(f, n->a->a, NULL);
            if (r.t != t_error && is_ref_type(r.t)) {
                char *v = val(f, &r), *tmp = new_tmp(f);
                X m, rr = xv(r.t, tmp);
                m = member_access(f, &rr, n->a->name, &n->a->targs, n->line, 0);
                if (m.t != t_error && m.k != XM && m.t != t_void && !is_ref_type(m.t) && m.t->k != TY_DELEGATE) {
                    char *mv = val(f, &m);
                    char *bc = exv(f, n->b, m.t);
                    return xv(m.t, xprintf("({ %s %s = %s; %s ? %s : %s; })", ctype(r.t), tmp, v, tmp, mv, bc));
                }
            }
        }
        ax = ex(f, n->a, NULL);
        Type *t = ax.t;
        char *tmp, *bc;
        if (!is_ref_type(t) && t->k != TY_DELEGATE && t != t_error) {
            error_at(n->line, "?? needs a reference on its left, not %s", type_name(t));
            return xerr();
        }
        bc = exv(f, n->b, t);
        tmp = new_tmp(f);
        if (t->k == TY_DELEGATE)
            return xv(t, xprintf("({ cs_delegate %s = %s; %s.fn ? %s : %s; })", tmp, val(f, &ax), tmp, tmp, bc));
        return xv(t, xprintf("({ %s %s = %s; %s ? %s : %s; })", ctype(t), tmp, val(f, &ax), tmp, tmp, bc));
    }
    a = ex(f, n->a, NULL);
    b = ex(f, n->b, NULL);
    if (op == '+' && is_string_concat(&a, &b)) {
        n->ival2 = 1;
        if (n->a->kind == E_BINARY && n->a->op == '+' && is_string(a.t))
            n->a->ival2 = 1;
        return concat(f, n);
    }
    if (a.k != XV && a.k != XL)
        a = xv(a.t, val(f, &a));
    if (b.k != XV && b.k != XL)
        b = xv(b.t, val(f, &b));
    switch (op) {
    case OP_EQ: case OP_NE: case '<': case '>': case OP_LE: case OP_GE:
        return compare(f, n, a, b, op);
    }
    return arith(f, n, a, b, op);
}

static X unary(Fn *f, Node *n)
{
    X a = ex(f, n->a, NULL), r;
    Type *t;
    if (a.t == t_error)
        return a;
    if (a.k != XV && a.k != XL)
        a = xv(a.t, val(f, &a));
    if (user_op(f, n->op, &a, NULL, n->line, &r))
        return r;
    switch (n->op) {
    case '!':
        if (a.t != t_bool) {
            error_at(n->line, "! needs a bool, not %s", type_name(a.t));
            return xerr();
        }
        if (a.cst == 1)
            return xconst_i(t_bool, !a.iv);
        return xv(t_bool, xprintf("!%s", a.c));
    case '-': case '+':
        if (!is_numeric(a.t)) {
            error_at(n->line, "%c needs a number, not %s", n->op, type_name(a.t));
            return xerr();
        }
        t = promote1(a.t);
        if (t->k == TY_UINT && n->op == '-')
            t = t_long;
        if (n->op == '+')
            return a.cst ? a : xv(t, a.c);
        if (a.cst == 1) {
            X c = xconst_i(t, -a.iv);
            if (t == t_int && a.t == t_uint && a.iv == 2147483648LL)
                c = xconst_i(t_int, -2147483648LL);
            return c;
        }
        if (a.cst == 2)
            return xconst_f(t, -a.fv);
        return xv(t, xprintf("(-%s)", cvt(f, &a, t, n->line, 0)));
    case '~':
        if (a.t->k == TY_ENUM)
            return xv(a.t, xprintf("(~%s)", a.c));
        if (!is_integral(a.t) && !is_long_type(a.t)) {
            error_at(n->line, "~ needs an integer");
            return xerr();
        }
        t = promote1(a.t);
        if (a.cst == 1)
            return xconst_i(t, t->k == TY_UINT ? (~a.iv & 0xFFFFFFFFLL) : ~a.iv);
        return xv(t, xprintf("(~%s)", cvt(f, &a, t, n->line, 0)));
    }
    return xerr();
}

/* ---- assignment -------------------------------------------------------------------------- */
static char *set_prop(Fn *f, X *lhs, char *v, int line)
{
    Member *p = lhs->mem;
    Vec args = {0};
    Type *rt;
    if (lhs->k == XP) {
        if (!p->set) {
            if (direct_auto(p, lhs) && f->is_ctor) {
                /* a get-only auto-property, set in a constructor */
                X r = lhs->c ? xv(lhs->rt, lhs->c) : (f->struct_self ? xl(f->d->type, "(*self)") : xv(f->d->type, self_c(f)));
                if (lhs->c && lhs->rt && lhs->rt->k == TY_STRUCT && is_simple(lhs->c))
                    r.k = XL;
                return xprintf("%s = %s", field_of(f, &r, p->backing), v);
            }
            if (direct_auto(p, lhs) && (p->mods & M_STATIC))
                return xprintf("%s = %s", p->backing->cname, v);
            error_at(line, "the property %s has no set accessor", p->name);
            return v;
        }
        if (direct_auto(p, lhs)) {
            X r = lhs->c ? xv(lhs->rt, lhs->c) : (f->struct_self ? xl(f->d->type, "(*self)") : xv(f->d->type, self_c(f)));
            if (p->mods & M_STATIC)
                return xprintf("%s = %s", p->backing->cname, v);
            if (lhs->c && lhs->rt && lhs->rt->k == TY_STRUCT && is_simple(lhs->c))
                r.k = XL;
            return xprintf("%s = %s", field_of(f, &r, p->backing), v);
        }
        vec_push(&args, v);
        if (p->mods & M_STATIC)
            return call_method(f, p->set, NULL, &args, line, &rt, 0);
        {
            X r = lhs->c ? xv(lhs->rt, lhs->c) : (f->struct_self ? xl(f->d->type, "(*self)") : xv(f->d->type, self_c(f)));
            if (lhs->c && lhs->rt && lhs->rt->k == TY_STRUCT && is_simple(lhs->c))
                r.k = XL;
            return call_method(f, p->set, &r, &args, line, &rt, lhs->rbase);
        }
    }
    /* an indexer */
    {
        Arg *a;
        int na, i;
        Pick pk;
        Vec cands = {0}, cargs = {0};
        X r = xv(lhs->rt, lhs->c);
        if (!p->set) {
            error_at(line, "this indexer has no set accessor");
            return v;
        }
        if (lhs->rt && lhs->rt->k == TY_STRUCT && is_simple(lhs->c))
            r.k = XL;
        prep_args(f, &lhs->idx, &a, &na);
        {
            Arg *a2 = xcalloc(na + 2, sizeof *a2);
            for (i = 0; i < na; i++)
                a2[i] = a[i];
            a2[na].x = xv(p->ty, v);
            vec_push(&cands, p->set);
            if (!pick_overload(f, &cands, a2, na + 1, NULL, line, "the indexer", &pk))
                return v;
            convert_args(f, p->set, a2, na + 1, &pk, &cargs, line);
        }
        return call_method(f, p->set, &r, &cargs, line, &rt, lhs->rbase);
    }
}

/* the receiver of a property or indexer made safe to use twice */
static char *stable_receiver(Fn *f, X *lhs, Buf *pre)
{
    if (!lhs->c || is_simple(lhs->c))
        return lhs->c;
    if (lhs->rt && lhs->rt->k == TY_STRUCT) {
        char *t = new_tmp(f);
        buf_printf(pre, "%s *%s = &%s; ", ctype(lhs->rt), t, lhs->c);
        return xprintf("(*%s)", t);
    }
    {
        char *t = new_tmp(f);
        buf_printf(pre, "%s %s = %s; ", ctype(lhs->rt), t, lhs->c);
        return t;
    }
}

static X assign(Fn *f, Node *n, int novalue)
{
    X lhs = ex(f, n->a, NULL);
    int op = n->op;
    char *v;
    Type *t = lhs.t;
    if (lhs.t == t_error)
        return xerr();
    if (lhs.k != XL && lhs.k != XP && lhs.k != XI) {
        error_at(n->line, "the left of %s must be a variable, a field, a property or an element",
                 op == '=' ? "=" : op_str(op));
        return xerr();
    }
    if (op == '=') {
        v = exv(f, n->b, t);
        if (lhs.k == XL) {
            if (t->k == TY_STRUCT && !strcmp(lhs.c, "self"))
                return xv(t, xprintf("(*self = %s)", v));
            return xv(t, xprintf("(%s = %s)", lhs.c, v));
        }
        if (novalue)
            return xv(t_void, set_prop(f, &lhs, v, n->line));
        {
            char *tmp = new_tmp(f);
            Buf pre = {0};
            lhs.c = stable_receiver(f, &lhs, &pre);
            return xv(t, xprintf("({ %s%s %s = %s; %s; %s; })", pre.s ? pre.s : "", ctype(t), tmp, v,
                                 set_prop(f, &lhs, tmp, n->line), tmp));
        }
    }
    if (op == OP_QQEQ) {
        char *rc;
        if (!is_ref_type(t) && t->k != TY_DELEGATE) {
            error_at(n->line, "?\?= needs a reference on its left");
            return xerr();
        }
        rc = exv(f, n->b, t);
        if (lhs.k == XL)
            return xv(t, xprintf("(%s%s ? %s : (%s = %s))", lhs.c, t->k == TY_DELEGATE ? ".fn" : "", lhs.c, lhs.c, rc));
        error_at(n->line, "?\?= on a property is not supported");
        return xerr();
    }
    /* compound: lhs = lhs op rhs */
    {
        Node fake;
        X cur, rhs, res;
        Buf pre = {0};
        char *target = NULL;
        memset(&fake, 0, sizeof fake);
        fake.line = n->line;
        if (lhs.k == XL) {
            if (is_simple(lhs.c))
                target = lhs.c;
            else {
                char *p = new_tmp(f);
                buf_printf(&pre, "%s *%s = &%s; ", ctype(t), p, lhs.c);
                target = xprintf("(*%s)", p);
            }
            cur = xl(t, target);
        } else {
            lhs.c = stable_receiver(f, &lhs, &pre);
            cur = lhs;
            cur = xv(t, val(f, &cur));
        }
        if (t->k == TY_DELEGATE && (op == OP_ADDEQ || op == OP_SUBEQ)) {
            char *rc = exv(f, n->b, t);
            res = xv(t, xprintf("cs_dlg_%s(%s, %s, (void *)%s)", op == OP_ADDEQ ? "combine" : "remove", cur.c, rc,
                                multicast_fn(t)));
        } else if (op == OP_ADDEQ && is_string(t)) {
            X b = ex(f, n->b, NULL);
            Vec xs = {0};
            vec_push(&xs, &cur);
            vec_push(&xs, &b);
            if (is_string(b.t))
                res = xv(t_string(), xprintf("cs_concat2(%s, %s)", cur.c, val(f, &b)));
            else
                res = string_build(f, &xs, NULL, NULL, n->line);
        } else {
            int bop = op == OP_ADDEQ ? '+' : op == OP_SUBEQ ? '-' : op == OP_MULEQ ? '*' : op == OP_DIVEQ ? '/' :
                      op == OP_MODEQ ? '%' : op == OP_ANDEQ ? '&' : op == OP_OREQ ? '|' : op == OP_XOREQ ? '^' :
                      op == OP_SHLEQ ? OP_SHL : OP_SHR;
            rhs = ex(f, n->b, NULL);
            if (rhs.k != XV && rhs.k != XL && rhs.k != XP && rhs.k != XI)
                rhs = xv(rhs.t, val(f, &rhs));
            else if (rhs.k == XP || rhs.k == XI)
                rhs = xv(rhs.t, val(f, &rhs));
            res = arith(f, n, cur, rhs, bop);
            if (res.t == t_error)
                return res;
            if (res.t != t) {
                /* C#'s compound assignment casts back: byte b += 1 */
                X r2 = res;
                v = cvt(f, &r2, t, n->line, 1);
                res = xv(t, v);
            }
        }
        if (lhs.k == XL) {
            if (pre.s)
                return xv(t, xprintf("({ %s%s = %s; })", pre.s, target, res.c));
            return xv(t, xprintf("(%s = %s)", target, res.c));
        }
        {
            char *tmp = new_tmp(f);
            return xv(t, xprintf("({ %s%s %s = %s; %s; %s; })", pre.s ? pre.s : "", ctype(t), tmp, res.c,
                                 set_prop(f, &lhs, tmp, n->line), tmp));
        }
    }
}

static X incdec(Fn *f, Node *n, int post)
{
    X lhs = ex(f, n->a, NULL), r;
    Type *t = lhs.t;
    const char *o = n->op == OP_INC ? "+" : "-";
    if (t == t_error)
        return lhs;
    if (lhs.k != XL && lhs.k != XP && lhs.k != XI) {
        error_at(n->line, "%s needs a variable, a field, a property or an element", op_str(n->op));
        return xerr();
    }
    if ((t->k == TY_STRUCT || t->k == TY_CLASS) && user_op(f, n->op, &lhs, NULL, n->line, &r)) {
        if (lhs.k == XL)
            return xv(t, xprintf("(%s = %s)", lhs.c, r.c));
        error_at(n->line, "++ with an operator on a property is not supported");
        return xerr();
    }
    if (!is_numeric(t) && t->k != TY_ENUM) {
        error_at(n->line, "%s needs a number, not %s", op_str(n->op), type_name(t));
        return xerr();
    }
    if (lhs.k == XL && (t->k == TY_INT || t->k == TY_UINT || t->k == TY_LONG || t->k == TY_ULONG || is_float_type(t) ||
                        t->k == TY_ENUM))
        return xv(t, post ? xprintf("%s%s", lhs.c, op_str(n->op)) : xprintf("%s%s", op_str(n->op), lhs.c));
    if (lhs.k == XL) {
        char *p = lhs.c, *pre = "";
        char *tmp = new_tmp(f);
        if (!is_simple(p)) {
            char *pp = new_tmp(f);
            pre = xprintf("%s *%s = &%s; ", ctype(t), pp, p);
            p = xprintf("(*%s)", pp);
        }
        if (post)
            return xv(t, xprintf("({ %s%s %s = %s; %s = %s; %s; })", pre, ctype(t), tmp, p, p,
                                 narrow(t, xprintf("%s %s 1", tmp, o)), tmp));
        return xv(t, xprintf("({ %s%s = %s; })", pre, p, narrow(t, xprintf("%s %s 1", p, o))));
    }
    {
        Buf pre = {0};
        char *tmp = new_tmp(f), *nv;
        X cur;
        lhs.c = stable_receiver(f, &lhs, &pre);
        cur = lhs;
        nv = narrow(t, xprintf("%s %s 1", tmp, o));
        if (post)
            return xv(t, xprintf("({ %s%s %s = %s; %s; %s; })", pre.s ? pre.s : "", ctype(t), tmp, val(f, &cur),
                                 set_prop(f, &lhs, nv, n->line), tmp));
        return xv(t, xprintf("({ %s%s %s = %s; %s = %s; %s; %s; })", pre.s ? pre.s : "", ctype(t), tmp, val(f, &cur),
                             tmp, nv, set_prop(f, &lhs, tmp, n->line), tmp));
    }
}

/* ---- arrays and new ------------------------------------------------------------------------- */
static char *elem_ptr(Type *at)
{
    return xprintf("(%s *)", ctype(at->elem));
}

/* NAME[y, x] of a #tilemap: v32cc's array in ROM, to read only, checked like an array */
static X map_index(Fn *f, Node *n, const char *name)
{
    Hint *h = NULL;
    char *y, *x;
    int i;
    for (i = 0; i < g_hints.n; i++)
        if (!strcmp(((Hint *)g_hints.v[i])->name, name))
            h = g_hints.v[i];
    if (n->list.n != 2) {
        error_at(n->line, "a tile map takes 2 indexes: %s[y, x]", name);
        return xerr();
    }
    y = exv(f, n->list.v[0], t_int);
    x = exv(f, n->list.v[1], t_int);
    if (g_opts.bounds_check) {
        const char *ck = g_opts.inline_checks ? "CS_IX" : "cs_ix";      /* (csrt.h) */
        y = xprintf("%s(%s, %d)", ck, y, h->height);
        x = xprintf("%s(%s, %d)", ck, x, h->width);
    }
    return xv(t_int, xprintf("CSH_%s[%s][%s]", name, y, x));
}

static X index_x(Fn *f, Node *n)
{
    X a = ex(f, n->a, NULL);
    Type *t = a.t;
    if (t == t_error)
        return a;
    if (a.k == XMAP)
        return map_index(f, n, a.ns);
    if (a.k == XP || a.k == XI)
        a = xv(t, val(f, &a));
    if (a.k == XT || a.k == XN || a.k == XM) {
        val(f, &a);
        return xerr();
    }
    if (t->k == TY_ARRAY) {
        char *ac = val(f, &a), *pre = "", *arr = ac, *idx;
        if (n->list.n != t->rank) {
            error_at(n->line, "this array takes %d index%s", t->rank, t->rank == 1 ? "" : "es");
            return xerr();
        }
        if (!is_simple(ac)) {
            arr = new_tmp(f);
            pre = xprintf("cs_array *%s = %s; ", arr, ac);
        }
        if (t->rank == 1) {
            char *i = exv(f, n->list.v[0], t_int);
            if (g_opts.bounds_check && g_opts.inline_checks)        /* cs_ck without the call (csrt.h) */
                return xl(t->elem, xprintf("CS_AT(%s, %s, %s)", elem_ptr(t), ac, i));
            idx = g_opts.bounds_check ? xprintf("cs_ck(%s, %s)", null_checked(arr), i) : i;
        } else if (t->rank == 2) {
            char *i = exv(f, n->list.v[0], t_int), *j = exv(f, n->list.v[1], t_int);
            idx = g_opts.bounds_check ? xprintf("cs_ck2(%s, %s, %s)", arr, i, j) : xprintf("(%s) * %s->cols + (%s)", i, arr, j);
        } else {
            char *i = exv(f, n->list.v[0], t_int), *j = exv(f, n->list.v[1], t_int), *k = exv(f, n->list.v[2], t_int);
            idx = xprintf("cs_ck3(%s, %s, %s, %s)", arr, i, j, k);
        }
        if (*pre)
            return xl(t->elem, xprintf("(*({ %s&(%s(%s + 1))[%s]; }))", pre, elem_ptr(t), arr, idx));
        return xl(t->elem, xprintf("(%s(%s + 1))[%s]", elem_ptr(t), arr, idx));
    }
    {
        Decl *d = members_decl(t);
        Member *ix = d ? find_indexer(d) : NULL;
        X x;
        if (!ix) {
            error_at(n->line, "%s cannot be indexed", type_name(t));
            return xerr();
        }
        member_sig(ix);
        memset(&x, 0, sizeof x);
        x.k = XI;
        x.t = ix->ty;
        x.mem = ix;
        x.rt = t;
        x.c = val(f, &a);
        x.idx = n->list;
        x.line = n->line;
        x.rbase = a.rbase;
        return x;
    }
}

static char *array_fill(Fn *f, Type *at, Node *init, int line);

/* the run time's array maker: the plain one when the elements hold no references */
static char *newarr_fn(Type *et, int rank)
{
    return xprintf("cs_newarr%s%s", rank == 2 ? "2" : "", type_holds_refs(et) ? "" : "_plain");
}

static char *new_array_c(Fn *f, Type *at, Vec *dims, Node *init, int line)
{
    Type *et = at->elem;
    if (et->k == TY_STRUCT)
        need_decl(et->d);
    if (init && !dims->n)
        return array_fill(f, at, init, line);
    if (at->rank == 1) {
        char *n = exv(f, dims->v[0], t_int);
        if (init) {
            X nx = ex(f, dims->v[0], t_int);
            if (nx.cst == 1 && nx.iv != init->list.n)
                error_at(line, "the array is %lld long but its initializer has %d values", nx.iv, init->list.n);
            return array_fill(f, at, init, line);
        }
        return xprintf("%s(%s, sizeof(%s))", newarr_fn(et, 1), n, ctype(et));
    }
    if (at->rank == 2) {
        if (init)
            return array_fill(f, at, init, line);
        return xprintf("%s(%s, %s, sizeof(%s))", newarr_fn(et, 2), exv(f, dims->v[0], t_int), exv(f, dims->v[1], t_int), ctype(et));
    }
    error_at(line, "arrays of rank 3 are not supported");
    return "0";
}

/* could this be a constant? (judged without translating it) */
static int const_looking(Node *n)
{
    switch (n->kind) {
    case E_INT: case E_FLOAT: case E_STR: case E_CHAR: case E_BOOL: case E_NULL: case E_NAME:
        return 1;
    case E_MEMBER:
        return n->a && const_looking(n->a);
    case E_PAREN: case E_CAST:
        return n->a && const_looking(n->a);
    case E_UNARY:
        return (n->op == '-' || n->op == '+' || n->op == '~') && const_looking(n->a);
    case E_BINARY:
        return const_looking(n->a) && const_looking(n->b);
    }
    return 0;
}

/* array values that are all constants (numbers, or strings) become a table in ROM, copied in one
 * go: smaller and faster than an assignment for each. Returns its name, or NULL. */
static char *rom_table(Fn *f, Type *et, Vec *vals)
{
    static int count;
    Buf b = {0};
    int i, str = is_string(et);
    char *name;
    if (vals->n < 4 || g_probe || is_long_type(et) || !(is_prim(et) || et->k == TY_ENUM || str))
        return NULL;
    for (i = 0; i < vals->n; i++)
        if (!const_looking(vals->v[i]))
            return NULL;
    for (i = 0; i < vals->n; i++) {
        X x = ex(f, vals->v[i], et);
        if (!(x.cst == 1 || x.cst == 2 || (str && (x.cst == 3 || (x.t && x.t->k == TY_NULL)))))
            return NULL;
    }
    for (i = 0; i < vals->n; i++)
        buf_printf(&b, "%s%s", i ? (i % 16 ? ", " : ",\n    ") : "", exv(f, vals->v[i], et));
    name = xprintf("cs_tab%d", count++);
    buf_printf(&o_data, "static %s const %s[] = {\n    %s};\n", ctype(et), name, b.s);
    return name;
}

static char *array_fill(Fn *f, Type *at, Node *init, int line)
{
    Buf b = {0};
    char *t = new_tmp(f), *rom;
    Type *et = at->elem;
    int i;
    if (at->rank == 1 && (rom = rom_table(f, et, &init->list)))
        return xprintf("cs_newarr_rom(%s, %d, sizeof(%s), 0, %d)", rom, init->list.n, ctype(et), !type_holds_refs(et));
    if (at->rank == 2) {
        Vec all = {0};
        int ok = init->list.n > 0, k;
        for (i = 0; ok && i < init->list.n; i++) {
            Node *row = init->list.v[i];
            if (row->kind != E_ARRAYINIT || row->list.n != ((Node *)init->list.v[0])->list.n)
                ok = 0;
            for (k = 0; ok && k < row->list.n; k++)
                vec_push(&all, row->list.v[k]);
        }
        if (ok && (rom = rom_table(f, et, &all)))
            return xprintf("cs_newarr_rom(%s, %d, sizeof(%s), %d, %d)", rom, all.n, ctype(et), all.n / init->list.n,
                           !type_holds_refs(et));
    }
    if (at->rank == 2) {
        int rows = init->list.n, cols = rows ? ((Node *)init->list.v[0])->list.n : 0, k = 0;
        buf_printf(&b, "({ cs_array *%s = %s(%d, %d, sizeof(%s)); ", t, newarr_fn(et, 2), rows, cols, ctype(et));
        for (i = 0; i < rows; i++) {
            Node *row = init->list.v[i];
            int j;
            if (row->kind != E_ARRAYINIT || row->list.n != cols) {
                error_at(row->line, "each row of the initializer needs %d values", cols);
                continue;
            }
            for (j = 0; j < cols; j++)
                buf_printf(&b, "((%s *)(%s + 1))[%d] = %s; ", ctype(et), t, k++, exv(f, row->list.v[j], et));
        }
        buf_printf(&b, "%s; })", t);
        return b.s;
    }
    buf_printf(&b, "({ cs_array *%s = %s(%d, sizeof(%s)); ", t, newarr_fn(et, 1), init->list.n, ctype(et));
    for (i = 0; i < init->list.n; i++) {
        Node *e = init->list.v[i];
        char *c;
        if (e->kind == E_ARRAYINIT) {
            if (et->k != TY_ARRAY) {
                error_at(e->line, "{ } here needs an array element");
                continue;
            }
            c = array_fill(f, et, e, e->line);
        } else
            c = exv(f, e, et);
        buf_printf(&b, "((%s *)(%s + 1))[%d] = %s; ", ctype(et), t, i, c);
    }
    buf_printf(&b, "%s; })", t);
    (void)line;
    return b.s;
}

static X new_object(Fn *f, Node *n, Type *want)
{
    Type *t = resolve_type(n->tref, &f->cx);
    Decl *d;
    Vec ctors = {0};
    int i;
    Arg *args;
    int na;
    Pick pk;
    Member *ctor;
    Vec cargs = {0};
    char *c;
    (void)want;
    if (!t || t == t_error)
        return xerr();
    if (t->k == TY_DELEGATE) {
        /* new Action(Method) */
        X a;
        if (n->list.n != 1) {
            error_at(n->line, "new %s takes one method", type_name(t));
            return xerr();
        }
        a = ex(f, n->list.v[0], t);
        if (((Node *)n->list.v[0])->kind == E_LAMBDA) {
            memset(&a, 0, sizeof a);
            a.k = XLAM;
            a.n = n->list.v[0];
        }
        return xv(t, cvt(f, &a, t, n->line, 0));
    }
    if (is_prim(t) || t->k == TY_ENUM) {
        if (n->list.n)
            error_at(n->line, "new %s() takes no arguments", type_name(t));
        return xv(t, zero_value(t));
    }
    if (t->k != TY_CLASS && t->k != TY_STRUCT) {
        error_at(n->line, "%s cannot be created with new", type_name(t));
        return xerr();
    }
    d = t->d;
    decl_header(d);
    if (d->mods & M_ABSTRACT) {
        error_at(n->line, "%s is abstract: create one of its derived classes", d->name);
        return xerr();
    }
    if (d->is_static) {
        error_at(n->line, "%s is static: it has no instances", d->name);
        return xerr();
    }
    if (d == g_prog->string) {
        /* new string(chars), new string(chars, start, length), new string(c, count) */
        Member *sm;
        Pick spk;
        Vec sargs = {0};
        Buf b = {0};
        for (i = 0; i < d->members.n; i++) {
            Member *m = d->members.v[i];
            if (m->kind == MK_METHOD && !strcmp(m->name, "__New"))
                vec_push(&ctors, m);
        }
        prep_args(f, &n->list, &args, &na);
        sm = pick_overload(f, &ctors, args, na, NULL, n->line, "new string", &spk);
        if (!sm)
            return xerr();
        convert_args(f, sm, args, na, &spk, &sargs, n->line);
        need_method(sm);
        buf_printf(&b, "%s(", sm->native);
        for (i = 0; i < sargs.n; i++)
            buf_printf(&b, "%s%s", i ? ", " : "", (char *)sargs.v[i]);
        buf_putc(&b, ')');
        {
            X r = xv(t, b.s);
            r.allocs = 1;
            if (n->c)
                error_at(n->line, "a string has no initializer");
            return r;
        }
    }
    if (d->kind == DK_CLASS)
        default_ctor(d);
    for (i = 0; i < d->members.n; i++) {
        Member *m = d->members.v[i];
        if (m->kind == MK_CTOR)
            vec_push(&ctors, m);
    }
    prep_args(f, &n->list, &args, &na);
    if (!ctors.n) {
        if (d->kind == DK_STRUCT && na == 0)
            goto zero_struct;
        error_at(n->line, "%s has no constructor", d->name);
        return xerr();
    }
    if (d->kind == DK_STRUCT && na == 0) {
        int any0 = 0;
        for (i = 0; i < ctors.n; i++)
            if (!((Member *)ctors.v[i])->params.n && ((Member *)ctors.v[i])->body)
                any0 = 1;
        if (!any0)
            goto zero_struct;
    }
    ctor = pick_overload(f, &ctors, args, na, NULL, n->line, xprintf("new %s", d->name), &pk);
    if (!ctor)
        return xerr();
    convert_args(f, ctor, args, na, &pk, &cargs, n->line);
    need_method(ctor);
    need_decl(d);
    if (d->kind == DK_CLASS)
        need_desc(d);
    {
        Buf b = {0};
        buf_printf(&b, "%s(", ctor_new_name(ctor));
        for (i = 0; i < cargs.n; i++)
            buf_printf(&b, "%s%s", i ? ", " : "", (char *)cargs.v[i]);
        buf_putc(&b, ')');
        c = b.s;
    }
    goto inits;
zero_struct:
    need_decl(d);
    {
        Member *dc = default_ctor(d);
        if (dc) {
            need_method(dc);
            c = xprintf("%s()", ctor_new_name(dc));
        } else
            c = zero_value(t);
    }
inits:
    if (n->c) {
        /* object and collection initializers */
        char *tmp = new_tmp(f);
        Buf b = {0};
        Node *init = n->c;
        buf_printf(&b, "({ %s %s = %s; ", ctype(t), tmp, c);
        for (i = 0; i < init->list.n; i++) {
            Node *e = init->list.v[i];
            X r = d->kind == DK_STRUCT ? xl(t, tmp) : xv(t, tmp);
            if (e->kind == E_ASSIGN && e->a->kind == E_NAME) {
                X lhs = member_access(f, &r, e->a->name, NULL, e->line, 0);
                if (lhs.t == t_error)
                    continue;
                if (lhs.k == XL)
                    buf_printf(&b, "%s = %s; ", lhs.c, exv(f, e->b, lhs.t));
                else if (lhs.k == XP)
                    buf_printf(&b, "%s; ", set_prop(f, &lhs, exv(f, e->b, lhs.t), e->line));
                else
                    error_at(e->line, "%s cannot be set here", e->a->name);
            } else if (e->kind == E_ASSIGN && e->a->kind == E_INDEX) {
                Node ix;
                X lhs;
                memset(&ix, 0, sizeof ix);
                ix = *e->a;
                {
                    Node *nn = new_node(E_NAME, e->line);
                    nn->name = "<init>";
                    (void)nn;
                }
                {
                    X ixx;
                    Decl *dd = members_decl(t);
                    Member *im = find_indexer(dd);
                    if (!im) {
                        error_at(e->line, "%s has no indexer", type_name(t));
                        continue;
                    }
                    member_sig(im);
                    memset(&ixx, 0, sizeof ixx);
                    ixx.k = XI;
                    ixx.t = im->ty;
                    ixx.mem = im;
                    ixx.rt = t;
                    ixx.c = tmp;
                    ixx.idx = e->a->list;
                    ixx.line = e->line;
                    lhs = ixx;
                    buf_printf(&b, "%s; ", set_prop(f, &lhs, exv(f, e->b, im->ty), e->line));
                }
            } else {
                /* a collection initializer: Add(...) */
                Vec ms = {0};
                Node call;
                X mx;
                memset(&call, 0, sizeof call);
                call.kind = E_CALL;
                call.line = e->line;
                if (e->kind == E_ARRAYINIT)
                    call.list = e->list;
                else
                    vec_push(&call.list, e);
                find_member_in(d, "Add", &ms);
                if (!ms.n) {
                    error_at(e->line, "%s has no Add method for a collection initializer", d->name);
                    continue;
                }
                memset(&mx, 0, sizeof mx);
                mx.k = XM;
                mx.cands = ms;
                mx.rt = t;
                mx.c = tmp;
                mx.line = e->line;
                if (d->kind == DK_STRUCT)
                    mx.ns = "lvalue";
                buf_printf(&b, "%s; ", do_call(f, &mx, &call).c);
            }
        }
        buf_printf(&b, "%s; })", tmp);
        c = b.s;
    }
    return xv(t, c);
}

/* ---- casts and type tests ------------------------------------------------------------------- */
static X cast_x(Fn *f, Node *n)
{
    Type *t = resolve_type(n->tref, &f->cx);
    X a;
    if (!t || t == t_error)
        return xerr();
    a = ex(f, n->a, t);
    if (a.t == t_error)
        return a;
    if (a.cst == 1 && is_integral(t) && is_integral(a.t)) {
        long long v = a.iv;
        switch (t->k) {
        case TY_BYTE: v &= 255; break;
        case TY_SBYTE: v = (signed char)v; break;
        case TY_SHORT: v = (short)v; break;
        case TY_USHORT: case TY_CHAR: v &= 65535; break;
        case TY_INT: v = (int)v; break;
        case TY_UINT: v = (unsigned)v; break;
        }
        return xconst_i(t, v);
    }
    if (a.cst == 1 && t->k == TY_ENUM) {
        X c = xconst_i(t_int, a.iv);
        c.t = t;
        return c;
    }
    if (a.cst == 1 && is_float_type(t))
        return xconst_f(t, (double)a.iv);
    if (a.cst == 2 && is_float_type(t))
        return xconst_f(t, a.fv);
    if (a.cst == 2 && is_integral(t))
        return xconst_i(t, (long long)a.fv);
    if (a.cst == 3 && is_string(t))
        return a;
    if (is_long_type(t))
        g_prog->uses_long = 1;
    return xv(t, cvt(f, &a, t, n->line, 1));
}

static char *type_test(Fn *f, char *v, Type *from, Type *t, int line)
{
    if (is_ref_type(t)) {
        if (t->k == TY_ARRAY)
            return xprintf("cs_is((cs_object *)(%s), &cs_array_type)", v);
        if (is_object(t))
            return xprintf("((%s) != 0)", v);
        need_desc(t->d);
        return xprintf("cs_is((cs_object *)(%s), %s)", v, desc_ref(t->d));
    }
    if (is_prim(t) || t->k == TY_STRUCT || t->k == TY_ENUM) {
        need_box(t);
        return xprintf("cs_is((cs_object *)(%s), %s)", v, xprintf("%s_desc()", box_fn(t)));
    }
    (void)from;
    (void)f;
    error_at(line, "is cannot test for %s", type_name(t));
    return "0";
}

/* ---- patterns ------------------------------------------------------------------------------- */
/* a constant pattern against an object (o is 5, case Dir.Up:, "yes" => ...): it has to hold a value of the
 * constant's type, and that value. NULL when the local is no object, or the constant no value */
char *boxed_const(Fn *f, const char *lname, Type *t, Node *c)
{
    X cv, o, un;
    Node cmp;
    if (!is_object(t) || c->kind == E_NULL)
        return NULL;
    cv = ex(f, c, NULL);
    if (!cv.t || cv.t == t_error || !(is_prim(cv.t) || cv.t->k == TY_ENUM || is_string(cv.t)))
        return NULL;
    o = ex(f, name_node(lname, c->line), NULL);
    un = xv(cv.t, cvt(f, &o, cv.t, c->line, 1));
    memset(&cmp, 0, sizeof cmp);
    cmp.line = c->line;
    return xprintf("(%s && %s)", type_test(f, val(f, &o), t, cv.t, c->line), compare(f, &cmp, un, cv, OP_EQ).c);
}

static int pat_binds(Node *p)
{
    if (!p)
        return 0;
    if ((p->op == 't' || p->op == 'v') && p->name)
        return 1;
    return p->op != 'c' && p->op != 'r' && p->op != 'q' && (pat_binds(p->a) || pat_binds(p->b));
}

/* the C test of the local lname (a C# name in scope, of type t) against the pattern p */
char *pat_test(Fn *f, Node *p, const char *lname, Type *t)
{
    switch (p->op) {
    case '_':
        return "1";
    case '&':
        return xprintf("(%s && %s)", pat_test(f, p->a, lname, t), pat_test(f, p->b, lname, t));
    case '|':
        if (pat_binds(p->a) || pat_binds(p->b))
            error_at(p->line, "a pattern with or cannot declare a variable");
        return xprintf("(%s || %s)", pat_test(f, p->a, lname, t), pat_test(f, p->b, lname, t));
    case '!':
        if (pat_binds(p->a))
            error_at(p->line, "a pattern with not cannot declare a variable");
        return xprintf("!%s", pat_test(f, p->a, lname, t));
    case 'n': {
        Node *is = new_node(E_IS, p->line);
        is->a = name_node(lname, p->line);
        is->b = new_node(E_NULL, p->line);
        return exb(f, is);
    }
    case 'v': {
        Local *l = add_local(f, p->name, t, p->line);
        buf_puts(&f->hoist, hoist_local(l, ctype(t)));
        l->assigned = 1;
        return xprintf("((%s = %s), 1)", l->cname, exv(f, name_node(lname, p->line), t));
    }
    case 'r': case 'c': {
        Node *cmp = new_node(E_BINARY, p->line);
        char *boxed = p->op == 'c' ? boxed_const(f, lname, t, p->b) : NULL;
        if (boxed)
            return boxed;
        cmp->op = p->op == 'c' ? OP_EQ : (int)p->ival;
        cmp->a = name_node(lname, p->line);
        cmp->b = p->b;
        if (p->op == 'r' && !is_prim(t) && t->k != TY_ENUM)
            error_at(p->line, "a relational pattern (< > <= >=) needs a number, a char or an enum, not %s",
                     type_name(t));
        return exb(f, cmp);
    }
    case 'q':
        if (p->tref && resolve_type_q(p->tref, &f->cx, 1)) {
            Node *is = new_node(E_IS, p->line);
            is->a = name_node(lname, p->line);
            is->tref = p->tref;
            return exb(f, is);
        } else {
            Node *cmp = new_node(E_BINARY, p->line);
            char *boxed = boxed_const(f, lname, t, p->b);
            if (boxed)
                return boxed;
            cmp->op = OP_EQ;
            cmp->a = name_node(lname, p->line);
            cmp->b = p->b;
            return exb(f, cmp);
        }
    case 't': {
        Node *is = new_node(E_IS, p->line);
        is->a = name_node(lname, p->line);
        is->tref = p->tref;
        is->name = p->name;
        return exb(f, is);
    }
    }
    return "0";
}

/* x is <pattern> */
static X is_pat_x(Fn *f, Node *n)
{
    X a = ex(f, n->a, NULL);
    char *v;
    Local *l;
    static int seq;
    if (a.t == t_error)
        return xv(t_bool, "0");
    v = val(f, &a);
    l = add_local(f, xprintf("$is%d", ++seq), a.t, n->line);
    buf_puts(&f->hoist, hoist_local(l, ctype(a.t)));
    l->assigned = 1;
    return xv(t_bool, xprintf("((%s = %s), %s)", l->cname, v, pat_test(f, n->d, l->name, a.t)));
}

/* x switch { pattern [when c] => value, ... } */
static X switchx_x(Fn *f, Node *n, Type *want)
{
    X a = ex(f, n->a, NULL);
    Local *l;
    Type *t = NULL;
    X *rs;
    char **tests;
    int i;
    static int seq;
    Buf b = {0};
    if (a.t == t_error)
        return xerr();
    if (!n->list.n) {
        error_at(n->line, "the switch expression has no arms");
        return xerr();
    }
    l = add_local(f, xprintf("$sx%d", ++seq), a.t, n->line);
    buf_puts(&f->hoist, hoist_local(l, ctype(a.t)));
    l->assigned = 1;
    rs = xcalloc(n->list.n, sizeof *rs);
    tests = xcalloc(n->list.n, sizeof *tests);
    for (i = 0; i < n->list.n; i++) {
        Node *arm = n->list.v[i];
        Scope sc;
        push_scope(f, &sc);
        tests[i] = pat_test(f, arm->a, l->name, a.t);
        if (arm->b)
            tests[i] = xprintf("(%s && %s)", tests[i], exb(f, arm->b));
        rs[i] = ex(f, arm->c, want);
        pop_scope(f);
        if (rs[i].t == t_error)
            return xerr();
        if (rs[i].k == XLAM || rs[i].k == XM || rs[i].t->k == TY_NULL || rs[i].k == XTONE || rs[i].k == XMAP)
            continue;
        if (!t)
            t = rs[i].t;
        else if (t == rs[i].t || imp_cost(rs[i].t, t) >= 0)
            ;
        else if (imp_cost(t, rs[i].t) >= 0)
            t = rs[i].t;
        else if (want && imp_cost(t, want) >= 0 && imp_cost(rs[i].t, want) >= 0)
            t = want;
        else {
            error_at(((Node *)n->list.v[i])->line, "the arms of the switch give %s and %s, which do not convert to one another",
                     type_name(t), type_name(rs[i].t));
            return xerr();
        }
    }
    if (!t)
        t = want;
    if (!t) {
        error_at(n->line, "the switch expression needs a type here (its arms give only null or lambdas)");
        return xerr();
    }
    buf_printf(&b, "({ %s r_; %s = %s; ", ctype(t), l->cname, val(f, &a));
    for (i = 0; i < n->list.n; i++) {
        Node *arm = n->list.v[i];
        buf_printf(&b, "%sif (%s) r_ = %s; ", i ? "else " : "", tests[i], cvt(f, &rs[i], t, arm->line, 0));
        if (!strcmp(tests[i], "1")) {
            if (i + 1 < n->list.n)
                error_at(((Node *)n->list.v[i + 1])->line, "this arm is never reached: the one before matches everything");
            break;
        }
    }
    if (i == n->list.n)
        buf_puts(&b, "else cs_switch_fail(); ");
    buf_puts(&b, "r_; })");
    return xv(t, b.s);
}

static X is_x(Fn *f, Node *n)
{
    X a;
    if (n->d)
        return is_pat_x(f, n);
    if (n->tref && !n->name && n->list.n && !resolve_type_q(n->tref, &f->cx, 1)) {
        Node c = *n;                    /* x is Dir.Up: no type of that name, so a constant */
        c.b = n->list.v[0];
        c.tref = NULL;
        c.list.n = 0;
        return is_x(f, &c);
    }
    a = ex(f, n->a, NULL);
    char *v, *tmp;
    Type *t;
    if (a.t == t_error)
        return xv(t_bool, "0");
    v = val(f, &a);
    if (n->b && !n->tref) {
        /* a constant pattern: is null, is 5, is not null */
        X c = ex(f, n->b, a.t);
        X r;
        if (c.t->k == TY_NULL) {
            if (a.t->k == TY_DELEGATE)
                return xv(t_bool, xprintf("(%s(%s).fn %s 0)", "", v, n->op == '!' ? "!=" : "=="));
            return xv(t_bool, xprintf("((void *)(%s) %s 0)", v, n->op == '!' ? "!=" : "=="));
        }
        if (is_object(a.t)) {
            static int seq;
            Local *l = add_local(f, xprintf("$ib%d", ++seq), a.t, n->line);
            buf_puts(&f->hoist, hoist_local(l, ctype(a.t)));
            l->assigned = 1;
            tmp = boxed_const(f, l->name, a.t, n->b);
            if (tmp)
                return xv(t_bool, xprintf("((%s = %s), %s%s)", l->cname, v, n->op == '!' ? "!" : "", tmp));
        }
        {
            Node cmp;
            memset(&cmp, 0, sizeof cmp);
            cmp.line = n->line;
            r = compare(f, &cmp, xv(a.t, v), c, OP_EQ);
            if (n->op == '!')
                r.c = xprintf("!%s", r.c);
            return r;
        }
    }
    t = resolve_type(n->tref, &f->cx);
    if (!t || t == t_error)
        return xv(t_bool, "0");
    if (!is_ref_type(a.t) && a.t->k != TY_DELEGATE) {
        /* a value type: known when compiling */
        if (n->name) {
            Local *l = add_local(f, n->name, t, n->line);
            buf_puts(&f->hoist, hoist_local(l, ctype(t)));
            l->assigned = 1;
            if (imp_cost(a.t, t) >= 0) {
                X ax = xv(a.t, v);
                return xv(t_bool, xprintf("((%s = %s), 1)", l->cname, cvt(f, &ax, t, n->line, 0)));
            }
        }
        return xconst_i(t_bool, a.t == t || imp_cost(a.t, t) >= 0);
    }
    if (n->name) {
        Local *l = add_local(f, n->name, t, n->line);
        X ox;
        buf_puts(&f->hoist, hoist_local(l, ctype(t)));
        l->assigned = 1;
        tmp = new_tmp(f);
        ox = xv(t_object(), tmp);
        if (n->c) {
            /* case T x when cond */
        }
        if (is_ref_type(t))
            return xv(t_bool, xprintf("({ cs_object *%s = (cs_object *)(%s); %s ? (%s = (%s)%s, 1) : 0; })", tmp, v,
                                      type_test(f, tmp, a.t, t, n->line), l->cname, ctype(t), tmp));
        return xv(t_bool, xprintf("({ cs_object *%s = (cs_object *)(%s); %s ? (%s = %s, 1) : 0; })", tmp, v,
                                  type_test(f, tmp, a.t, t, n->line), l->cname, cvt(f, &ox, t, n->line, 1)));
    }
    if (!is_simple(v)) {
        tmp = new_tmp(f);
        return xv(t_bool, xprintf("({ cs_object *%s = (cs_object *)(%s); %s; })", tmp, v,
                                  type_test(f, tmp, a.t, t, n->line)));
    }
    return xv(t_bool, type_test(f, v, a.t, t, n->line));
}

static X as_x(Fn *f, Node *n)
{
    Type *t = resolve_type(n->tref, &f->cx);
    X a = ex(f, n->a, NULL);
    if (!t || t == t_error || a.t == t_error)
        return xerr();
    if (!is_ref_type(t)) {
        error_at(n->line, "as needs a reference type, not %s", type_name(t));
        return xerr();
    }
    if (imp_cost(a.t, t) >= 0)
        return xv(t, cvt(f, &a, t, n->line, 0));
    if (t->k == TY_ARRAY)
        return xv(t, xprintf("((cs_array *)cs_as((cs_object *)(%s), &cs_array_type))", val(f, &a)));
    need_desc(t->d);
    return xv(t, xprintf("((%s)cs_as((cs_object *)(%s), %s))", ctype(t), val(f, &a), desc_ref(t->d)));
}

/* ---- the dispatch -------------------------------------------------------------------------- */
/* C#'s rule for a member that has the name of its type (`public Trick Trick;`): in Trick.Fire the
 * name is the type when what follows is one of the type's static members. NULL: an ordinary name. */
static Type *color_color(Fn *f, Node *n)
{
    Node *a = n->a;
    Fn *owner = NULL;
    Decl *c;
    if (!a || a->kind != E_NAME || a->targs.n || (n->flags & NF_CONDACC) || find_local(f, a->name, &owner))
        return NULL;
    for (c = f->d; c; c = c->outer) {
        Vec ms = {0}, none = {0};
        Member *m = find_member_in(c, a->name, &ms), *s;
        Type *t;
        if (!m && !ms.n)
            continue;
        if (!m || (m->kind != MK_FIELD && m->kind != MK_PROP))
            return NULL;
        t = lookup_type(a->name, &none, &f->cx, 1, a->line);
        if (!t || t != m->ty || !t->d)
            return NULL;
        ms.n = 0;
        s = find_member_in(t->d, n->name, &ms);
        if (s)
            return s->kind == MK_ENUMVAL || s->kind == MK_TYPE || (s->mods & (M_STATIC | M_CONST)) ? t : NULL;
        return ms.n && (((Member *)ms.v[0])->mods & M_STATIC) ? t : NULL;
    }
    return NULL;
}

static X member_x(Fn *f, Node *n)
{
    Type *named = color_color(f, n);
    X r = named ? type_x(named, n->line) : ex(f, n->a, NULL);
    if (n->flags & NF_CONDACC) {
        /* a?.b */
        char *v, *tmp;
        X m;
        Type *rt = r.t;
        if (r.t == t_error)
            return r;
        if (rt->k == TY_DELEGATE && !strcmp(n->name, "Invoke")) {
            /* d?.Invoke(...): only when d is set */
            v = val(f, &r);
            tmp = new_tmp(f);
            m = xv(rt, tmp);
            m.ns = xprintf("?d%s %s = %s;", ctype(rt), tmp, v);
            return m;
        }
        if (!is_ref_type(rt)) {
            error_at(n->line, "?. needs a reference");
            return xerr();
        }
        v = val(f, &r);
        tmp = new_tmp(f);
        r = xv(rt, tmp);
        m = member_access(f, &r, n->name, &n->targs, n->line, 0);
        if (m.k == XM) {
            m.ns = xprintf("?.%s %s = %s;", ctype(rt), tmp, v);
            return m;
        }
        {
            char *mv = val(f, &m);
            if (m.t == t_void)
                return xv(t_void, xprintf("({ %s %s = %s; if (%s) %s; })", ctype(rt), tmp, v, tmp, mv));
            return xv(m.t, xprintf("({ %s %s = %s; %s ? %s : %s; })", ctype(rt), tmp, v, tmp, mv, zero_value(m.t)));
        }
    }
    if (r.k == XV && r.t && r.t->k == TY_STRUCT && n->a->kind == E_THIS)
        r.k = XL;
    return member_access(f, &r, n->name, &n->targs, n->line, 0);
}

/* string.Format("..{0}..", a) and Console.Write(Line)("..{0}..", a) with a constant format: an
   interpolated string, so nothing is boxed. NULL when the call is not one of these. */
static Node *format_lower(Node *call, int first)
{
    Node *lit = call->list.v[first], *in;
    int i = 0;
    Vec text = {0};
    if (lit->kind != E_STR)
        return NULL;
    in = new_node(E_INTERP, lit->line);
#define FLUSH() do { if (text.n) { IPart *tp = xcalloc(1, sizeof *tp); int k_; tp->len = text.n; \
        tp->text = xcalloc(text.n + 1, sizeof(int)); for (k_ = 0; k_ < text.n; k_++) tp->text[k_] = (int)(intptr_t)text.v[k_]; \
        tp->line = lit->line; vec_push(&in->parts, tp); vec_push(&in->list, NULL); text.n = 0; } } while (0)
    while (i < lit->slen) {
        int c = lit->str[i];
        if (c == '{' && i + 1 < lit->slen && lit->str[i + 1] == '{') {
            vec_push(&text, (void *)(intptr_t)'{');
            i += 2;
            continue;
        }
        if (c == '}' && i + 1 < lit->slen && lit->str[i + 1] == '}') {
            vec_push(&text, (void *)(intptr_t)'}');
            i += 2;
            continue;
        }
        if (c == '{') {
            int idx = 0, digits = 0;
            Buf al = {0}, fm = {0};
            IPart *hp;
            i++;
            while (i < lit->slen && lit->str[i] >= '0' && lit->str[i] <= '9')
                idx = idx * 10 + lit->str[i++] - '0', digits++;
            if (i < lit->slen && lit->str[i] == ',') {
                i++;
                while (i < lit->slen && lit->str[i] != ':' && lit->str[i] != '}')
                    buf_putc(&al, (char)lit->str[i++]);
            }
            if (i < lit->slen && lit->str[i] == ':') {
                i++;
                while (i < lit->slen && lit->str[i] != '}')
                    buf_putc(&fm, (char)lit->str[i++]);
            }
            if (al.s) {
                char *q = al.s;
                while (*q == ' ')
                    q++;
                if (*q == '-')
                    q++;
                if (!*q)
                    digits = 0;
                for (; *q; q++)
                    if ((*q < '0' || *q > '9') && *q != ' ')
                        digits = 0;
            }
            if (!digits || i >= lit->slen || lit->str[i] != '}') {
                error_at(lit->line, "the format string has a bad {...} item (it is {index[,alignment][:format]})");
                return NULL;
            }
            i++;
            if (first + 1 + idx >= call->list.n) {
                error_at(lit->line, "the format string uses {%d}, but there %s only %d argument%s after it", idx,
                         call->list.n - first - 1 == 1 ? "is" : "are", call->list.n - first - 1,
                         call->list.n - first - 1 == 1 ? "" : "s");
                return NULL;
            }
            FLUSH();
            hp = xcalloc(1, sizeof *hp);
            hp->hole = "";
            hp->align = al.s;
            hp->format = fm.s;
            hp->line = lit->line;
            vec_push(&in->parts, hp);
            vec_push(&in->list, call->list.v[first + 1 + idx]);
            continue;
        }
        if (c == '}') {
            error_at(lit->line, "a lone } in the format string (write }} for one)");
            return NULL;
        }
        vec_push(&text, (void *)(intptr_t)c);
        i++;
    }
    FLUSH();
#undef FLUSH
    if (!in->parts.n) {
        IPart *tp = xcalloc(1, sizeof *tp);
        tp->text = xcalloc(1, sizeof(int));
        vec_push(&in->parts, tp);
        vec_push(&in->list, NULL);
    }
    return in;
}

static int is_static_ref(Node *a, const char *cls, int kw)
{
    if (!a)
        return 0;
    if (a->kind == E_PREDEF)
        return kw >= 0 && a->tref && a->tref->kw == kw;
    if (a->kind == E_NAME)
        return !strcmp(a->name, cls);
    if (a->kind == E_MEMBER && !strcmp(a->name, cls))
        return a->a && a->a->kind == E_NAME && !strcmp(a->a->name, "System");
    return 0;
}

/* an array's GetLength(d), GetUpperBound(d) and GetLowerBound(d), and an enum value's HasFlag(v), which
   have no declaration in the library: member_access has left which one in ns */
static X builtin_call(Fn *f, X *fx, Node *n)
{
    const char *which = fx->ns;
    Type *t = fx->t;
    fx->ns = NULL;
    if (n->list.n != 1) {
        error_at(n->line, "%s takes 1 argument", ((Node *)n->a)->name);
        return xerr();
    }
    if (!strcmp(which, "hasflag")) {
        char *v = exv(f, n->list.v[0], t), *tmp = new_tmp(f);
        return xv(t_bool, xprintf("({ int %s = %s; ((%s) & %s) == %s; })", tmp, v, fx->c, tmp, tmp));
    }
    {
        char *d = exv(f, n->list.v[0], t_int);
        char *c = xprintf("cs_dim(%s, %s, %d)", fx->c, d, t->rank);
        if (!strcmp(which, "dim2"))
            return xv(t_int, xprintf("(%s, 0)", c));
        return xv(t_int, !strcmp(which, "dim1") ? xprintf("(%s - 1)", c) : c);
    }
}

static X call_x(Fn *f, Node *n)
{
    X fx;
    Node *callee = n->a;
    if (is_tostring(n) && callee->a->kind != E_BASE) {
        /* a number, or an enum value: written straight into the string (an enum was boxed for it) */
        Type *named = color_color(f, callee);
        int tmp = g_tmpstr;
        X r;
        g_tmpstr = 0;
        r = named ? type_x(named, callee->line) : ex(f, callee->a, NULL);
        g_tmpstr = tmp;
        if (r.t == t_error && r.k == XV)
            return r;
        if ((r.k == XV || r.k == XL || r.k == XP || r.k == XI) && r.t &&
            ((r.t->k == TY_ENUM && !n->list.n) || (tmp && is_numeric(r.t) && r.t->k != TY_CHAR))) {
            X *p = xcalloc(1, sizeof *p);
            Vec xs = {0}, fmts = {0}, aligns = {0};
            *p = r;
            vec_push(&xs, p);
            vec_push(&fmts, n->list.n ? tostring_format(n->list.v[0]) : NULL);
            vec_push(&aligns, NULL);
            return string_build(f, &xs, &fmts, &aligns, n->line);
        }
        if (r.k == XV && r.t && r.t->k == TY_STRUCT && callee->a->kind == E_THIS)
            r.k = XL;
        fx = member_access(f, &r, callee->name, &callee->targs, callee->line, 0);
        g_tmpstr = 0;
        if (fx.t == t_error && fx.k == XV)
            return fx;
        fx = do_call(f, &fx, n);
        g_tmpstr = tmp;
        return fx;
    }
    if (callee->kind == E_MEMBER && !(callee->flags & NF_CONDACC) && n->list.n >= 1 &&
        ((Node *)n->list.v[0])->kind == E_STR) {
        if (!strcmp(callee->name, "Format") && is_static_ref(callee->a, "String", KW_string) &&
            !find_local(f, "String", NULL)) {
            Node *in = format_lower(n, 0);
            if (in)
                return interp(f, in);
        } else if ((!strcmp(callee->name, "WriteLine") || !strcmp(callee->name, "Write")) && n->list.n >= 2 &&
                   is_static_ref(callee->a, "Console", -1) && !find_local(f, "Console", NULL)) {
            Node *in = format_lower(n, 0);
            if (in) {
                Node *c2 = new_node(E_CALL, n->line);
                *c2 = *n;
                memset(&c2->list, 0, sizeof c2->list);
                vec_push(&c2->list, in);
                n = c2;
            }
        }
    }
    /* nameof is a call in disguise only when nothing named nameof exists */
    fx = ex(f, callee, NULL);
    if (fx.t == t_error && fx.k == XV)
        return fx;
    if (fx.k == XM && fx.ns && !strncmp(fx.ns, "?.", 2)) {
        /* a?.M(...) */
        char *decl = fx.ns + 2;
        X r;
        fx.ns = NULL;
        r = do_call(f, &fx, n);
        if (r.t == t_void)
            return xv(t_void, xprintf("({ %s if (%s) %s; })", decl, fx.c, r.c));
        return xv(r.t, xprintf("({ %s %s ? %s : %s; })", decl, fx.c, r.c, zero_value(r.t)));
    }
    if (fx.k == XV && fx.ns && !strncmp(fx.ns, "?d", 2)) {
        /* d?.Invoke(...) */
        char *decl = fx.ns + 2;
        X r;
        fx.ns = NULL;
        r = do_call(f, &fx, n);
        if (r.t == t_error)
            return r;
        if (r.t == t_void)
            return xv(t_void, xprintf("({ %s if (%s.fn) %s; })", decl, fx.c, r.c));
        if (!is_ref_type(r.t)) {
            error_at(n->line, "?.Invoke of a delegate that returns %s would need a nullable result: test it for null first",
                     type_name(r.t));
            return xerr();
        }
        return xv(r.t, xprintf("({ %s %s.fn ? %s : %s; })", decl, fx.c, r.c, zero_value(r.t)));
    }
    if (fx.k == XV && fx.ns && (!strncmp(fx.ns, "dim", 3) || !strcmp(fx.ns, "hasflag")))
        return builtin_call(f, &fx, n);
    if ((fx.k == XV || fx.k == XL || fx.k == XP) && fx.ns && !strcmp(fx.ns, "invoke"))
        fx.ns = NULL;
    return do_call(f, &fx, n);
}

static X cond_x(Fn *f, Node *n, Type *want)
{
    char *c = exb(f, n->a);
    X a = ex(f, n->b, want), b = ex(f, n->c, want);
    Type *t;
    if (a.t == t_error || b.t == t_error)
        return xerr();
    if (a.k == XLAM || b.k == XLAM || a.k == XM || b.k == XM) {
        if (!want) {
            error_at(n->line, "?: of lambdas needs a delegate type");
            return xerr();
        }
        t = want;
    } else if (want != t_uint && a.hex + b.hex > 0 && (a.hex || a.t == t_int) && (b.hex || b.t == t_int)) {
        /* colors and bit patterns: 0xFF0000FF is an int wherever an int is expected, so a choice of
           two is one too */
        return xv(t_int, xprintf("(%s ? (int)(%s) : (int)(%s))", c, val(f, &a), val(f, &b)));
    } else if (a.t == b.t)
        t = a.t;
    else if (a.t->k == TY_NULL)
        t = b.t;
    else if (b.t->k == TY_NULL)
        t = a.t;
    else if (imp_cost(a.t, b.t) >= 0 && (imp_cost(b.t, a.t) < 0 || a.cst))
        t = b.t;
    else if (imp_cost(b.t, a.t) >= 0)
        t = a.t;
    else if (b.cst == 1 && is_integral(a.t) && is_integral(b.t))
        t = a.t;
    else if (want && imp_cost(a.t, want) >= 0 && imp_cost(b.t, want) >= 0)
        t = want;
    else {
        error_at(n->line, "the two sides of ?: are %s and %s, which do not convert to one another", type_name(a.t),
                 type_name(b.t));
        return xerr();
    }
    {
        char *ac = cvt(f, &a, t, n->line, 0), *bc = cvt(f, &b, t, n->line, 0);
        X r = xv(t, xprintf("(%s ? %s : %s)", c, ac, bc));
        return r;
    }
}

static X default_x(Fn *f, Node *n, Type *want)
{
    Type *t = n->tref ? resolve_type(n->tref, &f->cx) : want;
    if (!t) {
        error_at(n->line, "default needs a type here: default(T)");
        return xerr();
    }
    if (is_integral(t)) {
        if (is_long_type(t))
            return xconst_i(t, 0);
        return xconst_i(t, 0);
    }
    if (is_float_type(t))
        return xconst_f(t, 0);
    if (t == t_bool)
        return xconst_i(t_bool, 0);
    if (t->k == TY_ENUM) {
        X c = xconst_i(t_int, 0);
        c.t = t;
        return c;
    }
    if (is_ref_type(t)) {
        X x = xv(t, zero_value(t));
        return x;
    }
    return xv(t, zero_value(t));
}

static char *escape_cstr(const int *s, int n)
{
    Buf b = {0};
    int i;
    buf_putc(&b, '"');
    for (i = 0; i < n; i++) {
        int c = s[i];
        if (c == '"' || c == '\\')
            buf_printf(&b, "\\%c", c);
        else if (c >= 32 && c < 127)
            buf_putc(&b, c);
        else
            buf_printf(&b, "\\x%x\"\"", c);
    }
    buf_putc(&b, '"');
    return b.s;
}

X ex(Fn *f, Node *n, Type *want)
{
    X x;
    if (!n)
        return xerr();
    switch (n->kind) {
    case E_INT: {
        unsigned long long v = n->ival;
        int suf = n->op & 0xFF, hex = (n->op & 0x100) != 0;
        Type *t;
        if (suf == 'U' || (suf == 'l' && 0))
            t = t_ulong;
        else if (suf == 'u')
            t = v <= 0xFFFFFFFFULL ? t_uint : t_ulong;
        else if (suf == 'l')
            t = v <= 0x7FFFFFFFFFFFFFFFULL ? t_long : t_ulong;
        else if (v <= 0x7FFFFFFF)
            t = t_int;
        else if (v <= 0xFFFFFFFFULL)
            t = t_uint;
        else if (v <= 0x7FFFFFFFFFFFFFFFULL)
            t = t_long;
        else
            t = t_ulong;
        if (is_long_type(t))
            g_prog->uses_long = 1;
        x = xconst_i(t, (long long)v);
        x.hex = hex;
        if (hex && t == t_uint && want == t_int) {
            /* 0xFF0000FF as an int color: allowed (C# needs unchecked((int)...)) */
            x = xconst_i(t_int, (int)(unsigned)v);
            x.hex = 1;
        }
        return x;
    }
    case E_FLOAT:
        return xconst_f(n->op == 'f' ? t_float : t_double, n->fval);
    case E_CHAR:
        x = xconst_i(t_char, (long long)n->ival);
        return x;
    case E_STR:
        return xconst_s(n->str, n->slen);
    case E_BOOL:
        return xconst_i(t_bool, (long long)n->ival);
    case E_NULL:
        return xv(t_null, "0");
    case E_THIS:
        if (f->is_static) {
            error_at(n->line, "this cannot be used in a static method");
            return xerr();
        }
        if (f->struct_self)
            return xl(f->d->type, "(*self)");
        return xv(f->d->type, self_c(f));
    case E_BASE:
        if (f->is_static || !f->d->base) {
            error_at(n->line, "base cannot be used here");
            return xerr();
        }
        x = xv(f->d->base, xprintf("((%s)%s)", ctype(f->d->base), self_c(f)));
        x.rbase = 1;
        return x;
    case E_PAREN:
        x = ex(f, n->a, want);
        if (x.k == XV && x.c && x.c[0] != '(' && !x.cst)
            x.c = xprintf("(%s)", x.c);
        return x;
    case E_NAME:
        return name_x(f, n);
    case E_MEMBER:
        return member_x(f, n);
    case E_CALL:
        return call_x(f, n);
    case E_INDEX:
        return index_x(f, n);
    case E_NEW:
        return new_object(f, n, want);
    case E_NEWARRAY: {
        Type *at;
        if (n->tref) {
            Type *et = resolve_type(n->tref, &f->cx);
            if (!et || et == t_error)
                return xerr();
            at = array_of(et, n->list.n ? n->list.n : 1);
            if (!n->list.n && n->tref->ranks.n) {
                /* new int[] { ... }: the type's last rank is this array's */
                TypeRef tr = *n->tref;
                int rank = (int)(intptr_t)tr.ranks.v[0];
                tr.ranks.v++;
                tr.ranks.n--;
                et = resolve_type(&tr, &f->cx);
                at = array_of(et, rank);
            }
        } else {
            /* new[] { ... }: the type of the elements */
            X first;
            if (!n->c || !n->c->list.n) {
                error_at(n->line, "new[] needs values to tell the type");
                return xerr();
            }
            first = ex(f, n->c->list.v[0], NULL);
            at = array_of(first.t, 1);
        }
        return xv(at, new_array_c(f, at, &n->list, n->c, n->line));
    }
    case E_ARRAYINIT:
        if (!want || want->k != TY_ARRAY) {
            error_at(n->line, "an initializer { ... } needs an array type here");
            return xerr();
        }
        return xv(want, array_fill(f, want, n, n->line));
    case E_UNARY:
        return unary(f, n);
    case E_BINARY:
        return binary(f, n);
    case E_ASSIGN:
        return assign(f, n, (n->flags & NF_NOVALUE) != 0);
    case E_COND:
        return cond_x(f, n, want);
    case E_CAST:
        return cast_x(f, n);
    case E_IS:
        return is_x(f, n);
    case E_SWITCHX:
        return switchx_x(f, n, want);
    case E_AS:
        return as_x(f, n);
    case E_DEFAULT:
        return default_x(f, n, want);
    case E_LAMBDA:
        memset(&x, 0, sizeof x);
        x.k = XLAM;
        x.n = n;
        x.line = n->line;
        if (want && want->k == TY_DELEGATE)
            return xv(want, cvt(f, &x, want, n->line, 0));
        return x;
    case E_INTERP:
        return interp(f, n);
    case E_POSTINC:
        return incdec(f, n, 1);
    case E_PREINC:
        return incdec(f, n, 0);
    case E_NAMEOF: {
        Node *a = n->a;
        const char *s = a->kind == E_NAME ? a->name : a->kind == E_MEMBER ? a->name : NULL;
        int *cp, i, len;
        if (!s) {
            error_at(n->line, "nameof needs a name");
            return xerr();
        }
        len = (int)strlen(s);
        cp = xcalloc(len + 1, sizeof *cp);
        for (i = 0; i < len; i++)
            cp[i] = (unsigned char)s[i];
        return xconst_s(cp, len);
    }
    case E_TYPEOF: {
        Type *t = resolve_type(n->tref, &f->cx);
        Decl *td = g_prog->prims[BI_TYPE];
        char *desc;
        if (t == t_error)
            return xv(t_error, "0");
        if (!td || !td->fields.n) {
            error_at(n->line, "typeof needs System.Type");
            return xv(t_error, "0");
        }
        if (t->k == TY_ARRAY)
            desc = "(&cs_array_type)";
        else if (is_ref_type(t) && t->k != TY_TPARAM && t->d && !has_tparam(t)) {
            need_desc(t->d);
            desc = desc_ref(t->d);
        } else if ((is_prim(t) || t->k == TY_STRUCT || t->k == TY_ENUM) && !has_tparam(t)) {
            need_box(t);
            desc = xprintf("%s_desc()", box_fn(t));
        } else {
            error_at(n->line, "typeof cannot name %s here (there is no reflection)", type_name(t));
            return xv(t_error, "0");
        }
        return xv(td->type, xprintf("((%s){ .%s = (int)%s })", ctype(td->type),
                                    ((Member *)td->fields.v[0])->cname, desc));
    }
        return xerr();
    case E_PREDEF:
        return type_x(resolve_type(n->tref, &f->cx), n->line);
    case E_SIZEOF: {
        Type *t = resolve_type(n->tref, &f->cx);
        if (!t)
            return xerr();
        if (t == t_error)
            return xerr();
        if (is_ref_type(t) || t->k == TY_TPARAM) {
            error_at(n->line, "sizeof takes a value type, not %s", type_name(t));
            return xerr();
        }
        /* in words, as everything on Vircon32 */
        if (is_long_type(t)) {
            g_prog->uses_long = 1;
            return xconst_i(t_int, 2);
        }
        if (t->k != TY_STRUCT)
            return xconst_i(t_int, 1);
        return xv(t_int, xprintf("((int)sizeof(%s))", ctype(t)));
    }
    case E_THROW: {
        char *c = exv(f, n->a, t_object());
        X t;
        g_prog->uses_exceptions |= 0;
        t = xv(want ? want : t_void, xprintf("(cs_throw((cs_object *)(%s)), %s)", c, want ? zero_value(want) : "0"));
        return t;
    }
    case E_CHECKED:
        return ex(f, n->a, want);
    }
    error_at(n->line, "this expression is not supported");
    (void)escape_cstr;
    return xerr();
}

char *to_string_c(Fn *f, X *x, int tmp)
{
    Vec xs = {0};
    int save = g_tmpstr;
    X r;
    g_tmpstr = tmp;
    vec_push(&xs, x);
    r = string_build(f, &xs, NULL, NULL, x->line);
    g_tmpstr = save;
    return r.c;
}

char *dispose_call(Fn *f, char *var, Type *t, int line)
{
    Vec ms = {0};
    Member *m;
    X r;
    Vec none = {0};
    Type *rt;
    Decl *d = members_decl(t);
    if (!d)
        return "0";
    find_member_in(d, "Dispose", &ms);
    if (!ms.n) {
        error_at(line, "%s has no Dispose method for using", type_name(t));
        return "0";
    }
    m = ms.v[0];
    r = t->k == TY_STRUCT ? xl(t, var) : xv(t, var);
    return call_method(f, m, &r, &none, line, &rt, 0);
}

/* a constructor called from another: base(...) or this(...) */
char *ctor_call(Fn *f, Decl *d, Vec *argnodes, int line, char *self)
{
    Vec ctors = {0}, cargs = {0};
    Arg *args;
    int na, i;
    Pick pk;
    Member *ctor;
    Buf b = {0};
    default_ctor(d);
    for (i = 0; i < d->members.n; i++) {
        Member *m = d->members.v[i];
        if (m->kind == MK_CTOR)
            vec_push(&ctors, m);
    }
    prep_args(f, argnodes, &args, &na);
    if (!ctors.n) {
        error_at(line, "%s has no constructor", d->name);
        return "0";
    }
    ctor = pick_overload(f, &ctors, args, na, NULL, line, xprintf("the constructor of %s", d->name), &pk);
    if (!ctor)
        return "0";
    convert_args(f, ctor, args, na, &pk, &cargs, line);
    need_method(ctor);
    buf_printf(&b, "%s(%s", ctor->cname, self);
    for (i = 0; i < cargs.n; i++)
        buf_printf(&b, ", %s", (char *)cargs.v[i]);
    buf_putc(&b, ')');
    return b.s;
}
