using Ayana;
using System;
using System.Collections.Generic;

/// <summary>The game: how far the hero has got, the seeded random generator, and the UI (D-112): the title
/// screen, the HUD's hearts and embers, banners and prompts, the pause menu (Escape) and the end. The UI's
/// buttons call StartGame, Resume and StartOver. Other scripts find it with World.Game().</summary>
public class GameManager : Behaviour
{
    /// <summary>Off: play at once, without the title screen.</summary>
    public bool ShowTitle = true;

    // Set here rather than in OnStart: others may use them before this script has started.
    public Random Random { get; private set; } = new(36); // one generator: the same input plays the same game
    public int Embers { get; private set; }
    public bool Won { get; private set; }
    public bool Started { get; private set; }
    public bool Paused { get; private set; }
    /// <summary>Whether the hero and the wolves move: after Start, and not while paused.</summary>
    public bool Playing => Started && !Paused;

    // What each message says. Banners go at the top, prompts at the bottom.
    static readonly Dictionary<string, (string Title, string Text, bool Prompt)> Messages = new()
    {
        ["Title"] = ("Emberwood: First Night", "Find the three ember shards and carry them to the shrine.", false),
        ["Fallen"] = ("You fell...", "Back at the village. The embers you found are still yours.", false),
        ["Chest"] = ("", "The chest heals you.", true),
        ["Shrine"] = ("", "Carry all three embers here to light the shrine.", true),
        ["Embers"] = ("", "All three embers! Now to the shrine, north of the village.", true),
    };

    // Filled in OnStart: not readonly, so a hot reload keeps them.
    Entity banner = Entity.None, prompt = Entity.None, titleScreen = Entity.None, pauseMenu = Entity.None, winMenu = Entity.None;
    List<Entity> hearts = new(), slots = new();
    PlayerController player = null!;
    Entity shown = Entity.None;
    float timeLeft;

    public override void OnStart()
    {
        player = World.Player();
        banner = Find("Banner");
        prompt = Find("Prompt");
        titleScreen = Find("Title Screen");
        pauseMenu = Find("Pause Menu");
        winMenu = Find("Win Menu");
        for (int i = 1; i <= 5; ++i) hearts.Add(Find($"Heart {i}"));
        for (int i = 1; i <= World.EmbersNeeded; ++i) slots.Add(Find($"Ember Slot {i}"));
        Engine.Print("Emberwood: find the 3 ember shards and light the shrine");
        if (ShowTitle && !titleScreen.IsNone) titleScreen.Active = true;
        else StartGame();
    }

    static Entity Find(string name) => Scene.Find(name) ?? Entity.None;

    /// <summary>The title screen's Start button.</summary>
    public void StartGame()
    {
        if (Started) return;
        Started = true;
        if (!titleScreen.IsNone) titleScreen.Active = false;
        Show("Title", 6f);
    }

    /// <summary>Shows a message (Messages) for a while; a newer one replaces it. "Win" opens the end menu.</summary>
    public void Show(string name, float seconds)
    {
        if (name == "Win")
        {
            Hide();
            if (!winMenu.IsNone) winMenu.Active = true;
            return;
        }
        if (!Messages.TryGetValue(name, out var m)) return;
        Hide();
        shown = m.Prompt ? prompt : banner;
        if (shown.IsNone) return;
        SetText(m.Prompt ? "Prompt Text" : "Banner Text", m.Text);
        if (!m.Prompt) SetText("Banner Title", m.Title);
        shown.Active = true;
        timeLeft = seconds;
    }

    static void SetText(string element, string text)
    {
        if (Scene.Find(element)?.UiText is UiText t) t.Text = text;
    }

    void Hide()
    {
        if (!shown.IsNone) shown.Active = false;
        shown = Entity.None;
    }

    public void CollectEmber() => Embers++;

    public void Win() => Won = true;

    /// <summary>The pause menu's Resume button (and Escape again).</summary>
    public void Resume()
    {
        Paused = false;
        if (!pauseMenu.IsNone) pauseMenu.Active = false;
    }

    /// <summary>The pause menu's Start Over and the end menu's Play Again.</summary>
    public void StartOver() => Game.Restart();

    public override void OnUpdate(float dt)
    {
        if (Started && !Won && Input.Pressed("escape"))
        {
            if (Paused) Resume();
            else
            {
                Paused = true;
                if (!pauseMenu.IsNone) pauseMenu.Active = true;
            }
        }
        if (Won && Input.Pressed("r")) StartOver();

        // The HUD.
        for (int i = 0; i < hearts.Count; ++i)
            if (hearts[i].UiImage is UiImage heart) heart.Frame = i < player.Health ? 0 : 1;
        for (int i = 0; i < slots.Count; ++i)
            if (slots[i].UiImage is UiImage slot) slot.Frame = i < Embers ? 1 : 0;

        if (shown.IsNone || Paused) return;
        timeLeft -= dt;
        if (timeLeft <= 0f) Hide();
    }
}
