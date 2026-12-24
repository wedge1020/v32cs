/* emit.c -- the C program: types, descriptors, methods, statements and main. What is
 * written is driven by a worklist: user code is translated whole, and the library and
 * generic instances only as far as something uses them. */
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "emit_int.h"

static Buf o_boxt;
Buf o_types, o_structs, o_protos, o_desc, o_data, o_funcs;
static Buf o_iters;                     /* the iterators' objects, after the structs */
static Buf o_roots;                     /* --alloc=gc: the static fields, where the collector starts */
static int g_uses_card;
int g_lambda_count;

static Vec q_methods, q_desc, q_box, q_sinit;
static Vec all_needed;          /* Decl*: decls whose statics are written */
static Buf o_main;

/* ---- small helpers -------------------------------------------------------------------------- */
void emitf(Fn *f, const char *fmt, ...)
{
    va_list ap;
    char tmp[256], *s;
    int n, i;
    va_start(ap, fmt);
    n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n >= (int)sizeof tmp) {
        s = xcalloc(n + 1, 1);
        va_start(ap, fmt);
        vsnprintf(s, n + 1, fmt, ap);
        va_end(ap);
    } else
        s = tmp;
    for (i = 0; i < f->ind; i++)
        buf_puts(f->out, "    ");
    buf_puts(f->out, s);
}

void emit_line(Fn *f, int line)
{
    if (!g_opts.line_markers || line <= 0 || line == f->lastline)
        return;
    f->lastline = line;
    buf_printf(f->out, "#line %d \"%s\"\n", line_no(line), line_file(line));
}

char *new_tmp(Fn *f)
{
    return xprintf("t%d", f->ntmp++);
}

/* a temporary that lasts for the statements of a loop: in an iterator it has to keep its value
 * from one step to the next, as the locals do */
char *loop_tmp(Fn *f, const char *ct, const char *init)
{
    char *t = new_tmp(f);
    if (f->frame) {
        buf_printf(f->frame, "    %s %s;\n", ct, t);
        t = xprintf("fr->%s", t);
        emitf(f, "%s = %s;\n", t, init);
    } else
        emitf(f, "%s %s = %s;\n", ct, t, init);
    return t;
}

int new_label(Fn *f)
{
    return f->ntmp++;
}

static char *cstr_lit(const char *s)
{
    Buf b = {0};
    buf_putc(&b, '"');
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\')
            buf_printf(&b, "\\%c", c);
        else if (c == '\n')
            buf_puts(&b, "\\n");
        else if (c >= 32 && c < 127)
            buf_putc(&b, c);
        else
            buf_printf(&b, "\\%03o", c);
    }
    buf_putc(&b, '"');
    return b.s;
}

char *lit_cstr(const char *s) { return cstr_lit(s); }

/* string literals, shared */
typedef struct {
    int *s, n;
    char *name;
} Lit;
static Vec lits;

char *lit_string(const int *s, int n)
{
    int i, j, ascii = 1;
    Lit *l;
    Buf b = {0};
    for (i = 0; i < lits.n; i++) {
        l = lits.v[i];
        if (l->n == n && !memcmp(l->s, s, n * sizeof(int)))
            return xprintf("(&%s)", l->name);
    }
    l = xcalloc(1, sizeof *l);
    l->s = xcalloc(n + 1, sizeof(int));
    memcpy(l->s, s, n * sizeof(int));
    l->n = n;
    l->name = xprintf("cs_lit%d", lits.n);
    vec_push(&lits, l);
    for (j = 0; j < n; j++)
        if (s[j] <= 0 || s[j] > 126 || (s[j] < 32 && s[j] != '\n' && s[j] != '\t'))
            ascii = 0;
    if (ascii) {
        buf_putc(&b, '"');
        for (j = 0; j < n; j++) {
            int c = s[j];
            if (c == '"' || c == '\\')
                buf_printf(&b, "\\%c", c);
            else if (c == '\n')
                buf_puts(&b, "\\n");
            else if (c == '\t')
                buf_puts(&b, "\\t");
            else if (c == '?' && j + 1 < n && s[j + 1] == '?')
                buf_puts(&b, "?\"\"");
            else
                buf_putc(&b, c);
        }
        buf_putc(&b, '"');
        buf_printf(&o_data, "static cs_string %s = {&cs_strlit_type, %d, %s};\n", l->name, n, b.s);
    } else {
        buf_printf(&o_data, "static const int %s_d[] = {", l->name);
        for (j = 0; j < n; j++)
            buf_printf(&o_data, "%d, ", s[j]);
        buf_printf(&o_data, "0};\nstatic cs_string %s = {&cs_strlit_type, %d, (const char *)%s_d};\n", l->name, n,
                   l->name);
    }
    return xprintf("(&%s)", l->name);
}

/* ---- locals ------------------------------------------------------------------------------- */
static int cname_taken(Fn *f, const char *c)
{
    int i;
    for (i = 0; i < f->cnames.n; i++)
        if (!strcmp(f->cnames.v[i], c))
            return 1;
    return 0;
}

Local *add_local(Fn *f, const char *name, Type *t, int line)
{
    Scope *s;
    Local *l;
    char *base, *c;
    int i, k = 2;
    if (name[0] != '$')
        for (s = f->sc; s; s = s->up)
            for (i = 0; i < s->locals.n; i++) {
                Local *o = s->locals.v[i];
                if (!strcmp(o->name, name)) {
                    error_at(line, "a local named %s is already declared here", name);
                    note_at(o->line, "the earlier %s", name);
                    goto add;
                }
            }
add:
    l = xcalloc(1, sizeof *l);
    l->name = xstrdup(name);
    l->ty = t;
    l->line = line;
    l->owner_fn = f;
    base = xprintf("l_%s", ident_c(name[0] == '$' ? name + 1 : name));
    c = base;
    while (cname_taken(f, c))
        c = xprintf("%s_%d", base, k++);
    vec_push(&f->cnames, c);
    l->cname = c;
    if (name[0] != '$')
        for (i = 0; i < f->boxnames.n; i++)
            if (!strcmp(f->boxnames.v[i], name)) {
                /* a lambda uses it: the variable lives in a cell on the heap, so the lambda
                   and the method share it, as in C# */
                l->captured = 1;
                l->cell = xprintf("c%s", c);
                l->cname = xprintf("(*%s)", l->cell);
                break;
            }
    if (f->frame) {
        if (l->captured) {
            buf_printf(f->frame, "    %s *%s;\n", ctype(t), l->cell);
            l->cell = xprintf("fr->%s", l->cell);
            l->cname = xprintf("(*%s)", l->cell);
        } else {
            buf_printf(f->frame, "    %s %s;\n", ctype(t), c);
            l->cname = xprintf("fr->%s", c);
        }
    }
    vec_push(&f->sc->locals, l);
    return l;
}

/* the allocator for a block that holds one of these: the collector need not read it when
 * there is no reference in it */
static const char *alloc_fn(Type *t)
{
    return type_holds_refs(t) ? "cs_alloc" : "cs_alloc_plain";
}

static int class_holds_refs(Decl *d)
{
    int i;
    for (i = 0; i < d->fields.n; i++)
        if (type_holds_refs(((Member *)d->fields.v[i])->ty))
            return 1;
    return 0;
}

/* a local's declaration with its first value */
char *decl_local(Local *l, const char *ct, const char *init)
{
    if (((Fn *)l->owner_fn)->frame) {
        if (!l->captured)
            return xprintf("%s = %s;\n", l->cname, init);
        return xprintf("%s = (%s *)%s(sizeof(%s)); *%s = %s;\n", l->cell, ct, alloc_fn(l->ty), ct, l->cell, init);
    }
    if (!l->captured)
        return xprintf("%s %s = %s;\n", ct, l->cname, init);
    return xprintf("%s *%s = (%s *)%s(sizeof(%s)); *%s = %s;\n", ct, l->cell, ct, alloc_fn(l->ty), ct, l->cell, init);
}

/* a local declared at the top of the function (pattern and out variables) */
char *hoist_local(Local *l, const char *ct)
{
    if (((Fn *)l->owner_fn)->frame)
        return l->captured ? xprintf("    %s = (%s *)%s(sizeof(%s));\n", l->cell, ct, alloc_fn(l->ty), ct) : "";
    if (!l->captured)
        return xprintf("    %s %s;\n", ct, l->cname);
    return xprintf("    %s *%s = (%s *)%s(sizeof(%s));\n", ct, l->cell, ct, alloc_fn(l->ty), ct);
}

/* ---- what lambdas capture ------------------------------------------------------------------- */
static void fv_walk(Node *n, Vec *used, Vec *declared);

static void push_name(Vec *v, const char *name)
{
    int i;
    for (i = 0; i < v->n; i++)
        if (!strcmp(v->v[i], name))
            return;
    vec_push(v, (void *)name);
}

/* the names a lambda uses that it does not declare itself */
static void lambda_free(Node *lam, Vec *out)
{
    Vec used = {0}, declared = {0};
    int i, k;
    for (i = 0; i < lam->list2.n; i++) {
        Param *p = lam->list2.v[i];
        if (p->name)
            push_name(&declared, p->name);
    }
    fv_walk(lam->a, &used, &declared);
    for (i = 0; i < used.n; i++) {
        int mine = 0;
        for (k = 0; k < declared.n; k++)
            if (!strcmp(declared.v[k], used.v[i]))
                mine = 1;
        if (!mine)
            push_name(out, used.v[i]);
    }
}

static void fv_walk(Node *n, Vec *used, Vec *declared)
{
    int i, j;
    if (!n)
        return;
    switch (n->kind) {
    case E_NAME:
        push_name(used, n->name);
        break;
    case E_LAMBDA:
        lambda_free(n, used);
        return;
    case S_VAR: case S_CONST:
        for (i = 0; i < n->list.n; i++) {
            Node *d = n->list.v[i];
            if (d->name)
                push_name(declared, d->name);
        }
        break;
    case S_FOREACH:
        if (n->name)
            push_name(declared, n->name);
        break;
    case E_IS:
        if (n->name)
            push_name(declared, n->name);
        break;
    case E_PAT:
        if (n->name && (n->op == 't' || n->op == 'v'))
            push_name(declared, n->name);
        break;
    case S_SWITCH:
        for (i = 0; i < n->list2.n; i++) {
            Case *c = n->list2.v[i];
            for (j = 0; j < c->labels.n; j++)
                fv_walk(c->labels.v[j], used, declared);
            for (j = 0; j < c->stmts.n; j++)
                fv_walk(c->stmts.v[j], used, declared);
        }
        break;
    case S_TRY:
        for (i = 0; i < n->list2.n; i++) {
            Catch *c = n->list2.v[i];
            if (c->name)
                push_name(declared, c->name);
            fv_walk(c->when, used, declared);
            fv_walk(c->body, used, declared);
        }
        break;
    case S_FOR:
        for (i = 0; i < n->list2.n; i++)
            fv_walk(n->list2.v[i], used, declared);
        break;
    }
    if (n->flags & NF_OUTVAR && n->name)
        push_name(declared, n->name);
    fv_walk(n->a, used, declared);
    fv_walk(n->b, used, declared);
    fv_walk(n->c, used, declared);
    fv_walk(n->d, used, declared);
    for (i = 0; i < n->list.n; i++)
        fv_walk(n->list.v[i], used, declared);
}

/* the names the lambdas directly inside a body use from around them */
static void box_walk(Node *n, Vec *names)
{
    int i, j;
    if (!n)
        return;
    if (n->kind == E_LAMBDA) {
        lambda_free(n, names);
        return;
    }
    if (n->kind == S_SWITCH)
        for (i = 0; i < n->list2.n; i++) {
            Case *c = n->list2.v[i];
            for (j = 0; j < c->labels.n; j++)
                box_walk(c->labels.v[j], names);
            for (j = 0; j < c->stmts.n; j++)
                box_walk(c->stmts.v[j], names);
        }
    else if (n->kind == S_TRY)
        for (i = 0; i < n->list2.n; i++) {
            Catch *c = n->list2.v[i];
            box_walk(c->when, names);
            box_walk(c->body, names);
        }
    else if (n->kind == S_FOR)
        for (i = 0; i < n->list2.n; i++)
            box_walk(n->list2.v[i], names);
    box_walk(n->a, names);
    box_walk(n->b, names);
    box_walk(n->c, names);
    box_walk(n->d, names);
    for (i = 0; i < n->list.n; i++)
        box_walk(n->list.v[i], names);
}

