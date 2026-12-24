/* lex.c -- C# tokens, the preprocessor (#define, #if ... #endif, #region, #pragma) and the
 * cartridge hints (#title, #version, #saveid, #texture, #sound, #tone,
 * #tilemap). */
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "v32cs.h"

const char *kw_names[] = {
#define KWSTR(n) #n,
    KEYWORDS(KWSTR)
#undef KWSTR
};

char *g_title, *g_romversion, *g_saveid;
Vec g_hints;
Vec g_defines;

typedef struct {
    const char *src, *p;
    int line;                   /* with the file's index */
    TokList *out;
    int is_lib;
    int hole;                   /* lexing an interpolation hole: no directives */
} Lexer;

static void push(TokList *l, Token *t)
{
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 1024;
        l->t = xrealloc(l->t, l->cap * sizeof(Token));
    }
    l->t[l->n++] = *t;
}

static int find_kw(const char *s, int n)
{
    int i;
    for (i = 0; i < KW_COUNT; i++)
        if ((int)strlen(kw_names[i]) == n && !strncmp(kw_names[i], s, n))
            return i;
    return -1;
}

static int is_defined(const char *s, int n)
{
    int i;
    if (n == 4 && !strncmp(s, "true", 4))
        return 1;
    if (n == 5 && !strncmp(s, "false", 5))
        return 0;
    for (i = 0; i < g_defines.n; i++)
        if ((int)strlen(g_defines.v[i]) == n && !strncmp(g_defines.v[i], s, n))
            return 1;
    return 0;
}

/* #if expressions: names, true, false, !, ==, !=, &&, ||, ( ) */
static const char *pp_p;
static int pp_or(void);
static void pp_ws(void)
{
    while (*pp_p == ' ' || *pp_p == '\t')
        pp_p++;
}
static int pp_prim(void)
{
    int v;
    pp_ws();
    if (*pp_p == '!') {
        pp_p++;
        return !pp_prim();
    }
    if (*pp_p == '(') {
        pp_p++;
        v = pp_or();
        pp_ws();
        if (*pp_p == ')')
            pp_p++;
        return v;
    }
    if (isalpha((unsigned char)*pp_p) || *pp_p == '_') {
        const char *s = pp_p;
        while (isalnum((unsigned char)*pp_p) || *pp_p == '_')
            pp_p++;
        return is_defined(s, (int)(pp_p - s));
    }
    return 0;
}
static int pp_eq(void)
{
    int v = pp_prim();
    for (;;) {
        pp_ws();
        if (pp_p[0] == '=' && pp_p[1] == '=') {
            pp_p += 2;
            v = v == pp_prim();
        } else if (pp_p[0] == '!' && pp_p[1] == '=') {
            pp_p += 2;
            v = v != pp_prim();
        } else
            return v;
    }
}
static int pp_and(void)
{
    int v = pp_eq();
    for (;;) {
        pp_ws();
        if (pp_p[0] == '&' && pp_p[1] == '&') {
            pp_p += 2;
            v = pp_eq() && v;
        } else
            return v;
    }
}
static int pp_or(void)
{
    int v = pp_and();
    for (;;) {
        pp_ws();
        if (pp_p[0] == '|' && pp_p[1] == '|') {
            pp_p += 2;
            v = pp_and() || v;
        } else
            return v;
    }
}

/* one UTF-8 code point */
static int utf8(const char **pp)
{
    const unsigned char *p = (const unsigned char *)*pp;
    int c = *p++, n = 0;
    if (c >= 0xF0) { c &= 7; n = 3; }
    else if (c >= 0xE0) { c &= 15; n = 2; }
    else if (c >= 0xC0) { c &= 31; n = 1; }
    while (n-- > 0 && (*p & 0xC0) == 0x80)
        c = (c << 6) | (*p++ & 63);
    *pp = (const char *)p;
    return c;
}

