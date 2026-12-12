#include "ZalithUtils.hpp"
#include <Geode/modify/EditorUI.hpp>

using namespace zu;

void zu::notify(std::string const& text, NotificationIcon icon) {
    Notification::create(text, icon)->show();
}

namespace {

constexpr char const* ONION_SAVE_KEY = "onion-skin-enabled";

CCSprite* buttonSprite(char const* frame, bool active) {
    auto spr = EditorButtonSprite::createWithSpriteFrameName(
        frame, 1.f, active ? EditorBaseColor::Cyan : EditorBaseColor::Gray
    );
    return spr;
}

}

class $modify(ZUEditorUI, EditorUI) {
    struct Fields {
        bool onionEnabled = false;
        Ref<CCNode> onionLayer;
        OnionResult lastOnion;
        float onionTime = 0.f;
        CCMenuItemSpriteExtra* onionButton = nullptr;
    };

    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;

        m_fields->onionEnabled = Mod::get()->getSavedValue<bool>(ONION_SAVE_KEY, false);
        this->addZUButtons();
        this->schedule(schedule_selector(ZUEditorUI::onionTick), 0.1f);
        this->schedule(schedule_selector(ZUEditorUI::onionAnimTick));
        return true;
    }

    // ---------- buttons (always on mobile, optional on PC) ----------

    void addZUButtons() {
        bool show = GEODE_MOBILE(true) GEODE_DESKTOP(Mod::get()->getSettingValue<bool>("show-buttons-on-pc"));
        if (!show) return;

        auto onionBtn = CCMenuItemSpriteExtra::create(
            buttonSprite("ZU_onionSkinBtn.png"_spr, m_fields->onionEnabled),
            this, menu_selector(ZUEditorUI::onOnionSkinButton)
        );
        onionBtn->setID("onion-skin-button"_spr);
        m_fields->onionButton = onionBtn;

        auto fillBtn = CCMenuItemSpriteExtra::create(
            buttonSprite("ZU_floodFillBtn.png"_spr, true),
            this, menu_selector(ZUEditorUI::onFloodFillButton)
        );
        fillBtn->setID("flood-fill-button"_spr);

        if (auto menu = this->getChildByID("editor-buttons-menu")) {
            menu->addChild(onionBtn);
            menu->addChild(fillBtn);
            menu->updateLayout();
        } else {
            // Fallback if node IDs are missing: our own little menu on the right.
            auto winSize = CCDirector::sharedDirector()->getWinSize();
            auto own = CCMenu::create();
            own->setID("zalithutils-menu"_spr);
            own->setPosition({winSize.width - 24.f, winSize.height / 2.f + 60.f});
            onionBtn->setPosition({0.f, 22.f});
            fillBtn->setPosition({0.f, -22.f});
            own->addChild(onionBtn);
            own->addChild(fillBtn);
            this->addChild(own, 10);
        }
    }

    void onOnionSkinButton(CCObject*) {
        this->toggleOnionSkin();
    }

    void onFloodFillButton(CCObject*) {
        floodFill(this);
    }

    // ---------- keyboard (O / K) ----------

    void keyDown(enumKeyCodes key, double timestamp) {
        auto kb = CCKeyboardDispatcher::get();
        bool modifier = kb->getControlKeyPressed() || kb->getShiftKeyPressed() ||
            kb->getAltKeyPressed() || kb->getCommandKeyPressed();
        bool editing = m_editorLayer && m_editorLayer->m_playbackMode == PlaybackMode::Not;
        if (!modifier && editing) {
            if (key == KEY_O) {
                this->toggleOnionSkin();
                return;
            }
            if (key == KEY_K) {
                floodFill(this);
                return;
            }
        }
        EditorUI::keyDown(key, timestamp);
    }

    // ---------- onion skin ----------

    void toggleOnionSkin() {
        auto f = m_fields.self();
        f->onionEnabled = !f->onionEnabled;
        Mod::get()->setSavedValue(ONION_SAVE_KEY, f->onionEnabled);

        if (f->onionButton) {
            f->onionButton->setSprite(buttonSprite("ZU_onionSkinBtn.png"_spr, f->onionEnabled));
        }
        f->lastOnion = {};
        if (f->onionLayer) f->onionLayer->removeAllChildren();
        if (f->onionEnabled) this->onionTick(0.f);

        notify(f->onionEnabled ? "Onion Skin: ON" : "Onion Skin: OFF");
    }

    CCNode* ensureOnionLayer() {
        auto f = m_fields.self();
        if (f->onionLayer && f->onionLayer->getParent()) return f->onionLayer;
        if (!m_editorLayer || !m_editorLayer->m_objectLayer) return nullptr;
        auto layer = CCNode::create();
        layer->setID("onion-skin-layer"_spr);
        m_editorLayer->m_objectLayer->addChild(layer, 9999);
        f->onionLayer = layer;
        return layer;
    }

    bool zuPopupOpen() {
        auto scene = CCDirector::sharedDirector()->getRunningScene();
        if (!scene || !scene->getChildren()) return false;
        for (auto child : CCArrayExt<CCNode*>(scene->getChildren())) {
            if (typeinfo_cast<FLAlertLayer*>(child)) return true;
        }
        return false;
    }

    // Plays the animated preview every frame.
    void onionAnimTick(float dt) {
        auto f = m_fields.self();
        if (!f->onionEnabled || !f->onionLayer || f->lastOnion.tracks.empty()) return;
        f->onionTime += dt;
        animateOnionSkin(f->onionLayer, f->lastOnion, f->onionTime);
    }

    void onionTick(float) {
        auto f = m_fields.self();
        if (!f->onionEnabled) return;
        auto layer = this->ensureOnionLayer();
        if (!layer) return;

        // Ghosts would only get in the way while playtesting.
        bool editing = m_editorLayer->m_playbackMode == PlaybackMode::Not;
        layer->setVisible(editing);
        if (!editing) return;

        // Don't touch anything while a popup (e.g. a trigger's settings) is open.
        if (this->zuPopupOpen()) return;

        auto result = computeOnionSkin(m_editorLayer, this->getSelectedObjects());
        if (result.sameAs(f->lastOnion)) return;
        drawOnionSkin(layer, result);
        f->lastOnion = std::move(result);
        f->onionTime = 0.f;
    }
};
