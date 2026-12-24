// compile_errors.cs -- what v32cs reports for code it cannot translate
#texture Sheet "gfx/sheet.png"
#tone Tune "tone/test.tone"
using System;
using System.Collections.Generic;

class Shape { public virtual int Area() => 0; }
class Box : Shape
{
    public override int Area() => 4;
    public int Volume() => undefinedName * 2;
}

static class Iter
{
    static int Bad() { yield return 1; }
    static System.Collections.Generic.IEnumerator<int> ByRef(ref int x) { yield return x; }
    static System.Collections.Generic.IEnumerator<int> Mixed(int x) { if (x > 1) return null; yield return "a"; }
    static System.Collections.Generic.IEnumerator<int> Tried() { try { yield return 1; } finally { } }
    static void Lam() { System.Action a = () => { yield break; }; }
}

static class Program
{
    static int Twice(int x) => x * 2;

    static void Main()
    {
        int n = "text";
        string s = Twice("a");
        var b = new Box();
        b.Missing();
        try { n = 1; } catch (Exception e) { }
        int t = Tune; Vircon32.Synth.Play(Tune.nosuch);
        dynamic d = 3;
        int? maybe = 0;
        int[] a = new int[2];
        Console.WriteLine(a.Count + Sheet);
    }
    static int Sign(int x) { if (x > 0) return 1; else if (x < 0) return -1; }
    static int Find(int[] a, int v) { for (int i = 0; i < a.Length; i++) if (a[i] == v) return i; }
    static int Forever(int x) { while (true) { if (x > 9) return x; x++; } }
    static int Pick(int x) { switch (x) { case 0: return 5; default: throw new Exception("no"); } }
    static int Half { get { if (Forever(1) > 3) return 1; } }
    static Func<int, int> Up = q => { if (q > 1) return 2; };
}
