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
    public static Entity? Find(string name)
    {
        using var text = new Utf8Text(name, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* p = text.Bytes)
        {
            Entity e;
            var has = Api.Table->ui_find(Api.Context, new AyanaString(p, (nuint)text.Bytes.Length), &e) != 0;
            Api.CheckError();
            return has ? e : null;
        }
    }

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

    // The shortcuts below call the engine's ui_* functions, so they behave exactly as in Lua and C++
    // (a slider's value is clamped and stepped, a text input wins over a UI Text, ...).

    /// <summary>Sets a UI Text's (or a text input's) text; false when there's no such text.</summary>
    public static bool SetText(string name, string text)
    {
        using var n = new Utf8Text(name, stackalloc byte[Utf8Text.StackBytes]);
        using var t = new Utf8Text(text, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* np = n.Bytes) fixed (byte* tp = t.Bytes)
        {
            var r = Api.Table->ui_set_text(Api.Context, new AyanaString(np, (nuint)n.Bytes.Length),
                                           new AyanaString(tp, (nuint)t.Bytes.Length));
            Api.CheckError();
            return r != 0;
        }
    }

    /// <summary>The text of a UI Text (or a text input); empty when there's none.</summary>
    public static string GetText(string name)
    {
        using var n = new Utf8Text(name, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* np = n.Bytes)
        {
            var r = Api.Table->ui_text(Api.Context, new AyanaString(np, (nuint)n.Bytes.Length));
            Api.CheckError();
            return r.ToString();
        }
    }

    /// <summary>A progress bar's or slider's value, or a toggle's (1 on, 0 off); 0 when there's none.</summary>
    public static float Value(string name)
    {
        using var n = new Utf8Text(name, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* np = n.Bytes)
        {
            var r = Api.Table->ui_value(Api.Context, new AyanaString(np, (nuint)n.Bytes.Length));
            Api.CheckError();
            return r;
        }
    }

    /// <summary>Sets a progress bar's or slider's value, or a toggle (non-zero: on); false when there's none.</summary>
    public static bool SetValue(string name, float value)
    {
        using var n = new Utf8Text(name, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* np = n.Bytes)
        {
            var r = Api.Table->ui_set_value(Api.Context, new AyanaString(np, (nuint)n.Bytes.Length), value);
            Api.CheckError();
            return r != 0;
        }
    }

    /// <summary>Shows a sprite sheet cell of a UI Image (counted from the top-left); false when there's none.</summary>
    public static bool SetFrame(string name, int frame)
    {
        using var n = new Utf8Text(name, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* np = n.Bytes)
        {
            var r = Api.Table->ui_set_frame(Api.Context, new AyanaString(np, (nuint)n.Bytes.Length), frame);
            Api.CheckError();
            return r != 0;
        }
    }

    /// <summary>Shows (or hides) an element and what it holds: a menu, a prompt; false when there's none.</summary>
    public static bool Show(string name, bool shown = true)
    {
        using var n = new Utf8Text(name, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* np = n.Bytes)
        {
            var r = Api.Table->ui_show(Api.Context, new AyanaString(np, (nuint)n.Bytes.Length), shown ? (byte)1 : (byte)0);
            Api.CheckError();
            return r != 0;
        }
    }

    /// <summary>Hides an element and what it holds; false when there's none.</summary>
    public static bool Hide(string name)
    {
        using var n = new Utf8Text(name, stackalloc byte[Utf8Text.StackBytes]);
        fixed (byte* np = n.Bytes)
        {
            var r = Api.Table->ui_hide(Api.Context, new AyanaString(np, (nuint)n.Bytes.Length));
            Api.CheckError();
            return r != 0;
        }
    }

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
