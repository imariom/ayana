-- What the maps put wherever an object has the class Coin.
function on_start(self)
    game.state.all = (game.state.all or 0) + 1
end

function on_trigger_enter(self, other)
    if other.tag ~= "Player" then return end
    game.state.coins = game.state.coins + 1
    self:destroy()
end
