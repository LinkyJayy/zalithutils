// Click a value box that shows "Num" / "Mixed" (several objects with different
// values) to edit every object's value at once: = + - x / with a modifier,
// an optional per-object increment and rounding.
#include "ZalithUtils.hpp"
#include <Geode/modify/SetGroupIDLayer.hpp>
#include <Geode/modify/SetupTriggerPopup.hpp>
#include <algorithm>
#include <cmath>
#include <functional>

using namespace zu;

namespace {

struct Entry {
    Ref<GameObject> object;
    float value = 0.f;
};

using ApplyFn = std::function<void(std::vector<Entry> const&, std::vector<float> const&)>;

char const* objectName(GameObject* obj) {
    switch (obj->m_objectID) {
        case 901: return "Move";
        case 1346: return "Rotate";
        case 2067: return "Scale";
        case 1007: return "Alpha";
        case 1049: return "Toggle";
        case 1268: return "Spawn";
        case 1006: return "Pulse";
        case 899: return "Color";
        case 1616: return "Stop";
        case 1347: return "Follow";
        case 1814: return "Follow Y";
        case 1595: return "Touch";
        case 1611: return "Count";
        case 1811: return "Inst Count";
        case 1817: return "Pickup";
        case 3016: return "Adv Follow";
        case 3006: case 3007: case 3008: case 3009: case 3010: return "Area";
        default: return nullptr;
    }
}

std::string formatValue(float v, int decimals) {
    auto str = fmt::format("{:.{}f}", v, decimals);
    if (str.find('.') != std::string::npos) {
        while (str.back() == '0') str.pop_back();
        if (str.back() == '.') str.pop_back();
    }
    if (str == "-0") str = "0";
    return str;
}

enum class Op { Set, Add, Sub, Mul, Div };
enum class Rounding { None, Round, Up, Down };

class MultiEditPopup : public Popup {
protected:
    std::vector<Entry> m_entries;
    ApplyFn m_apply;
    Op m_op = Op::Set;
    Rounding m_rounding = Rounding::None;
    float m_modifier = 0.f;
    float m_increment = 0.f;
    std::vector<std::pair<size_t, CCLabelBMFont*>> m_rowLabels; // entry index, label (current page)
    CCNode* m_listHolder = nullptr;
    size_t m_page = 0;
    static constexpr size_t ROWS_PER_PAGE = 4;
    std::vector<ButtonSprite*> m_opSprites;
    std::vector<ButtonSprite*> m_roundSprites;
    TextInput* m_modifierInput = nullptr;
    TextInput* m_incrementInput = nullptr;

    bool init(std::string const& title, std::vector<Entry> entries, ApplyFn apply) {
        if (!Popup::init(400.f, 290.f)) return false;
        m_entries = std::move(entries);
        m_apply = std::move(apply);
        this->setTitle(title, "goldFont.fnt", 0.7f, 18.f);

        // ---- list of values ----
        CCSize listSize{350.f, 118.f};
        auto listBg = CCScale9Sprite::create("square02_001.png", {0.f, 0.f, 80.f, 80.f});
        listBg->setColor({0, 0, 0});
        listBg->setOpacity(70);
        listBg->setContentSize(listSize + CCSize{6.f, 6.f});
        m_mainLayer->addChildAtPosition(listBg, Anchor::Center, {0.f, 55.f});

        m_listHolder = CCNode::create();
        m_listHolder->setContentSize(listSize);
        m_listHolder->setAnchorPoint({0.5f, 0.5f});
        m_mainLayer->addChildAtPosition(m_listHolder, Anchor::Center, {0.f, 55.f});
        this->buildPage();

        // ---- operators ----
        auto menu = CCMenu::create();
        menu->ignoreAnchorPointForPosition(false);
        menu->setContentSize(m_mainLayer->getContentSize());
        m_mainLayer->addChildAtPosition(menu, Anchor::Center, {0.f, 0.f}, false);

        char const* ops[] = {"=", "+", "-", "x", "/"};
        for (int i = 0; i < 5; i++) {
            auto spr = ButtonSprite::create(ops[i], 22, true, "bigFont.fnt", "GJ_button_04.png", 26.f, 0.7f);
            m_opSprites.push_back(spr);
            auto btn = CCMenuItemExt::createSpriteExtra(spr, [this, i](auto) {
                m_op = static_cast<Op>(i);
                this->refresh();
            });
            menu->addChildAtPosition(btn, Anchor::Center, {-165.f + i * 34.f, -30.f});
        }
        char const* rounds[] = {"None", "Round", "Up", "Down"};
        for (int i = 0; i < 4; i++) {
            auto spr = ButtonSprite::create(rounds[i], 40, true, "bigFont.fnt", "GJ_button_04.png", 26.f, 0.55f);
            m_roundSprites.push_back(spr);
            auto btn = CCMenuItemExt::createSpriteExtra(spr, [this, i](auto) {
                m_rounding = static_cast<Rounding>(i);
                this->refresh();
            });
            menu->addChildAtPosition(btn, Anchor::Center, {-158.f + i * 44.f, -70.f});
        }

        // ---- modifier / increment ----
        m_modifierInput = this->addNumberRow(menu, "Modifier:", {110.f, -30.f}, &m_modifier);
        m_incrementInput = this->addNumberRow(menu, "Increment:", {110.f, -70.f}, &m_increment);

        // ---- cancel / apply ----
        auto cancel = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create("Cancel", "goldFont.fnt", "GJ_button_01.png", 0.8f), [this](auto) { this->onClose(nullptr); }
        );
        menu->addChildAtPosition(cancel, Anchor::Bottom, {-60.f, 25.f});
        auto applyBtn = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create("Apply", "goldFont.fnt", "GJ_button_01.png", 0.8f), [this](auto) { this->onApply(); }
        );
        menu->addChildAtPosition(applyBtn, Anchor::Bottom, {60.f, 25.f});

