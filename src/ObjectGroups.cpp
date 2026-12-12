// Object Groups: named sets of object types (e.g. "Spikes" = every spike).
// Built-in presets plus your own groups, which can be created, edited and
// deleted. "Select" selects every object of those types in the level.
#include "ZalithUtils.hpp"
#include "ObjectGroupPresets.hpp"
#include <Geode/modify/EditorUI.hpp>
#include <algorithm>
#include <functional>
#include <set>
#include <unordered_set>

using namespace zu;

namespace {

constexpr char const* SAVE_KEY = "object-groups";
constexpr size_t ROWS_PER_PAGE = 4;

struct ObjGroup {
    std::string name;
    std::vector<int> ids;
    bool preset = false;
};

std::vector<ObjGroup> loadCustomGroups() {
    std::vector<ObjGroup> out;
    auto value = Mod::get()->getSavedValue<matjson::Value>(SAVE_KEY);
    if (!value.isArray()) return out;
    for (auto const& entry : value) {
        ObjGroup g;
        g.name = entry["name"].asString().unwrapOr("Group");
        if (entry["ids"].isArray()) {
            for (auto const& id : entry["ids"]) {
                if (auto n = id.asInt()) g.ids.push_back(static_cast<int>(n.unwrap()));
            }
        }
        out.push_back(std::move(g));
    }
    return out;
}

void saveCustomGroups(std::vector<ObjGroup> const& groups) {
    std::vector<matjson::Value> list;
    for (auto const& g : groups) {
        std::vector<matjson::Value> ids;
        for (int id : g.ids) ids.push_back(id);
        list.push_back(matjson::makeObject({{"name", g.name}, {"ids", matjson::Value(ids)}}));
    }
    Mod::get()->setSavedValue(SAVE_KEY, matjson::Value(list));
}

std::vector<ObjGroup> allGroups() {
    std::vector<ObjGroup> out;
    for (auto const& p : objectGroupPresets()) out.push_back({p.name, p.ids, true});
    for (auto& g : loadCustomGroups()) out.push_back(std::move(g));
    return out;
}

// Every object ID in a preset that contains `id` ("similar objects").
std::vector<int> similarTo(int id) {
    std::vector<int> out;
    for (auto const& p : objectGroupPresets()) {
        if (std::find(p.ids.begin(), p.ids.end(), id) != p.ids.end()) out.insert(out.end(), p.ids.begin(), p.ids.end());
    }
    return out;
}

void addIds(std::vector<int>& ids, std::vector<int> const& more) {
    std::set<int> set(ids.begin(), ids.end());
    set.insert(more.begin(), more.end());
    ids.assign(set.begin(), set.end());
}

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

CCMenuItemSpriteExtra* smallButton(char const* text, char const* bg, std::function<void()> cb) {
    auto spr = ButtonSprite::create(text, "goldFont.fnt", bg, 0.6f);
    spr->setScale(0.7f);
    return CCMenuItemExt::createSpriteExtra(spr, [cb](auto) { cb(); });
}

CCMenu* fullMenu(CCNode* parent, CCSize size) {
    auto menu = CCMenu::create();
    menu->ignoreAnchorPointForPosition(false);
    menu->setAnchorPoint({0.f, 0.f});
    menu->setContentSize(size);
    menu->setPosition({0.f, 0.f});
    parent->addChild(menu, 5);
    return menu;
}

CCNode* listBackground(CCNode* holder) {
    auto size = holder->getContentSize();
    auto bg = CCScale9Sprite::create("square02_001.png", {0.f, 0.f, 80.f, 80.f});
    bg->setColor({0, 0, 0});
    bg->setOpacity(70);
    bg->setContentSize(size + CCSize{6.f, 6.f});
    bg->setPosition(size / 2.f);
    holder->addChild(bg);
    return bg;
}

void addPageArrows(CCNode* holder, CCMenu* menu, size_t page, size_t pages, std::function<void(int)> onPage) {
    if (pages <= 1) return;
    auto size = holder->getContentSize();
    for (int dir : {-1, 1}) {
        auto spr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        spr->setScale(0.4f);
        spr->setFlipX(dir > 0);
        auto btn = CCMenuItemExt::createSpriteExtra(spr, [onPage, dir](auto) { onPage(dir); });
        btn->setPosition({dir < 0 ? -12.f : size.width + 12.f, size.height / 2.f});
        menu->addChild(btn);
    }
    auto label = CCLabelBMFont::create(fmt::format("{}/{}", page + 1, pages).c_str(), "goldFont.fnt");
    label->setScale(0.35f);
    label->setPosition({size.width / 2.f, -8.f});
    holder->addChild(label);
}

// ================= edit one group =================

class GroupEditPopup : public Popup {
protected:
    ObjGroup m_group;
    std::function<void(ObjGroup const&)> m_onSave;
    EditorUI* m_ui = nullptr;
    TextInput* m_name = nullptr;
    CCNode* m_list = nullptr;
    CCMenuItemToggler* m_similar = nullptr;
    size_t m_page = 0;