void box_scan(Node *body, Vec *names)
{
    box_walk(body, names);
}

Local *find_local(Fn *f, const char *name, Fn **owner)
{
    Fn *g;
    for (g = f; g; g = g->parent) {
        Scope *s;
        int i;
        for (s = g->sc; s; s = s->up)
            for (i = s->locals.n - 1; i >= 0; i--) {
                Local *l = s->locals.v[i];
                if (!strcmp(l->name, name)) {
                    if (owner)
                        *owner = g;
                    return l;
                }
            }
    }
    return NULL;
}

void push_scope(Fn *f, Scope *s)
{
    memset(s, 0, sizeof *s);
    s->up = f->sc;
    f->sc = s;
}

void pop_scope(Fn *f)
{
    f->sc = f->sc->up;
}

/* ---- names of generated things ----------------------------------------------------------- */
char *desc_ref(Decl *d)
{
    return xprintf("(&%s_type.t)", d->cname);
}

char *new_fn_name(Decl *d) { return xprintf("%s_new", d->cname); }

char *ctor_new_name(Member *ctor)
{
    return xprintf("%s_new", ctor->cname);
}

Member *default_ctor(Decl *d)
{
    int i, any = 0;
    Member *m;
    decl_header(d);
    for (i = 0; i < d->members.n; i++) {
        m = d->members.v[i];
        if (m->kind == MK_CTOR) {
            any = 1;
            member_sig(m);
            if (!m->params.n)
                return m;
        }
    }
    if (any || d->kind == DK_INTERFACE || d->kind == DK_ENUM || d->kind == DK_DELEGATE)
        return NULL;
    if (d->is_static)
        return NULL;
    /* the implicit constructor */
    m = xcalloc(1, sizeof *m);
    m->kind = MK_CTOR;
    m->name = ".ctor";
    m->line = d->line;
    m->mods = d->mods & M_ABSTRACT ? M_PROTECTED : M_PUBLIC;
    m->owner = d;
    m->slot = -1;
    m->body = new_node(S_BLOCK, d->line);
    m->ty = t_void;
    m->cname = xprintf("%s_ctor", d->cname);
    vec_push(&d->members, m);
    return m;
}

static Vec enum_named;

char *enum_names_fn(Decl *d)
{
    int i;
    Buf b = {0};
    char *name = xprintf("%s_name", d->cname);
    for (i = 0; i < enum_named.n; i++)
        if (enum_named.v[i] == d)
            return name;
    vec_push(&enum_named, d);
    buf_printf(&o_protos, "static const char *%s(int v);\n", name);
    buf_printf(&b, "static const char *%s(int v)\n{\n    switch (v) {\n", name);
    {
        Vec seen = {0};
        for (i = 0; i < d->members.n; i++) {
            Member *m = d->members.v[i];
            X cv;
            int j, dup = 0;
            if (m->kind != MK_ENUMVAL || !const_value(m, &cv))
                continue;
            for (j = 0; j < seen.n; j++)
                if ((long long)(intptr_t)seen.v[j] == cv.iv)
                    dup = 1;
            if (dup)
                continue;
            vec_push(&seen, (void *)(intptr_t)cv.iv);
            buf_printf(&b, "    case %lld: return \"%s\";\n", cv.iv, m->name);
        }
    }
    buf_puts(&b, "    }\n    return cs_int_cstr(v);\n}\n\n");
    buf_puts(&o_funcs, b.s);
    return name;
}

/* ---- the worklist ------------------------------------------------------------------------- */
static void need_type(Type *t)
{
    if (!t)
        return;
    if (t->k == TY_ARRAY)
        need_type(t->elem);
    else if (t->d && (t->k == TY_STRUCT || t->k == TY_CLASS))
        decl_header(t->d);
}

static int is_open(Decl *d)
{
    Decl *o;
    for (o = d; o; o = o->outer)
        if (o->open || is_generic_def(o))
            return 1;
    return 0;
}

static void static_storage(Decl *d)
{
    int i;
    for (i = 0; i < d->sfields.n; i++) {
        Member *m = d->sfields.v[i];
        need_type(m->ty);
        buf_printf(&o_data, "static %s %s;\n", ctype(m->ty), m->cname);
        if (!is_prim(m->ty) && m->ty->k != TY_ENUM)
            buf_printf(&o_roots, "    (void *)&%s, (void *)sizeof(%s),\n", m->cname, m->cname);
    }
}

static int has_static_init(Decl *d)
{
    int i;
    if (d->has_sctor)
        return 1;
    for (i = 0; i < d->sfields.n; i++)
        if (((Member *)d->sfields.v[i])->init)
            return 1;
    return 0;
}

void need_decl(Decl *d)
{
    if (!d || d->needed)
        return;
    decl_header(d);
    if (is_open(d))
        return;
    d->needed = 1;
    vec_push(&all_needed, d);
    if (d->base)
        need_decl(d->base->d);
    if (d->outer && 0)
        need_decl(d->outer);
    static_storage(d);
    if (has_static_init(d))
        vec_push(&q_sinit, d);
}

/* the C type of a native's parameter or result: the run time sees the library's own
 * classes (System.Exception) as plain pointers */
static const char *native_ct(Type *t)
{
    if (t && t->k == TY_CLASS && t->d != g_prog->object && t->d != g_prog->string)
        return "void *";
    return ctype(t);
}

/* a prototype for a native of the run time (cs_...): the C library's and the Vircon32
 * headers' functions are declared by their headers */
static void native_proto(Member *m)
{
    static Vec done;
    Buf b = {0};
    Decl *d = m->owner;
    int i, first = 1;
    if (strncmp(m->native, "cs_", 3) != 0)
        return;
    if (!strncmp(m->native, "cs_card_", 8))
        g_uses_card = 1;
    for (i = 0; i < done.n; i++)
        if (!strcmp(done.v[i], m->native))
            return;
    vec_push(&done, m->native);
    member_sig(m);
    if (!(m->mods & M_STATIC) && m->kind != MK_OPERATOR && m->kind != MK_CONVERSION && d) {
        if (d->builtin >= BI_BOOL && d->builtin <= BI_DOUBLE)
            buf_puts(&b, ctype(d->type));
        else if (d->kind == DK_STRUCT)
            buf_printf(&b, "%s *", d->cname);
        else if (d->kind == DK_ENUM)
            buf_puts(&b, "int");
        else
            buf_puts(&b, native_ct(d->type));
        first = 0;
    }
    for (i = 0; i < m->params.n; i++) {
        Param *p = m->params.v[i];
        int byref = p->mod == KW_ref || p->mod == KW_out;
        buf_printf(&b, "%s%s%s", first ? "" : ", ", native_ct(p->ty), byref ? " *" : "");
        first = 0;
    }
    if (first)
        buf_puts(&b, "void");
    buf_printf(&o_protos, "%s %s(%s);\n", native_ct(m->ty), m->native, b.s);
}

void need_method(Member *m)
{
    if (!m || m->used)
        return;
    m->used = 1;
    if (m->owner)
        need_decl(m->owner);
    if (m->native) {
        native_proto(m);
        return;
    }
    if (m->tparams.n && !m->generic)
        return;
    if (m->owner && is_open(m->owner))
        return;
    if (m->kind == MK_METHOD && m->owner && m->owner->kind == DK_INTERFACE)
        return;
    if (m->kind == MK_METHOD && m->owner && m->owner->kind == DK_DELEGATE)
        return;
    if ((m->mods & M_ABSTRACT) || (m->mods & M_EXTERN))
        return;
    if (!m->body && !(m->prop && m->prop->is_auto) && m->kind != MK_CTOR)
        return;
    vec_push(&q_methods, m);
}

void need_desc(Decl *d)
{
    int i;
    if (!d)
        return;
    for (i = 0; i < q_desc.n; i++)
        if (q_desc.v[i] == d)
            return;
    decl_header(d);
    vec_push(&q_desc, d);
    need_decl(d);
    if (d->base)
        need_desc(d->base->d);
    for (i = 0; i < d->ifaces.n; i++)
        need_desc(((Type *)d->ifaces.v[i])->d);
}

static const char *prim_box_name(Type *t)
{
    switch (t->k) {
    case TY_BOOL: return "cs_box_bool";
    case TY_SBYTE: return "cs_box_sbyte";
    case TY_BYTE: return "cs_box_byte";
    case TY_SHORT: return "cs_box_short";
    case TY_USHORT: return "cs_box_ushort";
    case TY_INT: return "cs_box_int";
    case TY_UINT: return "cs_box_uint";
    case TY_LONG: return "cs_box_long";
    case TY_ULONG: return "cs_box_ulong";
    case TY_CHAR: return "cs_box_char";
    case TY_FLOAT: return "cs_box_float";
    case TY_DOUBLE: return "cs_box_double";
    }
    return NULL;
}

char *box_fn(Type *t)
{
    const char *p = prim_box_name(t);
    if (p)
        return (char *)p;
    return xprintf("%s_box", t->d->cname);
}

char *unbox_fn(Type *t)
{
    const char *p = prim_box_name(t);
    if (p)
        return xprintf("cs_unbox_%s", p + 7);
    return xprintf("%s_unbox", t->d->cname);
}

void need_box(Type *t)
{
    int i;
    if (prim_box_name(t)) {
        if (is_long_type(t))
            g_prog->uses_long = 1;
        return;
    }
    for (i = 0; i < q_box.n; i++)
        if (q_box.v[i] == t)
            return;
    vec_push(&q_box, t);
    need_decl(t->d);
}

/* a delegate's entry for a static method: a function with a target first */
char *thunk_of(Member *m)
{
    char *name = xprintf("%s_th", m->cname);
    int i;
    Buf b = {0}, params = {0}, args = {0};
    if (m->thunk)
        return name;
    m->thunk = 1;
    member_sig(m);
    buf_puts(&params, "void *self");
    for (i = 0; i < m->params.n; i++) {
        Param *p = m->params.v[i];
        int byref = p->mod == KW_ref || p->mod == KW_out;
        buf_printf(&params, ", %s%s a%d", ctype(p->ty), byref ? " *" : "", i);
        buf_printf(&args, "%sa%d", i ? ", " : "", i);
    }
    buf_printf(&o_protos, "static %s %s(%s);\n", ctype(m->ty), name, params.s);
    buf_printf(&b, "static %s %s(%s)\n{\n    (void)self;\n    %s%s(%s);\n}\n\n", ctype(m->ty), name, params.s,
               m->ty == t_void ? "" : "return ", m->cname, args.s ? args.s : "");
    buf_puts(&o_funcs, b.s);
    return name;
}

void emit_lambda_fn(Fn *parent, Member *lam, Buf *body)
{
    (void)parent;
    (void)lam;
    (void)body;
}

/* ---- jumps: leaving try blocks ----------------------------------------------------------- */
static void unwind(Fn *f, int downto)
{
    int i;
    for (i = f->jumps.n - 1; i >= downto; i--) {
        Jump *j = f->jumps.v[i];
        if (j->kind != J_TRY)
            continue;
        if (j->handler)
            emitf(f, "cs_htop = %s.prev;\n", j->handler);
        if (j->fin) {
            int save = f->jumps.n;
            f->jumps.n = i;
            stmt(f, j->fin);
            f->jumps.n = save;
        }
    }
}

static int in_try(Fn *f)
{
    int i;
    for (i = 0; i < f->jumps.n; i++)
        if (((Jump *)f->jumps.v[i])->kind == J_TRY)
            return 1;
    return 0;
}

/* ---- statements ---------------------------------------------------------------------------- */
static void var_stmt(Fn *f, Node *n);
static void using_stmt(Fn *f, Node *n, Vec *rest, int from);