        this->refresh();
        return true;
    }

    TextInput* addNumberRow(CCMenu* menu, char const* title, CCPoint pos, float* target) {
        auto label = CCLabelBMFont::create(title, "goldFont.fnt");
        label->setScale(0.5f);
        label->setAnchorPoint({1.f, 0.5f});
        m_mainLayer->addChildAtPosition(label, Anchor::Center, pos + CCPoint{-38.f, 0.f});
        auto input = TextInput::create(60.f, "0");
        input->setScale(0.7f);
        input->setFilter("0123456789.-");
        input->setMaxCharCount(10);
        input->setString("0");
        input->setCallback([this, target](std::string const& text) {
            *target = std::strtof(text.c_str(), nullptr);
            this->refresh();
        });
        m_mainLayer->addChildAtPosition(input, Anchor::Center, pos + CCPoint{15.f, 0.f});
        for (int dir : {-1, 1}) {
            auto spr = CCSprite::createWithSpriteFrameName("edit_leftBtn_001.png");
            spr->setScale(0.6f);
            spr->setFlipX(dir > 0);
            auto btn = CCMenuItemExt::createSpriteExtra(spr, [this, input, target, dir](auto) {
                *target += dir;
                input->setString(formatValue(*target, 3));
                this->refresh();
            });
            menu->addChildAtPosition(btn, Anchor::Center, pos + CCPoint{15.f + dir * 36.f, 0.f});
        }
        return input;
    }

    float compute(size_t index) const {
        float v = m_entries[index].value;
        float out;
        switch (m_op) {
            case Op::Set: out = m_modifier; break;
            case Op::Add: out = v + m_modifier; break;
            case Op::Sub: out = v - m_modifier; break;
            case Op::Mul: out = v * m_modifier; break;
            case Op::Div: out = m_modifier == 0.f ? v : v / m_modifier; break;
        }
        out += m_increment * static_cast<float>(index);
        switch (m_rounding) {
            case Rounding::Round: out = std::round(out); break;
            case Rounding::Up: out = std::ceil(out); break;
            case Rounding::Down: out = std::floor(out); break;
            default: break;
        }
        return out;
    }

    // Rows for the current page (4 at a time, with arrows to flip pages).
    void buildPage() {
        m_listHolder->removeAllChildren();
        m_rowLabels.clear();
        auto size = m_listHolder->getContentSize();
        size_t pages = std::max<size_t>(1, (m_entries.size() + ROWS_PER_PAGE - 1) / ROWS_PER_PAGE);
        m_page = std::min(m_page, pages - 1);
        size_t first = m_page * ROWS_PER_PAGE;
        size_t last = std::min(m_entries.size(), first + ROWS_PER_PAGE);
        float rowH = size.height / ROWS_PER_PAGE;

        for (size_t i = first; i < last; i++) {
            float y = size.height - rowH * ((i - first) + 0.5f);
            auto obj = m_entries[i].object.data();
            if (auto icon = GameObject::createWithKey(obj->m_objectID)) {
                auto iconSize = icon->getContentSize();
                icon->setScale(18.f / std::max({iconSize.width, iconSize.height, 1.f}));
                icon->setPosition({22.f, y});
                m_listHolder->addChild(icon);
            }
            auto name = objectName(obj);
            auto nameLabel = CCLabelBMFont::create(name ? name : fmt::format("ID {}", obj->m_objectID).c_str(), "goldFont.fnt");
            nameLabel->setScale(0.4f);
            nameLabel->setAnchorPoint({0.f, 0.5f});
            nameLabel->setPosition({38.f, y});
            m_listHolder->addChild(nameLabel);

            auto row = CCLabelBMFont::create("", "bigFont.fnt");
            row->setAnchorPoint({1.f, 0.5f});
            row->setPosition({size.width - 10.f, y});
            m_listHolder->addChild(row);
            m_rowLabels.push_back({i, row});
        }

        if (pages > 1) {
            auto menu = CCMenu::create();
            menu->ignoreAnchorPointForPosition(false);
            menu->setAnchorPoint({0.f, 0.f});
            menu->setContentSize(size);
            menu->setPosition({0.f, 0.f});
            m_listHolder->addChild(menu, 5);
            for (int dir : {-1, 1}) {
                auto spr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
                spr->setScale(0.4f);
                spr->setFlipX(dir > 0);
                auto btn = CCMenuItemExt::createSpriteExtra(spr, [this, dir, pages](auto) {
                    m_page = (m_page + pages + dir) % pages;
                    this->buildPage();
                    this->refresh();
                });
                btn->setPosition({dir < 0 ? -12.f : size.width + 12.f, size.height / 2.f});
                menu->addChild(btn);
            }
            auto pageLabel = CCLabelBMFont::create(fmt::format("{}/{}", m_page + 1, pages).c_str(), "goldFont.fnt");
            pageLabel->setScale(0.35f);
            pageLabel->setPosition({size.width / 2.f, -8.f});
            m_listHolder->addChild(pageLabel);
        }
    }

    void refresh() {
        char const* sym[] = {"=", "+", "-", "x", "/"};
        for (auto [i, label] : m_rowLabels) {
            auto old = formatValue(m_entries[i].value, 3);
            auto result = fmt::format("{:.3f}", this->compute(i));
            std::string text = m_op == Op::Set
                ? fmt::format("{}  ->  {}", old, result)
                : fmt::format("{}  {}  {}  =  {}", old, sym[static_cast<int>(m_op)], formatValue(m_modifier, 3), result);
            label->setString(text.c_str());
            float w = std::max(1.f, label->getContentSize().width);
            label->setScale(std::min(0.45f, 250.f / w));
        }
        for (size_t i = 0; i < m_opSprites.size(); i++) {
            m_opSprites[i]->updateBGImage(static_cast<int>(i) == static_cast<int>(m_op) ? "GJ_button_02.png" : "GJ_button_04.png");
        }
        for (size_t i = 0; i < m_roundSprites.size(); i++) {
            m_roundSprites[i]->updateBGImage(static_cast<int>(i) == static_cast<int>(m_rounding) ? "GJ_button_02.png" : "GJ_button_04.png");
        }
    }

    void onApply() {
        std::vector<float> values;
        for (size_t i = 0; i < m_entries.size(); i++) values.push_back(this->compute(i));
        if (m_apply) m_apply(m_entries, values);
        this->onClose(nullptr);
    }

