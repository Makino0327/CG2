#pragma once
#include <cstdint>
#include <algorithm>
#include <functional>
#include <limits>

// 散弾の見た目はデータで渡し、弾の生成資源を銃に所有させない。
struct ScatterShot {
    std::int32_t pelletCount = 5;
    float spreadAngle = 0.34f;
    float randomSpreadAngle = 0.08f;
    float minSpeedScale = 0.85f;
    float maxSpeedScale = 1.08f;
};
struct GunTrigger { bool pressed; bool triggered; };
struct GunFireContext {
    std::function<bool(float)> emitBullet;
    std::function<bool(const ScatterShot&)> emitScatter;
};

// 弾薬とリロードの規則は共通化し、射撃方法だけを派生クラスで切り替える。
class Gun {
public:
    virtual ~Gun() = default;
    virtual bool TryFire(const GunTrigger& trigger, const GunFireContext& context) = 0;
    // 単発の銃は継続入力の状態を持たないため、既定の解除処理は不要。
    virtual void ResetTrigger() {}
    std::int32_t GetAmmo() const { return ammo_; }
    std::int32_t GetMaxAmmo() const { return capacity_; }
    std::int32_t GetReserveAmmo() const { return reserve_; }
    std::int32_t GetReloadTimer() const { return reloadTimer_; }
    bool IsReloading() const { return state_->IsReloading(); }
    void SetUnlimitedReserve(bool enabled) { unlimitedReserve_ = enabled; }
#ifdef _DEBUG
    bool HasDebugUnlimitedAmmo() const { return debugUnlimitedAmmo_; }
    void SetDebugUnlimitedAmmo(bool enabled) {
        debugUnlimitedAmmo_ = enabled;
        // 無限弾薬を有効にしたら、進行中のリロードを中断してすぐ撃てるようにする。
        if (enabled) { CancelReload(); }
    }
#endif
    void AddReserveAmmo(std::int32_t rounds) {
        // 不正な補給と整数の上限超過を防ぎ、残弾を非負に保つ。
        if (rounds > 0) { reserve_ += (std::min)(rounds, (std::numeric_limits<std::int32_t>::max)()-reserve_); }
    }
    // 装填の開始・継続・中断は、現在の銃の状態が受け付ける。
    void StartReload() {
#ifdef _DEBUG
        if (debugUnlimitedAmmo_) { return; }
#endif
        state_->StartReload(*this);
    }
    void UpdateReload() { state_->Update(*this); }
    void CancelReload() { state_->CancelReload(*this); }
    void RefillMagazine() {
        // 自動展示の周回開始など、明示的な補充だけを受け付ける。
        ammo_ = capacity_;
        CancelReload();
        ResetTrigger();
    }
protected:
    Gun(std::int32_t capacity, std::int32_t ammo, std::int32_t reserve, std::int32_t reloadDuration)
        // 派生クラスが設定を追加しても、弾数と装填時間の不変条件を守る。
        : capacity_((std::max)(1,capacity)), ammo_(std::clamp(ammo,0,capacity_)),
          reserve_((std::max)(0,reserve)), reloadDuration_((std::max)(1,reloadDuration)) {}
    template<class Emit> bool Fire(Emit&& emit) {
#ifdef _DEBUG
        // 弾倉も予備弾も消費せず、射撃方法や連射間隔は各銃の処理に任せる。
        if (debugUnlimitedAmmo_) { return emit(); }
#endif
        if (!state_->PrepareFire(*this)) { return false; }
        // 弾を生成できた射撃だけを消費し、散弾も一回として数える。
        if (!emit()) { return false; }
        --ammo_;
        return true;
    }
private:
    // 射撃方式の派生クラスとは別に、各銃の装填状態を保持する。
    class ReloadState {
    public:
        virtual ~ReloadState() = default;
        virtual bool IsReloading() const { return false; }
        virtual bool PrepareFire(Gun&) const { return false; }
        virtual void StartReload(Gun&) const {}
        virtual void Update(Gun&) const {}
        virtual void CancelReload(Gun&) const {}
    };
    class ReadyState final : public ReloadState {
    public:
        bool PrepareFire(Gun& owner) const override {
            if (owner.ammo_ > 0) { return true; }
            StartReload(owner);
            return false;
        }
        void StartReload(Gun& owner) const override {
            if (owner.ammo_ >= owner.capacity_ || (!owner.unlimitedReserve_ && owner.reserve_ <= 0)) { return; }
            owner.reloadTimer_ = owner.reloadDuration_;
            owner.ChangeState<ReloadingState>();
        }
    };
    class ReloadingState final : public ReloadState {
    public:
        bool IsReloading() const override { return true; }
        void Update(Gun& owner) const override {
            if (--owner.reloadTimer_ > 0) { return; }
            const std::int32_t rounds = owner.unlimitedReserve_ ? owner.capacity_ - owner.ammo_ :
                (std::min)(owner.capacity_ - owner.ammo_, owner.reserve_);
            owner.ammo_ += rounds;
            if (!owner.unlimitedReserve_) { owner.reserve_ -= rounds; }
            // 装填完了をこの状態が判断し、射撃可能な状態へ戻す。
            owner.ChangeState<ReadyState>();
        }
        void CancelReload(Gun& owner) const override {
            owner.reloadTimer_ = 0;
            owner.ChangeState<ReadyState>();
        }
    };
    template<class T> static const ReloadState& GetState() { static const T sTate; return sTate; }
    template<class T> void ChangeState() { state_ = &GetState<T>(); }
    const ReloadState* state_ = &GetState<ReadyState>();
    std::int32_t capacity_;
    std::int32_t ammo_;
    std::int32_t reserve_;
    std::int32_t reloadDuration_;
    std::int32_t reloadTimer_ = 0;
    bool unlimitedReserve_ = false;
#ifdef _DEBUG
    bool debugUnlimitedAmmo_ = false;
#endif
};