    bool init(ObjGroup group, EditorUI* ui, std::function<void(ObjGroup const&)> onSave) {
        if (!Popup::init(380.f, 280.f)) return false;
        m_group = std::move(group);
        m_ui = ui;
        m_onSave = std::move(onSave);
        this->setTitle("Edit Object Group");

        m_name = TextInput::create(220.f, "Group name");
        m_name->setString(m_group.name);
        m_name->setMaxCharCount(30);
        m_name->setScale(0.75f);
        m_mainLayer->addChildAtPosition(m_name, Anchor::Top, {0.f, -50.f});

        m_list = CCNode::create();
        m_list->setContentSize({300.f, 116.f});
        m_list->setAnchorPoint({0.5f, 0.5f});
        m_mainLayer->addChildAtPosition(m_list, Anchor::Center, {0.f, 5.f});

        auto menu = CCMenu::create();
        menu->ignoreAnchorPointForPosition(false);
        menu->setContentSize(m_mainLayer->getContentSize());
        m_mainLayer->addChildAtPosition(menu, Anchor::Center, {0.f, 0.f}, false);

        auto add = smallButton("Add Selected", "GJ_button_02.png", [this] { this->onAddSelected(); });
        menu->addChildAtPosition(add, Anchor::Bottom, {-95.f, 62.f});
        m_similar = CCMenuItemExt::createTogglerWithStandardSprites(0.55f, [](auto) {});
        m_similar->toggle(true);
        menu->addChildAtPosition(m_similar, Anchor::Bottom, {5.f, 62.f});
        auto simLabel = CCLabelBMFont::create("+ similar objects", "bigFont.fnt");
        simLabel->setScale(0.3f);
        simLabel->setAnchorPoint({0.f, 0.5f});
        m_mainLayer->addChildAtPosition(simLabel, Anchor::Bottom, {20.f, 62.f});

        auto cancel = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create("Cancel", "goldFont.fnt", "GJ_button_01.png", 0.8f), [this](auto) { this->onClose(nullptr); }
        );
        menu->addChildAtPosition(cancel, Anchor::Bottom, {-60.f, 25.f});
        auto save = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create("Save", "goldFont.fnt", "GJ_button_01.png", 0.8f), [this](auto) { this->onSave(); }
        );
        menu->addChildAtPosition(save, Anchor::Bottom, {60.f, 25.f});

