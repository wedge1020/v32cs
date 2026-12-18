// exceptions.cs -- try/catch/finally, using, custom exceptions (built with --exceptions)
using System;

class Res : IDisposable
{
    string name;
    public Res(string n) { name = n; Console.WriteLine("open " + n); }
    public void Dispose() => Console.WriteLine("close " + name);
}

class MyError : Exception
{
    public int Code;
    public MyError(string m, int c) : base(m) { Code = c; }
}

class Program
{
    static int Depth(int n)
    {
        if (n == 0)
            throw new MyError("bottom", 7);
        try { return Depth(n - 1); }
        finally { Console.WriteLine("unwind " + n); }
    }

    static int Div(int a, int b) => a / b;

    static void Main()
    {
        using (var r = new Res("a"))
        {
            using var r2 = new Res("b");
            Console.WriteLine("inside");
        }
        try
        {
            Depth(3);
        }
        catch (MyError e) when (e.Code == 7)
        {
            Console.WriteLine($"caught {e.Message} {e.Code}");
        }
        try
        {
            int[] a = new int[2];
            a[5] = 1;
        }
        catch (IndexOutOfRangeException e)
        {
            Console.WriteLine("index: " + e.Message);
        }
        try
        {
            string s = null;
            Console.WriteLine(s.Length);
        }
        catch (NullReferenceException)
        {
            Console.WriteLine("null ref");
        }
        try { Div(1, 0); }
        catch (DivideByZeroException e) { Console.WriteLine(e.GetType().Name + ": " + e.Message); }
        try
        {
            object o = "x";
            int n = (int)o;
        }
        catch (InvalidCastException e) { Console.WriteLine("cast: " + e.Message); }
        for (int i = 0; i < 3; i++)
        {
            try
            {
                if (i == 1) continue;
                Console.WriteLine("loop " + i);
            }
            finally { Console.WriteLine("fin " + i); }
        }
        try
        {
            try { throw new InvalidOperationException("inner"); }
            catch (Exception e) { Console.WriteLine("rethrow " + e.Message); throw; }
        }
        catch (Exception e) { Console.WriteLine("outer " + e); }
        throw new MyError("not caught", 1);
    }
}
