[English](SUBSET.md) | **Español** | [Français](SUBSET.fr.md) <!-- langlinks -->

# C# para Vircon32

Este es el C# que acepta v32cs: lo que funciona, lo que funciona de otra manera en Vircon32 y lo
que queda fuera. v32cs lo traduce a C para v32cc (`--hosted`), así que las reglas vienen de dos
sitios: el lenguaje C# y una consola en la que cada valor es una palabra de 32 bits y hay 4 millones
de palabras de memoria y ningún sistema operativo.

En resumen: escribe C# como lo harías para un juego pequeño en Unity o MonoGame, sin LINQ, `async`,
reflexión ni tipos de valor que admiten null, y decide cómo se liberan los objetos (la opción
`--alloc`). Las excepciones están desactivadas a menos que las pidas (`--exceptions`).

## Programas

Un programa es uno o varios archivos `.cs` con un `static void Main()` (o `static int Main()`) en
una clase. No se admiten instrucciones de nivel superior. `using System;`, `using
System.Collections.Generic;`, `using System.Text;` y `using Vircon32;` incorporan la biblioteca;
los espacios de nombres, los espacios de nombres anidados y `using static` funcionan como en C#.

Cuando `Main` termina, la consola muestra "Press any key to continue" si el programa usó la
pantalla de texto, y espera.

## Tipos

| C# | en Vircon32 | notas |
|---|---|---|
| `int`, `uint` | 32 bits | como en C# |
| `short`, `ushort`, `byte`, `sbyte`, `char` | una palabra cada uno | los valores se ajustan cíclicamente a su rango como en C# (`(byte)300` es 44) |
| `bool` | una palabra | `true` es 1 |
| `long`, `ulong` | 64 bits (dos palabras) | v32cs pasa `--long-long=64` a v32cc cuando el programa los usa; más lentos que `int` |
| `float` | 32 bits | como en C# |
| `double` | 32 bits | **lo mismo que `float`**: Vircon32 no tiene flotantes de 64 bits |
| `decimal` | | no se admite |
| `string` | una referencia | inmutable, unidades de código UTF-16 de una palabra cada una |
| `object` | una referencia | los tipos de valor se encapsulan (boxing) cuando se guardan en uno |
| `T[]`, `T[,]` | una referencia | con comprobación de límites (`--no-bounds-check` desactiva las comprobaciones); `Length`, `Rank`, `GetLength(d)`, `GetUpperBound(d)`; no hay `[,,]` |

La división entera por cero lanza `DivideByZeroException` (el hardware se detendría): v32cs emite
la comprobación. Se aceptan los bloques `checked` y `unchecked`, y la aritmética siempre se ajusta
cíclicamente.

`float` y `double` se imprimen como los imprime .NET: el texto más corto que, al leerse de nuevo,
da el mismo valor (`0.33333334`, `3.4028235E+38`).

## Lo que funciona

- **Clases** con herencia simple, constructores (`: base(...)`, `: this(...)`), `virtual`,
  `override`, `abstract`, `sealed`, `new`, miembros estáticos y constructores estáticos, campos
  `const` y `readonly`, tipos anidados, inicializadores de objeto (`new Button { Label = "Go" }`).
- **Interfaces**, también genéricas (`IComparable<T>`); una clase implementa cualquier número de
  ellas. No se admiten los métodos de interfaz predeterminados.
- **Structs**, que se guardan por valor, con constructores, métodos, propiedades y operadores; se
  encapsulan (boxing) cuando se guardan en un `object`.
- **Enums**, con valores explícitos y un tipo base; `ToString()` da el nombre (una combinación de marcas da
  su número), y `HasFlag` comprueba si una está.
- **Propiedades**: propiedades automáticas (`{ get; set; }`, `{ get; private set; }`,
  inicializadores), las de cuerpo de expresión y los descriptores de acceso completos;
  **indexadores** (`this[int x, int y]`).
- **Operadores**: operadores aritméticos, de comparación y de conversión sobrecargados
  (`implicit`, `explicit`) en clases y structs.