class Handgun final : public Gun {
public:
    Handgun() : Gun(7,7,10,70) {}
    // クリックの立ち上がりにだけ、通常弾を一発生成する。
    bool TryFire(const GunTrigger& trigger, const GunFireContext& context) override {
        return trigger.triggered && context.emitBullet && Fire([&] { return context.emitBullet(0.0f); });
    }
};

class AssaultRifle final : public Gun {
public:
    AssaultRifle() : Gun(30,0,0,110) {}
    bool TryFire(const GunTrigger& trigger, const GunFireContext& context) override {
        // 押し続けている間だけ連射し、成功した射撃ごとに反動を増やす。
        if (cooldown_ > 0) { --cooldown_; }
        bool fired = false;
        if (trigger.pressed && cooldown_ == 0 && context.emitBullet) {
            const float spread = (std::min)(0.08f, static_cast<float>(continuousShots_)*0.008f);
            fired = Fire([&] { return context.emitBullet(spread); });
        // ライフルは1発ごとに次の射撃までフレームを空ける。
        constexpr std::int32_t kRifleShotIntervalFrames = 6;

            if (fired) { ++continuousShots_; cooldown_ = kRifleShotIntervalFrames; }
        }
        if (!trigger.pressed) { continuousShots_ = 0; }
        return fired;
    }
    void ResetTrigger() override { cooldown_ = continuousShots_ = 0; }
private:
    std::int32_t cooldown_ = 0;
    std::int32_t continuousShots_ = 0;
};

class Shotgun final : public Gun {
public:
    Shotgun() : Gun(6,0,0,95) {}
    // 一度のクリックで散弾を生成し、弾薬は一発だけ消費する。
    bool TryFire(const GunTrigger& trigger, const GunFireContext& context) override {
        return trigger.triggered && context.emitScatter && Fire([&] { return context.emitScatter(pattern_); });
    }
private:
    ScatterShot pattern_{};
};
