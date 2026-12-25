#include <fcitx-utils/event.h>
#include <ctime>
/*
 * Copyright 2026 Cedryu Type Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "cedryu_core.h"

#include <fcitx-config/configuration.h>
#include <fcitx-config/iniparser.h>
#include <fcitx-config/option.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx/addonfactory.h>
#include <fcitx/addonmanager.h>
#include <fcitx/candidatelist.h>
#include <fcitx/inputcontext.h>
#include <fcitx/surroundingtext.h>
#include <fcitx/inputcontextproperty.h>
#include <fcitx/inputmethodengine.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>
#include <fcitx/text.h>
#include <fcitx/userinterface.h>

#include <algorithm>
#include <memory>
#include <string>

static std::string utf8TailBeforeCursor(const std::string &text, size_t cursorChars, size_t maxChars) {
    if (maxChars == 0 || cursorChars == 0 || text.empty()) return {};
    if (maxChars > 64) maxChars = 64;
    size_t ring[64]{};
    size_t count = 0, i = 0;
    while (i < text.size() && count < cursorChars) {
        ring[count % maxChars] = i;
        unsigned char c = static_cast<unsigned char>(text[i]);
        size_t step = (c < 0x80) ? 1 : (c < 0xE0) ? 2 : (c < 0xF0) ? 3 : 4;
        if (i + step > text.size()) break;
        i += step;
        ++count;
    }
    if (count == 0) return {};
    size_t startByte = ring[(count - std::min(count, maxChars)) % maxChars];
    return text.substr(startByte, i - startByte);
}

FCITX_CONFIGURATION(
    CedryuConfig,
    fcitx::Option<bool> verticalCandidateList{
        this, "VerticalCandidateList", "直式候選字視窗（預設開啟）/ Vertical Candidate List", true};
    fcitx::Option<bool> autoSwitchEnglish{
        this, "AutoSwitchEnglish", "自動切換英文（免按 Shift）/ Auto-switch English", true};
    fcitx::Option<bool> enableAutocomplete{
        this, "EnableAutocomplete", "英文自動補全與快捷詞（Tab）/ Autocomplete & Snippets", true};
    fcitx::Option<bool> enableTypoCorrection{
        this, "EnableTypoCorrection", "英文拼字自動糾錯（Tab）/ Smart Typo Correction", true};
    fcitx::Option<bool> smartPunctuation{
        this, "SmartPunctuation", "中文語境自動全形標點（? ! : ( ) [ ]）/ Smart Punctuation", true};
    fcitx::Option<bool> smartHelpers{
        this, "SmartHelpers", "智慧小幫手（日期時間、=算式計算）/ Smart Date & Calc Helpers", true};
    fcitx::Option<bool> autoSpaceZhEn{
        this, "AutoSpaceZhEn", "中英混排自動補空白（盤古之白）/ Auto-space ZH & EN", false};
    fcitx::Option<bool> enableQuickPunctuation{
        this, "EnableQuickPunctuation", "Ctrl + 符號快速全形標點 / Quick Full-Width Punctuation", true};
    fcitx::Option<int, fcitx::IntConstrain> candidatePageSize{
        this, "CandidatePageSize", "每頁候選字數 / Candidates per Page", 9, fcitx::IntConstrain(5, 9)};
    fcitx::Option<int, fcitx::IntConstrain> feedbackThreshold{
        this, "FeedbackThreshold", "Tab 記憶學習門檻 / Tab Learning Threshold", 2, fcitx::IntConstrain(1, 5)};
);

namespace {

constexpr char kConfigFile[] = "conf/cedryu_type.conf";

struct SessionDel { void operator()(CedryuSession *s) const { cedryu_session_free(s); } };
struct OutputDel { void operator()(CedryuOutput *o) const { cedryu_output_free(o); } };

class CedryuState : public fcitx::InputContextProperty {
public:
    CedryuState() : session_(cedryu_session_new()) {}
    CedryuSession *session() const { return session_.get(); }
    void reset() { cedryu_session_reset(session_.get()); }
private:
    std::unique_ptr<CedryuSession, SessionDel> session_;
};

void applyOutput(fcitx::InputContext *ic, fcitx::FactoryFor<CedryuState> *factory,
                 const CedryuOutput *out, int pageSize, bool verticalList);

class CedryuCandidateWord : public fcitx::CandidateWord {
public:
    CedryuCandidateWord(std::string raw, size_t idx,
                        fcitx::FactoryFor<CedryuState> *factory, int pageSize,
                        bool verticalList)
        : idx_(idx), factory_(factory), pageSize_(pageSize), verticalList_(verticalList) {
        auto tab = raw.find('\t');
        if (tab != std::string::npos) {
            setText(fcitx::Text(raw.substr(0, tab)));
            setComment(fcitx::Text(raw.substr(tab + 1)));
        } else {
            setText(fcitx::Text(std::move(raw)));
        }
    }

    void select(fcitx::InputContext *ic) const override {
        auto *state = ic->propertyFor(factory_);
        std::unique_ptr<CedryuOutput, OutputDel> out(cedryu_select_candidate(state->session(), idx_));
        if (out && out->handled) {
            applyOutput(ic, factory_, out.get(), pageSize_, verticalList_);
        }
    }
private:
    size_t idx_;
    fcitx::FactoryFor<CedryuState> *factory_;
    int pageSize_;
    bool verticalList_;
};

void applyOutput(fcitx::InputContext *ic, fcitx::FactoryFor<CedryuState> *factory,
                 const CedryuOutput *out, int pageSize, bool verticalList) {
    if (out->commit_text && out->commit_text[0] != '\0') {
        ic->commitString(out->commit_text);
    }

    auto &panel = ic->inputPanel();
    panel.reset();

    if (out->preedit_text && out->preedit_text[0] != '\0') {
        fcitx::Text preedit(out->preedit_text, fcitx::TextFormatFlag::Underline);
        int cursor = (out->cursor_pos >= 0) ? out->cursor_pos : static_cast<int>(preedit.textLength());
        preedit.setCursor(cursor);

        if (ic->capabilityFlags().test(fcitx::CapabilityFlag::Preedit)) {
            panel.setClientPreedit(preedit);
        } else {
            panel.setPreedit(preedit);
        }

        if (out->candidate_count > 0 && out->candidates) {
            int clamped = std::clamp(pageSize, 5, 9);
            auto list = std::make_unique<fcitx::CommonCandidateList>();
            list->setPageSize(clamped);
            list->setLayoutHint(verticalList ? fcitx::CandidateLayoutHint::Vertical
                                             : fcitx::CandidateLayoutHint::Horizontal);
            fcitx::KeyList selKeys;
            for (int i = 0; i < clamped; ++i) {
                selKeys.emplace_back(static_cast<fcitx::KeySym>(FcitxKey_1 + i));
            }
            list->setSelectionKey(selKeys);
            size_t added = 0;
            for (size_t i = 0; i < out->candidate_count; ++i) {
                if (out->candidates[i] && out->candidates[i][0] != '\0') {
                    list->append(std::make_unique<CedryuCandidateWord>(
                        out->candidates[i], i, factory, clamped, verticalList));
                    ++added;
                }
            }
            int highlight = (added > 0 && out->candidate_cursor >= 0)
                                ? std::min(out->candidate_cursor, static_cast<int>(added - 1))
                                : 0;
            list->setGlobalCursorIndex(highlight);
            panel.setCandidateList(std::move(list));
        }
    }

    ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
    ic->updatePreedit();
}

class CedryuEngine : public fcitx::InputMethodEngineV2 {
public:
    explicit CedryuEngine(fcitx::Instance *instance)
        : instance_(instance),
          factory_([](fcitx::InputContext &) { return new CedryuState(); }) {
        reloadConfig();
        instance_->inputContextManager().registerProperty("cedryuState", &factory_);
    }

    const fcitx::Configuration *getConfig() const override { return &config_; }

    void setConfig(const fcitx::RawConfig &config) override {
        config_.load(config, true);
        fcitx::safeSaveAsIni(config_, kConfigFile);
        syncRustConfig();
        cedryu_reload_user_data();
    }

    const fcitx::Configuration *getConfigForInputMethod(
        const fcitx::InputMethodEntry &entry) const override {
        FCITX_UNUSED(entry);
        return &config_;
    }

    void setConfigForInputMethod(const fcitx::InputMethodEntry &entry,
                                 const fcitx::RawConfig &config) override {
        FCITX_UNUSED(entry);
        setConfig(config);
    }

    void reloadConfig() override {
        fcitx::readAsIni(config_, kConfigFile);
        syncRustConfig();
        cedryu_reload_user_data();
    }

    void keyEvent(const fcitx::InputMethodEntry &entry, fcitx::KeyEvent &keyEvent) override {
        FCITX_UNUSED(entry);
        auto *ic = keyEvent.inputContext();
        if (keyEvent.isRelease()) {
            const auto sym = keyEvent.key().sym();
            if ((sym == FcitxKey_Control_L || sym == FcitxKey_Control_R) &&
                pendingCommitIc_.get() == ic && !pendingCommitText_.empty()) {
                scheduleDeferredCommit(ic, 10000ULL);
            }
            return;
        }

        const auto &key = keyEvent.key();
        if (key.isModifier() ||
            key.states().test(fcitx::KeyState::Alt) ||
            key.states().test(fcitx::KeyState::Super)) {
            return;
        }

        const bool ctrl = key.states().test(fcitx::KeyState::Ctrl);
        uint32_t kind = CEDRYU_KEY_CHAR;
        uint32_t cp = 0;

        if (key.check(FcitxKey_BackSpace)) kind = CEDRYU_KEY_BACKSPACE;
        else if (key.check(FcitxKey_Return) || key.check(FcitxKey_KP_Enter)) kind = CEDRYU_KEY_ENTER;
        else if (key.check(FcitxKey_Tab)) kind = CEDRYU_KEY_TAB;
        else if (key.check(FcitxKey_space)) kind = CEDRYU_KEY_SPACE;
        else if (key.check(FcitxKey_Escape)) kind = CEDRYU_KEY_ESCAPE;
        else if (key.check(FcitxKey_Left)) kind = CEDRYU_KEY_LEFT;
        else if (key.check(FcitxKey_Right)) kind = CEDRYU_KEY_RIGHT;
        else if (key.check(FcitxKey_Up)) kind = CEDRYU_KEY_UP;
        else if (key.check(FcitxKey_Down)) kind = CEDRYU_KEY_DOWN;
        else if (key.check(FcitxKey_Page_Up)) kind = CEDRYU_KEY_PAGE_UP;
        else if (key.check(FcitxKey_Page_Down)) kind = CEDRYU_KEY_PAGE_DOWN;
        else {
            cp = fcitx::Key::keySymToUnicode(key.sym());
            if (cp == 0) return;
        }

        if (!ctrl && pendingCommitIc_.get() == ic && !pendingCommitText_.empty()) {
            flushPendingCommit();
        }
        auto *state = ic->propertyFor(&factory_);
        cedryu_session_set_app(state->session(), ic->program().c_str());
        if (!ctrl && ic->capabilityFlags().test(fcitx::CapabilityFlag::SurroundingText)) {
            const auto &st = ic->surroundingText();
            if (st.isValid()) {
                unsigned int caret = std::min(st.cursor(), st.anchor());
                std::string before = utf8TailBeforeCursor(st.text(), caret, 16);
                cedryu_session_set_surrounding(state->session(), before.c_str());
            }
        }
        std::unique_ptr<CedryuOutput, OutputDel> out(
            cedryu_process_key(state->session(), kind, cp, ctrl));
        if (!out || !out->handled) return;

        keyEvent.filterAndAccept();
        if (ctrl && out->commit_text && out->commit_text[0] != '\0') {
            if (pendingCommitIc_.get() != ic) {
                flushPendingCommit();
                pendingCommitIc_ = ic->watch();
            }
            if (pendingCommitTimer_) {
                pendingCommitTimer_->setEnabled(false);
            }
            pendingCommitText_ += out->commit_text;
            if (out->preedit_text && out->preedit_text[0] != '\0') {
                char *saved = out->commit_text;
                out->commit_text = nullptr;
                applyOutput(ic, &factory_, out.get(),
                            config_.candidatePageSize.value(),
                            config_.verticalCandidateList.value());
                out->commit_text = saved;
            } else {
                showPendingPreedit(ic);
            }
        } else {
            applyOutput(ic, &factory_, out.get(),
                        config_.candidatePageSize.value(),
                        config_.verticalCandidateList.value());
        }
    }

    void reset(const fcitx::InputMethodEntry &entry, fcitx::InputContextEvent &event) override {
        FCITX_UNUSED(entry);
        auto *ic = event.inputContext();
        if (pendingCommitIc_.get() == ic) {
            if (pendingCommitTimer_) pendingCommitTimer_->setEnabled(false);
            pendingCommitText_.clear();
        }
        ic->propertyFor(&factory_)->reset();
        ic->inputPanel().reset();
        ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
        ic->updatePreedit();
    }

    void deactivate(const fcitx::InputMethodEntry &entry, fcitx::InputContextEvent &event) override {
        reset(entry, event);
    }

private:
    void syncRustConfig() const {
        CedryuRuntimeConfig cfg{};
        cfg.vertical_candidate_list = config_.verticalCandidateList.value();
        cfg.auto_switch_english = config_.autoSwitchEnglish.value();
        cfg.enable_autocomplete = config_.enableAutocomplete.value();
        cfg.enable_typo_correction = config_.enableTypoCorrection.value();
        cfg.smart_punctuation = config_.smartPunctuation.value();
        cfg.smart_helpers = config_.smartHelpers.value();
        cfg.auto_space_zh_en = config_.autoSpaceZhEn.value();
        cfg.enable_quick_punctuation = config_.enableQuickPunctuation.value();
        cfg.candidate_page_size = static_cast<uint32_t>(config_.candidatePageSize.value());
        cfg.feedback_threshold = static_cast<uint32_t>(config_.feedbackThreshold.value());
        cedryu_set_config(cfg);
    }

    void flushPendingCommit() {
        if (pendingCommitTimer_) {
            pendingCommitTimer_->setEnabled(false);
        }
        if (auto *target = pendingCommitIc_.get(); target && !pendingCommitText_.empty()) {
            std::string text = std::move(pendingCommitText_);
            pendingCommitText_.clear();
            target->inputPanel().reset();
            target->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
            target->updatePreedit();
            target->commitString(text);
        } else {
            pendingCommitText_.clear();
        }
    }

    void showPendingPreedit(fcitx::InputContext *ic) {
        auto &panel = ic->inputPanel();
        panel.reset();
        fcitx::Text preedit(pendingCommitText_, fcitx::TextFormatFlag::Underline);
        preedit.setCursor(static_cast<int>(preedit.textLength()));
        if (ic->capabilityFlags().test(fcitx::CapabilityFlag::Preedit)) {
            panel.setClientPreedit(preedit);
        } else {
            panel.setPreedit(preedit);
        }
        ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
        ic->updatePreedit();
    }

    void scheduleDeferredCommit(fcitx::InputContext *ic, uint64_t delayUsec) {
        pendingCommitIc_ = ic->watch();
        struct timespec ts {};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        uint64_t targetUsec = static_cast<uint64_t>(ts.tv_sec) * 1000000ULL +
                              static_cast<uint64_t>(ts.tv_nsec) / 1000ULL + delayUsec;
        pendingCommitTimer_ = instance_->eventLoop().addTimeEvent(
            CLOCK_MONOTONIC, targetUsec, 1000,
            [this](fcitx::EventSourceTime *event, uint64_t) {
                if (event) event->setEnabled(false);
                flushPendingCommit();
                return true;
            });
    }

    fcitx::Instance *instance_;
    CedryuConfig config_;
    fcitx::FactoryFor<CedryuState> factory_;
    fcitx::TrackableObjectReference<fcitx::InputContext> pendingCommitIc_;
    std::string pendingCommitText_;
    std::unique_ptr<fcitx::EventSourceTime> pendingCommitTimer_;
};

class CedryuEngineFactory : public fcitx::AddonFactory {
public:
    fcitx::AddonInstance *create(fcitx::AddonManager *manager) override {
        return new CedryuEngine(manager->instance());
    }
};

} // namespace

FCITX_ADDON_FACTORY(CedryuEngineFactory);