- **Genéricos**: clases, structs, interfaces y métodos genéricos, con restricciones (`where T :
  class`, `struct`, `new()`, una interfaz o una clase base). Cada instanciación se convierte en su
  propio código C, como las plantillas de C++. Los argumentos de tipo de los métodos genéricos se
  infieren, también a través de lambdas.
- **Métodos**: parámetros `ref` y `out` (`out var x`), arrays `params`, parámetros opcionales y
  argumentos con nombre, sobrecarga, cuerpos de expresión; `out _` para un valor que no quieres. Un descriptor de acceso `init` funciona como `set`.
- **Instrucciones**: `if`, `while`, `do`, `for`, `foreach` (arrays, cadenas, `List`, `Dictionary`,
  `Queue`, `Stack`, un método con `yield` y cualquier tipo con un `GetEnumerator()` de la forma habitual), `switch` sobre
  enteros, enums, chars y cadenas (con `goto case`, `goto default` y patrones), `break`,
  `continue`, `goto`, `return`, `using`, solo código sin `lock`.
- **Expresiones**: `is` y `as`, conversiones, `?:`, `??` y `??=`, `?.`, `nameof`, `typeof(T).Name`,
  `sizeof` (en palabras), `default`, interpolación de cadenas con alineación y formatos
  (`$"{score,5}"`, `$"{v:X4}"`, `$"{f:F2}"`, `$"{n:N0}"`, `$"{p:P0}"`), `string.Format` y
  `Console.WriteLine("{0} {1}", a, b)` cuando el formato es una constante.
- **Patrones**: patrones de tipo (`o is Player p`), constantes, `null`, `not`, `and`, `or`,
  patrones relacionales (`k is > 0 and < 5`), `var`, descartes, guardas `when`, en `is`, en
  instrucciones `switch` y en **expresiones switch** (`d switch { Dir.North => "up", _ => "side" }`).
- **Delegados**: tipos de delegado declarados, `Action<...>`, `Func<...>`, `Predicate<T>`,
  `Comparison<T>`; grupos de métodos (estáticos y de instancia), **lambdas** con variables locales
  y parámetros capturados, y campos `event` con `+=`, `-=` y `?.Invoke(...)` (un delegado contiene
  cualquier número de manejadores).
- **Iteradores**: un método que devuelve `IEnumerator<T>` o `IEnumerable<T>` puede usar `yield
  return` y `yield break`, dentro de cualquier bucle o `switch`, y se ejecuta con `foreach` o paso a
  paso con `MoveNext()` y `Current`. Véase "Iteradores" más abajo.
- **Excepciones** con `--exceptions`: `try`, `catch` (por tipo, con `when`), `finally`, `throw`
  y `throw;`, tus propias clases de excepción. Sin la opción, véase "Excepciones" más abajo.
- Las instrucciones y declaraciones **`using`** llaman a `Dispose()` a la salida, en los dos modos
  de excepciones.
- **Preprocesador**: `#if`, `#elif`, `#else`, `#endif`, `#define`, `#undef`, `#region`,
  `#error`, `#warning`. `V32CS` y `VIRCON32` están siempre definidos, y `V32CS_MALLOC`,
  `V32CS_ARENA` o `V32CS_GC`, y `V32CS_EXCEPTIONS`, según las opciones.

## La biblioteca

`System`: `Object` (`ToString`, `Equals`, `GetHashCode`, `GetType().Name`), `String` (`Length`,
indexación, `Substring`, `IndexOf`, `LastIndexOf`, `Contains`, `StartsWith`, `EndsWith`,
`Replace`, `Split`, `Trim`, `TrimStart`, `TrimEnd`, `PadLeft`, `PadRight`, `ToUpper`, `ToLower`,
`Insert`, `Remove`, `ToCharArray`, `Concat`, `Join`, `Compare`, `IsNullOrEmpty`,
`IsNullOrWhiteSpace`, `new string(char, n)`, `new string(char[])`), los `Parse`, `TryParse`,
`ToString(format)`, `MinValue` y `MaxValue` de los tipos numéricos, `Char.IsDigit` y sus afines,
`Math`, `Random`, `Array` (`Sort`, `Reverse`, `IndexOf`, `Fill`, `Resize`, `Copy`, `Find`,
`FindAll`, `Exists`, `ConvertAll`, ...), `Console` (`Write`, `WriteLine`, `ReadLine`, `Read`,
`Clear`, `SetCursorPosition`, colores), `Environment.Exit`, las excepciones comunes.

