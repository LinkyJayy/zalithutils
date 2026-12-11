// Edit tab D-pad: replaces GD's 20 move buttons with a D-pad plus a 3x3
// "movement type" (step size) selector.
#include "ZalithUtils.hpp"
#include <Geode/modify/EditorUI.hpp>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <optional>
#include <unordered_map>

using namespace zu;

namespace {

constexpr char const* STEP_SAVE_KEY = "dpad-step";

enum Dir { DirLeft = 0, DirRight = 1, DirUp = 2, DirDown = 3 };

// EditCommand values are laid out as Left, Right, Up, Down for each size.
constexpr int CMD_SMALL = 1;
constexpr int CMD_NORMAL = 5;
constexpr int CMD_BIG = 9;
constexpr int CMD_TINY = 13;
constexpr int CMD_HALF = 17;

struct Step {
    int vanillaBase;   // first EditCommand of a vanilla size, or 0 for a custom step
    float units;       // custom step size (30 units = 1 block)
    int iconCommand;   // vanilla "up" button whose icon is shown on the tile
    float iconScale;
    bool yellow;
};

// 3x3 grid, row by row.
constexpr Step STEPS[9] = {
    {CMD_BIG,    0.f,    CMD_BIG + DirUp,    1.0f,  false}, // 5 blocks
    {CMD_NORMAL, 0.f,    CMD_NORMAL + DirUp, 1.0f,  false}, // 1 block
    {CMD_HALF,   0.f,    CMD_HALF + DirUp,   1.0f,  false}, // 1/2 block
    {0,          7.5f,   CMD_NORMAL + DirUp, 0.8f,  false}, // 1/4 block
    {0,          3.75f,  CMD_NORMAL + DirUp, 0.65f, false}, // 1/8 block
    {0,          1.875f, CMD_NORMAL + DirUp, 0.5f,  false}, // 1/16 block
    {CMD_SMALL,  0.f,    CMD_SMALL + DirUp,  1.0f,  false}, // vanilla small
    {CMD_TINY,   0.f,    CMD_TINY + DirUp,   1.0f,  false}, // vanilla tiny
    {0,          1.f,    CMD_NORMAL + DirUp, 0.45f, true},  // 1 unit
};

// "1", "5", "1/2", "1/15"...
std::string stepLabel(float units) {
    if (units <= 0.f) return "?";
    float blocks = units / 30.f;
    if (std::fabs(blocks - std::round(blocks)) < 0.001f) return fmt::format("{}", (int)std::round(blocks));
    float inv = 30.f / units;
    if (std::fabs(inv - std::round(inv)) < 0.001f) return fmt::format("1/{}", (int)std::round(inv));
    return fmt::format("{:.2f}", blocks);
}

// The icon sprite of one of GD's edit buttons.
CCSprite* iconOf(CCMenuItemSpriteExtra* button) {
    if (!button) return nullptr;
    auto image = button->getNormalImage();
    if (!image) return nullptr;
    if (auto bs = typeinfo_cast<ButtonSprite*>(image)) {
        if (bs->m_subSprite) return bs->m_subSprite;
    }
    // Otherwise the smallest sprite placed directly on the button.
    CCSprite* best = nullptr;
    float bestArea = FLT_MAX;
    if (auto children = image->getChildren()) {
        for (auto child : CCArrayExt<CCNode*>(children)) {
            auto spr = typeinfo_cast<CCSprite*>(child);
            if (!spr) continue;
            auto size = spr->getContentSize();
            float area = size.width * size.height;
            if (area > 0.f && area < bestArea) {
                best = spr;
                bestArea = area;
            }
        }
    }
    return best;
}

CCSprite* cloneSprite(CCSprite* src) {
    if (!src) return nullptr;
    auto frame = src->displayFrame();
    if (!frame) return nullptr;
    auto spr = CCSprite::createWithSpriteFrame(frame);
    if (!spr) return nullptr;
    spr->setFlipX(src->isFlipX());
    spr->setFlipY(src->isFlipY());
    spr->setRotation(src->getRotation());
    spr->setColor(src->getColor());
    return spr;
}

CCSprite* frameSprite(char const* name) {
    return CCSprite::createWithSpriteFrameName(name);
}

void fitInto(CCNode* node, float w, float h) {
    auto size = node->getContentSize();
    if (size.width <= 0.f || size.height <= 0.f) return;
    node->setScale(std::min(w / size.width, h / size.height));
}

// Union of the on-screen rects of a node's children.
std::optional<CCRect> worldBounds(CCNode* node) {
    if (!node || !node->getChildren()) return std::nullopt;
    float minX = FLT_MAX, minY = FLT_MAX, maxX = -FLT_MAX, maxY = -FLT_MAX;
    bool any = false;
    for (auto child : CCArrayExt<CCNode*>(node->getChildren())) {
        if (!child->isVisible()) continue;
        auto box = child->boundingBox();
        auto a = node->convertToWorldSpace(box.origin);
        auto b = node->convertToWorldSpace({box.getMaxX(), box.getMaxY()});
        minX = std::min({minX, a.x, b.x});
        maxX = std::max({maxX, a.x, b.x});
        minY = std::min({minY, a.y, b.y});
        maxY = std::max({maxY, a.y, b.y});
        any = true;
    }
    if (!any) return std::nullopt;
    return CCRect(minX, minY, maxX - minX, maxY - minY);
}

}

