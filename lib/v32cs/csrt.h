/* csrt.h -- the v32cs run-time library, declarations.
 *
 * Every C file v32cs writes starts with #include "csrt.h" and ends with #include "csrt.c":
 * the program and its run time are one translation unit for v32cc --hosted.
 *
 * Objects are C structs whose first word points to their type's descriptor (cs_type,
 * followed by the virtual method table). Strings are {t, len, p}, p 0-terminated, one
 * character per word. Arrays are a cs_array header followed by the elements. */
#ifndef CSRT_H
#define CSRT_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <math.h>
#include <video.h>
#include <input.h>
#include <audio.h>
#include <time.h>
#include <v32term.h>
#ifdef CS_USE_SYNTH
#include <v32synth.h>
#endif

/* C#'s long: 64 bits when v32cc runs with --long-long=64 (v32cs asks for it when the program
   uses long), else one word, so the run time builds without long long warnings */
#if defined(__V32CC_LONG_LONG__) && __V32CC_LONG_LONG__ == 64
typedef long long cs_long;
typedef unsigned long long cs_ulong;
#else
typedef int cs_long;
typedef unsigned cs_ulong;
#endif

#ifdef CS_HEAP_WORDS
#define CS_HEAP_WORDS_SET 1
#else
#define CS_HEAP_WORDS 1048576
#endif
#ifndef CS_TMP_WORDS
#define CS_TMP_WORDS 16384
#endif
#ifndef CS_KBD_PORT
#define CS_KBD_PORT 1
#endif

typedef struct cs_type cs_type;

typedef struct {
    const cs_type *iface;
    void *const *table;
} cs_ifent;

struct cs_type {
    const cs_type *parent;
    const char *name;
    int size;
    int flags;
    int niface;
    const cs_ifent *ifaces;
};

#define CS_IFACE 1
#define CS_STATIC 2
#define CS_EXC 4
#define CS_BOX 8

typedef struct {
    const cs_type *t;
} cs_object;

typedef struct {
    const cs_type *t;
    int len;
    const char *p;
} cs_string;

typedef struct {
    const cs_type *t;
    int length;
    int esize;
    int cols;                   /* a [,] array: the second dimension */
} cs_array;

typedef struct {
    void *target;
    void *fn;
} cs_delegate;
/* a multicast delegate's target: its delegates, in order (+= appends) */
typedef struct {
    int n;
    cs_delegate d[1];
} cs_dlist;
cs_delegate cs_dlg_combine(cs_delegate a, cs_delegate b, void *multi);
cs_delegate cs_dlg_remove(cs_delegate a, cs_delegate b, void *multi);

typedef struct cs_handler {
    struct cs_handler *prev;
    jmp_buf jb;
} cs_handler;

typedef struct {
    int *p;
    int len, cap;
    int tmp;
} cs_sb;

/* the virtual method table follows the descriptor */
#define CS_VT(o) ((void **)(((cs_object *)(o))->t + 1))

/* string literals share String's descriptor (declared by the program) */
#define cs_strlit_type (System_String_type.t)

extern cs_handler *cs_htop;
extern cs_object *cs_exc;
extern const cs_type cs_array_type;

void *cs_alloc(int words);
void *cs_alloc_plain(int words);
void *cs_tmp_alloc(int words);
/* Never come back (they throw, or stop the program). v32cc tells v32opt so, which can then keep
 * values in registers across everything that checks something: cs_ck, cs_nn, a division. */
#define CS_NORETURN __attribute__((noreturn, cold))
CS_NORETURN void cs_throw(cs_object *e);
CS_NORETURN void cs_rethrow(cs_object *e);
void *cs_nn(void *p);
CS_NORETURN void cs_divzero(void);
CS_NORETURN void cs_switch_fail(void);
cs_delegate cs_dn(cs_delegate d);
CS_NORETURN void cs_noreturn_value(void);
CS_NORETURN void cs_abstract_called(void);
CS_NORETURN void cs_fail_cast(cs_object *o, const char *to);

