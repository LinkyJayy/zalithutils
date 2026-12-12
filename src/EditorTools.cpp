// Editor buttons: "Focus" (move the camera to the selection) and
// "Filter" (advanced selection filter).
#include "ZalithUtils.hpp"
#include <Geode/modify/EditorUI.hpp>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <optional>

using namespace zu;

namespace {

// A text button that looks like GD's buttons on the right of the editor.
CCNode* sideButtonSprite(char const* text, char const* bg) {
    CCSize size{40.f, 40.f};
    if (auto ref = CCSprite::createWithSpriteFrameName("GJ_deSelBtn2_001.png")) size = ref->getContentSize();
    auto node = CCScale9Sprite::create(bg);
    node->setContentSize(size);
    auto label = CCLabelBMFont::create(text, "bigFont.fnt");
    label->setAlignment(kCCTextAlignmentCenter);
    auto ls = label->getContentSize();
    label->setScale(std::min(size.width * 0.78f / std::max(1.f, ls.width), size.height * 0.62f / std::max(1.f, ls.height)));
    label->setPosition(size / 2.f);
    node->addChild(label);
    return node;
}

CCRect objectsBounds(CCArray* objects) {
    float minX = FLT_MAX, minY = FLT_MAX, maxX = -FLT_MAX, maxY = -FLT_MAX;
    for (auto obj : CCArrayExt<GameObject*>(objects)) {
        auto p = obj->getPosition();
        auto s = obj->getContentSize();
        float hw = s.width * std::fabs(obj->getScaleX()) / 2.f, hh = s.height * std::fabs(obj->getScaleY()) / 2.f;
        minX = std::min(minX, p.x - hw);
        maxX = std::max(maxX, p.x + hw);
        minY = std::min(minY, p.y - hh);
        maxY = std::max(maxY, p.y + hh);
    }
    return CCRect(minX, minY, std::max(maxX - minX, 1.f), std::max(maxY - minY, 1.f));
}

std::vector<int> groupsOf(GameObject* obj) {
    std::vector<int> out;
    if (!obj || !obj->m_groups) return out;
    int count = std::clamp<int>(obj->m_groupCount, 0, 10);
    for (int i = 0; i < count; i++) {
        if (int g = (*obj->m_groups)[i]; g > 0) out.push_back(g);
    }
    return out;
}

int zOrderOf(GameObject* obj) {
    return obj->m_zOrder == 0 ? obj->m_defaultZOrder : obj->m_zOrder;
}

int zLayerOf(GameObject* obj) {
    auto layer = obj->m_zLayer == ZLayer::Default ? obj->m_defaultZLayer : obj->m_zLayer;
    return static_cast<int>(layer);
}

bool approxNear(float a, float b) {
    return std::fabs(a - b) < 0.011f;
}

std::optional<float> parseNumber(TextInput* input) {
    if (!input) return std::nullopt;
    auto const& text = input->getString();
    if (text.empty()) return std::nullopt;
    char* end = nullptr;
    float value = std::strtof(text.c_str(), &end);
    if (end == text.c_str()) return std::nullopt;
    return value;
}

struct ZLayerChoice {
    char const* name;
    int value; // 0 = any
};
constexpr ZLayerChoice Z_LAYERS[] = {
    {"Any", 0}, {"B5", -5}, {"B4", -3}, {"B3", -1}, {"B2", 1}, {"B1", 3},
    {"T1", 5}, {"T2", 7}, {"T3", 9}, {"T4", 11},
};

class SelectFilterPopup : public Popup {
protected:
    EditorUI* m_ui = nullptr;
    TextInput* m_scaleX = nullptr;
    TextInput* m_scaleY = nullptr;
    TextInput* m_hue = nullptr;
    TextInput* m_sat = nullptr;
    TextInput* m_val = nullptr;
    TextInput* m_group = nullptr;
    TextInput* m_zOrder = nullptr;
    int m_zLayerIndex = 0;
    CCLabelBMFont* m_zLayerLabel = nullptr;
    CCMenuItemToggler* m_onlySelection = nullptr;

    TextInput* addField(char const* title, CCPoint pos, float width, char const* placeholder) {
        auto label = CCLabelBMFont::create(title, "goldFont.fnt");
        label->setScale(0.5f);
        m_mainLayer->addChildAtPosition(label, Anchor::Center, pos + CCPoint{0.f, 22.f});
        auto input = TextInput::create(width, placeholder);
        input->setFilter("0123456789.-");
        input->setMaxCharCount(8);
        input->setScale(0.75f);
        m_mainLayer->addChildAtPosition(input, Anchor::Center, pos);
        return input;
    }

