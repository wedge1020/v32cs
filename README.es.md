[English](README.md) | **Español** | [Français](README.fr.md) <!-- langlinks -->

# v32cs

v32cs es C# para la consola Vircon32. El comando `v32cs` convierte archivos `.cs` en C, y v32cc
(`--hosted`) y v32as lo llevan el resto del camino, como con V32BASIC. Las clases, interfaces,
structs, enums, propiedades, genéricos, delegados y lambdas, eventos, expresiones y patrones
switch, la interpolación de cadenas, y `List`, `Dictionary`, `Queue`, `Stack` y `StringBuilder`
funcionan como en C#. El espacio de nombres `Vircon32` llega a la consola: texturas y sprites, los
mandos, sonidos, música V32SYNTH, el temporizador de fotogramas y la tarjeta de memoria.

Como v32c++, deja las partes costosas tras interruptores: nada pasa por el recolector de basura salvo
que compiles con `--alloc=gc` (o uses una arena, `--alloc=arena`), y las excepciones están desactivadas
salvo que compiles con `--exceptions`. Lo predeterminado son objetos que viven hasta `v32.Delete`, y un
`throw` que detiene el programa con su mensaje.

Versión: `20261224-dev` (consulta "Estado" más abajo).

```sh
make                                     # bin/v32cs
bin/v32cs hello.cs                       # hello.c
bin/v32cs hello.cs -o hello.vbin         # runs v32cc --hosted and v32as too
bin/v32cs game.cs -o obj/game.vbin --rom-xml=obj/game.xml   # packrom's definition, Make.sh and Make.bat
./Make.sh                                # the whole cartridge: bin/game.v32
make check                               # tests/run.sh: needs v32cc, v32as, v32sim (also beside it, as in v32tools)
make version [VERSION=YYYYMMDD-dev]      # show the version, or set it everywhere
make archive                             # ../v32cs-project-YYYYMMDD.zip
```

```csharp
#title "hello"
using System;
using System.Collections.Generic;

static class Program
{
    static void Main()
    {
        var names = new List<string> { "Ann", "Bo" };
        foreach (var n in names)
            Console.WriteLine($"Hello, {n}!");
    }
}
```

## Cómo encaja en la cadena de herramientas

| paso | herramienta | qué |
|---|---|---|
| 1 | `v32cs` | archivos `.cs` -> un `.c` (el programa y la biblioteca que usa, y luego `#include "csrt.c"`) |
| 2 | `v32cc --hosted -I <runtime dir>` | `.c` -> `.asm` |
| 3 | `v32as` | `.asm` -> `.vbin` |
| 4 | `packrom` | `.vbin` (y texturas y sonidos) -> cartucho `.v32` |

`-o x.asm` o `-o x.vbin` ejecuta los pasos 2 y 3 por ti (v32cc y v32as desde `$V32CC`/`$V32AS`,
junto a `v32cs`, o `PATH`). Con `-g`, los marcadores `#line` llevan las líneas de C# a la información
de depuración de v32cc, de modo que v32sim y v32prof informan `game.cs:LINE`. Las líneas de cartucho
(`#title`, `#version`, `#saveid`, `#texture`, `#sound`, `#tone`) funcionan como en v32cc y V32BASIC, y
`#tilemap Name "level.tmx"` da un mapa de Tiled como `Name[y, x]`, en ROM.

## Los documentos

- [docs/SUBSET.es.md](docs/SUBSET.es.md): "C# para Vircon32", el lenguaje: qué funciona, qué funciona
  de otra manera (una palabra de 32 bits por valor, `double` es `float`) y qué se deja fuera (LINQ,
  async, reflexión, tipos de valor anulables, tuplas).
- [docs/USAGE.es.md](docs/USAGE.es.md): el comando, el bucle de fotogramas de un juego, la memoria en
  un juego, la depuración, la tarjeta de memoria, la música, las pruebas.
- `man v32cs`: las opciones.

Este README, [docs/USAGE.es.md](docs/USAGE.es.md), [docs/SUBSET.es.md](docs/SUBSET.es.md) y la página de
manual también están en español y en francés (`README.es.md`, `README.fr.md`, `docs/*.es.md`,
`docs/*.fr.md`, `man/es/man1`, `man/fr/man1`); `make test` comprueba que las traducciones mantienen los
encabezados y los bloques de código de las páginas en inglés. CHANGELOG.md está solo en inglés.

## Costes que se activan o se desactivan a voluntad

- **Memoria**: `--alloc=malloc` (predeterminado) libera en `v32.Delete` (que llama a `Dispose()`, así
  que una `List` también libera su almacenamiento); `--alloc=arena` libera de una vez todo lo asignado
  desde una marca; `--alloc=gc` añade un recolector de marcado y barrido. v32cs avisa de las cadenas
  construidas en un bucle que nada libera.
