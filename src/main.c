/* main.c -- the v32cs command line.
 *
 *   v32cs [options] FILE.cs... [-o OUT]
 *
 * OUT ending in .c (the default, the first file's name with .c) is the C for v32cc. Ending
 * in .asm, v32cs also runs v32cc --hosted on it; ending in .vbin, v32as after that. */
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <limits.h>
#ifdef _WIN32
#include <windows.h>
#include <process.h>
#include <direct.h>
#else
#include <unistd.h>
#include <sys/wait.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include "v32cs.h"
#include "tmx.h"

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static const char *argv0;      /* for self_dir() where the system cannot say where we are */


/* a path made absolute, or NULL */
static char *abs_path(const char *p)
{
#ifdef _WIN32
    return _fullpath(NULL, p, 0);
#else
    return realpath(p, NULL);
#endif
}

/* the folder the v32cs binary is in (symbolic links resolved), or NULL */
static char *self_dir(void)
{
    char buf[PATH_MAX], *path = NULL, *slash;
#if defined(_WIN32)
    DWORD n = GetModuleFileNameA(NULL, buf, sizeof buf);
    if (n > 0 && n < sizeof buf)
        path = xstrdup(buf);
#elif defined(__APPLE__)
    uint32_t size = sizeof buf;
    if (_NSGetExecutablePath(buf, &size) == 0)
        path = abs_path(buf);
#else
    ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
    if (n > 0) {
        buf[n] = 0;
        path = xstrdup(buf);
    }
#endif
    /* elsewhere (the BSDs, Haiku): argv[0], as given or found in PATH */
    if (!path && argv0 && *argv0) {
        if (strchr(argv0, '/'))
            path = abs_path(argv0);
        else {
            const char *p = getenv("PATH");
            while (p && *p && !path) {
                const char *e = strchr(p, ':');
                size_t len = e ? (size_t)(e - p) : strlen(p);
                char *c = xprintf("%.*s/%s", (int)len, len ? p : ".", argv0);
                struct stat st;
                if (stat(c, &st) == 0 && S_ISREG(st.st_mode))
                    path = abs_path(c);
                free(c);
                p = e ? e + 1 : NULL;
            }
        }
    }
    if (!path)
        return NULL;
#ifdef _WIN32
    for (slash = path; *slash; slash++)
        if (*slash == '\\')
            *slash = '/';
#endif
    slash = strrchr(path, '/');
    if (!slash) {
        free(path);
        return NULL;
    }
    *slash = 0;
    return path;
}