typedef struct {
    int *v;
    int n, cap;
} IBuf;
static void ib_put(IBuf *b, int c)
{
    if (b->n + 2 > b->cap) {
        b->cap = b->cap ? b->cap * 2 : 32;
        b->v = xrealloc(b->v, b->cap * sizeof(int));
    }
    b->v[b->n++] = c;
    b->v[b->n] = 0;
}

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* an escape after the backslash */
static int escape(Lexer *L)
{
    int c = *L->p++, v, k, n;
    switch (c) {
    case 'n': return '\n';
    case 't': return '\t';
    case 'r': return '\r';
    case '0': return 0;
    case 'a': return 7;
    case 'b': return 8;
    case 'f': return 12;
    case 'v': return 11;
    case 'e': return 27;
    case '\\': case '\'': case '"': return c;
    case 'u': case 'U': case 'x':
        n = c == 'u' ? 4 : c == 'U' ? 8 : 4;
        v = 0;
        for (k = 0; k < n && hexval(*L->p) >= 0; k++)
            v = v * 16 + hexval(*L->p++);
        if (k == 0)
            error_at(L->line, "a \\%c escape needs hexadecimal digits", c);
        return v;
    default:
        error_at(L->line, "unknown escape \\%c", c);
        return c;
    }
}

static void directive(Lexer *L, Vec *conds, int *skipping);

static void hint(Lexer *L, const char *kind, const char *rest)
{
    const char *p = rest;
    char *name = NULL, *file;
    const char *q;
    Hint *h;
    while (*p == ' ' || *p == '\t')
        p++;
    if (!strcmp(kind, "title") || !strcmp(kind, "version") || !strcmp(kind, "saveid")) {
        if (*p != '"' || !(q = strchr(p + 1, '"'))) {
            error_at(L->line, "#%s takes a quoted string: #%s \"...\"", kind, kind);
            return;
        }
        file = xstrndup(p + 1, (int)(q - p - 1));
        if (kind[0] == 't')
            g_title = file;
        else if (kind[0] == 's') {
            g_saveid = file;
            if (strlen(file) > 20)
                warn_at(L->line, "#saveid: only the first 20 characters tell games apart");
        } else
            g_romversion = file;
        return;
    }
    if (isalpha((unsigned char)*p) || *p == '_') {
        q = p;
        while (isalnum((unsigned char)*q) || *q == '_')
            q++;
        name = xstrndup(p, (int)(q - p));
        p = q;
        while (*p == ' ' || *p == '\t')
            p++;
    }
    if (!name || *p != '"' || !(q = strchr(p + 1, '"'))) {
        error_at(L->line, "#%s takes a name and a quoted file: #%s NAME \"file\"", kind, kind);
        return;
    }
    file = xstrndup(p + 1, (int)(q - p - 1));
    h = xcalloc(1, sizeof *h);
    h->kind = !strcmp(kind, "texture") ? 't' : !strcmp(kind, "sound") ? 's' : !strcmp(kind, "tone") ? 'n' : 'm';
    if (h->kind == 'm') {       /* then an optional layer name in quotes */
        p = q + 1;
        while (*p == ' ' || *p == '\t' || *p == '\r')
            p++;
        if (*p == '"' && (q = strchr(p + 1, '"'))) {
            h->layer = xstrndup(p + 1, (int)(q - p - 1));
            p = q + 1;
            while (*p == ' ' || *p == '\t' || *p == '\r')
                p++;
        }
        if (*p && !(p[0] == '/' && p[1] == '/'))
            error_at(L->line, "#tilemap takes a name, a quoted file and a quoted layer: #tilemap NAME \"level.tmx\" [\"Layer\"]");
    }
    h->name = name;
    h->file = file;
    h->line = L->line;
    vec_push(&g_hints, h);
}

