[English](SUBSET.md) | [Español](SUBSET.es.md) | **Français** <!-- langlinks -->

# C# pour Vircon32

Voici le C# qu'accepte v32cs : ce qui fonctionne, ce qui fonctionne autrement sur Vircon32 et ce
qui est laissé de côté. v32cs le traduit en C pour v32cc (`--hosted`) ; les règles viennent donc de
deux sources : le langage C#, et une console où chaque valeur est un mot de 32 bits, avec 4 millions
de mots de mémoire et aucun système d'exploitation.

En bref : écrivez du C# comme vous le feriez pour un petit jeu sous Unity ou MonoGame, sans LINQ,
`async`, réflexion ni types valeur nullables, et décidez de la façon dont les objets sont libérés
(l'option `--alloc`). Les exceptions sont désactivées sauf si vous les demandez (`--exceptions`).

## Programmes

Un programme est formé d'un ou plusieurs fichiers `.cs` comportant un `static void Main()` (ou
`static int Main()`) dans une classe. Les instructions de niveau supérieur ne sont pas prises en
charge. `using System;`, `using System.Collections.Generic;`, `using System.Text;` et `using
Vircon32;` font entrer la bibliothèque ; les espaces de noms, les espaces de noms imbriqués et
`using static` fonctionnent comme en C#.

Quand `Main` se termine, la console affiche « Press any key to continue » si le programme a utilisé
l'écran texte, et attend.

## Types

| C# | sur Vircon32 | remarques |
|---|---|---|
| `int`, `uint` | 32 bits | comme en C# |
| `short`, `ushort`, `byte`, `sbyte`, `char` | un mot chacun | les valeurs bouclent dans leur plage comme en C# (`(byte)300` vaut 44) |
| `bool` | un mot | `true` vaut 1 |
| `long`, `ulong` | 64 bits (deux mots) | v32cs passe `--long-long=64` à v32cc quand le programme les utilise ; plus lents que `int` |
| `float` | 32 bits | comme en C# |
| `double` | 32 bits | **identique à `float`** : Vircon32 n'a pas de flottants sur 64 bits |
| `decimal` | | non pris en charge |
| `string` | une référence | immuable, unités de code UTF-16 d'un mot chacune |
| `object` | une référence | les types valeur sont encapsulés (boxing) quand on les y stocke |
| `T[]`, `T[,]` | une référence | avec vérification des bornes (`--no-bounds-check` désactive les vérifications) ; `Length`, `Rank`, `GetLength(d)`, `GetUpperBound(d)` ; pas de `[,,]` |

