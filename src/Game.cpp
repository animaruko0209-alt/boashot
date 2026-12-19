#include "Game.h"

namespace boa {
namespace {

constexpr float HazardStart = 8.f;
constexpr float FirstWaveDelay = 1.5f;
constexpr float ShipRadius = 9.f;
constexpr float EnemyEntryDuration = 1.25f;
constexpr float BossShotInterval = .65f, BossSpiralShotInterval = .13f;
constexpr float BossRicochetBurstPause = .65f, BossRicochetDirectionDelay = .5f;
constexpr float BossRicochetAngle = 12.f * Pi / 180.f;
constexpr int BossRicochetBurstShots = 10;
constexpr float BossSpiralBaseRadius = 75.f, BossSpiralSpeed = 250.f;
constexpr int BossSpiralArms = 4, BossSpiralRockInterval = 5;
constexpr float RicochetLaunchSpeed = 195.f, RicochetSpeedMultiplier = 1.25f;
constexpr float RicochetAngleSpread = 14.f * Pi / 180.f, RicochetMaxAngle = 62.f * Pi / 180.f;
constexpr float RicochetMinAngle = 10.f * Pi / 180.f;
constexpr float RicochetBottomMargin = 48.f;
constexpr float RicochetSplitAngle = Pi / 7;

void placeSpiralBullet(Bullet& bullet) {
    // 弧長からインボリュート曲線のパラメータを求め、曲線上の移動速度を一定にする。
    const float parameter = std::sqrt(2.f * BossSpiralSpeed * bullet.spiralAge / BossSpiralBaseRadius);
    const float ratio = std::sqrt(1.f + parameter * parameter);
    const float radius = BossSpiralBaseRadius * ratio;
    const float angle = bullet.spiralStartAngle + parameter - std::atan(parameter);
    const Vec radial{std::cos(angle), std::sin(angle)};
    const Vec tangent{-radial.y, radial.x};
    bullet.p = bullet.spiralCenter + radial * radius;
    bullet.velocity = (radial + tangent * parameter) * (BossSpiralSpeed / ratio);
}

float enemyRadius(EnemyKind kind) {
    switch (kind) {
    case EnemyKind::Boss: return 57.f;
    case EnemyKind::Heavy: return 28.f;
    default: return 20.f;
    }
}

// 弾の移動区間で最も近い点を調べ、フレーム間のすり抜けを防ぐ。
bool passesWithin(Vec from, Vec to, Vec target, float radius) {
    Vec delta = to - from;
    float distanceSquared = delta.x * delta.x + delta.y * delta.y;
    float t = 0;

    if (distanceSquared > 0) {
        Vec offset = target - from;
        t = clamp((offset.x * delta.x + offset.y * delta.y) / distanceSquared, 0, 1);
    }

    return length(target - (from + delta * t)) <= radius;
}

// 上へ進む弾の最初の接触Y座標。弾の終点より上なら、このフレームでは届いていない。
float shotContact(const Shot& shot, const Enemy& enemy, float radius) {
    const float dx = enemy.p.x - shot.p.x;
    const float widthSquared = radius * radius - dx * dx;
    if (widthSquared < 0) return shot.p.y - 1;
    float width = std::sqrt(widthSquared);
    if (enemy.p.y - width > shot.previous.y) return shot.p.y - 1;
    return std::min(shot.previous.y, enemy.p.y + width);
}

} // namespace

Action cycleAction(Action selected, int wheelSteps) {
    constexpr int count = static_cast<int>(ActionOrder.size());
    const auto position = std::find(ActionOrder.begin(), ActionOrder.end(), selected);
    const int index = static_cast<int>(position - ActionOrder.begin());
    return ActionOrder[(index - wheelSteps % count + count) % count];
}

bool Enemy::absorbingShots() const {
    float cycle = std::fmod(age, 4.4f);
    return kind == EnemyKind::Gabu && cycle >= 1.6f && cycle < 2.8f;
}

float Game::random() {
    randomState ^= randomState << 13;
    randomState ^= randomState >> 17;
    randomState ^= randomState << 5;
    return (randomState & 0xffff) / 65535.f;
}

bool Game::inCone(Vec p) const {
    Vec d = p - player;
    return d.y <= 0 && length(d) <= range() && std::abs(std::atan2(d.x, -d.y)) <= halfAngle();
}

Gimmick Game::gimmick() const {
    constexpr Gimmick course[] = {
        Gimmick::None,
        Gimmick::Gravity,
        Gimmick::Terrain,
        Gimmick::Meteors,
        Gimmick::Crossfire
    };
    return course[(stage - 1) % 5];
}

Gimmick Game::activeGimmick() const {
    return !bossSpawned && !bossWarningActive() && clock >= HazardStart ? gimmick() : Gimmick::None;
}

Vec Game::hazardPosition() const {
    switch (gimmick()) {
    case Gimmick::Gravity:
        return {Width / 2, 380};
    case Gimmick::Terrain:
        return {Width / 2, Top - 110 + std::fmod(std::max(0.f, clock - HazardStart) * 105, arenaHeight_ + 250.f)};
    case Gimmick::Crossfire:
        return {Width - 180, 380};
    default:
        return {};
    }
}

Game::Game(int arenaHeight)
    : player{Width / 2, static_cast<float>(Top + arenaHeight - 50)}, arenaHeight_(arenaHeight) {}

void Game::start() {
    // 出撃中の成長・弾・スキルは、再挑戦でも初期状態から始める。
    phase = Phase::Playing;
    stage = profile.stage;
    level = 1;
    levelXp = levelUpFlash = 0;
    selected = Action::Charge;
    player = {Width / 2, static_cast<float>(bottom() - 50)};
    hp = maxHp();
    energy = 35;
    charge = 0;

    clock = invulnerable = shake = flash = 0;
    absorbTime = absorbCooldown = absorbCooldownTotal = onParadeTime = 0;
    clearDelay = -1;
    bossWarningRemaining = 0;
    nextHazard = HazardStart;
    wave = 0;
    nextId = 1;
    randomState = 0xB0A501u;
    absorbing = charging = barrierActive = bossSpawned = skillUnlocked = false;
    bossTest = false;
    normalShotCooldown = 0;

    bullets.clear();
    shots.clear();
    enemies.clear();
    particles.clear();
    wrecks.clear();
    explosions.clear();
    stats = {};
}

void Game::startBossTest() {
    start();
    bossTest = true;
    beginBossWarning();
}

void Game::cancelCharge() {
    energy = std::min(capacity(), energy + charge);
    charge = 0;
    charging = false;
}

void Game::endAbsorb() {
    if (!absorbing) return;

    absorbCooldown = absorbTime * CooldownRatio;
    if (onParadeTime > 0) absorbCooldown *= .5f;

    // 開始時のクールタイムを保持し、HUDでは残り時間と回復割合の両方を表示する。
    absorbCooldownTotal = absorbCooldown;
    absorbing = false;
    for (auto& bullet : bullets)
        bullet.enteredConeAt.reset();
    for (auto& wreck : wrecks)
        wreck.enteredConeAt.reset();
}

bool Game::readyToAbsorb(Vec p, std::optional<float>& enteredConeAt, float dt) const {
    if (!inCone(p)) {
        enteredConeAt.reset();
        return false;
    }

    // 対象ごとに、現在の吸収で範囲に入り続けた時間を計る。
    const float elapsed = std::min(AbsorbDuration, absorbTime + dt);
    if (!enteredConeAt)
        enteredConeAt = elapsed;
    return elapsed - *enteredConeAt >= AbsorbHoldTime - .0001f;
}

void Game::stopActions() {
    cancelCharge();
    endAbsorb();
    barrierActive = false;
}

void Game::addLevelXp(float amount) {
    if (level >= MaxLevel) return;

    levelXp += amount;

    // 一度の獲得・消費で複数レベル分に達した場合も、余った経験値を次へ回す。
    while (level < MaxLevel && levelXp >= xpToNextLevel()) {
        levelXp -= xpToNextLevel();
        ++level;
        levelUpFlash = LevelUpFlashDuration;
        hp = std::min(maxHp(), hp + 8.f);
        burst(player, 3, 12);
    }

    if (level == MaxLevel) levelXp = 0;
}

void Game::gainEnergy(float amount) {
    // チャージの確保分も所持上限に含め、実際に入った分だけを経験値に加える。
    float gained = std::min(amount, std::max(0.f, capacity() - energy - charge));
    energy += gained;
    stats.energyGained += gained;
    addLevelXp(gained);
}

bool Game::spendEnergy(float amount) {
    if (energy < amount) return false;
    energy -= amount;
    addLevelXp(amount);
    return true;
}

void Game::controls(const Input& input) {
    // 選択を切り替えた時点で、長押し中のアクションを解除する。
    if (input.selection && *input.selection != selected) {
        cancelCharge();
        barrierActive = false;
        selected = *input.selection;
    }

    if (input.skillPress && skillUnlocked && onParadeTime <= 0 && spendEnergy(ParadeCost)) {
        onParadeTime = ParadeDuration;
        absorbCooldown *= .5f;
        absorbCooldownTotal *= .5f;
        burst(player, 3, 24);
    }

    if (input.absorbRelease) endAbsorb();

    // 吸収を開始できるフレームだけチャージを返却し、バリアを閉じる。
    if (input.absorbPress && !absorbing && absorbCooldown <= 0) {
        cancelCharge();
        barrierActive = false;
        absorbTime = 0;
        absorbing = true;
    }

    if (input.actionRelease) barrierActive = false;

    // 同時に押された場合は、実行できる左クリックのアクションが吸収に優先する。
    if (!input.actionPress) return;

    switch (selected) {
    case Action::Charge:
        if (energy > 0) {
            endAbsorb();
            charging = true;
        }
        break;
    case Action::Grenade:
        if (spendEnergy(GrenadeCost)) {
            endAbsorb();
            launchGrenade();
        }
        break;
    case Action::Barrier:
        if (energy > 0) {
            endAbsorb();
            barrierActive = true;
        }
        break;
    }
}

void Game::launchNormalShot() {
    Shot shot;
    shot.kind = ShotKind::Normal;
    shot.p = shot.previous = shotOrigin();
    shot.damage = NormalShotDamage;
    shots.push_back(shot);
}

void Game::launchCharge() {
    if (charge < MinCharge) {
        cancelCharge();
        return;
    }

    charging = false;
    Shot shot;
    shot.p = shot.previous = shotOrigin();
    shot.damage = charge * 2.6f * (1 + .08f * (level - 1));
    shot.radius = chargeShotRadius();
    shot.speed = 760 + 4 * charge;
    shots.push_back(shot);

    // 発射が確定した時点で、取り置きしたエネルギーを消費として記録する。
    stats.biggestCharge = std::max(stats.biggestCharge, charge);
    addLevelXp(charge);
    charge = 0;
    burst(shot.p, 1, 18);
    shake = .16f;
}

void Game::launchGrenade() {
    Shot shot;
    shot.kind = ShotKind::Grenade;
    shot.p = shot.previous = shotOrigin();
    shot.damage = GrenadeBaseDamage * (1 + .08f * (level - 1));
    shot.radius = 9;
    shot.speed = 650;
    shots.push_back(shot);
    burst(shot.p, 1, 6);
}

void Game::update(float dt, const Input& input) {
    if (phase != Phase::Playing) return;

    dt = clamp(dt, 0, .05f);
    clock += dt;
    invulnerable = std::max(0.f, invulnerable - dt);
    shake = std::max(0.f, shake - dt);
    flash = std::max(0.f, flash - dt);
    levelUpFlash = std::max(0.f, levelUpFlash - dt);

    if (clearDelay < 0)
        updateCombat(dt, input);

    updateEffects(dt);
    removeExpiredObjects();

    if (hp <= 0) {
        phase = Phase::GameOver;
        stopActions();
    } else if (clearDelay >= 0) {
        clearDelay -= dt;
        if (clearDelay <= 0) complete();
    }
}

void Game::updateCombat(float dt, const Input& input) {
    absorbCooldown = std::max(0.f, absorbCooldown - dt);
    onParadeTime = std::max(0.f, onParadeTime - dt);

    // 撃破済みの敵は前フレームの末尾で取り除かれている。
    if (bossWarningActive()) {
        bossWarningRemaining = std::max(0.f, bossWarningRemaining - dt);
        if (!bossWarningActive())
            spawnBoss();
    } else if (!bossSpawned && enemies.empty() && clock >= FirstWaveDelay) {
        if (wave == WavesPerStage) {
            beginBossWarning();
        } else {
            spawnWave();
        }
    }

    Vec move = input.move;
    if (length(move) > 1) move = unit(move);
    player = player + move * (310 * dt);

    if (activeGimmick() == Gimmick::Gravity) {
        Vec pull = hazardPosition() - player;
        player = player + pull * (dt * .36f);
    }
    if (activeGimmick() == Gimmick::Terrain) {
        Vec offset = player - hazardPosition();
        if (length(offset) < TerrainRadius + ShipRadius) {
            player = hazardPosition() + unit(offset) * (TerrainRadius + ShipRadius);
        }
    }

    player.x = clamp(player.x, 32, Width - 50);
    player.y = clamp(player.y, Top + 30, static_cast<float>(bottom() - 24));

    // 移動後の位置でそのフレームの入力を処理する。
    controls(input);

    // 自機の弾でボスを倒した場合は、その時点で敵の更新を打ち切る。
    updateWeapons(dt, input);
    if (clearDelay < 0) {
        updateEnemies(dt);
        updateGimmick();
        updateBullets(dt);
        updateWrecks(dt);
    }

    // ボタンを離したフレームに被弾した場合も、チャージの中断を優先する。
    if (input.actionRelease && charging) launchCharge();

    // 吸収判定を済ませたあとで、そのフレームの継続時間を加える。
    if (absorbing) {
        absorbTime = std::min(AbsorbDuration, absorbTime + dt);
        if (AbsorbDuration - absorbTime < .0001f) {
            absorbTime = AbsorbDuration;
            endAbsorb();
        }
    }
}

void Game::updateEffects(float dt) {
    // ボス撃破後も、クリア画面に切り替わるまで演出を進める。
    for (auto& p : particles) {
        p.p = p.p + p.velocity * dt;
        p.life -= dt;
    }
    for (auto& explosion : explosions) explosion.life -= dt;
}

void Game::removeExpiredObjects() {
    // 当たり判定の走査がすべて終わってから、消滅した対象を取り除く。
    particles.erase(std::remove_if(particles.begin(), particles.end(),
        [](const Particle& p) { return p.life <= 0; }), particles.end());
    explosions.erase(std::remove_if(explosions.begin(), explosions.end(),
        [](const Explosion& e) { return e.life <= 0; }), explosions.end());
    bullets.erase(std::remove_if(bullets.begin(), bullets.end(),
        [](const Bullet& b) { return !b.alive; }), bullets.end());
    shots.erase(std::remove_if(shots.begin(), shots.end(),
        [](const Shot& s) { return !s.alive; }), shots.end());
    enemies.erase(std::remove_if(enemies.begin(), enemies.end(),
        [](const Enemy& e) { return !e.alive; }), enemies.end());
    wrecks.erase(std::remove_if(wrecks.begin(), wrecks.end(),
        [](const Wreck& w) { return !w.alive; }), wrecks.end());
}

void Game::updateWeapons(float dt, const Input& input) {
    if (charging && !input.actionRelease) {
        float reserve = std::min(energy, 14.f * dt);
        energy -= reserve;
        charge += reserve;
    }

    if (barrierActive && !spendEnergy(BarrierRate * dt)) barrierActive = false;

    normalShotCooldown = std::max(0.f, normalShotCooldown - dt);
    if (input.normalShotHeld && !absorbing && normalShotCooldown <= 0 && spendEnergy(NormalShotCost)) {
        launchNormalShot();
        normalShotCooldown = NormalShotInterval;
    }

    for (auto& shot : shots) {
        shot.previous = shot.p;

        if (shot.kind == ShotKind::Grenade) {
            float travel = std::min(shot.remainingRange, shot.speed * dt);
            shot.p.y = std::max(static_cast<float>(Top), shot.p.y - travel);
            shot.remainingRange -= travel;

            // 敵の登録順に関係なく、グレネードは最初の接触位置で爆発する。
            float impactY = shot.p.y - 1;
            Enemy* directTarget = nullptr;
            for (auto& enemy : enemies) {
                if (!enemy.alive) continue;
                const float contact = shotContact(shot, enemy, enemyRadius(enemy.kind) + shot.radius);
                if (contact >= shot.p.y && contact > impactY) {
                    impactY = contact;
                    directTarget = &enemy;
                }
            }

            if (directTarget || shot.remainingRange <= 0 || shot.p.y <= Top) {
                if (directTarget) shot.p.y = impactY;
                shot.alive = false;
                explode(shot.p, shot.damage, directTarget);
            }
        } else {
            shot.p.y -= shot.speed * dt;

            // ガブの吸収位置より手前にいる敵だけが弾に当たる。
            float blockedAt = shot.p.y - 1;
            for (const auto& enemy : enemies) {
                if (!enemy.alive || !enemy.absorbingShots()) continue;
                blockedAt = std::max(blockedAt,
                    shotContact(shot, enemy, enemyRadius(enemy.kind) + shot.radius + 19));
            }

            Enemy* firstTarget = nullptr;
            float firstContact = blockedAt;
            for (auto& enemy : enemies) {
                if (!enemy.alive) continue;

                float contact = shotContact(shot, enemy, enemyRadius(enemy.kind) + shot.radius);
                if (contact < shot.p.y || contact <= blockedAt) continue;

                if (shot.kind == ShotKind::Normal) {
                    if (contact > firstContact) {
                        firstContact = contact;
                        firstTarget = &enemy;
                    }
                    continue;
                }

                if (std::find(shot.hit.begin(), shot.hit.end(), enemy.id) != shot.hit.end()) continue;
                shot.hit.push_back(enemy.id);
                damageEnemy(enemy, shot.damage, 1);
            }

            if (firstTarget) {
                shot.alive = false;
                damageEnemy(*firstTarget, shot.damage, 1);
            } else if (blockedAt >= shot.p.y) {
                shot.alive = false;
                burst({shot.p.x, blockedAt}, 3, 12);
            }

            if (shot.p.y < Top - 120) shot.alive = false;
        }

        if (clearDelay >= 0) break;
    }
}

void Game::explode(Vec p, float directDamage, Enemy* directTarget) {
    explosions.push_back({p});
    burst(p, 2, 34);
    shake = .2f;
    const float blastDamage = directDamage * (GrenadeBlastBaseDamage / GrenadeBaseDamage);
    for (auto& enemy : enemies) {
        if (!enemy.alive) continue;
        if (&enemy == directTarget) {
            damageEnemy(enemy, directDamage, 2);
            continue;
        }

        // 爆心から敵の当たり判定の手前までの距離で減衰させる。
        const float distance = std::max(0.f, length(enemy.p - p) - enemyRadius(enemy.kind));
        if (distance < ExplosionRadius)
            damageEnemy(enemy, blastDamage * (1.f - distance / ExplosionRadius), 2);
    }
}

void Game::updateBullets(float dt) {
    std::vector<Bullet> fragments;
    for (auto& bullet : bullets)
        advanceBullet(bullet, dt, dt, fragments);
    bullets.insert(bullets.end(), fragments.begin(), fragments.end());
}

void Game::advanceBullet(Bullet& bullet, float dt, float remaining, std::vector<Bullet>& fragments) {
    if (bullet.alive && bullet.motion == BulletMotion::Spiral) {
        const Vec previous = bullet.p;
        bullet.spiralAge += remaining;
        placeSpiralBullet(bullet);
        resolveBulletContact(bullet, previous, dt);
        return;
    }

    while (bullet.alive) {
        const Vec previous = bullet.p;
        float travelTime = remaining;
        float wallX = 0.f;
        bool hitsWall = false;
        if ((bullet.motion == BulletMotion::Ricochet || bullet.motion == BulletMotion::SplittingRicochet) &&
            bullet.velocity.x != 0.f) {
            wallX = bullet.velocity.x < 0 ? bullet.radius : Width - bullet.radius;
            const float timeToWall = std::max(0.f, (wallX - previous.x) / bullet.velocity.x);
            if (timeToWall <= remaining) {
                travelTime = timeToWall;
                hitsWall = true;
            }
        }

        // 反射前後を別々に判定し、壁に当たる前の吸収やバリアを優先する。
        bullet.p = previous + bullet.velocity * travelTime;
        if (hitsWall) bullet.p.x = wallX;
        resolveBulletContact(bullet, previous, dt);
        if (!hitsWall || !bullet.alive) return;

        remaining -= travelTime;
        bullet.velocity = Vec{-bullet.velocity.x, bullet.velocity.y} * RicochetSpeedMultiplier;
        burst(bullet.p, 1, 6);

        if (bullet.motion == BulletMotion::SplittingRicochet) {
            bullet.motion = BulletMotion::Ricochet;
            bullet.radius = 6.f;
            bullet.damage = 10.f;
            bullet.energy *= .5f;
            bullet.enteredConeAt.reset();

            Bullet fragment = bullet;
            const float speed = length(bullet.velocity);
            const float reflectedAngle = std::atan2(bullet.velocity.y, std::abs(bullet.velocity.x));
            const float angle = reflectedAngle - std::min(RicochetSplitAngle, reflectedAngle * .4f);
            fragment.velocity = {std::copysign(std::cos(angle) * speed, bullet.velocity.x),
                                 std::sin(angle) * speed};
            advanceBullet(fragment, dt, remaining, fragments);
            if (fragment.alive) fragments.push_back(fragment);
        }
    }
}

void Game::resolveBulletContact(Bullet& bullet, Vec previous, float dt) {
    // 吸収とバリアを先に判定し、残った弾だけを機体への接触判定へ回す。
    if (absorbing && !bullet.rock && readyToAbsorb(bullet.p, bullet.enteredConeAt, dt)) {
        gainEnergy(bullet.energy);
        bullet.alive = false;
        ++stats.absorbed;
        burst(bullet.p, 0, 5);
        return;
    }

    if (barrierActive && passesWithin(previous, bullet.p, player, 54 + bullet.radius)) {
        bullet.alive = false;
        burst(bullet.p, 3, 6);
        return;
    }

    if (passesWithin(previous, bullet.p, player, ShipRadius + bullet.radius)) {
        hurt(bullet.damage);
        bullet.alive = false;
        return;
    }

    if (bullet.crossfire) {
        for (auto& enemy : enemies) {
            if (!enemy.alive ||
                !passesWithin(previous, bullet.p, enemy.p, enemyRadius(enemy.kind) + bullet.radius))
                continue;

            damageEnemy(enemy, 18, 2);
            bullet.alive = false;
            return;
        }
    }

    if (bullet.p.x < -70 || bullet.p.x > Width + 180 ||
        bullet.p.y < Top - 100 || bullet.p.y > bottom() + 100) {
        if (bullet.motion == BulletMotion::Spiral) {
            // 渦の軌道は一度画面外に出ても戻ってくるため、全域を越えるまで残す。
            const Vec farthest{
                std::max(bullet.spiralCenter.x + 70, Width + 180 - bullet.spiralCenter.x),
                std::max(bullet.spiralCenter.y - (Top - 100), bottom() + 100 - bullet.spiralCenter.y)
            };
            if (length(bullet.p - bullet.spiralCenter) <= length(farthest))
                return;
        }
        bullet.alive = false;
    }
}

void Game::updateWrecks(float dt) {
    for (auto& wreck : wrecks) {
        wreck.p.y += 125.f * dt;

        if (absorbing && readyToAbsorb(wreck.p, wreck.enteredConeAt, dt)) {
            skillUnlocked = true;
            wreck.alive = false;
            burst(wreck.p, 3, 20);
        } else if (wreck.p.y > bottom() + 70) {
            wreck.alive = false;
        }
    }
}

void Game::spawnEnemy(EnemyKind kind, Vec position) {
    Enemy enemy;
    enemy.id = nextId++;
    enemy.kind = kind;
    enemy.p = position;
    enemy.anchorX = position.x;
    enemy.nextRicochetToRight = kind == EnemyKind::SplittingRicochet;

    switch (kind) {
    case EnemyKind::Boss:
        enemy.hp = 460;
        break;
    case EnemyKind::Heavy:
        enemy.hp = 100;
        break;
    case EnemyKind::Rock:
        enemy.hp = 35;
        break;
    case EnemyKind::Gabu:
        enemy.hp = 44;
        break;
    default:
        enemy.hp = ScoutBaseHp;
        break;
    }

    enemy.hp *= 1 + .2f * std::min(9, stage - 1);
    enemy.maxHp = enemy.hp;
    enemies.push_back(enemy);
}

void Game::spawnWave() {
    ++wave;
    constexpr int Rows = 3;
    constexpr std::array FrontCenterEnemies{EnemyKind::Heavy, EnemyKind::Gabu, EnemyKind::Heavy, EnemyKind::Gabu};
    constexpr std::array FrontLeftEnemies{EnemyKind::Scout, EnemyKind::Ricochet, EnemyKind::SplittingRicochet, EnemyKind::Rock};
    const int columns = WaveEnemyCounts[wave - 1] / Rows;
    const float columnSpacing = static_cast<float>(Width) / (columns + 1);
    for (int row = 0; row < Rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            EnemyKind kind = EnemyKind::Scout;
            if (row == 0) {
                if (column == 0) kind = FrontLeftEnemies[wave - 1];
                if (column == columns / 2) kind = FrontCenterEnemies[wave - 1];
                if (wave == 4) {
                    if (column == 1) kind = EnemyKind::Ricochet;
                    if (column == columns - 2) kind = EnemyKind::SplittingRicochet;
                }
            }
            spawnEnemy(kind, {columnSpacing * (column + 1), Top - 34.f - row * 60.f});
            enemies.back().nextShot += row * .28f + column * .12f;
        }
    }
}

