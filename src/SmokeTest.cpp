#include "Application.h"

#include "DxLib.h"

namespace boa {
namespace {

bool smokeCapture(const Renderer& renderer, const Game& g, const wchar_t* file) {
    if (ProcessMessage() != 0)
        return false;

    renderer.drawScene(g, 0.f, false);
    int width = 0, height = 0;
    GetDrawScreenSize(&width, &height);
    const bool saved = SaveDrawScreenToPNG(0, 0, width, height, file) >= 0;
    ScreenFlip();
    return saved;
}

} // namespace

// 各場面の開始状態を固定し、1/60秒刻みで入力を再現して画面を保存する。
bool Application::runSmoke() {
    constexpr float Frame = 1.f / 60.f;
    auto step = [this](int mouseButtons = 0, int wheelSteps = 0) {
        game.update(Frame, readCombatInput(mouseButtons, wheelSteps));
        previousMouseButtons = mouseButtons;
        previousKeys = keys;
    };

    if (!smokeCapture(renderer, game, L"smoke-title.png"))
        return false;

    keys[KEY_INPUT_F2] = 1;
    if (!updateFrame(Frame, 0, 0) || !game.bossTest || !game.bossWarningActive() || !game.enemies.empty())
        return false;
    keys[KEY_INPUT_F2] = 0;
    previousKeys = keys;
    for (int frame = 0; frame < 60; ++frame)
        step();
    if (!game.bossWarningActive() || !smokeCapture(renderer, game, L"smoke-boss-warning.png"))
        return false;
    for (int frame = 0; frame < static_cast<int>(BossWarningDuration / Frame) + 2 && game.bossWarningActive(); ++frame)
        step();
    if (!game.bossSpawned || game.enemies.size() != 1 || game.enemies.front().kind != EnemyKind::Boss ||
        !smokeCapture(renderer, game, L"smoke-boss-test.png"))
        return false;

    game.phase = Phase::GameOver;
    keys[KEY_INPUT_RETURN] = 1;
    if (!updateFrame(Frame, 0, 0) || game.phase != Phase::Playing || !game.bossTest || !game.bossWarningActive())
        return false;
    keys[KEY_INPUT_RETURN] = 0;
    previousKeys = keys;

    game.start();
    const float initialEnergy = game.energy;
    constexpr int NormalShotWaitFrames = static_cast<int>(NormalShotInterval / Frame) + 2;
    keys[KEY_INPUT_SPACE] = 1;
    step();
    step();
    if (game.shots.size() != 1 || game.shots.front().kind != ShotKind::Normal ||
        game.energy != initialEnergy - NormalShotCost)
        return false;
    for (int frame = 0; frame < NormalShotWaitFrames; ++frame)
        step();
    if (game.energy != initialEnergy - 2 * NormalShotCost)
        return false;

    keys[KEY_INPUT_SPACE] = 0;
    for (int frame = 0; frame < NormalShotWaitFrames; ++frame)
        step();
    if (game.energy != initialEnergy - 2 * NormalShotCost)
        return false;

    game.start();
    game.clock = 10.f;
    game.spawnEnemy(EnemyKind::Gabu, {Width / 2 + 20, static_cast<float>(game.bottom() - 340)});
    game.wrecks.push_back({game.player + Vec{0, -180}});
    for (int i = 0; i < 12; ++i) {
        Bullet bullet;
        bullet.p = game.player + Vec{(i % 3 - 1) * 35.f, -120.f - 30.f * i};
        bullet.velocity = {0, 130};
        game.bullets.push_back(bullet);
    }

    // DxLibのボタン状態を模擬し、通常プレイと同じ入力変換を通す。
    step(MOUSE_INPUT_RIGHT);
    if (!game.absorbing || game.stats.absorbed != 0 ||
        !smokeCapture(renderer, game, L"smoke-absorb.png"))
        return false;

    // 吸収開始の画面に続けて、残り半分と終了直前の色を記録する。
    auto holdAbsorbUntil = [&](float elapsed) {
        while (game.absorbing && game.absorbTime < elapsed)
            step(MOUSE_INPUT_RIGHT);
    };
    holdAbsorbUntil(AbsorbDuration * .5f);
    if (!game.absorbing || game.stats.absorbed == 0 ||
        !smokeCapture(renderer, game, L"smoke-absorb-mid.png"))
        return false;
    holdAbsorbUntil(AbsorbDuration * .92f);
    if (!game.absorbing || !smokeCapture(renderer, game, L"smoke-absorb-low.png"))
        return false;

    step();
    if (game.absorbCooldown <= 0 || !smokeCapture(renderer, game, L"smoke-cooldown.png"))
        return false;

    // チャージは新しい出撃で確認し、前の場面の敵や被弾を持ち越さない。
    game.start();
    for (int i = 0; i < 48; ++i)
        step(MOUSE_INPUT_LEFT);
    if (game.charge < MinCharge || !game.shots.empty() ||
        !smokeCapture(renderer, game, L"smoke-charge.png"))
        return false;

    step();
    if (game.shots.size() != 1 || game.shots.front().kind != ShotKind::Charge)
        return false;

    game.profile.stage = 2;
    game.start();
    game.clock = 60.f; // 時間が経ったウェーブでもギミックが表示される。
    game.player.y = game.hazardPosition().y + 170.f;
    game.wrecks.push_back({game.player + Vec{0, -225}});
    step(MOUSE_INPUT_RIGHT);
    for (int i = 0; i < 65; ++i)
        step(MOUSE_INPUT_RIGHT);
    keys[KEY_INPUT_I] = 1;
    step(MOUSE_INPUT_RIGHT);
    keys[KEY_INPUT_I] = 0;
    if (game.onParadeTime <= 0 || !smokeCapture(renderer, game, L"smoke-parade.png"))
        return false;
    step();

    game.profile.stage = 1;
    game.start();
    game.clock = 20.f;
    game.energy = GrenadeCost * 2;
    game.spawnEnemy(EnemyKind::Scout, game.player + Vec{0, -175});
    step(MOUSE_INPUT_LEFT, -1);
    for (int frame = 0; frame < 60 && game.explosions.empty(); ++frame)
        step(MOUSE_INPUT_LEFT);
    if (game.explosions.empty() || game.energy != GrenadeCost ||
        !smokeCapture(renderer, game, L"smoke-grenade.png"))
        return false;
    step();

    game.start();
    game.bossSpawned = true;
    game.spawnEnemy(EnemyKind::Boss, {Width / 2, Top + 135});
    game.enemies.front().age = BossFanCycle;
    game.enemies.front().nextShot = BossFanCycle;
    for (int frame = 0; frame < 150; ++frame)
        step();
    if (!std::any_of(game.bullets.begin(), game.bullets.end(), [](const Bullet& bullet) { return bullet.rock; }) ||
        !std::any_of(game.bullets.begin(), game.bullets.end(), [](const Bullet& bullet) { return bullet.motion == BulletMotion::Ricochet; }) ||
        !smokeCapture(renderer, game, L"smoke-boss-spiral.png"))
        return false;

    game.start();
    game.bossSpawned = true;
    game.spawnEnemy(EnemyKind::Boss, {Width / 2, Top + 135});
    for (int i = 0; i < 4; ++i) {
        game.enemies.front().age = i * .65f;
        game.enemyFire(game.enemies.front());
    }
    step(MOUSE_INPUT_LEFT, 1);
    step(MOUSE_INPUT_LEFT);
    if (!game.barrierActive || !smokeCapture(renderer, game, L"smoke-boss.png"))
        return false;
    step();
    if (game.barrierActive)
        return false;

    game.bullets.clear();
    game.player = {Width - 85, Top + 45};
    auto& boss = game.enemies.front();
    boss.age = 5.f;
    boss.nextShot = 5.f;
    step(MOUSE_INPUT_LEFT, -1);
    for (int i = 0; i < 12; ++i)
        step(MOUSE_INPUT_LEFT);
    if (!game.charging || game.bullets.empty() ||
        !smokeCapture(renderer, game, L"smoke-boss-rear.png"))
        return false;

    // とどめの弾を置き、通常の撃破処理を経てクリア画面へ遷移させる。
    game.player = {Width / 2, static_cast<float>(game.bottom() - 50)};
    Shot finalShot;
    finalShot.p = boss.p + Vec{0, 64};
    finalShot.previous = finalShot.p;
    finalShot.damage = boss.hp;
    game.shots.push_back(finalShot);
    for (int i = 0; i < 120 && game.phase == Phase::Playing; ++i)
        step(MOUSE_INPUT_LEFT);

    return game.phase == Phase::Clear
        && game.profile.stage == 2
        && smokeCapture(renderer, game, L"smoke-clear.png");
}

} // namespace boa
