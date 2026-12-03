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
const unsigned Ink = GetColor(7, 13, 27), White = GetColor(228, 241, 247);
const unsigned Cyan = CyanRgb.color(), Gold = GoldRgb.color();
const unsigned Red = RedRgb.color(), Muted = GetColor(120, 148, 169);
const unsigned Violet = VioletRgb.color(), Green = GetColor(132, 233, 169);
const unsigned Track = GetColor(30, 43, 59), Rule = GetColor(39, 62, 78);

unsigned blendColor(Rgb from, Rgb to, float amount) {
    const auto blend = [amount](int start, int end) {
        return static_cast<int>(std::lround(start + (end - start) * amount));
    };
    return GetColor(blend(from.red, to.red), blend(from.green, to.green), blend(from.blue, to.blue));
}

unsigned absorbColor(const Game& g) {
    // 通常は水色、オンパレード中は紫で始め、残り半分で黄色、約0.3秒前で赤にする。
    constexpr float GoldAt = .5f, RedAt = .875f;
    const float elapsed = clamp(g.absorbTime / AbsorbDuration, 0.f, RedAt);
    if (elapsed < GoldAt) {
        const Rgb start = g.onParadeTime > 0 ? VioletRgb : CyanRgb;
        return blendColor(start, GoldRgb, elapsed / GoldAt);
    }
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

std::wstring seconds(float value) {
    const int tenths = static_cast<int>(std::ceil(std::max(0.f, value) * 10.f));
    return std::to_wstring(tenths / 10) + L"." + std::to_wstring(tenths % 10) + L" 秒";
}

void background(float time) {
    ClearDrawScreen();
    box(0, 0, Width, Height, Ink);

    // 星を3層に分け、流れる速さの差で縦スクロールを見せる。
    for (int layer = 0; layer < 3; ++layer) {
        for (int i = 0; i < 65; ++i) {
            const int x = (i * 157 + layer * 263) % static_cast<int>(Width);
            const int y = static_cast<int>(std::fmod(i * 73.f + layer * 117 + time * (18 + layer * 35), Height));
            unsigned c = layer == 2
                ? GetColor(121, 164, 184)
                : GetColor(29 + layer * 20, 48 + layer * 20, 70 + layer * 20);
            box(x, y, 2, layer == 2 ? 3 : 2, c);
        }
    }

    Vec planet{Width + 40, 550 + time * 9.f};
    SetDrawBlendMode(DX_BLENDMODE_ALPHA, 100);
    circle(planet, 328, GetColor(19, 29, 49));
    circle(planet, 328, GetColor(65, 105, 127), false);
    circle(planet, 339, GetColor(40, 68, 88), false);
    SetDrawBlendMode(DX_BLENDMODE_NOBLEND, 0);
}

void ship(Vec p, float time, bool absorbing, float scale = 1) {
    auto point = [&](float x, float y) {
        return p + Vec{y * scale, -x * scale};
    };

    const unsigned engine = absorbing ? Cyan : Gold;
    for (float side : {-1.f, 1.f}) {
        const float tail = -34.f + std::sin(time * 44.f + side) * 6.f;
        triangle(point(-17, side * 10), point(tail, side * 14), point(-17, side * 18), engine);
        triangle(point(12, side * 5), point(-21, side * 25), point(-17, side * 6), Cyan);
        triangle(point(0, side * 13), point(-17, side * 23), point(-14, side * 13), White);
    }

    triangle(point(29, 0), point(-20, -10), point(-20, 10), White);
    triangle(point(14, 0), point(-5, -5), point(-5, 5), GetColor(9, 54, 78));
    circle(p, 2 * scale, White);
}

void cone(const Game& g) {
    if (!g.absorbing)
        return;

    constexpr int segments = 28;
    float a = g.halfAngle(), r = g.range();
    const unsigned color = absorbColor(g);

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

void meter(int x, int y, int w, float amount, float maximum, unsigned color) {
    box(x, y, w, 8, Track);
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

void drawShot(const Shot& shot) {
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

void drawBullet(const Bullet& bullet) {
    const Vec p = bullet.p;
    const float r = bullet.radius;
    if (bullet.rock) {
        triangle(p + Vec{-r, -.4f * r}, p + Vec{.35f * r, -r}, p + Vec{r, .55f * r}, Red);
        triangle(p + Vec{-r, -.4f * r}, p + Vec{r, .55f * r}, p + Vec{-.5f * r, r}, GetColor(149, 75, 81));
        line(p.x - r * .35f, p.y - r * .4f, p.x + r * .4f, p.y + r * .15f, Gold, 2);
        return;
    }

    const unsigned color = bullet.crossfire ? Green : Cyan;
    SetDrawBlendMode(DX_BLENDMODE_ADD, 65);
    circle(p, r + 5, color);
    SetDrawBlendMode(DX_BLENDMODE_NOBLEND, 0);
    circle(p, r, color);
    circle(p, std::max(1.f, r * .4f), White);
}

void veil() {
    SetDrawBlendMode(DX_BLENDMODE_ALPHA, 225);
    box(0, Top, Width, Bottom - Top, Ink);
    SetDrawBlendMode(DX_BLENDMODE_NOBLEND, 0);
}

} // namespace

void Renderer::createFonts() {
    fontSmall = CreateFontToHandle(L"Yu Gothic UI", 17, 4, DX_FONTTYPE_ANTIALIASING_4X4);
    fontBody = CreateFontToHandle(L"Yu Gothic UI", 23, 5, DX_FONTTYPE_ANTIALIASING_4X4);
    fontTitle = CreateFontToHandle(L"Yu Gothic UI", 34, 7, DX_FONTTYPE_ANTIALIASING_4X4);
    fontHero = CreateFontToHandle(L"Bahnschrift", 104, 9, DX_FONTTYPE_ANTIALIASING_4X4);
}

void Renderer::deleteFonts() {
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

void Renderer::enemySprite(const Enemy& e, const Game& g) const {
    unsigned color = e.kind == EnemyKind::Rock ? Red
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
    } else {
        float r = e.kind == EnemyKind::Heavy ? 34.f : 23.f;
        triangle(p + Vec{0, r}, p + Vec{-r * .7f, -r * .8f}, p + Vec{r * .7f, -r * .8f}, color);
        triangle(p + Vec{0, r * .65f}, p + Vec{-r * .4f, -r * .55f}, p + Vec{r * .4f, -r * .55f}, Ink);
        circle(p, 5, color);
    }
    if (e.nextShot - e.age > 0 && e.nextShot - e.age < .45f && e.age < 7.2f) {
        circle(p + Vec{0, 23}, 13 + std::sin(g.clock * 25) * 3, White, false);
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
    text(20, 13, L"STAGE " + std::to_wstring(g.stage), Muted, fontSmall);

    text(20, 42, L"ライフ  " + number(std::ceil(g.hp)) + L" / " + number(g.maxHp()), White, fontSmall);
    meter(20, 70, 180, g.hp, g.maxHp(), g.hp < 30 ? Red : Green);

    text(
        220, 13, L"エネルギー  " + number(g.energy) + L" / " + number(g.capacity()),
        Cyan, fontSmall);
    // 合計を金色で塗り、使用可能分を水色で重ねてチャージ確保分を示す。
    meter(220, 40, 220, g.energy + g.charge, g.capacity(), Gold);
    meterFill(220, 40, 220, g.energy, g.capacity(), Cyan);
    if (g.charging) {
        const std::wstring status = g.charge >= MinCharge
            ? L"  発射可能"
            : L"  / 最低 " + number(MinCharge);
        text(220, 54, L"チャージ  " + number(g.charge) + status, Gold, fontSmall);
    }

    const std::wstring level = L"Lv " + std::to_wstring(g.level);
    const float nextLevel = g.xpToNextLevel();
    if (nextLevel > 0) {
        text(220, 80, level + L"    " + number(g.levelXp) + L" / " + number(nextLevel), Violet, fontSmall);
        meter(220, 103, 220, g.levelXp, nextLevel, Violet);
    } else {
        text(220, 80, level + L"    MAX", Violet, fontSmall);
        meter(220, 103, 220, 1, 1, Violet);
    }

    // 吸収中は残り時間、クールタイム中は再使用までの進み具合を表示する。
    if (g.absorbing) {
        const float left = AbsorbDuration - g.absorbTime;
        const unsigned color = absorbColor(g);
        text(460, 13, L"吸収中  " + seconds(left), color, fontSmall);
        meter(460, 40, 240, left, AbsorbDuration, color);
    } else if (g.absorbCooldown > 0) {
        text(460, 13, L"吸収クールタイム  " + seconds(g.absorbCooldown), Gold, fontSmall);
        meter(
            460, 40, 240, g.absorbCooldownTotal - g.absorbCooldown,
            g.absorbCooldownTotal, Gold);
    } else {
        text(460, 13, L"吸収可能  [右クリック]", Cyan, fontSmall);
        meter(460, 40, 240, 1, 1, Cyan);
    }
    if (g.onParadeTime > 0) {
        text(460, 54, L"オンパレード  " + seconds(g.onParadeTime), Violet, fontSmall);
    }

    box(0, Bottom, Width, Height - Bottom, Ink);
    line(20, Bottom, Width - 20, Bottom, Rule);
    text(20, Bottom + 60, L"左クリック  発動  /  右クリック  吸収", White, fontSmall);
    text(380, Bottom + 60, L"ホイール  アクション選択", White, fontSmall);
    text(20, Bottom + 82, L"WASD / 矢印  移動  /  P  一時停止", Muted, fontSmall);

    const wchar_t* labels[] = {L"チャージ", L"グレネード", L"バリア"};
    const std::wstring notes[] = {
        L"長押し → 離す",
        number(GrenadeCost) + L" 消費",
        L"長押し " + number(BarrierRate) + L" / 秒"
    };
    for (int i = 0; i < static_cast<int>(ActionOrder.size()); ++i) {
        const int x = 20 + i * 145;
        const bool selected = g.selected == ActionOrder[i];
        box(x, Bottom + 6, 135, 47, selected ? Track : Ink);
        box(x, Bottom + 6, 135, 47, selected ? Gold : Rule, false);
        text(x + 10, Bottom + 8, labels[i], selected ? Gold : White, fontSmall);
        text(x + 10, Bottom + 30, notes[i], Muted, fontSmall);
    }

    if (g.skillUnlocked) {
        text(460, Bottom + 8, L"I   オンパレード  /  " + number(ParadeCost) + L" 消費", Violet, fontSmall);
        text(460, Bottom + 30, L"範囲拡大・回復短縮", Muted, fontSmall);
    } else {
        text(460, Bottom + 8, L"スキル  未取得", Muted, fontSmall);
        text(460, Bottom + 30, L"紫の残骸を吸収すると解放", Muted, fontSmall);
    }
}

void Renderer::drawGame(const Game& g) const {
    background(g.clock);

    // 弾やエフェクトの描画を上下のHUDの間に制限する。
    SetDrawArea(0, Top, Width, Bottom);
    drawGimmick(g);
    cone(g);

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
        drawBullet(bullet);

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
        ship(g.player, g.clock, g.absorbing);
    }

    // 無敵中に機体を点滅させても、当たり判定の目印は表示し続ける。
    circle(g.player, 9, Ink, false);
    circle(g.player, 8, White, false);
    if (g.charging) {
        circle(g.player + Vec{0, -25}, 7 + std::sqrt(g.charge) * 1.5f, Gold, false);
    }
    if (g.barrierActive) {
        circle(g.player, 54, Violet, false);
        circle(g.player, 50, Violet, false);
    }

    if (g.flash > 0) {
        SetDrawBlendMode(DX_BLENDMODE_ALPHA, 35);
        box(0, Top, Width, Bottom - Top, Red);
        SetDrawBlendMode(DX_BLENDMODE_NOBLEND, 0);
    }

    // HUDと戦闘中の案内はエフェクトの手前に描く。
    SetDrawArea(0, 0, Width, Height);
    drawHud(g);
    if (!g.bossSpawned) {
        const float progress = clamp(g.clock / g.bossAt(), 0, 1);
        box(20, Top - 4, static_cast<int>((Width - 40) * progress), 2, Cyan);
        if (g.clock < 4)
            centered(144, L"右クリックで吸収。ホイールで選び、左クリックで発動", Cyan, fontSmall);
        if (g.clock > g.bossAt() - 3)
            centered(300, L"WARNING  /  大型機接近", Red, fontTitle);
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

    for (const auto& e : g.enemies)
        if (e.kind == EnemyKind::Boss) {
            text(20, Top + 4, L"BULWARK", Muted, fontSmall);
            meter(130, Top + 9, Width - 150, e.hp, e.maxHp, Red);
            const bool rearAttack = e.targetBehind(g.player);
            const bool resting = e.bossResting();
            text(460, 80, rearAttack ? L"後方迎撃中" : resting ? L"反撃のチャンス" : L"弾幕展開中",
                 rearAttack ? Red : resting ? Gold : Cyan, fontSmall);
        }

    if (g.energy < 1 && g.charge < 1 && g.clearDelay < 0) {
        centered(Bottom - 43, L"エネルギー不足  /  敵弾を吸収しよう", Gold, fontSmall);
    }
}

void Renderer::title(const Game& g, float time) const {
    background(time);
    centered(94, L"トップビュー縦スクロールシューティング", Cyan, fontSmall);
    centered(141, L"BOASHOT", White, fontHero);
    centered(250, L"ボアショット", Muted, fontTitle);
    centered(330, L"敵の猛攻を、自分の弾薬に。", White, fontTitle);
    centered(385, L"右クリックで敵弾を吸収。", Muted);
    centered(416, L"ホイールでアクションを選び、左クリックで発動。", Muted);
    centered(766, L"Enter  出撃   /   STAGE " + std::to_wstring(g.profile.stage), Gold, fontTitle);
    centered(824, L"Esc  終了", Muted, fontSmall);
    ship({Width / 2, 623}, time, true, 3);
    line(Width / 2, 690, Width / 2, 730, Cyan);
    for (int i = 0; i < 8; ++i) {
        const float offset = std::fmod(time * 85 + i * 43, 300.f);
        circle({Width / 2 - 80 + i * 23.f, 580 - offset * .55f}, static_cast<float>(4 + i % 3), Cyan, false);
    }
}

void Renderer::drawScene(const Game& g, float menuTime, bool saveFailed) const {
    if (g.phase == Phase::Title) {
        title(g, menuTime);
    } else {
        drawGame(g);

        // 一時停止と戦闘結果は、最後に描いた戦闘画面に重ねる。
        if (g.phase == Phase::Paused) {
            veil();
            centered(340, L"PAUSED", White, fontHero);
            centered(495, L"Enter / P / Esc  再開     Q  タイトル", Gold);
        } else if (g.phase == Phase::Clear) {
            veil();
            centered(305, L"STAGE CLEAR", Cyan, fontHero);
            centered(450, L"到達レベル  " + std::to_wstring(g.level), Gold, fontTitle);
            centered(
                520, L"撃破 " + std::to_wstring(g.stats.kills)
                    + L"   回収 " + std::to_wstring(g.stats.absorbed)
                    + L"   獲得エネルギー " + number(g.stats.energyGained),
                White);
            centered(570, L"最大チャージ  " + number(g.stats.biggestCharge), Muted);
            centered(635, L"Enter  次のステージへ     Esc  タイトル", Gold);
        } else if (g.phase == Phase::GameOver) {
            veil();
            centered(340, L"GAME OVER", Red, fontHero);
            centered(515, L"Enter  同じステージを再挑戦     Esc  タイトル", Gold);
        }
    }

    if (saveFailed)
        centered(3, L"ステージの進行データを読み書きできません。", Red, fontSmall);
}

} // namespace boa