void Game::spawnBoss() {
    wave = WavesPerStage;
    spawnEnemy(EnemyKind::Boss, {Width / 2, Top + 40});
    bossSpawned = true;
}

void Game::beginBossWarning() {
    wave = WavesPerStage;
    bossWarningRemaining = BossWarningDuration;
    // 警告演出中に前のウェーブの弾が自機へ命中しないようにする。
    bullets.clear();
}

void Game::fireRicochet(Vec muzzle, float side, BulletMotion motion, std::optional<float> fixedAngle) {
    Bullet bullet;
    bullet.p = muzzle;
    float angle;
    if (fixedAngle) {
        angle = *fixedAngle;
    } else {
        const float wallX = side < 0 ? bullet.radius : Width - bullet.radius;
        // 最初の壁に続いて反対側の壁にも画面内で届くよう、角度を浅くする。
        const float availableDrop = std::max(0.f, bottom() - bullet.p.y - RicochetBottomMargin);
        const float wallTravel = std::abs(wallX - bullet.p.x) + Width;
        const float maxAngle = clamp(std::atan2(availableDrop, wallTravel), RicochetMinAngle, RicochetMaxAngle);
        const float minAngle = std::max(RicochetMinAngle, maxAngle - RicochetAngleSpread);
        angle = minAngle + (maxAngle - minAngle) * random();
    }
    bullet.velocity = Vec{side * std::cos(angle), std::sin(angle)} * RicochetLaunchSpeed;
    bullet.motion = motion;
    bullet.energy = 6.f;
    bullets.push_back(bullet);
}