public:
    static MultiEditPopup* create(std::string const& title, std::vector<Entry> entries, ApplyFn apply) {
        auto ret = new MultiEditPopup();
        if (ret->init(title, std::move(entries), std::move(apply))) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

bool allEqual(std::vector<float> const& values) {
    for (auto v : values) {
        if (std::fabs(v - values.front()) > 0.0001f) return false;
    }
    return !values.empty();
}

// An invisible button covering an input box; tapping it opens the multi editor.
CCMenuItemSpriteExtra* addOverlay(CCNode* popupMainLayer, CCNode* input, std::function<void()> onClick) {
    if (!input || !input->getParent() || !popupMainLayer) return nullptr;
    auto box = input->boundingBox();
    auto parent = input->getParent();
    auto a = popupMainLayer->convertToNodeSpace(parent->convertToWorldSpace(box.origin));
    auto b = popupMainLayer->convertToNodeSpace(parent->convertToWorldSpace({box.getMaxX(), box.getMaxY()}));
    CCSize size{std::max(std::fabs(b.x - a.x), 30.f), std::max(std::fabs(b.y - a.y), 20.f)};

    auto hit = CCLayerColor::create({0, 0, 0, 0}, size.width, size.height);
    auto item = CCMenuItemExt::createSpriteExtra(hit, [onClick](auto) { onClick(); });
    item->m_scaleMultiplier = 1.f;
    auto menu = CCMenu::create();
    menu->setPosition({(a.x + b.x) / 2.f, (a.y + b.y) / 2.f});
    menu->addChild(item);
    menu->setID("multi-edit-overlay"_spr);
    popupMainLayer->addChild(menu, 1000);
    return item;
}

}

