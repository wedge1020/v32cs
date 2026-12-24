/* csrt.c -- the v32cs run-time library.
 *
 * Included at the end of every program v32cs writes (see csrt.h), and compiled with it by
 * v32cc --hosted. The console is v32term's 80x24 text screen, set up the first time the
 * program writes to it; keys come from a v32kbd keyboard on CS_KBD_PORT, with gamepad 0
 * as a fallback and the on-screen keyboard for ReadLine.
 *
 * Memory: --alloc=malloc (CS_ALLOC_MALLOC) takes every object from malloc and frees it
 * only on v32.Delete; --alloc=arena (CS_ALLOC_ARENA) bumps through one block and frees
 * back to an ArenaMark; --alloc=gc (CS_ALLOC_GC) is a conservative mark-and-sweep
 * collector over one block, with the program's statics and the stack as roots. */

#define CS_SYSTEM_STRING (&System_String_type.t)
#define CS_SYSTEM_OBJECT (&System_Object_type.t)

/* the exception object's first fields (System.Exception's _message and _inner) */
typedef struct {
    const cs_type *t;
    cs_string *message;
    cs_object *inner;
} cs_exc_obj;

enum {
    CS_K_EXCEPTION, CS_K_INDEX, CS_K_NULL, CS_K_CAST, CS_K_DIVZERO, CS_K_MEMORY, CS_K_ARGUMENT, CS_K_RANGE,
    CS_K_INVALIDOP, CS_K_KEY, CS_K_FORMAT, CS_K_OVERFLOW, CS_K_NOTSUPPORTED, CS_K_ARGNULL
};

static const char *const cs_kind_names[] = {
    "System.Exception", "System.IndexOutOfRangeException", "System.NullReferenceException",
    "System.InvalidCastException", "System.DivideByZeroException", "System.OutOfMemoryException",
    "System.ArgumentException", "System.ArgumentOutOfRangeException", "System.InvalidOperationException",
    "System.Collections.Generic.KeyNotFoundException", "System.FormatException", "System.OverflowException",
    "System.NotSupportedException", "System.ArgumentNullException"
};

CS_NORETURN static void cs_panic(const char *what, cs_string *msg);
CS_NORETURN static void cs_fail(int kind, const char *msg);

/* ---- frames --------------------------------------------------------------------- */

static int cs_con_used;         /* has the program used the console? */
static void cs_con_init(void);

/* every wait for the next frame: the console's text is shown, and with a #tone file the
   synth advances one frame first, so music keeps time whatever the program waits in */
static void cs_frame(void)
{
    if (cs_con_used)
        v32term_flush();
#ifdef CS_USE_SYNTH
    synth_update();
#endif
    end_frame();
}

void cs_end_frame(void)
{
    cs_frame();
}

void cs_wait_frames(int n)
{
    while (n-- > 0)
        cs_frame();
}

int cs_time_seed(void)
{
    return get_time() ^ (get_date() << 7) ^ get_cycle_counter() ^ (get_frame_counter() << 13);
}

int cs_tick_count(void)
{
    return get_frame_counter() * 50 / 3;
}

/* ---- memory ------------------------------------------------------------------- */

static int *cs_tmp_ring;
static int cs_tmp_pos;

void *cs_tmp_alloc(int words)
{
    int *p;
    if (words > CS_TMP_WORDS / 2)
        return cs_alloc(words);
    if (!cs_tmp_ring)
        cs_tmp_ring = (int *)malloc(CS_TMP_WORDS);
    if (cs_tmp_pos + words > CS_TMP_WORDS)
        cs_tmp_pos = 0;
    p = cs_tmp_ring + cs_tmp_pos;
    cs_tmp_pos += words;
    memset(p, 0, words);
    return p;
}

static int cs_in_tmp(void *p);
/* with the collector: the latest scratch blocks that can hold references, which it reads */
#ifdef CS_ALLOC_GC
#define CS_TMP_SCANS 64
static struct { int *p; int n; } cs_tmp_scans[CS_TMP_SCANS];
static int cs_tmp_scan_at;
static void cs_tmp_scanned(int *p, int n)
{
    if (!cs_in_tmp(p))
        return;
    cs_tmp_scans[cs_tmp_scan_at].p = p;
    cs_tmp_scans[cs_tmp_scan_at].n = n;
    cs_tmp_scan_at = (cs_tmp_scan_at + 1) & (CS_TMP_SCANS - 1);
}
#else
#define cs_tmp_scanned(p, n) ((void)0)
#endif

static int cs_in_tmp(void *p)
{
    return cs_tmp_ring && (int *)p >= cs_tmp_ring && (int *)p < cs_tmp_ring + CS_TMP_WORDS;
}

static void cs_oom(void)
{
    static int again;
    if (again)
        cs_panic("Out of memory", 0);
    again = 1;
    cs_fail(CS_K_MEMORY, "Out of memory.");
    again = 0;
}

/* the words the arena or the collector take: --heap-words, else the largest free block of
   malloc's heap less CS_HEAP_RESERVE words, which stay for the C library (the string builder's
   buffers, files on the memory card) */
#ifndef CS_HEAP_RESERVE
#define CS_HEAP_RESERVE 131072
#endif
#if defined(CS_ALLOC_ARENA) || defined(CS_ALLOC_GC)
static int cs_heap_words;

static int cs_heap_size(int per_word_extra32)
{
#ifdef CS_HEAP_WORDS_SET
    (void)per_word_extra32;
    return CS_HEAP_WORDS;
#else
    int start, end, used, fr, largest, n;
    v32_heap_info(&start, &end, &used, &fr, &largest);
    n = largest - CS_HEAP_RESERVE;
    if (per_word_extra32)
        n = n / 33 * 32;
    if (n < 65536)
        n = 65536;
    return n;
#endif
}
#endif

#if defined(CS_ALLOC_ARENA)
static int *cs_arena;
static int cs_arena_top;

static void cs_heap_init(void)
{
    cs_heap_words = cs_heap_size(0);
    cs_arena = (int *)malloc(cs_heap_words);
    if (!cs_arena)
        cs_panic("The arena does not fit in memory: use a smaller --heap-words", 0);
}

void *cs_alloc(int words)
{
    int *p;
    if (words < 1)
        words = 1;
    if (cs_arena_top + words > cs_heap_words) {
        cs_oom();
        return 0;
    }
    p = cs_arena + cs_arena_top;
    cs_arena_top += words;
    memset(p, 0, words);
    return p;
}

void *cs_alloc_plain(int words) { return cs_alloc(words); }

void cs_delete(cs_object *o)
{
    (void)o;
}

int cs_arena_mark(void)
{
    return cs_arena_top;
}

void cs_arena_release(int mark)
{
    if (mark >= 0 && mark <= cs_arena_top)
        cs_arena_top = mark;
}

void cs_gc_collect(void) { }
int cs_gc_idle(int words) { (void)words; return 0; }
int cs_gc_count(void) { return 0; }

int cs_heap_used(void)
{
    return cs_arena_top;
}

#elif defined(CS_ALLOC_GC)
/* Blocks: a two-word header {size in words including the header, with bit 30 = marked,
 * bit 29 = free and bit 28 = plain (nothing in it is a reference: strings, arrays of numbers,
 * objects with no reference fields); the next free block when free}, then the payload. A
 * bitmap marks the payload starts, so a word counts as a reference only when it points at the
 * start of a block's payload. Plain blocks are marked but never read, so big tables cost the
 * collector nothing. */
#define CS_GC_MARK 0x40000000
#define CS_GC_FREE 0x20000000
#define CS_GC_PLAIN 0x10000000
#define CS_GC_SIZE 0x0FFFFFFF
#ifndef CS_GC_THRESHOLD
#define CS_GC_THRESHOLD (cs_heap_words / 4)
#endif
#define CS_GC_STACK 2048

static int *cs_gc_heap;
static int cs_gc_top;           /* words handed out from the end */
static int cs_gc_free_list = -1;
static int *cs_gc_starts;       /* bitmap of payload starts */
static int cs_gc_since, cs_gc_used;
static int cs_gc_runs;
static int *cs_gc_mstack;
static int cs_gc_overflow;

/* the program's own roots: {address, words} pairs, ended by {0, 0} (written by v32cs) */
extern void *const cs_gc_roots[];

static void cs_heap_init(void)
{
    cs_heap_words = cs_heap_size(1);
    cs_gc_starts = (int *)calloc(cs_heap_words / 32 + 1, 1);
    cs_gc_heap = (int *)malloc(cs_heap_words);
    cs_gc_mstack = (int *)malloc(CS_GC_STACK);
    if (!cs_gc_heap || !cs_gc_starts || !cs_gc_mstack)
        cs_panic("The heap does not fit in memory: use a smaller --heap-words", 0);
}

#define CS_GC_BIT(off) (cs_gc_starts[(off) >> 5] & (1 << ((off) & 31)))
#define CS_GC_SETBIT(off) (cs_gc_starts[(off) >> 5] |= (1 << ((off) & 31)))
#define CS_GC_CLRBIT(off) (cs_gc_starts[(off) >> 5] &= ~(1 << ((off) & 31)))

/* Marks everything the n words at p lead to. One assembly loop does all of it, because this is
 * where a collection spends its time: a word that is not an address in the heap costs 8 to 11
 * cycles, a block found costs about 70 and then its own words, if it is not plain.
 * R1 the next word, R2 the end, R3 and R4 the heap's bounds, R6 the bitmap, R7 the top of the
 * mark stack, R8 the heap, R10 the mark stack's end. When the mark stack is full a block is
 * marked but not read: cs_gc_overflow makes the caller look again. */
static void cs_gc_scan(int *p, int n)
{
    int *end = p + n;
    int lo = (int)cs_gc_heap + 2, hi = (int)cs_gc_heap + cs_gc_top - 1;
    int heap = (int)cs_gc_heap, bits = (int)cs_gc_starts;
    int stack = (int)cs_gc_mstack, full = (int)cs_gc_mstack + CS_GC_STACK, over = 0;
    asm {
        "mov R1, {p}"
        "mov R2, {end}"
        "mov R3, {lo}"
        "mov R4, {hi}"
        "mov R6, {bits}"
        "mov R7, {stack}"
        "mov R8, {heap}"
        "mov R10, {full}"
        "_cs_gc_word:"
        "mov R5, R1"
        "ige R5, R2"
        "jt R5, _cs_gc_pop"
        "mov R0, [R1]"
        "iadd R1, 1"
        "mov R5, R0"
        "ilt R5, R3"
        "jt R5, _cs_gc_word"
        "mov R5, R0"
        "igt R5, R4"
        "jt R5, _cs_gc_word"
        /* does a block start there? */
        "mov R5, R0"
        "isub R5, R8"
        "mov R9, R5"
        "shl R9, -5"
        "iadd R9, R6"
        "mov R9, [R9]"
        "and R5, 31"
        "isgn R5"
        "shl R9, R5"
        "and R9, 1"
        "jf R9, _cs_gc_word"
        /* not marked yet (0x40000000) nor free (0x20000000)? */
        "mov R5, [R0-2]"
        "mov R9, R5"
        "and R9, 0x60000000"
        "jt R9, _cs_gc_word"
        "mov R9, R5"
        "or R9, 0x40000000"
        "mov [R0-2], R9"
        "and R5, 0x10000000"
        "jt R5, _cs_gc_word"
        "mov R5, R7"
        "ige R5, R10"
        "jt R5, _cs_gc_full"
        "mov [R7], R0"
        "iadd R7, 1"
        "jmp _cs_gc_word"
        "_cs_gc_full:"
        "mov R5, 1"
        "mov {over}, R5"
        "jmp _cs_gc_word"
        /* this block is done: the next one on the mark stack */
        "_cs_gc_pop:"
        "mov R5, R7"
        "mov R0, {stack}"
        "ieq R5, R0"
        "jt R5, _cs_gc_done"
        "isub R7, 1"
        "mov R1, [R7]"
        "mov R2, [R1-2]"
        "and R2, 0x0FFFFFFF"
        "iadd R2, R1"
        "isub R2, 2"
        "jmp _cs_gc_word"
        "_cs_gc_done:"
    }
    if (over)
        cs_gc_overflow = 1;
}

static int cs_gc_sp(void)
{
    int sp = 0;
    asm { "push R0" "push R1" "push R2" "push R3" "push R4" "push R5" "push R6" "push R7" "push R8" "push R9" "push R10" "mov {sp}, SP" "pop R10" "pop R9" "pop R8" "pop R7" "pop R6" "pop R5" "pop R4" "pop R3" "pop R2" "pop R1" "pop R0" }
    return sp;
}