void Game::enemyFire(Enemy& enemy) {
    if (enemy.kind == EnemyKind::Boss) {
        // 正面の弾幕を休んでいる間も、背後に回った自機には迎撃弾を撃つ。
        if (enemy.targetBehind(player)) {
            enemy.bossRicochetLeftShots = enemy.bossRicochetRightShots = 0;
            const Vec origin = enemy.rearMuzzle();
            const Vec offset = player - origin;
            const float aim = std::atan2(offset.y, offset.x);
            for (int i = -2; i <= 2; ++i) {
                const float angle = aim + i * .16f;
                Bullet bullet;
                bullet.p = origin;
                bullet.velocity = {std::cos(angle) * 310, std::sin(angle) * 310};
                bullets.push_back(bullet);
            }
            return;
        }

        // 弾幕の合間に射撃を休み、プレイヤーの反撃時間を作る。
        if (enemy.bossResting()) {
            enemy.bossRicochetLeftShots = enemy.bossRicochetRightShots = 0;
            return;
        }

        if (enemy.bossSpiralPattern()) {
            // 同じ曲線を後続の弾がたどり、4本の回転しながら広がる弾列を作る。
            for (int arm = 0; arm < BossSpiralArms; ++arm) {
                Bullet bullet;
                bullet.motion = BulletMotion::Spiral;
                bullet.spiralCenter = enemy.p;
                bullet.spiralStartAngle = arm * (2 * Pi / BossSpiralArms);
                placeSpiralBullet(bullet);

                // 連射をまたいで数え、5発目ごとに吸収できない岩弾を混ぜる。
                enemy.spiralBulletCount = (enemy.spiralBulletCount + 1) % BossSpiralRockInterval;
                if (enemy.spiralBulletCount == 0) {
                    bullet.rock = true;
                    bullet.radius = 10;
                    bullet.damage = 20;
                }
                bullets.push_back(bullet);
            }
            // 渦状弾幕と並行して左へ10連射し、少し遅れて右へも10連射する。
            if (enemy.age >= enemy.nextBossRicochetBurst) {
                if (enemy.bossRicochetLeftShots == 0 && enemy.bossRicochetRightShots == 0) {
                    const float remaining = BossAttackDuration - enemy.bossAttackTime();
                    const float burstDuration = BossRicochetDirectionDelay +
                        BossRicochetBurstShots * BossSpiralShotInterval;
                    if (remaining < burstDuration)
                        return;
                    enemy.bossRicochetRightStart = enemy.age + BossRicochetDirectionDelay;
                }
                if (enemy.bossRicochetLeftShots < BossRicochetBurstShots) {
                    fireRicochet(enemy.p + Vec{-70, 30}, -1.f, BulletMotion::Ricochet, BossRicochetAngle);
                    ++enemy.bossRicochetLeftShots;
                }
                if (enemy.age >= enemy.bossRicochetRightStart && enemy.bossRicochetRightShots < BossRicochetBurstShots) {
                    fireRicochet(enemy.p + Vec{70, 30}, 1.f, BulletMotion::Ricochet, BossRicochetAngle);
                    ++enemy.bossRicochetRightShots;
                }
                if (enemy.bossRicochetLeftShots == BossRicochetBurstShots && enemy.bossRicochetRightShots == BossRicochetBurstShots) {
                    enemy.bossRicochetLeftShots = enemy.bossRicochetRightShots = 0;
                    enemy.nextBossRicochetBurst = enemy.age + BossRicochetBurstPause;
                }
            }
            return;
        }

        for (int i = 0; i < 17; ++i) {
            float angle = Pi / 2 + (i - 8) * .072f + std::sin(enemy.age * 2) * .16f;
            Bullet bullet;
            bullet.p = enemy.p + Vec{0, 55};
            bullet.velocity = {std::cos(angle) * 185, std::sin(angle) * 185};
            bullets.push_back(bullet);
        }

        if (static_cast<int>(enemy.age * 2) % 3 == 0) {
            Bullet rock;
            rock.p = enemy.p + Vec{45, 45};
            rock.rock = true;
            rock.radius = 13;
            rock.velocity = unit(player - rock.p) * 165;
            rock.damage = 22;
            bullets.push_back(rock);
        }

        return;
    }

    const bool splits = enemy.kind == EnemyKind::SplittingRicochet;
    if (splits || enemy.kind == EnemyKind::Ricochet) {
        const bool launchRicochet = enemy.nextShotIsRicochet;
        enemy.nextShotIsRicochet = !launchRicochet;
        if (launchRicochet) {
            const float side = enemy.nextRicochetToRight ? 1.f : -1.f;
            fireRicochet(enemy.nextRicochetMuzzle(), side,
                         splits ? BulletMotion::SplittingRicochet : BulletMotion::Ricochet);
            enemy.nextRicochetToRight = !enemy.nextRicochetToRight;
            return;
        }
    }

    bool heavy = enemy.kind == EnemyKind::Heavy;
    bool rock = enemy.kind == EnemyKind::Rock;
    int amount = heavy ? 9 : rock ? 1 : 3;
    float aim = std::atan2(player.y - enemy.p.y, player.x - enemy.p.x);

    for (int i = 0; i < amount; ++i) {
        float angle = aim + (i - (amount - 1) * .5f) * (heavy ? .09f : .15f);
        Bullet bullet;
        bullet.p = enemy.p + Vec{0, 18};
        bullet.velocity = {std::cos(angle) * 195, std::sin(angle) * 195};
        bullet.rock = rock;

        if (rock) {
            bullet.radius = 13;
            bullet.damage = 22;
        } else if (heavy) {
            bullet.radius = 5;
            bullet.energy = 4;
            bullet.damage = 11;
        }

        bullets.push_back(bullet);
    }
}