void block_stmts(Fn *f, Node *n)
{
    Scope sc;
    int i;
    push_scope(f, &sc);
    if (n->kind != S_BLOCK)
        stmt(f, n);
    else
        for (i = 0; i < n->list.n; i++) {
            Node *s = n->list.v[i];
            if (s->kind == S_USING && (s->flags & NF_IMPLICIT)) {
                using_stmt(f, s, &n->list, i + 1);
                break;
            }
            stmt(f, s);
        }
    pop_scope(f);
}

static Type *local_type(Fn *f, TypeRef *tr, Node *init, X *ix, int line)
{
    Type *t;
    if (tr->is_var) {
        if (!init) {
            error_at(line, "var needs a value to tell its type");
            return t_error;
        }
        if (init->kind == E_ARRAYINIT) {
            error_at(line, "var cannot take its type from { ... }: write the array type");
            return t_error;
        }
        *ix = ex(f, init, NULL);
        if (ix->k == XLAM || ix->k == XM) {
            error_at(line, "var cannot take its type from a lambda or a method: write the delegate type");
            return t_error;
        }
        if (ix->k == XP || ix->k == XI)
            *ix = (X){XV, ix->t, val(f, ix)};
        t = ix->t;
        if (t && t->k == TY_NULL) {
            error_at(line, "var cannot take its type from null");
            return t_error;
        }
        if (t == t_void) {
            error_at(line, "this has no value to store");
            return t_error;
        }
        return t;
    }
    t = resolve_type(tr, &f->cx);
    return t ? t : t_error;
}

static void var_stmt(Fn *f, Node *n)
{
    int i;
    for (i = 0; i < n->list.n; i++) {
        Node *d = n->list.v[i];
        X ix;
        Type *t;
        Local *l;
        char *init;
        memset(&ix, 0, sizeof ix);
        if (d->flags & NF_REF) {
            error_at(d->line, "ref locals are not supported");
            continue;
        }
        t = local_type(f, n->tref, d->a, &ix, d->line);
        if (n->kind == S_CONST) {
            l = add_local(f, d->name, t, d->line);
            l->is_const = 1;
            l->cval = d->a;
            if (!d->a)
                error_at(d->line, "a constant needs a value");
            else {
                X c = ex(f, d->a, t);
                if (!c.cst && c.t != t_error && !(c.t && c.t->k == TY_NULL))
                    error_at(d->line, "the value of a constant must be known when compiling");
            }
            continue;
        }
        if (n->tref->is_var)
            init = cvt(f, &ix, t, d->line, 0);
        else if (d->a) {
            init = exv(f, d->a, t);
        } else
            init = zero_value(t);
        need_type(t);
        l = add_local(f, d->name, t, d->line);
        l->assigned = d->a != NULL;
        emitf(f, "%s", decl_local(l, ctype(t), init));
    }
}

Node *name_node(const char *name, int line)
{
    Node *n = new_node(E_NAME, line);
    n->name = (char *)name;
    return n;
}

static Node *member_node(Node *a, const char *name, int line)
{
    Node *n = new_node(E_MEMBER, line);
    n->a = a;
    n->name = (char *)name;
    return n;
}

static Node *call_node(Node *callee, int line)
{
    Node *n = new_node(E_CALL, line);
    n->a = callee;
    return n;
}

static void try_stmt(Fn *f, Node *n);

/* using (x) body: try { body } finally { if (x != null) x.Dispose(); } */
static void using_stmt(Fn *f, Node *n, Vec *rest, int from)
{
    Scope sc;
    Node *body, *fin, *tryn;
    Vec names = {0};
    int i;
    push_scope(f, &sc);
    emitf(f, "{\n");
    f->ind++;
    emit_line(f, n->line);
    if (n->a) {
        var_stmt(f, n->a);
        for (i = 0; i < n->a->list.n; i++)
            vec_push(&names, ((Node *)n->a->list.v[i])->name);
    } else {
        X x = ex(f, n->c, NULL);
        char *v = val(f, &x);
        Local *l = add_local(f, xprintf("$u%d", f->ntmp++), x.t, n->line);
        emitf(f, "%s", decl_local(l, ctype(x.t), v));
        vec_push(&names, l->name);
    }
    if (rest) {
        body = new_node(S_BLOCK, n->line);
        for (i = from; i < rest->n; i++)
            vec_push(&body->list, rest->v[i]);
    } else
        body = n->b;
    /* dispose in reverse order */
    fin = new_node(S_BLOCK, n->line);
    for (i = names.n - 1; i >= 0; i--) {
        Local *l = find_local(f, names.v[i], NULL);
        Node *call = new_node(S_EXPR, n->line);
        call->a = call_node(member_node(name_node(names.v[i], n->line), "Dispose", n->line), n->line);
        if (l && is_ref_type(l->ty)) {
            Node *iff = new_node(S_IF, n->line), *cmp = new_node(E_BINARY, n->line);
            cmp->op = OP_NE;
            cmp->a = name_node(names.v[i], n->line);
            cmp->b = new_node(E_NULL, n->line);
            iff->a = cmp;
            iff->b = call;
            vec_push(&fin->list, iff);
        } else
            vec_push(&fin->list, call);
    }
    tryn = new_node(S_TRY, n->line);
    tryn->a = body;
    tryn->b = fin;
    try_stmt(f, tryn);
    f->ind--;
    emitf(f, "}\n");
    pop_scope(f);
}

static void try_stmt(Fn *f, Node *n)
{
    Jump *j = xcalloc(1, sizeof *j);
    int i, k = f->ntmp++;
    char *h = xprintf("h%d", k), *h2 = xprintf("hc%d", k), *pend = xprintf("pend%d", k), *exv_ = xprintf("ex%d", k);
    char *caught = xprintf("caught%d", k);
    int has_catch = n->list2.n > 0;
    if (!g_opts.exceptions) {
        if (has_catch) {
            static int told;
            error_at(n->line, "try/catch needs exceptions, which are off: compile with --exceptions");
            if (!told) {
                told = 1;
                note_at(n->line, "without --exceptions, throw stops the program with its message; finally and using still work");
            }
        }
        /* try/finally without exceptions: the finally runs on the way out */
        j->kind = J_TRY;
        j->fin = n->b;
        emitf(f, "{\n");
        f->ind++;
        vec_push(&f->jumps, j);
        block_stmts(f, n->a);
        f->jumps.n--;
        if (n->b)
            stmt(f, n->b);
        f->ind--;
        emitf(f, "}\n");
        return;
    }
    g_prog->uses_exceptions = 1;
    emitf(f, "{\n");
    f->ind++;
    if (n->b)
        emitf(f, "cs_object *%s = 0;\n", pend);
    emitf(f, "cs_handler %s;\n", h);
    emitf(f, "%s.prev = cs_htop;\n", h);
    emitf(f, "cs_htop = &%s;\n", h);
    emitf(f, "if (setjmp(%s.jb) == 0) {\n", h);
    f->ind++;
    j->kind = J_TRY;
    j->handler = h;
    j->fin = n->b;
    vec_push(&f->jumps, j);
    block_stmts(f, n->a);
    f->jumps.n--;
    emitf(f, "cs_htop = %s.prev;\n", h);
    f->ind--;
    emitf(f, "} else {\n");
    f->ind++;
    emitf(f, "cs_object *%s;\n", exv_);
    if (has_catch)
        emitf(f, "int %s = 0;\n", caught);         /* a catch whose when is false leaves the exception to the next one */
    emitf(f, "cs_htop = %s.prev;\n", h);
    emitf(f, "%s = cs_exc;\n", exv_);
    if (n->b) {
        /* catches run under a handler of their own, so the finally still runs */
        emitf(f, "cs_handler %s;\n", h2);
        emitf(f, "%s.prev = cs_htop;\n", h2);
        emitf(f, "cs_htop = &%s;\n", h2);
        emitf(f, "if (setjmp(%s.jb) == 0) {\n", h2);
        f->ind++;
    }
    {
        Jump *jc = NULL;
        if (n->b) {
            jc = xcalloc(1, sizeof *jc);
            jc->kind = J_TRY;
            jc->handler = h2;
            jc->fin = n->b;
            vec_push(&f->jumps, jc);
        }
        for (i = 0; i < n->list2.n; i++) {
            Catch *c = n->list2.v[i];
            Type *t = c->tref ? resolve_type(c->tref, &f->cx) : NULL;
            Scope sc;
            char *test = NULL, *save_cv = f->catch_var;
            Local *l = NULL;
            push_scope(f, &sc);
            if (t && t != t_error) {
                if (t->k != TY_CLASS || !(t->d->is_exception)) {
                    error_at(c->line, "catch takes an exception class, not %s", type_name(t));
                } else if (t->d != g_prog->exception) {
                    need_desc(t->d);
                    test = xprintf("cs_is(%s, %s)", exv_, desc_ref(t->d));
                }
            }
            if (c->name && t) {
                l = add_local(f, c->name, t, c->line);
                emitf(f, "if (%s%s) {\n", i ? xprintf("!%s", caught) : "1", test ? xprintf(" && %s", test) : "");
                f->ind++;
                emitf(f, "%s", decl_local(l, ctype(t), xprintf("(%s)%s", ctype(t), exv_)));
            } else {
                emitf(f, "if (%s%s) {\n", i ? xprintf("!%s", caught) : "1", test ? xprintf(" && %s", test) : "");
                f->ind++;
            }
            if (c->when) {
                emitf(f, "if (%s) {\n", exb(f, c->when));
                f->ind++;
            }
            emitf(f, "%s = 1;\n", caught);
            f->catch_var = exv_;
            block_stmts(f, c->body);
            f->catch_var = save_cv;
            if (c->when) {
                f->ind--;
                emitf(f, "}\n");
            }
            f->ind--;
            emitf(f, "}\n");
            pop_scope(f);
            if (!test && !c->when && i + 1 < n->list2.n)
                error_at(((Catch *)n->list2.v[i + 1])->line, "this catch is never reached: the one before catches everything");
        }
        if (n->list2.n) {
            Catch *last = n->list2.v[n->list2.n - 1];
            int catches_all = !last->tref || (last->tref && resolve_type(last->tref, &f->cx) &&
                                              resolve_type(last->tref, &f->cx)->d == g_prog->exception);
            if (!catches_all || last->when)
                emitf(f, "if (!%s) %s;\n", caught, n->b ? xprintf("%s = %s", pend, exv_) : xprintf("cs_rethrow(%s)", exv_));
        } else
            emitf(f, "%s = %s;\n", pend, exv_);
        if (jc)
            f->jumps.n--;
    }
    if (n->b) {
        emitf(f, "cs_htop = %s.prev;\n", h2);
        f->ind--;
        emitf(f, "} else {\n");
        f->ind++;
        emitf(f, "cs_htop = %s.prev;\n", h2);
        emitf(f, "%s = cs_exc;\n", pend);
        f->ind--;
        emitf(f, "}\n");
    }
    f->ind--;
    emitf(f, "}\n");
    if (n->b) {
        stmt(f, n->b);
        emitf(f, "if (%s)\n", pend);
        emitf(f, "    cs_rethrow(%s);\n", pend);
    }
    f->ind--;
    emitf(f, "}\n");
}

static int is_cswitch_type(Type *t)
{
    return t && (is_integral(t) || t->k == TY_ENUM || t == t_bool);
}