    bool init(EditorUI* ui) {
        if (!Popup::init(360.f, 270.f)) return false;
        m_ui = ui;
        this->setTitle("Select Filter");

        // Row 1: scale
        m_scaleX = this->addField("Scale X", {-120.f, 65.f}, 80.f, "Any");
        m_scaleY = this->addField("Scale Y", {-40.f, 65.f}, 80.f, "Any");
        // Row 1 (right): group + z order
        m_group = this->addField("Group ID", {50.f, 65.f}, 80.f, "Any");
        m_zOrder = this->addField("Z Order", {130.f, 65.f}, 80.f, "Any");

        // Row 2: HSV
        m_hue = this->addField("Hue", {-120.f, 0.f}, 80.f, "Any");
        m_sat = this->addField("Saturation", {-40.f, 0.f}, 80.f, "Any");
        m_val = this->addField("Brightness", {40.f, 0.f}, 80.f, "Any");

        // Row 2 (right): Z layer picker
        auto zTitle = CCLabelBMFont::create("Z Layer", "goldFont.fnt");
        zTitle->setScale(0.5f);
        m_mainLayer->addChildAtPosition(zTitle, Anchor::Center, {130.f, 22.f});
        m_zLayerLabel = CCLabelBMFont::create("Any", "bigFont.fnt");
        m_zLayerLabel->setScale(0.5f);
        m_mainLayer->addChildAtPosition(m_zLayerLabel, Anchor::Center, {130.f, 0.f});
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        menu->setContentSize(m_mainLayer->getContentSize());
        menu->ignoreAnchorPointForPosition(false);
        menu->setAnchorPoint({0.f, 0.f});
        m_mainLayer->addChild(menu, 10);
        for (int dir : {-1, 1}) {
            auto spr = CCSprite::createWithSpriteFrameName("edit_leftBtn_001.png");
            spr->setScale(0.7f);
            spr->setFlipX(dir > 0);
            auto btn = CCMenuItemExt::createSpriteExtra(spr, [this, dir](auto) {
                int n = static_cast<int>(std::size(Z_LAYERS));
                m_zLayerIndex = (m_zLayerIndex + dir + n) % n;
                m_zLayerLabel->setString(Z_LAYERS[m_zLayerIndex].name);
            });
            menu->addChildAtPosition(btn, Anchor::Center, {130.f + dir * 32.f, 0.f});
        }

        // Only search inside the current selection?
        auto selected = ui->getSelectedObjects();
        bool hasSelection = selected && selected->count() > 0;
        m_onlySelection = CCMenuItemExt::createTogglerWithStandardSprites(0.6f, [](auto) {});
        m_onlySelection->toggle(hasSelection);
        menu->addChildAtPosition(m_onlySelection, Anchor::Center, {-120.f, -60.f});
        auto onlyLabel = CCLabelBMFont::create("Only search the current selection", "bigFont.fnt");
        onlyLabel->setScale(0.35f);
        onlyLabel->setAnchorPoint({0.f, 0.5f});
        m_mainLayer->addChildAtPosition(onlyLabel, Anchor::Center, {-102.f, -60.f});

        auto hint = CCLabelBMFont::create("Empty boxes match anything. HSV checks both colors.", "chatFont.fnt");
        hint->setScale(0.55f);
        hint->setOpacity(180);
        m_mainLayer->addChildAtPosition(hint, Anchor::Center, {0.f, -82.f});

        auto selectSpr = ButtonSprite::create("Select", "goldFont.fnt", "GJ_button_01.png", 0.8f);
        auto selectBtn = CCMenuItemExt::createSpriteExtra(selectSpr, [this](auto) { this->onSelect(); });
        menu->addChildAtPosition(selectBtn, Anchor::Bottom, {0.f, 25.f});
        return true;
    }

    static bool hsvMatches(GJSpriteColor* color, std::optional<float> h, std::optional<float> s, std::optional<float> v) {
        if (!color) return false;
        auto const& hsv = color->m_hsv;
        if (h && !approxNear(hsv.h, *h)) return false;
        if (s && !approxNear(hsv.s, *s)) return false;
        if (v && !approxNear(hsv.v, *v)) return false;
        return true;
    }