void Game::updateEnemies(float dt) {
    auto hazard = activeGimmick();
    Vec center = hazardPosition();

    for (auto& enemy : enemies) {
        if (!enemy.alive) continue;

        enemy.age += dt;
        bool boss = enemy.kind == EnemyKind::Boss;

        if (boss) {
            enemy.p.y = std::min(Top + 135.f, enemy.p.y + 85 * dt);
            // 渦状弾幕を撃つ間は中央で静止し、前後の休止中に横移動の幅を滑らかに変える。
            const float cycle = enemy.bossPatternTime();
            const float approach = clamp((cycle - BossAttackDuration) / BossFanRestDuration, 0.f, 1.f);
            const float depart = clamp((BossPatternCycle - cycle) / BossSpiralRestDuration, 0.f, 1.f);
            enemy.p.x = Width / 2 + std::sin(enemy.age * .7f) * 140 * (1.f - approach * depart);
            if (enemy.age >= enemy.nextShot) {
                const bool spiral = enemy.bossSpiralPattern();
                const bool resting = enemy.bossResting();
                const bool rearAttack = enemy.targetBehind(player);
                enemyFire(enemy);
                enemy.nextShot = enemy.age + (spiral && !resting && !rearAttack ? BossSpiralShotInterval : BossShotInterval);
                // 渦状弾幕後の休止が明けるタイミングで通常弾幕をすぐに再開する。
                if (spiral && resting && !rearAttack)
                    enemy.nextShot = std::min(enemy.nextShot, enemy.age + BossPatternCycle - cycle);
            }
        } else {
            // 画面上から登場し、その後は横に揺れながら攻撃を続ける。
            const bool entering = enemy.age < EnemyEntryDuration;
            if (entering) enemy.p.y += 190 * dt;

            if (hazard == Gimmick::Gravity) {
                enemy.p.y += (center.y - enemy.p.y) * dt * .24f;
                enemy.anchorX += (center.x - enemy.anchorX) * dt * .24f;
            }

            enemy.p.x = enemy.anchorX + std::sin(enemy.age * 1.7f + enemy.id) * 20;

            // 登場後は戦闘エリア内にとどめる。
            if (!entering) {
                const float radius = enemyRadius(enemy.kind);
                enemy.p.y = clamp(enemy.p.y, Top + radius, bottom() - radius);
            }

            if (enemy.age >= enemy.nextShot) {
                enemyFire(enemy);
                enemy.nextShot += enemy.kind == EnemyKind::Heavy ? 1.35f : 2.f;
            }
        }

        if (length(enemy.p - player) < (boss ? 65.f : 27.f) && !barrierActive) hurt(22);
    }
}

