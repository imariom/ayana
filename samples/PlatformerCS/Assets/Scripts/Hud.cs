using Ayana;
using System;
using System.Numerics;

/// <summary>The score in the top-left corner. Attached to "HUD", a child of the game camera, with children "Coin Icon"
/// and "Digit 1".."Digit 3" (Textures/digits.png).</summary>
public class Hud : Behaviour
{
    readonly Entity?[] digits = new Entity?[3];

    public override void OnStart()
    {
        for (int i = 0; i < 3; ++i) digits[i] = Entity.FindChild($"Digit {i + 1}");
    }

    public override void OnUpdate(float dt)
    {
        Vector2 view = Game.ViewSize();
        Entity.LocalPosition = new Vector3(-view.X / 2 + 0.9f, view.Y / 2 - 0.8f, 0);
        int score = Math.Clamp(GameState.Score, 0, 999);
        int[] values = { score / 100, score / 10 % 10, score % 10 };
        for (int i = 0; i < 3; ++i)
            if (digits[i] is Entity d) d.Play(values[i], 1, 0);
    }
}
