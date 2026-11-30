using Ayana;
using System;
using System.Numerics;

/// <summary>Follows the hero smoothly, stays inside the map and keeps the HUD (hearts, ember slots and the
/// banner) in place on screen.</summary>
public class CameraFollow : Behaviour
{
    public float Smoothing = 8f;

    readonly Entity[] hearts = new Entity[5];
    readonly Entity[] slots = new Entity[3];

    public override void OnStart()
    {
        for (int i = 0; i < hearts.Length; ++i) hearts[i] = Scene.Find($"Heart {i + 1}") ?? Entity.None;
        for (int i = 0; i < slots.Length; ++i) slots[i] = Scene.Find($"Ember Slot {i + 1}") ?? Entity.None;
    }

    public override void OnUpdate(float dt)
    {
        PlayerController? player = World.Player;
        if (player == null) return;
        Vector2 view = Game.ViewSize();
        float halfW = view.X / 2f, halfH = view.Y / 2f;
        Vector3 target = player.Position;
        Vector3 p = Position;
        float k = MathF.Min(1f, dt * Smoothing);
        p.X += (target.X - p.X) * k;
        p.Y += (target.Y - p.Y) * k;
        p.X = halfW * 2f >= World.MapWidth ? World.MapWidth / 2f : Math.Clamp(p.X, halfW, World.MapWidth - halfW);
        p.Y = halfH * 2f >= World.MapHeight ? World.MapHeight / 2f : Math.Clamp(p.Y, halfH, World.MapHeight - halfH);
        Position = p;

        float top = p.Y + halfH - 0.75f, left = p.X - halfW + 0.75f;
        for (int i = 0; i < hearts.Length; ++i)
        {
            if (hearts[i].IsNone) continue;
            hearts[i].Position = new Vector3(left + i * 0.8f, top, 0);
            World.SetFrame(hearts[i], i < player.Health ? 0 : 1);
        }
        for (int i = 0; i < slots.Length; ++i)
        {
            if (slots[i].IsNone) continue;
            slots[i].Position = new Vector3(left + i * 0.85f, top - 0.95f, 0);
            World.SetFrame(slots[i], i < World.Embers ? 1 : 0);
        }
        if (GameManager.Instance?.Banner is Entity banner)
            banner.Position = new Vector3(p.X, p.Y + halfH - 3.4f, 0);
    }
}