    void onSelect() {
        auto sx = parseNumber(m_scaleX), sy = parseNumber(m_scaleY);
        auto h = parseNumber(m_hue), s = parseNumber(m_sat), v = parseNumber(m_val);
        auto group = parseNumber(m_group), z = parseNumber(m_zOrder);
        int zLayer = Z_LAYERS[m_zLayerIndex].value;
        bool anyHsv = h || s || v;

        CCArray* source = m_ui->m_editorLayer->m_objects;
        Ref<CCArray> selection;
        if (m_onlySelection->isToggled()) {
            selection = CCArray::create();
            if (auto sel = m_ui->getSelectedObjects()) selection->addObjectsFromArray(sel);
            source = selection;
        }

        auto matches = CCArray::create();
        for (auto obj : CCArrayExt<GameObject*>(source)) {
            if (!obj) continue;
            if (sx && !approxNear(obj->m_scaleX, *sx)) continue;
            if (sy && !approxNear(obj->m_scaleY, *sy)) continue;
            if (anyHsv && !hsvMatches(obj->m_baseColor, h, s, v) && !hsvMatches(obj->m_detailColor, h, s, v)) continue;
            if (group) {
                auto groups = groupsOf(obj);
                if (std::find(groups.begin(), groups.end(), static_cast<int>(*group)) == groups.end()) continue;
            }
            if (z && zOrderOf(obj) != static_cast<int>(std::lround(*z))) continue;
            if (zLayer != 0 && zLayerOf(obj) != zLayer) continue;
            matches->addObject(obj);
        }

        m_ui->deselectAll();
        if (matches->count() > 0) m_ui->selectObjects(matches, true);
        m_ui->updateButtons();
        m_ui->updateObjectInfoLabel();
        notify(fmt::format("Selected {} object{}", matches->count(), matches->count() == 1 ? "" : "s"),
            matches->count() ? NotificationIcon::Success : NotificationIcon::Info);
        this->onClose(nullptr);
    }

public:
    static SelectFilterPopup* create(EditorUI* ui) {
        auto ret = new SelectFilterPopup();
        if (ret->init(ui)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

}

class $modify(ZUToolsUI, EditorUI) {
    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;

        auto focus = CCMenuItemSpriteExtra::create(
            sideButtonSprite("Focus", "GJ_button_02.png"), this, menu_selector(ZUToolsUI::onZUFocus)
        );
        focus->setID("focus-button"_spr);
        auto filter = CCMenuItemSpriteExtra::create(
            sideButtonSprite("Select\nFilter", "GJ_button_04.png"), this, menu_selector(ZUToolsUI::onZUFilter)
        );
        filter->setID("select-filter-button"_spr);

        if (auto menu = this->getChildByID("editor-buttons-menu")) {
            menu->addChild(focus);
            menu->addChild(filter);
            menu->updateLayout();
        } else {
            auto winSize = CCDirector::sharedDirector()->getWinSize();
            auto own = CCMenu::create();
            own->setID("tools-menu"_spr);
            own->setPosition({winSize.width - 70.f, winSize.height / 2.f - 40.f});
            focus->setPosition({0.f, 22.f});
            filter->setPosition({0.f, -22.f});
            own->addChild(focus);
            own->addChild(filter);
            this->addChild(own, 10);
        }
        return true;
    }

    // Smoothly move the camera so the selection is in the middle of the screen.
    void onZUFocus(CCObject*) {
        auto selected = this->getSelectedObjects();
        if (!selected || selected->count() == 0) {
            notify("Select an object to focus on", NotificationIcon::Warning);
            return;
        }
        constexpr int ACTION_TAG = 0x2a17;
        auto layer = m_editorLayer->m_objectLayer;
        auto rect = objectsBounds(selected);
        auto winSize = CCDirector::sharedDirector()->getWinSize();
        float scale = layer->getScale();
        // Zoom out if the selection doesn't fit on screen.
        float fit = std::min(winSize.width * 0.8f / rect.size.width, winSize.height * 0.6f / rect.size.height);
        if (fit < scale) scale = std::max(fit, 0.1f);
        // Leave room for the toolbar at the bottom.
        float toolbar = (m_toolbarHeight > 0.f && m_toolbarHeight < 250.f) ? m_toolbarHeight : 90.f;
        CCPoint screenCenter = {winSize.width / 2.f, toolbar + (winSize.height - toolbar) / 2.f};
        CCPoint target = screenCenter - CCPoint{rect.getMidX(), rect.getMidY()} * scale;

        layer->stopActionByTag(ACTION_TAG);
        auto action = CCEaseInOut::create(CCSpawn::create(
            CCMoveTo::create(0.35f, target),
            CCScaleTo::create(0.35f, scale),
            nullptr
        ), 2.f);
        action->setTag(ACTION_TAG);
        layer->runAction(action);
    }

    void onZUFilter(CCObject*) {
        if (auto popup = SelectFilterPopup::create(this)) popup->show();
    }
};
