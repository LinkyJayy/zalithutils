// A saturation/value square + hue bar colour picker (with H/S/V inputs) that
// replaces GD's colour wheel everywhere it is used. The rainbow gear button
// switches between this picker and GD's wheel.
#include "ZalithUtils.hpp"
#include <Geode/modify/CCControlColourPicker.hpp>
#include <algorithm>
#include <cmath>

using namespace cocos2d::extension;

namespace {

constexpr char const* SETTING = "new-color-picker";

struct HSVf {
    float h = 0.f; // 0..360
    float s = 0.f; // 0..1
    float v = 1.f; // 0..1
};

ccColor3B hsvToRgb(HSVf const& c) {
    float h = std::fmod(std::max(c.h, 0.f), 360.f) / 60.f;
    float s = std::clamp(c.s, 0.f, 1.f), v = std::clamp(c.v, 0.f, 1.f);
    int i = static_cast<int>(std::floor(h)) % 6;
    float f = h - std::floor(h);
    float p = v * (1.f - s), q = v * (1.f - s * f), t = v * (1.f - s * (1.f - f));
    float r, g, b;
    switch (i) {
        case 0: r = v; g = t; b = p; break;
        case 1: r = q; g = v; b = p; break;
        case 2: r = p; g = v; b = t; break;
        case 3: r = p; g = q; b = v; break;
        case 4: r = t; g = p; b = v; break;
        default: r = v; g = p; b = q; break;
    }
    auto to8 = [](float x) { return static_cast<GLubyte>(std::lround(std::clamp(x, 0.f, 1.f) * 255.f)); };
    return {to8(r), to8(g), to8(b)};
}

HSVf rgbToHsv(ccColor3B const& c, float keepHue) {
    float r = c.r / 255.f, g = c.g / 255.f, b = c.b / 255.f;
    float mx = std::max({r, g, b}), mn = std::min({r, g, b}), d = mx - mn;
    HSVf out;
    out.v = mx;
    out.s = mx <= 0.f ? 0.f : d / mx;
    if (d <= 0.f) {
        out.h = keepHue; // grey: hue is undefined, keep the one the user picked
    } else if (mx == r) {
        out.h = 60.f * std::fmod((g - b) / d + 6.f, 6.f);
    } else if (mx == g) {
        out.h = 60.f * ((b - r) / d + 2.f);
    } else {
        out.h = 60.f * ((r - g) / d + 4.f);
    }
    return out;
}

ccColor4F toF(ccColor3B c, float a = 1.f) {
    return {c.r / 255.f, c.g / 255.f, c.b / 255.f, a};
}

bool sameColor(ccColor3B a, ccColor3B b) {
    return a.r == b.r && a.g == b.g && a.b == b.b;
}

bool visibleInTree(CCNode* node) {
    for (; node; node = node->getParent()) {
        if (!node->isVisible()) return false;
    }
    return true;
}

// The UI that sits on top of (and replaces) GD's wheel.
class ZUPickerUI : public CCLayer {
public:
    CCControlColourPicker* m_picker = nullptr;
    HSVf m_hsv;
    float m_size = 100.f;     // side of the S/V square
    CCRect m_square;          // in this node's space
    CCRect m_bar;
    CCLayerColor* m_squareBase = nullptr;
    CCDrawNode* m_handles = nullptr;
    TextInput* m_inputs[3] = {};
    enum class Drag { None, Square, Bar } m_drag = Drag::None;
    bool m_applying = false;