static void switch_stmt(Fn *f, Node *n)
{
    X subj = ex(f, n->a, NULL);
    Type *t = subj.t;
    char *sv;
    int i, k, use_c = is_cswitch_type(t), endl, defsec = -1;
    Jump *j = xcalloc(1, sizeof *j);
    Scope sc, *css;
    if (t == t_error)
        return;
    sv = val(f, &subj);
    /* patterns force the if chain */
    for (i = 0; i < n->list2.n && use_c; i++) {
        Case *c = n->list2.v[i];
        for (k = 0; k < c->labels.n; k++) {
            Node *e = c->labels.v[k];
            if (e && (e->kind == E_IS || e->kind == E_PAT))
                use_c = 0;
        }
    }
    j->sw = n;
    j->swno = new_label(f);
    j->swt = t;
    endl = j->swno;
    push_scope(f, &sc);
    emitf(f, "{\n");
    f->ind++;
    if (use_c) {
        j->kind = J_CSWITCH;
        emitf(f, "switch (%s) {\n", sv);
        vec_push(&f->jumps, j);
        for (i = 0; i < n->list2.n; i++) {
            Case *c = n->list2.v[i];
            Scope cs;
            emitf(f, "cs_sw%d_%d:\n", j->swno, i);
            for (k = 0; k < c->labels.n; k++) {
                Node *e = c->labels.v[k];
                if (!e) {
                    emitf(f, "default:\n");
                    defsec = i;
                    continue;
                }
                {
                    X cv = ex(f, e, t);
                    if (cv.t == t_error)
                        continue;
                    if (cv.cst != 1) {
                        error_at(e->line, "a case label must be a constant");
                        continue;
                    }
                    if (cv.t != t && !(t->k == TY_ENUM && cv.t == t) && imp_cost(cv.t, t) < 0 &&
                        !(is_integral(cv.t) && is_integral(t) && int_fits(cv.iv, t)))
                        error_at(e->line, "the case label is %s, but the switch is on %s", type_name(cv.t),
                                 type_name(t));
                    emitf(f, "case %lld:\n", cv.iv);
                }
            }
            f->ind++;
            push_scope(f, &cs);
            emitf(f, "{\n");
            f->ind++;
            for (k = 0; k < c->stmts.n; k++)
                stmt(f, c->stmts.v[k]);
            f->ind--;
            emitf(f, "}\n");
            emitf(f, "break;\n");
            pop_scope(f);
            f->ind--;
        }
        f->jumps.n--;
        emitf(f, "}\n");
    } else {
        Local *l = add_local(f, xprintf("$sw%d", j->swno), t, n->line);
        j->kind = J_IFSWITCH;
        j->brk = endl;
        j->swvar = l->cname;
        emitf(f, "%s", decl_local(l, ctype(t), sv));
        /* the tests: a section's variables are its own, so its scope is kept for its statements */
        css = xcalloc(n->list2.n + 1, sizeof *css);
        for (i = 0; i < n->list2.n; i++) {
            Case *c = n->list2.v[i];
            push_scope(f, &css[i]);
            for (k = 0; k < c->labels.n; k++) {
                Node *e = c->labels.v[k];
                char *test;
                if (!e) {
                    defsec = i;
                    continue;
                }
                if (e->kind == E_PAT) {
                    test = pat_test(f, e, l->name, t);
                    if (e->c)
                        test = xprintf("(%s && %s)", test, exb(f, e->c));
                } else if (e->kind == E_IS && e->op == 'w') {
                    /* case constant when cond */
                    Node *cmp = new_node(E_BINARY, e->line);
                    cmp->op = OP_EQ;
                    cmp->a = name_node(l->name, e->line);
                    cmp->b = e->b;
                    test = boxed_const(f, l->name, t, e->b);
                    test = xprintf("(%s && %s)", test ? test : exb(f, cmp), exb(f, e->c));
                } else if (e->kind == E_IS) {
                    Node *is = new_node(E_IS, e->line);
                    *is = *e;
                    is->a = name_node(l->name, e->line);
                    is->c = NULL;
                    test = exb(f, is);
                    if (e->c)
                        test = xprintf("(%s && %s)", test, exb(f, e->c));
                } else {
                    Node *cmp = new_node(E_BINARY, e->line);
                    X cv = ex(f, e, t);
                    if (cv.t == t_error)
                        continue;
                    if (!cv.cst && !(cv.t && cv.t->k == TY_NULL))
                        error_at(e->line, "a case label must be a constant");
                    cmp->op = OP_EQ;
                    cmp->a = name_node(l->name, e->line);
                    cmp->b = e;
                    test = boxed_const(f, l->name, t, e);
                    if (!test)
                        test = exb(f, cmp);
                }
                emitf(f, "if (%s) goto cs_sw%d_%d;\n", test, j->swno, i);
            }
            pop_scope(f);
        }
        if (defsec >= 0)
            emitf(f, "goto cs_sw%d_%d;\n", j->swno, defsec);
        else
            emitf(f, "goto cs_brk%d;\n", endl);
        vec_push(&f->jumps, j);
        for (i = 0; i < n->list2.n; i++) {
            Case *c = n->list2.v[i];
            emitf(f, "cs_sw%d_%d:\n", j->swno, i);
            f->sc = &css[i];
            emitf(f, "{\n");
            f->ind++;
            for (k = 0; k < c->stmts.n; k++)
                stmt(f, c->stmts.v[k]);
            f->ind--;
            emitf(f, "}\n");
            emitf(f, "goto cs_brk%d;\n", endl);
            pop_scope(f);
        }
        f->jumps.n--;
        emitf(f, "cs_brk%d:;\n", endl);
    }
    f->ind--;
    emitf(f, "}\n");
    pop_scope(f);
    (void)defsec;
}

static void goto_case(Fn *f, Node *n)
{
    int i, k, ji;
    Jump *j = NULL;
    for (ji = f->jumps.n - 1; ji >= 0; ji--) {
        Jump *x = f->jumps.v[ji];
        if (x->kind == J_CSWITCH || x->kind == J_IFSWITCH) {
            j = x;
            break;
        }
    }
    if (!j) {
        error_at(n->line, "goto case is only for inside a switch");
        return;
    }
    for (i = 0; i < j->sw->list2.n; i++) {
        Case *c = j->sw->list2.v[i];
        for (k = 0; k < c->labels.n; k++) {
            Node *e = c->labels.v[k];
            if (!n->a && !e) {
                unwind(f, ji + 1);
                emitf(f, "goto cs_sw%d_%d;\n", j->swno, i);
                return;
            }
            if (n->a && e && e->kind != E_IS) {
                X a = ex(f, n->a, j->swt), b = ex(f, e, j->swt);
                if (a.cst && a.cst == b.cst &&
                    ((a.cst == 1 && a.iv == b.iv) ||
                     (a.cst == 3 && a.slen == b.slen && !memcmp(a.sv, b.sv, a.slen * sizeof(int))))) {
                    unwind(f, ji + 1);
                    emitf(f, "goto cs_sw%d_%d;\n", j->swno, i);
                    return;
                }
            }
        }
    }
    error_at(n->line, "the switch has no such case");
}

/* a List<T>'s storage and count, which foreach reads directly (an enumerator costs two calls
 * for each item) */
static int list_fields(Type *t, Member **items, Member **size)
{
    int i;
    Decl *d = t->d;
    *items = *size = NULL;
    if (t->k != TY_CLASS || !d || !d->generic || !d->lib || strcmp(d->generic->name, "List"))
        return 0;
    decl_header(d);
    for (i = 0; i < d->fields.n; i++) {
        Member *m = d->fields.v[i];
        if (!strcmp(m->name, "_items"))
            *items = m;
        else if (!strcmp(m->name, "_size"))
            *size = m;
    }
    return *items && *size;
}

static void foreach_stmt(Fn *f, Node *n)
{
    Member *li, *ls;
    X coll = ex(f, n->a, NULL);
    Type *ct = coll.t, *et;
    Scope sc;
    Jump *j = xcalloc(1, sizeof *j);
    char *cv;
    j->kind = J_LOOP;
    if (ct == t_error)
        return;
    cv = val(f, &coll);
    push_scope(f, &sc);
    emitf(f, "{\n");
    f->ind++;
    if (list_fields(ct, &li, &ls) && !f->infer) {
        char *a, *i;
        Type *vt;
        Scope inner;
        Local *l;
        X ex_;
        et = li->ty->elem;
        vt = n->tref->is_var ? et : resolve_type(n->tref, &f->cx);
        if (!vt)
            vt = t_error;
        need_type(ct);
        need_decl(ct->d);
        a = loop_tmp(f, ctype(ct), cv);
        i = loop_tmp(f, "int", "0");
        emitf(f, "for (; %s < ((%s)cs_nn(%s))->%s; %s++) {\n", i, ctype(ct), a, ls->cname, i);
        f->ind++;
        ex_ = (X){XV, et, xprintf("((%s *)(%s->%s + 1))[%s]", ctype(et), a, li->cname, i)};
        push_scope(f, &inner);
        l = add_local(f, n->name, vt, n->line);
        emitf(f, "%s", decl_local(l, ctype(vt), cvt(f, &ex_, vt, n->line, 1)));
        vec_push(&f->jumps, j);
        stmt(f, n->b);
        f->jumps.n--;
        pop_scope(f);
        f->ind--;
        emitf(f, "}\n");
    } else if (ct->k == TY_ARRAY || is_string(ct)) {
        char *a, *i;
        Local *l;
        X ex_;
        int is_str = is_string(ct);
        et = is_str ? t_char : ct->elem;
        a = loop_tmp(f, is_str ? "cs_string *" : "cs_array *", cv);
        i = loop_tmp(f, "int", "0");
        emitf(f, "for (; %s < %s->%s; %s++) {\n", i, g_opts.null_checks ? xprintf("((__typeof__(%s))cs_nn(%s))", a, a) : a,
              is_str ? "len" : "length", i);
        f->ind++;
        {
            Type *vt = n->tref->is_var ? et : resolve_type(n->tref, &f->cx);
            Scope inner;
            if (!vt)
                vt = t_error;
            ex_ = (X){XV, et, is_str ? xprintf("cs_str_at(%s, %s)", a, i) :
                                   xprintf("((%s *)(%s + 1))[%s]", ctype(et), a, i)};
            push_scope(f, &inner);
            l = add_local(f, n->name, vt, n->line);
            emitf(f, "%s", decl_local(l, ctype(vt), cvt(f, &ex_, vt, n->line, 1)));
            vec_push(&f->jumps, j);
            stmt(f, n->b);
            f->jumps.n--;
            pop_scope(f);
        }
        f->ind--;
        emitf(f, "}\n");
    } else {
        /* the enumerator pattern: GetEnumerator(), MoveNext(), Current */
        Local *el;
        Node *getn, *mv, *cur;
        X gx, mx, curx;
        char *ename = xprintf("$e%d", f->ntmp++);
        Local *cl = add_local(f, xprintf("$c%d", f->ntmp++), ct, n->line);
        emitf(f, "%s", decl_local(cl, ctype(ct), cv));
        getn = call_node(member_node(name_node(cl->name, n->line), "GetEnumerator", n->line), n->line);
        gx = ex(f, getn, NULL);
        if (gx.t == t_error) {
            note_at(n->line, "foreach needs an array, a string, or something with GetEnumerator()");
            goto done;
        }
        el = add_local(f, ename, gx.t, n->line);
        emitf(f, "%s", decl_local(el, ctype(gx.t), val(f, &gx)));
        mv = call_node(member_node(name_node(ename, n->line), "MoveNext", n->line), n->line);
        mx = ex(f, mv, t_bool);
        emitf(f, "while (%s) {\n", val(f, &mx));
        f->ind++;
        cur = member_node(name_node(ename, n->line), "Current", n->line);
        curx = ex(f, cur, NULL);
        {
            Type *vt = n->tref->is_var ? curx.t : resolve_type(n->tref, &f->cx);
            Scope inner;
            Local *l;
            char *c;
            if (!vt)
                vt = t_error;
            c = cvt(f, &curx, vt, n->line, 1);
            push_scope(f, &inner);
            l = add_local(f, n->name, vt, n->line);
            emitf(f, "%s", decl_local(l, ctype(vt), c));
            vec_push(&f->jumps, j);
            stmt(f, n->b);
            f->jumps.n--;
            pop_scope(f);
        }
        f->ind--;
        emitf(f, "}\n");
    }
done:
    f->ind--;
    emitf(f, "}\n");
    pop_scope(f);
}

