using Ayana;
using System;
using System.Numerics;

/// <summary>The platformer hero. A/D or arrows: run; Space / W / Up: jump; land on a slime: stomp it.
/// Attached to "Player" (Sprite Renderer, Rigidbody 2D, capsule collider, tag "Player").</summary>
public class PlayerController : Behaviour
{
    // Tuning: shown in the Inspector, where each object can override them.
    public float Speed = 6f;
    public float JumpSpeed = 15f;
    public float StompBounce = 8f;

    // Frames in Textures/player.png: 0 idle, 1-4 run, 5 jump.
    const int Idle = 0, Run = 1, Jump = 5;

    Vector3 spawn;
    float hurtTimer;
    Hud hud = null!;

    public override void OnStart()
    {
        spawn = Position;
        hud = Hud.Find();
        Engine.Print("Player ready: A/D to run, Space to jump. Reach the door!");
    }

    // What we stand on, or nothing. Two short rays from inside the capsule to just under its feet: they skip our
    // own body and triggers such as coins, so only something solid counts as ground.
    Entity? GroundUnder()
    {
        Vector3 p = Position;
        foreach (float dx in stackalloc float[] { -0.2f, 0.2f })
            if (Physics.Raycast(p + new Vector3(dx, -0.35f, 0), p + new Vector3(dx, -0.6f, 0), Entity) is RaycastHit hit)
                return hit.Entity;
        return null;
    }

    void Respawn()
    {
        Position = spawn;
        Entity.Velocity = Vector3.Zero;
        hurtTimer = 1f; // blink, and enemies can't hurt us again right away
    }

    public override void OnUpdate(float dt)
    {
        float move = Input.Axis("horizontal");
        Vector3 v = Entity.Velocity;
        Entity? ground = GroundUnder();
        bool onGround = ground is not null;
        // On a moving platform, move with it: our speed is set every frame, so friction alone can't carry us.
        float carried = ground?.Velocity.X ?? 0f;

        float vy = v.Y;
        if (onGround && (Input.Pressed("space") || Input.Pressed("w") || Input.Pressed("up")))
        {
            vy = JumpSpeed;
            Audio.Play("Audio/jump.wav", 0.6f);
        }
        Entity.Velocity = new Vector3(move * Speed + carried, vy, 0);

        if (move < -0.1f) Entity.FlipX = true;
        else if (move > 0.1f) Entity.FlipX = false;
        if (!onGround) Entity.Play(Jump, 1, 0);
        else if (Math.Abs(move) > 0.1f) Entity.Play(Run, 4, 10);
        else Entity.Play(Idle, 1, 0);

        // Fell into a pit.
        if (Position.Y < -8)
        {
            Audio.Play("Audio/hit.wav", 0.7f);
            Respawn();
        }
        if (hurtTimer > 0) hurtTimer -= dt;
    }

    public override void OnCollisionEnter(Entity other)
    {
        if (other.IsNone || other.Tag != "Enemy") return;
        if (Position.Y > other.Position.Y + 0.35f)
        {
            // Landed on top: stomp.
            other.Destroy();
            Entity.Velocity = new Vector3(Entity.Velocity.X, StompBounce, 0);
            Audio.Play("Audio/hit.wav", 0.8f);
            hud.Add(5);
        }
        else if (hurtTimer <= 0)
        {
            Audio.Play("Audio/hit.wav", 0.8f);
            Respawn();
        }
    }
}