    static ZUPickerUI* create(CCControlColourPicker* picker, CCRect box) {
        auto ret = new ZUPickerUI();
        if (ret->init(picker, box)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    bool init(CCControlColourPicker* picker, CCRect box) {
        if (!CCLayer::init()) return false;
        m_picker = picker;
        this->ignoreAnchorPointForPosition(false);
        this->setAnchorPoint({0.f, 0.f});
        this->setContentSize({0.f, 0.f});
        this->setPosition({0.f, 0.f});

        // ---- layout (proportions from the reference picture) ----
        float S = std::min(box.size.width * 0.66f, box.size.height * 0.68f);
        m_size = S;
        float bar = S * 0.15f, gap = S * 0.09f;
        float width = S + gap + bar;
        float left = box.getMidX() - width / 2.f;
        float top = box.getMidY() + S * 1.36f / 2.f;
        m_square = CCRect(left, top - S, S, S);
        m_bar = CCRect(left + S + gap, top - S, bar, S);

        this->addFrame(m_square);
        this->addFrame(m_bar);

        // S/V square: hue colour, white fading in from the left, black from the bottom.
        m_squareBase = CCLayerColor::create({255, 0, 0, 255}, S, S);
        m_squareBase->setPosition(m_square.origin);
        this->addChild(m_squareBase, 2);
        auto white = CCLayerGradient::create({255, 255, 255, 255}, {255, 255, 255, 0}, {1.f, 0.f});
        white->setContentSize({S, S});
        white->setPosition(m_square.origin);
        this->addChild(white, 3);
        auto black = CCLayerGradient::create({0, 0, 0, 0}, {0, 0, 0, 255}, {0.f, -1.f});
        black->setContentSize({S, S});
        black->setPosition(m_square.origin);
        this->addChild(black, 4);

        // Hue bar: red at the bottom, going up through yellow, green, cyan, blue, magenta to red.
        for (int i = 0; i < 6; i++) {
            auto from = hsvToRgb({i * 60.f, 1.f, 1.f});
            auto to = hsvToRgb({(i + 1) * 60.f == 360.f ? 359.99f : (i + 1) * 60.f, 1.f, 1.f});
            auto seg = CCLayerGradient::create({from.r, from.g, from.b, 255}, {to.r, to.g, to.b, 255}, {0.f, 1.f});
            seg->setContentSize({bar, S / 6.f + 0.5f});
            seg->setPosition({m_bar.origin.x, m_bar.origin.y + i * S / 6.f});
            this->addChild(seg, 2);
        }

        m_handles = CCDrawNode::create();
        this->addChild(m_handles, 10);

        // H / S / V inputs under the square.
        char const* names[3] = {"H:", "S:", "V:"};
        float inputW = S * 0.27f, inputH = S * 0.16f;
        float labelY = m_square.getMinY() - S * 0.13f;
        float inputY = m_square.getMinY() - S * 0.30f;
        for (int i = 0; i < 3; i++) {
            float x = m_square.getMinX() + S * (i * 2 + 1) / 6.f;
            auto label = CCLabelBMFont::create(names[i], "goldFont.fnt");
            label->setScale(S * 0.1f / std::max(1.f, label->getContentSize().height));
            label->setPosition({x, labelY});
            this->addChild(label, 5);

            float scale = inputH / 30.f;
            auto input = TextInput::create(inputW / scale, "0");
            input->setScale(scale);
            input->setCommonFilter(CommonFilter::Uint);
            input->setMaxCharCount(3);
            input->setPosition({x, inputY});
            input->setCallback([this, i](std::string const& text) { this->onInput(i, text); });
            this->addChild(input, 5);
            m_inputs[i] = input;
        }

        m_hsv = rgbToHsv(picker->m_rgb, 0.f);
        this->refresh(true);
        this->setTouchEnabled(true);
        return true;
    }

    void addFrame(CCRect r) {
        float white = m_size * 0.04f, black = m_size * 0.02f;
        auto w = CCLayerColor::create({255, 255, 255, 255}, r.size.width + white * 2.f, r.size.height + white * 2.f);
        w->setPosition({r.getMinX() - white, r.getMinY() - white});
        this->addChild(w, 0);
        auto b = CCLayerColor::create({0, 0, 0, 255}, r.size.width + black * 2.f, r.size.height + black * 2.f);
        b->setPosition({r.getMinX() - black, r.getMinY() - black});
        this->addChild(b, 1);
    }

    // ---- touch ----
    int touchPriority() {
        // Sit just above the popup this picker is in (like GD's own controls).
        for (auto node = this->getParent(); node; node = node->getParent()) {
            if (auto alert = typeinfo_cast<FLAlertLayer*>(node)) {
                if (auto handler = CCTouchDispatcher::get()->findHandler(alert)) return handler->m_nPriority - 2;
            }
        }
        if (auto hue = m_picker->getHuePicker()) {
            if (auto handler = CCTouchDispatcher::get()->findHandler(hue)) return handler->m_nPriority - 1;
        }
        return -510;
    }

    void registerWithTouchDispatcher() override {
        CCTouchDispatcher::get()->addTargetedDelegate(this, this->touchPriority(), true);
    }

    void onEnter() override {
        CCLayer::onEnter();
        // Once the popup has registered its own touch handler, move above it
        // (this also fixes the H/S/V text boxes).
        Ref<ZUPickerUI> self = this;
        Loader::get()->queueInMainThread([self] {
            if (!self->getParent()) return;
            CCTouchDispatcher::get()->setPriority(self->touchPriority(), self.data());
            // the H/S/V boxes and the gear button
            handleTouchPriorityWith(self->m_picker, self->touchPriority() - 1);
        });
    }

    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        if (!visibleInTree(this)) return false;
        auto p = this->convertToNodeSpace(touch->getLocation());
        float pad = m_size * 0.06f;
        auto grow = [&](CCRect r) { return CCRect(r.origin.x - pad, r.origin.y - pad, r.size.width + pad * 2, r.size.height + pad * 2); };
        if (grow(m_square).containsPoint(p)) m_drag = Drag::Square;
        else if (grow(m_bar).containsPoint(p)) m_drag = Drag::Bar;
        else return false;
        this->dragTo(p);
        return true;
    }

    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        this->dragTo(this->convertToNodeSpace(touch->getLocation()));
    }