static void directive(Lexer *L, Vec *conds, int *skipping)
{
    /* conds: per open #if: 0 taking, 1 skipping (not yet taken), 2 skipping (already taken),
       plus 4 when the whole #if is inside a skipped part */
    const char *p = L->p, *e;
    char word[32];
    char *rest;
    int n = 0, top;
    while (*p == ' ' || *p == '\t')
        p++;
    while (isalpha((unsigned char)*p) && n < 31)
        word[n++] = *p++;
    word[n] = 0;
    e = p;
    while (*e && *e != '\n')
        e++;
    rest = xstrndup(p, (int)(e - p));
    /* a // comment ends the line */
    {
        char *c = strstr(rest, "//");
        if (c && strncmp(word, "title", 5) && strncmp(word, "texture", 7) && strncmp(word, "sound", 5) &&
            strncmp(word, "tone", 4) && strncmp(word, "tilemap", 7) && strncmp(word, "version", 7) && strncmp(word, "saveid", 6))
            *c = 0;
    }
    L->p = e;
    top = conds->n ? (int)(intptr_t)conds->v[conds->n - 1] : 0;
    if (!strcmp(word, "if")) {
        int v;
        if (*skipping)
            vec_push(conds, (void *)(intptr_t)(4 | 2));
        else {
            pp_p = rest;
            v = pp_or();
            vec_push(conds, (void *)(intptr_t)(v ? 0 : 1));
        }
    } else if (!strcmp(word, "elif")) {
        if (!conds->n)
            error_at(L->line, "#elif without #if");
        else if (!(top & 4)) {
            if (top == 1) {
                pp_p = rest;
                conds->v[conds->n - 1] = (void *)(intptr_t)(pp_or() ? 0 : 1);
            } else
                conds->v[conds->n - 1] = (void *)(intptr_t)2;
        }
    } else if (!strcmp(word, "else")) {
        if (!conds->n)
            error_at(L->line, "#else without #if");
        else if (!(top & 4))
            conds->v[conds->n - 1] = (void *)(intptr_t)(top == 1 ? 0 : 2);
    } else if (!strcmp(word, "endif")) {
        if (!conds->n)
            error_at(L->line, "#endif without #if");
        else
            conds->n--;
    } else if (*skipping) {
        /* nothing else counts in a skipped part */
    } else if (!strcmp(word, "define") || !strcmp(word, "undef")) {
        char *s = rest, *t;
        int i;
        while (*s == ' ' || *s == '\t')
            s++;
        t = s;
        while (isalnum((unsigned char)*t) || *t == '_')
            t++;
        *t = 0;
        if (!*s)
            error_at(L->line, "#%s needs a name", word);
        else if (word[0] == 'd')
            vec_push(&g_defines, xstrdup(s));
        else
            for (i = 0; i < g_defines.n; i++)
                if (!strcmp(g_defines.v[i], s))
                    g_defines.v[i] = "";
    } else if (!strcmp(word, "region") || !strcmp(word, "endregion") || !strcmp(word, "pragma") ||
               !strcmp(word, "nullable") || !strcmp(word, "line")) {
        /* nothing to do */
    } else if (!strcmp(word, "error")) {
        error_at(L->line, "#error%s", rest);
    } else if (!strcmp(word, "warning")) {
        warn_at(L->line, "#warning%s", rest);
    } else if (!strcmp(word, "title") || !strcmp(word, "version") || !strcmp(word, "saveid") || !strcmp(word, "texture") ||
               !strcmp(word, "sound") || !strcmp(word, "tone") || !strcmp(word, "tilemap")) {
        hint(L, word, rest);
    } else
        error_at(L->line, "unknown directive #%s", word);
    free(rest);
    {
        int i, s = 0;
        for (i = 0; i < conds->n; i++)
            if ((int)(intptr_t)conds->v[i] != 0)
                s = 1;
        *skipping = s;
    }
}

