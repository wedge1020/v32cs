// features.cs -- operators, user generics, indexers, events, params, optional and named
// arguments, out var, switch expressions, patterns, goto case, unsigned and narrow ints, typeof
using System;
using System.Collections.Generic;

struct Vec2
{
    public float X, Y;
    public Vec2(float x, float y) { X = x; Y = y; }
    public static Vec2 operator +(Vec2 a, Vec2 b) => new Vec2(a.X + b.X, a.Y + b.Y);
    public static Vec2 operator *(Vec2 a, float k) => new Vec2(a.X * k, a.Y * k);
    public static bool operator ==(Vec2 a, Vec2 b) => a.X == b.X && a.Y == b.Y;
    public static bool operator !=(Vec2 a, Vec2 b) => !(a == b);
    public override bool Equals(object o) => o is Vec2 v && v == this;
    public override int GetHashCode() => (int)X * 31 + (int)Y;
    public override string ToString() => $"<{X}, {Y}>";
}

class Grid<T>
{
    T[] cells;
    public int Width { get; }
    public int Height { get; private set; }
    public Grid(int w, int h) { Width = w; Height = h; cells = new T[w * h]; }
    public T this[int x, int y]
    {
        get => cells[y * Width + x];
        set => cells[y * Width + x] = value;
    }
}

class Button
{
    public event Action<string> Clicked;
    public string Label { get; set; } = "OK";
    public void Click() { Clicked?.Invoke(Label); }

    public class Style { public int Color = 3; }
}

enum Dir { North, East, South, West }

static class Program
{
    const int Max = 3;
    static readonly string[] Names = { "zero", "one", "two" };

    static int Sum(params int[] xs) { int s = 0; foreach (var x in xs) s += x; return s; }
    static string Greet(string who = "world", int times = 1) => string.Concat("hi ", who, " x" + times);
    static bool TryHalf(int n, out int half) { half = n / 2; return n % 2 == 0; }

    static string Describe(Dir d) => d switch
    {
        Dir.North => "up",
        Dir.South => "down",
        _ => "side"
    };

    static void Main()
    {
        var a = new Vec2(1, 2);
        var b = a + new Vec2(0.5f, 1) * 2;
        Console.WriteLine($"{b} {a == b} {a != b} {a.Equals(new Vec2(1, 2))}");

        var g = new Grid<char>(3, 2);
        g[1, 1] = 'x';
        Console.WriteLine($"{g.Width}x{g.Height} [{g[1, 1]}]");

        var btn = new Button { Label = "Go" };
        int clicks = 0;
        btn.Clicked += s => clicks++;
        btn.Clicked += s => Console.WriteLine("clicked " + s);
        btn.Click();
        Console.WriteLine("clicks " + clicks + " style " + new Button.Style().Color);

        Console.WriteLine(Sum() + " " + Sum(1, 2, 3) + " " + Greet() + " " + Greet("bob", times: 2));
        if (TryHalf(10, out var h)) Console.WriteLine("half " + h);
        Console.WriteLine(Describe(Dir.North) + " " + Describe(Dir.East) + " " + Names[Max - 1]);

        int i = 0;
        do { i += 2; } while (i < 7);
        Console.WriteLine("do " + i);

        foreach (char c in "abc") Console.Write((char)(c + 1));
        Console.WriteLine();

        var ages = new Dictionary<string, int> { ["ann"] = 31, ["bo"] = 7 };
        foreach (var kv in ages) Console.Write($"{kv.Key}={kv.Value} ");
        Console.WriteLine();
        Console.WriteLine(string.Format("{0} + {1} = {2,4}|{3:X}", 2, 3, 5, 255));

        int k = 2;
        switch (k)
        {
            case 1:
            case 2: Console.WriteLine("one or two"); goto case 3;
            case 3: Console.WriteLine("three"); break;
        }
        var label = k > 1 ? "big" : "small";
        Console.WriteLine(label + " " + (k is > 0 and < 5));
        object o = "str";
        string r = o switch { int n => "int " + n, string s when s.Length > 2 => "long string", _ => "other" };
        Console.WriteLine(r);
        uint u = 0xFFFFFFFF;
        Console.WriteLine(u / 2 + " " + (u >> 28) + " " + (byte)300 + " " + (short)70000);
        checked { }
        Console.WriteLine(nameof(Program) + " " + typeof(Vec2).Name);
        var grid = new int[3, 5];
        Console.WriteLine($"{grid.GetLength(0)}x{grid.GetLength(1)} {grid.GetUpperBound(1)} {Names.GetLength(0)}");
        var way = Dir.North | Dir.East;
        Console.WriteLine($"{way.HasFlag(Dir.East)} {Dir.North.HasFlag(Dir.East)}");
    }
}
