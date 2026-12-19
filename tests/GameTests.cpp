#include "../src/Game.h"
#include <cstdlib>
#include <iostream>
#include <stdexcept>

using namespace boa;

namespace {
constexpr float Frame = 1.f / 60;
int checks = 0;

void check(bool condition, const char* message) {
    ++checks;
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float a, float b) {
    return std::abs(a - b) < .002f;
}

void advance(Game& game, float seconds, const Input& input = {}) {
    // フレームを進め、端数の時間は最後のフレームで処理する。
    while (seconds > .0001f) {
        float step = std::min(Frame, seconds);
        game.update(step, input);
        seconds -= step;
    }
}

void pressAbsorb(Game& game) {
    Input input;
    input.absorbPress = true;
    game.update(Frame, input);
}

void releaseAbsorb(Game& game) {
    Input input;
    input.absorbRelease = true;
    game.update(Frame, input);
}

void select(Game& game, Action action) {
    Input input;
    input.selection = action;
    game.update(Frame, input);
}

void pressAction(Game& game, Action action) {
    Input input;
    input.selection = action;
    input.actionPress = true;
    game.update(Frame, input);
}

void releaseAction(Game& game) {
    Input input;
    input.actionRelease = true;
    game.update(Frame, input);
}

void pressSkill(Game& game) {
    Input input;
    input.skillPress = true;
    game.update(Frame, input);
}

Bullet bullet(Vec position, float energy = 6, bool rock = false) {
    Bullet b;
    b.p = position;
    b.energy = energy;
    b.rock = rock;
    return b;
}

Shot incomingShot(Vec target, float damage) {
    // 初期位置を標的の手前に置き、次のフレームで衝突させる。
    Shot s;
    s.p = s.previous = target + Vec{0, 15};
    s.kind = ShotKind::Charge;
    s.speed = 1000;
    s.damage = damage;
    return s;
}

const Enemy* findEnemy(const Game& game, int id) {
    auto match = [id](const Enemy& enemy) {
        return enemy.id == id;
    };

    auto enemy = std::find_if(game.enemies.begin(), game.enemies.end(), match);
    return enemy == game.enemies.end() ? nullptr : &*enemy;
}

void arenaHeightTests() {
    Game game(1080);
    game.start();
    const float bottom = static_cast<float>(game.bottom());
    check(near(game.player.y, bottom - 50), "a tall arena starts the player near its bottom");

    game.player = {Width, bottom};
    game.update(Frame, {});
    check(near(game.player.x, Width - 50) && near(game.player.y, bottom - 24),
          "the tall arena extends downward and retains the original right boundary");

    game.bullets.push_back(bullet({Width / 2, game.player.y}));
    game.bullets.push_back(bullet(game.player));
    game.wrecks.push_back({{Width / 2, game.player.y}});
    game.update(Frame, {});
    check(game.hp < game.maxHp(), "enemy bullets can still hit the player near the new bottom");
    check(game.bullets.size() == 1 && game.wrecks.size() == 1,
          "bullets and wrecks in the extended area stay active");

    game.player.y = Top;
    game.update(Frame, {});
    check(near(game.player.y, Top + 30), "the tall arena retains the upper movement limit");
}

void absorptionTests() {
    Game game;
    game.start();
    game.energy = 0;

    check(game.inCone(game.player + Vec{0, -200}), "front inside absorption cone");
    check(!game.inCone(game.player + Vec{0, 1}), "rear excluded from absorption cone");
    check(!game.inCone(game.player + Vec{200, -50}), "side excluded from absorption cone");
    check(!game.inCone(game.player + Vec{0, -game.range() - 1}), "far bullet excluded");

    // 前方の通常弾２発と岩、扇形の外にある通常弾２発を同時に置く。
    game.bullets.push_back(bullet(game.player + Vec{0, -200}, 6));
    game.bullets.push_back(bullet(game.player + Vec{20, -230}, 4));
    game.bullets.push_back(bullet(game.player + Vec{200, -50}, 6));
    game.bullets.push_back(bullet(game.player + Vec{0, 35}, 6));
    game.bullets.push_back(bullet(game.player + Vec{0, -170}, 6, true));

    pressAbsorb(game);

    check(game.absorbing, "right mouse press starts absorption");
    advance(game, AbsorbHoldTime - Frame);
    check(game.bullets.size() == 5 && game.stats.absorbed == 0 && near(game.energy, 0),
          "bullets and their energy remain until the hold time is reached");
    advance(game, Frame);
    check(game.bullets.size() == 3 && game.stats.absorbed == 2,
          "ordinary bullets are absorbed after the configured hold time");
    check(near(game.energy, 10) && near(game.stats.energyGained, 10),
          "completing absorption grants the full bullet energy");
    check(game.bullets.back().rock, "rocks remain even inside the active cone");

    game.bullets.push_back(bullet(game.player + Vec{13, 0}));
    advance(game, Frame);
    check(game.hp < game.maxHp(), "side bullet still hits while absorbing");

    // 空き容量が１なら、通常弾は消えるが記録される獲得量と経験値は１になる。
    game.start();
    game.energy = game.capacity() - 1;
    game.bullets.push_back(bullet(game.player + Vec{0, -160}, 6));
    pressAbsorb(game);
    advance(game, AbsorbHoldTime);
    check(game.bullets.empty(), "ordinary bullet is still removed when storage fills");
    check(near(game.energy, game.capacity()), "absorption clamps energy to cap");
    check(near(game.levelXp, 1) && near(game.stats.energyGained, 1),
          "only stored energy counts toward XP and gained energy");

    game.start();
    game.energy = game.capacity();
    game.bullets.push_back(bullet(game.player + Vec{0, -160}));
    pressAbsorb(game);
    advance(game, AbsorbHoldTime);
    check(game.bullets.empty() && near(game.levelXp, 0),
          "absorbing at full capacity is safe but does not yield XP");
}

void absorptionDwellTests() {
    Game game;
    const float halfHold = AbsorbHoldTime * .5f;
    game.start();
    game.bullets.push_back(bullet(game.player + Vec{0, -180}));
    game.bullets.push_back(bullet(game.player + Vec{20, -180}));
    pressAbsorb(game);
    advance(game, halfHold);
    game.bullets.back().p = game.player + Vec{200, -50};
    advance(game, Frame);
    game.bullets.back().p = game.player + Vec{20, -180};
    advance(game, halfHold);
    check(game.stats.absorbed == 1 && game.bullets.size() == 1,
          "leaving and reentering resets only the affected bullet's timer");
    advance(game, halfHold + Frame);
    check(game.stats.absorbed == 2, "a returning bullet can be absorbed after another full hold");

    game.start();
    game.bullets.push_back(bullet(game.player + Vec{0, -180}));
    pressAbsorb(game);
    advance(game, halfHold);
    releaseAbsorb(game);
    advance(game, game.absorbCooldown + Frame);
    pressAbsorb(game);
    advance(game, halfHold);
    check(game.stats.absorbed == 0 && game.bullets.size() == 1,
          "stopping and restarting absorption clears all accumulated time");
    advance(game, halfHold);
    check(game.stats.absorbed == 1, "a new absorption can collect the bullet after a full hold");

    game.start();
    Bullet fastBullet = bullet(game.player + Vec{0, -40});
    fastBullet.velocity = {0, 195};
    game.bullets.push_back(fastBullet);
    pressAbsorb(game);
    advance(game, .2f);
    check(game.hp < game.maxHp() && game.stats.absorbed == 0,
          "a bullet can hit the player before it finishes absorbing");
}

void cooldownTests() {
    Game shortUse, longUse;
    shortUse.start();
    longUse.start();

    pressAbsorb(shortUse);
    advance(shortUse, .2f);
    float shortDuration = shortUse.absorbTime;
    releaseAbsorb(shortUse);
    check(!shortUse.absorbing && shortUse.absorbCooldown > 0, "right mouse release starts cooldown");
    check(near(shortUse.absorbCooldownTotal, shortDuration * CooldownRatio),
          "cooldown scales with use time");

    pressAbsorb(longUse);
    advance(longUse, .8f);
    releaseAbsorb(longUse);
    check(longUse.absorbCooldownTotal > shortUse.absorbCooldownTotal,
          "longer absorption produces longer cooldown");

    // クールタイム中に押した入力は破棄され、終了後に押し直すと吸収できる。
    longUse.bullets.push_back(bullet(longUse.player + Vec{0, -200}));
    pressAbsorb(longUse);
    check(!longUse.absorbing && longUse.bullets.size() == 1, "right mouse press cannot absorb during cooldown");

    advance(longUse, longUse.absorbCooldown + .05f);
    check(!longUse.absorbing && near(longUse.absorbCooldown, 0),
          "cooldown completion does not start an old press");

    releaseAbsorb(longUse);
    pressAbsorb(longUse);
    check(longUse.absorbing && longUse.bullets.size() == 1, "fresh right mouse press works after cooldown");
    advance(longUse, AbsorbHoldTime);
    check(longUse.bullets.empty(), "restarted absorption collects in-range bullets after the hold time");

    Game limit;
    limit.start();
    pressAbsorb(limit);
    advance(limit, AbsorbDuration - 2 * Frame);
    check(limit.absorbing, "holding absorption keeps it active until just before the duration limit");
    advance(limit, Frame);
    check(!limit.absorbing && limit.absorbCooldown > 0,
          "held absorption stops at its duration limit");
    check(near(limit.absorbCooldownTotal, AbsorbDuration * CooldownRatio),
          "timed expiry uses maximum duration for cooldown");

    advance(limit, limit.absorbCooldown + .03f);
    check(!limit.absorbing, "holding the right mouse button through expiry does not start another absorption");
}

void chargeTests() {
    Game game;
    game.start();
    float energy = game.energy;

    // 発射に必要な量に達する前に離すと、確保分が戻る。
    pressAction(game, Action::Charge);
    advance(game, .05f);
    check(game.charging && game.charge > 0 && game.shots.empty(),
          "left mouse press reserves charge without firing");
    check(near(game.energy + game.charge, energy) && near(game.levelXp, 0),
          "reservation conserves energy and grants no XP");

    releaseAction(game);
    check(!game.charging && game.shots.empty() && near(game.charge, 0),
          "releasing below the minimum does not fire");
    check(near(game.energy, energy) && near(game.levelXp, 0),
          "short charge refunds its full reservation");

    // 短いチャージの弾を基準に、ためた量による威力と速度の変化を比べる。
    pressAction(game, Action::Charge);
    advance(game, .65f);
    float smallCharge = game.charge;
    releaseAction(game);
    check(game.shots.size() == 1 && game.shots.front().kind == ShotKind::Charge,
          "sufficient charge launches on left mouse release");
    check(near(game.energy, energy - smallCharge) && near(game.levelXp, smallCharge),
          "released charge counts as actual energy spent");

    float smallDamage = game.shots.front().damage;
    float smallSpeed = game.shots.front().speed;

    game.start();
    pressAction(game, Action::Charge);
    advance(game, 1.25f);
    check(game.charge > smallCharge && game.shots.empty(),
          "continuing to hold increases charge without firing");

    releaseAction(game);
    check(game.shots.size() == 1 && game.shots.front().damage > smallDamage,
          "stronger charge increases damage");
    check(game.shots.front().speed > smallSpeed, "stronger charge increases speed");

    game.start();
    pressAction(game, Action::Charge);
    advance(game, .4f);
    select(game, Action::Grenade);
    check(game.selected == Action::Grenade && !game.charging && near(game.energy, energy),
          "switching action refunds reserved charge");

    releaseAction(game);
    check(game.shots.empty() && near(game.levelXp, 0),
          "release after switching actions spends nothing");

    pressAction(game, Action::Charge);
    advance(game, .4f);
    pressAbsorb(game);
    check(game.absorbing && !game.charging && near(game.energy, energy),
          "starting absorption refunds reserved charge");

    releaseAction(game);
    check(game.shots.empty(), "release after absorption cannot fire the cancelled charge");

    game.start();
    pressAction(game, Action::Charge);
    advance(game, .6f);
    const float energyAfterReservation = game.energy;
    game.bullets.push_back(bullet(game.player));
    game.update(0.f, {});
    check(game.hp < game.maxHp() && !game.charging && near(game.charge, 0),
          "taking damage cancels the active charge");
    check(near(game.energy, energyAfterReservation) && near(game.levelXp, 0),
          "damage forfeits reserved energy without awarding XP");
    advance(game, .05f);
    check(!game.charging && near(game.energy, energyAfterReservation),
          "holding the button after damage does not start charging again");
    releaseAction(game);
    check(game.shots.empty(), "releasing an interrupted charge cannot fire");
    pressAction(game, Action::Charge);
    advance(game, .6f);
    releaseAction(game);
    check(game.shots.size() == 1, "pressing again can charge and fire a new shot");

    game.start();
    pressAction(game, Action::Charge);
    advance(game, .6f);
    const float energyBeforeRelease = game.energy;
    game.bullets.push_back(bullet(game.player));
    releaseAction(game);
    check(game.hp < game.maxHp() && !game.charging && near(game.charge, 0) &&
          game.shots.empty() && near(game.energy, energyBeforeRelease) && near(game.levelXp, 0),
          "damage on the release frame forfeits the charge before it can fire");

    game.start();
    pressAction(game, Action::Charge);
    advance(game, .6f);
    game.invulnerable = 1.f;
    game.bullets.push_back(bullet(game.player));
    releaseAction(game);
    check(game.hp == game.maxHp() && game.shots.size() == 1,
          "contact during invulnerability does not interrupt a charge");

    // 同じ射線上の２体を貫通させ、弾を止めて２体目へのダメージが１回に限られることを確かめる。
    Game pierce;
    pierce.start();
    pierce.spawnEnemy(EnemyKind::Scout, {Width / 2, 350});
    pierce.spawnEnemy(EnemyKind::Scout, {Width / 2, 330});
    Shot shot = incomingShot({Width / 2, 380}, 10);
    shot.speed = 1500;
    pierce.shots.push_back(shot);
    advance(pierce, .05f);
    check(pierce.enemies[0].hp < pierce.enemies[0].maxHp &&
          pierce.enemies[1].hp < pierce.enemies[1].maxHp,
          "charge pierces two enemies");

    float remainingHp = pierce.enemies[1].hp;
    pierce.shots.front().speed = 0;
    advance(pierce, Frame);
    check(near(pierce.enemies[1].hp, remainingHp), "piercing projectile hits each enemy only once");
}

void normalShotTests() {
    Game game;
    game.start();
    game.level = 3;
    game.energy = 5;
    game.selected = Action::Grenade;
    game.spawnEnemy(EnemyKind::Scout, game.player + Vec{0, -80});
    game.spawnEnemy(EnemyKind::Scout, game.player + Vec{0, -58});
    for (auto& enemy : game.enemies) {
        enemy.age = 3.f;
        enemy.nextShot = 8.f;
        check(near(enemy.hp, 25) && near(enemy.maxHp, 25), "scouts start with 25 HP");
    }

    Input held;
    held.normalShotHeld = true;
    game.update(.05f, held);
    check(near(game.energy, 4) && near(game.levelXp, 1),
          "pressing the fire key fires a normal shot and spends one energy");
    check(near(game.enemies[0].hp, 25) && near(game.enemies[1].hp, 20) && game.shots.empty(),
          "a normal shot hits only the closest enemy for five damage at any level");

    advance(game, .39f, held);
    check(near(game.energy, 4), "holding the fire key waits at least 0.4 seconds between normal shots");
    advance(game, .04f, held);
    check(near(game.energy, 3), "holding the fire key fires again after the 0.4 second interval");
    advance(game, NormalShotInterval * 3 + Frame * 3, held);
    check(game.stats.kills == 1 && game.enemies.size() == 1 && near(game.enemies.front().hp, 25),
          "five normal shots defeat one scout without piercing to the next");

    advance(game, NormalShotInterval, held);
    check(near(game.energy, 0) && game.shots.empty() && near(game.enemies.front().hp, 25),
          "holding the fire key cannot fire when energy runs out");

    game.energy = 2;
    game.update(Frame, held);
    check(near(game.energy, 1), "holding the fire key resumes shooting after energy is replenished");

    advance(game, NormalShotInterval * 2);
    check(game.shots.empty() && near(game.energy, 1), "releasing the fire key stops normal shots");
    game.update(Frame, held);
    check(near(game.energy, 0), "pressing the fire key again resumes shooting");

    game.start();
    Input startAbsorb = held;
    startAbsorb.absorbPress = true;
    const float energyBeforeAbsorb = game.energy;
    game.update(Frame, startAbsorb);
    advance(game, NormalShotInterval * 2, held);
    check(game.absorbing && game.shots.empty() && near(game.energy, energyBeforeAbsorb),
          "absorption prevents firing and its energy cost while the fire key is held");

    Input stopAbsorb = held;
    stopAbsorb.absorbRelease = true;
    game.update(Frame, stopAbsorb);
    check(!game.absorbing && game.shots.size() == 1 && near(game.energy, energyBeforeAbsorb - NormalShotCost),
          "ending absorption resumes shooting while the fire key is held");
}

void grenadeTests() {
    Game game;
    game.start();
    game.energy = GrenadeCost;
    const float energy = game.energy;

    select(game, Action::Grenade);
    check(game.shots.empty() && near(game.energy, energy), "selecting grenade does not execute it");

    // 直撃と爆心までの距離が異なる敵を配置し、爆風ダメージの減衰を確認する。
    game.spawnEnemy(EnemyKind::Heavy, game.player + Vec{0, -143});
    game.spawnEnemy(EnemyKind::Heavy, game.player + Vec{60, -155});
    game.spawnEnemy(EnemyKind::Heavy, game.player + Vec{105, -155});
    game.spawnEnemy(EnemyKind::Heavy, game.player + Vec{ExplosionRadius + 80, -155});
    int directId = game.enemies[0].id;
    int nearbyId = game.enemies[1].id;
    int fartherId = game.enemies[2].id;
    int distantId = game.enemies[3].id;

    pressAction(game, Action::Grenade);
    check(game.shots.size() == 1 && game.shots.front().kind == ShotKind::Grenade,
          "left mouse press fires a grenade");
    check(near(game.energy, energy - GrenadeCost), "grenade consumes its cost once at launch");

    advance(game, .2f);
    const Enemy* direct = findEnemy(game, directId);
    const Enemy* nearby = findEnemy(game, nearbyId);
    const Enemy* farther = findEnemy(game, fartherId);
    const Enemy* distant = findEnemy(game, distantId);
    check(direct && near(direct->maxHp - direct->hp, 32.4f),
          "direct impact deals the full level-scaled damage once");
    check(nearby && farther, "the enemies hit by splash damage survive");
    const float nearbyDamage = nearby->maxHp - nearby->hp;
    const float fartherDamage = farther->maxHp - farther->hp;
    check(nearbyDamage > fartherDamage && fartherDamage > 0,
          "grenade splash damage falls off with distance from the blast center");
    check(distant && near(distant->hp, distant->maxHp),
          "grenade explosion leaves distant target unharmed");
    check(!game.explosions.empty() && game.shots.empty(),
          "impact replaces grenade with a visible explosion");

    releaseAction(game);
    check(near(game.energy, energy - GrenadeCost),
          "holding or releasing grenade action does not repeat it");

    game.energy = GrenadeCost - 1;
    pressAction(game, Action::Grenade);
    check(game.shots.empty() && near(game.energy, GrenadeCost - 1),
          "grenade cannot launch without sufficient energy");

    game.start();
    game.level = MaxLevel;
    game.energy = GrenadeCost;
    game.spawnEnemy(EnemyKind::Scout, game.player + Vec{0, -25});
    game.spawnEnemy(EnemyKind::Scout, game.player + Vec{0, -25});
    const int directScoutId = game.enemies.front().id;
    const int splashScoutId = game.enemies.back().id;
    pressAction(game, Action::Grenade);
    check(!findEnemy(game, directScoutId), "a direct hit defeats the scout that stops the grenade");
    const Enemy* scout = findEnemy(game, splashScoutId);
    check(scout && near(scout->maxHp - scout->hp, 24.08f),
          "a full-health scout survives max-level splash damage at the blast center");

    game.start();
    game.level = MaxLevel;
    game.energy = GrenadeCost;
    game.player.y = Top + 30;
    game.spawnEnemy(EnemyKind::Scout, game.player + Vec{40, -10});
    const int edgeScoutId = game.enemies.front().id;
    pressAction(game, Action::Grenade);
    const Enemy* edgeScout = findEnemy(game, edgeScoutId);
    check(!game.explosions.empty() && edgeScout && edgeScout->hp < edgeScout->maxHp,
          "a grenade that reaches the top edge deals splash damage without a direct hit");
}

void barrierTests() {
    Game game;
    game.start();
    float energy = game.energy;

    pressAbsorb(game);
    advance(game, .15f);
    game.bullets.push_back(bullet(game.player + Vec{0, -40}, 6, true));

    pressAction(game, Action::Barrier);
    check(game.barrierActive && !game.absorbing && game.absorbCooldownTotal > 0,
          "Enter starts barrier and ends absorption with cooldown");
    check(game.bullets.empty() && near(game.hp, game.maxHp()),
          "barrier blocks non-absorbable rock");

    // バリアの消費時間には、Enter を押したフレームも含まれる。
    advance(game, .25f);
    check(near(game.energy, energy - BarrierRate * (.25f + Frame)),
          "holding barrier drains energy over time");
    check(near(game.levelXp, energy - game.energy),
          "ongoing barrier cost contributes to level XP");

    releaseAction(game);
    check(!game.barrierActive, "releasing Enter closes the barrier");

    pressAction(game, Action::Barrier);
    game.energy = .1f;
    advance(game, 2 * Frame);
    check(!game.barrierActive && game.energy >= 0,
          "barrier cannot remain active after energy is depleted");
}

void skillTests() {
    Game game;
    game.start();
    float energy = game.energy;

    pressSkill(game);
    check(near(game.onParadeTime, 0) && near(game.energy, energy),
          "skill is unavailable before wreck recovery");

    // ガブの吸収中に当てた弾は消え、吸収が終わってからの弾で撃破できる。
    game.spawnEnemy(EnemyKind::Gabu, game.player + Vec{0, -155});
    game.enemies.front().age = 2.f;
    check(game.enemies.front().absorbingShots(), "Gabu has an active absorption window");
    game.shots.push_back(incomingShot(game.enemies.front().p, 400));
    advance(game, Frame);
    check(game.enemies.size() == 1 &&
          near(game.enemies.front().hp, game.enemies.front().maxHp),
          "Gabu intercepts a player shot during absorption");
    check(game.shots.empty(), "Gabu removes the absorbed shot");

    game.enemies.front().age = 3.f;
    check(!game.enemies.front().absorbingShots(), "Gabu leaves a counterattack window");
    game.shots.push_back(incomingShot(game.enemies.front().p, 400));
    advance(game, Frame);
    check(game.enemies.empty() && game.wrecks.size() == 1 && !game.skillUnlocked,
          "Gabu defeat leaves an uncollected skill wreck");

    pressAbsorb(game);
    advance(game, AbsorbHoldTime - Frame);
    check(game.wrecks.size() == 1 && !game.skillUnlocked, "the wreck remains short of the required hold time");
    advance(game, Frame);
    check(game.wrecks.empty() && game.skillUnlocked, "completing absorption unlocks the skill from the wreck");

    // 先に通常のクールタイムを発生させて、発動が残り時間にも効くことを確かめる。
    advance(game, .4f);
    releaseAbsorb(game);
    float baseRange = game.range();
    float baseAngle = game.halfAngle();
    float cooldown = game.absorbCooldown;
    energy = game.energy;

    pressSkill(game);
    check(game.onParadeTime > ParadeDuration - .05f,
          "recovered On Parade skill can be activated");
    check(near(game.energy, energy - ParadeCost), "On Parade spends the configured energy cost");
    check(game.range() > baseRange && game.halfAngle() > baseAngle,
          "On Parade expands the absorption cone");
    check(game.absorbCooldown < cooldown * .6f, "activating On Parade shortens existing cooldown");

    advance(game, game.absorbCooldown + .05f);
    pressAbsorb(game);
    advance(game, .25f);
    float duration = game.absorbTime;
    releaseAbsorb(game);
    check(near(game.absorbCooldownTotal, duration * CooldownRatio * .5f),
          "new cooldowns during On Parade are shorter");

    advance(game, ParadeDuration);
    check(near(game.range(), baseRange) && near(game.halfAngle(), baseAngle),
          "On Parade effect expires");
}

void progressionTests() {
    Game game;
    game.start();
    check(game.level == 1 && near(game.levelXp, 0), "a run begins at level one");
    float startingHp = game.maxHp();
    float startingCap = game.capacity();

    // 経験値をしきい値の直前に置き、獲得と消費のそれぞれでレベルを上げる。
    game.levelXp = game.xpToNextLevel() - 1;
    game.bullets.push_back(bullet(game.player + Vec{0, -160}));
    pressAbsorb(game);
    advance(game, AbsorbHoldTime);
    check(game.level == 2 && near(game.levelXp, 5), "earned energy can level up with leftover XP");
    check(game.capacity() > startingCap && game.maxHp() > startingHp,
          "level-up increases capacity and life");
    check(near(game.levelUpFlash, LevelUpFlashDuration), "level-up starts the XP highlight");
    advance(game, LevelUpFlashDuration + Frame);
    check(near(game.levelUpFlash, 0), "the XP highlight ends on its own");

    game.energy = GrenadeCost;
    game.levelXp = game.xpToNextLevel() - 1;
    pressAction(game, Action::Grenade);
    check(game.level == 3 && near(game.levelXp, GrenadeCost - 1),
          "energy spending can independently level up");

    game.hp = 0;
    advance(game, Frame);
    check(game.phase == Phase::GameOver && game.profile.stage == 1,
          "failure leaves stage progress intact");

    game.start();
    check(game.phase == Phase::Playing && game.level == 1 && near(game.levelXp, 0),
          "retry resets in-stage growth");
    check(near(game.levelUpFlash, 0), "retry clears the XP highlight");
    check(near(game.hp, startingHp) && near(game.capacity(), startingCap),
          "retry restores original stats");
}

void enemyPersistenceTests() {
    Game game;
    game.start();
    game.invulnerable = 20;
    game.spawnEnemy(EnemyKind::Scout, {160, Top - 25});
    game.spawnEnemy(EnemyKind::Heavy, {280, Top - 25});
    game.spawnEnemy(EnemyKind::Rock, {400, Top - 25});
    game.spawnEnemy(EnemyKind::Gabu, {520, Top - 25});

    advance(game, 12.f);
    check(game.enemies.size() == 4, "all regular enemy types survive past the former exit time");
    for (const auto& enemy : game.enemies) {
        check(enemy.p.y > Top && enemy.p.y < game.bottom(), "regular enemies stay in the arena");
        check(enemy.nextShot > enemy.age, "regular enemies keep firing after the former exit time");
    }

    const Vec scoutPosition = game.enemies.front().p;
    game.shots.push_back(incomingShot(scoutPosition, game.enemies.front().hp));
    advance(game, Frame);
    check(game.stats.kills == 1 && game.enemies.size() == 3, "regular enemies can still be defeated normally");
}

void ricochetTests() {
    Game game;
    const auto spawn = [&](EnemyKind kind, float x, float y = 300.f) -> Enemy& {
        game.start();
        game.bossSpawned = true;
        game.spawnEnemy(kind, {x, y});
        auto& enemy = game.enemies.front();
        enemy.nextShot = 10;
        return enemy;
    };
    const auto fireLeftSplit = [&] {
        auto& enemy = spawn(EnemyKind::SplittingRicochet, 140);
        enemy.nextRicochetToRight = false;
        game.enemyFire(enemy);
    };
    const auto launchAngle = [](const Bullet& b) {
        return std::atan2(b.velocity.y, std::abs(b.velocity.x));
    };
    const auto checkApproach = [&](const Bullet& b, bool right) {
        check((right ? b.velocity.x > 0 : b.velocity.x < 0) && b.velocity.y > 0 && near(length(b.velocity), 195.f),
              "ricochets fire toward the expected wall at the configured speed");
        const float wall = right ? Width - b.radius : b.radius;
        const float twoWallTravel = std::abs(wall - b.p.x) + Width;
        check(b.p.y + twoWallTravel * b.velocity.y / std::abs(b.velocity.x) <= game.bottom() - 47.99f,
              "ricochets fired in either direction can reach both walls within the play area");
    };

    for (auto kind : {EnemyKind::Ricochet, EnemyKind::SplittingRicochet}) {
        const bool splits = kind == EnemyKind::SplittingRicochet;
        auto& enemy = spawn(kind, 140);
        game.enemyFire(enemy);
        const auto motion = splits ? BulletMotion::SplittingRicochet : BulletMotion::Ricochet;
        check(game.bullets.size() == 1 && game.bullets.front().motion == motion,
              "both ricochet enemies fire their special projectile first");
        const Bullet incoming = game.bullets.front();
        checkApproach(incoming, splits);
        float firstOppositeAngle = 0;
        for (int cycle = 0; cycle < 3; ++cycle) {
            game.bullets.clear();
            game.enemyFire(enemy);
            check(game.bullets.size() == 3 && std::all_of(game.bullets.begin(), game.bullets.end(),
                  [](const Bullet& b) { return b.motion == BulletMotion::Straight; }),
                  "a ricochet volley is followed by three ordinary bullets");

            game.bullets.clear();
            game.enemyFire(enemy);
            check(game.bullets.size() == 1 && game.bullets.front().motion == motion,
                  "an ordinary volley is followed by another ricochet");
            const bool opposite = cycle % 2 == 0;
            const Bullet& shot = game.bullets.front();
            checkApproach(shot, splits != opposite);
            const float angle = launchAngle(shot);
            if (cycle == 0) {
                firstOppositeAngle = angle;
            } else {
                check(!near(angle, opposite ? firstOppositeAngle : launchAngle(incoming)),
                      "repeated volleys to either wall choose different launch angles");
            }
        }
        game.bullets.front() = incoming;

        auto& approaching = game.bullets.front();
        const float wall = splits ? Width - approaching.radius : approaching.radius;
        const float timeToWall = Frame * .5f;
        approaching.p.x = wall - approaching.velocity.x * timeToWall;
        advance(game, Frame);

        check(game.bullets.size() == (splits ? 2u : 1u), "one wall impact reflects or splits exactly once");
        const Bullet primary = game.bullets.front();
        const Vec incomingDirection = unit(incoming.velocity);
        const Vec reflectedDirection = unit(primary.velocity);
        check(primary.motion == BulletMotion::Ricochet && near(reflectedDirection.x, -incomingDirection.x) &&
              near(reflectedDirection.y, incomingDirection.y) && near(primary.p.x, wall + primary.velocity.x * timeToWall),
              "the primary reflection mirrors its angle and uses the rest of the frame");
        check(near(length(primary.velocity), length(incoming.velocity) * 1.25f),
              "the first wall impact increases the launch speed by 25 percent");
        if (splits) {
            const Bullet& fragment = game.bullets.back();
            check(fragment.motion == BulletMotion::Ricochet && fragment.velocity.x < primary.velocity.x &&
                  fragment.velocity.y > 0 && fragment.velocity.y < primary.velocity.y &&
                  near(length(fragment.velocity), length(primary.velocity)),
                  "the extra fragment takes a shallower path into the arena at the same speed");
            check(near(primary.energy + fragment.energy, incoming.energy),
                  "splitting preserves the total absorbable energy");
        }

        const auto count = game.bullets.size();
        for (int impact = 0; impact < 2; ++impact) {
            std::array<Vec, 2> previousVelocities;
            for (size_t i = 0; i < count; ++i) {
                Bullet& b = game.bullets[i];
                previousVelocities[i] = b.velocity;
                b.p.x = b.velocity.x > 0 ? Width - b.radius : b.radius;
            }
            advance(game, Frame);
            check(game.bullets.size() == count, "later wall impacts keep the same number of projectiles");
            for (size_t i = 0; i < count; ++i) {
                const Vec before = previousVelocities[i];
                const Bullet& b = game.bullets[i];
                check(near(b.velocity.x, -before.x * 1.25f) && near(b.velocity.y, before.y * 1.25f),
                      "each later wall impact accelerates ordinary ricochets and both split fragments");
            }
        }
    }

    game.enemyFire(spawn(EnemyKind::Ricochet, 140));
    game.player = {Width / 2, Top + 30};
    const Bullet crossing = game.bullets.front();
    const float firstImpact = (crossing.p.x - crossing.radius) / -crossing.velocity.x;
    const float nextCrossing = (Width - 2.f * crossing.radius) / (-crossing.velocity.x * 1.25f);
    advance(game, firstImpact + nextCrossing + Frame);
    check(game.bullets.size() == 1 && game.bullets.front().velocity.x < 0 &&
          near(length(game.bullets.front().velocity), 195.f * 1.25f * 1.25f),
          "one projectile reaches the opposite wall during normal flight and accelerates again");

    game.enemyFire(spawn(EnemyKind::SplittingRicochet, Width / 2 - 1.f, 380.f));
    checkApproach(game.bullets.front(), true);

    fireLeftSplit();
    game.player = {110, 540};
    pressAbsorb(game);
    advance(game, AbsorbHoldTime + Frame);
    check(game.bullets.empty() && game.stats.absorbed == 1 && near(game.stats.energyGained, 6),
          "absorbing the parent collects its energy before any split");

    fireLeftSplit();
    game.bullets.front().p.x = game.bullets.front().radius + 1.f;
    game.player = {75, 540};
    pressAbsorb(game);
    advance(game, AbsorbHoldTime + 2 * Frame);
    check(game.bullets.empty() && game.stats.absorbed == 2 && near(game.stats.energyGained, 6),
          "both fragments are independently absorbable after the split");

    fireLeftSplit();
    game.bullets.front().p.x = game.bullets.front().radius + 1.f;
    game.player = {32, 356};
    pressAction(game, Action::Barrier);
    check(game.bullets.empty() && near(game.hp, game.maxHp()),
          "the barrier intercepts the parent before it splits");
}

void bossPatternTests() {
    Game game;
    game.start();
    game.bossSpawned = true;
    game.spawnEnemy(EnemyKind::Boss, {Width / 2, Top + 135});
    auto& boss = game.enemies.front();

    boss.age = 2.f;
    game.enemyFire(boss);
    check(game.bullets.size() == 17, "the first attack cycle retains the original fan of bullets");

    game.bullets.clear();
    std::vector<Bullet> spiralBullets, leftRicochets, rightRicochets;
    float firstLeft = -1.f, firstRight = -1.f;
    for (int volley = 0; volley < 15; ++volley) {
        boss.age = BossFanCycle + volley * .1f;
        const size_t previousCount = game.bullets.size();
        game.enemyFire(boss);
        for (size_t i = previousCount; i < game.bullets.size(); ++i) {
            const auto& shot = game.bullets[i];
            if (shot.motion == BulletMotion::Spiral) {
                spiralBullets.push_back(shot);
            } else if (shot.motion == BulletMotion::Ricochet && shot.velocity.x < 0) {
                if (firstLeft < 0) firstLeft = boss.age;
                leftRicochets.push_back(shot);
            } else if (shot.motion == BulletMotion::Ricochet) {
                if (firstRight < 0) firstRight = boss.age;
                rightRicochets.push_back(shot);
            }
        }
    }
    check(spiralBullets.size() == 60, "each spiral volley sends bullets along four arms");
    check(leftRicochets.size() == 10 && rightRicochets.size() == 10 && near(firstRight - firstLeft, .5f),
          "the spiral attack fires ten leftward ricochets and starts the rightward burst half a second later");
    check(near(std::atan2(leftRicochets[0].velocity.y, -leftRicochets[0].velocity.x), 12.f * Pi / 180.f) &&
          near(std::atan2(rightRicochets[0].velocity.y, rightRicochets[0].velocity.x), 12.f * Pi / 180.f),
          "both boss ricochet directions are shallow twelve-degree diagonals");
    for (const auto& direction : {leftRicochets, rightRicochets}) {
        for (const auto& shot : direction)
            check(!shot.rock && near(length(shot.velocity - direction.front().velocity), 0.f),
                  "the ricochet burst maintains two fixed absorbable firing directions");
    }
    for (size_t i = 0; i < spiralBullets.size(); ++i)
        check(spiralBullets[i].rock == ((i + 1) % 5 == 0),
              "every fifth curved spiral bullet is non-absorbable");

    const Vec first = spiralBullets[0].velocity;
    const float launchSpeed = length(first);
    check(near(launchSpeed, 250.f), "spiral bullets launch at their constant travel speed");
    check(near(length(first + spiralBullets[2].velocity), 0.f) &&
          near(length(spiralBullets[1].velocity + spiralBullets[3].velocity), 0.f),
          "spiral arms launch in opposite pairs");
    check(near(length(spiralBullets[4].p - spiralBullets[0].p), 0.f) &&
          near(length(spiralBullets[4].velocity - first), 0.f),
          "successive bullets in each arm start on the same curve");

    Game reflection;
    reflection.start();
    reflection.bossSpawned = true;
    reflection.bullets = {leftRicochets[0], rightRicochets[0]};
    const float leftImpact = (leftRicochets[0].p.x - leftRicochets[0].radius) / -leftRicochets[0].velocity.x;
    const float rightImpact = (Width - rightRicochets[0].radius - rightRicochets[0].p.x) / rightRicochets[0].velocity.x;
    advance(reflection, std::max(leftImpact, rightImpact) + Frame);
    check(reflection.bullets.size() == 2 && reflection.bullets[0].velocity.x > 0 &&
          reflection.bullets[1].velocity.x < 0 &&
          near(length(reflection.bullets[0].velocity), length(leftRicochets[0].velocity) * 1.25f) &&
          near(length(reflection.bullets[1].velocity), length(rightRicochets[0].velocity) * 1.25f),
          "boss ricochets reflect from both side walls and use the standard ricochet speed increase");

    Game trajectory;
    trajectory.start();
    trajectory.bossSpawned = true;
    trajectory.player.x = 32;
    trajectory.bullets.push_back(spiralBullets[0]);
    const Vec center = spiralBullets[0].spiralCenter;
    const float initialRadius = length(spiralBullets[0].p - center);
    const auto timeToRadius = [initialRadius, launchSpeed](float radius) {
        return (radius * radius - initialRadius * initialRadius) / (2 * initialRadius * launchSpeed);
    };
    advance(trajectory, .75f);
    check(trajectory.bullets.size() == 1, "a spiral bullet survives the first part of its curve");
    const Vec firstOffset = trajectory.bullets[0].p - center;
    check(firstOffset.x > 0 && firstOffset.y > 0 && length(firstOffset) > initialRadius,
          "the bullet rotates away from its initial direction while moving outward");
    advance(trajectory, Frame);
    check(near(length(trajectory.bullets[0].p - center - firstOffset), launchSpeed * Frame),
          "the spiral bullet travels at its launch speed near the center");
    advance(trajectory, 1.5f);
    check(trajectory.bullets.size() == 1, "a spiral bullet survives another part of its curve");
    const Vec nextOffset = trajectory.bullets[0].p - center;
    check(nextOffset.x < 0 && nextOffset.y > 0 && length(nextOffset) > length(firstOffset),
          "the same projectile continues around its center and increases its radius");
    advance(trajectory, Frame);
    check(near(length(trajectory.bullets[0].p - center - nextOffset), launchSpeed * Frame) &&
          near(length(trajectory.bullets[0].velocity), launchSpeed),
          "the spiral bullet travels at the same speed farther from the center");

    trajectory.bullets = {spiralBullets[1]};
    advance(trajectory, timeToRadius(330.f));
    check(trajectory.bullets.size() == 1 && trajectory.bullets[0].p.y < Top - 100,
          "spiral bullets can move beyond the upper screen edge without disappearing");
    advance(trajectory, timeToRadius(535.f) - timeToRadius(330.f));
    check(trajectory.bullets.size() == 1 && trajectory.bullets[0].p.x <= Width &&
          trajectory.bullets[0].p.y >= Top && trajectory.bullets[0].p.y <= trajectory.bottom(),
          "a spiral bullet returns to the arena along its curve");
    advance(trajectory, timeToRadius(1000.f) - timeToRadius(535.f));
    check(trajectory.bullets.empty(), "a spiral bullet expires after expanding beyond the arena");

    Game absorption;
    absorption.start();
    absorption.bossSpawned = true;
    absorption.bullets = {spiralBullets[0], spiralBullets[4]};
    for (auto& shot : absorption.bullets) {
        const Vec offset = shot.p - shot.spiralCenter;
        shot.spiralCenter = absorption.player + Vec{-initialRadius, -180};
        shot.p = shot.spiralCenter + offset;
    }
    pressAbsorb(absorption);
    advance(absorption, AbsorbHoldTime + Frame);
    check(absorption.stats.absorbed == 1 && absorption.bullets.size() == 1 && absorption.bullets[0].rock,
          "curved ordinary bullets can be absorbed but spiral rocks remain");

    game.bullets.clear();
    boss.age = BossFanCycle + 1.5f;
    game.enemyFire(boss);
    check(game.bullets.size() == 4 && std::all_of(game.bullets.begin(), game.bullets.end(),
          [](const Bullet& shot) { return shot.motion == BulletMotion::Spiral; }),
          "the ten-volley burst stops while the spiral attack continues");

    game.bullets.clear();
    boss.age = BossFanCycle + 2.3f;
    game.enemyFire(boss);
    check(game.bullets.size() == 5, "another leftward ricochet burst starts after its pause");

    game.bullets.clear();
    boss.age = BossFanCycle + BossAttackDuration + .5f;
    game.enemyFire(boss);
    check(game.bullets.empty(), "spiral attacks also leave a counterattack window");

    boss.age = BossPatternCycle - .1f;
    game.enemyFire(boss);
    check(game.bullets.empty(), "the spiral rest continues until the six-second break is complete");

    boss.age = BossPatternCycle + 2.f;
    game.enemyFire(boss);
    check(game.bullets.size() == 17, "the cycle after a spiral returns to the original fan");

    game.start();
    game.bossSpawned = true;
    game.spawnEnemy(EnemyKind::Boss, {Width / 2, Top + 135});
    game.enemies.front().age = BossFanCycle;
    game.enemies.front().nextShot = BossFanCycle;
    advance(game, .45f);
    const auto spiralCount = std::count_if(game.bullets.begin(), game.bullets.end(),
        [](const Bullet& shot) { return shot.motion == BulletMotion::Spiral; });
    const auto ricochetCount = [&game]() {
        return std::count_if(game.bullets.begin(), game.bullets.end(),
            [](const Bullet& shot) { return shot.motion == BulletMotion::Ricochet; });
    };
    check(spiralCount >= 16 && spiralCount % 4 == 0 && ricochetCount() == spiralCount / 4 &&
          std::none_of(game.bullets.begin(), game.bullets.end(), [](const Bullet& shot) {
              return shot.motion == BulletMotion::Ricochet && shot.velocity.x > 0;
          }), "the normal combat update begins only the leftward burst alongside the spiral");
    advance(game, .2f);
    check(std::any_of(game.bullets.begin(), game.bullets.end(), [](const Bullet& shot) {
              return shot.motion == BulletMotion::Ricochet && shot.velocity.x > 0;
          }), "the rightward burst starts after the half-second delay");
    advance(game, 1.2f);
    check(ricochetCount() == 20, "a complete burst contains ten ricochets in each direction");
    advance(game, .35f);
    check(ricochetCount() == 20, "the ricochets pause between bursts");
    advance(game, .5f);
    check(ricochetCount() > 20, "the next ricochet burst starts while the spiral attack is still running");

    game.startBossTest();
    advance(game, BossWarningDuration + Frame);
    game.enemies.front().age = BossFanCycle + BossAttackDuration - .25f;
    game.enemies.front().nextShot = game.enemies.front().age;
    float lastSpiral = -1.f, firstFan = -1.f;
    while (game.enemies.front().age < BossPatternCycle + 1.f) {
        game.bullets.clear();
        advance(game, Frame);
        if (std::any_of(game.bullets.begin(), game.bullets.end(),
                       [](const Bullet& shot) { return shot.motion == BulletMotion::Spiral; }))
            lastSpiral = game.enemies.front().age;
        if (std::any_of(game.bullets.begin(), game.bullets.end(),
                       [](const Bullet& shot) { return shot.motion == BulletMotion::Straight; })) {
            firstFan = game.enemies.front().age;
            break;
        }
    }
    check(lastSpiral >= 0.f && firstFan >= 0.f && std::abs(firstFan - lastSpiral - 6.f) < .15f,
          "the normal volley resumes about six seconds after the last spiral volley");
}

void bossTestModeTests() {
    Game game;
    game.profile.stage = 4;
    game.start();
    advance(game, 2.f);
    check(game.wave == 1 && !game.enemies.empty(), "normal play starts with a regular wave");
    game.hp = 30;
    game.bullets.push_back(bullet(game.player + Vec{0, -160}));

    game.startBossTest();
    check(game.phase == Phase::Playing && game.bossTest && game.stage == 4 &&
          game.bossWarningActive() && !game.bossSpawned && game.wave == WavesPerStage,
          "boss test jumps directly to the current stage's boss warning");
    check(game.enemies.empty() &&
          game.bullets.empty() && near(game.hp, game.maxHp()),
          "boss warning begins with a fresh player without previous wave objects");
    game.clock = 9.f;
    advance(game, BossWarningDuration - .25f);
    check(game.bossWarningActive() && game.enemies.empty() && game.activeGimmick() == Gimmick::None && game.bullets.empty(),
          "the warning plays before the boss appears without spawning enemies or stage hazards");
    game.phase = Phase::Paused;
    const float warningRemaining = game.bossWarningRemaining;
    advance(game, .5f);
    check(near(game.bossWarningRemaining, warningRemaining), "pausing also pauses the boss warning");
    game.phase = Phase::Playing;
    advance(game, .25f + Frame);
    check(!game.bossWarningActive() && game.bossSpawned && game.enemies.size() == 1 &&
          game.enemies.front().kind == EnemyKind::Boss,
          "the boss test spawns exactly one boss when the warning finishes");

    const Enemy& boss = game.enemies.front();
    game.shots.push_back(incomingShot(boss.p, boss.hp));
    advance(game, 2.f);
    check(game.phase == Phase::Clear && game.profile.stage == 4,
          "clearing a boss test does not advance the saved stage");

    game.startBossTest();
    check(game.bossWarningActive() && game.enemies.empty(), "retry starts from the boss warning again");
    advance(game, BossWarningDuration + Frame);
    check(game.bossTest && game.bossSpawned && game.enemies.size() == 1 &&
          near(game.enemies.front().hp, game.enemies.front().maxHp),
          "boss test can be retried from a fresh boss fight");
    game.start();
    check(!game.bossTest && !game.bossSpawned && game.wave == 0 && game.stage == 4,
          "normal launch returns to regular stage progression after a boss test");
}

void stageTests() {
    Game game;
    game.start();

    // モブの弾数と弾の大きさを控え、ほかの敵の攻撃と比較する。
    game.spawnEnemy(EnemyKind::Scout, {Width / 2 + 120, 300});
    game.enemyFire(game.enemies.front());
    const auto scoutAmount = game.bullets.size();
    check(scoutAmount > 0, "scout supplies absorbable bullets");
    const float scoutRadius = game.bullets.front().radius;

    game.bullets.clear();
    game.spawnEnemy(EnemyKind::Heavy, {Width / 2 + 120, 300});
    game.enemyFire(game.enemies.back());
    check(game.bullets.size() == scoutAmount * 3,
          "Martinez fires three times as many bullets as scout");
    check(game.bullets.front().radius < scoutRadius,
          "Martinez bullets are smaller than scout bullets");

    game.bullets.clear();
    game.spawnEnemy(EnemyKind::Gabu, {Width / 2 + 120, 300});
    game.enemyFire(game.enemies.back());
    check(game.bullets.size() == scoutAmount && near(game.bullets.front().radius, scoutRadius),
          "Gabu fires ordinary scout bullets");

    game.bullets.clear();
    game.spawnEnemy(EnemyKind::Rock, {Width / 2 + 120, 300});
    game.enemyFire(game.enemies.back());
    check(game.bullets.size() == 1 && game.bullets.front().rock,
          "rock enemy fires a non-absorbable projectile");

    game.start();
    game.spawnEnemy(EnemyKind::Boss, {Width / 2, 245});
    game.enemies[0].age = 2;
    game.enemyFire(game.enemies[0]);
    check(!game.bullets.empty(), "boss attack phase supplies bullets");

    game.bullets.clear();
    game.enemies[0].age = 6;
    game.enemyFire(game.enemies[0]);
    check(game.bullets.empty(), "boss pauses fire while the player is in front");

    game.start();
    game.bossSpawned = true;
    game.player = {Width - 85, Top + 45};
    game.spawnEnemy(EnemyKind::Boss, {Width / 2, Top + 135});
    game.enemies.front().age = 5.f;
    game.enemies.front().nextShot = 5.f;
    pressAction(game, Action::Charge);
    check(!game.bullets.empty(), "boss fires at its rear even during the front-side pause");
    advance(game, 1.6f);
    check(!game.charging && near(game.charge, 0) && game.hp < game.maxHp(),
          "the boss's rear shot damages the player and interrupts the charge");

    game.start();
    game.invulnerable = 60;
    advance(game, 2.f);
    advance(game, 48.f);
    check(game.wave == 1 && game.enemies.size() == 6 && !game.bossSpawned,
          "the stage waits for the first wave to be defeated even after the former time limit");

    constexpr std::array ExpectedWaveSizes{6, 9, 12, 15};
    for (int i = 0; i < static_cast<int>(ExpectedWaveSizes.size()); ++i) {
        check(game.wave == i + 1 && game.enemies.size() == ExpectedWaveSizes[i] && !game.bossSpawned,
              "each wave spawns its expected number of regular enemies before the boss");
        check(std::none_of(game.enemies.begin(), game.enemies.end(),
                           [](const Enemy& enemy) { return enemy.kind == EnemyKind::Boss; }),
              "no boss appears during a regular wave");
        const auto scouts = std::count_if(game.enemies.begin(), game.enemies.end(),
                                          [](const Enemy& enemy) { return enemy.kind == EnemyKind::Scout; });
        check(scouts > 0 && scouts < ExpectedWaveSizes[i], "every wave mixes scouts with other enemy types");
        const auto ricochets = std::count_if(game.enemies.begin(), game.enemies.end(),
            [](const Enemy& enemy) { return enemy.kind == EnemyKind::Ricochet; });
        const auto splittingRicochets = std::count_if(game.enemies.begin(), game.enemies.end(),
            [](const Enemy& enemy) { return enemy.kind == EnemyKind::SplittingRicochet; });
        check(ricochets == (game.wave == 2 || game.wave == 4),
              "waves two and four each spawn one regular ricochet enemy");
        check(splittingRicochets == (game.wave == 3 || game.wave == 4),
              "waves three and four each spawn one splitting ricochet enemy");

        for (const auto& enemy : game.enemies)
            game.shots.push_back(incomingShot(enemy.p, enemy.hp));
        advance(game, Frame);
        check(game.enemies.empty(), "defeating a wave removes all its enemies");
        game.shots.clear(); // 次のウェーブの出現数を、前の弾が当たる前に確認する。
        advance(game, Frame);
    }

    check(game.bossWarningActive() && !game.bossSpawned && game.enemies.empty() && game.bullets.empty(),
          "defeating the fourth wave triggers the warning and clears leftover enemy bullets");
    advance(game, BossWarningDuration + Frame);
    check(game.bossSpawned && game.enemies.size() == 1 && game.enemies.front().kind == EnemyKind::Boss,
          "the boss appears on its own after the fourth wave");
    const Enemy& boss = game.enemies.front();
    game.shots.push_back(incomingShot(boss.p, boss.hp));
    advance(game, 2.f);
    check(game.phase == Phase::Clear, "defeating the boss clears the stage");
    check(game.stage == 1 && game.profile.stage == 2,
          "clear keeps the displayed stage and unlocks the next one");

    advance(game, 1.f);
    check(game.profile.stage == 2, "repeating clear does not advance twice");

    game.start();
    check(game.stage == 2 && game.wave == 0 && !game.bossSpawned,
          "next launch loads the unlocked stage and resets wave progress");

    const Gimmick expected[] = {
        Gimmick::None, Gimmick::Gravity, Gimmick::Terrain, Gimmick::Meteors, Gimmick::Crossfire
    };

    for (int i = 0; i < 5; ++i) {
        game.profile.stage = i + 1;
        game.start();
        check(game.gimmick() == expected[i], "stage selects its corresponding gimmick");
        check(game.activeGimmick() == Gimmick::None,
              "gimmick is inactive before its start time");

        game.clock = 20;
        check(game.activeGimmick() == expected[i],
              "designated gimmick is active during regular waves");
        game.wave = WavesPerStage;
        game.clock = 60;
        check(game.activeGimmick() == expected[i],
              "gimmicks remain active in the last wave beyond the former cutoff time");
        game.bossSpawned = true;
        check(game.activeGimmick() == Gimmick::None, "gimmicks are inactive once the boss appears");
    }
}

void wheelSelectionTests() {
    check(cycleAction(Action::Charge, -1) == Action::Grenade &&
          cycleAction(Action::Grenade, -1) == Action::Barrier &&
          cycleAction(Action::Barrier, -1) == Action::Charge,
          "scrolling down cycles through the three actions in HUD order");
    check(cycleAction(Action::Charge, 1) == Action::Barrier,
          "scrolling up wraps to the bottom action");
    check(cycleAction(Action::Charge, 5) == Action::Grenade &&
          cycleAction(Action::Grenade, -5) == Action::Charge,
          "multi-step wheel movement preserves direction and detent count");
}

void gimmickTests() {
    Game game;

    // 登場から時間が経った敵を、ブラックホールを挟んで自機の反対側に置く。
    game.profile.stage = 2;
    game.start();
    game.clock = 12;
    game.spawnEnemy(EnemyKind::Scout, {Width / 2 + 180, 520});
    game.enemies.front().age = 10;
    const float enemyDistance = length(game.enemies.front().p - game.hazardPosition());
    const float playerDistance = length(game.player - game.hazardPosition());

    advance(game, Frame);
    check(length(game.player - game.hazardPosition()) < playerDistance &&
          length(game.enemies.front().p - game.hazardPosition()) < enemyDistance,
          "gravity moves both player and enemies toward the black hole");

    // 巨大な岩に重なった自機は押し出され、敵は通常どおり移動する。
    game.profile.stage = 3;
    game.start();
    game.clock = 12;
    const Vec rockCenter = game.hazardPosition();
    game.player = rockCenter + Vec{TerrainRadius - 5, 0};
    const Vec scoutStart = rockCenter + Vec{-25, 0};
    game.spawnEnemy(EnemyKind::Scout, scoutStart);
    game.enemies.front().age = 2.f;

    advance(game, Frame);
    check(length(game.player - game.hazardPosition()) >= TerrainRadius,
          "terrain rock blocks passage");
    const Vec scout = game.enemies.front().p;
    check(near(scout.y, scoutStart.y) && length(scout - game.hazardPosition()) < TerrainRadius,
          "regular enemies pass through the terrain rock without being displaced");

    game.profile.stage = 4;
    game.start();
    game.clock = 60;

    advance(game, Frame);
    check(game.bullets.size() == 1 && game.bullets.front().rock &&
          game.bullets.front().velocity.y > 0,
          "meteor shower still produces falling non-absorbable rocks after 60 seconds");

    // 第三勢力の近くに敵を置いて、発射だけでなく着弾まで確認する。
    game.profile.stage = 5;
    game.start();
    game.clock = 12;
    game.spawnEnemy(EnemyKind::Scout, game.hazardPosition() + Vec{0, -100});
    int id = game.enemies.front().id;

    advance(game, Frame);
    check(game.bullets.size() == 2 && game.bullets[0].crossfire && game.bullets[1].crossfire,
          "third party fires at both player and enemy");

    advance(game, .45f);
    const Enemy* target = findEnemy(game, id);
    check(target && target->hp < target->maxHp, "third-party fire can damage enemies");
}
}

int main() {
    try {
        arenaHeightTests();
        absorptionTests();
        absorptionDwellTests();
        cooldownTests();
        chargeTests();
        normalShotTests();
        grenadeTests();
        barrierTests();
        skillTests();
        progressionTests();
        enemyPersistenceTests();
        ricochetTests();
        bossPatternTests();
        bossTestModeTests();
        stageTests();
        wheelSelectionTests();
        gimmickTests();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return EXIT_FAILURE;
    }

    std::cout << "PASS: " << checks << " gameplay checks\n";
    return EXIT_SUCCESS;
}