`System.Collections.Generic`: `List<T>` (`Add`, `AddRange`, `Insert`, `Remove`, `RemoveAt`,
`RemoveAll`, `RemoveRange`, `Clear`, `Contains`, `IndexOf`, `Find`, `FindAll`, `FindIndex`,
`FindLast`, `Exists`, `TrueForAll`, `ForEach`, `ConvertAll`, `Sort`, `Reverse`, `GetRange`,
`ToArray`, inicializadores de colección), `Dictionary<TKey, TValue>` (indexador, `Add`, `Remove`,
`ContainsKey`, `TryGetValue`, `GetValueOrDefault`, `Keys`, `Values`, `foreach` sobre
`KeyValuePair`, inicializadores `["key"] = value`), `Queue<T>`, `Stack<T>`.

`System.Text`: `StringBuilder` (`Append`, `AppendLine`, `Insert`, `Remove`, `Replace`, `Clear`,
el indexador, `Length`).

`Vircon32`: la propia consola.

| clase | qué |
|---|---|
| `Video` | `ClearScreen`, `SelectTexture`, `SelectRegion`, `DefineRegion...`, `DrawRegionAt` (y con zoom, rotado), `SetDrawingScale`, `SetDrawingAngle`, `SetMultiplyColor`, `SetBlendingMode`, `DefineRegionMatrix`, `DrawTiles(map, columns, cameraX, cameraY, tileW, tileH)` (una capa de tiles entera, rápido), `Print(x, y, text)` con la fuente de la BIOS, `FillRect` |
| `Color` | `RGB`, `RGBA`, `GrayLevel` y colores con nombre (ints en la forma 0xAABBGGRR de la consola) |
| `Gamepad` | `Select(port)`, `IsConnected`, `IsHeld`, `IsPressed`, `IsReleased` (por `Button`), y los contadores en bruto `Left()`, `ButtonA()`, ... |
| `Audio` | `PlaySound` (devuelve el canal), `PlaySoundInChannel`, `SelectChannel`, `SetChannelVolume`, `SetChannelSpeed`, `SetSoundLoop`, `StopChannel`, `IsPlaying`, `StopAll` |
| `Time` | `EndFrame` (espera al siguiente fotograma: el corazón de un bucle de juego), `Wait(frames)`, `FrameCounter`, `Seed` |
| `Synth` | música y efectos V32SYNTH de un archivo `#tone`: `Play`, `Sfx`, `Stop`, `IsPlaying`, `Note`, `Volume`, `VolumeMusic`, `VolumeSfx`, `VolumeVoice` |
| `MemoryCard` | `State()` (`None`, `Ready`, `Blank`, `Foreign`), `Save(name, int[])`, `Load(name)`, `SaveText`, `LoadText`, `Exists`, `Delete`, `FreeWords`, `Error()` (`None`, `NoCard`, `Foreign`, `BadName`, `Full`, `NoMemory`, `NotKept`, `NoFile`) |

Y `v32`, en el espacio de nombres global: `v32.Delete(obj)`, `v32.Free(obj)`, `v32.ArenaMark()`,
`v32.ArenaRelease(mark)`, `v32.GCCollect()`, `v32.GCIdle(words)`, `v32.GCCount()`, `v32.HeapUsed()`, `v32.Peek(address)`,
`v32.Poke(address, value)`.

Los métodos marcados `[Native("c_name")] extern` llaman a una función de C con ese nombre: así es
como la biblioteca llega a las cabeceras de v32cc, y tu programa puede hacer lo mismo.

## Líneas de cartucho

Líneas al principio de un archivo, como las de v32cc, V32BASIC y las demás herramientas v32:

