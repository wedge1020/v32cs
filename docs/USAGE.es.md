[English](USAGE.md) | **Español** | [Français](USAGE.fr.md) <!-- langlinks -->

# Uso de v32cs

v32cs convierte C# en C para v32cc. Esta página trata del comando y del flujo de trabajo: construir un
cartucho, el bucle de fotogramas de un juego, la gestión de la memoria, la depuración y las llamadas a
C. El lenguaje en sí está en [SUBSET.es.md](SUBSET.es.md).

## De .cs a cartucho

| paso | herramienta | qué |
|---|---|---|
| 1 | `v32cs` | archivos `.cs` -> un `.c` (el programa, y luego `#include "csrt.c"`) |
| 2 | `v32cc --hosted -I <runtime dir>` | `.c` -> `.asm` |
| 3 | `v32as` | `.asm` -> `.vbin` |
| 4 | `png2vircon`, `wav2vircon`, `packrom` | texturas, sonidos y el cartucho `.v32` |

`-o game.asm` o `-o game.vbin` ejecuta los pasos 2 y 3 por ti, con v32cc y v32as tomados de `--cc` y
`--as`, de `$V32CC` y `$V32AS`, de la carpeta en la que está v32cs, o de `PATH`. v32cs añade lo que
v32cc necesita: `--hosted`, la carpeta del entorno de ejecución y `--long-long=64` cuando el programa
usa `long`.

```sh
v32cs hello.cs                          # hello.c, to read or to build by hand:
v32cc --hosted -I "$(v32cs --print-runtime-dir)" hello.c -o hello.asm
v32as hello.asm -o hello.vbin

v32cs hello.cs -o hello.vbin            # the same in one step
```

`-O1`, `-O2`, `-O3` o `-Os` (`-O` es `-O2`) pasa el ensamblador por v32opt por el camino, que se
encuentra como los demás (`--opt`, `$V32OPT`). Los scripts de compilación hacen ellos mismos un gemelo
optimizado del cartucho, así que estas opciones no se les transmiten.

`-O3` es la opción para un juego: *Embers of Qasira* necesita un 22 % menos de ciclos con ella en su último
combate (un 12 % con `-O2`), y el programa no ocupa más. `-O2` y `-O3` además comprueban el índice de un
array en el propio código en vez de llamar a la biblioteca; `-O1` y `-Os` mantienen la llamada, que ocupa
menos. No hay que escribir nada en el código C# para esto: las pistas que lee v32opt vienen de v32cc y de
la biblioteca.

Para un juego con imágenes y sonidos, deja que v32cs escriba la definición de la ROM y los scripts de
compilación:

```sh
v32cs catch.cs -o obj/catch.vbin --rom-xml=obj/catch.xml
./Make.sh                               # Windows: Make.bat; the cartridge is bin/catch.v32
```

`Make.sh` y `Make.bat` vuelven a ejecutar v32cs (con las opciones que diste), convierten cada archivo
de `#texture` y de `#sound`, y ejecutan packrom. Edita los archivos `.cs`, no los scripts: v32cs los
reescribe en cada ejecución con `--rom-xml`, y nunca reemplaza un script que no haya escrito él.
`--no-build-scripts` no escribe ninguno.

Varios archivos forman un solo programa: `v32cs main.cs player.cs level.cs -o game.vbin`. Los errores
indican el archivo y la línea.

## El bucle de fotogramas de un juego

Vircon32 funciona a 60 fotogramas por segundo. Un juego lee el mando, actualiza, dibuja y espera al
siguiente fotograma con `Time.EndFrame()`:

```csharp
#texture Sheet "gfx/sheet.png"
using Vircon32;

static class Game
{
    static void Main()
    {
        Video.SelectTexture(Sheet);
        Video.DefineRegion(0, 0, 31, 31, 16, 16);      // region 0: a 32x32 sprite, hotspot in the middle
        int x = 320;
        while (!Gamepad.IsPressed(Button.Start))
        {
            if (Gamepad.IsHeld(Button.Left)) x -= 4;
            if (Gamepad.IsHeld(Button.Right)) x += 4;
            Video.ClearScreen(Color.RGB(10, 20, 60));
            Video.DrawRegionAt(x, 180);
            Video.Print(10, 10, $"x = {x}");
            Time.EndFrame();
        }
    }
}
```