void stmt(Fn *f, Node *n)
{
    Jump *j;
    int i;
    if (!n)
        return;
    if (n->kind != S_BLOCK && n->kind != S_EMPTY)
        emit_line(f, n->line);
    switch (n->kind) {
    case S_EMPTY:
        return;
    case S_BLOCK:
        emitf(f, "{\n");
        f->ind++;
        block_stmts(f, n);
        f->ind--;
        emitf(f, "}\n");
        return;
    case S_EXPR: {
        X x;
        Node *e = n->a;
        if (e->kind == E_ASSIGN)
            e->flags |= NF_NOVALUE;
        if (e->kind != E_ASSIGN && e->kind != E_CALL && e->kind != E_POSTINC && e->kind != E_PREINC &&
            e->kind != E_NEW && e->kind != E_THROW && !(e->kind == E_UNARY && 0)) {
            error_at(n->line, "only a call, an assignment, ++, -- or new can be a statement");
            return;
        }
        if (e->kind == E_POSTINC)
            e->kind = E_PREINC;     /* the old value is not used */
        x = ex(f, e, NULL);
        if (x.t == t_error && x.k == XV && !strcmp(x.c, "0"))
            return;
        {
            char *c = val(f, &x);
            emitf(f, "%s;\n", c);
        }
        return;
    }
    case S_VAR: case S_CONST:
        var_stmt(f, n);
        return;
    case S_IF:
        emitf(f, "if (%s) {\n", exb(f, n->a));
        f->ind++;
        block_stmts(f, n->b);
        f->ind--;
        if (n->c) {
            if (n->c->kind == S_IF) {
                emitf(f, "} else {\n");
                f->ind++;
                stmt(f, n->c);
                f->ind--;
                emitf(f, "}\n");
            } else {
                emitf(f, "} else {\n");
                f->ind++;
                block_stmts(f, n->c);
                f->ind--;
                emitf(f, "}\n");
            }
        } else
            emitf(f, "}\n");
        return;
    case S_WHILE:
        j = xcalloc(1, sizeof *j);
        j->kind = J_LOOP;
        emitf(f, "while (%s) {\n", exb(f, n->a));
        f->ind++;
        vec_push(&f->jumps, j);
        block_stmts(f, n->b);
        f->jumps.n--;
        f->ind--;
        emitf(f, "}\n");
        return;
    case S_DO:
        j = xcalloc(1, sizeof *j);
        j->kind = J_LOOP;
        emitf(f, "do {\n");
        f->ind++;
        vec_push(&f->jumps, j);
        block_stmts(f, n->b);
        f->jumps.n--;
        f->ind--;
        emitf(f, "} while (%s);\n", exb(f, n->a));
        return;
    case S_FOR: {
        Scope sc;
        Buf it = {0};
        char *cond = "1";
        push_scope(f, &sc);
        emitf(f, "{\n");
        f->ind++;
        if (n->a) {
            if (n->a->kind == S_VAR)
                var_stmt(f, n->a);
            else
                for (i = 0; i < n->a->list.n; i++)
                    stmt(f, n->a->list.v[i]);
        }
        if (n->b)
            cond = exb(f, n->b);
        for (i = 0; i < n->list2.n; i++) {
            Node *e = n->list2.v[i];
            X x;
            if (e->kind == E_ASSIGN)
                e->flags |= NF_NOVALUE;
            if (e->kind == E_POSTINC)
                e->kind = E_PREINC;
            x = ex(f, e, NULL);
            buf_printf(&it, "%s%s", i ? ", " : "", val(f, &x));
        }
        j = xcalloc(1, sizeof *j);
        j->kind = J_LOOP;
        emitf(f, "for (; %s; %s) {\n", cond, it.s ? it.s : "");
        f->ind++;
        vec_push(&f->jumps, j);
        block_stmts(f, n->c);
        f->jumps.n--;
        f->ind--;
        emitf(f, "}\n");
        f->ind--;
        emitf(f, "}\n");
        pop_scope(f);
        return;
    }
    case S_FOREACH:
        foreach_stmt(f, n);
        return;
    case S_SWITCH:
        switch_stmt(f, n);
        return;
    case S_BREAK: case S_CONTINUE:
        for (i = f->jumps.n - 1; i >= 0; i--) {
            j = f->jumps.v[i];
            if (j->kind == J_LOOP || (n->kind == S_BREAK && (j->kind == J_CSWITCH || j->kind == J_IFSWITCH)))
                break;
        }
        if (i < 0) {
            error_at(n->line, "%s is only for inside a loop%s", n->kind == S_BREAK ? "break" : "continue",
                     n->kind == S_BREAK ? " or a switch" : "");
            return;
        }
        unwind(f, i + 1);
        if (n->kind == S_BREAK && j->kind == J_IFSWITCH)
            emitf(f, "goto cs_brk%d;\n", j->brk);
        else
            emitf(f, "%s;\n", n->kind == S_BREAK ? "break" : "continue");
        return;
    case S_RETURN:
        if (f->frame) {
            error_at(n->line, "a method with yield returns its values with yield return, and ends with yield break");
            return;
        }
        if (n->a && f->infer) {
            X x = ex(f, n->a, NULL);
            if (!f->infer_ret && x.t && x.k != XLAM && x.k != XM && x.k != XT && x.k != XN && x.t->k != TY_NULL)
                f->infer_ret = x.t;
            return;
        }
        if (n->a) {
            char *v;
            if (f->ret == t_void) {
                error_at(n->line, "this method returns nothing (void), so return takes no value");
                return;
            }
            v = exv(f, n->a, f->ret);
            if (in_try(f)) {
                char *t = new_tmp(f);
                emitf(f, "{\n");
                f->ind++;
                emitf(f, "%s %s = %s;\n", ctype(f->ret), t, v);
                unwind(f, 0);
                emitf(f, "return %s;\n", t);
                f->ind--;
                emitf(f, "}\n");
            } else
                emitf(f, "return %s;\n", v);
        } else {
            if (f->ret && f->ret != t_void) {
                error_at(n->line, "this method returns %s: return needs a value", type_name(f->ret));
                return;
            }
            unwind(f, 0);
            emitf(f, "return;\n");
        }
        return;
    case S_YIELD:
        if (!f->frame) {
            error_at(n->line, "yield is only for a method that returns IEnumerator<T> or IEnumerable<T>, not for a "
                              "lambda or a property");
            return;
        }
        if (in_try(f)) {
            error_at(n->line, "yield inside try or using is not supported: leave the try block first");
            return;
        }
        if (n->a) {
            emitf(f, "fr->cs_it.%s = %s;\n", f->it_current, exv(f, n->a, f->yield_t));
            emitf(f, "fr->cs_it.%s = %d;\n", f->it_state, ++f->nyield);
            emitf(f, "return 1;\n");
            emitf(f, "cs_y%d:;\n", f->nyield);
        } else
            emitf(f, "return 0;\n");
        return;
    case S_THROW:
        if (!n->a) {
            if (!f->catch_var) {
                error_at(n->line, "throw; with no exception is only for inside catch");
                return;
            }
            emitf(f, "cs_rethrow(%s);\n", f->catch_var);
            return;
        }
        {
            X x = ex(f, n->a, NULL);
            if (x.t != t_error && !(x.t->k == TY_CLASS && x.t->d->is_exception) && x.t->k != TY_NULL)
                error_at(n->line, "throw needs an exception, not %s", type_name(x.t));
            emitf(f, "cs_throw((cs_object *)(%s));\n", val(f, &x));
        }
        return;
    case S_TRY:
        try_stmt(f, n);
        return;
    case S_USING:
        using_stmt(f, n, NULL, 0);
        return;
    case S_GOTO:
        emitf(f, "goto cs_lbl_%s;\n", ident_c(n->name));
        return;
    case S_GOTOCASE:
        goto_case(f, n);
        return;
    case S_LABEL:
        emitf(f, "cs_lbl_%s:;\n", ident_c(n->name));
        stmt(f, n->a);
        return;
    }
    error_at(n->line, "this statement is not supported");
}

/* ---- methods ----------------------------------------------------------------------------- */
static void fn_init(Fn *f, Member *m, Buf *out, Scope *sc)
{
    memset(f, 0, sizeof *f);
    f->d = m->owner;
    f->m = m;
    f->cx.d = m->owner;
    f->cx.m = m;
    f->is_static = (m->mods & M_STATIC) || m->kind == MK_OPERATOR || m->kind == MK_CONVERSION || m->kind == MK_SCTOR;
    f->struct_self = !f->is_static && m->owner->kind == DK_STRUCT;
    f->ret = m->ty ? m->ty : t_void;
    f->out = out;
    f->ind = 1;
    f->lastline = -1;
    f->is_ctor = m->kind == MK_CTOR;
    memset(sc, 0, sizeof *sc);
    f->sc = sc;
    box_scan(m->body, &f->boxnames);
}

static char *params_c(Fn *f, Member *m, int with_self)
{
    Buf b = {0};
    int i, first = 1;
    if (with_self) {
        if (m->owner->kind == DK_CLASS)
            buf_printf(&b, "%s self", ctype(m->owner->type));
        else
            buf_printf(&b, "%s *self", m->owner->cname);
        first = 0;
    }
    for (i = 0; i < m->params.n; i++) {
        Param *p = m->params.v[i];
        int byref = p->mod == KW_ref || p->mod == KW_out;
        Local *l = add_local(f, p->name ? p->name : xprintf("$p%d", i), p->ty, p->line);
        char *cn = l->cname;
        need_type(p->ty);
        l->is_param = 1;
        l->assigned = 1;
        if (byref) {
            if (l->captured) {
                error_at(p->line, "a lambda cannot use the ref or out parameter %s", l->name);
                cn = l->cell + 1;
                l->captured = 0;
            }
            l->byref = 1;
            l->cname = xprintf("(*%s)", cn);
        } else if (l->captured) {
            /* a lambda uses it: copied into a cell */
            cn = xprintf("%s_in", l->cell);
            buf_printf(&f->hoist, "    %s *%s = (%s *)cs_alloc(sizeof(%s)); *%s = %s;\n", ctype(p->ty), l->cell,
                       ctype(p->ty), ctype(p->ty), l->cell, cn);
        }
        buf_printf(&b, "%s%s%s %s", first ? "" : ", ", ctype(p->ty), byref ? " *" : "", cn);
        first = 0;
    }
    if (first)
        buf_puts(&b, "void");
    return b.s;
}

static void field_inits(Fn *f, Decl *d, int statics)
{
    int i;
    for (i = 0; i < d->members.n; i++) {
        Member *m = d->members.v[i];
        Member *fld = NULL;
        if (m->kind == MK_FIELD && !(m->mods & M_CONST) && m->init && (!!(m->mods & M_STATIC) == statics))
            fld = m;
        else if (m->kind == MK_PROP && m->is_auto && m->init && (!!(m->mods & M_STATIC) == statics))
            fld = m->backing;
        if (!fld)
            continue;
        emit_line(f, m->line);
        if (statics)
            emitf(f, "%s = %s;\n", fld->cname, exv(f, m->init, fld->ty));
        else
            emitf(f, "self->%s = %s;\n", fld->cname, exv(f, m->init, fld->ty));
    }
}

/* ---- does a method return on every path? ----------------------------------------------------
 * C#'s rule (CS0161): the end of a method that returns a value must not be reachable. Only literals count as
 * constant conditions, and a method with a goto to a label is not looked at: the run-time check stays for those. */
static int has_label(Node *n)
{
    int i, k;
    if (!n)
        return 0;
    if (n->kind == S_LABEL)
        return 1;
    if (n->kind < S_BLOCK)
        return 0;
    if (n->kind == S_SWITCH) {
        for (i = 0; i < n->list2.n; i++) {
            Case *c = n->list2.v[i];
            for (k = 0; k < c->stmts.n; k++)
                if (has_label(c->stmts.v[k]))
                    return 1;
        }
        return 0;
    }
    if (n->kind == S_TRY)
        for (i = 0; i < n->list2.n; i++)
            if (has_label(((Catch *)n->list2.v[i])->body))
                return 1;
    if (n->kind == S_BLOCK)
        for (i = 0; i < n->list.n; i++)
            if (has_label(n->list.v[i]))
                return 1;
    return has_label(n->a) || has_label(n->b) || has_label(n->c);
}

static int always(Node *n)
{
    while (n && n->kind == E_PAREN)
        n = n->a;
    return !n || (n->kind == E_BOOL && n->ival);
}

static int runs_on(Node *n, int *broke);

