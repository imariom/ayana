// Audio parity (tests/gameplay/audio): the same as Driver.lua and Driver.cpp. Main sets the volumes and starts the
// music, then loads Level2, which finds the music still playing and crossfades to its own.
using Ayana;
using System;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x * 100 + 0.5);
    static string B(bool b) => b ? "true" : "false";
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }

    bool level2;

    public override void OnStart()
    {
        level2 = Scene.Current() == "Scenes/Level2.scene";
        if (level2)
        {
            Engine.Print($"parity: Level2 hears '{Music.Current()}', playing {B(Music.Playing())}, music volume x100 {R(Audio.Volume("music"))}, own x100 {R(Music.Volume())}");
            Music.Play("Audio/boss.ogg", 0.5f);
            Engine.Print($"parity: crossfading to '{Music.Current()}'");
            return;
        }
        Engine.Print($"parity: volumes x100 {R(Audio.Volume("master"))} {R(Audio.Volume("music"))} {R(Audio.Volume("effects"))} {R(Audio.Volume("voice"))}");
        Audio.SetVolume("music", 0.5f);
        Audio.SetVolume("effects", 2);
        Audio.SetVolume("voice", -1);
        Engine.Print($"parity: set x100 music {R(Audio.Volume("music"))}, effects {R(Audio.Volume("effects"))}, voice {R(Audio.Volume("voice"))}");
        Engine.Print($"parity: bad group fails {B(Fails(() => Audio.SetVolume("sfx", 1)))}, play in master fails {B(Fails(() => Audio.PlayIn("master", "Audio/x.wav")))}");
        Engine.Print($"parity: music '{Music.Current()}', playing {B(Music.Playing())}");
        Music.Play("Audio/theme.ogg", 1);
        Music.Play("Audio/theme.ogg", 1);
        Music.SetVolume(0.8f);
        Engine.Print($"parity: music '{Music.Current()}', playing {B(Music.Playing())}, own x100 {R(Music.Volume())}, empty track fails {B(Fails(() => Music.Play("")))}");
        var speaker = Scene.Find("Speaker")!.Value;
        var source = speaker.AudioSource!.Value;
        source.Volume = 0.25f;
        Engine.Print($"parity: speaker in voice {B(source.Group == SoundGroup.Voice)}, volume x100 {R(source.Volume)}, playing {B(speaker.SoundPlaying())}");
        Engine.Print($"parity: heard everywhere {B(source.Space == SoundSpace.Everywhere)}, distances x100 {R(source.NearDistance)} {R(source.FarDistance)}");
        source.Space = SoundSpace.Position2D;
        source.FarDistance = 8;
        source.Falloff = SoundFalloff.Linear;
        Engine.Print($"parity: placed in 2D {B(source.Space == SoundSpace.Position2D)}, far x100 {R(source.FarDistance)}, linear {B(source.Falloff == SoundFalloff.Linear)}");
        Audio.SetVolume("voice", 1);
    }

    public override void OnUpdate(float dt)
    {
        var f = Game.Frame();
        if (!level2)
        {
            if (f == 5) Scene.Load("Scenes/Level2.scene");
            return;
        }
        if (f == 40)
        {
            Engine.Print($"parity: frame 40 '{Music.Current()}'");
            Music.Stop(1);
            Engine.Print($"parity: stopped: '{Music.Current()}', playing {B(Music.Playing())}");
        }
        if (f == 45) Game.Quit();
    }
}
