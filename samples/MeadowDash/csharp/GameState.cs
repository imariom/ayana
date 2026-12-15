// GameState.cs: what lasts from level to level: the score, the lives and the level. Lua keeps it in game.state;
// C# keeps it in static fields, which carry on across scene loads like every script's statics. The same as
// GameState.h in C++.
public static class GameState
{
    public static int Score;
    public static int Lives = 3;
    public static int Level = 1;
}
