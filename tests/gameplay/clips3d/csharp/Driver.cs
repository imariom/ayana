// Animator 3D parity (tests/gameplay/clips3d): the same as Driver.lua and Driver.cpp. Numbers are x10.
using Ayana;
using System;
using System.Numerics;

public class Driver : Behaviour
{
    static long R(double x) => (long)Math.Floor(x * 10 + 0.5);
    static string V(Vector3 p) => $"({R(p.X)},{R(p.Y)},{R(p.Z)})";
    Entity column, sword, dancer;

    void Say(string what) =>
        Engine.Print($"parity: {what}: hat {V(column.JointPosition("Hat")!.Value)} sword {V(sword.Position)} clip {column.Animator3D!.Value.Clip} at {R(column.ClipTime())}");

    public override void OnStart()
    {
        column = Scene.Find("Column")!.Value;
        sword = Scene.Find("Sword")!.Value;
        dancer = Scene.Find("Dancer")!.Value;
        Engine.Print($"parity: lengths {R(column.ClipLength())} {R(column.ClipLength("Slide"))} {R(column.ClipLength("Dance"))}");
    }

    public override void OnUpdate(float dt)
    {
        var f = Game.Frame();
        if (f == 31) Say("bending");
        if (f >= 132 && f <= 160)
        {
            dancer.ReachFor("Hat", new Vector3(-2, 1.5f, 0.5f), 1, new Vector3(-5, 1, 0));
            if (f == 150) dancer.LookToward("Hat", new Vector3(-2, 1.5f, 9), 1, 20);
            if (f == 140) Engine.Print($"parity: dancer reaches {V(dancer.JointPosition("Hat")!.Value)} by {V(dancer.JointPosition("High")!.Value)}");
        }
        if (f == 40) dancer.SetAnimFloat("way", 1);
        if (f == 70 || f == 130) Engine.Print($"parity: dancer {dancer.AnimState()} {V(dancer.JointPosition("Hat")!.Value)} at {R(dancer.AnimTime())} way {R(dancer.AnimFloat("way"))}");
        if (f == 120) dancer.TriggerAnim("hop");
        if (f == 165)
        {
            dancer.PlayAnim("Hop");
            Engine.Print($"parity: dancer plays {dancer.AnimState()}");
        }
        if (f == 80)
        {
            Say("bent");
            Engine.Print($"parity: no such joint {(column.JointPosition("Tail") == null ? "true" : "false")}");
            column.PlayClip("Step", 0.2f);
        }
        if (f == 82) // mud where it is now, on its skin (D-460)
        {
            var mud = Scene.Spawn(Scene.Find("Mud")!.Value, new Vector3(-1, 1, 0.3f))!.Value;
            mud.SetParent(column);
            var decal = mud.Decal!.Value;
            decal.OnCharacter = true;
            decal.Size = new Vector3(0.4f, 0.4f, 0.6f);
            Engine.Print($"parity: mud {(decal.OnCharacter ? "true" : "false")} {V(decal.Size)} at {V(mud.LocalPosition)} under {mud.Parent!.Value.Name}");
        }
        if (f == 87) Say("fading");
        if (f == 100) Say("stepped");
        if (f == 110 && column.Animator3D is Animator3D a) a.Clip = "Slide";
        if (f == 126) Say("fading again");
        if (f == 171) Say("sliding");
        if (f == 180) Game.Quit();
    }
}
