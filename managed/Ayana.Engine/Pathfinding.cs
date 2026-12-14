// Pathfinding.Find (M3-G step 17, D-189): a way across a map's Tilemap around its solid tiles, on the Internal
// path_find / path_point. The same as Lua's path.find and C++'s path::find. `Pathfinding`, not `Path`: game code
// imports System.IO, which has a Path of its own.
//
//     Vector3[]? way = Pathfinding.Find(level, Position, target);

using System.Numerics;

namespace Ayana;

/// <summary>Pathfinding on a Tilemap: A* around the tiles of its collision layers. Objects can also walk a path
/// themselves: <c>entity.WalkTo(map, target, speed)</c>.</summary>
public static unsafe class Pathfinding
{
    /// <summary>A way across `map`'s Tilemap from the cell `from` is in to the cell `to` is in, around tiles on its
    /// collision layers: the cells' middles after the start's, or null when there's none. `diagonal`: corners too,
    /// never squeezing between two solid cells.</summary>
    public static Vector3[]? Find(Entity map, Vector3 from, Vector3 to, bool diagonal = true)
    {
        int n = Api.Table->path_find(Api.Context, map, from, to, diagonal ? (byte)1 : (byte)0);
        Api.CheckError();
        if (n == 0) return null;
        var points = new Vector3[n];
        for (int i = 0; i < n; ++i) points[i] = Api.Table->path_point(Api.Context, i + 1);
        Api.CheckError();
        return points;
    }
}
