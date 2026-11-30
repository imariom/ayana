using Ayana;
using System;
using System.Numerics;

/// <summary>Follows the hero smoothly, stays inside the map and keeps the HUD (hearts, ember slots and the
/// banner) in place on screen. In OnLateUpdate: after the hero has moved this frame.</summary>
public class CameraFollow : Behaviour
{
    public float Smoothing = 8f;

    // Filled in OnStart, so not readonly: a hot reload sets readonly fields up afresh and doesn't run OnStart.
    Entity[] hearts = new Entity[5];
    Entity[] slots = new Entity[3];
    Entity panel = Entity.None;
    GameManager game = null!;
    PlayerController player = null!;

    public override void OnStart()
    {
        game = World.Game();
        player = World.Player();
        for (int i = 0; i < hearts.Length; ++i) hearts[i] = Scene.Find($"Heart {i + 1}") ?? Entity.None;
        for (int i = 0; i < slots.Length; ++i) slots[i] = Scene.Find($"Ember Slot {i + 1}") ?? Entity.None;
        panel = Scene.Find("Hud Panel") ?? Entity.None;
    }

    public override void OnLateUpdate(float dt)
    {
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

        // The HUD's frame sits in the top-left corner (4.9 x 2.5 units); the hearts and embers go inside it.
        float cornerX = p.X - halfW + 0.3f, cornerY = p.Y + halfH - 0.3f;
        if (!panel.IsNone) panel.Position = new Vector3(cornerX + 2.44f, cornerY - 1.25f, 0);
        float top = cornerY - 0.72f, left = cornerX + 0.72f;
        for (int i = 0; i < hearts.Length; ++i)
        {
            if (hearts[i].IsNone) continue;
            hearts[i].Position = new Vector3(left + i * 0.86f, top, 0);
            World.SetFrame(hearts[i], i < player.Health ? 0 : 1);
        }
        for (int i = 0; i < slots.Length; ++i)
        {
            if (slots[i].IsNone) continue;
            slots[i].Position = new Vector3(left + i * 0.86f, top - 1.04f, 0);
            World.SetFrame(slots[i], i < game.Embers ? 1 : 0);
        }
        if (game.Banner is Entity banner)
            banner.Position = new Vector3(p.X, p.Y + halfH - 3.4f, 0);
    }
}