static int list_runs_on(Vec *v, int *broke)
{
    int i;
    for (i = 0; i < v->n; i++)
        if (!runs_on(v->v[i], broke))
            return 0;
    return 1;
}

/* can what follows n be reached? *broke: a break out of the loop or switch round n was met */
static int runs_on(Node *n, int *broke)
{
    int i, out = 0, on;
    if (!n)
        return 1;
    switch (n->kind) {
    case S_RETURN: case S_THROW: case S_GOTO: case S_GOTOCASE: case S_CONTINUE:
        return 0;
    case S_BREAK:
        *broke = 1;
        return 0;
    case S_BLOCK:
        return list_runs_on(&n->list, broke);
    case S_IF:
        on = runs_on(n->b, broke);
        return (n->c ? runs_on(n->c, broke) : 1) || on;
    case S_WHILE:
        runs_on(n->b, &out);
        return out || !always(n->a);
    case S_FOR:
        runs_on(n->c, &out);
        return out || !always(n->b);
    case S_DO:
        runs_on(n->b, &out);
        return out || !always(n->a);
    case S_FOREACH:
        return 1;
    case S_SWITCH: {
        int def = 0;
        for (i = 0; i < n->list2.n; i++) {
            Case *c = n->list2.v[i];
            int k;
            for (k = 0; k < c->labels.n; k++)
                if (!c->labels.v[k])
                    def = 1;
            if (list_runs_on(&c->stmts, &out))
                out = 1;
        }
        return out || !def;
    }
    case S_TRY:
        on = runs_on(n->a, broke);
        for (i = 0; i < n->list2.n; i++)
            if (runs_on(((Catch *)n->list2.v[i])->body, broke))
                on = 1;
        return on && runs_on(n->b, broke);
    case S_USING:
        return (n->flags & NF_IMPLICIT) ? 1 : runs_on(n->b, broke);
    }
    return 1;
}

void check_returns(Node *body, Type *ret, int line, const char *name)
{
    int broke = 0;
    if (ret && ret != t_void && ret != t_error && !has_label(body) && runs_on(body, &broke))
        error_at(line, "%s: not every way through it returns a value (%s)", name, type_name(ret));
}

static void emit_body(Fn *f, Member *m)
{
    Node *b = m->body;
    if (!b)
        return;
    if (m->exprbody || b->kind < S_BLOCK) {
        emit_line(f, b->line);
        if (f->ret == t_void) {
            X x;
            if (b->kind == E_ASSIGN)
                b->flags |= NF_NOVALUE;
            x = ex(f, b, NULL);
            emitf(f, "%s;\n", val(f, &x));
        } else
            emitf(f, "return %s;\n", exv(f, b, f->ret));
        return;
    }
    if (m->kind != MK_CTOR)
        check_returns(b, f->ret, m->line, !strncmp(m->name, "get_", 4) && m->prop ? m->name + 4 : m->name);
    block_stmts(f, b);
}

/* ---- iterators: methods with yield --------------------------------------------------------
 * The method becomes two functions. The one under its name makes an object, the iterator: the
 * library's Iterator<T> followed by the method's parameters and locals. The other, NAME_step,
 * is the body: it starts with a jump to the yield where it stopped last time. */
static int has_yield(Node *n)
{
    int i, j;
    if (!n || n->kind == E_LAMBDA)
        return 0;
    if (n->kind == S_YIELD)
        return 1;
    if (n->kind == S_SWITCH)
        for (i = 0; i < n->list2.n; i++) {
            Case *c = n->list2.v[i];
            for (j = 0; j < c->stmts.n; j++)
                if (has_yield(c->stmts.v[j]))
                    return 1;
        }
    if (n->kind == S_TRY)
        for (i = 0; i < n->list2.n; i++)
            if (has_yield(((Catch *)n->list2.v[i])->body))
                return 1;
    if (n->kind < S_BLOCK)
        return 0;
    if (has_yield(n->a) || has_yield(n->b) || has_yield(n->c) || has_yield(n->d))
        return 1;
    for (i = 0; i < n->list.n; i++)
        if (has_yield(n->list.v[i]))
            return 1;
    return 0;
}

static Member *field_named(Decl *d, const char *name)
{
    int i;
    for (i = 0; i < d->fields.n; i++)
        if (!strcmp(((Member *)d->fields.v[i])->name, name))
            return d->fields.v[i];
    fatal("the library's %s has no %s", d->name, name);
}

static void emit_iterator(Member *m)
{
    Fn fn;
    Scope sc;
    Buf body = {0}, frame = {0}, in = {0}, sets = {0};
    Type *rt = m->ty, *it;
    Decl *d = m->owner, *id;
    char *sname = xprintf("struct %s_iter", m->cname);
    int i, first = 1, has_self;
    if (rt->k != TY_IFACE || !rt->d->lib || !rt->d->generic ||
        (strcmp(rt->d->generic->name, "IEnumerator") && strcmp(rt->d->generic->name, "IEnumerable"))) {
        error_at(m->line, "a method with yield returns IEnumerator<T> or IEnumerable<T>, not %s", type_name(rt));
        return;
    }
    it = lookup_in_ns("System.Collections.Generic", "Iterator", &rt->d->targs, m->line);
    if (!it || it == t_error)
        return;
    id = it->d;
    decl_header(id);
    sema_finish_layout(id);
    need_desc(id);
    fn_init(&fn, m, &body, &sc);
    has_self = !fn.is_static;
    if (fn.struct_self) {
        error_at(m->line, "a struct's method cannot use yield: make it static, or the struct a class");
        return;
    }
    fn.frame = &frame;
    fn.yield_t = rt->d->targs.v[0];
    fn.it_state = field_named(id, "_state")->cname;
    fn.it_current = field_named(id, "_current")->cname;
    if (has_self) {
        buf_printf(&frame, "    %s self;\n", ctype(d->type));
        buf_printf(&in, "%s self", ctype(d->type));
        buf_puts(&sets, "    fr->self = self;\n");
        first = 0;
    }
    for (i = 0; i < m->params.n; i++) {
        Param *p = m->params.v[i];
        Local *l;
        if (p->mod == KW_ref || p->mod == KW_out) {
            error_at(p->line, "a method with yield cannot have ref or out parameters");
            return;
        }
        need_type(p->ty);
        l = add_local(&fn, p->name ? p->name : xprintf("$p%d", i), p->ty, p->line);
        l->is_param = 1;
        l->assigned = 1;
        buf_printf(&in, "%s%s a%d", first ? "" : ", ", ctype(p->ty), i);
        buf_printf(&sets, "    %s", decl_local(l, ctype(p->ty), xprintf("a%d", i)));
        first = 0;
    }
    buf_printf(&o_protos, "static %s %s(%s);\n", ctype(rt), m->cname, first ? "void" : in.s);
    block_stmts(&fn, m->body);
    buf_printf(&o_iters, "%s {\n    struct %s cs_it;\n%s};\n", sname, id->cname, frame.s ? frame.s : "");
    buf_printf(&o_protos, "static int %s_step(%s *fr);\n", m->cname, sname);
    buf_printf(&o_funcs, "static int %s_step(%s *fr)\n{\n", m->cname, sname);
    if (has_self)
        buf_printf(&o_funcs, "    %s self = fr->self;\n", ctype(d->type));
    buf_printf(&o_funcs, "    int at = fr->cs_it.%s;\n    fr->cs_it.%s = -1;\n    switch (at) {\n", fn.it_state, fn.it_state);
    for (i = 1; i <= fn.nyield; i++)
        buf_printf(&o_funcs, "    case %d: goto cs_y%d;\n", i, i);
    buf_puts(&o_funcs, "    }\n");
    if (fn.hoist.s)
        buf_puts(&o_funcs, fn.hoist.s);
    if (has_self)
        buf_puts(&o_funcs, "    (void)self;\n");
    if (body.s)
        buf_puts(&o_funcs, body.s);
    buf_puts(&o_funcs, "    return 0;\n}\n\n");
    buf_printf(&o_funcs, "static %s %s(%s)\n{\n    %s *fr = (%s *)cs_alloc(sizeof(%s));\n", ctype(rt), m->cname,
               first ? "void" : in.s, sname, sname, sname);
    buf_printf(&o_funcs, "    fr->cs_it.t = %s;\n    fr->cs_it.%s = (int)%s_step;\n    fr->cs_it.%s = sizeof(%s);\n",
               desc_ref(id), field_named(id, "_step")->cname, m->cname, field_named(id, "_words")->cname, sname);
    if (sets.s)
        buf_puts(&o_funcs, sets.s);
    buf_printf(&o_funcs, "    return (%s)fr;\n}\n\n", ctype(rt));
}

static void emit_method(Member *m)
{
    Fn fn;
    Scope sc;
    Buf body = {0}, out = {0};
    Decl *d = m->owner;
    char *params, *rt;
    int has_self;
    member_sig(m);
    if (m->kind == MK_METHOD && m->body && m->body->kind == S_BLOCK && has_yield(m->body)) {
        emit_iterator(m);
        return;
    }
    fn_init(&fn, m, &body, &sc);
    has_self = !fn.is_static;
    rt = ctype(m->ty);
    need_type(m->ty);
    if (m->kind == MK_CTOR) {
        params = params_c(&fn, m, 1);
        buf_printf(&o_protos, "static void %s(%s);\n", m->cname, params);
        /* this(...), or field initializers then base(...) */
        if (m->ctor_init == KW_this) {
            emit_line(&fn, m->line);
            emitf(&fn, "%s;\n", ctor_call(&fn, d, &m->init->list, m->line, "self"));
        } else {
            field_inits(&fn, d, 0);
            if (d->kind == DK_CLASS && d->base && d->base->d != g_prog->object) {
                Vec none = {0};
                emit_line(&fn, m->line);
                emitf(&fn, "%s;\n", ctor_call(&fn, d->base->d, m->ctor_init == KW_base ? &m->init->list : &none,
                                              m->line, xprintf("(%s *)self", d->base->d->cname)));
            } else if (m->ctor_init == KW_base && d->kind == DK_STRUCT)
                error_at(m->line, "a struct has no base constructor");
        }
        emit_body(&fn, m);
        buf_printf(&out, "static void %s(%s)\n{\n", m->cname, params);
        if (fn.hoist.s)
            buf_puts(&out, fn.hoist.s);
        if (body.s)
            buf_puts(&out, body.s);
        buf_puts(&out, "}\n\n");
        if (g_opts.line_markers && m->line > 0)         /* its lines are the constructor's, not the next method's */
            buf_printf(&out, "#line %d \"%s\"\n", line_no(m->line), line_file(m->line));
        /* the function new calls */
        {
            Buf np = {0}, na = {0};
            int i;
            for (i = 0; i < m->params.n; i++) {
                Param *p = m->params.v[i];
                int byref = p->mod == KW_ref || p->mod == KW_out;
                buf_printf(&np, "%s%s%s a%d", i ? ", " : "", ctype(p->ty), byref ? " *" : "", i);
                buf_printf(&na, ", a%d", i);
            }
            if (d->kind == DK_CLASS && !(d->mods & M_ABSTRACT)) {
                need_desc(d);
                buf_printf(&o_protos, "static %s *%s(%s);\n", d->cname, ctor_new_name(m), np.s ? np.s : "void");
                buf_printf(&out,
                           "static %s *%s(%s)\n{\n    %s *o = (%s *)%s(sizeof(%s));\n    o->t = %s;\n"
                           "    %s(o%s);\n    return o;\n}\n\n",
                           d->cname, ctor_new_name(m), np.s ? np.s : "void", d->cname, d->cname,
                           class_holds_refs(d) ? "cs_alloc" : "cs_alloc_plain", d->cname, desc_ref(d),
                           m->cname, na.s ? na.s : "");
            } else if (d->kind == DK_STRUCT) {
                buf_printf(&o_protos, "static %s %s(%s);\n", d->cname, ctor_new_name(m), np.s ? np.s : "void");
                buf_printf(&out,
                           "static %s %s(%s)\n{\n    %s v;\n    memset(&v, 0, sizeof v);\n    %s(&v%s);\n    return v;\n}\n\n",
                           d->cname, ctor_new_name(m), np.s ? np.s : "void", d->cname, m->cname, na.s ? na.s : "");
            }
        }
        buf_puts(&o_funcs, out.s);
        return;
    }
    params = params_c(&fn, m, has_self);
    buf_printf(&o_protos, "static %s %s(%s);\n", rt, m->cname, params);
    if (!m->body && m->prop && m->prop->is_auto) {
        Member *bf = m->prop->backing;
        char *where = (m->prop->mods & M_STATIC) ? bf->cname : xprintf("self->%s", bf->cname);
        if (m == m->prop->get)
            emitf(&fn, "return %s;\n", where);
        else
            emitf(&fn, "%s = %s;\n", where, ((Local *)sc.locals.v[sc.locals.n - 1])->cname);
    } else
        emit_body(&fn, m);
    buf_printf(&out, "static %s %s(%s)\n{\n", rt, m->cname, params);
    if (fn.hoist.s)
        buf_puts(&out, fn.hoist.s);
    if (body.s)
        buf_puts(&out, body.s);
    if (m->ty != t_void && m->ty != t_error) {
        /* C# proves every path returns; C wants to see it */
        buf_printf(&out, "    cs_noreturn_value();\n    return %s;\n", zero_value(m->ty));
    }
    buf_puts(&out, "}\n\n");
    buf_puts(&o_funcs, out.s);
}

