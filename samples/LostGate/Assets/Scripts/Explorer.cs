using Ayana;
using System;
using System.Numerics;

/// <summary>The explorer: walks, runs and jumps with a Character Controller 3D, and moves the figure's arms, legs, head and scarf
/// to match. The figure has no skeleton: each part is an object of its own that turns around its joint.</summary>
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
    Entity figure, body, head, scarf, armLeft, armRight, legLeft, legRight, lantern;
    FollowCamera view = null!;
    Vector3? goal;
    bool running;
    Vector2 moving; // how it walks: x and z, units a second
    float sinceGround, sinceJump = 1f, stride, swing, air, fallSpeed, safeFor;
    int steps;

    public override void OnStart()
    {
        figure = Entity.FindChild("Figure")!.Value;
        body = figure.FindChild("Body")!.Value;
        legLeft = figure.FindChild("Leg Left")!.Value;
        legRight = figure.FindChild("Leg Right")!.Value;
        head = body.FindChild("Head")!.Value;
        scarf = body.FindChild("Scarf")!.Value;
        armLeft = body.FindChild("Arm Left")!.Value;
        armRight = body.FindChild("Arm Right")!.Value;
        lantern = armRight.FindChild("Lantern")!.Value;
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

        if (onGround && air > 0.25f && fallSpeed < -4f) Footstep(0.9f);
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

    void Footstep(float volume)
    {
        steps++;
        Audio.Play($"Audio/step{steps % 3 + 1}.wav", volume * 0.5f, 0.92f + steps * 37 % 10 * 0.016f);
    }

    void Animate(float dt, bool onGround)
    {
        float speed = moving.Length(), pace = Math.Clamp(speed / RunSpeed, 0f, 1f);
        float before = stride;
        if (onGround) stride += dt * (3.2f + speed * 1.75f) * MathF.Min(1f, speed * 2f);
        if (onGround && speed > 0.5f && MathF.Floor(before / MathF.PI) != MathF.Floor(stride / MathF.PI)) Footstep(0.35f + pace * 0.4f);
        swing += ((onGround ? pace : 0.25f) - swing) * (1f - MathF.Exp(-dt * 10f));
        float now = (float)Game.Time(), step = MathF.Sin(stride), reach = (14f + 34f * pace) * MathF.Min(1f, swing * 3f);
        bool flying = !onGround && air > 0.1f;

        figure.Rotation3d = new Vector3(0, Heading, 0);
        figure.LocalPosition = new Vector3(0, MathF.Abs(step) * 0.05f * swing, 0);
        Turn(body, -4f * pace - 5f * pace * pace, step * 3f * swing, 0);
        body.LocalPosition = new Vector3(0, MathF.Sin(now * 1.9f) * 0.006f, 0); // breathing
        Turn(legLeft, flying ? 28f : step * reach, 0, 0);
        Turn(legRight, flying ? -22f : -step * reach, 0, 0);
        Turn(armLeft, flying ? 40f : -step * reach * 0.8f, 0, flying ? -35f : -2f);
        float hold = 18f + step * reach * 0.22f; // the arm with the lantern stays in front
        Turn(armRight, hold, 0, flying ? 12f : 0f);
        Turn(lantern, -hold + MathF.Sin(stride - 0.6f) * 9f * swing + MathF.Sin(now * 1.3f) * 1.5f, 0, MathF.Cos(stride * 0.5f) * 5f * swing);
        Turn(head, 3f * pace + MathF.Sin(now * 0.7f) * 1.5f, MathF.Sin(now * 0.43f) * 5f * (1f - pace), 0);
        float wind = pace * 26f + (flying ? 18f : 0f);
        Turn(scarf, wind + MathF.Sin(now * (3f + 6f * pace)) * (2.5f + 5f * pace), MathF.Sin(now * (2.2f + 4f * pace)) * (2f + 5f * pace), 0);
    }

    /// <summary>Turns a part around its joint: degrees around its own X, Y and Z.</summary>
    static void Turn(Entity part, float x, float y, float z)
    {
        if (part.Transform is Transform t) t.Rotation = Quaternion.CreateFromYawPitchRoll(y * MathF.PI / 180f, x * MathF.PI / 180f, z * MathF.PI / 180f);
    }

    static float Degrees(float radians) => radians * 180f / MathF.PI;

    /// <summary>From one heading towards another, the short way around.</summary>
    public static float Turned(float from, float to, float part) => from + MathF.IEEERemainder(to - from, 360f) * part;
}