static void cs_gc_run(void)
{
    int i, off, sp, prev_free = -1;
    cs_gc_overflow = 0;
    /* roots */
    for (i = 0; cs_gc_roots[i]; i += 2) {
        cs_gc_scan((int *)cs_gc_roots[i], (int)cs_gc_roots[i + 1]);
    }
    cs_gc_scan((int *)&cs_exc, 1);
    /* the scratch arrays that can hold references (params, string.Concat) */
    for (i = 0; i < CS_TMP_SCANS; i++)
        if (cs_tmp_scans[i].n)
            cs_gc_scan(cs_tmp_scans[i].p, cs_tmp_scans[i].n);
    sp = cs_gc_sp();
    cs_gc_scan((int *)sp, 0x400000 - sp);
    while (cs_gc_overflow) {
        /* the mark stack filled up: rescan the marked blocks */
        cs_gc_overflow = 0;
        for (off = 0; off < cs_gc_top;) {
            int *h = cs_gc_heap + off;
            int size = h[0] & CS_GC_SIZE;
            if ((h[0] & (CS_GC_MARK | CS_GC_PLAIN)) == CS_GC_MARK)
                cs_gc_scan(h + 2, size - 2);
            off += size;
        }
    }
    /* sweep: free the unmarked, joining neighbours, and rebuild the free list */
    cs_gc_free_list = -1;
    cs_gc_used = 0;
    for (off = 0; off < cs_gc_top;) {
        int *h = cs_gc_heap + off;
        int size = h[0] & CS_GC_SIZE;
        if (h[0] & CS_GC_MARK) {
            h[0] &= ~CS_GC_MARK;
            cs_gc_used += size;
            prev_free = -1;
        } else {
            CS_GC_CLRBIT(off + 2);
            if (prev_free >= 0) {
                int *p = cs_gc_heap + prev_free;
                p[0] = ((p[0] & CS_GC_SIZE) + size) | CS_GC_FREE;
            } else {
                h[0] = size | CS_GC_FREE;
                h[1] = cs_gc_free_list;
                cs_gc_free_list = off;
                prev_free = off;
            }
        }
        off += size;
    }
    /* a free block at the end goes back to the untouched space */
    if (cs_gc_free_list >= 0) {
        int *h = cs_gc_heap + cs_gc_free_list;
        if (cs_gc_free_list + (h[0] & CS_GC_SIZE) == cs_gc_top) {
            cs_gc_top = cs_gc_free_list;
            cs_gc_free_list = h[1];
        }
    }
    cs_gc_since = 0;
    cs_gc_runs++;
}

static int *cs_gc_take(int need)
{
    int prev = -1, off = cs_gc_free_list;
    while (off >= 0) {
        int *h = cs_gc_heap + off;
        int size = h[0] & CS_GC_SIZE;
        if (size >= need) {
            int next = h[1];
            if (size - need >= 4) {
                /* split: the rest stays free, in this block's place on the list */
                int *r = h + need;
                r[0] = (size - need) | CS_GC_FREE;
                r[1] = next;
                next = off + need;
                size = need;
            }
            if (prev < 0)
                cs_gc_free_list = next;
            else
                cs_gc_heap[prev + 1] = next;
            h[0] = size;
            return h;
        }
        prev = off;
        off = h[1];
    }
    if (cs_gc_top + need <= cs_heap_words) {
        int *h = cs_gc_heap + cs_gc_top;
        cs_gc_top += need;
        h[0] = need;
        return h;
    }
    return 0;
}

static void *cs_gc_alloc(int words, int flags)
{
    int need = (words < 1 ? 1 : words) + 2;
    int *h, size;
    if (cs_gc_since > CS_GC_THRESHOLD)
        cs_gc_run();
    h = cs_gc_take(need);
    if (!h) {
        cs_gc_run();
        h = cs_gc_take(need);
        if (!h) {
            cs_oom();
            return 0;
        }
    }
    cs_gc_since += need;
    size = h[0];
    cs_gc_used += size;
    h[0] = size | flags;
    h[1] = 0;
    CS_GC_SETBIT((int)(h - cs_gc_heap) + 2);
    memset(h + 2, 0, size - 2);
    return h + 2;
}

void *cs_alloc(int words) { return cs_gc_alloc(words, 0); }

/* a block with no references in it, which the collector need not read */
void *cs_alloc_plain(int words) { return cs_gc_alloc(words, CS_GC_PLAIN); }

void cs_delete(cs_object *o)
{
    int off;
    if (!o)
        return;
    off = (int)o - (int)cs_gc_heap;
    if (off < 2 || off >= cs_gc_top || !CS_GC_BIT(off))
        return;
    {
        int *h = cs_gc_heap + off - 2;
        CS_GC_CLRBIT(off);
        cs_gc_used -= h[0] & CS_GC_SIZE;
        h[0] = (h[0] & CS_GC_SIZE) | CS_GC_FREE;
        h[1] = cs_gc_free_list;
        cs_gc_free_list = off - 2;
    }
}

int cs_arena_mark(void) { return 0; }
void cs_arena_release(int mark) { (void)mark; }

void cs_gc_collect(void)
{
    cs_gc_run();
}

/* a good moment to collect (a fade, a menu opening): does it only when at least `words`
 * words were allocated since the last time */
int cs_gc_idle(int words)
{
    if (cs_gc_since < words)
        return 0;
    cs_gc_run();
    return 1;
}

int cs_gc_count(void) { return cs_gc_runs; }

int cs_heap_used(void)
{
    return cs_gc_used;
}

#else /* CS_ALLOC_MALLOC */
static void cs_heap_init(void) { }

void *cs_alloc(int words)
{
    void *p = malloc(words < 1 ? 1 : words);
    if (!p) {
        cs_oom();
        return 0;
    }
    memset(p, 0, words < 1 ? 1 : words);
    return p;
}

void *cs_alloc_plain(int words) { return cs_alloc(words); }

void cs_delete(cs_object *o)
{
    static int start;           /* the heap's first word; asked for once, because v32_heap_info walks the heap */
    if (!o || cs_in_tmp(o))
        return;
    if (!start)
        v32_heap_info(&start, 0, 0, 0, 0);
    if (!start || (int)o < start || (int)o >= 0x400000)
        return;                 /* a literal: below the heap, or in ROM */
    free(o);
}

int cs_arena_mark(void) { return 0; }
void cs_arena_release(int mark) { (void)mark; }
void cs_gc_collect(void) { }
int cs_gc_idle(int words) { (void)words; return 0; }
int cs_gc_count(void) { return 0; }

int cs_heap_used(void)
{
    int used = 0;
    v32_heap_info(0, 0, &used, 0, 0);
    return used;
}
#endif

int cs_peek(int a) { return *(volatile int *)a; }
void cs_poke(int a, int v) { *(volatile int *)a = v; }
float cs_float_bits(int b) { return *(float *)&b; }
float cs_peekf(int a) { return *(volatile float *)a; }

/* ---- strings -------------------------------------------------------------------- */

static cs_string *cs_str_alloc(int n, int tmp)
{
    cs_string *s = (cs_string *)(tmp ? cs_tmp_alloc(4 + n + 1) : cs_alloc_plain(4 + n + 1));
    s->t = CS_SYSTEM_STRING;
    s->len = n;
    s->p = (const char *)((int *)s + 4);
    return s;
}

#define CS_SP(s) ((int *)(s)->p)

cs_string *cs_str_n(const int *p, int n)
{
    cs_string *s = cs_str_alloc(n, 0);
    memcpy(CS_SP(s), p, n);
    return s;
}

cs_string *cs_str_from_c(const char *c)
{
    return cs_str_n((const int *)c, (int)strlen(c));
}

static cs_string *cs_str_tmp_c(const char *c)
{
    int n = (int)strlen(c);
    cs_string *s = cs_str_alloc(n, 1);
    memcpy(CS_SP(s), c, n);
    return s;
}

static cs_string *cs_nz(cs_string *s)
{
    if (!s)
        cs_fail(CS_K_NULL, 0);
    return s;
}

int cs_str_at(cs_string *s, int i)
{
    cs_nz(s);
    if (i < 0 || i >= s->len)
        cs_fail(CS_K_INDEX, 0);
    return CS_SP(s)[i];
}

int cs_str_len(cs_string *s)
{
    return cs_nz(s)->len;
}

cs_string *cs_concat2(cs_string *a, cs_string *b)
{
    int na = a ? a->len : 0, nb = b ? b->len : 0;
    cs_string *s;
    if (!nb && a)
        return a;
    if (!na && b)
        return b;
    s = cs_str_alloc(na + nb, 0);
    if (na)
        memcpy(CS_SP(s), CS_SP(a), na);
    if (nb)
        memcpy(CS_SP(s) + na, CS_SP(b), nb);
    return s;
}

cs_string *cs_str_concat2(cs_string *a, cs_string *b) { return cs_concat2(a, b); }

cs_string *cs_str_concat3(cs_string *a, cs_string *b, cs_string *c)
{
    return cs_concat2(cs_concat2(a, b), c);
}

int cs_str_eq(cs_string *a, cs_string *b)
{
    if (a == b)
        return 1;
    if (!a || !b || a->len != b->len)
        return 0;
    return memcmp(CS_SP(a), CS_SP(b), a->len) == 0;
}

cs_string *cs_str_tostring(cs_string *s) { return s; }

int cs_str_equals(cs_string *s, cs_object *o)
{
    if (!o || o->t != CS_SYSTEM_STRING)
        return 0;
    return cs_str_eq(s, (cs_string *)o);
}

int cs_str_equals2(cs_string *s, cs_string *o) { return cs_str_eq(cs_nz(s), o); }

int cs_str_hash(cs_string *s)
{
    int h = 5381, i;
    for (i = 0; i < s->len; i++)
        h = h * 33 + CS_SP(s)[i];
    return h;
}

int cs_str_isnullorempty(cs_string *s) { return !s || !s->len; }

static int cs_isspace(int c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f' || c == 160;
}

int cs_str_isnullorws(cs_string *s)
{
    int i;
    if (!s)
        return 1;
    for (i = 0; i < s->len; i++)
        if (!cs_isspace(CS_SP(s)[i]))
            return 0;
    return 1;
}

int cs_str_compare(cs_string *a, cs_string *b)
{
    int i, n;
    if (a == b)
        return 0;
    if (!a)
        return -1;
    if (!b)
        return 1;
    n = a->len < b->len ? a->len : b->len;
    for (i = 0; i < n; i++)
        if (CS_SP(a)[i] != CS_SP(b)[i])
            return CS_SP(a)[i] < CS_SP(b)[i] ? -1 : 1;
    return a->len < b->len ? -1 : a->len > b->len ? 1 : 0;
}

int cs_str_compareto(cs_string *a, cs_string *b) { return cs_str_compare(cs_nz(a), b); }

static cs_string *cs_str_slice(cs_string *s, int start, int n)
{
    if (start == 0 && n == s->len)
        return s;
    return cs_str_n(CS_SP(s) + start, n);
}

cs_string *cs_str_sub2(cs_string *s, int start, int n)
{
    cs_nz(s);
    if (start < 0 || n < 0 || start + n > s->len)
        cs_fail(CS_K_RANGE, "Index and length must refer to a location within the string.");
    return cs_str_slice(s, start, n);
}

cs_string *cs_str_sub1(cs_string *s, int start)
{
    cs_nz(s);
    if (start < 0 || start > s->len)
        cs_fail(CS_K_RANGE, "startIndex cannot be larger than length of string.");
    return cs_str_slice(s, start, s->len - start);
}

int cs_str_indexofc2(cs_string *s, int c, int start)
{
    int i;
    cs_nz(s);
    for (i = start < 0 ? 0 : start; i < s->len; i++)
        if (CS_SP(s)[i] == c)
            return i;
    return -1;
}

int cs_str_indexofc(cs_string *s, int c) { return cs_str_indexofc2(s, c, 0); }

int cs_str_lastindexofc(cs_string *s, int c)
{
    int i;
    cs_nz(s);
    for (i = s->len - 1; i >= 0; i--)
        if (CS_SP(s)[i] == c)
            return i;
    return -1;
}

int cs_str_indexofs(cs_string *s, cs_string *t)
{
    int i;
    cs_nz(s);
    cs_nz(t);
    for (i = 0; i + t->len <= s->len; i++)
        if (!memcmp(CS_SP(s) + i, CS_SP(t), t->len))
            return i;
    return -1;
}

int cs_str_containss(cs_string *s, cs_string *t) { return cs_str_indexofs(s, t) >= 0; }
int cs_str_containsc(cs_string *s, int c) { return cs_str_indexofc(s, c) >= 0; }

int cs_str_startswith(cs_string *s, cs_string *t)
{
    cs_nz(s);
    cs_nz(t);
    return t->len <= s->len && !memcmp(CS_SP(s), CS_SP(t), t->len);
}

int cs_str_endswith(cs_string *s, cs_string *t)
{
    cs_nz(s);
    cs_nz(t);
    return t->len <= s->len && !memcmp(CS_SP(s) + s->len - t->len, CS_SP(t), t->len);
}

int cs_char_toupper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
int cs_char_tolower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static cs_string *cs_str_map(cs_string *s, int (*f)(int))
{
    cs_string *r;
    int i;
    cs_nz(s);
    r = cs_str_alloc(s->len, 0);
    for (i = 0; i < s->len; i++)
        CS_SP(r)[i] = f(CS_SP(s)[i]);
    return r;
}

cs_string *cs_str_toupper(cs_string *s) { return cs_str_map(s, cs_char_toupper); }
cs_string *cs_str_tolower(cs_string *s) { return cs_str_map(s, cs_char_tolower); }

static cs_string *cs_str_trim3(cs_string *s, int front, int back)
{
    int a = 0, b;
    cs_nz(s);
    b = s->len;
    while (front && a < b && cs_isspace(CS_SP(s)[a]))
        a++;
    while (back && b > a && cs_isspace(CS_SP(s)[b - 1]))
        b--;
    return cs_str_slice(s, a, b - a);
}

cs_string *cs_str_trim(cs_string *s) { return cs_str_trim3(s, 1, 1); }
cs_string *cs_str_trimstart(cs_string *s) { return cs_str_trim3(s, 1, 0); }
cs_string *cs_str_trimend(cs_string *s) { return cs_str_trim3(s, 0, 1); }

