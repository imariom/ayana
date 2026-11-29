/// <summary>State every script shares (Lua's game.state). The player resets it when the level starts.
/// Static fields start over when the scripts are hot-reloaded.</summary>
public static class GameState
{
    public static int Score;
}