`samples/catch.cs` es un juego pequeño completo: clases, una `List`, sprites, sonidos y una mejor
puntuación en la tarjeta de memoria.

`Gamepad.IsPressed` es verdadero en el fotograma en que se pulsa un botón, `IsHeld` mientras está
pulsado, e `IsReleased` en el fotograma en que se suelta. `Gamepad.Select(port)` elige el mando (de 0
a 3).

La consola de texto (`Console.WriteLine`) sirve para herramientas, pruebas y salida de depuración; es
una pantalla de 80x24 dibujada sobre el fotograma. `Console.ReadLine` lee un teclado v32kbd.

## La memoria en un juego

Elige uno de los tres modos de `--alloc` y escribe el juego para él (SUBSET.es.md tiene los detalles):

- **malloc** (el predeterminado): asigna al cargar, reutiliza objetos mientras se juega y libera con
  `v32.Delete` lo que ya no necesites. Una `List` de enemigos que se reutilizan (o se reemplazan y se
  borran, como en `catch.cs`) no asigna nada por fotograma. v32cs avisa de las cadenas construidas en
  un bucle que nada libera; las cadenas que se pasan directamente a `Video.Print` o `Console.Write` no
  cuestan nada.
- **arena**: asigna libremente durante un nivel, y luego `v32.ArenaRelease(mark)` al terminarlo.
- **gc**: asigna libremente, y llama a `v32.GCIdle(20000)` donde nadie vea una pausa (un fundido, un
  cambio de nivel), para que la recolección automática llegue rara vez. `--gc-threshold` fija cuánto
  se puede asignar antes de que llegue.

`v32.HeapUsed()` da las palabras en uso, para vigilar las fugas.

## Excepciones

Están desactivadas salvo que compiles con `--exceptions`. Sin esa opción, un `throw` o una
comprobación en tiempo de ejecución fallida (un índice fuera de rango, null, una división por cero, una
conversión incorrecta) detiene el programa e imprime el mensaje, que es lo que quieres en un juego: el
error se ve donde ocurre. Compila con `--exceptions` el código que captura sus propios errores, como un
analizador.

## Depuración

`-g` pone marcadores `#line` en el C y pasa `-g` a las demás herramientas, de modo que el depurador de
v32sim, sus trazas y v32prof hablan en líneas de `.cs`:

```sh
v32cs game.cs -g -o game.vbin           # then packrom, or Make.sh
v32sim --break=game.cs:42 bin/game.v32  # stops at that line, in the debugger
```

`--keep-c` conserva el C junto al `.vbin`. Cada método de C# se convierte en una función de C con el
nombre de su clase y su método (`Player_Update`; `Player_Update_s0` en el ensamblador, y por tanto en v32sim), lo que ayuda al leer perfiles y trazas.

`--null-checks` comprueba null en cada acceso a un miembro (por defecto v32cs solo comprueba donde el
hardware no lo detectaría), y `--no-bounds-check` quita las comprobaciones de índices de los arrays
una vez que el juego funciona.

## Guardar en la tarjeta de memoria

`#saveid "my game"` da nombre a los datos del juego, para que nunca se escriba la tarjeta de otro
juego. Después:

```csharp
if (MemoryCard.State() == CardState.Ready && MemoryCard.Exists("best"))
    best = MemoryCard.Load("best")[0];
...
MemoryCard.Save("best", new[] { best, games });
MemoryCard.SaveText("name", playerName);
```

`MemoryCard.State()` es `None` sin tarjeta, `Blank` para una vacía (al guardar se formatea), `Ready`
para una de este juego y `Foreign` para una de otro juego (que se deja intacta).

`Save` vuelve a leer el archivo, así que `true` significa que está en la tarjeta. Tras un `false` (o un
`null` de `Load`), `MemoryCard.Error()` dice por qué:

```csharp
if (!MemoryCard.Save("best", new[] { best, games }))
    message = MemoryCard.Error() == CardError.Full ? "The card is full" : "Could not save";
```

Es `NoCard`, `Foreign`, `BadName`, `Full` (sin espacio, o ya hay 16 archivos), `NoMemory` (falta RAM),
`NotKept` (lo escrito no está en la tarjeta) o `NoFile`.