static cs_string *cs_str_pad(cs_string *s, int w, int c, int left)
{
    cs_string *r;
    int pad, i;
    cs_nz(s);
    if (w <= s->len)
        return s;
    pad = w - s->len;
    r = cs_str_alloc(w, 0);
    for (i = 0; i < pad; i++)
        CS_SP(r)[left ? i : s->len + i] = c;
    memcpy(CS_SP(r) + (left ? pad : 0), CS_SP(s), s->len);
    return r;
}

cs_string *cs_str_padleft(cs_string *s, int w) { return cs_str_pad(s, w, ' ', 1); }
cs_string *cs_str_padleft2(cs_string *s, int w, int c) { return cs_str_pad(s, w, c, 1); }
cs_string *cs_str_padright(cs_string *s, int w) { return cs_str_pad(s, w, ' ', 0); }
cs_string *cs_str_padright2(cs_string *s, int w, int c) { return cs_str_pad(s, w, c, 0); }

cs_string *cs_str_replacec(cs_string *s, int a, int b)
{
    cs_string *r;
    int i;
    cs_nz(s);
    r = cs_str_n(CS_SP(s), s->len);
    for (i = 0; i < s->len; i++)
        if (CS_SP(r)[i] == a)
            CS_SP(r)[i] = b;
    return r;
}

void cs_sb_begin(cs_sb *sb, int tmp);
static void cs_sb_put(cs_sb *sb, int c);
static void cs_sb_putn(cs_sb *sb, const int *p, int n);

cs_string *cs_str_replaces(cs_string *s, cs_string *a, cs_string *b)
{
    cs_sb sb;
    int i = 0;
    cs_nz(s);
    cs_nz(a);
    if (!a->len)
        cs_fail(CS_K_ARGUMENT, "String cannot be of zero length.");
    cs_sb_begin(&sb, 0);
    while (i < s->len) {
        if (i + a->len <= s->len && !memcmp(CS_SP(s) + i, CS_SP(a), a->len)) {
            if (b)
                cs_sb_putn(&sb, CS_SP(b), b->len);
            i += a->len;
        } else
            cs_sb_put(&sb, CS_SP(s)[i++]);
    }
    return cs_sb_end(&sb);
}

cs_string *cs_str_insert(cs_string *s, int at, cs_string *t)
{
    cs_nz(s);
    if (at < 0 || at > s->len)
        cs_fail(CS_K_RANGE, 0);
    return cs_concat2(cs_concat2(cs_str_slice(s, 0, at), t), cs_str_slice(s, at, s->len - at));
}

cs_string *cs_str_remove2(cs_string *s, int start, int n)
{
    cs_nz(s);
    if (start < 0 || n < 0 || start + n > s->len)
        cs_fail(CS_K_RANGE, 0);
    return cs_concat2(cs_str_slice(s, 0, start), cs_str_slice(s, start + n, s->len - start - n));
}

cs_string *cs_str_remove1(cs_string *s, int start)
{
    cs_nz(s);
    return cs_str_remove2(s, start, s->len - start);
}

cs_array *cs_str_split(cs_string *s, int c)
{
    int i, n = 1, k = 0, from = 0;
    cs_array *a;
    cs_nz(s);
    for (i = 0; i < s->len; i++)
        if (CS_SP(s)[i] == c)
            n++;
    a = cs_newarr(n, 1);
    for (i = 0; i <= s->len; i++)
        if (i == s->len || CS_SP(s)[i] == c) {
            ((cs_string **)(a + 1))[k++] = cs_str_n(CS_SP(s) + from, i - from);
            from = i + 1;
        }
    return a;
}

cs_array *cs_str_tochararray(cs_string *s)
{
    cs_array *a;
    cs_nz(s);
    a = cs_newarr_plain(s->len, 1);
    memcpy((int *)(a + 1), CS_SP(s), s->len);
    return a;
}

cs_string *cs_str_fromchars(cs_array *a)
{
    cs_nz((cs_string *)a);
    return cs_str_n((int *)(a + 1), a->length);
}

cs_string *cs_str_fromchars3(cs_array *a, int start, int len)
{
    cs_nz((cs_string *)a);
    if (start < 0 || len < 0 || start > a->length - len)
        cs_fail(CS_K_RANGE, "Index and length must refer to a location within the array.");
    return cs_str_n((int *)(a + 1) + start, len);
}

cs_string *cs_str_repeat(int c, int n)
{
    cs_string *s;
    int i;
    if (n < 0)
        cs_fail(CS_K_RANGE, 0);
    s = cs_str_alloc(n, 0);
    for (i = 0; i < n; i++)
        CS_SP(s)[i] = c;
    return s;
}

cs_string *cs_str_join(cs_string *sep, cs_array *a)
{
    cs_sb sb;
    int i;
    cs_nz((cs_string *)a);
    cs_sb_begin(&sb, 0);
    for (i = 0; i < a->length; i++) {
        cs_string *p = ((cs_string **)(a + 1))[i];
        if (i && sep)
            cs_sb_putn(&sb, CS_SP(sep), sep->len);
        if (p)
            cs_sb_putn(&sb, CS_SP(p), p->len);
    }
    return cs_sb_end(&sb);
}

/* ---- delegates ------------------------------------------------------------------------- */

int cs_deleq(cs_delegate a, cs_delegate b)
{
    return a.target == b.target && a.fn == b.fn;
}

cs_delegate cs_dn(cs_delegate d)
{
    if (!d.fn)
        cs_fail(CS_K_NULL, 0);
    return d;
}

/* ---- iterators ------------------------------------------------------------------------- */

/* Iterator<T> (Collections.cs), as far as its current value */
typedef struct {
    const cs_type *t;
    int state, step, words;
} cs_iter;

int cs_iter_step(cs_object *o)
{
    cs_iter *it = (cs_iter *)cs_nn(o);
    if (it->state < 0)
        return 0;
    return ((int (*)(cs_iter *))it->step)(it);
}

/* the same method from its start; only an iterator that has not started can be copied, which is
 * what IEnumerable's holds */
cs_object *cs_iter_copy(cs_object *o)
{
    cs_iter *it = (cs_iter *)cs_nn(o), *n;
    if (it->state)
        cs_fail(CS_K_INVALIDOP, "This iterator has already started.");
    n = (cs_iter *)cs_alloc(it->words);
    memcpy(n, it, it->words);
    return (cs_object *)n;
}

/* ---- objects and types -------------------------------------------------------------------- */

void *cs_nn(void *p)
{
    if (!p)
        cs_fail(CS_K_NULL, 0);
    return p;
}

void cs_noreturn_value(void)
{
    cs_panic("A method ended without returning a value", 0);
}

void cs_abstract_called(void)
{
    cs_panic("An abstract method was called", 0);
}

static const cs_ifent *cs_find_iface(const cs_type *t, const cs_type *iface)
{
    int i;
    for (; t; t = t->parent)
        for (i = 0; i < t->niface; i++)
            if (t->ifaces[i].iface == iface)
                return &t->ifaces[i];
    return 0;
}

int cs_is(cs_object *o, const cs_type *t)
{
    const cs_type *u;
    if (!o)
        return 0;
    if (t->flags & CS_IFACE)
        return cs_find_iface(o->t, t) != 0;
    for (u = o->t; u; u = u->parent)
        if (u == t)
            return 1;
    return 0;
}

cs_object *cs_as(cs_object *o, const cs_type *t)
{
    return cs_is(o, t) ? o : 0;
}

static const char *cs_type_name(cs_object *o)
{
    if (!o)
        return "null";
    if (o->t == &cs_array_type)
        return "array";
    return o->t->name;
}

void cs_fail_cast(cs_object *o, const char *to)
{
    cs_sb sb;
    if (!o)
        cs_fail(CS_K_NULL, 0);
    cs_sb_begin(&sb, 1);
    cs_sb_cstr(&sb, "Unable to cast object of type '", 0);
    cs_sb_cstr(&sb, cs_type_name(o), 0);
    cs_sb_cstr(&sb, "' to type '", 0);
    cs_sb_cstr(&sb, to, 0);
    cs_sb_cstr(&sb, "'.", 0);
    {
        cs_string *s = cs_sb_end(&sb);
        static char buf[200];
        int i, n = s->len < 199 ? s->len : 199;
        for (i = 0; i < n; i++)
            buf[i] = CS_SP(s)[i];
        buf[n] = 0;
        cs_fail(CS_K_CAST, buf);
    }
}

cs_object *cs_cast(cs_object *o, const cs_type *t)
{
    if (o && !cs_is(o, t))
        cs_fail_cast(o, t == &cs_array_type ? "array" : t->name);
    return o;
}

void *const *cs_itab(cs_object *o, const cs_type *iface)
{
    const cs_ifent *e;
    if (!o)
        cs_fail(CS_K_NULL, 0);
    e = cs_find_iface(o->t, iface);
    if (!e)
        cs_fail_cast(o, iface->name);
    return e->table;
}

cs_string *cs_obj_tostring(cs_object *o)
{
    return cs_str_from_c(cs_type_name(o));
}

int cs_obj_equals(cs_object *a, cs_object *b) { return a == b; }
int cs_obj_hash(cs_object *a) { return (int)a; }
int cs_obj_refeq(cs_object *a, cs_object *b) { return a == b; }

void cs_divzero(void)
{
    cs_fail(CS_K_DIVZERO, "Attempted to divide by zero.");
}

int cs_obj_typedesc(cs_object *o)
{
    return (int)((cs_object *)cs_nn(o))->t;
}

cs_string *cs_typedesc_name(int d, int full)
{
    const cs_type *t = (const cs_type *)d;
    const char *n = t == &cs_array_type ? "System.Array" : t->name, *dot = 0, *p;
    if (!full)
        for (p = n; *p; p++)
            if (*p == '.')
                dot = p;
    return cs_str_from_c(dot ? dot + 1 : n);
}

cs_string *cs_obj_typename(cs_object *o)
{
    const char *n = cs_type_name(cs_nn(o));
    const char *d = n, *p;
    for (p = n; *p && *p != '<'; p++)
        if (*p == '.')
            d = p + 1;
    return cs_str_from_c(d);
}

/* ---- arrays ---------------------------------------------------------------------------- */

const cs_type cs_array_type = {0, "array", 4, 0, 0, 0};

static cs_array *cs_newarr_k(int n, int esize, int plain)
{
    cs_array *a;
    if (n < 0)
        cs_fail(CS_K_OVERFLOW, "Arithmetic operation resulted in an overflow.");
    a = (cs_array *)(plain ? cs_alloc_plain(4 + n * esize) : cs_alloc(4 + n * esize));
    a->t = &cs_array_type;
    a->length = n;
    a->esize = esize;
    return a;
}

cs_array *cs_newarr(int n, int esize) { return cs_newarr_k(n, esize, 0); }

/* an array whose elements hold no references: the collector does not read it */
cs_array *cs_newarr_plain(int n, int esize) { return cs_newarr_k(n, esize, 1); }

/* an array with its values from a table in ROM; cols is 0 for a one-dimensional one */
cs_array *cs_newarr_rom(const void *from, int n, int esize, int cols, int plain)
{
    cs_array *a = cs_newarr_k(n, esize, plain);
    memcpy(a + 1, from, n * esize);
    a->cols = cols;
    return a;
}

cs_array *cs_tmp_array(int n, int esize)
{
    cs_array *a = (cs_array *)cs_tmp_alloc(4 + n * esize);
    cs_tmp_scanned((int *)a, 4 + n * esize);
    a->t = &cs_array_type;
    a->length = n;
    a->esize = esize;
    return a;
}

static cs_array *cs_newarr2_k(int rows, int cols, int esize, int plain)
{
    cs_array *a;
    if (rows < 0 || cols < 0)
        cs_fail(CS_K_OVERFLOW, "Arithmetic operation resulted in an overflow.");
    a = cs_newarr_k(rows * cols, esize, plain);
    a->cols = cols;
    return a;
}

cs_array *cs_newarr2(int rows, int cols, int esize) { return cs_newarr2_k(rows, cols, esize, 0); }
cs_array *cs_newarr2_plain(int rows, int cols, int esize) { return cs_newarr2_k(rows, cols, esize, 1); }

int cs_ck(cs_array *a, int i)
{
    if (!a)
        cs_fail(CS_K_NULL, 0);
    if ((unsigned)i >= (unsigned)a->length)
        cs_fail(CS_K_INDEX, 0);
    return i;
}

void cs_ck_fail(cs_array *a)
{
    cs_fail(a ? CS_K_INDEX : CS_K_NULL, 0);
}

cs_array cs_no_array;           /* what CS_IX fails with: not null, so an index error */

int cs_ix(int i, int n)
{
    if ((unsigned)i >= (unsigned)n)
        cs_fail(CS_K_INDEX, 0);
    return i;
}

int cs_ck2(cs_array *a, int i, int j)
{
    int rows;
    if (!a)
        cs_fail(CS_K_NULL, 0);
    rows = a->cols ? a->length / a->cols : 0;
    if ((unsigned)i >= (unsigned)rows || (unsigned)j >= (unsigned)a->cols)
        cs_fail(CS_K_INDEX, 0);
    return i * a->cols + j;
}

