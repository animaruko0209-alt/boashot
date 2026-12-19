#include "Renderer.h"

#include "DxLib.h"

namespace boa {
namespace {

struct Rgb {
    int red, green, blue;

    unsigned color() const { return GetColor(red, green, blue); }
};

constexpr Rgb CyanRgb{77, 227, 233}, GoldRgb{255, 198, 98};
constexpr Rgb RedRgb{255, 100, 116}, VioletRgb{174, 166, 255};
constexpr Rgb WhiteRgb{228, 241, 247}, TrackRgb{30, 43, 59};
constexpr Rgb AbsorbRgb{66, 217, 199}, XpRgb{174, 155, 255};
const unsigned Ink = GetColor(7, 13, 27), White = WhiteRgb.color();
const unsigned Cyan = CyanRgb.color(), Gold = GoldRgb.color();
const unsigned Red = RedRgb.color(), Muted = GetColor(120, 148, 169);
const unsigned Violet = VioletRgb.color(), Green = GetColor(132, 233, 169);
const unsigned Ricochet = GetColor(255, 209, 92), SplittingRicochet = GetColor(255, 130, 214);
const unsigned Track = TrackRgb.color(), Rule = GetColor(39, 62, 78);
const unsigned Panel = GetColor(13, 22, 38);
const unsigned PlayerHp = GetColor(131, 223, 131), Energy = GetColor(91, 168, 255);
const unsigned StageProgress = GetColor(145, 168, 190), BossHp = GetColor(255, 100, 128);
const unsigned Cooldown = GetColor(150, 162, 178);
constexpr int BottomHudHeight = Height - Top - DefaultArenaHeight;
constexpr int PanelHeight = 620, PanelGap = 18, MinPanelWidth = 184, MaxPanelWidth = 320;

unsigned blendColor(Rgb from, Rgb to, float amount) {
    const auto blend = [amount](int start, int end) {
        return static_cast<int>(std::lround(start + (end - start) * amount));
    };
    return GetColor(blend(from.red, to.red), blend(from.green, to.green), blend(from.blue, to.blue));
}

unsigned absorbColor(float elapsedTime, Rgb start) {
    // 残り半分で黄色、残り8分の1で赤にする。
    constexpr float GoldAt = .5f, RedAt = .875f;
    const float elapsed = clamp(elapsedTime / AbsorbDuration, 0.f, RedAt);
    if (elapsed < GoldAt)
        return blendColor(start, GoldRgb, elapsed / GoldAt);
    return blendColor(GoldRgb, RedRgb, (elapsed - GoldAt) / (RedAt - GoldAt));
}

// DxLib の図形描画に渡す座標へ変換する。
void box(int x, int y, int w, int h, unsigned color, bool fill = true) {
    DrawBox(x, y, x + w, y + h, color, fill ? TRUE : FALSE);
}

void line(float x, float y, float x2, float y2, unsigned color, int width = 1) {
    DrawLine(
        static_cast<int>(x), static_cast<int>(y),
        static_cast<int>(x2), static_cast<int>(y2),
        color, width);
}

void circle(Vec p, float radius, unsigned color, bool fill = true) {
    DrawCircle(
        static_cast<int>(p.x), static_cast<int>(p.y), static_cast<int>(radius),
        color, fill ? TRUE : FALSE);
}

void triangle(Vec a, Vec b, Vec c, unsigned color, bool fill = true) {
    DrawTriangle(
        static_cast<int>(a.x), static_cast<int>(a.y),
        static_cast<int>(b.x), static_cast<int>(b.y),
        static_cast<int>(c.x), static_cast<int>(c.y),
        color, fill ? TRUE : FALSE);
}

std::wstring number(float n) {
    return std::to_wstring(static_cast<int>(std::max(0.f, n)));
}

std::wstring waveLabel(int wave) {
    return L"WAVE " + std::to_wstring(std::max(1, wave)) + L" / " + std::to_wstring(WavesPerStage);
}

float stageProgress(const Game& g) {
    if (g.wave == 0) return 0.f;
    const float enemiesInWave = static_cast<float>(WaveEnemyCounts[g.wave - 1]);
    const float remaining = static_cast<float>(g.enemies.size());
    return (g.wave - 1) + clamp(1.f - remaining / enemiesInWave, 0.f, 1.f);
}

std::wstring seconds(float value) {
    const int tenths = static_cast<int>(std::ceil(std::max(0.f, value) * 10.f));
    return std::to_wstring(tenths / 10) + L"." + std::to_wstring(tenths % 10) + L" 秒";
}

struct StarLayer {
    int count;
    float speed, trail;
    Rgb color;
};

// 視点に近いほど移動量と見かけの大きさが同じ比率で増える。
constexpr StarLayer DistantStars{96, 12.f, 0.f, {42, 59, 79}};
constexpr std::array NearerStars{
    StarLayer{55, 42.f, 2.f, {62, 84, 110}},
    StarLayer{28, 110.f, 8.f, {89, 120, 145}},
    StarLayer{12, 220.f, 26.f, {113, 147, 166}}
};

int makeStarGlow() {
    constexpr int Size = 64;
    const int image = MakeARGB8ColorSoftImage(Size, Size);
    if (image < 0)
        return -1;

    // 輪郭から中心へ滑らかに透明度が変わる、ぼけた光をテクスチャにする。
    for (int y = 0; y < Size; ++y) {
        const float dy = (y + .5f) * 2.f / Size - 1.f;
        for (int x = 0; x < Size; ++x) {
            const float dx = (x + .5f) * 2.f / Size - 1.f;
            const float falloff = std::max(0.f, 1.f - dx * dx - dy * dy);
            const int alpha = static_cast<int>(std::lround(165.f * falloff * falloff));
            DrawPixelSoftImage(image, x, y, 255, 255, 255, alpha);
        }
    }
    const int graph = CreateGraphFromSoftImage(image);
    DeleteSoftImage(image);
    return graph;
}

float firstScrollY(float position, float speed, float period, float time, int worldTop, float scale) {
    const float tileHeight = period * scale;
    const float y = std::fmod(worldTop + (position + time * speed) * scale, tileHeight);
    // 直前のタイルも描き、光跡や惑星が画面上端で途切れないようにする。
    return y > 0.f ? y - tileHeight : y;
}

void drawStarLayer(const StarLayer& layer, int glow, uint32_t seed, float time, int x, int worldTop, int height, float scale) {
    // 毎フレーム同じ星の配置を再現する。戦闘用の乱数には影響しない。
    const auto random = [&seed]() {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<float>(seed >> 8) / 16777216.f;
    };
    const unsigned color = layer.color.color();
    const float diameter = layer.speed / DistantStars.speed * scale;
    const float radius = diameter / 2.f;
    const float tileHeight = Height * scale;
    if (diameter > 1.f)
        SetDrawBright(layer.color.red, layer.color.green, layer.color.blue);
    for (int i = 0; i < layer.count; ++i) {
        const float starX = x + random() * Width * scale;
        const float starY = random() * Height;
        const float trail = layer.trail * (.65f + random() * .7f) * scale;
        for (float y = firstScrollY(starY, layer.speed, Height, time, worldTop, scale);
             y < height; y += tileHeight) {
            if (y + trail + diameter <= 0)
                continue;
            if (diameter <= 1.f) {
                box(static_cast<int>(starX), static_cast<int>(std::lround(y + trail)), 1, 1, color);
                continue;
            }
            DrawExtendGraphF(starX - radius, y, starX + radius, y + trail + diameter, glow, TRUE);
        }
    }
    SetDrawBright(255, 255, 255);
}

void drawPlanet(float time, int x, int worldTop, int height, float scale) {
    constexpr float Period = Height * 2.f;
    const float radius = 339 * scale;
    // 恒星よりさらにゆっくり流れる惑星も、画面外で繰り返す。
    SetDrawBlendMode(DX_BLENDMODE_ALPHA, 100);
    for (float y = firstScrollY(550.f, 6.f, Period, time, worldTop, scale);
         y < height + radius; y += Period * scale) {
        if (y + radius <= 0)
            continue;
        const Vec planet{x + (Width + 40) * scale, y};
        circle(planet, 328 * scale, GetColor(19, 29, 49));
        circle(planet, 328 * scale, GetColor(65, 105, 127), false);
        circle(planet, radius, GetColor(40, 68, 88), false);
    }
    SetDrawBlendMode(DX_BLENDMODE_NOBLEND, 0);
}

void background(int glow, float time, int x = 0, int worldTop = 0, int height = Height, float scale = 1.f) {
    const int width = static_cast<int>(std::lround(Width * scale));
    box(x, 0, width, height, Ink);

    // 同じ座標系で奥から手前へ重ね、戦闘領域の上下でも背景をつなげる。
    drawPlanet(time, x, worldTop, height, scale);
    drawStarLayer(DistantStars, glow, 0x1287u, time, x, worldTop, height, scale);
    SetDrawMode(DX_DRAWMODE_BILINEAR);
    for (size_t i = 0; i < NearerStars.size(); ++i)
        drawStarLayer(NearerStars[i], glow, 0x6321u + static_cast<uint32_t>(i) * 1021u,
                      time, x, worldTop, height, scale);
    SetDrawMode(DX_DRAWMODE_NEAREST);
}

void drawJet(Vec p, int graph, float scale) {
    // 右向きの自機と左向きの敵機を回転し、それぞれ画面上と画面下へ向ける。
    SetDrawMode(DX_DRAWMODE_BILINEAR);
    DrawRotaGraphF(p.x, p.y, scale, -Pi / 2, graph, TRUE);
    SetDrawMode(DX_DRAWMODE_NEAREST);
}

void cone(const Game& g) {
    if (!g.absorbing)
        return;

    constexpr int segments = 28;
    float a = g.halfAngle(), r = g.range();
    const unsigned color = absorbColor(g.absorbTime, g.onParadeTime > 0 ? VioletRgb : CyanRgb);

    // 敵弾を見失わないよう塗りは半透明にし、色の変化は輪郭でも分かるようにする。
    SetDrawBlendMode(DX_BLENDMODE_ALPHA, 41);
    for (int i = 0; i < segments; ++i) {
        float angle1 = -a + 2 * a * i / segments,
              angle2 = -a + 2 * a * (i + 1) / segments;
        triangle(
            g.player,
            g.player + Vec{std::sin(angle1) * r, -std::cos(angle1) * r},
            g.player + Vec{std::sin(angle2) * r, -std::cos(angle2) * r},
            color);
    }
    SetDrawBlendMode(DX_BLENDMODE_ALPHA, 190);
    for (int i = 0; i < segments; ++i) {
        float a1 = -a + 2 * a * i / segments,
              a2 = -a + 2 * a * (i + 1) / segments;
        Vec v1 = g.player + Vec{std::sin(a1) * r, -std::cos(a1) * r};
        Vec v2 = g.player + Vec{std::sin(a2) * r, -std::cos(a2) * r};
        line(v1.x, v1.y, v2.x, v2.y, color, 2);
    }
    for (float side : {-a, a})
        line(
            g.player.x, g.player.y,
            g.player.x + std::sin(side) * r, g.player.y - std::cos(side) * r,
            color, 2);

    SetDrawBlendMode(DX_BLENDMODE_NOBLEND, 0);
}

void meterFill(int x, int y, int w, float amount, float maximum, unsigned color) {
    if (maximum <= 0)
        return;

    const int filled = static_cast<int>(w * clamp(amount / maximum, 0, 1));
    if (filled > 0)
        box(x, y, filled, 8, color);
}

void meter(int x, int y, int w, float amount, float maximum, unsigned color, unsigned track = Track) {
    box(x, y, w, 8, track);
    meterFill(x, y, w, amount, maximum, color);
}

void drawGimmick(const Game& g) {
    const Vec p = g.hazardPosition();
    switch (g.activeGimmick()) {
    case Gimmick::Gravity:
        SetDrawBlendMode(DX_BLENDMODE_ALPHA, 36);
        circle(p, 142, Violet);
        SetDrawBlendMode(DX_BLENDMODE_NOBLEND, 0);
        for (int i = 0; i < 3; ++i) {
            const float radius = 50.f + std::fmod(g.clock * 39.f + i * 33.f, 98.f);
            circle(p, radius, Rule, false);
        }
        circle(p, 34, Violet);
        circle(p, 30, Ink);
        break;
    case Gimmick::Terrain:
        circle(p, TerrainRadius, GetColor(58, 60, 82));
        circle(p + Vec{-21, -16}, 27, Track);
        circle(p + Vec{20, 34}, 37, Track);
        circle(p + Vec{39, -31}, 13, Track);
        circle(p, TerrainRadius, Muted, false);
        break;
    case Gimmick::Crossfire:
        circle(p, 24, Track);
        triangle(p + Vec{0, 26}, p + Vec{-17, -18}, p + Vec{17, -18}, Green);
        circle(p, 7, Ink);
        break;
    default:
        break;
    }
}

void drawChargeGuide(const Game& g) {
    if (!g.charging) return;

    const Vec origin = g.shotOrigin();
    const float radius = g.chargeShotRadius();
    const int center = static_cast<int>(origin.x);
    const int left = static_cast<int>(origin.x - radius);
    const int right = static_cast<int>(origin.x + radius);
    const int bottom = static_cast<int>(origin.y);
    const bool ready = g.charge >= MinCharge;
    const unsigned color = ready ? Gold : Muted;

    SetDrawBlendMode(DX_BLENDMODE_ALPHA, ready ? 30 : 18);
    box(left, Top, right - left, bottom - Top, color);
    SetDrawBlendMode(DX_BLENDMODE_ALPHA, ready ? 120 : 64);
    DrawLine(left, Top, left, bottom, color);
    DrawLine(right, Top, right, bottom, color);
    SetDrawBlendMode(DX_BLENDMODE_ALPHA, ready ? 205 : 100);
    for (int y = bottom; y > Top; y -= 28)
        DrawLine(center, y, center, std::max(Top, y - 12), color, 2);
    SetDrawBlendMode(DX_BLENDMODE_NOBLEND, 0);
}

void drawShot(const Shot& shot) {
    if (shot.kind == ShotKind::Normal) {
        line(shot.p.x, shot.p.y + 14, shot.p.x, shot.p.y, Gold, 3);
        circle(shot.p, shot.radius, White);
        return;
    }

    if (shot.kind == ShotKind::Grenade) {
        line(shot.p.x, shot.p.y + 20, shot.p.x, shot.p.y, Red, 3);
        circle(shot.p, shot.radius + 3, Gold, false);
        circle(shot.p, shot.radius, Red);
        circle(shot.p, 3, White);
        return;
    }

    SetDrawBlendMode(DX_BLENDMODE_ADD, 80);
    circle(shot.p, shot.radius + 12, Gold);
    line(shot.p.x, shot.p.y + 75, shot.p.x, shot.p.y, Gold, static_cast<int>(shot.radius));
    SetDrawBlendMode(DX_BLENDMODE_NOBLEND, 0);
    circle(shot.p, shot.radius, Gold);
    circle(shot.p, shot.radius * .5f, White);
}

void drawBullet(const Bullet& bullet, float absorbTime) {
    const Vec p = bullet.p;
    const float r = bullet.radius;
    if (bullet.rock) {
        triangle(p + Vec{-r, -.4f * r}, p + Vec{.35f * r, -r}, p + Vec{r, .55f * r}, Red);
        triangle(p + Vec{-r, -.4f * r}, p + Vec{r, .55f * r}, p + Vec{-.5f * r, r}, GetColor(149, 75, 81));
        line(p.x - r * .35f, p.y - r * .4f, p.x + r * .4f, p.y + r * .15f, Gold, 2);
        return;
    }

    const float progress = bullet.enteredConeAt
        ? clamp((absorbTime - *bullet.enteredConeAt) / AbsorbHoldTime, 0.f, 1.f)
        : 0.f;
    const float scale = 1.f - .78f * progress;
    // 縮めるのは描画だけ。弾の当たり判定には元の半径を使う。
    const auto drawLayer = [&](float radius, unsigned color) {
        if (progress > 0.f)
            DrawCircleAA(p.x, p.y, std::max(.5f, radius * scale), 16, color);
        else
            circle(p, radius, color);
    };

    const bool splits = bullet.motion == BulletMotion::SplittingRicochet;
    const unsigned color = bullet.crossfire ? Green : splits ? SplittingRicochet
        : bullet.motion == BulletMotion::Ricochet ? Ricochet : Cyan;
    SetDrawBlendMode(DX_BLENDMODE_ADD, 65);
    drawLayer(r + 5, color);
    SetDrawBlendMode(DX_BLENDMODE_NOBLEND, 0);
    drawLayer(r, color);
    if (splits) {
        const float offset = r * .43f * scale;
        const float coreRadius = std::max(.6f, r * .28f * scale);
        DrawCircleAA(p.x - offset, p.y, coreRadius, 12, White);
        DrawCircleAA(p.x + offset, p.y, coreRadius, 12, White);
    } else {
        drawLayer(std::max(1.f, r * .4f), White);
    }
}

void veil(const Game& g) {
    SetDrawBlendMode(DX_BLENDMODE_ALPHA, 225);
    box(0, Top, Width, g.arenaHeight(), Ink);
    SetDrawBlendMode(DX_BLENDMODE_NOBLEND, 0);
}

} // namespace

bool Renderer::initialize() {
    if (GetDrawScreenSize(&screenWidth, &screenHeight) < 0 || screenWidth <= 0 || screenHeight <= 0)
        return false;

    const int sideSpace = (screenWidth - Width) / 2 - PanelGap * 2;
    if (screenHeight >= PanelHeight && sideSpace >= MinPanelWidth)
        panelWidth = std::min(MaxPanelWidth, sideSpace);

    const int hudHeight = panelWidth > 0 ? 0 : BottomHudHeight;
    arenaHeight_ = panelWidth > 0 ? screenHeight
        : std::max(DefaultArenaHeight, screenHeight - Top - hudHeight);
    scene = MakeScreen(Width, std::max(Height, Top + arenaHeight_ + hudHeight));
    playerJet = LoadGraphToResource(L"BOASHOT_PLAYER_JET", L"PNG");
    enemyJet = LoadGraphToResource(L"BOASHOT_ENEMY_JET", L"PNG");
    starGlow = makeStarGlow();
    if (scene < 0 || playerJet < 0 || enemyJet < 0 || starGlow < 0)
        return false;
    fontSmall = CreateFontToHandle(L"Yu Gothic UI", 17, 4, DX_FONTTYPE_ANTIALIASING_4X4);
    fontBody = CreateFontToHandle(L"Yu Gothic UI", 23, 5, DX_FONTTYPE_ANTIALIASING_4X4);
    fontTitle = CreateFontToHandle(L"Yu Gothic UI", 34, 7, DX_FONTTYPE_ANTIALIASING_4X4);
    fontHero = CreateFontToHandle(L"Bahnschrift", 104, 9, DX_FONTTYPE_ANTIALIASING_4X4);
    return true;
}

void Renderer::shutdown() {
    DeleteGraph(scene);
    DeleteGraph(playerJet);
    DeleteGraph(enemyJet);
    DeleteGraph(starGlow);
    DeleteFontToHandle(fontSmall);
    DeleteFontToHandle(fontBody);
    DeleteFontToHandle(fontTitle);
    DeleteFontToHandle(fontHero);
}

void Renderer::text(int x, int y, const std::wstring& value, unsigned color, int font) const {
    DrawStringToHandle(x, y, value.c_str(), color, font < 0 ? fontBody : font);
}

void Renderer::centered(int y, const std::wstring& value, unsigned color, int font) const {
    if (font < 0)
        font = fontBody;

    int w = GetDrawStringWidthToHandle(value.c_str(), static_cast<int>(value.size()), font);
    text((Width - w) / 2, y, value, color, font);
}

void Renderer::playerSprite(Vec p, float time, bool absorbing, float scale) const {
    const unsigned exhaust = absorbing ? Cyan : Gold;
    for (float side : {-1.f, 1.f}) {
        const float x = side * 3.f;
        const float tail = 34.f + std::sin(time * 44.f + side) * 5.f;
        triangle(p + Vec{(x - 2.5f) * scale, 25 * scale},
                 p + Vec{x * scale, tail * scale},
                 p + Vec{(x + 2.5f) * scale, 25 * scale}, exhaust);
    }
    drawJet(p, playerJet, .048f * scale);
}

void Renderer::enemySprite(const Enemy& e, const Game& g) const {
    const bool splits = e.kind == EnemyKind::SplittingRicochet;
    const bool ricochets = splits || e.kind == EnemyKind::Ricochet;
    const unsigned color = ricochets ? (splits ? SplittingRicochet : Ricochet)
        : e.kind == EnemyKind::Rock ? Red
        : e.kind == EnemyKind::Heavy ? Gold
        : GetColor(159, 148, 236);

    Vec p = e.p;
    if (e.kind == EnemyKind::Boss) {
        unsigned armor = GetColor(46, 62, 83);
        triangle(p + Vec{0, 66}, p + Vec{-58, -44}, p + Vec{58, -44}, armor);
        box(static_cast<int>(p.x - 80), static_cast<int>(p.y - 82), 160, 72, armor);
        for (int side : {-1, 1}) {
            triangle(p + Vec{side * 50.f, -30}, p + Vec{side * 100.f, 30}, p + Vec{side * 76.f, -78}, Muted);
            line(p.x + side * 100, p.y + 30, p.x + side * 50, p.y - 30, Cyan, 3);
        }
        const bool rearAttack = e.targetBehind(g.player);
        const unsigned statusColor = rearAttack ? Red : e.bossResting() ? Gold : Cyan;
        circle(p, 32, statusColor, false);
        circle(p, 17 + std::sin(e.age * 6) * 3, statusColor);
        if (rearAttack)
            circle(e.rearMuzzle(), 13, Red, false);
        return;
    }

    if (e.kind == EnemyKind::Rock) {
        box(static_cast<int>(p.x - 17), static_cast<int>(p.y - 22), 34, 44, GetColor(75, 44, 56));
        triangle(p + Vec{0, 34}, p + Vec{-13, 8}, p + Vec{13, 8}, color);
        box(static_cast<int>(p.x - 24), static_cast<int>(p.y - 16), 48, 7, color);
    } else if (e.kind == EnemyKind::Gabu) {
        triangle(p + Vec{-21, 28}, p + Vec{-15, -25}, p + Vec{0, -12}, Violet);
        triangle(p + Vec{21, 28}, p + Vec{15, -25}, p + Vec{0, -12}, Violet);
        circle(p + Vec{0, -13}, 8, White);
        if (e.absorbingShots()) {
            SetDrawBlendMode(DX_BLENDMODE_ALPHA, 36);
            circle(p, 44, Violet);
            SetDrawBlendMode(DX_BLENDMODE_NOBLEND, 0);
            circle(p, 44, Violet, false);
            circle(p, 36 + std::sin(g.clock * 22.f) * 4.f, Violet, false);
        }
    } else if (ricochets) {
        triangle(p + Vec{-25, -17}, p + Vec{25, -17}, p + Vec{0, 24}, color);
        triangle(p + Vec{-16, -10}, p + Vec{16, -10}, p + Vec{0, 16}, Ink);
        line(p.x, p.y, p.x - 13, p.y + 16, color, 6);
        line(p.x, p.y, p.x + 13, p.y + 16, color, 6);
        if (splits) {
            circle(p + Vec{-6, -8}, 3, White);
            circle(p + Vec{6, -8}, 3, White);
        } else {
            circle(p + Vec{0, -8}, 4, White);
        }
    } else if (e.kind == EnemyKind::Scout) {
        drawJet(p, enemyJet, .036f);
    } else {
        float r = e.kind == EnemyKind::Heavy ? 34.f : 23.f;
        triangle(p + Vec{0, r}, p + Vec{-r * .7f, -r * .8f}, p + Vec{r * .7f, -r * .8f}, color);
        triangle(p + Vec{0, r * .65f}, p + Vec{-r * .4f, -r * .55f}, p + Vec{r * .4f, -r * .55f}, Ink);
        circle(p, 5, color);
    }
    if (e.nextShot - e.age > 0 && e.nextShot - e.age < .45f) {
        const Vec muzzle = ricochets && e.nextShotIsRicochet ? e.nextRicochetMuzzle() : p + Vec{0, 23};
        circle(muzzle, 13 + std::sin(g.clock * 25) * 3, White, false);
    }
    if (e.hp < e.maxHp) {
        int x = static_cast<int>(p.x - 24), y = static_cast<int>(p.y - 38);
        box(x, y, 48, 3, GetColor(46, 56, 75));
        box(x, y, static_cast<int>(48 * e.hp / e.maxHp), 3, color);
    }
}

void Renderer::drawHud(const Game& g) const {
    box(0, 0, Width, Top, Ink);
    line(20, Top - 1, Width - 20, Top - 1, Rule);
    text(20, 13, L"STAGE " + std::to_wstring(g.stage) + (g.bossTest ? L"  TEST" : L""), Muted, fontSmall);

    text(20, 42, L"ライフ  " + number(std::ceil(g.hp)) + L" / " + number(g.maxHp()), White, fontSmall);
    meter(20, 70, 180, g.hp, g.maxHp(), g.hp <= g.maxHp() * .30f ? Red : PlayerHp);
    if (g.bossWarningActive()) {
        text(20, 86, L"ボス接近中", Red, fontSmall);
    } else if (!g.bossSpawned) {
        text(20, 86, waveLabel(g.wave), White, fontSmall);
        if (g.wave > 0)
            text(122, 86, L"残り " + std::to_wstring(g.enemies.size()), Muted, fontSmall);
    }

    text(
        220, 13, L"エネルギー  " + number(g.energy) + L" / " + number(g.capacity()),
        Energy, fontSmall);
    // 合計を金色で塗り、使用可能分を青で重ねてチャージ確保分を示す。
    meter(220, 40, 220, g.energy + g.charge, g.capacity(), Gold);
    meterFill(220, 40, 220, g.energy, g.capacity(), Energy);
    if (g.charging) {
        const std::wstring status = g.charge >= MinCharge
            ? L"  発射可能"
            : L"  / 最低 " + number(MinCharge);
        text(220, 54, L"チャージ  " + number(g.charge) + status, Gold, fontSmall);
    }

    drawLevelMeter(g, 220, 80, 220);
    drawAbsorbMeter(g, 460, 13, 240);
    if (g.onParadeTime > 0) {
        text(460, 54, L"オンパレード  " + seconds(g.onParadeTime), Violet, fontSmall);
    }

    const int bottom = g.bottom();
    box(0, bottom, Width, BottomHudHeight, Ink);
    box(20, bottom, Width - 40, 1, Rule);
    text(20, bottom + 60, L"左クリック  発動  /  右クリック  吸収", White, fontSmall);
    text(380, bottom + 60, L"ホイール  アクション選択", White, fontSmall);
    text(20, bottom + 82, L"WASD / 矢印  移動  /  P  一時停止", Muted, fontSmall);
    text(380, bottom + 82, L"Space長押し 通常弾 / F2 ボステスト", White, fontSmall);

    for (int i = 0; i < static_cast<int>(ActionOrder.size()); ++i) {
        drawActionCard(g, i, 20 + i * 145, bottom + 6, 135);
    }

    drawSkill(g, 460, bottom + 8);
}

void Renderer::drawLevelMeter(const Game& g, int x, int y, int width) const {
    const std::wstring level = L"Lv " + std::to_wstring(g.level);
    const float nextLevel = g.xpToNextLevel();
    const float highlight = g.levelUpFlash / LevelUpFlashDuration;
    const unsigned color = blendColor(XpRgb, WhiteRgb, highlight);
    const unsigned track = blendColor(TrackRgb, XpRgb, highlight * .35f);
    text(x, y, level + (nextLevel > 0
        ? L"    " + number(g.levelXp) + L" / " + number(nextLevel) : L"    MAX"), color, fontSmall);
    meter(x, y + 25, width, nextLevel > 0 ? g.levelXp : 1.f, nextLevel > 0 ? nextLevel : 1.f, color, track);
}

void Renderer::drawAbsorbMeter(const Game& g, int x, int y, int width) const {
    // 吸収中は残り時間、クールタイム中は再使用までの進み具合を表示する。
    if (g.absorbing) {
        const float left = AbsorbDuration - g.absorbTime;
        const unsigned color = absorbColor(g.absorbTime, AbsorbRgb);
        text(x, y, L"吸収中  " + seconds(left), color, fontSmall);
        meter(x, y + 27, width, left, AbsorbDuration, color);
    } else if (g.absorbCooldown > 0) {
        text(x, y, L"回復中  " + seconds(g.absorbCooldown), Cooldown, fontSmall);
        meter(x, y + 27, width, g.absorbCooldownTotal - g.absorbCooldown, g.absorbCooldownTotal, Cooldown);
    } else {
        const unsigned ready = AbsorbRgb.color();
        text(x, y, L"吸収可能", ready, fontSmall);
        meter(x, y + 27, width, 1, 1, ready);
    }
}

void Renderer::drawActionCard(const Game& g, int index, int x, int y, int width) const {
    const wchar_t* labels[] = {L"チャージ", L"グレネード", L"バリア"};
    const std::wstring notes[] = {
        L"長押し → 離す",
        number(GrenadeCost) + L" 消費",
        L"長押し " + number(BarrierRate) + L" / 秒"
    };
    const bool selected = g.selected == ActionOrder[index];
    box(x, y, width, 47, selected ? Track : Ink);
    box(x, y, width, 47, selected ? Gold : Rule, false);
    text(x + 10, y + 2, labels[index], selected ? Gold : White, fontSmall);
    text(x + 10, y + 24, notes[index], Muted, fontSmall);
}

void Renderer::drawSkill(const Game& g, int x, int y) const {
    if (g.skillUnlocked) {
        text(x, y, L"I   オンパレード", Violet, fontSmall);
        text(x, y + 22, number(ParadeCost) + L" 消費・範囲拡大", Muted, fontSmall);
    } else {
        text(x, y, L"スキル  未取得", Muted, fontSmall);
        text(x, y + 22, L"紫の残骸を吸収で解放", Muted, fontSmall);
    }
}

void Renderer::drawSideHud(const Game& g, int left, int right, int width, int height, bool saveFailed) const {
    for (int x : {left, right}) {
        box(x, 0, width, height, Panel);
        box(x, 0, 1, height, Rule);
        box(x + width - 1, 0, 1, height, Rule);
    }
    const int y = (height - PanelHeight) / 2;
    constexpr int Padding = 16;
    left += Padding;
    right += Padding;
    width -= Padding * 2;

    text(left, y + 20, L"STAGE " + std::to_wstring(g.stage), White, fontTitle);
    if (g.bossTest)
        text(left, y + 52, L"ボステスト", Cyan, fontSmall);
    box(left, y + 70, width, 1, Rule);
    const auto boss = std::find_if(g.enemies.begin(), g.enemies.end(), [](const Enemy& enemy) {
        return enemy.kind == EnemyKind::Boss;
    });
    if (boss != g.enemies.end()) {
        const bool behind = boss->targetBehind(g.player);
        const bool resting = boss->bossResting();
        text(left, y + 86, L"BULWARK", BossHp, fontSmall);
        meter(left, y + 113, width, boss->hp, boss->maxHp, BossHp);
        text(left, y + 130, behind ? L"後方迎撃中" : resting ? L"反撃のチャンス"
             : boss->bossSpiralPattern() ? L"渦状・跳弾中" : L"弾幕展開中",
             behind ? Red : resting ? Gold : Cyan, fontSmall);
    } else if (g.bossWarningActive()) {
        text(left, y + 86, L"BULWARK", BossHp, fontSmall);
        text(left, y + 130, L"接近中", Red, fontSmall);
    } else if (!g.bossSpawned) {
        text(left, y + 86, waveLabel(g.wave), White, fontSmall);
        meter(left, y + 113, width, stageProgress(g), WavesPerStage, StageProgress);
        if (g.wave > 0)
            text(left, y + 130, L"残り " + std::to_wstring(g.enemies.size()) + L"体", Muted, fontSmall);
    }

    text(left, y + 177, L"HP  " + number(std::ceil(g.hp)) + L" / " + number(g.maxHp()), White);
    meter(left, y + 211, width, g.hp, g.maxHp(), g.hp <= g.maxHp() * .30f ? Red : PlayerHp);

    text(left, y + 246, L"エネルギー", Energy);
    text(left, y + 274, number(g.energy) + L" / " + number(g.capacity()), White, fontSmall);
    // 金色は確保したチャージ分、青は未使用のエネルギー。
    meter(left, y + 301, width, g.energy + g.charge, g.capacity(), Gold);
    meterFill(left, y + 301, width, g.energy, g.capacity(), Energy);
    if (g.charging) {
        text(left, y + 319, L"チャージ  " + number(g.charge)
            + (g.charge >= MinCharge ? L"  発射可能" : L" / " + number(MinCharge)), Gold, fontSmall);
    }

    drawLevelMeter(g, left, y + 367, width);

    box(left, y + 433, width, 1, Rule);
    text(left, y + 452, L"吸収", White);
    drawAbsorbMeter(g, left, y + 483, width);
    if (g.onParadeTime > 0)
        text(left, y + 532, L"強化中  " + seconds(g.onParadeTime), Violet, fontSmall);
    if (saveFailed)
        text(left, y + 572, L"進行データ保存エラー", Red, fontSmall);

    text(right, y + 25, L"アクション", White);
    text(right, y + 60, L"ホイールで切り替え", Muted, fontSmall);
    for (int i = 0; i < static_cast<int>(ActionOrder.size()); ++i)
        drawActionCard(g, i, right, y + 99 + i * 57, width);

    box(right, y + 283, width, 1, Rule);
    text(right, y + 305, L"スキル", White);
    drawSkill(g, right, y + 343);

    box(right, y + 407, width, 1, Rule);
    text(right, y + 429, L"操作", White);
    text(right, y + 466, L"WASD / 矢印  移動", Muted, fontSmall);
    text(right, y + 493, L"左クリック  発動", Muted, fontSmall);
    text(right, y + 520, L"右クリック  吸収", Muted, fontSmall);
    text(right, y + 547, L"P / Esc  一時停止", Muted, fontSmall);
    text(right, y + 574, L"Space長押し 通常弾", Muted, fontSmall);
    text(right, y + 598, L"F2  ボステスト", Muted, fontSmall);
}

void Renderer::drawBossWarning(const Game& g) const {
    const float elapsed = BossWarningDuration - g.bossWarningRemaining;
    const float visibility = std::min(clamp(elapsed / .25f, 0.f, 1.f),
                                      clamp(g.bossWarningRemaining / .35f, 0.f, 1.f));
    const float pulse = .5f + .5f * std::sin(elapsed * 2.f * Pi * 1.2f);
    const int centerY = Top + g.arenaHeight() / 2;
    const int bandTop = centerY - 104, bandBottom = centerY + 104;
    const unsigned warningRed = GetColor(255, 78, 94);

    // 画面を薄く赤く染め、中央の警告帯だけを強調する。
    SetDrawBlendMode(DX_BLENDMODE_ALPHA, static_cast<int>((20 + 16 * pulse) * visibility));
    box(0, Top, Width, g.arenaHeight(), warningRed);
    SetDrawBlendMode(DX_BLENDMODE_ALPHA, static_cast<int>(225 * visibility));
    box(0, bandTop, Width, bandBottom - bandTop, Ink);

    // 警告帯の上下で斜線を流し、接近中であることを示す。
    SetDrawBlendMode(DX_BLENDMODE_ALPHA, static_cast<int>((160 + 70 * pulse) * visibility));
    const int offset = static_cast<int>(elapsed * 85) % 36;
    for (int y : {bandTop, bandBottom - 12}) {
        box(0, y, Width, 12, GetColor(63, 21, 35));
        for (int x = -36 + offset; x < Width; x += 36)
            DrawLine(x, y + 11, x + 14, y + 1, warningRed, 6);
    }

    SetDrawBlendMode(DX_BLENDMODE_ALPHA, static_cast<int>(255 * visibility));
    centered(centerY - 86, L"WARNING", warningRed, fontHero);
    centered(centerY + 28, L"大型敵機 BULWARK 接近", White, fontTitle);
    SetDrawBlendMode(DX_BLENDMODE_NOBLEND, 0);
}

void Renderer::drawGame(const Game& g, bool sideHud) const {
    const int bottom = g.bottom();
    const int height = sideHud ? bottom : bottom + BottomHudHeight;
    background(starGlow, g.clock, 0, 0, height);

    // 弾やエフェクトを、その画面の戦闘範囲だけに描く。
    SetDrawArea(0, Top, Width, bottom);
    drawGimmick(g);
    cone(g);
    drawChargeGuide(g);

    for (const auto& wreck : g.wrecks) {
        const Vec p = wreck.p;
        triangle(p + Vec{0, -14}, p + Vec{14, 0}, p + Vec{0, 14}, Violet);
        triangle(p + Vec{0, -14}, p + Vec{-14, 0}, p + Vec{0, 14}, Violet);
        circle(p, 4, White);
        circle(p, 18 + std::sin(g.clock * 12.f) * 4.f, Violet, false);
    }
    for (const auto& e : g.enemies)
        enemySprite(e, g);
    for (const auto& shot : g.shots)
        drawShot(shot);
    for (const auto& bullet : g.bullets)
        drawBullet(bullet, g.absorbTime);

    for (const auto& explosion : g.explosions) {
        const float remaining = clamp(explosion.life / ExplosionDuration, 0, 1);
        const float radius = ExplosionRadius * (1.f - .72f * remaining);
        SetDrawBlendMode(DX_BLENDMODE_ADD, static_cast<int>(108 * remaining));
        circle(explosion.p, radius, Gold);
        SetDrawBlendMode(DX_BLENDMODE_ALPHA, static_cast<int>(255 * remaining));
        circle(explosion.p, radius, Gold, false);
    }

    for (const auto& particle : g.particles) {
        const unsigned color = particle.kind == 2 ? Red
            : particle.kind == 1 ? Gold
            : particle.kind == 3 ? Violet
            : Cyan;
        SetDrawBlendMode(DX_BLENDMODE_ADD, static_cast<int>(220 * particle.life / particle.fullLife));
        circle(particle.p, 2 + particle.life * 3, color);
    }
    SetDrawBlendMode(DX_BLENDMODE_NOBLEND, 0);

    if (g.invulnerable <= 0 || static_cast<int>(g.clock * 16) % 2 == 0) {
        playerSprite(g.player, g.clock, g.absorbing);
    }

    // 無敵中に機体を点滅させても、当たり判定の目印は表示し続ける。
    circle(g.player, 9, Ink, false);
    circle(g.player, 8, White, false);
    if (g.charging) {
        circle(g.shotOrigin(), g.chargeShotRadius(), g.charge >= MinCharge ? Gold : Muted, false);
    }
    if (g.barrierActive) {
        circle(g.player, 54, Violet, false);
        circle(g.player, 50, Violet, false);
    }

    if (g.flash > 0) {
        SetDrawBlendMode(DX_BLENDMODE_ALPHA, 35);
        box(0, Top, Width, g.arenaHeight(), Red);
        SetDrawBlendMode(DX_BLENDMODE_NOBLEND, 0);
    }

    if (g.bossWarningActive())
        drawBossWarning(g);

    // HUDと戦闘中の案内はエフェクトの手前に描く。
    SetDrawArea(0, 0, Width, height);
    if (!sideHud)
        drawHud(g);
    if (!g.bossSpawned && !g.bossWarningActive() && !sideHud) {
        const float progress = stageProgress(g) / WavesPerStage;
        box(20, Top - 4, static_cast<int>((Width - 40) * progress), 2, StageProgress);
        if (g.clock < 4)
            centered(144, L"右クリックで吸収。ホイールで選び、左クリックで発動", Cyan, fontSmall);
    }

    const wchar_t* hazard = nullptr;
    switch (g.activeGimmick()) {
    case Gimmick::Gravity:
        hazard = L"ブラックホール";
        break;
    case Gimmick::Terrain:
        hazard = L"巨大な岩";
        break;
    case Gimmick::Meteors:
        hazard = L"流星群";
        break;
    case Gimmick::Crossfire:
        hazard = L"第三勢力";
        break;
    default:
        break;
    }
    if (hazard)
        text(28, 123, hazard, Gold, fontSmall);

    if (!sideHud) {
        for (const auto& e : g.enemies) {
            if (e.kind != EnemyKind::Boss)
                continue;
            text(20, Top + 4, L"BULWARK", Muted, fontSmall);
            meter(130, Top + 9, Width - 150, e.hp, e.maxHp, BossHp);
            const bool rearAttack = e.targetBehind(g.player);
            const bool resting = e.bossResting();
            text(460, 80, rearAttack ? L"後方迎撃中" : resting ? L"反撃のチャンス"
                 : e.bossSpiralPattern() ? L"渦状・跳弾中" : L"弾幕展開中",
                 rearAttack ? Red : resting ? Gold : Cyan, fontSmall);
        }
    }

    if (g.energy < NormalShotCost && g.charge < 1 && g.clearDelay < 0) {
        centered(bottom - 43, L"エネルギー不足  /  敵弾を吸収しよう", Gold, fontSmall);
    }
}

void Renderer::title(const Game& g, float time) const {
    background(starGlow, time);
    centered(94, L"トップビュー縦スクロールシューティング", Cyan, fontSmall);
    centered(141, L"BOASHOT", White, fontHero);
    centered(250, L"ボアショット", Muted, fontTitle);
    centered(330, L"敵の猛攻を、自分の弾薬に。", White, fontTitle);
    centered(385, L"右クリックで敵弾を吸収。", Muted);
    centered(416, L"ホイールでアクションを選び、左クリックで発動。", Muted);
    centered(447, L"スペースを押している間、通常弾を発射。", Muted);
    centered(766, L"Enter  出撃   /   STAGE " + std::to_wstring(g.profile.stage), Gold, fontTitle);
    centered(824, L"F2  ボステスト", Cyan, fontSmall);
    centered(854, L"Esc  終了", Muted, fontSmall);
    playerSprite({Width / 2, 623}, time, true, 3);
    line(Width / 2, 690, Width / 2, 730, Cyan);
    for (int i = 0; i < 8; ++i) {
        const float offset = std::fmod(time * 85 + i * 43, 300.f);
        circle({Width / 2 - 80 + i * 23.f, 580 - offset * .55f}, static_cast<float>(4 + i % 3), Cyan, false);
    }
}

void Renderer::drawScene(const Game& g, float menuTime, bool saveFailed) const {
    const bool titleScreen = g.phase == Phase::Title;
    const bool sideHud = !titleScreen && panelWidth > 0;
    const int sourceY = sideHud ? Top : 0;
    const int sourceHeight = titleScreen ? Height : sideHud ? g.arenaHeight() : g.bottom() + BottomHudHeight;

    SetDrawScreen(scene);
    SetDrawArea(0, 0, Width, sourceY + sourceHeight);
    if (titleScreen) {
        title(g, menuTime);
    } else {
        drawGame(g, sideHud);

        // 一時停止と戦闘結果は、最後に描いた戦闘画面に重ねる。
        const int offset = (g.arenaHeight() - DefaultArenaHeight) / 2;
        if (g.phase == Phase::Paused) {
            veil(g);
            centered(340 + offset, L"PAUSED", White, fontHero);
            centered(495 + offset, L"Enter / P / Esc  再開     Q  タイトル", Gold);
        } else if (g.phase == Phase::Clear) {
            veil(g);
            centered(305 + offset, L"STAGE CLEAR", Cyan, fontHero);
            centered(450 + offset, L"到達レベル  " + std::to_wstring(g.level), Gold, fontTitle);
            centered(
                520 + offset, L"撃破 " + std::to_wstring(g.stats.kills)
                    + L"   回収 " + std::to_wstring(g.stats.absorbed)
                    + L"   獲得エネルギー " + number(g.stats.energyGained),
                White);
            centered(570 + offset, L"最大チャージ  " + number(g.stats.biggestCharge), Muted);
            centered(635 + offset, g.bossTest ? L"Enter  ボステスト再挑戦     Esc  タイトル"
                                              : L"Enter  次のステージへ     Esc  タイトル", Gold);
        } else if (g.phase == Phase::GameOver) {
            veil(g);
            centered(340 + offset, L"GAME OVER", Red, fontHero);
            centered(515 + offset, g.bossTest ? L"Enter  ボステスト再挑戦     Esc  タイトル"
                                              : L"Enter  同じステージを再挑戦     Esc  タイトル", Gold);
        }
    }

    if (saveFailed && !sideHud)
        centered(3, L"ステージの進行データを読み書きできません。", Red, fontSmall);

    SetDrawScreen(DX_SCREEN_BACK);
    SetDrawArea(0, 0, screenWidth, screenHeight);
    ClearDrawScreen();
    const float scale = std::min({1.f, static_cast<float>(screenWidth) / Width,
                                  static_cast<float>(screenHeight) / sourceHeight});
    const int width = static_cast<int>(std::lround(Width * scale));
    const int height = static_cast<int>(std::lround(sourceHeight * scale));
    const int x = (screenWidth - width) / 2, y = (screenHeight - height) / 2;

    if (height < screenHeight) {
        const int worldTop = y - static_cast<int>(std::lround(sourceY * scale));
        SetDrawArea(x, 0, x + width, screenHeight);
        background(starGlow, titleScreen ? menuTime : g.clock, x, worldTop, screenHeight, scale);
        SetDrawArea(0, 0, screenWidth, screenHeight);
    }
    if (scale == 1.f) {
        DrawRectGraph(x, y, 0, sourceY, Width, sourceHeight, scene, FALSE);
    } else {
        SetDrawMode(DX_DRAWMODE_BILINEAR);
        DrawRectExtendGraph(x, y, x + width, y + height, 0, sourceY, Width, sourceHeight, scene, FALSE);
        SetDrawMode(DX_DRAWMODE_NEAREST);
    }

    if (sideHud) {
        box(x - 1, 0, 1, screenHeight, Rule);
        box(x + width, 0, 1, screenHeight, Rule);
        drawSideHud(g, x - PanelGap - panelWidth, x + width + PanelGap, panelWidth, screenHeight, saveFailed);
    }
}

} // namespace boa