int cs_is(cs_object *o, const cs_type *t);
cs_object *cs_as(cs_object *o, const cs_type *t);
cs_object *cs_cast(cs_object *o, const cs_type *t);
void *const *cs_itab(cs_object *o, const cs_type *iface);

cs_array *cs_newarr(int n, int esize);
cs_array *cs_newarr2(int rows, int cols, int esize);
cs_array *cs_newarr_plain(int n, int esize);
cs_array *cs_newarr2_plain(int rows, int cols, int esize);
cs_array *cs_newarr_rom(const void *from, int n, int esize, int cols, int plain);
cs_array *cs_tmp_array(int n, int esize);
int cs_ck(cs_array *a, int i);
CS_NORETURN void cs_ck_fail(cs_array *a);
/* -O2 and -O3: a[i], checked, without a call unless the check fails: v32opt can keep the values around it in
 * registers.  (a length is never negative, so one unsigned comparison does) */
#define CS_AT(cast, arr, idx) (*({ cs_array *a_ = (cs_array *)(arr); int i_ = (idx); \
    if (!a_ || (unsigned)i_ >= (unsigned)a_->length) cs_ck_fail(a_); &(cast(a_ + 1))[i_]; }))
int cs_ck2(cs_array *a, int i, int j);
/* one index of a #tilemap, whose size is a constant */
int cs_ix(int i, int n);
#define CS_IX(i, n) ({ int i_ = (i); if ((unsigned)i_ >= (unsigned)(n)) cs_ck_fail(&cs_no_array); i_; })
extern cs_array cs_no_array;
int cs_ck3(cs_array *a, int i, int j, int k);
int cs_dim(cs_array *a, int d, int rank);        /* GetLength(d) */
float cs_float_bits(int b);                      /* an infinity or a NaN in a constant */

cs_string *cs_str_from_c(const char *s);
cs_string *cs_str_n(const int *p, int n);
int cs_str_at(cs_string *s, int i);
cs_string *cs_concat2(cs_string *a, cs_string *b);
int cs_str_eq(cs_string *a, cs_string *b);
int cs_deleq(cs_delegate a, cs_delegate b);
const char *cs_int_cstr(int v);

void cs_sb_begin(cs_sb *sb, int tmp);
void cs_sb_str(cs_sb *sb, cs_string *s, int align);
void cs_sb_cstr(cs_sb *sb, const char *s, int align);
void cs_sb_int(cs_sb *sb, int v, const char *fmt, int align);
void cs_sb_uint(cs_sb *sb, unsigned v, const char *fmt, int align);
void cs_sb_long(cs_sb *sb, cs_long v, int is_unsigned, const char *fmt, int align);
void cs_sb_float(cs_sb *sb, float v, const char *fmt, int align);
void cs_sb_bool(cs_sb *sb, int v, int align);
void cs_sb_char(cs_sb *sb, int c, int align);
void cs_sb_obj(cs_sb *sb, cs_object *o, const char *fmt, int align);
cs_string *cs_sb_end(cs_sb *sb);

/* boxed primitives */
#define CS_BOXDECL(name, ty) \
    cs_object *cs_box_##name(ty v); \
    cs_object *cs_box_##name##_tmp(ty v); \
    const cs_type *cs_box_##name##_desc(void); \
    ty cs_unbox_##name(cs_object *o);
CS_BOXDECL(bool, int)
CS_BOXDECL(sbyte, int)
CS_BOXDECL(byte, int)
CS_BOXDECL(short, int)
CS_BOXDECL(ushort, int)
CS_BOXDECL(int, int)
CS_BOXDECL(uint, unsigned)
CS_BOXDECL(long, cs_long)
CS_BOXDECL(ulong, cs_ulong)
CS_BOXDECL(char, int)
CS_BOXDECL(float, float)
CS_BOXDECL(double, float)
int cs_box_equals(cs_object *a, cs_object *b);
int cs_box_hash(cs_object *a);

void cs_init(void);
void cs_end(void);

#endif
