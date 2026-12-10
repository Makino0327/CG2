#pragma once
#include <cstdint>

// 課題の実行・クリア表示・再挑戦表示・完了待ちを状態クラスで管理する。
class TutorialFlow {
public:
    // マップのドア番号・表示順に対応するチュートリアルの工程。
    enum Step : std::int32_t { kWalkStep = 1, kKnifeStep, kAmmoStep, kShootingStep, kGrenadeStep, kGeneratorStep, kPortalStep };
    static constexpr std::int32_t kStepCount = kPortalStep;
    static constexpr std::int32_t kClearNoticeFrames = 110; // クリア表示後に次の課題へ進む時間。
    static constexpr std::int32_t kRetryNoticeFrames = 150; // 再挑戦のお知らせを表示する時間。
    static constexpr std::int32_t kFinishFrames = 240; // 完了表示後にタイトルへ戻るまでの時間。
    enum class Notice { kNone, kClear, kDefeated, kFinished };
    void Reset() { *this = TutorialFlow{}; }
    void Update() { ++stepAge_; state_->Update(*this); }
    // 外部は課題の達成や失敗を通知し、次の進行状態は現在の状態が決める。
    void CompleteStep() { state_->CompleteStep(*this); }
    void Finish() { state_->Finish(*this); }
    void ShowRetry(Notice notice) { state_->ShowRetry(*this, notice); }
    std::int32_t GetStep() const { return step_; }
    std::int32_t GetClearedStep() const { return clearedStep_; }
    bool IsAcceptingProgress() const { return state_->IsAcceptingProgress(); }
    bool IsDoorOpen(std::int32_t doorStep) const { return doorStep > 0 && doorStep <= clearedStep_; }
    bool IsStepCleared(std::int32_t step) const { return step <= clearedStep_; }
    bool IsFinished() const { return finished_; }
    bool IsReadyToLeave() const { return readyToLeave_; }
    Notice GetNotice() const { return notice_; }
    std::int32_t GetNoticeFrames() const { return noticeFrames_; }
    std::int32_t GetNoticeDuration() const { return noticeDuration_; }
    std::int32_t GetStepAge() const { return stepAge_; }
private:
    class State {
    public:
        virtual ~State() = default;
        virtual void Update(TutorialFlow&) const {}
        virtual bool IsAcceptingProgress() const { return true; }
        virtual void CompleteStep(TutorialFlow& owner) const {
            if (owner.clearedStep_ >= owner.step_) { return; }
            owner.clearedStep_ = owner.step_;
            owner.ChangeState<ClearState>(Notice::kClear, kClearNoticeFrames);
        }
        virtual void Finish(TutorialFlow& owner) const {
            owner.clearedStep_ = kStepCount;
            owner.finished_ = true;
            owner.ChangeState<FinishingState>(Notice::kFinished, kFinishFrames);
        }
        virtual void ShowRetry(TutorialFlow& owner, Notice notice) const {
            owner.ChangeState<RetryState>(notice, kRetryNoticeFrames);
        }
    };
    class ActiveState final : public State {
    public:
        // 課題の実行中は時間による自動遷移を行わず、達成の通知を待つ。
        void Update(TutorialFlow&) const override {}
    };
    class ClearState final : public State {
    public:
        bool IsAcceptingProgress() const override { return false; }
        void CompleteStep(TutorialFlow&) const override {}
        void ShowRetry(TutorialFlow&, Notice) const override {}
        void Update(TutorialFlow& owner) const override {
            if (--owner.noticeFrames_ == 0) {
                // クリアの表示終了をこの状態自身が判断し、次の課題へ進める。
                owner.step_ = owner.clearedStep_ + 1;
                owner.stepAge_ = 0;
                owner.ChangeState<ActiveState>(Notice::kNone, 0);
            }
        }
    };
    class RetryState final : public State {
    public:
        void Update(TutorialFlow& owner) const override {
            if (--owner.noticeFrames_ == 0) { owner.ChangeState<ActiveState>(Notice::kNone, 0); }
        }
    };
    // 完了後は新しい課題や再挑戦で上書きしない。
    class CompletedState : public State {
    public:
        // 完了後は新しい表示タイマーを進めず、呼び出し側の遷移を待つ。
        void Update(TutorialFlow&) const override {}
        bool IsAcceptingProgress() const override { return false; }
        void CompleteStep(TutorialFlow&) const override {}
        void Finish(TutorialFlow&) const override {}
        void ShowRetry(TutorialFlow&, Notice) const override {}
    };
    class FinishingState final : public CompletedState {
    public:
        void Update(TutorialFlow& owner) const override {
            if (--owner.noticeFrames_ == 0) {
                owner.readyToLeave_ = true;
                owner.ChangeState<CompletedState>(Notice::kNone, 0);
            }
        }
    };
    template<class T> static const State& GetState() { static const T sTate; return sTate; }
    template<class T> void ChangeState(Notice notice, std::int32_t frames) {
        // 表示用の番号は残し、振る舞いの選択には状態オブジェクトを使う。
        state_ = &GetState<T>();
        notice_ = notice;
        noticeFrames_ = frames;
        if (frames > 0) { noticeDuration_ = frames; }
    }
    const State* state_ = &GetState<ActiveState>();
    std::int32_t step_ = kWalkStep;
    std::int32_t clearedStep_ = 0;
    std::int32_t stepAge_ = 0;
    Notice notice_ = Notice::kNone;
    std::int32_t noticeFrames_ = 0;
    std::int32_t noticeDuration_ = 1;
    bool finished_ = false;
    bool readyToLeave_ = false;
};