- **Excepciones**: desactivadas; `--exceptions` añade una pila de manejadores con setjmp. `finally` y
  `using` funcionan en ambos casos.
- **Comprobaciones**: los límites de los arrays se comprueban (`--no-bounds-check` las quita); la
  división entera por cero se comprueba siempre, porque el hardware se detendría; null se comprueba
  donde el hardware no lo detectaría (`--null-checks` comprueba cada acceso).
- **Los genéricos** se expanden por tipo, como las plantillas de C++: rápido, a cambio de algo de
  tamaño de código.
- **`long`** es de 64 bits (`--long-long=64` de v32cc, que se pasa solo cuando el programa lo usa).

## Compilación e instalación

Necesitas un compilador de C99 y `make` (`gmake` en los BSD); v32cs no usa nada más que la biblioteca
de C.

```sh
make                      # bin/v32cs
make check                # the tests (needs v32cc, v32as, v32sim; V32CC, V32AS, V32SIM name them)
make test                 # the same when they are found, else only the translation to C
make install              # to your home folder: ~/bin/v32cs, ~/share/v32cs/lib, ~/man
make sysinstall           # to /usr/local, in the v32tools layout (sudo as needed)
make uninstall            # remove the home-folder install (sysuninstall: the /usr/local one)
make dist                 # v32cs-VERSION-OS-ARCH.zip, laid out for the v32tools folder
```

`make sysinstall` pone `v32cs` en `/usr/local/bin`, el entorno de ejecución y la biblioteca en
`/usr/local/Vircon32/v32tools/include/v32cs`, los documentos en `/usr/local/Vircon32/v32tools/docs/v32cs`
y la página de manual en `/usr/local/share/man` (`SYSPREFIX=` indica otro prefijo; `DESTDIR=` lo prepara
en un directorio de ensayo). `DEST_LANG=es` o `DEST_LANG=fr` (predeterminado `en`) instala los
documentos y la página de manual en español o en francés, con los nombres habituales:
`sudo make sysinstall DEST_LANG=es`. CMake instala las páginas traducidas junto a las inglesas
(`man/es/man1`, `man/fr/man1`, `README.es.md` ...).

CMake hace lo mismo:

```sh
cmake -S . -B build-cmake
cmake --build build-cmake
ctest --test-dir build-cmake    # the full suite only when v32cc, v32as, v32sim and python3 are found
sudo cmake --install build-cmake
cmake --build build-cmake --target uninstall
```

El zip de `make dist` se descomprime en la carpeta de v32tools (`/usr/local/Vircon32/v32tools`, o
`C:\Program Files\Vircon32\v32tools`): `v32cs`, `include/v32cs/` con el entorno de ejecución y la
biblioteca, `LICENSE` y `docs/v32cs/`. El programa encuentra su entorno de ejecución junto a sí mismo;
`v32cs --print-runtime-dir` muestra dónde (`V32CS_LIB` indica otro).

v32cs necesita v32cc 20261224-dev o posterior (`#tilemap`, `--long-long=64`, `<v32synth.h>`, malloc y free en modo
*hosted*, bloques asm con etiquetas).

## Estado

Temprano, pero ya usado para un juego completo (Embers of Qasira, un RPG): el subconjunto de
[docs/SUBSET.es.md](docs/SUBSET.es.md) funciona de principio a fin y está probado en v32sim
(`make check`: 42 comprobaciones). A continuación, más o menos en este orden: funciones locales, tipos
de valor anulables, tuplas, y luego un entorno de ejecución más pequeño para los programas que no usan
la pantalla de texto de la consola.

## Estructura

```
src/            lex.c parse.c sema.c expr.c emit.c scripts.c main.c util.c tmx.c (the translator, C99)
inc/            v32cs.h (shared declarations), emit_int.h (the code generator's)
lib/v32cs/      csrt.h csrt.c (the run time, compiled by v32cc);
                System.cs Collections.cs Vircon32.cs (the library, in C#, read with each program)
samples/        hello.cs; catch.cs (+ gfx/, sfx/: sprites, sounds, the best score on the memory card)
tests/          run.sh, feature tests, expected screens, gfx/, sfx/, tone/, maps/,
                mkcart.py (vbin + PNGs + WAVs -> cartridge; --blank-card for v32sim -M)
tests/mancheck.sh, tests/package_test.sh   lint the manual page; test an unpacked release zip
docs/           SUBSET.md (the language), USAGE.md (the workflow); *.es.md, *.fr.md: Spanish, French
man/man1/       v32cs.1 (man/es/man1, man/fr/man1: Spanish, French)
tests/checki18n.py   the translations keep pace with the English pages (make test, make check)
CMakeLists.txt, cmake/   the CMake build
.github/        workflows: ci.yml (each push), release-builds.yml (zips for every system)
```

## Licencia

BSD de 3 cláusulas (consulta LICENSE).