## Música y efectos de sonido

`#tone Music "music/game.tone"` lee un banco de V32SYNTH (consulta V32SYNTH.md). Sus canciones,
efectos e instrumentos son `Music.name`:

```csharp
Synth.Play(Music.theme);                // a `song theme loop` repeats until Synth.StopMusic()
Synth.Sfx(Music.coin);
Synth.Note(1, Music.lead, 60, 30, 12);  // voice 1..12, instrument, MIDI note (60 = middle C), frames, volume 0..15
```

`Synth.VolumeVoice(voice, level)` cambia una voz sin detener la canción. El nivel 0 la silencia mientras su secuenciador
sigue funcionando, y los niveles por voz se conservan al reiniciar la canción.

v32cs escribe las formas de onda del banco junto a él como `v32synth_<wave>.wav` y las añade al
cartucho después de las líneas `#sound` del propio programa (con `--rom-xml`, la definición de la ROM y
los scripts de compilación las incluyen).

## Mapas de tiles

```csharp
#tilemap Level "maps/level.tmx"             // the map's first tile layer
#tilemap Walls "maps/level.tmx" "walls"     // the layer called "walls"
...
for (int y = 0; y < Level_HEIGHT; y++)
    for (int x = 0; x < Level_WIDTH; x++)
        if (Level[y, x] != 0)
        {
            Video.SelectRegion(Level[y, x]);
            Video.DrawRegionAt(x * Level_TILE_WIDTH, y * Level_TILE_HEIGHT);
        }
```

`Level[y, x]` es el tile de la columna `x`, fila `y` (ambas desde 0, la fila de arriba primero): el
id del tile menos el primer id del mapa, de modo que un hueco vacío y el tile 0 valen 0, los
números del `tiled2vircon` oficial. `Level_WIDTH`, `Level_HEIGHT` (en tiles), `Level_TILE_WIDTH` y
`Level_TILE_HEIGHT` (en píxeles) son constantes: pueden dar el tamaño de un array o etiquetar un
`case`.

El mapa se queda en la ROM del cartucho (lo pone allí el `#tilemap` de v32cc), así que es de solo
lectura y no es un objeto `int[,]`: se puede indexar, pero no asignar, pasar a un método
(`DrawTiles` recibe un array: copia los tiles a uno) ni recorrer con `foreach`. Un índice fuera de
rango es una `IndexOutOfRangeException`, como en un array, y con `--no-bounds-check` no se
comprueba.

El archivo se busca desde la carpeta del archivo `.cs` que lo nombra (una ruta completa también
vale). Se leen datos de capa en CSV, Base64 (sin comprimir, zlib o gzip) y XML. Un archivo o una
capa que falten, un mapa dañado o infinito y una segunda directiva con el mismo nombre son errores;
los tiles volteados o girados pierden sus marcas, con un aviso (que v32cc repite).

## Llamadas a C

Un método `static extern` con `[Native("name")]` llama a la función de C de ese nombre:

```csharp
static class Fast
{
    [Native("my_blit")] public static extern void Blit(int[] dst, int x, int y);
}
```

Los tipos de valor se pasan como sus tipos de C (`int`, `float`, un struct por valor), y las
referencias como punteros a los objetos tal como los dispone `csrt.h` (los elementos de un array siguen
a su cabecera, `cs_string` contiene la longitud y los caracteres de una cadena). La función debe estar
en el C que compila v32cc, así que esto es sobre todo para la biblioteca; `v32.Peek` y `v32.Poke` leen
y escriben memoria directamente desde C#.

## Las pruebas

`make check` compila cada prueba y cada ejemplo con v32cs, v32cc y v32as, ejecuta cada uno en v32sim y
compara la pantalla de texto con `tests/expected/`. Necesita esas tres herramientas y python3 (que se
encuentran mediante `V32CC`, `V32AS`, `V32SIM`, `PATH`, o las carpetas hermanas de un árbol de
v32tools). `make test` solo traduce, cuando faltan las herramientas. `UPDATE=1 sh tests/run.sh`
reescribe los archivos esperados tras un cambio que hayas comprobado a mano.