static int is_file(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

static int is_dir(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

/* the run-time directory (csrt.h, csrt.c and the library's .cs files): $V32CS_LIB, else the
 * first of these, from the binary's folder, that holds csrt.h:
 *   ../lib/v32cs                       the source tree (bin/v32cs)
 *   include/v32cs                      a release zip / Windows v32tools folder (v32cs.exe beside include/)
 *   ../Vircon32/v32tools/include/v32cs `make sysinstall` (or install with PREFIX=) under any prefix
 *   ../share/v32cs/lib                 `make install` with no PREFIX (~/bin/v32cs)
 * then the folder it was built for (V32CS_LIBDIR), then the source tree's lib */
static char *find_runtime(void)
{
    static const char *const rel[] = {
        "../lib/v32cs", "include/v32cs", "../Vircon32/v32tools/include/v32cs", "../share/v32cs/lib"
    };
    const char *env = getenv("V32CS_LIB");
    char *dir, *c;
    size_t i;
    if (env && *env)
        return xstrdup(env);
    dir = self_dir();
    if (dir)
        for (i = 0; i < sizeof rel / sizeof rel[0]; i++) {
            c = xprintf("%s/%s", dir, rel[i]);
            if (is_file(xprintf("%s/csrt.h", c))) {
                char *r = abs_path(c), *q;   /* bin/../Vircon32/... -> /usr/local/Vircon32/... */
                if (!r)
                    return c;
                for (q = r; *q; q++)
                    if (*q == '\\')
                        *q = '/';
                return r;
            }
        }
#ifdef V32CS_LIBDIR
    if (is_file(V32CS_LIBDIR "/csrt.h"))
        return xstrdup(V32CS_LIBDIR);
#endif
    return xstrdup("lib/v32cs");
}

static char *find_tool(const char *given, const char *envname, const char *name)
{
    const char *env = getenv(envname);
    char *dir = self_dir(), *c;
    if (given)
        return xstrdup(given);
    if (env && *env)
        return xstrdup(env);
    if (dir) {
        c = xprintf("%s/%s", dir, name);
        if (is_file(c))
            return c;
#ifdef _WIN32
        c = xprintf("%s/%s.exe", dir, name);
        if (is_file(c))
            return c;
#endif
    }
    return xstrdup(name);   /* from PATH */
}

static int run(char **argv)
{
#ifdef _WIN32
    /* _spawnvp joins the arguments with spaces: quote those that need it (the C run time's rules) */
    Vec q = {0};
    intptr_t st;
    int i;
    for (i = 0; argv[i]; i++) {
        const char *a = argv[i], *p;
        Buf b = {0};
        int bs = 0;
        if (*a && !strpbrk(a, " \t\"")) {
            vec_push(&q, xstrdup(a));
            continue;
        }
        buf_putc(&b, '"');
        for (p = a; *p; p++) {
            if (*p == '\\') { bs++; buf_putc(&b, '\\'); continue; }
            if (*p == '"') { while (bs-- >= 0) buf_putc(&b, '\\'); }
            bs = 0;
            buf_putc(&b, *p);
        }
        while (bs-- > 0) buf_putc(&b, '\\');
        buf_putc(&b, '"');
        vec_push(&q, b.s);
    }
    vec_push(&q, NULL);
    st = _spawnvp(_P_WAIT, argv[0], (const char *const *)q.v);
    if (st < 0) {
        fprintf(stderr, "v32cs: cannot run %s\n", argv[0]);
        return 127;
    }
    return (int)st;
#else
    pid_t pid = fork();
    int st;
    if (pid < 0)
        fatal("cannot start %s", argv[0]);
    if (pid == 0) {
        execvp(argv[0], argv);
        fprintf(stderr, "v32cs: cannot run %s\n", argv[0]);
        _exit(127);
    }
    if (waitpid(pid, &st, 0) < 0)
        return 1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
#endif
}

/* makes the folders of a file's path that are missing (obj/ in -o obj/game.vbin) */
static void make_parent(const char *path)
{
    char *d = xstrdup(path), *p;
    for (p = d + 1; *p; p++)
        if (*p == '/') {
            *p = 0;
            if (!is_dir(d))
#ifdef _WIN32
                _mkdir(d);
#else
                mkdir(d, 0777);
#endif
            *p = '/';
        }
    free(d);
}

/* the folder of a path, resolved; NULL if it cannot be */
static char *real_dir(const char *path)
{
    const char *slash = strrchr(path, '/');
    char *d = slash ? xprintf("%.*s", (int)(slash - path) + (slash == path), path) : xstrdup(".");
    char *r = abs_path(d);
    free(d);
    return r;
}


static void usage(FILE *f)
{
    fputs("Usage: v32cs [options] FILE.cs...\n"
          "  Translates a C# program (the subset in docs/SUBSET.md) to C for v32cc --hosted,\n"
          "  and on request compiles and assembles it (man v32cs, docs/USAGE.md).\n"
          "\n"
          "Output:\n"
          "  -o FILE            FILE.c: the C (the default is the first file's name with .c)\n"
          "                     FILE.asm: also run v32cc --hosted\n"
          "                     FILE.vbin: also run v32cc and v32as\n"
          "  -g                 #line markers to the .cs sources (on by default with .c\n"
          "                     output) and v32cc -g / v32as -g on the later steps\n"
          "  --no-line-markers  no #line markers\n"
          "  --keep-c           keep the .c file when the output is .asm or .vbin\n"
          "  --cc=PATH          v32cc to run (default: $V32CC, beside v32cs, or PATH)\n"
          "  --as=PATH          v32as to run (default: $V32AS, beside v32cs, or PATH)\n"
          "  --cc-opt=OPT       pass OPT to v32cc (repeatable)\n"
          "  -O1 -O2 -O3 -Os    with .asm or .vbin output: optimize the assembly with v32opt (-O is\n"
          "                     -O2; -O0, the default, does not run it)\n"
          "  --opt=PATH         v32opt to run (default: $V32OPT, beside v32cs, or PATH)\n"
          "  --rom-xml=FILE     with .asm or .vbin output: have v32cc write packrom's ROM\n"
          "                     definition (#title, #version, #texture and #sound files)\n"
          "                     to FILE, and write Make.sh and Make.bat beside the program\n"
          "  --no-build-scripts with --rom-xml: do not write Make.sh and Make.bat\n"
          "\n"
          "Memory and errors (off unless asked for, as in v32c++):\n"
          "  --alloc=malloc     objects come from malloc and live until v32.Delete (default)\n"
          "  --alloc=arena      objects come from one block, freed by v32.ArenaRelease\n"
          "  --alloc=gc         a mark-and-sweep garbage collector frees unreachable objects\n"
          "  --heap-words=N     words for the arena or the collector's heap (default: all of the free\n"
          "                     memory but 131072 words kept for the C library)\n"
          "  --gc-threshold=N   collect after N words allocated (default: a quarter of the heap)\n"
          "  --exceptions       try/catch works; without it, throw stops the program with\n"
          "                     its message, and try/catch is an error (finally and using\n"
          "                     work either way)\n"
          "  --no-bounds-check  index arrays without checks: faster, unsafe\n"
          "  --null-checks      check every member access for null (default: only calls\n"
          "                     the hardware would not catch)\n"
          "  --kbd-port=N       gamepad port of the v32kbd keyboard (default 2, the third gamepad; 0: none)\n"
          "\n"
          "Source:\n"
          "  #tilemap NAME \"level.tmx\" [\"Layer\"]\n"
          "                     a layer of a Tiled map in ROM, read as NAME[y, x]\n"
          "  -DNAME             define NAME for #if (V32CS and VIRCON32 always are, and\n"
          "                     V32CS_EXCEPTIONS, V32CS_GC, V32CS_ARENA, V32CS_MALLOC by mode)\n"
          "\n"
          "Diagnostics:\n"
          "  -Werror            treat warnings as errors\n"
          "  -w                 no warnings\n"
          "  -Wno-alloc         no warnings about allocations that leak with --alloc=malloc\n"
          "  --version          print the version\n"
          "  --print-runtime-dir  print the folder of the run time (csrt.h, csrt.c, the\n"
          "                     library's .cs files) and exit\n"
          "  --help             this text\n",
          f);
}

static int ends_with(const char *s, const char *suf)
{
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && strcmp(s + a - b, suf) == 0;
}

static char *replace_ext(const char *path, const char *ext)
{
    const char *slash = strrchr(path, '/');
    const char *dot = strrchr(path, '.');
    size_t n = (dot && (!slash || dot > slash)) ? (size_t)(dot - path) : strlen(path);
    return xprintf("%.*s%s", (int)n, path, ext);
}

/* #tilemap: the program needs the map's size while it is translated, so the file is read here
 * (from the folder of the .cs file, like the other hints' files); v32cc reads it again for the tiles */
static void read_maps(void)
{
    int i, k;
    for (i = 0; i < g_hints.n; i++) {
        Hint *h = g_hints.v[i];
        const char *src, *slash;
        char *path, error[512];
        TmxLayer map;
        if (h->kind != 'm')
            continue;
        for (k = 0; k < g_hints.n; k++) {
            Hint *o = g_hints.v[k];
            if (k != i && !strcmp(o->name, h->name) && (o->kind != 'm' || k < i))
                break;
        }
        if (k < g_hints.n) {
            error_at(h->line, "#tilemap: there is already a hint called %s", h->name);
            continue;
        }
        src = line_file(h->line);
        slash = strrchr(src, '/');
#ifdef _WIN32
        if (strrchr(src, '\\') > slash)
            slash = strrchr(src, '\\');
#endif
        if (h->file[0] == '/' || (h->file[0] && h->file[1] == ':') || !slash)
            path = h->file;
        else
            path = xprintf("%.*s%s", (int)(slash - src) + 1, src, h->file);
        if (tmx_read(path, h->layer, &map, error, sizeof error)) {
            error_at(h->line, "#tilemap: %s", error);
            continue;
        }
        if (map.flipped > 0)
            warn_at(h->line, "#tilemap \"%s\": flip marks dropped; %d tiles", h->file, map.flipped);
        h->width = map.width;
        h->height = map.height;
        h->tile_width = map.tile_width;
        h->tile_height = map.tile_height;
        tmx_free(&map);
    }
}

/* #texture and #sound name files from the folder of the .cs file they are in; v32cc looks
 * for them beside the C file. Where the two folders differ, make the name absolute. */
static void hint_paths(const char *cfile)
{
    char *dc = real_dir(cfile);
    int i;
    for (i = 0; i < g_hints.n; i++) {
        Hint *h = g_hints.v[i];
        char *dh;
        if (h->file[0] == '/' || (h->file[0] && h->file[1] == ':')) {
            h->path = h->file;
            continue;
        }
        dh = real_dir(line_file(h->line));
        h->path = dh && dc && strcmp(dh, dc) != 0 ? xprintf("%s/%s", dh, h->file) : h->file;
        free(dh);
    }
    for (i = 0; i < g_hints.n; i++) {       /* v32cc takes forward slashes on every system */
        Hint *h = g_hints.v[i];
        char *s;
        if (h->kind != 'm')
            continue;
        h->path = xstrdup(h->path ? h->path : h->file);
        for (s = h->path; *s; s++)
            if (*s == '\\')
                *s = '/';
    }
    free(dc);
}

static void load(Program *prog, const char *path, int is_lib)
{
    long len;
    char *src = read_file(path, &len);
    TokList toks = {0};
    int file;
    if (!src)
        fatal("cannot read %s", path);
    file = add_file(path);
    lex_file(src, file, &toks, is_lib);
    if (g_errors)
        return;
    vec_push(&prog->files, parse_file(&toks, is_lib));
}

static const char *const lib_files[] = {"System.cs", "Collections.cs", "Vircon32.cs"};

int main(int argc, char **argv)
{
    const char *out = NULL, *cc = NULL, *as = NULL, *romxml = NULL, *opt = NULL, *level = NULL;
    Vec ins = {0}, ccopts = {0}, passed = {0}, tex0 = {0}, snd0 = {0};
    int i, debug = 0, keep_c = 0, no_markers = 0;
    char *cfile, *rt;
    Program *prog;
    FILE *f;
    int want_asm, want_vbin, scripts = 1;

    argv0 = argv[0];
    g_opts.heap_words = 0;
    g_opts.gc_threshold = 0;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) {
            usage(stdout);
            return 0;
        } else if (!strcmp(a, "--version")) {
            printf("v32cs %s\n", V32CS_VERSION);
            return 0;
        } else if (!strcmp(a, "--print-runtime-dir")) {
            puts(find_runtime());
            return 0;
        } else if (!strcmp(a, "-o")) {
            if (++i >= argc)
                fatal("-o needs a file name");
            out = argv[i];
        } else if (!strcmp(a, "-g"))
            debug = 1;
        else if (!strcmp(a, "--build-scripts"))
            scripts = 1;
        else if (!strcmp(a, "--no-build-scripts"))
            scripts = 0;
        else if (!strcmp(a, "--no-line-markers"))
            no_markers = 1;
        else if (!strcmp(a, "--keep-c"))
            keep_c = 1;
        else if (!strcmp(a, "--alloc=malloc"))
            g_opts.alloc = ALLOC_MALLOC;
        else if (!strcmp(a, "--alloc=arena"))
            g_opts.alloc = ALLOC_ARENA;
        else if (!strcmp(a, "--alloc=gc"))
            g_opts.alloc = ALLOC_GC;
        else if (!strncmp(a, "--alloc=", 8))
            fatal("--alloc takes malloc, arena or gc");
        else if (!strncmp(a, "--heap-words=", 13))
            g_opts.heap_words = atoi(a + 13);
        else if (!strncmp(a, "--gc-threshold=", 15))
            g_opts.gc_threshold = atoi(a + 15);
        else if (!strcmp(a, "--exceptions"))
            g_opts.exceptions = 1;
        else if (!strcmp(a, "--no-exceptions"))
            g_opts.exceptions = 0;
        else if (!strcmp(a, "--bounds-check"))
            g_opts.bounds_check = 1;
        else if (!strcmp(a, "--no-bounds-check"))
            g_opts.bounds_check = 0;
        else if (!strcmp(a, "--null-checks"))
            g_opts.null_checks = 1;
        else if (!strncmp(a, "--kbd-port=", 11))
            g_opts.kbd_port = atoi(a + 11);
        else if (!strncmp(a, "--cc=", 5))
            cc = a + 5;
        else if (!strcmp(a, "-O") || !strcmp(a, "-O2"))
            level = "-O2", g_opts.inline_checks = 1;
        else if (!strcmp(a, "-O0"))
            level = NULL, g_opts.inline_checks = 0;
        else if (!strcmp(a, "-O1") || !strcmp(a, "-O3") || !strcmp(a, "-Os"))
            level = a, g_opts.inline_checks = !strcmp(a, "-O3");
        else if (!strncmp(a, "--opt=", 6))
            opt = a + 6;
        else if (!strncmp(a, "--as=", 5))
            as = a + 5;
        else if (!strncmp(a, "--rom-xml=", 10)) {
            romxml = a + 10;
            if (!*romxml)
                fatal("--rom-xml needs a file name: --rom-xml=game.xml");
        } else if (!strncmp(a, "--cc-opt=", 9))
            vec_push(&ccopts, (void *)(a + 9));
        else if (!strncmp(a, "-D", 2) && a[2])
            vec_push(&g_defines, xstrdup(a + 2));
        else if (!strcmp(a, "-Werror"))
            g_warn_error = 1;
        else if (!strcmp(a, "-w"))
            g_warnings_off = 1;
        else if (!strcmp(a, "-Wno-alloc"))
            g_warn_alloc = 0;
        else if (a[0] == '-' && a[1]) {
            fprintf(stderr, "v32cs: unknown option %s\n", a);
            usage(stderr);
            return 2;
        } else
            vec_push(&ins, (void *)a);
    }
    if (!ins.n) {
        usage(stderr);
        return 2;
    }
    if (g_opts.kbd_port < 0 || g_opts.kbd_port > 3)
        fatal("--kbd-port takes 0 to 3");
    if (g_opts.heap_words && (g_opts.heap_words < 1024 || g_opts.heap_words > 3000000))
        fatal("--heap-words takes 1024 to 3000000");
    if (g_opts.gc_threshold < 0)
        fatal("--gc-threshold cannot be negative");
    if (!out)
        out = replace_ext(ins.v[0], ".c");
    /* the options Make.sh passes on: all but the files and what the script sets itself */
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        int k, is_in = 0;
        if (!strcmp(a, "-o")) {
            i++;
            continue;
        }
        for (k = 0; k < ins.n; k++)
            if (a == ins.v[k])
                is_in = 1;
        if (is_in || !strncmp(a, "--rom-xml=", 10) || !strcmp(a, "--build-scripts") ||
            !strcmp(a, "--no-build-scripts") || !strcmp(a, "--keep-c") ||
            (a[0] == '-' && a[1] == 'O') || !strncmp(a, "--opt=", 6))   /* the scripts run v32opt themselves */
            continue;
        vec_push(&passed, (void *)a);
    }
    want_vbin = ends_with(out, ".vbin");
    want_asm = want_vbin || ends_with(out, ".asm");
    if (!want_asm && !ends_with(out, ".c"))
        fatal("the output must end in .c, .asm or .vbin: %s", out);
    if (romxml && !want_asm)
        fatal("--rom-xml needs .asm or .vbin output (with .c output, give v32cc --rom-xml yourself)");
    g_opts.line_markers = 1;
    if (no_markers)
        g_opts.line_markers = 0;
    else if (want_asm && !debug)
        g_opts.line_markers = 0;     /* without -g, plain C lines are as good */
    {
        const char *in = ins.v[0], *slash = strrchr(in, '/');
        g_opts.src_name = slash ? slash + 1 : in;
    }

    vec_push(&g_defines, "V32CS");
    vec_push(&g_defines, "VIRCON32");
    if (g_opts.exceptions)
        vec_push(&g_defines, "V32CS_EXCEPTIONS");
    vec_push(&g_defines, g_opts.alloc == ALLOC_GC ? "V32CS_GC" : g_opts.alloc == ALLOC_ARENA ? "V32CS_ARENA" : "V32CS_MALLOC");

    rt = find_runtime();
    prog = xcalloc(1, sizeof *prog);
    for (i = 0; i < (int)(sizeof lib_files / sizeof lib_files[0]); i++) {
        char *p = xprintf("%s/%s", rt, lib_files[i]);
        if (!is_file(p))
            fatal("cannot find the library (%s); set V32CS_LIB", p);
        load(prog, p, 1);
    }
    g_nlib = g_nfiles;
    if (g_errors)
        fatal("the library in %s has errors", rt);
    for (i = 0; i < ins.n; i++)
        load(prog, ins.v[i], 0);
    if (g_errors)
        return 1;
    read_maps();
    if (g_errors)
        return 1;
    sema_program(prog);
    if (g_errors)
        return 1;

    cfile = want_asm ? replace_ext(out, ".c") : xstrdup(out);
    make_parent(cfile);
    if (romxml)
        make_parent(romxml);
    for (i = 0; i < g_hints.n; i++) {
        Hint *h = g_hints.v[i];
        if (h->kind == 't')
            vec_push(&tex0, h->file);
        else if (h->kind == 's')
            vec_push(&snd0, h->file);
    }
    hint_paths(cfile);
    f = fopen(cfile, "w");
    if (!f)
        fatal("cannot write %s", cfile);
    emit_program(prog, f);
    if (fclose(f) != 0 || g_errors) {
        remove(cfile);
        return 1;
    }
    if (!want_asm)
        return 0;

    {
        char *asmfile = want_vbin ? replace_ext(out, ".asm") : xstrdup(out);
        char *args[64];
        int n = 0, rc, k;
        if (!is_dir(rt))
            fatal("cannot find the run-time library (csrt.h); set V32CS_LIB");
        args[n++] = find_tool(cc, "V32CC", "v32cc");
        args[n++] = "--hosted";
        if (prog->uses_long)
            args[n++] = "--long-long=64";
        args[n++] = "-I";
        args[n++] = rt;
        if (debug)
            args[n++] = "-g";
        if (level)
            args[n++] = "--emit-hints";
        if (romxml) {
            args[n++] = "--rom-xml";
            args[n++] = (char *)romxml;
            args[n++] = "--no-build-scripts";
        }
        for (k = 0; k < ccopts.n && n < 56; k++)
            args[n++] = ccopts.v[k];
        args[n++] = cfile;
        args[n++] = "-o";
        args[n++] = asmfile;
        args[n] = NULL;
        rc = run(args);
        if (!keep_c)
            remove(cfile);
        if (rc != 0)
            return rc;
        if (level) {
            /* (the ROM definition is named after v32cc's output, so that keeps the real name) */
            char *plain = xprintf("%s.unopt.asm", replace_ext(asmfile, ""));
            remove(plain);
            if (rename(asmfile, plain) != 0)
                fatal("cannot rename %s to %s", asmfile, plain);
            n = 0;
            args[n++] = find_tool(opt, "V32OPT", "v32opt");
            args[n++] = (char *)level;
            args[n++] = plain;
            args[n++] = "-o";
            args[n++] = asmfile;
            args[n] = NULL;
            rc = run(args);
            remove(plain);
            if (rc != 0)
                return rc;
        }
        if (romxml && scripts) {
            tex0.n = 0;
            for (i = 0; i < g_hints.n; i++)
                if (((Hint *)g_hints.v[i])->kind == 't')
                    vec_push(&tex0, script_file(g_hints.v[i], ins.v[0]));
            write_build_scripts(ins.v[0], &ins, &passed, &tex0, &snd0, romxml, debug);
        }
        if (!want_vbin)
            return 0;
        n = 0;
        args[n++] = find_tool(as, "V32AS", "v32as");
        if (debug)
            args[n++] = "-g";
        args[n++] = asmfile;
        args[n++] = "-o";
        args[n++] = (char *)out;
        args[n] = NULL;
        return run(args);
    }
}
