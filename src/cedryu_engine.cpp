/*
 * Copyright 2026 Cedryu Type Contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "cedryu_core.h"

#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx/addonfactory.h>
#include <fcitx/addonmanager.h>
#include <fcitx/candidatelist.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputcontextproperty.h>
#include <fcitx/inputmethodengine.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>
#include <fcitx/text.h>
#include <fcitx/userinterface.h>

#include <memory>
#include <string>

namespace {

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

void applyOutput(fcitx::InputContext *ic, fcitx::FactoryFor<CedryuState> *factory, const CedryuOutput *out);

class CedryuCandidateWord : public fcitx::CandidateWord {
public:
    CedryuCandidateWord(std::string text, size_t idx, fcitx::FactoryFor<CedryuState> *factory)
        : fcitx::CandidateWord(fcitx::Text(std::move(text))), idx_(idx), factory_(factory) {}

    void select(fcitx::InputContext *ic) const override {
        auto *state = ic->propertyFor(factory_);
        std::unique_ptr<CedryuOutput, OutputDel> out(cedryu_select_candidate(state->session(), idx_));
        if (out && out->handled) {
            applyOutput(ic, factory_, out.get());
        }
    }
private:
    size_t idx_;
    fcitx::FactoryFor<CedryuState> *factory_;
};

void applyOutput(fcitx::InputContext *ic, fcitx::FactoryFor<CedryuState> *factory, const CedryuOutput *out) {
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
            auto list = std::make_unique<fcitx::CommonCandidateList>();
            list->setPageSize(9);
            fcitx::KeyList selKeys;
            for (int k = FcitxKey_1; k <= FcitxKey_9; ++k) {
                selKeys.emplace_back(static_cast<fcitx::KeySym>(k));
            }
            list->setSelectionKey(selKeys);
            for (size_t i = 0; i < out->candidate_count; ++i) {
                if (out->candidates[i] && out->candidates[i][0] != '\0') {
                    list->append(std::make_unique<CedryuCandidateWord>(out->candidates[i], i, factory));
                }
            }
            list->setGlobalCursorIndex(0);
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
        instance_->inputContextManager().registerProperty("cedryuState", &factory_);
    }

    void keyEvent(const fcitx::InputMethodEntry &entry, fcitx::KeyEvent &keyEvent) override {
        FCITX_UNUSED(entry);
        if (keyEvent.isRelease()) return;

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

        auto *ic = keyEvent.inputContext();
        auto *state = ic->propertyFor(&factory_);
        std::unique_ptr<CedryuOutput, OutputDel> out(
            cedryu_process_key(state->session(), kind, cp, ctrl));
        if (!out || !out->handled) return;

        keyEvent.filterAndAccept();
        applyOutput(ic, &factory_, out.get());
    }

    void reset(const fcitx::InputMethodEntry &entry, fcitx::InputContextEvent &event) override {
        FCITX_UNUSED(entry);
        auto *ic = event.inputContext();
        ic->propertyFor(&factory_)->reset();
        ic->inputPanel().reset();
        ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
        ic->updatePreedit();
    }

    void deactivate(const fcitx::InputMethodEntry &entry, fcitx::InputContextEvent &event) override {
        reset(entry, event);
    }

private:
    fcitx::Instance *instance_;
    fcitx::FactoryFor<CedryuState> factory_;
};

class CedryuEngineFactory : public fcitx::AddonFactory {
public:
    fcitx::AddonInstance *create(fcitx::AddonManager *manager) override {
        return new CedryuEngine(manager->instance());
    }
};

} // namespace

FCITX_ADDON_FACTORY(CedryuEngineFactory);
