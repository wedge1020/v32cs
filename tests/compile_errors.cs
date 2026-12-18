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
        int t = Tune;
        dynamic d = 3;
        int? maybe = 0;
        int[] a = new int[2];
        Console.WriteLine(a.Count + Sheet);
    }
}