static Vec sinit_text;          /* what each of q_sinit does, in C */

/* The static fields of the classes in the order they are needed: C# sets a class up when it is first used, so
 * one whose initializers name another class (a field or a method of it) comes after that one. Classes that need
 * each other keep the order of the source. */
static void sinit_visit(int i, char *state, Vec *order)
{
    int k;
    if (state[i])
        return;
    state[i] = 1;
    for (k = 0; k < q_sinit.n; k++) {
        char *name = xprintf("%s_", ((Decl *)q_sinit.v[k])->cname), *p = sinit_text.v[i];
        size_t n = strlen(name);
        while (k != i && (p = strstr(p, name)) != NULL) {
            if (p == (char *)sinit_text.v[i] || !(isalnum((unsigned char)p[-1]) || p[-1] == '_')) {
                sinit_visit(k, state, order);
                break;
            }
            p += n;
        }
    }
    vec_push(order, q_sinit.v[i]);
}

static void emit_sinit(Decl *d)
{
    Fn fn;
    Scope sc;
    Buf body = {0};
    Member fake;
    int i;
    memset(&fake, 0, sizeof fake);
    fake.kind = MK_SCTOR;
    fake.owner = d;
    fake.mods = M_STATIC;
    fake.ty = t_void;
    fn_init(&fn, &fake, &body, &sc);
    fn.cx.m = NULL;
    field_inits(&fn, d, 1);
    for (i = 0; i < d->members.n; i++) {
        Member *m = d->members.v[i];
        if (m->kind == MK_SCTOR) {
            fn.cx.m = m;
            fn.m = m;
            emit_body(&fn, m);
        }
    }
    buf_printf(&o_protos, "static void %s_sinit(void);\n", d->cname);
    vec_push(&sinit_text, xprintf("%s%s", fn.hoist.s ? fn.hoist.s : "", body.s ? body.s : ""));
    buf_printf(&o_funcs, "static void %s_sinit(void)\n{\n%s%s}\n\n", d->cname, fn.hoist.s ? fn.hoist.s : "",
               body.s ? body.s : "");
}

/* ---- descriptors ------------------------------------------------------------------------- */
static Member *find_impl(Decl *d, Member *im)
{
    /* the method of d (or a base) that implements the interface member im */
    Vec ms = {0};
    Member *p, *m;
    int i;
    if (im->prop) {
        p = find_member_in(d, im->prop->name, &ms);
        if (im->prop->kind == MK_INDEXER) {
            Decl *c;
            for (c = d; c; c = c->base ? c->base->d : NULL) {
                for (i = 0; i < c->members.n; i++) {
                    m = c->members.v[i];
                    if (m->kind == MK_INDEXER)
                        return im == im->prop->get ? m->get : m->set;
                }
                if (c->kind != DK_CLASS)
                    break;
            }
            return NULL;
        }
        if (!p || p->kind != MK_PROP)
            return NULL;
        return im == im->prop->get ? p->get : p->set;
    }
    find_member_in(d, im->name, &ms);
    for (i = 0; i < ms.n; i++) {
        m = ms.v[i];
        member_sig(m);
        if (same_params(m, im) && m->ty == im->ty && !(m->mods & M_STATIC))
            return m;
    }
    return NULL;
}

static char *slot_value(Member *m)
{
    if (!m || (m->mods & M_ABSTRACT))
        return "(void *)cs_abstract_called";
    need_method(m);
    return xprintf("(void *)%s", m->cname);
}

/* a struct's method called through its box */
static char *box_thunk(Decl *d, Member *m)
{
    char *name = xprintf("%s_bx", m->cname);
    Buf params = {0}, args = {0};
    int i;
    need_method(m);
    member_sig(m);
    buf_puts(&params, "void *o");
    for (i = 0; i < m->params.n; i++) {
        Param *p = m->params.v[i];
        int byref = p->mod == KW_ref || p->mod == KW_out;
        buf_printf(&params, ", %s%s a%d", ctype(p->ty), byref ? " *" : "", i);
        buf_printf(&args, ", a%d", i);
    }
    buf_printf(&o_protos, "static %s %s(%s);\n", ctype(m->ty), name, params.s);
    buf_printf(&o_funcs, "static %s %s(%s)\n{\n    %s%s(&((%s_boxt *)o)->v%s);\n}\n\n", ctype(m->ty), name, params.s,
               m->ty == t_void ? "" : "return ", m->cname, d->cname, args.s ? args.s : "");
    return name;
}

static void write_itabs(Decl *d, int boxed, const char *prefix)
{
    int i, k;
    Buf ifs = {0};
    for (i = 0; i < d->ifaces.n; i++) {
        Decl *it = ((Type *)d->ifaces.v[i])->d;
        decl_header(it);
        need_desc(it);
        buf_printf(&o_desc, "static void *const %s_it%d[] = {", prefix, i);
        for (k = 0; k < it->imethods.n; k++) {
            Member *im = it->imethods.v[k];
            Member *impl = find_impl(d, im);
            if (!impl) {
                error_at(d->line, "%s does not implement %s.%s from %s", d->name, it->name,
                         im->prop ? im->prop->name : im->name, it->fullname);
                buf_puts(&o_desc, "0, ");
                continue;
            }
            if (boxed)
                buf_printf(&o_desc, "(void *)%s, ", box_thunk(d, impl));
            else
                buf_printf(&o_desc, "%s, ", slot_value(impl));
        }
        buf_puts(&o_desc, "0};\n");
        buf_printf(&ifs, "{%s, %s_it%d}, ", desc_ref(it), prefix, i);
    }
    if (d->ifaces.n)
        buf_printf(&o_desc, "static const cs_ifent %s_ifs[] = {%s};\n", prefix, ifs.s);
}

static void emit_desc(Decl *d)
{
    int i, n;
    if (d->kind == DK_INTERFACE) {
        buf_printf(&o_types, "struct %s_desc { cs_type t; };\nextern struct %s_desc %s_type;\n", d->cname, d->cname,
                   d->cname);
        buf_printf(&o_desc, "struct %s_desc %s_type = {{0, %s, 0, CS_IFACE, 0, 0}};\n", d->cname, d->cname,
                   cstr_lit(d->fullname));
        return;
    }
    n = d->vslots.n;
    buf_printf(&o_types, "struct %s_desc { cs_type t; void *s[%d]; };\nextern struct %s_desc %s_type;\n", d->cname,
               n ? n : 1, d->cname, d->cname);
    write_itabs(d, 0, d->cname);
    {
        Buf slots = {0};
        for (i = 0; i < n; i++)
            buf_printf(&slots, "%s, ", slot_value(d->vslots.v[i]));
        if (!n)
            buf_puts(&slots, "0");
        buf_printf(&o_desc, "struct %s_desc %s_type = {{%s, %s, %s, %s, %d, %s}, {%s}};\n", d->cname, d->cname,
                   d->base ? desc_ref(d->base->d) : "0", cstr_lit(d->fullname),
                   d == g_prog->object ? "sizeof(cs_object)" : d == g_prog->string ? "sizeof(cs_string)" :
                   xprintf("sizeof(%s)", d->cname),
                   d->is_exception ? "CS_EXC" : "0", d->ifaces.n, d->ifaces.n ? xprintf("%s_ifs", d->cname) : "0",
                   slots.s);
    }
}

static void emit_box(Type *t)
{
    Decl *d = t->d;
    char *c = d->cname, *vt = ctype(t);
    Decl *obj = g_prog->object;
    int i, n = obj->vslots.n;
    Buf slots = {0};
    buf_printf(&o_boxt, "typedef struct { const cs_type *t; %s v; } %s_boxt;\n", vt, c);
    buf_printf(&o_types, "struct %s_boxdesc { cs_type t; void *s[%d]; };\nextern struct %s_boxdesc %s_box_type;\n", c,
               n ? n : 1, c, c);
    buf_printf(&o_protos, "static cs_object *%s_box(%s v);\nstatic cs_object *%s_box_tmp(%s v);\n"
                          "static %s %s_unbox(cs_object *o);\nstatic const cs_type *%s_box_desc(void);\n",
               c, vt, c, vt, vt, c, c);
    buf_printf(&o_funcs,
               "static cs_object *%s_box(%s v)\n{\n    %s_boxt *b = (%s_boxt *)cs_alloc(sizeof(%s_boxt));\n"
               "    b->t = &%s_box_type.t;\n    b->v = v;\n    return (cs_object *)b;\n}\n\n",
               c, vt, c, c, c, c);
    buf_printf(&o_funcs,
               "static cs_object *%s_box_tmp(%s v)\n{\n    %s_boxt *b = (%s_boxt *)cs_tmp_alloc(sizeof(%s_boxt));\n"
               "    b->t = &%s_box_type.t;\n    b->v = v;\n    return (cs_object *)b;\n}\n\n",
               c, vt, c, c, c, c);
    buf_printf(&o_funcs,
               "static %s %s_unbox(cs_object *o)\n{\n    if (!o || o->t != &%s_box_type.t)\n"
               "        cs_fail_cast(o, \"%s\");\n    return ((%s_boxt *)o)->v;\n}\n\n",
               vt, c, c, d->fullname, c);
    buf_printf(&o_funcs, "static const cs_type *%s_box_desc(void)\n{\n    return &%s_box_type.t;\n}\n\n", c, c);
    /* Object's slots: the struct's overrides, or for an enum its name */
    for (i = 0; i < n; i++) {
        Member *om = obj->vslots.v[i];
        Member *ov = NULL;
        int k;
        if (d->kind == DK_STRUCT)
            for (k = 0; k < d->members.n; k++) {
                Member *m = d->members.v[k];
                if (m->kind == MK_METHOD && m->overrides == om)
                    ov = m;
            }
        if (ov)
            buf_printf(&slots, "(void *)%s, ", box_thunk(d, ov));
        else if (d->kind == DK_ENUM && !strcmp(om->name, "ToString")) {
            char *nf = enum_names_fn(d);
            buf_printf(&o_protos, "static cs_string *%s_box_tostring(cs_object *o);\n", c);
            buf_printf(&o_funcs,
                       "static cs_string *%s_box_tostring(cs_object *o)\n{\n    return cs_str_from_c(%s((int)((%s_boxt *)o)->v));\n}\n\n",
                       c, nf, c);
            buf_printf(&slots, "(void *)%s_box_tostring, ", c);
        } else if (!strcmp(om->name, "Equals"))
            buf_puts(&slots, "(void *)cs_box_equals, ");
        else if (!strcmp(om->name, "GetHashCode"))
            buf_puts(&slots, "(void *)cs_box_hash, ");
        else
            buf_printf(&slots, "%s, ", slot_value(om));
    }
    if (d->kind == DK_STRUCT)
        write_itabs(d, 1, xprintf("%s_box", c));
    buf_printf(&o_desc, "struct %s_boxdesc %s_box_type = {{%s, %s, sizeof(%s_boxt), CS_BOX, %d, %s}, {%s}};\n", c, c,
               desc_ref(obj), cstr_lit(d->fullname), c, d->kind == DK_STRUCT ? d->ifaces.n : 0,
               d->kind == DK_STRUCT && d->ifaces.n ? xprintf("%s_box_ifs", c) : "0", n ? slots.s : "0");
}

