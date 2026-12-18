// classes.cs -- classes, inheritance, virtual and abstract members, interfaces, properties, statics
using System;

interface IShape
{
    float Area();
    string Name { get; }
}

abstract class Shape : IShape
{
    public abstract float Area();
    public virtual string Name => "shape";
    public override string ToString() => $"{Name} with area {Area():F2}";
}

class Circle : Shape
{
    float r;
    public Circle(float r) { this.r = r; }
    public override float Area() => Math.PI * r * r;
    public override string Name => "circle";
}

class Rect : Shape
{
    public float W { get; set; }
    public float H { get; set; }
    public Rect(float w, float h) { W = w; H = h; }
    public override float Area() => W * H;
    public override string Name => "rect";
}

class Square : Rect
{
    public Square(float s) : base(s, s) { }
    public override string Name => "square";
}

struct Point
{
    public int X, Y;
    public Point(int x, int y) { X = x; Y = y; }
    public int Dist => Math.Abs(X) + Math.Abs(Y);
    public override string ToString() => $"({X}, {Y})";
}

enum Color { Red, Green, Blue = 5 }

static class Counter
{
    public static int Count;
    static Counter() { Count = 100; }
    public static int Next() => ++Count;
}

class Program
{
    static void Main()
    {
        Shape[] shapes = { new Circle(1), new Rect(2, 3), new Square(4) };
        foreach (var s in shapes)
            Console.WriteLine(s);
        IShape i = shapes[2];
        Console.WriteLine($"{i.Name}: {i.Area()}");
        if (shapes[1] is Rect r)
            Console.WriteLine($"rect {r.W}x{r.H}");
        Square sq = shapes[0] as Square;
        Console.WriteLine(sq == null ? "not a square" : "square");
        Point p = new Point(3, -4);
        Point q = p;
        q.X = 10;
        Console.WriteLine($"{p} {q} {p.Dist}");
        Color c = Color.Blue;
        Console.WriteLine($"{c} {(int)c} {Color.Green}");
        switch (c)
        {
            case Color.Red: Console.WriteLine("red!"); break;
            case Color.Blue: Console.WriteLine("blue!"); break;
            default: Console.WriteLine("other"); break;
        }
        Console.WriteLine(Counter.Next() + Counter.Next());
        string word = "Vircon";
        switch (word)
        {
            case "Vircon": Console.WriteLine("matched a string"); break;
            default: Console.WriteLine("no"); break;
        }
        int[,] grid = new int[3, 4];
        for (int y = 0; y < 3; y++)
            for (int x = 0; x < 4; x++)
                grid[y, x] = y * 10 + x;
        Console.WriteLine(grid[2, 3]);
        object o = 42;
        if (o is int n)
            Console.WriteLine($"boxed {n}");
        Console.WriteLine(o.ToString() + " " + o.Equals(42));
    }
}