int cs_dim(cs_array *a, int d, int rank)
{
    if (!a)
        cs_fail(CS_K_NULL, 0);
    if ((unsigned)d >= (unsigned)rank)
        cs_fail(CS_K_INDEX, 0);
    if (rank == 1)
        return a->length;
    return d ? a->cols : a->cols ? a->length / a->cols : 0;
}

int cs_ck3(cs_array *a, int i, int j, int k)
{
    (void)a;
    (void)i;
    (void)j;
    (void)k;
    cs_panic("Arrays of three dimensions are not supported", 0);
    return 0;
}

/* ---- numbers as text -------------------------------------------------------------------- */

static char cs_numbuf[80];

static char *cs_utoa(unsigned v, char *end)
{
    *--end = 0;
    do {
        *--end = '0' + v % 10;
        v /= 10;
    } while (v);
    return end;
}

const char *cs_int_cstr(int v)
{
    char *p = cs_utoa(v < 0 ? 0u - (unsigned)v : (unsigned)v, cs_numbuf + sizeof cs_numbuf);
    if (v < 0)
        *--p = '-';
    return p;
}

static const char *cs_ll_cstr(cs_long v, int is_unsigned)
{
    char *end = cs_numbuf + sizeof cs_numbuf;
    cs_ulong u;
    int neg = 0;
    if (!is_unsigned && v < 0) {
        neg = 1;
        u = 0 - (cs_ulong)v;
    } else
        u = (cs_ulong)v;
    *--end = 0;
    do {
        *--end = '0' + (int)(u % 10);
        u /= 10;
    } while (u);
    if (neg)
        *--end = '-';
    return end;
}

/* up to 7 significant digits, C#'s way of switching to E notation */
/* ---- floats in decimal, exactly --------------------------------------------------------------
 * A float is m * 2^e with m < 2^24; its exact decimal value fits a small big number (base
 * 10000 limbs). ToString writes the shortest digits that read back as the same float (as
 * .NET does); F, N and P round the exact value. */
typedef struct {
    int n;
    int l[36];                  /* little-endian, base 10000 */
} cs_big;

static void cs_big_mul(cs_big *b, int k)
{
    int i, c = 0;
    for (i = 0; i < b->n; i++) {
        int t = b->l[i] * k + c;
        b->l[i] = t % 10000;
        c = t / 10000;
    }
    while (c) {
        b->l[b->n++] = c % 10000;
        c /= 10000;
    }
}

/* the digits of x * 2^p, most significant first, with value = digits * 10^*dexp */
static int cs_big_digits(int x, int p, char *out, int *dexp)
{
    cs_big b;
    int i, n = 0, j;
    b.n = 0;
    while (x) {
        b.l[b.n++] = x % 10000;
        x /= 10000;
    }
    if (p >= 0) {
        *dexp = 0;
        while (p >= 13) {
            cs_big_mul(&b, 8192);
            p -= 13;
        }
        if (p)
            cs_big_mul(&b, 1 << p);
    } else {
        *dexp = p;
        p = -p;
        while (p >= 4) {
            cs_big_mul(&b, 625);
            p -= 4;
        }
        while (p--)
            cs_big_mul(&b, 5);
    }
    if (!b.n) {
        out[0] = '0';
        return 1;
    }
    for (i = b.n - 1; i >= 0; i--) {
        int v = b.l[i];
        char q[4];
        for (j = 3; j >= 0; j--) {
            q[j] = '0' + v % 10;
            v /= 10;
        }
        for (j = 0; j < 4; j++)
            if (n || q[j] != '0' || (i == 0 && j == 3))
                out[n++] = q[j];
    }
    return n;
}

static void cs_float_parts(float v, int *m, int *e)
{
    union { float f; unsigned u; } u;
    int ex, mant;
    u.f = v;
    ex = (int)((u.u >> 23) & 255);
    mant = (int)(u.u & 0x7FFFFF);
    if (ex == 0) {
        *m = mant;
        *e = -149;
    } else {
        *m = mant | 0x800000;
        *e = ex - 150;
    }
}

/* right-align a digit string in a field of len characters */
static void cs_dig_pad(char *d, int n, int len)
{
    int i;
    for (i = len - 1; i >= 0; i--)
        d[i] = i - (len - n) >= 0 ? d[i - (len - n)] : '0';
}

/* the shortest digits that read back as v (v > 0): returns their count, *x10 is the power of
   ten of the first one */
static int cs_float_shortest(float v, char *out, int *x10)
{
    static char dv[130], dl[130], dh[130], c[130];
    int m, e, nv, nl, nh, len, ev, el, eh, lead, k, i, incl, lo4, hi4;
    cs_float_parts(v, &m, &e);
    incl = !(m & 1);
    lo4 = (m == 0x800000 && e > -149) ? 4 * m - 1 : 4 * m - 2;
    hi4 = 4 * m + 2;
    nv = cs_big_digits(4 * m, e - 2, dv + 1, &ev);
    nl = cs_big_digits(lo4, e - 2, dl + 1, &el);
    nh = cs_big_digits(hi4, e - 2, dh + 1, &eh);
    len = nh + 1;               /* one more for a carry */
    dv[0] = dl[0] = dh[0] = '0';
    cs_dig_pad(dv, nv + 1, len);
    cs_dig_pad(dl, nl + 1, len);
    cs_dig_pad(dh, nh + 1, len);
    lead = 0;
    while (lead < len - 1 && dv[lead] == '0')
        lead++;
    for (k = 1; lead + k <= len; k++) {
        int cut = lead + k, up, cl, ch;
        memcpy(c, dv, len);
        up = cut < len && c[cut] >= '5';
        for (i = cut; i < len; i++)
            c[i] = '0';
        if (up) {
            for (i = cut - 1; i >= 0; i--) {
                if (c[i] == '9')
                    c[i] = '0';
                else {
                    c[i]++;
                    break;
                }
            }
        }
        cl = memcmp(c, dl, len);
        ch = memcmp(c, dh, len);
        if ((incl ? cl >= 0 : cl > 0) && (incl ? ch <= 0 : ch < 0)) {
            int f = 0, n = 0;
            while (c[f] == '0')
                f++;
            for (i = f; i < len; i++)
                out[n++] = c[i];
            while (n > 1 && out[n - 1] == '0')
                n--;
            *x10 = (len - 1 - f) + ev;
            return n;
        }
    }
    /* not reached: the exact digits are always within */
    out[0] = '0';
    *x10 = 0;
    return 1;
}

static const char *cs_float_cstr(float v)
{
    static char buf[64];
    char digs[130];
    int neg = 0, e, i, n, pos = 0;
    if (v != v)
        return "NaN";
    if (v > 3.4028235e38f)
        return "Infinity";
    if (v < -3.4028235e38f)
        return "-Infinity";
    if (v == 0)
        return "0";
    if (v < 0) {
        neg = 1;
        v = -v;
    }
    n = cs_float_shortest(v, digs, &e);
    if (neg)
        buf[pos++] = '-';
    if (e >= 9 || e < -5) {
        buf[pos++] = digs[0];
        if (n > 1) {
            buf[pos++] = '.';
            for (i = 1; i < n; i++)
                buf[pos++] = digs[i];
        }
        buf[pos++] = 'E';
        buf[pos++] = e < 0 ? '-' : '+';
        if (e < 0)
            e = -e;
        if (e >= 10)
            buf[pos++] = '0' + e / 10;
        else
            buf[pos++] = '0';
        buf[pos++] = '0' + e % 10;
    } else if (e < 0) {
        buf[pos++] = '0';
        buf[pos++] = '.';
        for (i = -1; i > e; i--)
            buf[pos++] = '0';
        for (i = 0; i < n; i++)
            buf[pos++] = digs[i];
    } else {
        for (i = 0; i <= e; i++)
            buf[pos++] = i < n ? digs[i] : '0';
        if (n > e + 1) {
            buf[pos++] = '.';
            for (i = e + 1; i < n; i++)
                buf[pos++] = digs[i];
        }
    }
    buf[pos] = 0;
    return buf;
}

/* ---- the string builder: interpolation and long concatenations ---------------------------------- */

void cs_sb_begin(cs_sb *sb, int tmp)
{
    sb->cap = 32;
    sb->p = (int *)malloc(sb->cap);
    sb->len = 0;
    sb->tmp = tmp;
}

static void cs_sb_put(cs_sb *sb, int c)
{
    if (sb->len == sb->cap) {
        int *n = (int *)malloc(sb->cap * 2);
        if (!n)
            cs_oom();
        memcpy(n, sb->p, sb->len);
        free(sb->p);
        sb->p = n;
        sb->cap *= 2;
    }
    sb->p[sb->len++] = c;
}

static void cs_sb_putn(cs_sb *sb, const int *p, int n)
{
    while (n-- > 0)
        cs_sb_put(sb, *p++);
}

static void cs_sb_pad(cs_sb *sb, int start, int align)
{
    int n = sb->len - start, w = align < 0 ? -align : align, i;
    if (n >= w)
        return;
    if (align < 0) {
        for (i = n; i < w; i++)
            cs_sb_put(sb, ' ');
    } else {
        int pad = w - n;
        for (i = 0; i < pad; i++)
            cs_sb_put(sb, ' ');
        for (i = sb->len - 1; i >= start + pad; i--)
            sb->p[i] = sb->p[i - pad];
        for (i = 0; i < pad; i++)
            sb->p[start + i] = ' ';
    }
}

void cs_sb_cstr(cs_sb *sb, const char *s, int align)
{
    int start = sb->len;
    while (*s)
        cs_sb_put(sb, *s++);
    cs_sb_pad(sb, start, align);
}

void cs_sb_str(cs_sb *sb, cs_string *s, int align)
{
    int start = sb->len;
    if (s)
        cs_sb_putn(sb, CS_SP(s), s->len);
    cs_sb_pad(sb, start, align);
}

static int cs_fmt_digits(const char *fmt, int dflt)
{
    int n = 0;
    if (!fmt[1])
        return dflt;
    fmt++;
    while (*fmt >= '0' && *fmt <= '9')
        n = n * 10 + (*fmt++ - '0');
    return n;
}

/* fixed point: F, N and P formats, the exact value rounded half away from zero */
static void cs_sb_fixed(cs_sb *sb, float v, int decimals, int groups)
{
    static char d[200];
    int neg = v < 0, i, n, m, e, dexp, shift, intlen, nonzero = 0;
    if (v != v || v > 3.4028235e38f || v < -3.4028235e38f) {
        cs_sb_cstr(sb, cs_float_cstr(v), 0);
        return;
    }
    if (decimals > 40)
        decimals = 40;
    if (neg)
        v = -v;
    cs_float_parts(v, &m, &e);
    n = cs_big_digits(m, e, d, &dexp);
    shift = dexp + decimals;
    if (shift >= 0) {
        for (i = 0; i < shift; i++)
            d[n++] = '0';
    } else {
        int cut = n + shift, up;
        if (cut < 0) {
            n = 1;
            d[0] = '0';
        } else {
            up = d[cut] >= '5';
            n = cut;
            if (up) {
                for (i = n - 1; i >= 0; i--) {
                    if (d[i] == '9')
                        d[i] = '0';
                    else {
                        d[i]++;
                        break;
                    }
                }
                if (i < 0) {
                    memmove(d + 1, d, n);
                    d[0] = '1';
                    n++;
                }
            }
            if (!n) {
                d[0] = '0';
                n = 1;
            }
        }
    }
    if (n < decimals + 1) {
        int pad = decimals + 1 - n;
        memmove(d + pad, d, n);
        for (i = 0; i < pad; i++)
            d[i] = '0';
        n += pad;
    }
    for (i = 0; i < n; i++)
        if (d[i] != '0')
            nonzero = 1;
    if (neg && nonzero)
        cs_sb_put(sb, '-');
    intlen = n - decimals;
    for (i = 0; i < intlen; i++) {
        cs_sb_put(sb, d[i]);
        if (groups && i < intlen - 1 && (intlen - 1 - i) % 3 == 0)
            cs_sb_put(sb, ',');
    }
    if (decimals) {
        cs_sb_put(sb, '.');
        for (i = intlen; i < n; i++)
            cs_sb_put(sb, d[i]);
    }
}

static void cs_sb_hex(cs_sb *sb, unsigned v, int lower, int width)
{
    char buf[12];
    int n = 0;
    const char *d = lower ? "0123456789abcdef" : "0123456789ABCDEF";
    do {
        buf[n++] = d[v & 15];
        v >>= 4;
    } while (v);
    while (n < width && n < 11)
        buf[n++] = '0';
    while (n > 0)
        cs_sb_put(sb, buf[--n]);
}

static void cs_sb_dec(cs_sb *sb, const char *p, int width)
{
    int neg = *p == '-', n;
    if (neg) {
        cs_sb_put(sb, '-');
        p++;
    }
    n = (int)strlen(p);
    while (n++ < width)
        cs_sb_put(sb, '0');
    while (*p)
        cs_sb_put(sb, *p++);
}

/* an integer, given as its decimal digits ("-123"), in N, F or P form: exact for every size */
static void cs_sb_intfixed(cs_sb *sb, const char *p, int decimals, int groups, int percent)
{
    char d[48];
    int n, i;
    if (*p == '-') {
        cs_sb_put(sb, '-');
        p++;
    }
    n = (int)strlen(p);
    memcpy(d, p, n);
    if (percent && !(n == 1 && d[0] == '0')) {
        d[n++] = '0';
        d[n++] = '0';
    }
    for (i = 0; i < n; i++) {
        cs_sb_put(sb, d[i]);
        if (groups && i < n - 1 && (n - 1 - i) % 3 == 0)
            cs_sb_put(sb, ',');
    }
    if (decimals > 40)
        decimals = 40;
    if (decimals) {
        cs_sb_put(sb, '.');
        for (i = 0; i < decimals; i++)
            cs_sb_put(sb, '0');
    }
    if (percent)
        cs_sb_put(sb, '%');
}

