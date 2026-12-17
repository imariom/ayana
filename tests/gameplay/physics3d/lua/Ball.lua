-- The same as Ball.cs and Ball.cpp.
function on_trigger_enter(self, other) print(`parity: ball enters {other.name}`) end
function on_trigger_exit(self, other) print(`parity: ball leaves {other.name}`) end
function on_collision_enter(self, other) print(`parity: ball hits {other.name}`) end
function on_collision_exit(self, other) print(`parity: ball parts from {other.name}`) end