        this->rebuild();
        return true;
    }

    void rebuild() {
        m_list->removeAllChildren();
        listBackground(m_list);
        auto size = m_list->getContentSize();
        auto& ids = m_group.ids;
        if (ids.empty()) {
            auto empty = CCLabelBMFont::create("Select objects in the editor,\nthen press Add Selected", "goldFont.fnt");
            empty->setAlignment(kCCTextAlignmentCenter);
            empty->setScale(0.45f);
            empty->setPosition(size / 2.f);
            m_list->addChild(empty);
            return;
        }

        // Two columns of IDs.
        constexpr size_t PER_PAGE = ROWS_PER_PAGE * 2;
        size_t pages = (ids.size() + PER_PAGE - 1) / PER_PAGE;
        m_page = std::min(m_page, pages - 1);
        size_t first = m_page * PER_PAGE;
        size_t last = std::min(ids.size(), first + PER_PAGE);
        auto menu = fullMenu(m_list, size);
        float rowH = size.height / ROWS_PER_PAGE;
        for (size_t i = first; i < last; i++) {
            size_t slot = i - first;
            float x = slot < ROWS_PER_PAGE ? 0.f : size.width / 2.f;
            float y = size.height - rowH * ((slot % ROWS_PER_PAGE) + 0.5f);
            int id = ids[i];
            if (auto icon = GameObject::createWithKey(id)) {
                auto s = icon->getContentSize();
                icon->setScale(20.f / std::max({s.width, s.height, 1.f}));
                icon->setPosition({x + 18.f, y});
                m_list->addChild(icon);
            }
            auto label = CCLabelBMFont::create(fmt::format("ID {}", id).c_str(), "goldFont.fnt");
            label->setScale(0.45f);
            label->setAnchorPoint({0.f, 0.5f});
            label->setPosition({x + 34.f, y});
            m_list->addChild(label);
            auto removeSpr = CCSprite::createWithSpriteFrameName("GJ_deleteIcon_001.png");
            removeSpr->setScale(0.5f);
            auto remove = CCMenuItemExt::createSpriteExtra(removeSpr, [this, id](auto) {
                std::erase(m_group.ids, id);
                this->rebuild();
            });
            remove->setPosition({x + size.width / 2.f - 16.f, y});
            menu->addChild(remove);
        }
        addPageArrows(m_list, menu, m_page, pages, [this, pages](int dir) {
            m_page = (m_page + pages + dir) % pages;
            this->rebuild();
        });
    }

    void onAddSelected() {
        auto selected = m_ui ? m_ui->getSelectedObjects() : nullptr;
        if (!selected || selected->count() == 0) {
            notify("Select some objects in the editor first", NotificationIcon::Warning);
            return;
        }
        std::vector<int> more;
        for (auto obj : CCArrayExt<GameObject*>(selected)) {
            more.push_back(obj->m_objectID);
            if (m_similar->isToggled()) {
                auto similar = similarTo(obj->m_objectID);
                more.insert(more.end(), similar.begin(), similar.end());
            }
        }
        auto before = m_group.ids.size();
        addIds(m_group.ids, more);
        notify(fmt::format("Added {} object type{}", m_group.ids.size() - before, m_group.ids.size() - before == 1 ? "" : "s"));
        this->rebuild();
    }

    void onSave() {
        m_group.name = m_name->getString();
        if (m_group.name.empty()) m_group.name = "Group";
        if (m_group.ids.empty()) {
            notify("Add at least one object first", NotificationIcon::Warning);
            return;
        }
        m_group.preset = false;
        if (m_onSave) m_onSave(m_group);
        this->onClose(nullptr);
    }