void Game::updateGimmick() {
    if (clock < nextHazard) return;

    switch (activeGimmick()) {
    case Gimmick::Meteors: {
        Bullet meteor;
        meteor.p = {random() * Width, Top - 26};
        meteor.velocity = {-80, 280};
        meteor.rock = true;
        meteor.radius = 15;
        meteor.damage = 22;
        bullets.push_back(meteor);
        nextHazard = clock + .48f;
        break;
    }
    case Gimmick::Crossfire: {
        Vec origin = hazardPosition();
        Bullet bullet;
        bullet.p = origin;
        bullet.velocity = unit(player - origin) * 175;
        bullet.crossfire = true;
        bullet.energy = 5;
        bullets.push_back(bullet);

        // 自機を狙う弾に加え、砲台から最も近い敵にも一発撃つ。
        const Enemy* target = nullptr;
        float nearest = Width * 2;
        for (const auto& enemy : enemies) {
            if (!enemy.alive) continue;
            float distance = length(enemy.p - origin);
            if (distance >= nearest) continue;
            target = &enemy;
            nearest = distance;
        }

        if (target) {
            bullet.velocity = unit(target->p - origin) * 175;
            bullets.push_back(bullet);
        }

        nextHazard = clock + 1.15f;
        break;
    }
    default:
        break;
    }
}