/* ---- struct definitions ------------------------------------------------------------------- */

static int skip_struct(Decl *d)
{
    if (d->kind != DK_CLASS && d->kind != DK_STRUCT)
        return 1;
    if (d->builtin == BI_OBJECT || d->builtin == BI_STRING || (d->builtin >= BI_BOOL && d->builtin <= BI_DOUBLE))
        return 1;
    if (d->state < 2 || !d->cname || is_open(d))
        return 1;
    return 0;
}

static void struct_def(Decl *d, int depth)
{
    int i;
    if (d->sdone || skip_struct(d))
        return;
    if (depth > 200) {
        error_at(d->line, "the struct %s contains itself", d->name);
        return;
    }
    d->sdone = 1;
    for (i = 0; i < d->fields.n; i++) {
        Member *m = d->fields.v[i];
        if (m->ty && m->ty->k == TY_STRUCT) {
            decl_header(m->ty->d);
            struct_def(m->ty->d, depth + 1);
        }
    }
    buf_printf(&o_structs, "struct %s {\n", d->cname);
    if (d->kind == DK_CLASS)
        buf_puts(&o_structs, "    const cs_type *t;\n");
    for (i = 0; i < d->fields.n; i++) {
        Member *m = d->fields.v[i];
        buf_printf(&o_structs, "    %s %s;\n", ctype(m->ty), m->cname);
    }
    if (d->kind == DK_STRUCT && !d->fields.n)
        buf_puts(&o_structs, "    int cs_empty;\n");
    buf_puts(&o_structs, "};\n");
}

/* ---- the exceptions the run time raises ---------------------------------------------------- */
static Member *string_ctor(Decl *d)
{
    int i;
    decl_header(d);
    for (i = 0; i < d->members.n; i++) {
        Member *m = d->members.v[i];
        if (m->kind == MK_CTOR) {
            member_sig(m);
            if (m->params.n == 1 && is_string(((Param *)m->params.v[0])->ty))
                return m;
        }
    }
    return NULL;
}

static void emit_mkexc(void)
{
    static const char *kinds[] = {
        "System.Exception", "System.IndexOutOfRangeException", "System.NullReferenceException",
        "System.InvalidCastException", "System.DivideByZeroException", "System.OutOfMemoryException",
        "System.ArgumentException", "System.ArgumentOutOfRangeException", "System.InvalidOperationException",
        "System.KeyNotFoundException", "System.FormatException", "System.OverflowException",
        "System.NotSupportedException", "System.ArgumentNullException", NULL
    };
    int i;
    Buf b = {0};
    buf_puts(&b, "static cs_object *cs__mkexc(int kind, cs_string *msg)\n{\n");
    if (g_opts.exceptions) {
        buf_puts(&b, "    switch (kind) {\n");
        for (i = 0; kinds[i]; i++) {
            const char *dot = strrchr(kinds[i], '.');
            Type *t = lookup_in_ns("System", dot + 1, NULL, 0);
            Member *c;
            if (!t)
                t = lookup_in_ns("System.Collections.Generic", dot + 1, NULL, 0);
            if (!t || !t->d)
                continue;
            c = string_ctor(t->d);
            if (!c)
                continue;
            need_method(c);
            buf_printf(&b, "    case %d: return (cs_object *)%s(msg);\n", i, ctor_new_name(c));
        }
        buf_puts(&b, "    }\n");
    }
    buf_puts(&b, "    (void)kind;\n    (void)msg;\n    return 0;\n}\n\n");
    buf_puts(&o_funcs, b.s);
}

/* ---- the program ------------------------------------------------------------------------- */
static Member *find_main(void)
{
    int i, k;
    Member *found = NULL;
    for (i = 0; i < g_alldecls.n; i++) {
        Decl *d = g_alldecls.v[i];
        if (d->lib || is_generic_def(d) || d->generic)
            continue;
        for (k = 0; k < d->members.n; k++) {
            Member *m = d->members.v[k];
            if (m->kind == MK_METHOD && !strcmp(m->name, "Main") && (m->mods & M_STATIC)) {
                if (found) {
                    error_at(m->line, "there are two Main methods");
                    note_at(found->line, "the other Main");
                    continue;
                }
                found = m;
            }
        }
    }
    return found;
}

static void drain(void)
{
    static int mi, di, bi, si;
    int progress = 1;
    while (progress) {
        progress = 0;
        while (mi < q_methods.n) {
            emit_method(q_methods.v[mi++]);
            progress = 1;
        }
        while (si < q_sinit.n) {
            emit_sinit(q_sinit.v[si++]);
            progress = 1;
        }
        while (di < q_desc.n) {
            emit_desc(q_desc.v[di++]);
            progress = 1;
        }
        while (bi < q_box.n) {
            emit_box(q_box.v[bi++]);
            progress = 1;
        }
    }
}

static int by_id(const void *a, const void *b)
{
    const Decl *x = *(Decl *const *)a, *y = *(Decl *const *)b;
    if (x->lib != y->lib)
        return x->lib ? -1 : 1;
    return x->id - y->id;
}

static void hints_out(FILE *out)
{
    int i;
    if (g_title)
        fprintf(out, "#title %s\n", cstr_lit(g_title));
    if (g_romversion)
        fprintf(out, "#version %s\n", g_romversion);      /* bare, as v32cc reads it */
    for (i = 0; i < g_hints.n; i++) {
        Hint *h = g_hints.v[i];
        if (h->kind == 'm') {       /* v32cc reads the map and puts it in ROM */
            fprintf(out, "#tilemap CSH_%s %s", h->name, cstr_lit(h->path));
            if (h->layer)
                fprintf(out, " %s", cstr_lit(h->layer));
            fputc('\n', out);
            continue;
        }
        fprintf(out, "#%s CSH_%s %s\n", h->kind == 't' ? "texture" : h->kind == 's' ? "sound" : "tone", h->name,
                cstr_lit(h->path ? h->path : h->file));
    }
}

void emit_program(Program *p, FILE *out)
{
    Member *main_m;
    int i;
    (void)p;
    need_desc(g_prog->object);
    need_desc(g_prog->string);
    main_m = find_main();
    if (!main_m) {
        error_at(0, "the program has no static Main method");
        return;
    }
    /* every user method is translated, so errors anywhere are reported */
    for (i = 0; i < g_alldecls.n; i++) {
        Decl *d = g_alldecls.v[i];
        int k;
        if (d->lib || is_open(d))
            continue;
        decl_header(d);
        sema_finish_layout(d);
        need_decl(d);
        if (d->kind == DK_CLASS && !(d->mods & M_ABSTRACT) && !d->is_static)
            need_desc(d);
        for (k = 0; k < d->members.n; k++) {
            Member *m = d->members.v[k];
            if (m->kind == MK_METHOD || m->kind == MK_CTOR || m->kind == MK_OPERATOR || m->kind == MK_CONVERSION)
                need_method(m);
            else if (m->kind == MK_PROP || m->kind == MK_INDEXER) {
                need_method(m->get);
                need_method(m->set);
            } else if (m->kind == MK_FIELD && (m->mods & M_CONST)) {
                X cv;
                const_value(m, &cv);
            }
        }
    }
    need_method(main_m);
    drain();
    emit_mkexc();
    drain();
    /* static initializers in declaration order, the library's first */
    {
        Decl **v = xcalloc(q_sinit.n + 1, sizeof *v);
        char *state = xcalloc(q_sinit.n + 1, 1);
        Vec order = {0};
        int k;
        for (i = 0; i < q_sinit.n; i++)
            v[i] = q_sinit.v[i];
        qsort(v, q_sinit.n, sizeof *v, by_id);
        for (i = 0; i < q_sinit.n; i++)
            for (k = 0; k < q_sinit.n; k++)
                if (q_sinit.v[k] == v[i])
                    sinit_visit(k, state, &order);
        for (i = 0; i < order.n; i++)
            v[i] = order.v[i];
        buf_puts(&o_main, "int main(void)\n{\n    cs_init();\n");
        for (i = 0; i < q_sinit.n; i++)
            buf_printf(&o_main, "    %s_sinit();\n", v[i]->cname);
        member_sig(main_m);
        if (main_m->params.n == 1)
            buf_printf(&o_main, "    %s(cs_newarr(0, sizeof(cs_string *)));\n", main_m->cname);
        else if (main_m->params.n)
            error_at(main_m->line, "Main takes no parameters or string[] args");
        else
            buf_printf(&o_main, "    %s();\n", main_m->cname);
        buf_puts(&o_main, "    cs_end();\n    return 0;\n}\n");
    }
    if (g_errors)
        return;
    /* the types */
    for (i = 0; i < g_alldecls.n; i++) {
        Decl *d = g_alldecls.v[i];
        if (!skip_struct(d))
            buf_printf(&o_types, "typedef struct %s %s;\n", d->cname, d->cname);
    }
    for (i = 0; i < g_alldecls.n; i++)
        struct_def(g_alldecls.v[i], 0);

    fprintf(out, "/* Generated by v32cs %s from %s. */\n", V32CS_VERSION, g_opts.src_name ? g_opts.src_name : "");
    hints_out(out);
    fprintf(out, "#define CS_ALLOC_%s 1\n", g_opts.alloc == ALLOC_GC ? "GC" : g_opts.alloc == ALLOC_ARENA ? "ARENA" : "MALLOC");
    if (g_opts.exceptions)
        fprintf(out, "#define CS_EXCEPTIONS 1\n");
    if (g_opts.heap_words)
        fprintf(out, "#define CS_HEAP_WORDS %d\n", g_opts.heap_words);
    if (g_opts.gc_threshold)
        fprintf(out, "#define CS_GC_THRESHOLD %d\n", g_opts.gc_threshold);
    fprintf(out, "#define CS_KBD_PORT %d\n", g_opts.kbd_port);
    if (g_prog->uses_tones || 0)
        fprintf(out, "#define CS_USE_SYNTH 1\n");
    {
        int k, tones = 0;
        for (k = 0; k < g_hints.n; k++)
            if (((Hint *)g_hints.v[k])->kind == 'n')
                tones = 1;
        if (tones)
            fprintf(out, "#define CS_USE_SYNTH 1\n");
    }
    if (g_uses_card) {
        const char *id = g_saveid ? g_saveid : g_title;
        char *base = NULL;
        if (!id && g_opts.src_name) {
            char *dot;
            base = xstrdup(g_opts.src_name);
            dot = strrchr(base, '.');
            if (dot)
                *dot = 0;
            id = base;
        }
        fprintf(out, "#define CS_USE_CARD 1\n#define CS_SAVEID %s\n", cstr_lit(id ? id : "V32CS"));
    }
    fprintf(out, "#include \"csrt.h\"\n\n");
    fprintf(out, "/* types */\n%s\n", o_types.s ? o_types.s : "");
    fprintf(out, "%s\n", o_structs.s ? o_structs.s : "");
    fprintf(out, "%s\n", o_iters.s ? o_iters.s : "");
    if (o_boxt.s)
        fprintf(out, "%s\n", o_boxt.s);
    fprintf(out, "/* data */\n%s\n", o_data.s ? o_data.s : "");
    if (g_opts.alloc == ALLOC_GC)
        fprintf(out, "void *const cs_gc_roots[] = {\n%s    0, 0\n};\n\n", o_roots.s ? o_roots.s : "");
    fprintf(out, "/* functions */\n%s\n", o_protos.s ? o_protos.s : "");
    fprintf(out, "/* type descriptors */\n%s\n", o_desc.s ? o_desc.s : "");
    fprintf(out, "%s", o_funcs.s ? o_funcs.s : "");
    fprintf(out, "%s\n", o_main.s);
    fprintf(out, "#include \"csrt.c\"\n");
}
