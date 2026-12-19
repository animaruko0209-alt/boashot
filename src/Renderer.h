#pragma once

#include "Game.h"

#include <string>

namespace boa {

// Game の状態を読み取り、DxLib のバックバッファーに1フレーム分を描く。
class Renderer {
public:
    bool initialize();
    void shutdown();
    int arenaHeight() const { return arenaHeight_; }
    void drawScene(const Game& g, float menuTime, bool saveFailed) const;

private:
    int scene = -1;
    int playerJet = -1, enemyJet = -1, starGlow = -1;
    int screenWidth = 0, screenHeight = 0, panelWidth = 0;
    int arenaHeight_ = DefaultArenaHeight;
    int fontSmall = -1, fontBody = -1, fontTitle = -1, fontHero = -1;

    void text(int x, int y, const std::wstring& value, unsigned color, int font = -1) const;
    void centered(int y, const std::wstring& value, unsigned color, int font = -1) const;
    void title(const Game& g, float time) const;
    void drawGame(const Game& g, bool sideHud) const;
    void drawBossWarning(const Game& g) const;
    void drawHud(const Game& g) const;
    void drawSideHud(const Game& g, int left, int right, int width, int height, bool saveFailed) const;
    void drawLevelMeter(const Game& g, int x, int y, int width) const;
    void drawAbsorbMeter(const Game& g, int x, int y, int width) const;
    void drawActionCard(const Game& g, int index, int x, int y, int width) const;
    void drawSkill(const Game& g, int x, int y) const;
    void playerSprite(Vec p, float time, bool absorbing, float scale = 1.f) const;
    void enemySprite(const Enemy& e, const Game& g) const;
};

} // namespace boa
