using Ayana;
using System;
using System.Collections.Generic;
using System.Numerics;

/// <summary>The game: the star shards found, the lantern's oil, coming back from the water, and the interface: the title, the HUD
/// with its compass, the pause menu and the end.</summary>
public class LostGate : Behaviour
{
    /// <summary>Off: play at once, without the title screen.</summary>
    public bool ShowTitle = true;
    public float OilSeconds = 150f; // how long the lantern burns

    public const int ShardsNeeded = 5;
    public int Shards { get; private set; }
    public float Oil { get; private set; } = 1f;
    public bool Started { get; private set; }
    public bool Won { get; private set; }

    static readonly Vector3 Found = new(1f, 0.78f, 0.36f);
    Entity hud, note, gate;
    Explorer explorer = null!;
    FollowCamera view = null!;
    readonly List<Entity> letters = new(), pips = new();
    Entity marker, glow;
    float noteLeft, seconds, returnIn = -1f;
    Vector3 returnTo, lastStop;
    bool paused;

    /// <summary>The game's script, for the others.</summary>
    public static LostGate Find() => Scene.Find("Game")!.Value.GetScript<LostGate>()!;

    public override void OnStart()
    {
        explorer = Scene.FindTag("Player")!.Value.GetScript<Explorer>()!;
        view = Scene.Find("Camera")!.Value.GetScript<FollowCamera>()!;
        gate = Scene.Find("Gate")!.Value;
        hud = Scene.Find("HUD")!.Value;
        note = Scene.Find("Note")!.Value;
        marker = Scene.Find("Compass Gate")!.Value;
        glow = Scene.Find("Lantern Light")!.Value;
        foreach (char c in "NWSE") letters.Add(Scene.Find($"Compass {c}")!.Value); // as the heading grows: to the left
        for (int i = 1; i <= ShardsNeeded; ++i) pips.Add(Scene.Find($"Star {i}")!.Value);
        lastStop = explorer.Position;
        Screen.Fade(1f, 0f, Vector3.Zero);
        Screen.Fade(0f, 1.2f);
        Music.Play("Audio/music.wav", 2f);
        Music.SetVolume(0.45f);
        if (!ShowTitle) StartGame();
    }

    /// <summary>The title's Start button.</summary>
    public void StartGame()
    {
        if (Started) return;
        Started = true;
        UI.Hide("Title Screen");
        hud.Active = true;
        Hold(false);
        Say("Follow the path. The old stones will carry you.", 6f);
        Engine.Print("The Lost Gate: find five star shards");
    }

    /// <summary>The pause menu's Resume button, and Escape again.</summary>
    public void Resume()
    {
        if (!paused) return;
        paused = false;
        UI.Hide("Pause Menu");
        Game.Resume();
        Hold(false);
    }

    public void StartOver()
    {
        Game.Resume();
        Game.Restart();
    }

    public void QuitGame() => Game.Quit();

    /// <summary>Takes the controls away for a menu (and frees the mouse), or gives them back.</summary>
    void Hold(bool held)
    {
        explorer.Controlled = view.Controlled = !held;
        Input.SetCursorLocked(!held);
    }

    /// <summary>Shows a line at the bottom for a while.</summary>
    public void Say(string text, float time)
    {
        UI.SetText("Note Text", text);
        note.Active = true;
        noteLeft = time;
    }

    public void TakeShard()
    {
        Shards++;
        Oil = MathF.Min(1f, Oil + 0.25f);
        Engine.Print($"Star shard {Shards} of {ShardsNeeded}");
        if (Shards < ShardsNeeded)
        {
            Say(Shards == 1 ? "A star shard! Four more to find." : $"Star shard {Shards} of {ShardsNeeded}", 3.5f);
            return;
        }
        UI.SetText("Quest Text", "Walk through the gate");
        Say("The gate is awake! Go to the ruins.", 6f);
        gate.GetScript<Gate>()!.Open();
    }

    /// <summary>At a lantern post: full again, and the place to wake up at.</summary>
    public void Refill(Vector3 place)
    {
        if (Oil < 0.97f) Audio.Play("Audio/lantern.wav", 0.7f);
        Oil = 1f;
        lastStop = place;
    }

    /// <summary>The explorer went through the gate.</summary>
    public void Win()
    {
        if (Won) return;
        Won = true;
        Hold(true);
        view.Still = true; // the explorer walks on, into the light
        hud.Active = false;
        Audio.Play("Audio/win.wav", 0.9f);
        UI.SetText("Win Text", $"All five star shards in {(int)seconds / 60}:{(int)seconds % 60:00}");
        UI.Show("Win Menu");
        Engine.Print("The gate is found: you win");
    }

    void ComeBack(Vector3 to, string why, string sound)
    {
        if (returnIn >= 0f) return;
        returnIn = 0.45f;
        returnTo = to;
        explorer.Controlled = false;
        Screen.Fade(1f, 0.35f, new Vector3(0.05f, 0.04f, 0.07f));
        Audio.Play(sound, 0.8f);
        Say(why, 3f);
    }

    public override void OnUpdate(float dt)
    {
        if (Started && !Won && (Input.Pressed("escape") || Input.PadPressed("start")))
        {
            if (paused) Resume();
            else
            {
                paused = true;
                Hold(true);
                UI.Show("Pause Menu");
                Game.Pause();
            }
        }
        if (!Started || paused) return;
        if (!Won)
        {
            seconds += dt;
            Oil = MathF.Max(0f, Oil - dt / OilSeconds);
            Vector3 at = explorer.Position;
            if (at.Y < -0.95f && at.Z > -10.5f) ComeBack(explorer.SafeGround, "Cold! Watch your step by the stream.", "Audio/splash.wav");
            else if (Oil <= 0f) ComeBack(lastStop, "Your lantern went out. Lantern posts light it again.", "Audio/out.wav");
        }
        if (returnIn >= 0f && (returnIn -= dt) < 0f)
        {
            explorer.PutAt(returnTo + new Vector3(0, 0.15f, 0));
            explorer.Controlled = !Won;
            if (Oil <= 0f) Oil = 1f;
            Screen.Fade(0f, 0.6f);
        }
        ShowHud(dt);
    }

    void ShowHud(float dt)
    {
        UI.SetValue("Oil Track", Oil);
        for (int i = 0; i < pips.Count; ++i)
            if (pips[i].UiImage is UiImage pip) pip.Color = i < Shards ? new Vector4(Found, 1f) : new Vector4(0.2f, 0.16f, 0.2f, 0.85f);
        if (glow.Light is Light light)
        {
            float now = (float)Game.Time(), flicker = 1f + 0.07f * MathF.Sin(now * 11f) + 0.05f * MathF.Sin(now * 17.3f);
            light.Intensity = (0.5f + 2.7f * MathF.Min(1f, Oil * 3f)) * flicker;
        }
        // The compass: what's ahead is at the top. North is -Z.
        for (int i = 0; i < letters.Count; ++i) Around(letters[i], i * 90f - view.Yaw, 93f);
        Vector3 to = gate.Position - explorer.Position;
        Around(marker, MathF.Atan2(-to.X, -to.Z) * 180f / MathF.PI - view.Yaw, 93f);

        if (noteLeft > 0f && (noteLeft -= dt) <= 0f) note.Active = false;
    }

    /// <summary>Puts a part of the compass on its ring, `left` degrees to the left of the top.</summary>
    static void Around(Entity part, float left, float radius)
    {
        float a = left * MathF.PI / 180f;
        if (part.UiRect is UiRect r) r.Position = new Vector2(-MathF.Sin(a), -MathF.Cos(a)) * radius;
    }
}