class $modify(ZUDPadUI, EditorUI) {
    struct Fields {
        Ref<CCMenu> dpadMenu;
        Ref<CCMenu> stepMenu;
        std::vector<CCSprite*> stepTiles;
        CCLabelBMFont* stepLabel = nullptr;
        int step = 1;
    };

    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;

        auto style = Mod::get()->getSettingValue<std::string>("dpad-style");
        if (style != "Off" && m_editButtonBar && m_editButtonBar->m_buttonArray) {
            this->setupDPad(style == "BetterEdit");
        }
        return true;
    }

    void setupDPad(bool betterEditStyle) {
        auto f = m_fields.self();
        auto bar = m_editButtonBar;

        // Pull GD's move buttons (EditCommand 1-20) out of the edit tab.
        std::unordered_map<int, Ref<CCMenuItemSpriteExtra>> moveButtons;
        auto remaining = CCArray::create();
        for (auto obj : CCArrayExt<CCObject*>(bar->m_buttonArray)) {
            auto btn = typeinfo_cast<CCMenuItemSpriteExtra*>(obj);
            int tag = btn ? btn->getTag() : -1;
            if (btn && tag >= 1 && tag <= 20) moveButtons[tag] = btn;
            else remaining->addObject(obj);
        }
        if (moveButtons.empty()) return; // unexpected layout, leave it alone

        constexpr int COLUMNS = 4, ROWS = 3;
        bar->loadFromItems(remaining, COLUMNS, ROWS, false);

        // ---- layout, measured from the reference screenshots ----
        auto winSize = CCDirector::sharedDirector()->getWinSize();
        float toolbar = (m_toolbarHeight > 40.f && m_toolbarHeight < 250.f) ? m_toolbarHeight : 90.f;
        float u = toolbar / 236.f; // screenshot pixels -> points
        float centerY = toolbar / 2.f;

        float left = winSize.width * 0.1375f;
        float right = winSize.width * 0.855f;
        if (auto b = worldBounds(this->getChildByID("toolbar-categories-menu"))) left = b->getMaxX();
        if (auto b = worldBounds(this->getChildByID("toolbar-toggles-menu"))) right = b->getMinX();
        if (right - left < winSize.width * 0.3f) {
            left = winSize.width * 0.1375f;
            right = winSize.width * 0.855f;
        }
        float span = right - left;
        float slotA = left + span * 0.159f;
        float slotB = left + span * 0.471f;
        float barX = left + span * 0.809f;

        // Move the remaining edit buttons to the right-hand slot.
        int perPage = std::min<int>(COLUMNS * ROWS, remaining->count());
        float minX = FLT_MAX, maxX = -FLT_MAX, minY = FLT_MAX, maxY = -FLT_MAX;
        for (int i = 0; i < perPage; i++) {
            auto btn = static_cast<CCNode*>(remaining->objectAtIndex(i));
            if (!btn->getParent()) continue;
            auto box = btn->boundingBox();
            auto a = btn->getParent()->convertToWorldSpace(box.origin);
            auto b = btn->getParent()->convertToWorldSpace({box.getMaxX(), box.getMaxY()});
            minX = std::min({minX, a.x, b.x});
            maxX = std::max({maxX, a.x, b.x});
            minY = std::min({minY, a.y, b.y});
            maxY = std::max({maxY, a.y, b.y});
        }
        if (minX < maxX) {
            bar->setPositionX(bar->getPositionX() + barX - (minX + maxX) / 2.f);
            centerY = (minY + maxY) / 2.f;
        }

        bool dpadInMiddle = Mod::get()->getSettingValue<bool>("dpad-in-middle");
        float dpadX = dpadInMiddle ? slotB : slotA;
        float stepX = dpadInMiddle ? slotA : slotB;

        // ---- D-pad ----
        auto dpad = CCMenu::create();
        dpad->setID("dpad-menu"_spr);
        dpad->setPosition({dpadX, centerY});
        dpad->setContentSize({0.f, 0.f});
        this->addChild(dpad, bar->getZOrder());
        f->dpadMenu = dpad;

        // BetterEdit style reuses GD's own "big move" buttons.
        bool haveBig = moveButtons.contains(CMD_BIG + DirLeft) && moveButtons.contains(CMD_BIG + DirRight) &&
            moveButtons.contains(CMD_BIG + DirUp) && moveButtons.contains(CMD_BIG + DirDown);
        if (betterEditStyle && haveBig) {
            CCPoint offsets[4] = {{-100.f * u, 0.f}, {100.f * u, 0.f}, {0.f, 70.f * u}, {0.f, -70.f * u}};
            for (int dir = 0; dir < 4; dir++) {
                auto btn = moveButtons[CMD_BIG + dir].data();
                btn->removeFromParentAndCleanup(false);
                btn->setTarget(this, menu_selector(ZUDPadUI::onZUDPad));
                btn->setTag(dir);
                btn->setID(fmt::format("{}-{}", "dpad"_spr, dir));
                btn->setScale(1.f);
                fitInto(btn, 76.f * u, 76.f * u);
                btn->setPosition(offsets[dir]);
                btn->setVisible(true);
                btn->setEnabled(true);
                dpad->addChild(btn);
            }
        } else {
            CCPoint offsets[4] = {{-91.f * u, 0.f}, {91.f * u, 0.f}, {0.f, 67.f * u}, {0.f, -67.f * u}};
            float rotations[4] = {-90.f, 90.f, 0.f, 180.f};
            for (int dir = 0; dir < 4; dir++) {
                auto spr = frameSprite("ZU_dpadArrow.png"_spr);
                if (!spr) continue;
                // the arrow points up; rotated it is 68 tall -> sideways it is 68 wide
                fitInto(spr, 80.f * u, 70.f * u);
                auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(ZUDPadUI::onZUDPad));
                btn->setTag(dir);
                btn->setID(fmt::format("{}-{}", "dpad"_spr, dir));
                btn->setRotation(rotations[dir]);
                btn->setPosition(offsets[dir]);
                dpad->addChild(btn);
            }
        }

        auto label = CCLabelBMFont::create("1", "bigFont.fnt");
        label->setID("dpad-step-label"_spr);
        label->setPosition({0.f, 0.f});
        dpad->addChild(label, 5);
        f->stepLabel = label;

        // ---- movement type (step size) grid ----
        auto steps = CCMenu::create();
        steps->setID("dpad-steps-menu"_spr);
        steps->setPosition({stepX, centerY});
        steps->setContentSize({0.f, 0.f});
        this->addChild(steps, bar->getZOrder());
        f->stepMenu = steps;

        for (int i = 0; i < 9; i++) {
            auto const& def = STEPS[i];
            auto tile = frameSprite("ZU_stepTile.png"_spr);
            if (!tile) continue;
            fitInto(tile, 75.f * u, 58.f * u);
            auto tileSize = tile->getContentSize();

            CCSprite* icon = nullptr;
            if (moveButtons.contains(def.iconCommand)) icon = cloneSprite(iconOf(moveButtons[def.iconCommand].data()));
            if (icon) {
                fitInto(icon, tileSize.width * 0.62f, tileSize.height * 0.62f);
                icon->setScale(icon->getScale() * def.iconScale);
                if (def.yellow) icon->setColor({255, 220, 40});
                icon->setPosition({tileSize.width / 2.f, tileSize.height / 2.f});
                tile->addChild(icon);
            } else {
                auto text = CCLabelBMFont::create(stepLabel(this->stepUnits(i)).c_str(), "bigFont.fnt");
                fitInto(text, tileSize.width * 0.7f, tileSize.height * 0.5f);
                text->setColor({30, 30, 30});
                text->setPosition({tileSize.width / 2.f, tileSize.height / 2.f});
                tile->addChild(text);
            }

            auto btn = CCMenuItemSpriteExtra::create(tile, this, menu_selector(ZUDPadUI::onZUStep));
            btn->setTag(i);
            btn->setID(fmt::format("{}-{}", "step"_spr, i));
            int col = i % 3, row = i / 3;
            btn->setPosition({(col - 1) * 94.f * u, (1 - row) * 70.f * u});
            steps->addChild(btn);
            f->stepTiles.push_back(tile);
        }

        // Anything we didn't reuse is no longer needed.
        for (auto& [tag, btn] : moveButtons) {
            if (btn->getParent() != dpad) btn->removeFromParent();
        }

        this->selectZUStep(std::clamp(Mod::get()->getSavedValue<int>(STEP_SAVE_KEY, 1), 0, 8));
        this->schedule(schedule_selector(ZUDPadUI::syncZUDPad));
        this->syncZUDPad(0.f);
    }

    float stepUnits(int index) {
        auto const& def = STEPS[index];
        if (def.vanillaBase) {
            return std::fabs(this->moveForCommand(static_cast<EditCommand>(def.vanillaBase + DirUp)).y);
        }
        return def.units;
    }

    void selectZUStep(int index) {
        auto f = m_fields.self();
        f->step = index;
        Mod::get()->setSavedValue<int>(STEP_SAVE_KEY, index);
        auto cache = CCSpriteFrameCache::sharedSpriteFrameCache();
        auto normal = cache->spriteFrameByName("ZU_stepTile.png"_spr);
        auto selected = cache->spriteFrameByName("ZU_stepTileSel.png"_spr);
        for (size_t i = 0; i < f->stepTiles.size(); i++) {
            auto frame = (int)i == index ? selected : normal;
            if (frame) f->stepTiles[i]->setDisplayFrame(frame);
        }
        if (f->stepLabel) {
            f->stepLabel->setString(stepLabel(this->stepUnits(index)).c_str());
            f->stepLabel->setScale(1.f);
            float h = (m_toolbarHeight > 40.f && m_toolbarHeight < 250.f ? m_toolbarHeight : 90.f) / 236.f;
            fitInto(f->stepLabel, 60.f * h, 28.f * h);
        }
    }

    void onZUStep(CCObject* sender) {
        this->selectZUStep(std::clamp(sender->getTag(), 0, 8));
    }

    void onZUDPad(CCObject* sender) {
        int dir = std::clamp(sender->getTag(), 0, 3);
        auto const& def = STEPS[m_fields->step];
        if (def.vanillaBase) {
            this->moveObjectCall(static_cast<EditCommand>(def.vanillaBase + dir));
            return;
        }

        auto selected = this->getSelectedObjects();
        if (!selected || selected->count() == 0) return;
        float s = def.units;
        CCPoint offsets[4] = {{-s, 0.f}, {s, 0.f}, {0.f, s}, {0.f, -s}};
        m_editorLayer->addToUndoList(UndoObject::createWithTransformObjects(selected, UndoCommand::Transform), false);
        for (auto obj : CCArrayExt<GameObject*>(selected)) {
            this->moveObject(obj, offsets[dir]);
        }
        this->updateObjectInfoLabel();
    }

    // Our menus follow the edit tab's visibility (tab switches, hidden UI, playtest).
    void syncZUDPad(float) {
        auto f = m_fields.self();
        bool visible = m_editButtonBar && m_editButtonBar->isVisible();
        if (f->dpadMenu) f->dpadMenu->setVisible(visible);
        if (f->stepMenu) f->stepMenu->setVisible(visible);
    }
};
