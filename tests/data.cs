// data.cs -- arrays of constants (tables in ROM), what the collector reads and what it does not,
// foreach over a List, out _, colors in ?:, Video.DrawTiles's checks
using System;
using System.Collections.Generic;
using Vircon32;

enum Kind { A, B, C }
class Plain { public int X, Y; public float F; }
class Linked { public Linked Next; public int[] Data; public string Name; public Plain P; }

static class Program
{
    static readonly int[] Primes = { 2, 3, 5, 7, 11, 13, -17, 0x13 };
    static readonly float[] Fs = { 0.5f, 1, -2.25f, 4 };
    static readonly string[] Rows = { "##..", "#..#", "", null, "a\"b" };
    static readonly Kind[] Kinds = { Kind.A, Kind.C, Kind.B, Kind.A };
    static readonly int[,] Grid = { { 1, 2, 3 }, { 4, 5, 6 } };
    const int N = 3;
    static readonly int[] Mixed = { N, N + 1, N * 2, Grid[1, 2] };

    static void Split(int v, out int tens, out int ones) { tens = v / 10; ones = v % 10; }

    static void Main()
    {
        // a copy each time: changing one array leaves the table alone
        for (int k = 0; k < 2; k++) {
            int[] a = { 1, 2, 3, 4, 5 };
            a[k] += 10;
            Console.Write(string.Join(",", Array.ConvertAll(a, v => v.ToString())) + " ");
        }
        Console.WriteLine();
        int s = 0;
        foreach (int p in Primes) s += p;
        float f = 0;
        foreach (float x in Fs) f += x;
        Console.WriteLine($"{s} {f} {Rows[1]}|{Rows[2]}|{Rows[3] == null}|{Rows[4]} {Kinds[1]} {Grid[1, 0]} {Grid.Length} {Mixed[2]}{Mixed[3]}");
        Primes[0] = 100;
        Console.WriteLine(Primes[0] + Primes[6]);

        // the collector: chains of objects with plain data in them survive, the rest goes
        Linked head = null;
        for (int i = 0; i < 300; i++)
            head = new Linked { Next = head, Data = new int[20], Name = "n" + i, P = new Plain { X = i } };
        int round = 0;
        for (int i = 0; i < 3000; i++) { var junk = new Linked { Data = new int[50], Name = "junk" + i }; round += junk.Data.Length; }
        v32.GCCollect();
        int count = 0, sum = 0;
        for (Linked l = head; l != null; l = l.Next) { count++; sum += l.P.X + l.Data[19]; if (l.Name != "n" + (300 - count)) Console.WriteLine("lost " + count); }
        Console.WriteLine($"{count} {sum} {round}");
#if V32CS_GC
        Console.WriteLine(v32.HeapUsed() < 40000 && v32.GCCount() > 0 && !v32.GCIdle(1000000));
#else
        Console.WriteLine(v32.GCCount() == 0 && !v32.GCIdle(0));
#endif
        var list = new List<int> { 4, 5, 6 };
        foreach (int v in list) { if (v == 5) continue; Console.Write(v + " "); }
        foreach (int v in list) if (v == 5) break;
        list.Clear();
        foreach (int v in list) Console.Write("never");
        Console.WriteLine();

        Split(42, out _, out int ones);
        Split(97, out var _, out _);
        int color = ones > 1 ? 0xFF0000FF : 0xFF00FF00;
        Console.WriteLine($"{ones} {color:X8}");
        Show(ones > 5 ? 0xFF112233 : Color.Blue);

        int[] map = { -1, -1, -1, -1 };
        Video.DrawTiles(map, 2, -5, -5, 32, 32);
        Video.DrawTiles(map, 2, 4000, 0, 32, 32);
        Console.WriteLine("drawn");
    }

    static void Show(int c) => Console.WriteLine($"{c:X8}");
}
