// catch.cs -- a small game: move the basket with left and right, catch the falling coins.
// Classes, a List, the gamepad, sprites, sounds and a best score kept on the memory card.
//   v32cs catch.cs -o obj/catch.vbin --rom-xml=obj/catch.xml   (writes Make.sh and Make.bat too)
#title "v32cs catch"
#version "1.0"
#saveid "v32cs catch"
#texture Sheet "gfx/sheet.png"
#sound CoinSound "sfx/coin.wav"
#sound Thud "sfx/jump.wav"
using System;
using System.Collections.Generic;
using Vircon32;

class Coin
{
    public float X, Y, Speed;
    public Coin(float x, float speed) { X = x; Y = -16; Speed = speed; }
    public void Fall() => Y += Speed;
}

class Basket
{
    public int X = 320;
    public const int Y = 330;
    public void Move()
    {
        if (Gamepad.IsHeld(Button.Left) && X > 16) X -= 6;
        if (Gamepad.IsHeld(Button.Right) && X < 624) X += 6;
    }
    public bool Catches(Coin c) => c.Y > Y - 16 && c.Y < Y + 16 && Math.Abs(c.X - X) < 30;
}

static class Program
{
    const int BasketRegion = 0, CoinRegion = 1;

    static void Main()
    {
        Video.SelectTexture(Sheet);
        Video.SelectRegion(BasketRegion);
        Video.DefineRegion(0, 0, 31, 31, 16, 16);
        Video.SelectRegion(CoinRegion);
        Video.DefineRegion(32, 0, 63, 31, 48, 16);

        int best = 0, games = 0;
        CardState card = MemoryCard.State();
        int[] saved = card == CardState.Ready ? MemoryCard.Load("best") : null;
        if (saved != null && saved.Length == 2) { best = saved[0]; games = saved[1]; }

        var rnd = new Random(11);
        var basket = new Basket();
        var coins = new List<Coin> { new Coin(60 + rnd.Next(520), 4) };
        int score = 0, lives = 3, frame = 0;
        float speed = 4;

        while (lives > 0 && !Gamepad.IsPressed(Button.Start))
        {
            basket.Move();
            if (++frame % 90 == 0 && coins.Count < 3)
                coins.Add(new Coin(60 + rnd.Next(520), speed));
            for (int i = coins.Count - 1; i >= 0; i--)
            {
                Coin c = coins[i];
                c.Fall();
                if (basket.Catches(c)) {
                    score++;
                    speed += 0.25f;
                    Audio.SelectChannel(Audio.PlaySound(CoinSound));
                    Audio.SetChannelSpeed(1);      // a channel keeps its speed: a thud may have played on it
                    coins[i] = new Coin(60 + rnd.Next(520), speed);
                    v32.Delete(c);
                } else if (c.Y > 376) {
                    lives--;
                    Audio.SelectChannel(Audio.PlaySound(Thud));
                    Audio.SetChannelSpeed(0.5f);   // half speed: a low thud
                    coins[i] = new Coin(60 + rnd.Next(520), speed);
                    v32.Delete(c);
                }
            }

            Video.ClearScreen(Color.RGB(10, 20, 60));
            Video.SelectRegion(CoinRegion);
            Video.SetDrawingScale(0.75f, 0.75f);
            foreach (Coin c in coins)
                Video.DrawRegionZoomedAt((int)c.X, (int)c.Y);
            Video.SelectRegion(BasketRegion);
            Video.DrawRegionAt(basket.X, Basket.Y);
            Video.Print(10, 10, $"Score: {score}  Lives: {lives}  Best: {best}");
            Time.EndFrame();
        }

        Video.ClearScreen(Color.Black);
        Console.WriteLine($"Game over. Score: {score}");
        games++;
        switch (card)
        {
            case CardState.Ready:
            case CardState.Blank:
                if (score > best) { best = score; Console.WriteLine("A new best score!"); }
                MemoryCard.Save("best", new[] { best, games });
                Console.WriteLine($"Saved: best {best} after {games} games");
                break;
            case CardState.None:
                Console.WriteLine("No memory card, so the best score is not kept");
                break;
            default:
                Console.WriteLine("This memory card belongs to another game");
                break;
        }
    }
}
