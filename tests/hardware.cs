// hardware.cs -- the console: textures, sounds, the gamepad, a V32SYNTH tone bank
#title "hw test"
#texture Sheet "gfx/sheet.png"
#sound Beep "sfx/beep.wav"
#tone Tune "tone/test.tone"
using System;
using Vircon32;

static class Program
{
    static void Main()
    {
        Console.WriteLine("tex " + Sheet + " snd " + Beep);
        Video.SelectTexture(Sheet);
        Video.DefineRegionTopLeft(0, 0, 15, 15);
        Video.ClearScreen(Color.RGB(10, 20, 30));
        Video.DrawRegionAt(100, 100);
        Video.FillRect(0, 0, 10, 10, Color.Red);
        Video.Print(10, 300, "hello");
        int ch = Audio.PlaySound(Beep);
        Console.WriteLine("channel " + ch + " playing " + Audio.IsPlaying(ch));
        Synth.Play(Tune.tune);
        Time.Wait(10);
        Console.WriteLine("music " + Synth.IsMusicPlaying());
        Synth.VolumeVoice(1, 0);
        Time.EndFrame();
        Console.WriteLine("muted " + Synth.IsMusicPlaying());
        Synth.VolumeVoice(1, 15);
        Gamepad.Select(0);
        int frames = 0, pressed = 0;
        while (frames < 60) {
            if (Gamepad.IsPressed(Button.A)) pressed++;
            if (Gamepad.IsHeld(Button.Right)) Console.Write("R");
            Time.EndFrame();
            frames++;
        }
        Console.WriteLine();
        Console.WriteLine("pressed A " + pressed + " connected " + Gamepad.IsConnected());
        Synth.StopMusic();
        Time.EndFrame();
        Console.WriteLine("stopped " + Synth.IsMusicPlaying());
    }
}
