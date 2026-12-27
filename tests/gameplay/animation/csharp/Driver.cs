// Sprite animation parity (tests/gameplay/animation): the same as Driver.lua and Driver.cpp. The hero's animator:
// Idle (frames 0-1 at 4 fps) -> Run (2-5 at 10 fps) when speed > 0.1, Any -> Jump (6 7, once) on the jump trigger,
// Jump -> Idle when grounded once the jump clip has played.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    static string B(bool b) => b ? "true" : "false";
    static string N(float x) => x == Math.Floor(x) ? ((long)x).ToString() : x.ToString();
    static bool Fails(Action a)
    {
        try { a(); return false; }
        catch (Exception) { return true; }
    }
    int Frame => Entity.SpriteRenderer!.Value.FirstFrame;

    public override void OnStart()
    {
        Engine.Print($"parity: before the first frame state '{Entity.AnimState()}', speed {N(Entity.AnimFloat("speed"))}, grounded {B(Entity.AnimBool("grounded"))}");
        Engine.Print($"parity: bool for a float fails {B(Fails(() => Entity.SetAnimBool("speed", true)))}, unknown fails {B(Fails(() => Entity.SetAnimFloat("height", 1)))}, bad state fails {B(Fails(() => Entity.PlayAnim("Fly")))}");
    }

    public override void OnAnimationEvent(string name) =>
        Engine.Print($"parity: event {name} at frame {Game.Frame()} in {Entity.AnimState()}, showing {Frame}");

    // The arm's hand (D-378), in hundredths: the scene has it reach for the ball, and scripts elsewhere for a frame.
    static int C(float x) => (int)MathF.Floor(x * 100 + 0.5f);
    static void Hand(string what)
    {
        var p = Scene.Find("Arm")!.Value.JointPosition("Hand")!.Value;
        Engine.Print($"parity: {what}: hand at {C(p.X)} {C(p.Y)}");
    }

    public override void OnUpdate(float dt)
    {
        var f = Game.Frame();
        var arm = Scene.Find("Arm")!.Value;
        if (f == 3) Hand("the list");
        if (f == 4)
        {
            Engine.Print($"parity: no such bone fails {B(Fails(() => arm.ReachFor("Foot", new Vector3(0, 0, 0))))}, has no place {B(arm.JointPosition("Foot") == null)}");
            arm.ReachFor("Fore", new Vector3(13, 5, 0), 1, new Vector3(11, 0, 0));
            arm.LookToward("Hand", new Vector3(13, 9, 0), 1, 40);
        }
        if (f == 5)
        {
            Hand("asked");
            var e = arm.JointPosition("Fore")!.Value;
            Engine.Print($"parity: elbow at {C(e.X)} {C(e.Y)}");
        }
        if (f == 6) Hand("forgotten");
        if (f == 2 || f == 30) Engine.Print($"parity: frame {f} {Entity.AnimState()} showing {Frame}");
        if (f == 40) Entity.SetAnimFloat("speed", 2);
        if (f == 60)
        {
            Engine.Print($"parity: frame 60 {Entity.AnimState()} showing {Frame}");
            Entity.TriggerAnim("jump");
            Entity.SetAnimBool("grounded", false);
            Engine.Print($"parity: jump set {B(Entity.AnimBool("jump"))}");
        }
        if (f == 62) Engine.Print($"parity: frame 62 {Entity.AnimState()}, jump used up {B(!Entity.AnimBool("jump"))}");
        if (f == 100)
        {
            Engine.Print($"parity: frame 100 {Entity.AnimState()} held on {Frame}");
            Entity.SetAnimFloat("speed", 0);
            Entity.SetAnimBool("grounded", true);
        }
        if (f == 102)
        {
            Engine.Print($"parity: frame 102 {Entity.AnimState()}");
            Entity.PlayAnim("Run");
            Engine.Print($"parity: played Run: {Entity.AnimState()}, time {N(Entity.AnimTime())}");
        }
        if (f == 104)
        {
            Engine.Print($"parity: frame 104 {Entity.AnimState()}");
            Game.Quit();
        }
    }
}
