// a member with the name of its type, and what Name.X means then
using System;
enum Trick { None, Fire, Ice }
class Color { public static int Count = 3; public static int Twice(int x) => 2 * x; public int V = 7; public const int Max = 9; }
class Info {
    public Trick Trick; public Color Color = new Color(); public Trick Prop { get; set; }
    public Info(Trick trick) { Trick = trick; }
    public static readonly Info[] Of = { new Info(Trick.Fire), new Info(Trick.Ice) };
    public static int S() => Color.Count + Color.Twice(4) + Color.Max;
    public int I() => Color.V + Color.Count + (Trick == Trick.Ice ? 100 : 0);
}
class P { static void Main() { Console.WriteLine(Info.Of[1].Trick + " " + Info.S() + " " + Info.Of[0].I() + " " + Info.Of[1].I()); } }