```csharp
#title "My game"
#version "1.0"
#saveid "my game"                  // names this game's data on the memory card (20 characters count)
#texture Sheet "gfx/sheet.png"     // Sheet is an int: the texture's number
#sound Coin "sfx/coin.wav"         // Coin is an int: the sound's number
#tone Music "music/game.tone"      // Music.theme, Music.jump, ...: the songs, effects and instruments
#tilemap Level "maps/level.tmx"    // Level[y, x]: a layer of a Tiled map, in ROM
```

Las texturas y los sonidos se numeran en el orden de estas líneas. `#tone` lee un banco V32SYNTH
(véase V32SYNTH.md), escribe sus formas de onda a su lado como `v32synth_<wave>.wav` y las añade
como sonidos después de los del propio programa; los nombres de un banco se usan como `Bank.name`
(`Synth.Play(Music.theme)`). Con `--rom-xml`, la definición de ROM de packrom los enumera todos, y
`Make.sh` y `Make.bat` recompilan el cartucho entero.

Un `#tilemap` es una capa de un mapa dibujado en Tiled: véase [USAGE.es.md](USAGE.es.md#mapas-de-tiles).

## Memoria

No se recolecta nada a menos que lo pidas, como en v32c++. `--alloc` elige la estrategia:

- `--alloc=malloc` (la predeterminada): los objetos, arrays y cadenas salen del malloc de la
  biblioteca de C y viven hasta `v32.Delete(obj)`. `v32.Delete` llama primero a `Dispose()` cuando
  el objeto es `IDisposable`, así que eliminar un `List`, `Dictionary`, `Queue`, `Stack` o
  `StringBuilder` libera también su almacenamiento (pero no los objetos que contiene).
  `v32.Free(obj)` libera un objeto sin `Dispose()`. Las cadenas que se pasan directamente a
  `Console.Write` o `Video.Print` viven en un espacio temporal y no hace falta liberarlas; v32cs
  avisa de una cadena creada en un bucle que nada libera (`-Wno-alloc` silencia ese aviso).
- `--alloc=arena`: todo sale de un único bloque. `v32.ArenaMark()` anota dónde está la arena, y
  `v32.ArenaRelease(mark)` libera de una vez todo lo asignado desde entonces: un nivel, un
  fotograma, un menú. `v32.Delete` no hace nada.
- `--alloc=gc`: un recolector de marcado y barrido (mark-and-sweep) libera los objetos a los que
  nada hace referencia. Se ejecuta cuando se han asignado `--gc-threshold` palabras (un cuarto del
  montón por defecto), o con `v32.GCCollect()`. Una recolección lee los objetos vivos que pueden
  contener referencias; las cadenas, los arrays de números y los objetos sin campos de referencia
  se conservan pero nunca se leen, así que los mapas y tablas grandes no le cuestan casi nada.
  Cuenta con 80 a 100 ciclos por cada objeto vivo: 1.000 de ellos tardan menos de medio fotograma.
  `v32.GCIdle(words)` recolecta solo si se han asignado esas palabras desde la última vez:
  llámalo donde no se pueda ver una pausa, como un fundido o un cambio de nivel.

`--heap-words` fija el tamaño de la arena o del montón del recolector (por defecto: toda la memoria
libre salvo 131072 palabras reservadas para la biblioteca de C).

Algo de C# asigna memoria donde es fácil no darse cuenta: una lambda que captura variables locales
(su entorno), un `+=` de delegado (la lista de manejadores), el boxing de un tipo de valor, la
concatenación y la interpolación de cadenas, los arrays `params`. Con `--alloc=malloc` viven hasta
que el programa termina a menos que los elimines, lo cual está bien para cosas que se crean una vez
y conviene saberlo para cosas que se crean en cada fotograma.

## Iteradores

```csharp
static IEnumerator<int> Opening(Npc elder)
{
    elder.WalkTo(120, 80);
    yield return 60;                    // the caller waits 60 frames, then calls MoveNext() again
    foreach (string line in speech) { Say(line); yield return 30; }
}
```

Los parámetros y las variables locales del método viven en el objeto del iterador, así que llamarlo
asigna memoria una vez y los pasos no asignan nada: útil para scripts, escenas cinemáticas y
acciones de combate. Cada `foreach` sobre un `IEnumerable<T>` vuelve a empezar el método con los
mismos argumentos. Como en C#, no se permiten parámetros `ref` ni `out`. Aún no se admite: `yield`
dentro de `try` o `using`, en un método de un struct, en una lambda o en una propiedad; `Dispose()`
y `Reset()` en un iterador; ni `List<T>` como `IEnumerable<T>`.

## Excepciones

Desactivadas por defecto. `throw` detiene entonces el programa con el mensaje de la excepción
("Unhandled exception. System.IndexOutOfRangeException: Index was outside the bounds of the
array."), y lo mismo hacen las comprobaciones en tiempo de ejecución (límites, null, división por
cero, conversiones no válidas). Los bloques `finally` y `using` se siguen ejecutando en las salidas
normales de un bloque (return, break, continue). `try`/`catch` es un error que nombra la opción.

`--exceptions` hace que funcionen como en C#: una pila de manejadores con setjmp, `catch` por tipo y
con `when`, `finally` a la salida, `throw;` para volver a lanzar. Cuesta un poco de tiempo en cada
`try`, `finally` y `using`, y unas pocas palabras de memoria por cada uno en curso.

## Lo que queda fuera

| característica de C# | por qué, y qué usar |
|---|---|
| LINQ (`System.Linq`, expresiones de consulta) | no está escrito: bucles, iteradores, o `Find`, `FindAll`, `ConvertAll`, `Sort` de `List` |
| `async`, `await`, hilos, `lock` | una CPU, sin planificador: haz el trabajo poco a poco en cada fotograma |
| reflexión (`System.Reflection`, `GetType().GetMethods()`, atributos en tiempo de ejecución) | solo `GetType().Name` y `typeof(T).Name` |
| `dynamic` | sin enlace en tiempo de ejecución |
| tipos de valor que admiten null (`int?`) | aún no: un indicador junto al valor, o una clase |
| tuplas (`(1, "a")`) | un struct, o parámetros `out` |
| `unsafe`, punteros, `fixed`, `stackalloc` | `v32.Peek` y `v32.Poke`, o funciones de C `[Native]` |
| records, constructores primarios | clases y structs con constructores |
| `new()` sin tipo, `[1, 2]`, rangos (`a[1..3]`, `a[^1]`), cadenas `"""`, `null!`, `required` | todavía no: escribe el tipo, `new[] { 1, 2 }`, `Substring` o `GetRange`, `a[a.Length - 1]` |
| métodos de extensión, patrones de propiedades y de listas (`s is { Length: 2 }`) | un método estático llamado como tal, `when` |
| funciones locales | aún no: un método estático privado, o una lambda (`Func<...>`) |
| métodos de interfaz predeterminados | una clase base abstracta |
| `decimal`, `double` de 64 bits | `float`, `long` |
| finalizadores | `Dispose()` y `v32.Delete` |
| `string.Format` con un formato que no es una constante | interpolación, o `StringBuilder` |

v32cs informa de cada uno de ellos por su nombre en lugar de interpretarlo mal.

## Diferencias que conviene tener en cuenta

- `double` es `float`. `1.0 / 3` imprime `0.33333334`.
- `sizeof` cuenta palabras: `sizeof(int)` y `sizeof(char)` valen 1, `sizeof(long)` vale 2.
- `char` es una palabra, así que una cadena de N caracteres ocupa unas N palabras.
- `GetHashCode()` de una cadena se calcula a partir de sus caracteres (estable de una ejecución a
  otra).
- `Dictionary` enumera en orden de inserción mientras no se haya eliminado nada.
- Los argumentos se evalúan de izquierda a derecha tal como están escritos; con argumentos con
  nombre, en el orden de los parámetros del método.
- La consola de texto (`Console.Write`) es una pantalla de 80x24 dibujada sobre el fotograma; el
  dibujo con `Video` y la consola se pueden mezclar, pero un juego suele dibujar con `Video.Print`.
- `Console.ReadLine` lee un teclado v32kbd en el puerto de mando 2, el tercer mando (`--kbd-port`), con el mando 0 y
  un teclado en pantalla como alternativas.
