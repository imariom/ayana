// Settings.cs: the settings menu (Scenes/Settings.scene, added over the main menu or the pause menu). Volumes,
// fullscreen and the language are kept in save data; the jump rebind is kept by the engine. The same as
// Settings.lua and Settings.cpp.
using Ayana;
using System;

public class Settings : Behaviour
{
    bool listening;

    void ShowJump()
    {
        UI.SetText("Rebind Jump Label",
                   listening ? Text.Get("settings.press_key") : $"{Text.Get("settings.jump")} {Input.Binding("jump", 1)}");
    }

    static void SetVolume(string group, string slider)
    {
        float v = UI.Value(slider);
        Audio.SetVolume(group, v);
        Save.Set($"volume.{group}", v);
        Engine.Print($"game: {group} volume {MathF.Round(v * 100)}%");
    }

    public override void OnStart()
    {
        UI.SetValue("Master Volume", Audio.Volume("master"));
        UI.SetValue("Music Volume", Audio.Volume("music"));
        UI.SetValue("Effects Volume", Audio.Volume("effects"));
        UI.SetValue("Fullscreen", Display.Fullscreen() ? 1 : 0);
        ShowJump();
    }

    public override void OnUpdate(float dt)
    {
        if (!listening) return;
        string key = Input.LastPressed();
        if (key != "" && !key.StartsWith("mouse_")) // the click on the button isn't the new key
        {
            listening = false;
            Input.Rebind("jump", 1, key);
            ShowJump();
            Engine.Print($"game: jump is now {key}");
        }
    }

    public void MasterVolume() => SetVolume("master", "Master Volume");
    public void MusicVolume() => SetVolume("music", "Music Volume");
    public void EffectsVolume() => SetVolume("effects", "Effects Volume");

    public void Fullscreen()
    {
        bool on = UI.Value("Fullscreen") > 0.5f;
        Display.SetFullscreen(on);
        Save.Set("fullscreen", on);
        Engine.Print($"game: fullscreen {(on ? "true" : "false")}");
    }

    public void NextLanguage()
    {
        int count = Text.LanguageCount();
        string next = Text.LanguageAt(1);
        for (int i = 1; i <= count; i++)
            if (Text.LanguageAt(i) == Text.Language()) next = Text.LanguageAt(i % count + 1);
        Text.SetLanguage(next);
        Save.Set("language", next);
        Events.Emit("language", next);
        ShowJump();
        Engine.Print($"game: language {next}");
    }

    public void RebindJump()
    {
        listening = true;
        ShowJump();
    }

    public void Back() => Scene.Unload("Scenes/Settings.scene");
}