/* the formats of an integer: dec is its decimal digits, hex its low 32 bits (and hi the high 32
   for a long) */
static void cs_sb_intfmt(cs_sb *sb, const char *dec, unsigned lo, unsigned hi, int wide, const char *fmt)
{
    int c = fmt && *fmt ? *fmt : 'G';
    switch (c) {
    case 'D': case 'd':
        cs_sb_dec(sb, dec, cs_fmt_digits(fmt, 0));
        return;
    case 'X': case 'x':
        if (wide && hi) {
            int w = cs_fmt_digits(fmt, 0) - 8;
            cs_sb_hex(sb, hi, c == 'x', w > 0 ? w : 0);
            cs_sb_hex(sb, lo, c == 'x', 8);
        } else
            cs_sb_hex(sb, lo, c == 'x', cs_fmt_digits(fmt, 0));
        return;
    case 'F': case 'f':
        cs_sb_intfixed(sb, dec, cs_fmt_digits(fmt, 2), 0, 0);
        return;
    case 'N': case 'n':
        cs_sb_intfixed(sb, dec, cs_fmt_digits(fmt, 2), 1, 0);
        return;
    case 'P': case 'p':
        cs_sb_intfixed(sb, dec, cs_fmt_digits(fmt, 2), 1, 1);
        return;
    }
    cs_sb_cstr(sb, dec, 0);
}

static void cs_sb_floatfmt(cs_sb *sb, float fv, const char *fmt)
{
    int c = fmt && *fmt ? *fmt : 'G';
    switch (c) {
    case 'F': case 'f':
        cs_sb_fixed(sb, fv, cs_fmt_digits(fmt, 2), 0);
        return;
    case 'N': case 'n':
        cs_sb_fixed(sb, fv, cs_fmt_digits(fmt, 2), 1);
        return;
    case 'P': case 'p':
        cs_sb_fixed(sb, fv * 100.0f, cs_fmt_digits(fmt, 2), 1);
        cs_sb_put(sb, '%');
        return;
    }
    cs_sb_cstr(sb, cs_float_cstr(fv), 0);
}

void cs_sb_int(cs_sb *sb, int v, const char *fmt, int align)
{
    int start = sb->len;
    cs_sb_intfmt(sb, cs_int_cstr(v), (unsigned)v, 0, 0, fmt);
    cs_sb_pad(sb, start, align);
}

void cs_sb_uint(cs_sb *sb, unsigned v, const char *fmt, int align)
{
    int start = sb->len;
    cs_sb_intfmt(sb, cs_utoa(v, cs_numbuf + sizeof cs_numbuf), v, 0, 0, fmt);
    cs_sb_pad(sb, start, align);
}

void cs_sb_long(cs_sb *sb, cs_long v, int is_unsigned, const char *fmt, int align)
{
    int start = sb->len;
#if defined(__V32CC_LONG_LONG__) && __V32CC_LONG_LONG__ == 64
    cs_sb_intfmt(sb, cs_ll_cstr(v, is_unsigned), (unsigned)v, (unsigned)((cs_ulong)v >> 32), 1, fmt);
#else
    cs_sb_intfmt(sb, cs_ll_cstr(v, is_unsigned), (unsigned)v, 0, 0, fmt);
#endif
    cs_sb_pad(sb, start, align);
}

void cs_sb_float(cs_sb *sb, float v, const char *fmt, int align)
{
    int start = sb->len;
    cs_sb_floatfmt(sb, v, fmt);
    cs_sb_pad(sb, start, align);
}

void cs_sb_bool(cs_sb *sb, int v, int align)
{
    cs_sb_cstr(sb, v ? "True" : "False", align);
}

void cs_sb_char(cs_sb *sb, int c, int align)
{
    int start = sb->len;
    cs_sb_put(sb, c);
    cs_sb_pad(sb, start, align);
}

void cs_sb_obj(cs_sb *sb, cs_object *o, const char *fmt, int align)
{
    int start = sb->len;
    if (o) {
        const cs_type *t = o->t;
        if (fmt && *fmt && (t == cs_box_int_desc() || t == cs_box_short_desc() || t == cs_box_sbyte_desc() ||
                            t == cs_box_byte_desc() || t == cs_box_ushort_desc()))
            cs_sb_int(sb, ((int *)o)[1], fmt, 0);
        else if (fmt && *fmt && t == cs_box_uint_desc())
            cs_sb_uint(sb, ((unsigned *)o)[1], fmt, 0);
        else if (fmt && *fmt && (t == cs_box_float_desc() || t == cs_box_double_desc()))
            cs_sb_float(sb, ((float *)o)[1], fmt, 0);
        else {
            cs_string *s = ((cs_string * (*)(cs_object *))CS_VT(o)[0])(o);
            cs_sb_str(sb, s, 0);
        }
    }
    cs_sb_pad(sb, start, align);
}

cs_string *cs_sb_end(cs_sb *sb)
{
    cs_string *s = cs_str_alloc(sb->len, sb->tmp);
    memcpy(CS_SP(s), sb->p, sb->len);
    free(sb->p);
    sb->p = 0;
    return s;
}

/* ---- primitives' members ------------------------------------------------------------------------ */

static cs_string *cs_fmt1(int iv, unsigned uv, int is_unsigned, float fv, int is_float, cs_string *fmt)
{
    cs_sb sb;
    static char f[16];
    int i;
    f[0] = 0;
    if (fmt) {
        for (i = 0; i < fmt->len && i < 15; i++)
            f[i] = CS_SP(fmt)[i];
        f[i] = 0;
    }
    cs_sb_begin(&sb, 0);
    if (is_float)
        cs_sb_float(&sb, fv, f, 0);
    else if (is_unsigned)
        cs_sb_uint(&sb, uv, f, 0);
    else
        cs_sb_int(&sb, iv, f, 0);
    return cs_sb_end(&sb);
}

cs_string *cs_int_tostring(int v) { return cs_str_from_c(cs_int_cstr(v)); }
cs_string *cs_int_tostringf(int v, cs_string *f) { return cs_fmt1(v, 0, 0, 0, 0, f); }
cs_string *cs_uint_tostring(unsigned v) { return cs_str_from_c(cs_utoa(v, cs_numbuf + sizeof cs_numbuf)); }
cs_string *cs_uint_tostringf(unsigned v, cs_string *f) { return cs_fmt1(0, v, 1, 0, 0, f); }
cs_string *cs_long_tostring(cs_long v) { return cs_str_from_c(cs_ll_cstr(v, 0)); }
cs_string *cs_ulong_tostring(cs_ulong v) { return cs_str_from_c(cs_ll_cstr((cs_long)v, 1)); }

static cs_string *cs_lfmt(cs_long v, int is_unsigned, cs_string *fmt)
{
    cs_sb sb;
    static char f[16];
    int i;
    f[0] = 0;
    if (fmt) {
        for (i = 0; i < fmt->len && i < 15; i++)
            f[i] = CS_SP(fmt)[i];
        f[i] = 0;
    }
    cs_sb_begin(&sb, 0);
    cs_sb_long(&sb, v, is_unsigned, f, 0);
    return cs_sb_end(&sb);
}

cs_string *cs_long_tostringf(cs_long v, cs_string *f) { return cs_lfmt(v, 0, f); }
cs_string *cs_ulong_tostringf(cs_ulong v, cs_string *f) { return cs_lfmt((cs_long)v, 1, f); }
int cs_long_compareto(cs_long a, cs_long b) { return a < b ? -1 : a > b ? 1 : 0; }
cs_string *cs_float_tostring(float v) { return cs_str_from_c(cs_float_cstr(v)); }
cs_string *cs_float_tostringf(float v, cs_string *f) { return cs_fmt1(0, 0, 0, v, 1, f); }
cs_string *cs_bool_tostring(int v) { return cs_str_from_c(v ? "True" : "False"); }

cs_string *cs_char_tostring(int c)
{
    cs_string *s = cs_str_alloc(1, 0);
    CS_SP(s)[0] = c;
    return s;
}

int cs_int_equals(int a, int b) { return a == b; }
int cs_int_hash(int a) { return a; }
int cs_int_compareto(int a, int b) { return a < b ? -1 : a > b; }
int cs_long_equals(cs_long a, cs_long b) { return a == b; }
int cs_long_hash(cs_long a) { return (int)a ^ (int)(a >> 16 >> 16); }
int cs_float_equals(float a, float b) { return a == b || (a != a && b != b); }
int cs_float_compareto(float a, float b) { return a < b ? -1 : a > b ? 1 : 0; }
int cs_float_isnan(float f) { return f != f; }
int cs_float_isinf(float f) { return f > 3.4028235e38f || f < -3.4028235e38f; }

float cs_math_round(float v)
{
    /* to even, as C# does */
    float f = floorf(v), d = v - f;
    if (d > 0.5f || (d == 0.5f && fmodf(f, 2.0f) != 0))
        f += 1;
    return f;
}

float cs_math_truncate(float v) { return v < 0 ? ceilf(v) : floorf(v); }

int cs_char_isdigit(int c) { return c >= '0' && c <= '9'; }
int cs_char_isupper(int c) { return c >= 'A' && c <= 'Z'; }
int cs_char_islower(int c) { return c >= 'a' && c <= 'z'; }
int cs_char_isletter(int c) { return cs_char_isupper(c) || cs_char_islower(c) || (c >= 192 && c <= 255 && c != 215 && c != 247); }
int cs_char_isletterordigit(int c) { return cs_char_isletter(c) || cs_char_isdigit(c); }
int cs_char_iswhitespace(int c) { return cs_isspace(c); }
int cs_char_ispunct(int c) { return (c >= 33 && c <= 47 && c != '$' && c != '+') || (c >= 58 && c <= 64 && c != '<' && c != '=' && c != '>') || c == '[' || c == '\\' || c == ']' || c == '_' || c == '{' || c == '}'; }

static int cs_parse_int(cs_string *s, int *out)
{
    int i = 0, n, neg = 0, any = 0;
    unsigned v = 0;
    if (!s)
        return 0;
    n = s->len;
    while (i < n && cs_isspace(CS_SP(s)[i]))
        i++;
    while (n > i && cs_isspace(CS_SP(s)[n - 1]))
        n--;
    if (i < n && (CS_SP(s)[i] == '-' || CS_SP(s)[i] == '+'))
        neg = CS_SP(s)[i++] == '-';
    for (; i < n; i++) {
        int c = CS_SP(s)[i];
        if (c < '0' || c > '9')
            return 0;
        if (v > 214748364u || (v == 214748364u && (unsigned)(c - '0') > (neg ? 8u : 7u)))
            return -1;
        v = v * 10 + (c - '0');
        any = 1;
    }
    if (!any)
        return 0;
    *out = neg ? (int)(0u - v) : (int)v;
    return 1;
}

int cs_int_parse(cs_string *s)
{
    int v = 0, r;
    if (!s)
        cs_fail(CS_K_ARGNULL, "Value cannot be null.");
    r = cs_parse_int(s, &v);
    if (r < 0)
        cs_fail(CS_K_OVERFLOW, "Value was either too large or too small for an Int32.");
    if (!r)
        cs_fail(CS_K_FORMAT, 0);
    return v;
}

int cs_int_tryparse(cs_string *s, int *out)
{
    int v = 0;
    if (cs_parse_int(s, &v) == 1) {
        *out = v;
        return 1;
    }
    *out = 0;
    return 0;
}

static int cs_parse_float(cs_string *s, float *out)
{
    int i = 0, n, neg = 0, digits = 0, e = 0, eneg = 0, ex = 0;
    float v = 0, scale = 1;
    if (!s)
        return 0;
    n = s->len;
    while (i < n && cs_isspace(CS_SP(s)[i]))
        i++;
    while (n > i && cs_isspace(CS_SP(s)[n - 1]))
        n--;
    if (i < n && (CS_SP(s)[i] == '-' || CS_SP(s)[i] == '+'))
        neg = CS_SP(s)[i++] == '-';
    while (i < n && CS_SP(s)[i] >= '0' && CS_SP(s)[i] <= '9') {
        v = v * 10 + (CS_SP(s)[i++] - '0');
        digits = 1;
    }
    if (i < n && CS_SP(s)[i] == '.') {
        i++;
        while (i < n && CS_SP(s)[i] >= '0' && CS_SP(s)[i] <= '9') {
            scale /= 10;
            v += (CS_SP(s)[i++] - '0') * scale;
            digits = 1;
        }
    }
    if (!digits)
        return 0;
    if (i < n && (CS_SP(s)[i] == 'e' || CS_SP(s)[i] == 'E')) {
        i++;
        if (i < n && (CS_SP(s)[i] == '-' || CS_SP(s)[i] == '+'))
            eneg = CS_SP(s)[i++] == '-';
        while (i < n && CS_SP(s)[i] >= '0' && CS_SP(s)[i] <= '9') {
            e = e * 10 + (CS_SP(s)[i++] - '0');
            ex = 1;
        }
        if (!ex)
            return 0;
        while (e-- > 0)
            v = eneg ? v / 10 : v * 10;
    }
    if (i != n)
        return 0;
    *out = neg ? -v : v;
    return 1;
}

