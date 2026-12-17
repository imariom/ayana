using Ayana;
using System;
using System.Numerics;

/// <summary>A third-person camera: behind the explorer, turned with the mouse or the right stick. Left alone, it swings round
/// behind the way the explorer walks. It comes closer when something solid is in between.</summary>
public class FollowCamera : Behaviour
{
    public float Distance = 4.4f;
    public float Height = 1.45f;
    public float MouseSpeed = 0.11f; // degrees for each pixel
    public float StickSpeed = 150f;  // degrees a second

    /// <summary>The way it looks, in degrees: 0 is along -Z, more turns left.</summary>
    public float Yaw { get; private set; }
    public float Pitch { get; private set; } = -9f;
    /// <summary>Whether the mouse and the stick turn it.</summary>
    public bool Controlled { get; set; }
    /// <summary>It stays where it is, and only watches.</summary>
    public bool Still { get; set; }

    Entity target;
    Explorer explorer = null!;
    Vector3 looksAt;
    float away, untouched, titleTime;
    int solid;

    public override void OnStart()
    {
        target = Scene.FindTag("Player")!.Value;
        explorer = target.GetScript<Explorer>()!;
        looksAt = target.Position + new Vector3(0, Height, 0);
        away = Distance;
        solid = Physics.Layer("Default"); // trees and posts are on Scenery: it looks past them
    }

    public override void OnLateUpdate(float dt)
    {
        if (Still) return;
        if (Controlled)
        {
            Vector2 mouse = Input.MouseDelta() * MouseSpeed, stick = Input.PadStick("right") * (StickSpeed * dt);
            Yaw -= mouse.X + stick.X;
            Pitch = Math.Clamp(Pitch - mouse.Y + stick.Y * 0.6f, -55f, 32f);
            untouched = mouse.LengthSquared() + stick.LengthSquared() > 1e-5f ? 0f : untouched + dt;
            var moving = new Vector2(target.Velocity.X, target.Velocity.Z);
            if (untouched > 1.3f && moving.Length() > 1f)
            {
                float off = MathF.IEEERemainder(explorer.Heading - Yaw, 360f);
                // Not when walking towards the camera: it would spin.
                if (MathF.Abs(off) < 140f) Yaw += off * (1f - MathF.Exp(-dt * 0.9f));
                Pitch += (-9f - Pitch) * (1f - MathF.Exp(-dt * 0.5f));
            }
        }
        else if (!explorer.Walking) titleTime += dt;

        // Follows at once across, a little later up and down, so steps don't shake it.
        Vector3 to = target.Position + new Vector3(0, Height, 0);
        float soft = 1f - MathF.Exp(-dt * 9f);
        looksAt = new Vector3(to.X, looksAt.Y + (to.Y - looksAt.Y) * soft, to.Z);

        float sway = Controlled ? 0f : MathF.Sin(titleTime * 0.25f) * 5f; // while the title shows
        var turn = Quaternion.CreateFromYawPitchRoll((Yaw + sway) * MathF.PI / 180f, Pitch * MathF.PI / 180f, 0);
        Vector3 back = Vector3.Transform(Vector3.UnitZ, turn);
        Vector3 pivot = looksAt + Vector3.Transform(Vector3.UnitX, turn) * 0.35f; // over the shoulder
        float room = Distance;
        if (Physics.CastSphere(pivot, pivot + back * Distance, 0.22f, target, solid) is RaycastHit hit) room = MathF.Max(0.7f, (hit.Point - pivot).Length() - 0.1f);
        away = room < away ? room : away + (room - away) * (1f - MathF.Exp(-dt * 3f));
        Position = pivot + back * away;
        Entity.LookAt(pivot - back);
    }
}