/* an interpolated string's body, after the opening quote; verbatim: $@"..." */
static void interp(Lexer *L, Token *t, int verbatim)
{
    IBuf text = {0};
    IPart *part;
    for (;;) {
        int c = (unsigned char)*L->p;
        if (!c || (!verbatim && c == '\n')) {
            error_at(L->line, "unterminated interpolated string");
            break;
        }
        if (c == '"') {
            if (verbatim && L->p[1] == '"') {
                L->p += 2;
                ib_put(&text, '"');
                continue;
            }
            L->p++;
            break;
        }
        if (c == '{' && L->p[1] == '{') {
            L->p += 2;
            ib_put(&text, '{');
            continue;
        }
        if (c == '}' && L->p[1] == '}') {
            L->p += 2;
            ib_put(&text, '}');
            continue;
        }
        if (c == '{') {
            /* a hole: up to the matching }, with ,align and :format at depth 0 */
            const char *s = ++L->p, *colon = NULL, *comma = NULL;
            int depth = 0, q = 0;
            if (text.n) {
                part = xcalloc(1, sizeof *part);
                part->text = text.v;
                part->len = text.n;
                vec_push(&t->parts, part);
                memset(&text, 0, sizeof text);
            }
            while (*L->p) {
                c = *L->p;
                if (q) {
                    if (c == '\\' && L->p[1])
                        L->p++;
                    else if (c == q)
                        q = 0;
                } else if (c == '"' || c == '\'')
                    q = c;
                else if (c == '(' || c == '[' || c == '{')
                    depth++;
                else if (c == ')' || c == ']')
                    depth--;
                else if (c == '}') {
                    if (depth == 0)
                        break;
                    depth--;
                } else if (depth == 0 && c == ':' && !colon && L->p[1] != ':')
                    colon = L->p;
                else if (depth == 0 && c == ',' && !colon && !comma)
                    comma = L->p;
                else if (c == '\n')
                    L->line++;
                L->p++;
            }
            if (*L->p != '}') {
                error_at(L->line, "unterminated hole in an interpolated string");
                return;
            }
            part = xcalloc(1, sizeof *part);
            part->line = L->line;
            {
                const char *hend = comma ? comma : colon ? colon : L->p;
                part->hole = xstrndup(s, (int)(hend - s));
                if (comma)
                    part->align = xstrndup(comma + 1, (int)((colon ? colon : L->p) - comma - 1));
                if (colon)
                    part->format = xstrndup(colon + 1, (int)(L->p - colon - 1));
            }
            vec_push(&t->parts, part);
            L->p++;
            continue;
        }
        if (!verbatim && c == '\\') {
            L->p++;
            ib_put(&text, escape(L));
            continue;
        }
        if (c == '\n')
            L->line++;
        ib_put(&text, utf8(&L->p));
    }
    if (text.n || !t->parts.n) {
        part = xcalloc(1, sizeof *part);
        part->text = text.v ? text.v : xcalloc(1, sizeof(int));
        part->len = text.n;
        vec_push(&t->parts, part);
    }
}