float cs_float_parse(cs_string *s)
{
    float v = 0;
    if (!s)
        cs_fail(CS_K_ARGNULL, "Value cannot be null.");
    if (!cs_parse_float(s, &v))
        cs_fail(CS_K_FORMAT, 0);
    return v;
}

int cs_float_tryparse(cs_string *s, float *out)
{
    float v = 0;
    int r = cs_parse_float(s, &v);
    *out = r ? v : 0;
    return r;
}

int cs_bool_parse(cs_string *s)
{
    cs_string *t;
    if (!s)
        cs_fail(CS_K_ARGNULL, "Value cannot be null.");
    t = cs_str_tolower(cs_str_trim(s));
    if (t->len == 4 && !memcmp(CS_SP(t), "true", 4))
        return 1;
    if (t->len == 5 && !memcmp(CS_SP(t), "false", 5))
        return 0;
    cs_fail(CS_K_FORMAT, "String was not recognized as a valid Boolean.");
    return 0;
}

/* ---- boxes ---------------------------------------------------------------------------------- */

int cs_box_equals(cs_object *a, cs_object *b)
{
    int n;
    if (!b || a->t != b->t)
        return 0;
    n = a->t->size - 1;
    return memcmp((int *)a + 1, (int *)b + 1, n) == 0;
}

int cs_box_hash(cs_object *a)
{
    int n = a->t->size - 1, h = 0, i;
    for (i = 0; i < n; i++)
        h = h * 31 + ((int *)a)[1 + i];
    return h;
}