// ================= trigger popups =================

class $modify(ZUTriggerPopup, SetupTriggerPopup) {
    bool init(EffectGameObject* obj, CCArray* objs, float width, float height, int background, float verticalOffset) {
        if (!SetupTriggerPopup::init(obj, objs, width, height, background, verticalOffset)) return false;
        // Subclasses add their value boxes after this, so look a frame later.
        Ref<SetupTriggerPopup> self = this;
        Loader::get()->queueInMainThread([self] {
            static_cast<ZUTriggerPopup*>(self.data())->zuAddMultiEdit();
        });
        return true;
    }

    void zuAddMultiEdit() {
        if (!this->getParent() || m_gameObject || !m_gameObjects || m_gameObjects->count() < 2 || !m_inputNodes) return;

        std::vector<std::pair<int, CCTextInputNode*>> inputs;
        for (auto [key, node] : CCDictionaryExt<int, CCNode*>(m_inputNodes)) {
            if (auto input = typeinfo_cast<CCTextInputNode*>(node)) inputs.push_back({key, input});
        }

        for (auto [tag, input] : inputs) {
            std::vector<float> values;
            for (auto obj : CCArrayExt<GameObject*>(m_gameObjects)) values.push_back(this->getTriggerValue(tag, obj));
            if (allEqual(values)) continue;

            Ref<SetupTriggerPopup> self = this;
            int property = tag;
            addOverlay(m_mainLayer, input, [self, property] {
                static_cast<ZUTriggerPopup*>(self.data())->zuOpenMultiEdit(property);
            });
        }
        handleTouchPriority(this);
    }

    void zuOpenMultiEdit(int property) {
        std::vector<Entry> entries;
        for (auto obj : CCArrayExt<GameObject*>(m_gameObjects)) {
            if (!typeinfo_cast<EffectGameObject*>(obj)) continue;
            entries.push_back({obj, this->getTriggerValue(property, obj)});
        }
        if (entries.empty()) return;

        std::string title = "Edit Values";
        if (m_inputLabels) {
            if (auto label = typeinfo_cast<CCLabelBMFont*>(m_inputLabels->objectForKey(property))) {
                title = fmt::format("Edit {}", label->getString());
                if (!title.empty() && title.back() == ':') title.pop_back();
            }
        }

        Ref<SetupTriggerPopup> self = this;
        auto popup = MultiEditPopup::create(title, entries, [self, property](std::vector<Entry> const& entries, std::vector<float> const& values) {
            auto popup = self.data();
            // GD writes to m_gameObject when it is set, so apply one object at a time.
            auto saved = popup->m_gameObject;
            for (size_t i = 0; i < entries.size(); i++) {
                popup->m_gameObject = static_cast<EffectGameObject*>(entries[i].object.data());
                popup->valueChanged(property, values[i]);
            }
            popup->m_gameObject = saved;

            if (allEqual(values)) {
                popup->updateValueControls(property, values.front());
            } else if (auto input = typeinfo_cast<CCTextInputNode*>(popup->m_inputNodes->objectForKey(property))) {
                input->setString("");
            }
            notify(fmt::format("Edited {} objects", entries.size()), NotificationIcon::Success);
        });
        if (popup) popup->show();
    }
};

