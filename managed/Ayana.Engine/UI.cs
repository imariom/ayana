// Game UI elements by name (polish 3.18, docs/UI.md): shortcuts over Scene.Find and the UI components.
//
//     UI.SetText("Quest Text", $"Find the {left} ember shards");
//     if (UI.ProgressBar("Health") is UiProgressBar bar) bar.Value = health / 5f;
//     UI.Show("Pause Menu");

namespace Ayana;

/// <summary>Game UI elements by name: the element, one of its UI components, or null when there's none.</summary>
public static unsafe class UI
{
    /// <summary>The element called `name` (the first in the Hierarchy), or null.</summary>
    public static Entity? Find(string name) => Scene.Find(name);

    /// <summary>The UiText of the element called `name`, or null.</summary>
    public static UiText? Text(string name) => Scene.Find(name)?.UiText;
    /// <summary>The UiImage of the element called `name`, or null.</summary>
    public static UiImage? Image(string name) => Scene.Find(name)?.UiImage;
    /// <summary>The UiButton of the element called `name`, or null.</summary>
    public static UiButton? Button(string name) => Scene.Find(name)?.UiButton;
    /// <summary>The UiProgressBar of the element called `name`, or null.</summary>
    public static UiProgressBar? ProgressBar(string name) => Scene.Find(name)?.UiProgressBar;
    /// <summary>The UiSlider of the element called `name`, or null.</summary>
    public static UiSlider? Slider(string name) => Scene.Find(name)?.UiSlider;
    /// <summary>The UiToggle of the element called `name`, or null.</summary>
    public static UiToggle? Toggle(string name) => Scene.Find(name)?.UiToggle;
    /// <summary>The UiTextInput of the element called `name`, or null.</summary>
    public static UiTextInput? TextInput(string name) => Scene.Find(name)?.UiTextInput;

    /// <summary>Sets a UI Text's text; false when there's no such text.</summary>
    public static bool SetText(string name, string text)
    {
        if (TextInput(name) is UiTextInput input) input.Text = text;
        else if (Text(name) is UiText t) t.Text = text;
        else return false;
        return true;
    }

    /// <summary>The text of a UI Text (or a text input); empty when there's none.</summary>
    public static string GetText(string name) =>
        TextInput(name)?.Text ?? Text(name)?.Text ?? "";

    /// <summary>A progress bar's or slider's value, or a toggle's (1 on, 0 off); 0 when there's none.</summary>
    public static float Value(string name) =>
        ProgressBar(name)?.Value ?? Slider(name)?.Value ?? (Toggle(name) is UiToggle t ? (t.IsOn ? 1f : 0f) : 0f);

    /// <summary>Sets a progress bar's or slider's value, or a toggle (non-zero: on); false when there's none.</summary>
    public static bool SetValue(string name, float value)
    {
        if (ProgressBar(name) is UiProgressBar bar) bar.Value = value;
        else if (Slider(name) is UiSlider slider) slider.Value = value;
        else if (Toggle(name) is UiToggle toggle) toggle.IsOn = value != 0f;
        else return false;
        return true;
    }

    /// <summary>Shows a sprite sheet cell of a UI Image (counted from the top-left); false when there's none.</summary>
    public static bool SetFrame(string name, int frame)
    {
        if (Image(name) is not UiImage image) return false;
        image.Frame = frame;
        return true;
    }

    /// <summary>Shows (or hides) an element and what it holds: a menu, a prompt.</summary>
    public static void Show(string name, bool shown = true)
    {
        if (Scene.Find(name) is Entity e) e.Active = shown;
    }

    /// <summary>Hides an element and what it holds.</summary>
    public static void Hide(string name) => Show(name, false);

    /// <summary>Plays the element's UI Tween from the start; false when it has none.</summary>
    public static bool Play(string name) => Tween(name, 0);

    /// <summary>Plays the element's UI Tween backwards (a menu closing); false when it has none.</summary>
    public static bool Reverse(string name) => Tween(name, 1);

    /// <summary>Stops the element's UI Tween: it looks as designed again; false when it has none.</summary>
    public static bool Stop(string name) => Tween(name, 2);

    static bool Tween(string name, int what)
    {
        using var text = new Utf8Text(name, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* p = text.Bytes)
        {
            var s = new AyanaString(p, (nuint)text.Bytes.Length);
            byte r = what == 0 ? Api.Table->ui_play(Api.Context, s)
                   : what == 1 ? Api.Table->ui_reverse(Api.Context, s)
                               : Api.Table->ui_stop(Api.Context, s);
            Api.CheckError();
            return r != 0;
        }
    }
}