#define CS_BOXDEF(name, ty, tostr, label) \
    typedef struct { const cs_type *t; ty v; } cs_boxt_##name; \
    static cs_string *cs_box_##name##_ts(cs_object *o) { return tostr(((cs_boxt_##name *)o)->v); } \
    static const struct { cs_type t; void *s[3]; } cs_box_##name##_type = { \
        {CS_SYSTEM_OBJECT, label, sizeof(cs_boxt_##name), CS_BOX, 0, 0}, \
        {(void *)cs_box_##name##_ts, (void *)cs_box_equals, (void *)cs_box_hash}}; \
    cs_object *cs_box_##name(ty v) \
    { \
        cs_boxt_##name *b = (cs_boxt_##name *)cs_alloc_plain(sizeof(cs_boxt_##name)); \
        b->t = &cs_box_##name##_type.t; \
        b->v = v; \
        return (cs_object *)b; \
    } \
    cs_object *cs_box_##name##_tmp(ty v) \
    { \
        cs_boxt_##name *b = (cs_boxt_##name *)cs_tmp_alloc(sizeof(cs_boxt_##name)); \
        b->t = &cs_box_##name##_type.t; \
        b->v = v; \
        return (cs_object *)b; \
    } \
    const cs_type *cs_box_##name##_desc(void) { return &cs_box_##name##_type.t; } \
    ty cs_unbox_##name(cs_object *o) \
    { \
        if (!o || o->t != &cs_box_##name##_type.t) \
            cs_fail_cast(o, label); \
        return ((cs_boxt_##name *)o)->v; \
    }

CS_BOXDEF(bool, int, cs_bool_tostring, "System.Boolean")
CS_BOXDEF(sbyte, int, cs_int_tostring, "System.SByte")
CS_BOXDEF(byte, int, cs_int_tostring, "System.Byte")
CS_BOXDEF(short, int, cs_int_tostring, "System.Int16")
CS_BOXDEF(ushort, int, cs_int_tostring, "System.UInt16")
CS_BOXDEF(int, int, cs_int_tostring, "System.Int32")
CS_BOXDEF(uint, unsigned, cs_uint_tostring, "System.UInt32")
CS_BOXDEF(long, cs_long, cs_long_tostring, "System.Int64")
CS_BOXDEF(ulong, cs_ulong, cs_ulong_tostring, "System.UInt64")
CS_BOXDEF(char, int, cs_char_tostring, "System.Char")
CS_BOXDEF(float, float, cs_float_tostring, "System.Single")
CS_BOXDEF(double, float, cs_float_tostring, "System.Double")

/* ---- exceptions ------------------------------------------------------------------------------ */

cs_handler *cs_htop;
cs_object *cs_exc;

static cs_object *cs__mkexc(int kind, cs_string *msg);

cs_string *cs_exc_message(void *o)
{
    cs_exc_obj *e = (cs_exc_obj *)cs_nn(o);
    if (e->message)
        return e->message;
    {
        cs_sb sb;
        cs_sb_begin(&sb, 0);
        cs_sb_cstr(&sb, "Exception of type '", 0);
        cs_sb_cstr(&sb, ((cs_object *)o)->t->name, 0);
        cs_sb_cstr(&sb, "' was thrown.", 0);
        return cs_sb_end(&sb);
    }
}

cs_string *cs_exc_tostring(void *o)
{
    cs_sb sb;
    cs_sb_begin(&sb, 0);
    cs_sb_cstr(&sb, ((cs_object *)o)->t->name, 0);
    cs_sb_cstr(&sb, ": ", 0);
    cs_sb_str(&sb, cs_exc_message(o), 0);
    return cs_sb_end(&sb);
}

void cs_throw(cs_object *e)
{
    cs_handler *h;
    if (!e)
        e = cs__mkexc(CS_K_NULL, 0);
    if (!e) {
        cs_panic("Object reference not set to an instance of an object.", 0);
        return;
    }
    h = cs_htop;
    if (!h) {
        cs_sb sb;
        cs_sb_begin(&sb, 1);
        cs_sb_cstr(&sb, "Unhandled exception. ", 0);
        cs_sb_cstr(&sb, e->t->name, 0);
        cs_sb_cstr(&sb, ": ", 0);
        cs_sb_str(&sb, cs_exc_message(e), 0);
        cs_panic(0, cs_sb_end(&sb));
        return;
    }
    cs_exc = e;
    longjmp(h->jb, 1);
}

void cs_rethrow(cs_object *e)
{
    cs_throw(e);
}

/* a run-time error: an exception when a try may catch it, else the message */
static const char *const cs_kind_msgs[] = {
    "Exception of type 'System.Exception' was thrown.", "Index was outside the bounds of the array.",
    "Object reference not set to an instance of an object.", "Specified cast is not valid.",
    "Attempted to divide by zero.", "Out of memory.", "Value does not fall within the expected range.",
    "Specified argument was out of the range of valid values.",
    "Operation is not valid due to the current state of the object.",
    "The given key was not present in the dictionary.", "Input string was not in a correct format.",
    "Arithmetic operation resulted in an overflow.", "Specified method is not supported.",
    "Value cannot be null."
};

static void cs_fail(int kind, const char *msg)
{
    cs_string *m;
    if (!msg)
        msg = cs_kind_msgs[kind];
    m = cs_str_from_c(msg);
    if (cs_htop) {
        cs_object *e = cs__mkexc(kind, m);
        if (e)
            cs_throw(e);
    }
    {
        cs_sb sb;
        cs_sb_begin(&sb, 1);
        cs_sb_cstr(&sb, "Unhandled exception. ", 0);
        cs_sb_cstr(&sb, cs_kind_names[kind], 0);
        cs_sb_cstr(&sb, ": ", 0);
        cs_sb_cstr(&sb, msg, 0);
        cs_panic(0, cs_sb_end(&sb));
    }
}

/* multicast delegates: a list of delegates behind the type's _multi function */
static cs_delegate cs_dlg_list(cs_delegate *d, int n, void *multi)
{
    cs_delegate r;
    cs_dlist *l;
    int i;
    if (n == 0) {
        r.target = 0;
        r.fn = 0;
        return r;
    }
    if (n == 1)
        return d[0];
    l = (cs_dlist *)cs_alloc(1 + 2 * n);
    l->n = n;
    for (i = 0; i < n; i++)
        l->d[i] = d[i];
    r.target = l;
    r.fn = multi;
    return r;
}

static int cs_dlg_count(cs_delegate *a, void *multi)
{
    return !a->fn ? 0 : a->fn == multi ? ((cs_dlist *)a->target)->n : 1;
}

static cs_delegate *cs_dlg_items(cs_delegate *a, void *multi)
{
    return a->fn == multi ? ((cs_dlist *)a->target)->d : a;
}

cs_delegate cs_dlg_combine(cs_delegate a, cs_delegate b, void *multi)
{
    int na = cs_dlg_count(&a, multi), nb = cs_dlg_count(&b, multi), i;
    cs_delegate *all;
    cs_delegate r;
    if (!na)
        return b;
    if (!nb)
        return a;
    all = (cs_delegate *)malloc(2 * (na + nb));
    if (!all)
        cs_fail(CS_K_MEMORY, 0);
    for (i = 0; i < na; i++)
        all[i] = cs_dlg_items(&a, multi)[i];
    for (i = 0; i < nb; i++)
        all[na + i] = cs_dlg_items(&b, multi)[i];
    r = cs_dlg_list(all, na + nb, multi);
    free(all);
    return r;
}

/* a -= b: the last run of b's delegates in a goes */
cs_delegate cs_dlg_remove(cs_delegate a, cs_delegate b, void *multi)
{
    int na = cs_dlg_count(&a, multi), nb = cs_dlg_count(&b, multi), i, j;
    cs_delegate *ai, *bi;
    if (!na || !nb || nb > na)
        return a;
    ai = cs_dlg_items(&a, multi);
    bi = cs_dlg_items(&b, multi);
    for (i = na - nb; i >= 0; i--) {
        for (j = 0; j < nb; j++)
            if (ai[i + j].fn != bi[j].fn || ai[i + j].target != bi[j].target)
                break;
        if (j == nb) {
            cs_delegate *rest = (cs_delegate *)malloc(2 * (na - nb) + 2);
            cs_delegate r;
            int k = 0;
            if (!rest)
                cs_fail(CS_K_MEMORY, 0);
            for (j = 0; j < na; j++)
                if (j < i || j >= i + nb)
                    rest[k++] = ai[j];
            r = cs_dlg_list(rest, k, multi);
            free(rest);
            return r;
        }
    }
    return a;
}

void cs_switch_fail(void)
{
    cs_fail(CS_K_INVALIDOP, "Non-exhaustive switch expression failed to match its input.");
}

/* ---- the console ---------------------------------------------------------------------------- */

static int cs_row, cs_col;
static int cs_fg = 7, cs_bg = 0, cs_attr;
static const int cs_cga[16] = {
    0xFF000000, 0xFFAA0000, 0xFF00AA00, 0xFFAAAA00, 0xFF0000AA, 0xFFAA00AA, 0xFF0055AA, 0xFFAAAAAA,
    0xFF555555, 0xFFFF5555, 0xFF55FF55, 0xFFFFFF55, 0xFF5555FF, 0xFFFF55FF, 0xFF55FFFF, 0xFFFFFFFF
};

static void kb_probe(void);
static int kb_qn;

static void cs_con_init(void)
{
    int i;
    if (cs_con_used)
        return;
    cs_con_used = 1;
    v32_exit_prompt = 0;
    v32term_init();
    for (i = 0; i < 16; i++)
        v32term_palette[i] = cs_cga[i];
    v32term_paper = cs_cga[0];
    cs_attr = V32TERM_INK(7);
    for (i = 0; i < V32TERM_CELLS; i++)
        v32term_want[i] = ' ';
    clear_screen(v32term_paper);
    v32term_redraw();
    kb_probe();
    kb_qn = 0;
}

static void cs_scroll(void)
{
    int i;
    for (i = 0; i < V32TERM_CELLS - V32TERM_COLS; i++)
        v32term_want[i] = v32term_want[i + V32TERM_COLS];
    for (i = V32TERM_CELLS - V32TERM_COLS; i < V32TERM_CELLS; i++)
        v32term_want[i] = ' ' | cs_attr;
    v32term_dirty_all();
}

static void cs_newline(void)
{
    cs_col = 0;
    cs_row++;
    if (cs_row >= V32TERM_ROWS) {
        cs_scroll();
        cs_row = V32TERM_ROWS - 1;
    }
}

static void cs_putc(int c)
{
    if (c == '\n') {
        cs_newline();
        return;
    }
    if (c == '\r') {
        cs_col = 0;
        return;
    }
    if (c == '\t') {
        do
            cs_putc(' ');
        while (cs_col & 7);
        return;
    }
    if (cs_col >= V32TERM_COLS)
        cs_newline();
    if (c < 32 && (c < 17 || c > 20))
        c = ' ';
    if (c > 255)
        c = '?';
    v32term_set(cs_row, cs_col, c | cs_attr);
    cs_col++;
}

static void cs_con_cstr(const char *s)
{
    cs_con_init();
    while (*s)
        cs_putc(*s++);
}

void cs_con_ws(cs_string *s)
{
    int i;
    cs_con_init();
    if (s)
        for (i = 0; i < s->len; i++)
            cs_putc(CS_SP(s)[i]);
}

void cs_con_nl(void)
{
    cs_con_init();
    cs_newline();
}

void cs_con_wsl(cs_string *s) { cs_con_ws(s); cs_con_nl(); }

void cs_con_wo(cs_object *o)
{
    cs_sb sb;
    if (!o) {
        cs_con_init();
        return;
    }
    cs_sb_begin(&sb, 1);
    cs_sb_obj(&sb, o, 0, 0);
    cs_con_ws(cs_sb_end(&sb));
}

void cs_con_wol(cs_object *o) { cs_con_wo(o); cs_con_nl(); }
void cs_con_wi(int v) { cs_con_cstr(cs_int_cstr(v)); }
void cs_con_wil(int v) { cs_con_wi(v); cs_con_nl(); }
void cs_con_wu(unsigned v) { cs_con_cstr(cs_utoa(v, cs_numbuf + sizeof cs_numbuf)); }
void cs_con_wul(unsigned v) { cs_con_wu(v); cs_con_nl(); }
void cs_con_wl(cs_long v) { cs_con_cstr(cs_ll_cstr(v, 0)); }
void cs_con_wll(cs_long v) { cs_con_wl(v); cs_con_nl(); }
void cs_con_wf(float v) { cs_con_cstr(cs_float_cstr(v)); }
void cs_con_wfl(float v) { cs_con_wf(v); cs_con_nl(); }
void cs_con_wb(int v) { cs_con_cstr(v ? "True" : "False"); }
void cs_con_wbl(int v) { cs_con_wb(v); cs_con_nl(); }
void cs_con_wc(int c) { cs_con_init(); cs_putc(c); }
void cs_con_wcl(int c) { cs_con_wc(c); cs_con_nl(); }

void cs_con_clear(void)
{
    int i;
    cs_con_init();
    for (i = 0; i < V32TERM_CELLS; i++)
        v32term_want[i] = ' ' | cs_attr;
    v32term_dirty_all();
    cs_row = cs_col = 0;
}

void cs_con_setcursor(int x, int y)
{
    cs_con_init();
    if (x < 0 || x >= V32TERM_COLS || y < 0 || y >= V32TERM_ROWS)
        cs_fail(CS_K_RANGE, "The value must be greater than or equal to zero and less than the console's buffer size in that dimension.");
    cs_col = x;
    cs_row = y;
}

int cs_con_left(void) { return cs_col >= V32TERM_COLS ? V32TERM_COLS - 1 : cs_col; }
int cs_con_top(void) { return cs_row; }
int cs_con_getfg(void) { return cs_fg; }
int cs_con_getbg(void) { return cs_bg; }

void cs_con_setfg(int c)
{
    cs_con_init();
    cs_fg = c & 15;
    cs_attr = V32TERM_INK(cs_fg);
}

void cs_con_setbg(int c)
{
    cs_con_init();
    c &= 15;
    if (c != cs_bg) {
        /* one background for the whole screen: v32term draws every cell on the same paper */
        cs_bg = c;
        v32term_paper = cs_cga[c];
        v32term_redraw();
    }
}

void cs_con_resetcolor(void)
{
    cs_con_setfg(7);
    cs_con_setbg(0);
}

/* ---- keyboard ------------------------------------------------------------------------- */

/* A v32kbd keyboard on a gamepad port: the 11 gamepad controls are bits; Left|Right are a
 * strobe that alternates per event, Up = pressed, Down = released, the key is bits 4-10. */
static int kb_conn, kb_side, kb_page, kb_page_frame, kb_caps, kb_frame = -1;
static char kb_held[128];
#define CS_KQ 64
static int kb_q[CS_KQ];
static int kb_qhead;
static int gp_prev[11];
static int rep_key, rep_frame;

/* keys: a character, or 256 + a code for the arrows and such */
#define CS_KEY_UP (256 + 'H')
#define CS_KEY_DOWN (256 + 'P')
#define CS_KEY_LEFT (256 + 'K')
#define CS_KEY_RIGHT (256 + 'M')

static void kb_push(int k)
{
    if (kb_qn < CS_KQ) {
        kb_q[(kb_qhead + kb_qn) % CS_KQ] = k;
        kb_qn++;
    }
}

static int kb_pop(void)
{
    int k;
    if (kb_qn == 0)
        return 0;
    k = kb_q[kb_qhead];
    kb_qhead = (kb_qhead + 1) % CS_KQ;
    kb_qn--;
    return k;
}

static int kb_symbol(int key)
{
    int shift = kb_held[6] || kb_held[7];
    if (key >= 'a' && key <= 'z')
        return (shift != kb_caps) ? key - 32 : key;
    if (!shift)
        return key;
    switch (key) {
    case '1': return '!';
    case '2': return '@';
    case '3': return '#';
    case '4': return '$';
    case '5': return '%';
    case '6': return '^';
    case '7': return '&';
    case '8': return '*';
    case '9': return '(';
    case '0': return ')';
    case '-': return '_';
    case '=': return '+';
    case '[': return '{';
    case ']': return '}';
    case '\\': return '|';
    case ';': return ':';
    case '\'': return '"';
    case ',': return '<';
    case '.': return '>';
    case '/': return '?';
    case '`': return '~';
    }
    return key;
}

static int kb_translate(int key)
{
    switch (key) {
    case 1: return CS_KEY_UP;
    case 2: return CS_KEY_DOWN;
    case 3: return CS_KEY_LEFT;
    case 4: return CS_KEY_RIGHT;
    case 8: return 8;
    case 9: return 9;
    case 13: return 13;
    case 27: return 27;
    case 127: return 256 + 'S';
    }
    if (key >= 32 && key < 127)
        return kb_symbol(key);
    return 0;
}

static int cs_read_pad(int port, int *bits)
{
    int conn, sel = get_selected_gamepad();
    select_gamepad(port);
    conn = gamepad_is_connected();
    if (conn) {
        bits[0] = gamepad_left() > 0;
        bits[1] = gamepad_right() > 0;
        bits[2] = gamepad_up() > 0;
        bits[3] = gamepad_down() > 0;
        bits[4] = gamepad_button_start() > 0;
        bits[5] = gamepad_button_a() > 0;
        bits[6] = gamepad_button_b() > 0;
        bits[7] = gamepad_button_x() > 0;
        bits[8] = gamepad_button_y() > 0;
        bits[9] = gamepad_button_l() > 0;
        bits[10] = gamepad_button_r() > 0;
    }
    select_gamepad(sel);
    return conn;
}

static void kb_probe(void)
{
    int bits[11], raw = 0, i, side, key, was, frame = get_frame_counter();
    if (frame == kb_frame)
        return;
    kb_frame = frame;
    if (CS_KBD_PORT > 0) {
        was = kb_conn;
        for (i = 0; i < 11; i++)
            bits[i] = 0;
        kb_conn = cs_read_pad(CS_KBD_PORT, bits);
        if (kb_conn) {
            for (i = 0; i < 11; i++)
                raw |= bits[i] << i;
            if (!was) {
                kb_side = 0;
                kb_page = 0;
            }
            side = raw & 3;
            if (side != 0 && side != kb_side) {
                kb_side = side;
                key = (raw >> 4) & 127;
                if (kb_page) {
                    if (frame - kb_page_frame <= 30) {
                        int ch = kb_page == 30 ? key + 128 : key;
                        if (ch > 0)
                            kb_push(ch);
                        key = -1;
                    }
                    kb_page = 0;
                }
                if (key == 30 || key == 31) {
                    kb_page = key;
                    kb_page_frame = frame;
                } else if (key > 0) {
                    int pressed = (raw & 4) != 0;
                    kb_held[key] = pressed;
                    if (pressed) {
                        int k;
                        if (key == 5)
                            kb_caps = !kb_caps;
                        k = kb_translate(key);
                        if (k)
                            kb_push(k);
                        if (key >= 1 && key <= 4) {
                            rep_key = key;
                            rep_frame = frame;
                        }
                    }
                }
            }
            if (rep_key && rep_key < 100 && kb_held[rep_key] && frame - rep_frame > 20 &&
                ((frame - rep_frame) & 3) == 0 && kb_qn == 0)
                kb_push(kb_translate(rep_key));
        }
    }
    /* gamepad 0: the d-pad as arrows, A and START as Enter, B as Escape, X as Space */
    if (CS_KBD_PORT != 0) {
        static const int map[11] = {CS_KEY_LEFT, CS_KEY_RIGHT, CS_KEY_UP, CS_KEY_DOWN, 13, 13, 27, ' ', 0, 0, 0};
        int now[11];
        for (i = 0; i < 11; i++)
            now[i] = 0;
        if (cs_read_pad(0, now)) {
            for (i = 0; i < 11; i++) {
                if (now[i] && !gp_prev[i] && map[i]) {
                    kb_push(map[i]);
                    if (i < 4) {
                        rep_key = 100 + i;
                        rep_frame = frame;
                    }
                }
                gp_prev[i] = now[i];
            }
            if (rep_key >= 100 && now[rep_key - 100] && frame - rep_frame > 20 && ((frame - rep_frame) & 3) == 0 &&
                kb_qn == 0)
                kb_push(map[rep_key - 100]);
        }
    }
}

int cs_con_keyavailable(void)
{
    cs_con_init();
    kb_probe();
    if (!kb_qn) {
        cs_frame();
        kb_probe();
    }
    return kb_qn > 0;
}

/* Console.ReadKey: waits; arrows come back as the box-drawing-free codes 17..20 */
int cs_con_readkey(void)
{
    int k;
    cs_con_init();
    for (;;) {
        kb_probe();
        k = kb_pop();
        if (k) {
            switch (k) {
            case CS_KEY_UP: return 30;
            case CS_KEY_DOWN: return 31;
            case CS_KEY_LEFT: return 17;
            case CS_KEY_RIGHT: return 16;
            }
            return k >= 256 ? 0 : k == 13 ? '\n' : k;
        }
        cs_frame();
    }
}

static int cs_getkey_line(void)
{
    int k;
    kb_probe();
    if (CS_KBD_PORT > 0 && kb_conn) {
        for (;;) {
            k = kb_pop();
            if (k)
                return k >= 256 ? 0 : k;
            cs_frame();
            kb_probe();
        }
    }
    k = v32osk_getkey();
    if (k == '\n')
        k = 13;
    return k;
}

static int cs_line[256];
static int cs_line_len, cs_line_pos = -1;

static void cs_readline(void)
{
    int n = 0, k;
    for (;;) {
        if (cs_col < V32TERM_COLS)
            v32term_set(cs_row, cs_col, '_' | cs_attr);
        v32term_flush();
        k = cs_getkey_line();
        if (cs_col < V32TERM_COLS)
            v32term_set(cs_row, cs_col, ' ' | cs_attr);
        if (k == 13)
            break;
        if (k == 8 || k == 127) {
            if (n > 0) {
                n--;
                if (cs_col == 0 && cs_row > 0) {
                    cs_row--;
                    cs_col = V32TERM_COLS;
                }
                cs_col--;
                v32term_set(cs_row, cs_col, ' ' | cs_attr);
            }
            continue;
        }
        if (k == 27) {
            while (n > 0) {
                n--;
                cs_col--;
                v32term_set(cs_row, cs_col, ' ' | cs_attr);
            }
            continue;
        }
        if (k < 32 || k > 255 || n >= 255)
            continue;
        cs_line[n++] = k;
        cs_putc(k);
    }
    cs_line_len = n;
    cs_newline();
    v32term_flush();
}

cs_string *cs_con_readline(void)
{
    cs_con_init();
    cs_readline();
    cs_line_pos = -1;
    return cs_str_n(cs_line, cs_line_len);
}

/* Console.Read: one character of a line, '\n' at its end */
int cs_con_read(void)
{
    cs_con_init();
    if (cs_line_pos < 0) {
        cs_readline();
        cs_line_pos = 0;
    }
    if (cs_line_pos < cs_line_len)
        return cs_line[cs_line_pos++];
    cs_line_pos = -1;
    return '\n';
}

/* ---- video, gamepads, sound ------------------------------------------------------------------- */

#define CS_REG_PIX 1200

static int cs_region_min_x(void)
{
    asm { "in R0, GPU_RegionMinX" }
}

static int cs_region_min_y(void)
{
    asm { "in R0, GPU_RegionMinY" }
}

static int cs_pix_ready;

void cs_video_rect(int x, int y, int w, int h, int color)
{
    int tex = get_selected_texture(), reg = get_selected_region(), mc = get_multiply_color();
    if (w <= 0 || h <= 0)
        return;
    select_texture(-1);
    if (!cs_pix_ready) {
        int px, py;
        select_region(20);
        px = cs_region_min_x();
        py = cs_region_min_y();
        select_region(CS_REG_PIX);
        define_region(px + 1, py + 1, px + 1, py + 1, px + 1, py + 1);
        cs_pix_ready = 1;
    }
    select_region(CS_REG_PIX);
    set_multiply_color(color);
    set_drawing_scale((float)w, (float)h);
    draw_region_zoomed_at(x, y);
    set_drawing_scale(1, 1);
    set_multiply_color(mc);
    select_texture(tex);
    select_region(reg);
}

void cs_video_print(int x, int y, cs_string *s)
{
    int tex = get_selected_texture(), reg = get_selected_region();
    if (!s)
        return;
    select_texture(-1);
    print_at(x, y, (int *)s->p);
    select_texture(tex);
    select_region(reg);
}

/* A layer of tiles, as much of it as the screen shows. Each cell of the map is a region of the
 * selected texture, or negative for nothing; the map's point (camx, camy) is the screen's top
 * left corner. About 12 cycles a tile. */
void cs_video_tiles(cs_array *map, int cols, int camx, int camy, int tw, int th)
{
    int *row;
    int rows, x0, y0, x1, y1, n, sx, sy;
    if (!map)
        cs_fail(CS_K_NULL, 0);
    if (cols < 1 || tw < 1 || th < 1)
        cs_fail(CS_K_RANGE, "DrawTiles: the columns and the tile size must be at least 1.");
    rows = map->length / cols;
    x0 = camx > 0 ? camx / tw : 0;
    y0 = camy > 0 ? camy / th : 0;
    x1 = camx + 639 < 0 ? -1 : (camx + 639) / tw;
    y1 = camy + 359 < 0 ? -1 : (camy + 359) / th;
    if (x1 >= cols)
        x1 = cols - 1;
    if (y1 >= rows)
        y1 = rows - 1;
    n = x1 - x0 + 1;
    if (n < 1)
        return;
    sx = x0 * tw - camx;
    for (; y0 <= y1; y0++) {
        row = (int *)(map + 1) + y0 * cols + x0;
        sy = y0 * th - camy;
        asm {
            "mov R0, {sy}"
            "out GPU_DrawingPointY, R0"
            "mov R1, {row}"
            "mov R2, {sx}"
            "mov R3, {n}"
            "mov R4, {tw}"
            "_cs_tiles_next:"
            "mov R0, [R1]"
            "iadd R1, 1"
            "mov R5, R0"
            "ilt R5, 0"
            "jt R5, _cs_tiles_skip"
            "out GPU_SelectedRegion, R0"
            "out GPU_DrawingPointX, R2"
            "out GPU_Command, GPUCommand_DrawRegion"
            "_cs_tiles_skip:"
            "iadd R2, R4"
            "isub R3, 1"
            "jt R3, _cs_tiles_next"
        }
    }
}

void cs_set_blending(int mode) { set_blending_mode(mode); }

int cs_pad_connected(void) { return gamepad_is_connected() ? 1 : 0; }

static int cs_pad_count(int b)
{
    switch (b) {
    case 0: return gamepad_left();
    case 1: return gamepad_right();
    case 2: return gamepad_up();
    case 3: return gamepad_down();
    case 4: return gamepad_button_a();
    case 5: return gamepad_button_b();
    case 6: return gamepad_button_x();
    case 7: return gamepad_button_y();
    case 8: return gamepad_button_l();
    case 9: return gamepad_button_r();
    case 10: return gamepad_button_start();
    }
    return 0;
}

int cs_pad_held(int b) { return cs_pad_count(b) > 0; }
int cs_pad_pressed(int b) { return cs_pad_count(b) == 1; }
int cs_pad_released(int b) { return cs_pad_count(b) == -1; }

void cs_set_sound_loop(int on) { set_sound_loop(on ? true : false); }
int cs_channel_playing(int ch) { return get_channel_state(ch) == channel_playing; }

#ifdef CS_USE_SYNTH
void cs_synth_play(const int *c) { synth_play(c); }
void cs_synth_sfx(const int *c) { synth_sfx(c); }
void cs_synth_stop(const int *c) { synth_stop(c); }
void cs_synth_stop_music(void) { synth_stop_music(); }
int cs_synth_playing(const int *c) { return synth_playing(c); }
int cs_synth_music_playing(void) { return synth_music_playing(); }
void cs_synth_note(int v, const int *i, int n, int f, int vol) { synth_note(v, i, n, f, vol); }
void cs_synth_volume(int l) { synth_volume(l); }
void cs_synth_volume_music(int l) { synth_volume_music(l); }
void cs_synth_volume_sfx(int l) { synth_volume_sfx(l); }
void cs_synth_volume_voice(int v, int l) { synth_volume_voice(v, l); }
#else
static void cs_no_synth(void) { cs_panic("Synth needs a #tone file", 0); }
void cs_synth_play(const int *c) { (void)c; cs_no_synth(); }
void cs_synth_sfx(const int *c) { (void)c; cs_no_synth(); }
void cs_synth_stop(const int *c) { (void)c; cs_no_synth(); }
void cs_synth_stop_music(void) { cs_no_synth(); }
int cs_synth_playing(const int *c) { (void)c; cs_no_synth(); return 0; }
int cs_synth_music_playing(void) { cs_no_synth(); return 0; }
void cs_synth_note(int v, const int *i, int n, int f, int vol) { (void)v; (void)i; (void)n; (void)f; (void)vol; cs_no_synth(); }
void cs_synth_volume(int l) { (void)l; cs_no_synth(); }
void cs_synth_volume_music(int l) { (void)l; cs_no_synth(); }
void cs_synth_volume_sfx(int l) { (void)l; cs_no_synth(); }
void cs_synth_volume_voice(int v, int l) { (void)v; (void)l; cs_no_synth(); }
#endif

/* ---- start and end ------------------------------------------------------------------------- */

/* ---- the memory card ------------------------------------------------------------------------
 * MemoryCard keeps files on the card with v32cc's <v32card.h>: up to 16 files, named with up to
 * 24 characters, on a card signed with CS_SAVEID (the program's #saveid, else its #title, else
 * its file name). A file holds a magic word, a kind (1 int[], 2 string), a length, then the
 * words. Nothing here panics: a missing card or file gives false or null, and cs_card_error says
 * why the last save or load failed. What was saved is read back and compared. */
#ifdef CS_USE_CARD
#include <errno.h>
#include <sys/stat.h>
#include <v32card.h>

#ifndef CS_SAVEID
#define CS_SAVEID "V32CS"
#endif
#define CS_SAVE_MAGIC 0x56334353        /* "V3CS" */

static int cs_card_on;
static char cs_card_fname[V32CARD_NAME_LEN + 1];

/* CardError in Vircon32.cs */
enum { CS_CARD_OK, CS_CARD_NOCARD, CS_CARD_FOREIGN, CS_CARD_BADNAME, CS_CARD_FULL, CS_CARD_NOMEMORY, CS_CARD_NOTKEPT,
       CS_CARD_NOFILE };
static int cs_card_err;

int cs_card_error(void)
{
    return cs_card_err;
}

static int cs_card_fail(int why)
{
    cs_card_err = why;
    return 0;
}

static int cs_card_why(void)
{
    return cs_card_fail(errno == ENODEV ? CS_CARD_NOCARD : errno == EACCES ? CS_CARD_FOREIGN :
                        errno == ENOSPC ? CS_CARD_FULL : errno == ENOMEM ? CS_CARD_NOMEMORY : CS_CARD_NOTKEPT);
}

int cs_card_state(void)
{
    if (!cs_card_on) {
        v32_card_use(CS_SAVEID);
        cs_card_on = 1;
    }
    return v32_card_state();
}

int cs_card_connected(void)
{
    return cs_card_state() != V32CARD_NONE;
}

int cs_card_free(void)
{
    return cs_card_state() == V32CARD_NONE ? 0 : v32_card_free_words();
}

static const char *cs_card_name(cs_string *name)
{
    int i;
    if (!name || name->len < 1 || name->len > V32CARD_NAME_LEN)
        return NULL;
    for (i = 0; i < name->len; i++) {
        if (!name->p[i])
            return NULL;
        cs_card_fname[i] = name->p[i];
    }
    cs_card_fname[i] = 0;
    return cs_card_fname;
}

int cs_card_exists(cs_string *name)
{
    struct stat st;
    const char *n = cs_card_name(name);
    if (!n || cs_card_state() != V32CARD_READY)
        return 0;
    return stat(n, &st) == 0;
}

int cs_card_delete(cs_string *name)
{
    const char *n = cs_card_name(name);
    if (!n || cs_card_state() != V32CARD_READY)
        return 0;
    return remove(n) == 0;
}

static int *cs_card_read(cs_string *name, int kind, int *len);

static int cs_card_write(cs_string *name, int kind, const int *w, int len)
{
    const char *n = cs_card_name(name);
    FILE *f;
    int head[3], ok, i, state, *back;
    if (!n)
        return cs_card_fail(CS_CARD_BADNAME);
    state = cs_card_state();
    if (state == V32CARD_NONE)
        return cs_card_fail(CS_CARD_NOCARD);
    if (state == V32CARD_FOREIGN)
        return cs_card_fail(CS_CARD_FOREIGN);
    /* the C library builds the file in RAM and closing it writes it: when there is not enough, stop here, before
     * half a file replaces the one on the card */
    back = (int *)malloc(2 * len + 64);
    if (!back)
        return cs_card_fail(CS_CARD_NOMEMORY);
    free(back);
    errno = 0;
    f = fopen(n, "w");
    if (!f)                                     /* ENOSPC here: no RAM for the file's entry, the card was not asked yet */
        return errno == ENOSPC ? cs_card_fail(CS_CARD_NOMEMORY) : cs_card_why();
    head[0] = CS_SAVE_MAGIC;
    head[1] = kind;
    head[2] = len;
    ok = fwrite(head, sizeof(int), 3, f) == 3;
    if (len)
        ok = ok && (int)fwrite(w, sizeof(int), len, f) == len;
    if (!ok) {
        fclose(f);
        return cs_card_fail(CS_CARD_NOMEMORY);
    }
    if (fclose(f) != 0)
        return cs_card_why();
    /* a card that is not there any more, or an emulator that does not keep what is written, is not a save */
    back = cs_card_read(name, kind, &i);
    if (!back)
        return cs_card_fail(cs_card_err == CS_CARD_NOMEMORY ? CS_CARD_NOMEMORY : CS_CARD_NOTKEPT);
    ok = i == len;
    for (i = 0; ok && i < len; i++)
        if (back[i] != w[i])
            ok = 0;
    free(back);
    return ok ? !cs_card_fail(CS_CARD_OK) : cs_card_fail(CS_CARD_NOTKEPT);
}

/* the file's words after its header, in the temporary ring; NULL when it is not one of ours */
static int *cs_card_read(cs_string *name, int kind, int *len)
{
    const char *n = cs_card_name(name);
    FILE *f;
    int head[3], *w;
    int state;
    if (!n) {
        cs_card_fail(CS_CARD_BADNAME);
        return NULL;
    }
    state = cs_card_state();
    if (state != V32CARD_READY) {
        cs_card_fail(state == V32CARD_NONE ? CS_CARD_NOCARD : state == V32CARD_FOREIGN ? CS_CARD_FOREIGN : CS_CARD_NOFILE);
        return NULL;
    }
    errno = 0;
    f = fopen(n, "r");
    if (!f) {
        cs_card_fail(errno == ENOMEM ? CS_CARD_NOMEMORY : CS_CARD_NOFILE);
        return NULL;
    }
    cs_card_fail(CS_CARD_NOFILE);               /* until it proves to be one of ours */
    if (fread(head, sizeof(int), 3, f) != 3 || head[0] != CS_SAVE_MAGIC || head[1] != kind || head[2] < 0 ||
        head[2] > 262144) {
        fclose(f);
        return NULL;
    }
    w = (int *)malloc((head[2] + 1) * sizeof(int));
    if (!w) {
        cs_card_fail(CS_CARD_NOMEMORY);
        fclose(f);
        return NULL;
    }
    if ((int)fread(w, sizeof(int), head[2], f) != head[2]) {
        free(w);
        fclose(f);
        return NULL;
    }
    fclose(f);
    cs_card_fail(CS_CARD_OK);
    *len = head[2];
    return w;
}

int cs_card_save(cs_string *name, cs_array *data)
{
    if (!data)
        return 0;
    if (data->esize != 1)
        return 0;
    return cs_card_write(name, 1, (const int *)(data + 1), data->length);
}

cs_array *cs_card_load(cs_string *name)
{
    int len, *w = cs_card_read(name, 1, &len);
    cs_array *a;
    if (!w)
        return NULL;
    a = cs_newarr(len, 1);
    memcpy((int *)(a + 1), w, len * sizeof(int));
    free(w);
    return a;
}

int cs_card_savetext(cs_string *name, cs_string *text)
{
    if (!text)
        return 0;
    return cs_card_write(name, 2, (const int *)text->p, text->len);
}

cs_string *cs_card_loadtext(cs_string *name)
{
    int len, *w = cs_card_read(name, 2, &len);
    cs_string *s;
    if (!w)
        return NULL;
    s = cs_str_n(w, len);
    free(w);
    return s;
}
#endif

void cs_init(void)
{
    v32_exit_prompt = 0;
    cs_heap_init();
}

static void cs_wait_end(void)
{
    v32term_flush();
    kb_probe();
    kb_qn = 0;
    for (;;) {
        int b[11];
        cs_frame();
        kb_probe();
        if (kb_pop())
            break;
        b[4] = 0;
        if (cs_read_pad(0, b) && b[4])
            break;
    }
    cs_frame();
    v32_restart();
}

static void cs_panic(const char *what, cs_string *msg)
{
    cs_con_init();
    if (cs_col > 0)
        cs_newline();
    cs_attr = V32TERM_INK(12);
    if (what)
        cs_con_cstr(what);
    if (msg)
        cs_con_ws(msg);
    cs_newline();
    cs_attr = V32TERM_INK(14);
    cs_con_cstr("Press any key to continue");
    cs_wait_end();
}

void cs_exit(int code)
{
    (void)code;
    cs_end();
}

void cs_end(void)
{
    if (cs_con_used) {
        int a = cs_attr;
        if (cs_col > 0)
            cs_newline();
        cs_attr = V32TERM_INK(14);
        cs_con_cstr("Press any key to continue");
        cs_attr = a;
        cs_wait_end();
    }
    /* a program that never used the console: keep its last frame on the screen */
    for (;;)
        cs_frame();
}
