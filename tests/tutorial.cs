// tutorial.cs -- what the v32ref series for v32cs ran into: constant and type patterns on an object, case int n:,
// static fields that need another class's, out variables in an interpolated string, byte arguments, infinities, text that goes straight to the screen
#title "tutorial test"
using System;
using System.Collections.Generic;
using System.Text;
using Vircon32;

enum Way { Up, Down }
static class First { public static int N = Second.Count + Third.Twice(4); public static readonly int[] V = { Second.Values[0] + 1 }; }
static class Second { public static readonly int[] Values = { 41 }; public static int Count = 7; }
static class Third { static int two = 2; public static int Twice(int v) => v * two; }
class Cat { }

static class Program
{
    static string Of(object o) => o switch { Way.Up => "up", Way.Down => "down", 5 => "five", "yes" => "text", 1.5f => "float", _ => "other" };
    static string Kind(object o)
    {
        switch (o)
        {
            case Way.Down: return "Down";
            case 7: return "seven";
            case int n when n > 100: return "big " + n;
            case int n: return "int " + n;
            case string s: return "string " + s;
            case List<int> l: return "list " + l.Count;
            case null: return "null";
            default: return "?";
        }
    }
    static string Name(object o) => o switch { Cat => "cat", Way => "way", _ => "no" };
    static void Take(uint u) => Console.WriteLine("uint");
    static void Take(int i) => Console.WriteLine("int");
    static void Take(float f) => Console.WriteLine("float");

    [Native("get_selected_texture")] static extern int Texture();
    [Native("get_selected_region")] static extern int Region();

    static void Main()
    {
        Console.WriteLine($"{Of(Way.Up)} {Of(Way.Down)} {Of(5)} {Of("yes")} {Of(1.5f)} {Of(null)} {Of(0)}");
        Console.WriteLine($"{Kind(Way.Down)} {Kind(Way.Up)} {Kind(7)} {Kind(8)} {Kind(101)} {Kind("a")} {Kind(new List<int> { 1, 2 })} {Kind(null)}");
        Console.WriteLine($"{Name(new Cat())} {Name(Way.Up)} {Name(3)}");
        Console.WriteLine($"{First.N} {First.V[0]}");
        object five = 5;
        Console.WriteLine($"{five is 5} {five is 6} {five is not 6} {five is "5"} {five is Way.Up}");
        Console.WriteLine($"{int.TryParse("12", out int n)} {n}");
        byte b = 1; short sh = -2; ushort us = 3;
        Console.WriteLine(b); Console.WriteLine(sh); Console.WriteLine(us);
        Take(b); Take(us); Take('c'); Take(1u);
        Console.WriteLine($"{1f / 0} {-1.0 / 0} {float.IsNaN(0f / 0)}");
        Console.WriteLine(string.Join(",", new List<int> { 1, 2, 3 }));
        var sb = new StringBuilder("one two one"); sb.Replace("one", "three").Replace("two ", "");
        Console.WriteLine(sb.ToString());
        global::System.Console.WriteLine(global::Vircon32.Color.Black == Color.Black);
        Way w = Way.Down; int v = 42;
        Console.WriteLine(w.ToString() + " " + w); Console.WriteLine(v.ToString("D5")); Console.WriteLine($"v {v,4}" + "|" + $"{v:X4}");
        string kept = w.ToString() + "!"; Console.WriteLine(kept);
        int before = v32.HeapUsed();
        for (int i = 0; i < 50; i++)
        {
            Video.Print(0, 300, w.ToString());
            Video.Print(0, 300, v.ToString());
            Video.Print(0, 300, v.ToString("D5"));
            Video.Print(0, 300, $"v {v}" + "x");
        }
        Console.WriteLine(v32.HeapUsed() - before);
        Video.SelectTexture(-1); Video.SelectRegion(65); Video.Print(0, 300, "ab"); Video.FillRect(0, 300, 40, 20, Color.Black);
        Console.WriteLine($"{Texture()} {Region()}");
    }
}