La division entière par zéro lève `DivideByZeroException` (le matériel s'arrêterait) : v32cs émet
la vérification. Les blocs `checked` et `unchecked` sont acceptés, et l'arithmétique boucle
toujours.

`float` et `double` s'affichent comme .NET les affiche : le texte le plus court qui, relu, redonne
la même valeur (`0.33333334`, `3.4028235E+38`).

## Ce qui fonctionne

- **Classes** avec héritage simple, constructeurs (`: base(...)`, `: this(...)`), `virtual`,
  `override`, `abstract`, `sealed`, `new`, membres statiques et constructeurs statiques, champs
  `const` et `readonly`, types imbriqués, initialiseurs d'objet (`new Button { Label = "Go" }`).
- **Interfaces**, génériques aussi (`IComparable<T>`) ; une classe en implémente un nombre
  quelconque. Les méthodes d'interface par défaut ne sont pas prises en charge.
- **Structs**, stockées par valeur, avec constructeurs, méthodes, propriétés et opérateurs ;
  encapsulées (boxing) quand on les stocke dans un `object`.
- **Enums**, avec valeurs explicites et type de base ; `ToString()` donne le nom (une combinaison de drapeaux
  donne son nombre), et `HasFlag` en teste un.
- **Propriétés** : propriétés automatiques (`{ get; set; }`, `{ get; private set; }`,
  initialiseurs), propriétés à corps d'expression et accesseurs complets ; **indexeurs**
  (`this[int x, int y]`).
- **Opérateurs** : opérateurs arithmétiques, de comparaison et de conversion surchargés
  (`implicit`, `explicit`) sur les classes et les structs.
- **Génériques** : classes, structs, interfaces et méthodes génériques, avec contraintes (`where T :
  class`, `struct`, `new()`, une interface ou une classe de base). Chaque instanciation devient son
  propre code C, comme les templates de C++. Les arguments de type des méthodes génériques sont
  inférés, y compris à travers les lambdas.
- **Méthodes** : paramètres `ref` et `out` (`out var x`), tableaux `params`, paramètres optionnels
  et arguments nommés, surcharge, corps d'expression ; `out _` pour une valeur dont vous ne voulez pas. Un accesseur `init` fonctionne comme `set`.
- **Instructions** : `if`, `while`, `do`, `for`, `foreach` (tableaux, chaînes, `List`, `Dictionary`,
  `Queue`, `Stack`, une méthode avec `yield`, et tout type doté d'un `GetEnumerator()` de la forme habituelle), `switch` sur
  des entiers, des enums, des chars et des chaînes (avec `goto case`, `goto default` et des motifs),
  `break`, `continue`, `goto`, `return`, `using`, uniquement du code sans `lock`.
- **Expressions** : `is` et `as`, conversions, `?:`, `??` et `??=`, `?.`, `nameof`, `typeof(T).Name`,
  `sizeof` (en mots), `default`, interpolation de chaînes avec alignement et formats
  (`$"{score,5}"`, `$"{v:X4}"`, `$"{f:F2}"`, `$"{n:N0}"`, `$"{p:P0}"`), `string.Format` et
  `Console.WriteLine("{0} {1}", a, b)` quand le format est une constante.
- **Motifs** : motifs de type (`o is Player p`), constantes, `null`, `not`, `and`, `or`,
  motifs relationnels (`k is > 0 and < 5`), `var`, éléments ignorés, gardes `when`, dans `is`, dans
  les instructions `switch` et dans les **expressions switch** (`d switch { Dir.North => "up", _ => "side" }`).
- **Délégués** : types délégués déclarés, `Action<...>`, `Func<...>`, `Predicate<T>`,
  `Comparison<T>` ; groupes de méthodes (statiques et d'instance), **lambdas** capturant des
  variables locales et des paramètres, et champs `event` avec `+=`, `-=` et `?.Invoke(...)` (un
  délégué contient un nombre quelconque de gestionnaires).
- **Itérateurs** : une méthode qui renvoie `IEnumerator<T>` ou `IEnumerable<T>` peut utiliser
  `yield return` et `yield break`, dans n'importe quelle boucle ou `switch`, et s'exécute par
  `foreach` ou pas à pas avec `MoveNext()` et `Current`. Voir « Itérateurs » plus bas.
- **Exceptions** avec `--exceptions` : `try`, `catch` (par type, avec `when`), `finally`, `throw`
  et `throw;`, vos propres classes d'exception. Sans cette option, voir « Exceptions » plus bas.
- Les instructions et déclarations **`using`** appellent `Dispose()` à la sortie, dans les deux
  modes d'exceptions.
- **Préprocesseur** : `#if`, `#elif`, `#else`, `#endif`, `#define`, `#undef`, `#region`,
  `#error`, `#warning`. `V32CS` et `VIRCON32` sont toujours définis, ainsi que `V32CS_MALLOC`,
  `V32CS_ARENA` ou `V32CS_GC`, et `V32CS_EXCEPTIONS`, selon les options.

## La bibliothèque

`System` : `Object` (`ToString`, `Equals`, `GetHashCode`, `GetType().Name`), `String` (`Length`,
indexation, `Substring`, `IndexOf`, `LastIndexOf`, `Contains`, `StartsWith`, `EndsWith`,
`Replace`, `Split`, `Trim`, `TrimStart`, `TrimEnd`, `PadLeft`, `PadRight`, `ToUpper`, `ToLower`,
`Insert`, `Remove`, `ToCharArray`, `Concat`, `Join`, `Compare`, `IsNullOrEmpty`,
`IsNullOrWhiteSpace`, `new string(char, n)`, `new string(char[])`), les `Parse`, `TryParse`,
`ToString(format)`, `MinValue` et `MaxValue` des types numériques, `Char.IsDigit` et ses
semblables, `Math`, `Random`, `Array` (`Sort`, `Reverse`, `IndexOf`, `Fill`, `Resize`, `Copy`,
`Find`, `FindAll`, `Exists`, `ConvertAll`, ...), `Console` (`Write`, `WriteLine`, `ReadLine`,
`Read`, `Clear`, `SetCursorPosition`, couleurs), `Environment.Exit`, les exceptions courantes.

`System.Collections.Generic` : `List<T>` (`Add`, `AddRange`, `Insert`, `Remove`, `RemoveAt`,
`RemoveAll`, `RemoveRange`, `Clear`, `Contains`, `IndexOf`, `Find`, `FindAll`, `FindIndex`,
`FindLast`, `Exists`, `TrueForAll`, `ForEach`, `ConvertAll`, `Sort`, `Reverse`, `GetRange`,
`ToArray`, initialiseurs de collection), `Dictionary<TKey, TValue>` (indexeur, `Add`, `Remove`,
`ContainsKey`, `TryGetValue`, `GetValueOrDefault`, `Keys`, `Values`, `foreach` sur
`KeyValuePair`, initialiseurs `["key"] = value`), `Queue<T>`, `Stack<T>`.

`System.Text` : `StringBuilder` (`Append`, `AppendLine`, `Insert`, `Remove`, `Replace`, `Clear`,
l'indexeur, `Length`).

`Vircon32` : la console elle-même.

| classe | contenu |
|---|---|
| `Video` | `ClearScreen`, `SelectTexture`, `SelectRegion`, `DefineRegion...`, `DrawRegionAt` (et avec zoom, avec rotation), `SetDrawingScale`, `SetDrawingAngle`, `SetMultiplyColor`, `SetBlendingMode`, `DefineRegionMatrix`, `DrawTiles(map, columns, cameraX, cameraY, tileW, tileH)` (une couche de tuiles entière, rapide), `Print(x, y, text)` avec la police du BIOS, `FillRect` |
| `Color` | `RGB`, `RGBA`, `GrayLevel` et couleurs nommées (des ints au format 0xAABBGGRR de la console) |
| `Gamepad` | `Select(port)`, `IsConnected`, `IsHeld`, `IsPressed`, `IsReleased` (par `Button`), et les compteurs bruts `Left()`, `ButtonA()`, ... |
| `Audio` | `PlaySound` (renvoie le canal), `PlaySoundInChannel`, `SelectChannel`, `SetChannelVolume`, `SetChannelSpeed`, `SetSoundLoop`, `StopChannel`, `IsPlaying`, `StopAll` |
| `Time` | `EndFrame` (attend la trame suivante : le cœur d'une boucle de jeu), `Wait(frames)`, `FrameCounter`, `Seed` |
| `Synth` | musique et effets V32SYNTH tirés d'un fichier `#tone` : `Play`, `Sfx`, `Stop`, `IsPlaying`, `Note`, `Volume`, `VolumeMusic`, `VolumeSfx`, `VolumeVoice` |
| `MemoryCard` | `State()` (`None`, `Ready`, `Blank`, `Foreign`), `Save(name, int[])`, `Load(name)`, `SaveText`, `LoadText`, `Exists`, `Delete`, `FreeWords`, `Error()` (`None`, `NoCard`, `Foreign`, `BadName`, `Full`, `NoMemory`, `NotKept`, `NoFile`) |

Et `v32`, dans l'espace de noms global : `v32.Delete(obj)`, `v32.Free(obj)`, `v32.ArenaMark()`,
`v32.ArenaRelease(mark)`, `v32.GCCollect()`, `v32.GCIdle(words)`, `v32.GCCount()`, `v32.HeapUsed()`, `v32.Peek(address)`,
`v32.Poke(address, value)`.

Les méthodes marquées `[Native("c_name")] extern` appellent une fonction C de ce nom : c'est ainsi
que la bibliothèque atteint les en-têtes de v32cc, et votre programme peut faire de même.

## Lignes de cartouche

Des lignes en tête de fichier, comme celles de v32cc, de V32BASIC et des autres outils v32 :

```csharp
#title "My game"
#version "1.0"
#saveid "my game"                  // names this game's data on the memory card (20 characters count)
#texture Sheet "gfx/sheet.png"     // Sheet is an int: the texture's number
#sound Coin "sfx/coin.wav"         // Coin is an int: the sound's number
#tone Music "music/game.tone"      // Music.theme, Music.jump, ...: the songs, effects and instruments
#tilemap Level "maps/level.tmx"    // Level[y, x]: a layer of a Tiled map, in ROM
```

Les textures et les sons sont numérotés dans l'ordre de ces lignes. `#tone` lit une banque V32SYNTH
(voir V32SYNTH.md), écrit ses formes d'onde à côté d'elle sous le nom `v32synth_<wave>.wav` et les
ajoute comme sons après ceux du programme lui-même ; les noms d'une banque s'utilisent sous la
forme `Bank.name` (`Synth.Play(Music.theme)`). Avec `--rom-xml`, la définition de ROM de packrom
les liste tous, et `Make.sh` et `Make.bat` recompilent la cartouche entière.

Un `#tilemap` est une couche d'une carte dessinée dans Tiled : voir [USAGE.fr.md](USAGE.fr.md#cartes-de-tuiles).

## Mémoire

Rien n'est collecté sauf si vous le demandez, comme dans v32c++. `--alloc` choisit la stratégie :

- `--alloc=malloc` (par défaut) : les objets, les tableaux et les chaînes proviennent du malloc de
  la bibliothèque C et vivent jusqu'à `v32.Delete(obj)`. `v32.Delete` appelle d'abord `Dispose()`
  quand l'objet est `IDisposable` ; supprimer une `List`, un `Dictionary`, une `Queue`, une `Stack`
  ou un `StringBuilder` libère donc aussi son stockage (mais pas les objets qu'il contient).
  `v32.Free(obj)` libère un objet sans `Dispose()`. Les chaînes passées directement à
  `Console.Write` ou `Video.Print` vivent dans un espace temporaire et n'ont pas besoin d'être
  libérées ; v32cs avertit d'une chaîne créée dans une boucle que rien ne libère (`-Wno-alloc` fait
  taire cet avertissement).
- `--alloc=arena` : tout provient d'un seul bloc. `v32.ArenaMark()` note où en est l'arène, et
  `v32.ArenaRelease(mark)` libère d'un coup tout ce qui a été alloué depuis : un niveau, une trame,
  un menu. `v32.Delete` ne fait rien.
- `--alloc=gc` : un ramasse-miettes à marquage et balayage (mark-and-sweep) libère les objets
  auxquels plus rien ne fait référence. Il s'exécute quand `--gc-threshold` mots ont été alloués
  (un quart du tas par défaut), ou sur `v32.GCCollect()`. Une collecte lit les objets vivants
  susceptibles de contenir des références ; les chaînes, les tableaux de nombres et les objets sans
  champ de référence sont conservés mais jamais lus, si bien que les grandes cartes et tables ne lui
  coûtent presque rien. Comptez 80 à 100 cycles par objet vivant : 1 000 d'entre eux prennent moins
  d'une demi-trame. `v32.GCIdle(words)` ne collecte que si ce nombre de mots a été alloué depuis la
  dernière fois : appelez-le là où une pause ne peut pas se voir, comme un fondu ou un changement de
  niveau.

`--heap-words` fixe la taille de l'arène ou du tas du ramasse-miettes (par défaut : toute la
mémoire libre sauf 131072 mots réservés à la bibliothèque C).

Une partie du C# alloue là où on ne s'y attend pas : une lambda qui capture des variables locales
(son environnement), un `+=` sur un délégué (la liste des gestionnaires), l'encapsulation (boxing)
d'un type valeur, la concaténation et l'interpolation de chaînes, les tableaux `params`. Sous
`--alloc=malloc`, ces allocations vivent jusqu'à la fin du programme à moins que vous ne les
supprimiez, ce qui convient pour ce qui est créé une seule fois et mérite d'être su pour ce qui est
créé à chaque trame.

## Itérateurs

```csharp
static IEnumerator<int> Opening(Npc elder)
{
    elder.WalkTo(120, 80);
    yield return 60;                    // the caller waits 60 frames, then calls MoveNext() again
    foreach (string line in speech) { Say(line); yield return 30; }
}
```

Les paramètres et les variables locales de la méthode vivent dans l'objet de l'itérateur ; l'appel
alloue donc une seule fois et les étapes n'allouent rien : idéal pour les scripts, les cinématiques
et les actions de combat. Chaque `foreach` sur un `IEnumerable<T>` relance la méthode avec les mêmes
arguments. Comme en C#, les paramètres `ref` et `out` ne sont pas autorisés. Pas encore pris en
charge : `yield` dans un `try` ou un `using`, dans une méthode de struct, dans une lambda ou dans
une propriété ; `Dispose()` et `Reset()` sur un itérateur ; et `List<T>` en tant
qu'`IEnumerable<T>`.

## Exceptions

Désactivées par défaut. `throw` arrête alors le programme avec le message de l'exception
(« Unhandled exception. System.IndexOutOfRangeException: Index was outside the bounds of the
array. »), et les vérifications à l'exécution font de même (bornes, null, division par zéro,
conversions invalides). Les blocs `finally` et `using` s'exécutent toujours lors des sorties
normales d'un bloc (return, break, continue). `try`/`catch` est une erreur qui nomme l'option.

`--exceptions` les fait fonctionner comme en C# : une pile de gestionnaires avec setjmp, `catch`
par type et avec `when`, `finally` à la sortie, `throw;` pour relancer. Cela coûte un peu de temps
à chaque `try`, `finally` et `using`, et quelques mots de mémoire pour chacun en cours.

## Laissé de côté

| fonctionnalité de C# | pourquoi, et quoi utiliser |
|---|---|
| LINQ (`System.Linq`, expressions de requête) | non écrit : boucles, itérateurs, ou `Find`, `FindAll`, `ConvertAll`, `Sort` de `List` |
| `async`, `await`, threads, `lock` | un seul processeur, pas d'ordonnanceur : faites le travail petit à petit à chaque trame |
| réflexion (`System.Reflection`, `GetType().GetMethods()`, attributs à l'exécution) | seulement `GetType().Name` et `typeof(T).Name` |
| `dynamic` | pas de liaison à l'exécution |
| types valeur nullables (`int?`) | pas encore : un indicateur à côté de la valeur, ou une classe |
| tuples (`(1, "a")`) | une struct, ou des paramètres `out` |
| `unsafe`, pointeurs, `fixed`, `stackalloc` | `v32.Peek` et `v32.Poke`, ou des fonctions C `[Native]` |
| records, constructeurs principaux | classes et structs avec constructeurs |
| `new()` sans type, `[1, 2]`, intervalles (`a[1..3]`, `a[^1]`), chaînes `"""`, `null!`, `required` | pas encore : écrivez le type, `new[] { 1, 2 }`, `Substring` ou `GetRange`, `a[a.Length - 1]` |
| méthodes d'extension, motifs de propriétés et de listes (`s is { Length: 2 }`) | une méthode statique appelée comme telle, `when` |
| fonctions locales | pas encore : une méthode statique privée, ou une lambda (`Func<...>`) |
| méthodes d'interface par défaut | une classe de base abstraite |
| `decimal`, `double` sur 64 bits | `float`, `long` |
| finaliseurs | `Dispose()` et `v32.Delete` |
| `string.Format` avec un format qui n'est pas une constante | interpolation, ou `StringBuilder` |

v32cs signale chacun d'eux par son nom au lieu de le mal interpréter.

## Différences à garder en tête

- `double` est `float`. `1.0 / 3` affiche `0.33333334`.
- `sizeof` compte en mots : `sizeof(int)` et `sizeof(char)` valent 1, `sizeof(long)` vaut 2.
- `char` occupe un mot ; une chaîne de N caractères prend donc environ N mots.
- `GetHashCode()` d'une chaîne est calculé à partir de ses caractères (stable d'une exécution à
  l'autre).
- `Dictionary` énumère dans l'ordre d'insertion tant que rien n'a été supprimé.
- Les arguments sont évalués de gauche à droite tels qu'ils sont écrits ; avec des arguments
  nommés, dans l'ordre des paramètres de la méthode.
- La console texte (`Console.Write`) est un écran de 80x24 dessiné par-dessus la trame ; le dessin
  avec `Video` et la console peuvent être mélangés, mais un jeu dessine généralement avec
  `Video.Print`.
- `Console.ReadLine` lit un clavier v32kbd sur le port de manette 2, la troisième manette (`--kbd-port`), avec la
  manette 0 et un clavier à l'écran comme solutions de repli.
