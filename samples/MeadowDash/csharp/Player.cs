// Player.cs: the hero. Runs (A/D, arrows, the left stick), jumps (the "jump" action), throws pebbles at the mouse
// ("fire"), stomps slimes from above and gets hurt by them from the side. The same as Player.lua and Player.cpp.
using Ayana;
using System;
using System.Numerics;

public class Player : Behaviour
{
    const float Speed = 6, JumpSpeed = 12, StompBounce = 8, PebbleSpeed = 12;

    Vector3 spawn;
    double safeUntil; // game time: hurt again only after this
    float reload;
    int steps;
    bool arrived; // at the door: the hero waits there

    bool OnGround()
    {
        // Two short rays from inside the capsule to just under its feet; they skip our own body and triggers.
        foreach (float dx in new[] { -0.2f, 0.2f })
        {
            Vector3 p = Entity.Position;
            if (Physics.Raycast(p + new Vector3(dx, -0.35f, 0), p + new Vector3(dx, -0.6f, 0), Entity) != null) return true;
        }
        return false;
    }

    void Hurt(string why)
    {
        if (Game.Time() < safeUntil) return;
        safeUntil = Game.Time() + 1.5;
        GameState.Lives -= 1;
        Engine.Print($"game: hurt by {why} at frame {Game.Frame()}, {GameState.Lives} lives left");
        Camera.Shake(0.3f, 0.3f);
        Input.Rumble(0.4f, 0.8f, 0.25f);
        Audio.Play("Audio/hit.wav", 0.8f);
        Events.Emit("lives", GameState.Lives);
        if (GameState.Lives <= 0)
        {
            Engine.Print("game: game over");
            Save.Remove("level");
            BackToMenu();
            return;
        }
        Entity.Position = spawn;
        Entity.Velocity = Vector3.Zero;
        Tween.To(Entity, "SpriteRenderer.color.a", 0.3f, 0.15, plays: 10, yoyo: true); // blink while safe
    }

    async void BackToMenu()
    {
        Screen.Fade(1, 0.6f);
        await Wait.Seconds(0.7);
        Scene.Load("Scenes/Menu.scene");
    }

    public override void OnStart()
    {
        spawn = Entity.Position;
        Events.On("level_done", () =>
        {
            arrived = true;
            Entity.Velocity = new Vector3(0, Entity.Velocity.Y, 0);
            Entity.SetAnimFloat("speed", 0);
            Engine.Print($"game: the hero took {steps} steps");
        });
    }

    public override void OnUpdate(float dt)
    {
        if (Game.Paused() || arrived) return; // the pause menu has the keys; at the door, the level's over
        float move = Input.Axis("horizontal");
        bool grounded = OnGround();
        float vy = Entity.Velocity.Y;
        if (grounded && Input.ActionPressed("jump"))
        {
            vy = JumpSpeed;
            Audio.Play("Audio/jump.wav", 0.6f);
        }
        Entity.Velocity = new Vector3(move * Speed, vy, 0);
        if (move < -0.1f) Entity.FlipX = true;
        else if (move > 0.1f) Entity.FlipX = false;
        Entity.SetAnimFloat("speed", MathF.Abs(move * Speed));
        Entity.SetAnimBool("grounded", grounded);

        reload -= dt;
        if (reload <= 0 && Input.ActionPressed("fire"))
        {
            reload = 0.3f;
            Vector3 aim = Input.MouseWorld() - Entity.Position;
            Vector3 dir = Vector3.Normalize(new Vector3(aim.X, aim.Y, 0));
            Entity? pebble = Scene.Instantiate("Prefabs/Pebble.prefab", Entity.Position + dir * 0.5f);
            if (pebble is Entity p) p.Velocity = dir * PebbleSpeed;
        }

        if (Entity.Position.Y < -6) Hurt("a fall");
    }

    public override void OnCollisionEnter(Entity other)
    {
        if (other.Tag != "Enemy") return;
        if (Entity.Position.Y > other.Position.Y + 0.4f)
        {
            Engine.Print($"game: stomped {other.Name} at frame {Game.Frame()}");
            other.Destroy();
            Entity.Velocity = new Vector3(Entity.Velocity.X, StompBounce, 0);
            Audio.Play("Audio/hit.wav", 0.8f);
            Events.Emit("points", 5);
        }
        else
        {
            Hurt(other.Name);
        }
    }

    public override void OnAnimationEvent(string name)
    {
        if (name == "step")
        {
            steps += 1;
            Audio.Play("Audio/jump.wav", 0.1f, 2);
        }
    }
}
