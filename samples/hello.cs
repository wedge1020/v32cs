// hello.cs -- the smallest v32cs program: text on the console
//   v32cs hello.cs -o hello.vbin    (then packrom, or tests/mkcart.py, makes the cartridge)
#title "v32cs hello"
using System;

static class Program
{
    static void Main()
    {
        string name = "Vircon32";
        Console.WriteLine($"Hello, {name}!");
        for (int i = 1; i <= 3; i++)
            Console.WriteLine($"{i} x 7 = {i * 7}");
    }
}
