// The parity basics (tests/gameplay/basics): the same as Driver.lua and Driver.cpp.
using Ayana;
using System.Numerics;

public class Driver : Behaviour
{
    int frames;

    public override void OnStart()
    {
        Entity.Position = new Vector3(1, 2, 0);
        Entity template = Scene.Find("Template")!.Value;
        Engine.Print($"parity: start {Entity.Name}, template active {(template.Active ? "true" : "false")}");
    }

    public override void OnUpdate(float dt)
    {
        frames++;
        if (frames == 10)
        {
            Entity copy = Scene.Spawn(Scene.Find("Template")!.Value, new Vector3(3, 0, 0))!.Value;
            copy.Tag = "spawned";
            Engine.Print($"parity: spawned {copy.Name}");
        }
        else if (frames == 20)
        {
            Entity.Rotation = 45;
            Engine.Print("parity: rotated");
        }
        else if (frames == 30)
        {
            Engine.Print($"parity: spawned count {Scene.FindAll("spawned").Length}");
            Entity.Tag = "done";
        }
    }
}
