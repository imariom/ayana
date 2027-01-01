// GameState.cs: what Garden and both Pips share. Lua keeps it in game.state. The same as GameState.h in C++.
public static class GameState
{
    public static bool Playing, Two; // is a round on, and has a second player joined
    public static int Winner; // 0 or 1, and -1 for a draw
    public static readonly int[] Carried = new int[2]; // berries on each one's head
    public static readonly bool[] Bumping = new bool[2];
}
