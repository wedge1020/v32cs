// strings.cs -- string methods, interpolation, formats, StringBuilder, char
using System;
using System.Text;

class Program
{
    static void Main()
    {
        string s = "  Hello, World  ";
        string t = s.Trim();
        Console.WriteLine($"[{t}] len {t.Length}");
        Console.WriteLine(t.ToUpper() + " " + t.ToLower());
        Console.WriteLine(t.Substring(7) + "|" + t.Substring(0, 5));
        Console.WriteLine($"{t.IndexOf('o')} {t.LastIndexOf('o')} {t.IndexOf("World")} {t.Contains("lo,")}");
        Console.WriteLine(t.Replace("World", "Vircon") + " " + t.Replace('l', 'L'));
        string[] parts = "a,b,,c".Split(',');
        Console.WriteLine($"{parts.Length}: {string.Join("|", parts)}");
        Console.WriteLine("x".PadLeft(4, '.') + "y".PadRight(3) + "|");
        Console.WriteLine(string.IsNullOrEmpty("") + " " + string.IsNullOrWhiteSpace("  ") + " " + (t == "Hello, World"));
        Console.WriteLine(string.Compare("apple", "banana") < 0);
        char[] cs = t.ToCharArray();
        Array.Reverse(cs);
        Console.WriteLine(new string(cs));
        Console.WriteLine(new string('*', 5));
        int n = 1234567;
        float f = 3.14159f;
        Console.WriteLine($"{n:N0} {n:X} {255:x4} {f:F2} {0.25f:P0} {42,6}|{"ab",-4}|");
        Console.WriteLine(f);
        Console.WriteLine(1.0f / 3);
        Console.WriteLine(1e10f + " " + (0.1f + 0.2f) + " " + 16777217f + " " + 3.4028235e38f + " " + 1.401298E-45f + " " + 100000000f + " " + 123456789f);
        Console.WriteLine(-0.0001f);
        Console.WriteLine(int.Parse("-77") + 1);
        if (int.TryParse("12x", out int bad)) Console.WriteLine("bad");
        else Console.WriteLine("not a number");
        Console.WriteLine(float.Parse("2.5") * 2);
        Console.WriteLine(Math.Max(3, 9) + Math.Abs(-4) + Math.Min(1, 2));
        Console.WriteLine(Math.Sqrt(16.0) + " " + Math.Round(2.5) + " " + Math.Round(3.5) + " " + Math.Floor(-1.5));
        Console.WriteLine(char.IsDigit('7') + " " + char.ToUpper('q') + " " + (int)'A');
        var sb = new StringBuilder();
        for (int i = 0; i < 5; i++)
            sb.Append(i).Append(',');
        sb.Length--;
        Console.WriteLine(sb.ToString());
        Console.WriteLine("tab\there \"q\" \\ \u0041");
        string v = null;
        Console.WriteLine(v ?? "null!");
        Console.WriteLine(v?.Length ?? -1);
        object o = 5;
        Console.WriteLine(o.ToString() + o.GetHashCode());
        long big = 3000000000L;
        Console.WriteLine(big * 3);
        Console.WriteLine($"{big:N0}");
        uint u = 4000000000;
        Console.WriteLine(u);
        Console.WriteLine(int.MaxValue + " " + int.MinValue);
        Console.WriteLine(10 / 3 + " " + 10 % 3 + " " + -7 / 2 + " " + -7 % 2);
        Console.WriteLine((5 & 3) + " " + (5 | 3) + " " + (5 ^ 3) + " " + (~5) + " " + (1 << 4) + " " + (-16 >> 2));
    }
}