    void ccTouchEnded(CCTouch*, CCEvent*) override { m_drag = Drag::None; }
    void ccTouchCancelled(CCTouch*, CCEvent*) override { m_drag = Drag::None; }

    void dragTo(CCPoint p) {
        if (m_drag == Drag::Square) {
            m_hsv.s = std::clamp((p.x - m_square.getMinX()) / m_square.size.width, 0.f, 1.f);
            m_hsv.v = std::clamp((p.y - m_square.getMinY()) / m_square.size.height, 0.f, 1.f);
        } else if (m_drag == Drag::Bar) {
            m_hsv.h = std::clamp((p.y - m_bar.getMinY()) / m_bar.size.height, 0.f, 1.f) * 360.f;
            if (m_hsv.h >= 360.f) m_hsv.h = 359.f;
        } else {
            return;
        }
        this->refresh(true);
        this->apply();
    }

    void onInput(int index, std::string const& text) {
        if (text.empty()) return;
        int value = std::atoi(text.c_str());
        if (index == 0) m_hsv.h = std::clamp(value, 0, 359);
        else if (index == 1) m_hsv.s = std::clamp(value, 0, 100) / 100.f;
        else m_hsv.v = std::clamp(value, 0, 100) / 100.f;
        this->refresh(false);
        this->apply();
    }

    // Send the colour to GD (popup preview, RGB/hex boxes...).
    void apply() {
        auto color = hsvToRgb(m_hsv);
        m_applying = true;
        m_picker->setColorValue(color);
        m_applying = false;
        if (auto delegate = m_picker->getDelegate()) delegate->colorValueChanged(color);
        m_picker->sendActionsForControlEvents(CCControlEventValueChanged);
    }

    // Colour changed from outside (RGB/hex boxes, copy, paste...).
    void syncFrom(ccColor3B color) {
        if (m_applying || sameColor(color, hsvToRgb(m_hsv))) return;
        m_hsv = rgbToHsv(color, m_hsv.h);
        this->refresh(true);
    }

