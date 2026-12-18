// panic.cs -- without --exceptions: finally and using run, an exception stops the program
using System;
class Res : IDisposable
{
    public void Dispose() => Console.WriteLine("disposed");
}
class Program
{
    static int F(int x)
    {
        try { if (x > 2) return x * 10; Console.WriteLine("small"); }
        finally { Console.WriteLine("finally " + x); }
        return x;
    }
    static void Main()
    {
        using (new Res()) Console.WriteLine("body");
        Console.WriteLine(F(1) + F(5));
        int[] a = new int[3];
        a[3] = 1;
        Console.WriteLine("not here");
    }
}
