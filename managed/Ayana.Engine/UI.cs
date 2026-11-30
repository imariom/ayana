// Game UI elements by name (polish 3.18, docs/UI.md): shortcuts over Scene.Find and the UI components.
//
//     UI.SetText("Quest Text", $"Find the {left} ember shards");
//     if (UI.ProgressBar("Health") is UiProgressBar bar) bar.Value = health / 5f;
//     UI.Show("Pause Menu");

namespace Ayana;

/// <summary>Game UI elements by name: the element, one of its UI components, or null when there's none.</summary>
public static class UI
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
        if (Text(name) is not UiText t) return false;
        t.Text = text;
        return true;
    }

    /// <summary>Shows (or hides) an element and what it holds: a menu, a prompt.</summary>
    public static void Show(string name, bool shown = true)
    {
        if (Scene.Find(name) is Entity e) e.Active = shown;
    }

    /// <summary>Hides an element and what it holds.</summary>
    public static void Hide(string name) => Show(name, false);
}