    void refresh(bool updateInputs) {
        auto hueColor = hsvToRgb({m_hsv.h, 1.f, 1.f});
        m_squareBase->setColor(hueColor);

        m_handles->clear();
        // S/V handle: black ring, white ring, current colour.
        CCPoint sv = {m_square.getMinX() + m_hsv.s * m_square.size.width, m_square.getMinY() + m_hsv.v * m_square.size.height};
        m_handles->drawDot(sv, m_size * 0.085f, {0.f, 0.f, 0.f, 1.f});
        m_handles->drawDot(sv, m_size * 0.068f, {1.f, 1.f, 1.f, 1.f});
        m_handles->drawDot(sv, m_size * 0.045f, toF(hsvToRgb(m_hsv)));
        // Hue handle: a pill across the bar.
        float y = m_bar.getMinY() + m_hsv.h / 360.f * m_bar.size.height;
        CCPoint a = {m_bar.getMinX() + m_size * 0.01f, y}, b = {m_bar.getMaxX() - m_size * 0.01f, y};
        m_handles->drawSegment(a, b, m_size * 0.06f, {0.f, 0.f, 0.f, 1.f});
        m_handles->drawSegment(a, b, m_size * 0.045f, {1.f, 1.f, 1.f, 1.f});
        m_handles->drawSegment(a, b, m_size * 0.028f, toF(hueColor));

        if (updateInputs) {
            int values[3] = {
                static_cast<int>(std::lround(m_hsv.h)) % 360,
                static_cast<int>(std::lround(m_hsv.s * 100.f)),
                static_cast<int>(std::lround(m_hsv.v * 100.f)),
            };
            for (int i = 0; i < 3; i++) {
                if (m_inputs[i]) m_inputs[i]->setString(std::to_string(values[i]));
            }
        }
    }
};

}

class $modify(ZUColourPicker, CCControlColourPicker) {
    struct Fields {
        ZUPickerUI* ui = nullptr;
        CCMenu* gearMenu = nullptr;
    };

    bool init() {
        if (!CCControlColourPicker::init()) return false;

        // The area GD's wheel takes up.
        CCRect box(-75.f, -75.f, 150.f, 150.f);
        if (auto bg = this->getBackground()) {
            auto b = bg->boundingBox();
            if (b.size.width > 10.f && b.size.height > 10.f) box = b;
        }

        auto ui = ZUPickerUI::create(this, box);
        if (!ui) return true;
        ui->setID("color-picker"_spr);
        this->addChild(ui, 50);
        m_fields->ui = ui;

        // Rainbow gear: switch between this picker and GD's wheel.
        auto gearSpr = CCSprite::createWithSpriteFrameName("ZU_pickerGear.png"_spr);
        if (gearSpr) {
            float size = ui->m_size * 0.26f;
            gearSpr->setScale(size / std::max(1.f, gearSpr->getContentSize().height));
            auto gear = CCMenuItemSpriteExtra::create(gearSpr, this, menu_selector(ZUColourPicker::onZUPickerGear));
            gear->setID("picker-switch-button"_spr);
            auto menu = CCMenu::create();
            menu->setID("picker-switch-menu"_spr);
            menu->setPosition({ui->m_bar.getMidX(), ui->m_square.getMinY() - ui->m_size * 0.27f});
            menu->addChild(gear);
            this->addChild(menu, 51);
            m_fields->gearMenu = menu;
        }

        this->setZUPickerMode(Mod::get()->getSettingValue<bool>(SETTING));
        return true;
    }

    void setColorValue(ccColor3B const& color) {
        CCControlColourPicker::setColorValue(color);
        if (auto ui = m_fields->ui) ui->syncFrom(color);
    }

    void setZUPickerMode(bool useNew) {
        if (auto ui = m_fields->ui) {
            ui->setVisible(useNew);
            if (useNew) ui->syncFrom(m_rgb);
        }
        if (auto bg = this->getBackground()) bg->setVisible(!useNew);
        if (auto hue = this->getHuePicker()) {
            hue->setVisible(!useNew);
            hue->setEnabled(!useNew);
        }
        if (auto sv = this->getcolourPicker()) {
            sv->setVisible(!useNew);
            sv->setEnabled(!useNew);
        }
    }

    void onZUPickerGear(CCObject*) {
        bool useNew = !Mod::get()->getSettingValue<bool>(SETTING);
        Mod::get()->setSettingValue<bool>(SETTING, useNew);
        this->setZUPickerMode(useNew);
    }
};
