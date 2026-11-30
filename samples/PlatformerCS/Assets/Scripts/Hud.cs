using Ayana;
using System;
using System.Numerics;

/// <summary>The score, shown in the top-left corner. Attached to "HUD", a child of the game camera, with children
/// "Coin Icon" and "Digit 1".."Digit 3" (Textures/digits.png). Other scripts find it with Hud.Find().</summary>
public class Hud : Behaviour
{
    // A script's own field or property carries through a hot reload; a static one starts over, and so does a
    // readonly one, which is why `digits` (filled in OnStart) isn't.
    public int Score { get; private set; } // a new level starts at 0
    Entity?[] digits = new Entity?[3];

    public static Hud Find() =>
        Scene.Find("HUD")?.GetScript<Hud>()
        ?? throw new InvalidOperationException("The level needs the object 'HUD' with a Hud script");

    public void Add(int points) => Score += points;

    public override void OnStart()
    {
        for (int i = 0; i < 3; ++i) digits[i] = Entity.FindChild($"Digit {i + 1}");
    }

    public override void OnUpdate(float dt)
    {
        Vector2 view = Game.ViewSize();
        Entity.LocalPosition = new Vector3(-view.X / 2 + 0.9f, view.Y / 2 - 0.8f, 0);
        int score = Math.Clamp(Score, 0, 999);
        int[] values = { score / 100, score / 10 % 10, score % 10 };
        for (int i = 0; i < 3; ++i)
            if (digits[i] is Entity d) d.Play(values[i], 1, 0);
    }
}
