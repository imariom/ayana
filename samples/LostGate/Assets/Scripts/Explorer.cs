using Ayana;
using System;
using System.Numerics;

/// <summary>The explorer: walks, runs and jumps with a Character Controller 3D. The figure under it plays along: its Animator 3D blends
/// standing, walking and running by the speed, its Foot Placement puts the boots on slopes and steps, and it looks at a star shard close by.</summary>
public class Explorer : Behaviour
{
    public float WalkSpeed = 3.4f;
    public float RunSpeed = 5.8f;
    public float JumpHeight = 1.3f;

    /// <summary>Whether the keys move it. The game turns this off for menus and for the end.</summary>
    public bool Controlled { get; set; }
    /// <summary>The way it faces, in degrees: 0 looks along -Z, more turns left.</summary>
    public float Heading { get; private set; }
    /// <summary>The last firm ground it stood on: where it comes back to from the water.</summary>
    public Vector3 SafeGround { get; private set; }
    public bool Walking => goal.HasValue;

    const float Coyote = 0.12f, Buffer = 0.14f; // seconds: a jump still counts this long after a ledge, and this long before landing
    Entity figure, lantern;
    FollowCamera view = null!;
    Vector3? goal;
    bool running;
    Vector2 moving; // how it walks: x and z, units a second
    float sinceGround, sinceJump = 1f, air, fallSpeed, safeFor, looking;
    Vector3 lookingAt;

    public override void OnStart()
    {
        figure = Entity.FindChild("Figure")!.Value;
        lantern = figure.FindChild("Lantern")!.Value;
        view = Scene.Find("Camera")!.Value.GetScript<FollowCamera>()!;
        SafeGround = Position;
    }

    /// <summary>Walks there by itself, in a straight line. The keys do nothing until it has arrived.</summary>
    public void WalkTo(Vector3 place, bool run = false)
    {
        goal = place;
        running = run;
    }

    /// <summary>Jumps as soon as it's on the ground.</summary>
    public void Jump() => sinceJump = 0f;

    /// <summary>Puts it somewhere else, standing still.</summary>
    public void PutAt(Vector3 place)
    {
        goal = null;
        moving = Vector2.Zero;
        Position = place;
        Entity.Velocity = Vector3.Zero;
    }

    public override void OnUpdate(float dt)
    {
        if (dt <= 0f || Entity.CharacterController3D is not CharacterController3D c) return;
        bool onGround = c.OnGround;
        Vector2 wanted = Wanted();

        // Quick to start and turn on the ground, slower in the air.
        float grip = 1f - MathF.Exp(-dt * (onGround ? 12f : 3.5f));
        moving += (wanted - moving) * grip;
        if (wanted.LengthSquared() > 0.04f) Heading = Turned(Heading, Degrees(MathF.Atan2(-wanted.X, -wanted.Y)), 1f - MathF.Exp(-dt * 11f));

        sinceGround = onGround ? 0f : sinceGround + dt;
        sinceJump += dt;
        if (Controlled && (Input.Pressed("space") || Input.PadPressed("a"))) sinceJump = 0f;
        float up = Entity.Velocity.Y;
        if (onGround && up < 0f) up = 0f;
        if (sinceJump < Buffer && sinceGround < Coyote)
        {
            up = MathF.Sqrt(2f * JumpHeight * -Physics.Gravity3d().Y * c.GravityScale);
            sinceJump = 1f;
            sinceGround = 1f;
            Audio.Play("Audio/jump.wav", 0.6f);
        }
        Entity.Velocity = new Vector3(moving.X, up, moving.Y);

        if (onGround && air > 0.25f && fallSpeed < -4f) Audio.Play("Audio/step2.wav", 0.5f, 0.8f);
        air = onGround ? 0f : air + dt;
        fallSpeed = up;
        Remember(c, onGround, dt);
        Animate(dt, onGround);
    }

    Vector2 Wanted()
    {
        if (goal is Vector3 g)
        {
            var to = new Vector2(g.X - Position.X, g.Z - Position.Z);
            float left = to.Length();
            if (left < 0.12f)
            {
                goal = null;
                return Vector2.Zero;
            }
            return to / left * MathF.Min(running ? RunSpeed : WalkSpeed, left * 8f);
        }
        if (!Controlled) return Vector2.Zero;
        var keys = new Vector2(Input.Axis("horizontal"), Input.Axis("vertical"));
        if (keys.LengthSquared() > 1f) keys = Vector2.Normalize(keys);
        bool run = Input.Down("shift") || Input.PadAxis("right_trigger") > 0.4f;
        // Forward is where the camera looks.
        float yaw = view.Yaw * MathF.PI / 180f, sin = MathF.Sin(yaw), cos = MathF.Cos(yaw);
        return new Vector2(keys.X * cos - keys.Y * sin, -keys.X * sin - keys.Y * cos) * (run ? RunSpeed : WalkSpeed);
    }

    void Remember(CharacterController3D c, bool onGround, float dt)
    {
        bool firm = onGround && c.GroundNormal.Y > 0.85f && c.Ground.Exists && c.Ground.Name != "Stone Ferry" && c.Ground.Name != "Stone Lift" && Position.Y > -0.45f;
        safeFor = firm ? safeFor + dt : 0f;
        if (safeFor > 0.25f) SafeGround = Position;
    }

    void Animate(float dt, bool onGround)
    {
        float speed = moving.Length(), now = (float)Game.Time();
        figure.Rotation3d = new Vector3(0, Heading + 180f, 0); // it faces +Z in its file
        figure.SetAnimFloat("speed", speed);
        figure.SetAnimBool("grounded", onGround || air < 0.1f); // not for a bump in the path
        // The lantern hangs from the hand, and swings with the steps.
        float swing = MathF.Min(1f, speed / RunSpeed);
        lantern.Rotation3d = new Vector3(MathF.Sin(now * 9f) * 10f * swing + MathF.Sin(now * 1.3f) * 2f, Heading + 180f, MathF.Cos(now * 4.5f) * 6f * swing);
        Look(dt);
    }

    /// <summary>Turns the head to the nearest star shard, when there's one close by and not behind.</summary>
    void Look(float dt)
    {
        var ahead = new Vector3(-MathF.Sin(Heading * MathF.PI / 180f), 0, -MathF.Cos(Heading * MathF.PI / 180f));
        float best = 7f;
        bool found = false;
        foreach (Entity star in Scene.FindAll("Star"))
        {
            Vector3 to = star.Position - Position;
            if (to.Length() >= best || Vector3.Dot(Vector3.Normalize(to), ahead) < 0.1f) continue;
            best = to.Length();
            lookingAt = star.Position;
            found = true;
        }
        looking += ((found ? 0.85f : 0f) - looking) * (1f - MathF.Exp(-dt * 5f));
        if (looking > 0.01f) figure.LookToward("Head", lookingAt, looking, 60f);
    }

    static float Degrees(float radians) => radians * 180f / MathF.PI;

    /// <summary>From one heading towards another, the short way around.</summary>
    public static float Turned(float from, float to, float part) => from + MathF.IEEERemainder(to - from, 360f) * part;
}
