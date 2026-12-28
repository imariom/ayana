function on_update(self, dt)
    self.UiText.text = "Coins " .. (game.state.coins or 0) .. " / " .. (game.state.all or 0)
end
