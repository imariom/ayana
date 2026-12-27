#pragma once

// A* on a grid of cells (M3-G step 17, D-189): what pathfinding scripts and walking objects use, on a tilemap's
// solid tiles. Cells are integer (x, y); moves are to the 4 neighbours (6 on a hexagonal grid), and with `diagonal` also
// the 4 corners of a square or isometric cell when both sides of the corner are open (no squeezing between two blocked cells).

#include "ayana/core/Types.h"
#include "ayana/scene/Tilemap.h"

#include <functional>
#include <optional>
#include <vector>

namespace ayana::scene {

struct PathOptions {
    bool diagonal = true; // not on a hexagonal grid
    TileGrid grid;
    // The search stays inside this box (inclusive), so a goal walled off in open space can't search forever.
    Cell min{-1000, -1000}, max{1000, 1000};
    usize maxVisited = 200000;
};

// The cells from `start` to `goal`, both included; empty when there's no way (or `goal` is blocked). A blocked start
// is allowed (an object standing on a tile's edge).
std::vector<Cell> findPath(const std::function<bool(i32, i32)>& blocked, Cell start, Cell goal,
                           const PathOptions& options = {});

// Whether a tilemap cell is solid: a tile on any collision layer.
bool tileBlocked(const Tilemap& map, i32 x, i32 y);
// The search box for a tilemap: its collision layers' tiles plus `margin` cells all round, and the two ends.
PathOptions tilemapPathOptions(const Tilemap& map, Cell start, Cell goal, bool diagonal, i32 margin = 8);

} // namespace ayana::scene
