// Tweens parity (tests/gameplay/tweens): the same as Driver.lua and Driver.cpp. Frames are 1/60 s; tweens move at
// the start of each update, before OnUpdate.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x * 100 + 0.5);
    static string B(bool b) => b ? "true" : "false";
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }

    Entity box, coin, temp;
    TweenHandle move, fade, bob, spin, glow, doomed;

    public override void OnStart()
    {
        box = Scene.Find("Box")!.Value;
        coin = Scene.Find("Coin")!.Value;
        temp = Scene.Find("Temp")!.Value;
        move = Tween.To(box, "position", new Vector3(4, 0, 0), 1, onDone: () => Engine.Print($"parity: box arrived at frame {Game.Frame()}, x100 {R(box.Position.X)}"));
        fade = Tween.To(box, "SpriteRenderer.color.a", 0, 0.5, delay: 0.5, ease: "in");
        bob = Tween.To(coin, "scale.y", 2, 0.25, plays: 4, yoyo: true);
        spin = Tween.To(coin, "rotation", 90, 1, ease: "out", plays: 0);
        glow = Tween.To(coin, "SpriteRenderer.brightness", 3, 2, onDone: () => Engine.Print($"parity: glow done at frame {Game.Frame()}"));
        doomed = Tween.To(temp, "position.y", 10, 1, onDone: () => Engine.Print("parity: doomed tween called back (wrong)"));
        Engine.Print($"parity: running {B(move.Running)}, {B(fade.Running)}, unknown {B(Tween.Running(999999))}");
        Engine.Print($"parity: bad field fails {B(Fails(() => Tween.To(box, "colour", 1, 1)))}, number for a vector fails {B(Fails(() => Tween.To(box, "position", 1, 1)))}");
        Engine.Print($"parity: vector for a number fails {B(Fails(() => Tween.To(box, "rotation", new Vector3(1, 0, 0), 1)))}, bad ease fails {B(Fails(() => Tween.To(box, "rotation", 1, 1, ease: "wobbly")))}");
        Engine.Print($"parity: negative time fails {B(Fails(() => Tween.To(box, "rotation", 1, -1)))}, .w of position fails {B(Fails(() => Tween.To(box, "position.w", 1, 1)))}");
        Engine.Print($"parity: missing component fails {B(Fails(() => Tween.To(Entity, "SpriteRenderer.color.a", 1, 1)))}, int field fails {B(Fails(() => Tween.To(box, "SpriteRenderer.order", 1, 1)))}");
    }

    public override void OnUpdate(float dt)
    {
        var f = Game.Frame();
        if (f == 8) Engine.Print($"parity: frame 8 coin scale.y x100 {R(coin.Scale.Y)}");
        if (f == 10) temp.Destroy();
        if (f == 11) Engine.Print($"parity: frame 11 doomed running {B(doomed.Running)}");
        if (f == 30)
        {
            Engine.Print($"parity: frame 30 box x100 {R(box.Position.X)}, alpha x100 {R(box.SpriteRenderer!.Value.Color.W)}");
            Engine.Print($"parity: finishing glow {B(glow.Finish())}, again {B(glow.Finish())}, brightness x100 {R(coin.SpriteRenderer!.Value.Brightness)}");
        }
        if (f == 45)
            Engine.Print($"parity: frame 45 alpha x100 {R(box.SpriteRenderer!.Value.Color.W)}, spin stopped {B(spin.Stop())}, rotation x100 {R(coin.Rotation)}");
        if (f == 61)
        {
            Engine.Print($"parity: frame 61 move {B(move.Running)}, fade {B(fade.Running)}, bob {B(bob.Running)}, alpha {R(box.SpriteRenderer!.Value.Color.W)}, coin scale.y x100 {R(coin.Scale.Y)}");
            var again = Tween.To(box, "position.x", 0, 0.1);
            Engine.Print($"parity: stop_all on the box {Tween.StopAll(box)}, running {B(again.Running)}");
        }
        if (f == 75)
        {
            Engine.Print($"parity: frame 75 rotation x100 {R(coin.Rotation)}, box x100 {R(box.Position.X)}");
            Game.Quit();
        }
    }
}
