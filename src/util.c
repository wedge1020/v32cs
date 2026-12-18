/* util.c -- buffers, allocation, files and diagnostics for v32cs. */
#include <stdlib.h>
#include <string.h>
#include "v32cs.h"

const char *g_files[MAX_FILES];
int g_nfiles;
int g_nlib;
int g_errors;
int g_probe, g_probe_errs;
int g_warn_error;
int g_warnings_off;
int g_warn_alloc = 1;

int add_file(const char *path)
{
    if (g_nfiles >= MAX_FILES)
        fatal("too many source files");
    g_files[g_nfiles] = xstrdup(path);
    return g_nfiles++;
}

const char *line_file(int line)
{
    int f = line / LINE_FILE;
    return f >= 0 && f < g_nfiles ? g_files[f] : "<input>";
}

int line_no(int line)
{
    return line % LINE_FILE;
}

void *xcalloc(size_t n, size_t sz)
{
    void *p = calloc(n ? n : 1, sz ? sz : 1);
    if (!p)
        fatal("out of memory");
    return p;
}

void *xrealloc(void *p, size_t sz)
{
    p = realloc(p, sz ? sz : 1);
    if (!p)
        fatal("out of memory");
    return p;
}

char *xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = xcalloc(n, 1);
    memcpy(d, s, n);
    return d;
}

char *xstrndup(const char *s, int n)
{
    char *d = xcalloc(n + 1, 1);
    memcpy(d, s, n);
    return d;
}

char *xprintf(const char *fmt, ...)
{
    va_list ap;
    int n;
    char *s;
    va_start(ap, fmt);
    n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    s = xcalloc(n + 1, 1);
    va_start(ap, fmt);
    vsnprintf(s, n + 1, fmt, ap);
    va_end(ap);
    return s;
}

void buf_putc(Buf *b, int c)
{
    if (b->len + 2 > b->cap) {
        b->cap = b->cap ? b->cap * 2 : 256;
        b->s = xrealloc(b->s, b->cap);
    }
    b->s[b->len++] = (char)c;
    b->s[b->len] = 0;
}

void buf_puts(Buf *b, const char *s)
{
    while (*s)
        buf_putc(b, *s++);
}

void buf_printf(Buf *b, const char *fmt, ...)
{
    va_list ap;
    char *s;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    s = xcalloc(n + 1, 1);
    va_start(ap, fmt);
    vsnprintf(s, n + 1, fmt, ap);
    va_end(ap);
    buf_puts(b, s);
    free(s);
}

void vec_push(Vec *v, void *p)
{
    if (v->n == v->cap) {
        v->cap = v->cap ? v->cap * 2 : 8;
        v->v = xrealloc(v->v, v->cap * sizeof(void *));
    }
    v->v[v->n++] = p;
}

void *vec_last(Vec *v)
{
    return v->n ? v->v[v->n - 1] : NULL;
}

unsigned str_hash(const char *s)
{
    unsigned h = 2166136261u;
    while (*s)
        h = (h ^ (unsigned char)*s++) * 16777619u;
    return h;
}

char *read_file(const char *path, long *len)
{
    FILE *f = fopen(path, "rb");
    long n;
    char *s;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0)
        n = 0;
    s = xcalloc(n + 2, 1);
    if (n && fread(s, 1, n, f) != (size_t)n) {
        fclose(f);
        free(s);
        return NULL;
    }
    fclose(f);
    s[n] = 0;
    if (len)
        *len = n;
    return s;
}

static void where(int line)
{
    if (line > 0)
        fprintf(stderr, "%s:%d: ", line_file(line), line_no(line));
    else
        fprintf(stderr, "v32cs: ");
}

/* the same error at the same place once: an expression can be looked at more than once */
static int seen_before(int line, const char *fmt, va_list ap)
{
    static char *seen[64];
    static int nseen;
    char buf[512];
    int i;
    vsnprintf(buf, sizeof buf, fmt, ap);
    for (i = 0; i < nseen && i < 64; i++)
        if (seen[i] && *(int *)seen[i] == line && !strcmp(seen[i] + sizeof(int), buf))
            return 1;
    {
        char *e = xcalloc(1, sizeof(int) + strlen(buf) + 1);
        *(int *)e = line;
        strcpy(e + sizeof(int), buf);
        free(seen[nseen % 64]);
        seen[nseen % 64] = e;
        nseen++;
    }
    return 0;
}

void error_at(int line, const char *fmt, ...)
{
    va_list ap;
    if (g_probe) {
        g_probe_errs++;
        return;
    }
    va_start(ap, fmt);
    if (line > 0 && seen_before(line, fmt, ap)) {
        va_end(ap);
        return;
    }
    va_end(ap);
    where(line);
    fputs("error: ", stderr);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    if (++g_errors >= 50)
        fatal("too many errors");
}

void warn_at(int line, const char *fmt, ...)
{
    va_list ap;
    if (g_probe)
        return;
    if (g_warnings_off && !g_warn_error)
        return;
    va_start(ap, fmt);
    if (line > 0 && seen_before(line, fmt, ap)) {
        va_end(ap);
        return;
    }
    va_end(ap);
    where(line);
    fputs(g_warn_error ? "error: " : "warning: ", stderr);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    if (g_warn_error)
        g_errors++;
}

void note_at(int line, const char *fmt, ...)
{
    va_list ap;
    where(line);
    fputs("note: ", stderr);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

void fatal(const char *fmt, ...)
{
    va_list ap;
    fprintf(stderr, "v32cs: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    exit(1);
}
