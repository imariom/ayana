-- Objects parity (tests/gameplay/objects): the same as Bullet.cs and Bullet.cpp. On the prefab and the template.
function on_enable(self) print(`parity: {self.name} on at frame {game.frame()}`) end
function on_start(self) print(`parity: {self.name} starts at frame {game.frame()}`) end
function on_disable(self) print(`parity: {self.name} off at frame {game.frame()}`) end
function on_destroy(self) print(`parity: {self.name} destroyed at frame {game.frame()}`) end