void Game::damageEnemy(Enemy& enemy, float damage, int effect) {
    enemy.hp -= damage;
    burst(enemy.p, effect, 9);
    if (enemy.hp > 0) return;

    enemy.alive = false;
    ++stats.kills;
    bool boss = enemy.kind == EnemyKind::Boss;
    burst(enemy.p, 2, boss ? 100 : 24);
    shake = boss ? .8f : .12f;
    if (enemy.kind == EnemyKind::Gabu && !skillUnlocked) wrecks.push_back({enemy.p});

    if (!boss) return;

    clearDelay = 1.6f;
    // ボス撃破で戦闘を終了する。走査中の参照を保つため、ここでは消滅フラグだけを立てる。
    for (auto& bullet : bullets) bullet.alive = false;
    for (auto& other : enemies) other.alive = false;
    for (auto& shot : shots) shot.alive = false;
    for (auto& wreck : wrecks) wreck.alive = false;
    stopActions();
}

void Game::hurt(float damage) {
    if (invulnerable > 0 || clearDelay >= 0 || damage <= 0) return;

    charge = 0;
    charging = false;
    hp = std::max(0.f, hp - damage);
    invulnerable = .7f;
    flash = .12f;
    shake = .25f;
    burst(player, 2, 18);
}

void Game::burst(Vec p, int kind, int count) {
    for (int i = 0; i < count && particles.size() < 1600; ++i) {
        float angle = random() * 2 * Pi, speed = 40 + random() * 210;
        float life = .2f + random() * .5f;
        particles.push_back({p, {std::cos(angle) * speed, std::sin(angle) * speed}, life, life, kind});
    }
}

void Game::complete() {
    phase = Phase::Clear;
    stopActions();
    if (!bossTest)
        profile.stage = std::min(99999, stage + 1);
}

} // namespace boa