// ================= Edit Group (Z order, editor layers) =================

class $modify(ZUSetGroupIDLayer, SetGroupIDLayer) {
    bool init(GameObject* obj, CCArray* objs) {
        if (!SetGroupIDLayer::init(obj, objs)) return false;
        Ref<SetGroupIDLayer> self = this;
        Loader::get()->queueInMainThread([self] {
            static_cast<ZUSetGroupIDLayer*>(self.data())->zuAddMultiEdit();
        });
        return true;
    }

    enum class Field { ZOrder, EditorLayer, EditorLayer2 };

    static float readField(GameObject* obj, Field field) {
        switch (field) {
            case Field::ZOrder: return static_cast<float>(obj->m_zOrder == 0 ? obj->m_defaultZOrder : obj->m_zOrder);
            case Field::EditorLayer: return obj->m_editorLayer;
            default: return obj->m_editorLayer2;
        }
    }

    void zuAddMultiEdit() {
        if (!this->getParent() || m_targetObject || !m_targetObjects || m_targetObjects->count() < 2) return;
        std::pair<Field, CCTextInputNode*> fields[] = {
            {Field::ZOrder, m_zOrderInput},
            {Field::EditorLayer, m_editorLayerInput},
            {Field::EditorLayer2, m_editorLayer2Input},
        };
        for (auto [field, input] : fields) {
            if (!input) continue;
            std::vector<float> values;
            for (auto obj : CCArrayExt<GameObject*>(m_targetObjects)) values.push_back(readField(obj, field));
            if (allEqual(values)) continue;
            Ref<SetGroupIDLayer> self = this;
            addOverlay(m_mainLayer, input, [self, field] {
                static_cast<ZUSetGroupIDLayer*>(self.data())->zuOpenMultiEdit(field);
            });
        }
        handleTouchPriority(this);
    }

    void zuOpenMultiEdit(Field field) {
        std::vector<Entry> entries;
        for (auto obj : CCArrayExt<GameObject*>(m_targetObjects)) entries.push_back({obj, readField(obj, field)});
        if (entries.empty()) return;
        char const* titles[] = {"Edit Z Order", "Edit Editor Layer", "Edit Editor Layer 2"};

        Ref<SetGroupIDLayer> self = this;
        auto popup = MultiEditPopup::create(titles[static_cast<int>(field)], entries, [self, field](std::vector<Entry> const& entries, std::vector<float> const& values) {
            auto layer = static_cast<ZUSetGroupIDLayer*>(self.data());
            std::vector<float> applied;
            for (size_t i = 0; i < entries.size(); i++) {
                auto obj = entries[i].object.data();
                int v = static_cast<int>(std::lround(values[i]));
                if (field == Field::ZOrder) {
                    // Let GD apply it (it also re-sorts the object), one object at a time.
                    auto saved = layer->m_targetObject;
                    layer->m_targetObject = obj;
                    layer->m_zOrderValue = v;
                    layer->updateZOrder();
                    layer->m_targetObject = saved;
                } else if (field == Field::EditorLayer) {
                    obj->m_editorLayer = static_cast<short>(std::max(v, 0));
                } else {
                    obj->m_editorLayer2 = static_cast<short>(std::max(v, 0));
                }
                applied.push_back(readField(obj, field));
            }
            bool same = allEqual(applied);
            int first = applied.empty() ? 0 : static_cast<int>(applied.front());
            if (field == Field::ZOrder) {
                layer->m_zOrderValue = same ? first : -1000;
                layer->updateZOrderLabel();
            } else if (field == Field::EditorLayer) {
                layer->m_editorLayerValue = same ? first : -1;
                if (layer->m_editorLayerInput) layer->m_editorLayerInput->setString(same ? std::to_string(first) : "");
            } else {
                layer->m_editorLayer2Value = same ? first : -1;
                if (layer->m_editorLayer2Input) layer->m_editorLayer2Input->setString(same ? std::to_string(first) : "");
            }
            notify(fmt::format("Edited {} objects", entries.size()), NotificationIcon::Success);
        });
        if (popup) popup->show();
    }
};