public:
    static GroupEditPopup* create(ObjGroup group, EditorUI* ui, std::function<void(ObjGroup const&)> onSave) {
        auto ret = new GroupEditPopup();
        if (ret->init(std::move(group), ui, std::move(onSave))) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

// ================= list of groups =================

class ObjectGroupsPopup : public Popup {
protected:
    EditorUI* m_ui = nullptr;
    CCNode* m_list = nullptr;
    CCMenuItemToggler* m_onlySelection = nullptr;
    size_t m_page = 0;

    bool init(EditorUI* ui) {
        if (!Popup::init(400.f, 270.f)) return false;
        m_ui = ui;
        this->setTitle("Object Groups");

        m_list = CCNode::create();
        m_list->setContentSize({350.f, 150.f});
        m_list->setAnchorPoint({0.5f, 0.5f});
        m_mainLayer->addChildAtPosition(m_list, Anchor::Center, {0.f, 15.f});

        auto menu = CCMenu::create();
        menu->ignoreAnchorPointForPosition(false);
        menu->setContentSize(m_mainLayer->getContentSize());
        m_mainLayer->addChildAtPosition(menu, Anchor::Center, {0.f, 0.f}, false);

        auto newBtn = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create("New Group", "goldFont.fnt", "GJ_button_01.png", 0.7f), [this](auto) { this->onNew(); }
        );
        menu->addChildAtPosition(newBtn, Anchor::Bottom, {110.f, 25.f});

        m_onlySelection = CCMenuItemExt::createTogglerWithStandardSprites(0.55f, [](auto) {});
        menu->addChildAtPosition(m_onlySelection, Anchor::Bottom, {-170.f, 25.f});
        auto onlyLabel = CCLabelBMFont::create("Only in current selection", "bigFont.fnt");
        onlyLabel->setScale(0.3f);
        onlyLabel->setAnchorPoint({0.f, 0.5f});
        m_mainLayer->addChildAtPosition(onlyLabel, Anchor::Bottom, {-155.f, 25.f});

        this->rebuild();
        return true;
    }

    void rebuild() {
        m_list->removeAllChildren();
        listBackground(m_list);
        auto size = m_list->getContentSize();
        auto groups = allGroups();
        size_t presetCount = objectGroupPresets().size();

        size_t pages = std::max<size_t>(1, (groups.size() + ROWS_PER_PAGE - 1) / ROWS_PER_PAGE);
        m_page = std::min(m_page, pages - 1);
        size_t first = m_page * ROWS_PER_PAGE;
        size_t last = std::min(groups.size(), first + ROWS_PER_PAGE);
        auto menu = fullMenu(m_list, size);
        float rowH = size.height / ROWS_PER_PAGE;

        for (size_t i = first; i < last; i++) {
            auto const& g = groups[i];
            float y = size.height - rowH * ((i - first) + 0.5f);

            if (!g.ids.empty()) {
                if (auto icon = GameObject::createWithKey(g.ids.front())) {
                    auto s = icon->getContentSize();
                    icon->setScale(22.f / std::max({s.width, s.height, 1.f}));
                    icon->setPosition({20.f, y});
                    m_list->addChild(icon);
                }
            }
            auto name = CCLabelBMFont::create(g.name.c_str(), "bigFont.fnt");
            name->setAnchorPoint({0.f, 0.5f});
            name->setScale(std::min(0.45f, 130.f / std::max(1.f, name->getContentSize().width)));
            name->setPosition({38.f, y + 6.f});
            m_list->addChild(name);
            auto info = CCLabelBMFont::create(
                fmt::format("{}{} object type{}", g.preset ? "Preset - " : "", g.ids.size(), g.ids.size() == 1 ? "" : "s").c_str(),
                "goldFont.fnt"
            );
            info->setAnchorPoint({0.f, 0.5f});
            info->setScale(0.32f);
            info->setPosition({38.f, y - 8.f});
            m_list->addChild(info);

            auto select = smallButton("Select", "GJ_button_01.png", [this, g] { this->onSelect(g); });
            select->setPosition({size.width - 132.f, y});
            menu->addChild(select);

            if (g.preset) {
                // Presets can't change, but can be copied into your own group.
                auto copy = smallButton("Copy", "GJ_button_02.png", [this, g] {
                    ObjGroup copy = g;
                    copy.name = g.name + " Copy";
                    this->openEditor(copy, -1);
                });
                copy->setPosition({size.width - 70.f, y});
                menu->addChild(copy);
            } else {
                int customIndex = static_cast<int>(i - presetCount);
                auto edit = smallButton("Edit", "GJ_button_02.png", [this, g, customIndex] { this->openEditor(g, customIndex); });
                edit->setPosition({size.width - 80.f, y});
                menu->addChild(edit);
                auto delSpr = CCSprite::createWithSpriteFrameName("GJ_deleteIcon_001.png");
                delSpr->setScale(0.6f);
                auto del = CCMenuItemExt::createSpriteExtra(delSpr, [this, g, customIndex](auto) {
                    createQuickPopup("Delete Group", fmt::format("Delete the group <cy>{}</c>?", g.name), "Cancel", "Delete",
                        [this, customIndex](auto, bool yes) {
                            if (!yes) return;
                            auto custom = loadCustomGroups();
                            if (customIndex >= 0 && customIndex < static_cast<int>(custom.size())) {
                                custom.erase(custom.begin() + customIndex);
                                saveCustomGroups(custom);
                            }
                            this->rebuild();
                        });
                });
                del->setPosition({size.width - 30.f, y});
                menu->addChild(del);
            }
        }
        addPageArrows(m_list, menu, m_page, pages, [this, pages](int dir) {
            m_page = (m_page + pages + dir) % pages;
            this->rebuild();
        });
    }

    // index -1 = new group
    void openEditor(ObjGroup group, int index) {
        Ref<ObjectGroupsPopup> self = this;
        auto popup = GroupEditPopup::create(std::move(group), m_ui, [self, index](ObjGroup const& saved) {
            auto custom = loadCustomGroups();
            if (index >= 0 && index < static_cast<int>(custom.size())) custom[index] = saved;
            else custom.push_back(saved);
            saveCustomGroups(custom);
            self->rebuild();
            notify(fmt::format("Saved \"{}\"", saved.name), NotificationIcon::Success);
        });
        if (popup) popup->show();
    }

    // New group from the selection (and similar objects).
    void onNew() {
        ObjGroup group;
        group.name = fmt::format("Group {}", loadCustomGroups().size() + 1);
        if (auto selected = m_ui->getSelectedObjects()) {
            std::vector<int> ids;
            for (auto obj : CCArrayExt<GameObject*>(selected)) {
                ids.push_back(obj->m_objectID);
                auto similar = similarTo(obj->m_objectID);
                ids.insert(ids.end(), similar.begin(), similar.end());
            }
            addIds(group.ids, ids);
        }
        this->openEditor(group, -1);
    }

    void onSelect(ObjGroup const& group) {
        std::unordered_set<int> ids(group.ids.begin(), group.ids.end());
        CCArray* source = m_ui->m_editorLayer->m_objects;
        Ref<CCArray> selection;
        if (m_onlySelection->isToggled()) {
            selection = CCArray::create();
            if (auto sel = m_ui->getSelectedObjects()) selection->addObjectsFromArray(sel);
            source = selection;
        }
        auto matches = CCArray::create();
        for (auto obj : CCArrayExt<GameObject*>(source)) {
            if (obj && ids.contains(obj->m_objectID)) matches->addObject(obj);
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
    static ObjectGroupsPopup* create(EditorUI* ui) {
        auto ret = new ObjectGroupsPopup();
        if (ret->init(ui)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

}

class $modify(ZUObjectGroupsUI, EditorUI) {
    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;
        auto btn = CCMenuItemSpriteExtra::create(
            sideButtonSprite("Obj\nGroups", "GJ_button_03.png"), this, menu_selector(ZUObjectGroupsUI::onZUObjectGroups)
        );
        btn->setID("object-groups-button"_spr);
        if (auto menu = this->getChildByID("editor-buttons-menu")) {
            menu->addChild(btn);
            menu->updateLayout();
        } else {
            auto winSize = CCDirector::sharedDirector()->getWinSize();
            auto own = CCMenu::create();
            own->setID("object-groups-menu"_spr);
            own->setPosition({winSize.width - 70.f, winSize.height / 2.f - 84.f});
            own->addChild(btn);
            this->addChild(own, 10);
        }
        return true;
    }

    void onZUObjectGroups(CCObject*) {
        if (auto popup = ObjectGroupsPopup::create(this)) popup->show();
    }
};