static void lex(Lexer *L)
{
    Vec conds = {0};
    int skipping = 0, bol = 1;
    while (*L->p) {
        Token t;
        int c = (unsigned char)*L->p;
        const char *s;
        if (c == '\n') {
            L->line++;
            L->p++;
            bol = 1;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
            L->p++;
            continue;
        }
        if (c == 0xEF && (unsigned char)L->p[1] == 0xBB && (unsigned char)L->p[2] == 0xBF) {
            L->p += 3;
            continue;
        }
        if (c == '#' && bol && !L->hole) {
            L->p++;
            directive(L, &conds, &skipping);
            continue;
        }
        if (skipping) {
            while (*L->p && *L->p != '\n')
                L->p++;
            continue;
        }
        bol = 0;
        if (c == '/' && L->p[1] == '/') {
            while (*L->p && *L->p != '\n')
                L->p++;
            continue;
        }
        if (c == '/' && L->p[1] == '*') {
            L->p += 2;
            while (*L->p && !(L->p[0] == '*' && L->p[1] == '/')) {
                if (*L->p == '\n')
                    L->line++;
                L->p++;
            }
            if (!*L->p)
                error_at(L->line, "unterminated comment");
            else
                L->p += 2;
            continue;
        }
        memset(&t, 0, sizeof t);
        t.line = L->line;
        t.pos = (int)(L->p - L->src);
        s = L->p;
        if (isalpha(c) || c == '_' || (c == '@' && (isalpha((unsigned char)L->p[1]) || L->p[1] == '_'))) {
            if (c == '@') {
                t.at_id = 1;
                s = ++L->p;
            }
            while (isalnum((unsigned char)*L->p) || *L->p == '_')
                L->p++;
            if (!t.at_id && L->p - s == 6 && !strncmp(s, "global", 6) && L->p[0] == ':' && L->p[1] == ':') {
                L->p += 2;      /* global::System.X is System.X */
                continue;
            }
            t.kw = t.at_id ? -1 : find_kw(s, (int)(L->p - s));
            t.kind = t.kw >= 0 ? TK_KW : TK_ID;
            t.text = xstrndup(s, (int)(L->p - s));
        } else if (c >= 0x80) {
            error_at(L->line, "only ASCII letters, digits and _ make names in v32cs");
            utf8(&L->p);
            continue;
        } else if (isdigit(c) || (c == '.' && isdigit((unsigned char)L->p[1]))) {
            Buf b = {0};
            int isfloat = 0, base = 10;
            if (c == '0' && (L->p[1] == 'x' || L->p[1] == 'X')) {
                base = 16;
                L->p += 2;
            } else if (c == '0' && (L->p[1] == 'b' || L->p[1] == 'B')) {
                base = 2;
                L->p += 2;
            }
            for (;;) {
                int d = *L->p;
                if (d == '_') {
                    L->p++;
                    continue;
                }
                if (base == 16 ? isxdigit(d) : base == 2 ? (d == '0' || d == '1') : isdigit(d))
                    buf_putc(&b, d);
                else if (base == 10 && d == '.' && isdigit((unsigned char)L->p[1]) && !isfloat) {
                    isfloat = 1;
                    buf_putc(&b, d);
                } else if (base == 10 && (d == 'e' || d == 'E') &&
                           (isdigit((unsigned char)L->p[1]) ||
                            ((L->p[1] == '+' || L->p[1] == '-') && isdigit((unsigned char)L->p[2])))) {
                    isfloat = 1;
                    buf_putc(&b, d);
                    L->p++;
                    buf_putc(&b, *L->p);
                } else
                    break;
                L->p++;
            }
            t.text = b.s ? b.s : xstrdup("0");
            if (base == 10 && (*L->p == 'f' || *L->p == 'F' || *L->p == 'd' || *L->p == 'D' || *L->p == 'm' ||
                               *L->p == 'M')) {
                isfloat = 1;
                t.fsuffix = tolower((unsigned char)*L->p++);
            }
            if (isfloat) {
                t.kind = TK_FLOAT;
                t.fval = strtod(t.text, NULL);
            } else {
                int u = 0, l = 0;
                t.kind = TK_INT;
                t.ival = strtoull(t.text, NULL, base);
                while (*L->p == 'u' || *L->p == 'U' || *L->p == 'l' || *L->p == 'L') {
                    if (*L->p == 'u' || *L->p == 'U')
                        u = 1;
                    else
                        l = 1;
                    L->p++;
                }
                t.isuffix = u && l ? 'U' : u ? 'u' : l ? 'l' : 0;
                if (base != 10)
                    t.isuffix |= 0x100;     /* hexadecimal or binary: uint fits before long */
            }
            if (isalpha((unsigned char)*L->p) || *L->p == '_')
                error_at(L->line, "a number cannot be followed by '%c'", *L->p);
        } else if (c == '"' || (c == '@' && L->p[1] == '"')) {
            IBuf b = {0};
            int verbatim = c == '@';
            L->p += verbatim ? 2 : 1;
            t.kind = TK_STR;
            for (;;) {
                int d = (unsigned char)*L->p;
                if (!d || (!verbatim && d == '\n')) {
                    error_at(L->line, "unterminated string");
                    break;
                }
                if (d == '"') {
                    if (verbatim && L->p[1] == '"') {
                        L->p += 2;
                        ib_put(&b, '"');
                        continue;
                    }
                    L->p++;
                    break;
                }
                if (!verbatim && d == '\\') {
                    L->p++;
                    ib_put(&b, escape(L));
                    continue;
                }
                if (d == '\n')
                    L->line++;
                ib_put(&b, utf8(&L->p));
            }
            t.str = b.v ? b.v : xcalloc(1, sizeof(int));
            t.slen = b.n;
        } else if (c == '$' && (L->p[1] == '"' || (L->p[1] == '@' && L->p[2] == '"'))) {
            int verbatim = L->p[1] == '@';
            L->p += verbatim ? 3 : 2;
            t.kind = TK_ISTR;
            interp(L, &t, verbatim);
        } else if (c == '@' && L->p[1] == '$' && L->p[2] == '"') {
            L->p += 3;
            t.kind = TK_ISTR;
            interp(L, &t, 1);
        } else if (c == '\'') {
            IBuf b = {0};
            L->p++;
            if (*L->p == '\\') {
                L->p++;
                ib_put(&b, escape(L));
            } else if (*L->p && *L->p != '\'' && *L->p != '\n')
                ib_put(&b, utf8(&L->p));
            if (*L->p != '\'')
                error_at(L->line, "a character literal holds one character: 'x'");
            else
                L->p++;
            t.kind = TK_CHAR;
            t.ival = b.n ? (unsigned)b.v[0] : 0;
        } else {
            static const struct { const char *s; int op; } ops[] = {
                {"<<=", OP_SHLEQ}, {"?\?=", OP_QQEQ}, {"==", OP_EQ}, {"!=", OP_NE}, {"<=", OP_LE},
                {">=", OP_GE}, {"&&", OP_ANDAND}, {"||", OP_OROR}, {"++", OP_INC}, {"--", OP_DEC},
                {"<<", OP_SHL}, {"+=", OP_ADDEQ}, {"-=", OP_SUBEQ}, {"*=", OP_MULEQ}, {"/=", OP_DIVEQ},
                {"%=", OP_MODEQ}, {"&=", OP_ANDEQ}, {"|=", OP_OREQ}, {"^=", OP_XOREQ}, {"=>", OP_ARROW},
                {"??", OP_QQ}, {"?.", OP_QDOT}, {"::", OP_COLCOL}, {NULL, 0}
            };
            int i;
            t.kind = TK_OP;
            for (i = 0; ops[i].s; i++) {
                int n = (int)strlen(ops[i].s);
                if (!strncmp(L->p, ops[i].s, n)) {
                    /* a?.5 is not ?. */
                    if (ops[i].op == OP_QDOT && isdigit((unsigned char)L->p[2]))
                        continue;
                    t.op = ops[i].op;
                    L->p += n;
                    break;
                }
            }
            if (!ops[i].s) {
                if (!strchr("{}()[];,.:+-*/%&|^!~=<>?", c)) {
                    error_at(L->line, "unexpected character '%c'", c);
                    L->p++;
                    continue;
                }
                t.op = c;
                L->p++;
            }
        }
        t.end = (int)(L->p - L->src);
        push(L->out, &t);
    }
    if (conds.n && !L->hole)
        error_at(L->line, "#if without #endif");
    free(conds.v);
}

void lex_file(const char *src, int file, TokList *out, int is_lib)
{
    Lexer L;
    Token t;
    memset(&L, 0, sizeof L);
    L.src = L.p = src;
    L.line = file * LINE_FILE + 1;
    L.out = out;
    L.is_lib = is_lib;
    lex(&L);
    memset(&t, 0, sizeof t);
    t.kind = TK_EOF;
    t.line = L.line;
    t.pos = t.end = (int)(L.p - src);
    push(out, &t);
}

void lex_string(const char *src, int line, TokList *out)
{
    Lexer L;
    Token t;
    memset(&L, 0, sizeof L);
    L.src = L.p = src;
    L.line = line;
    L.out = out;
    L.hole = 1;
    lex(&L);
    memset(&t, 0, sizeof t);
    t.kind = TK_EOF;
    t.line = L.line;
    t.pos = t.end = (int)(L.p - src);
    push(out, &t);
}
