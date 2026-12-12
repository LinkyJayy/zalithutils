// Edit tab options:
//  - "BetterEdit D-Pad": GD's D-pad arrows become GD's classic blue move buttons
//  - "BetterEdit Move Menu": the whole edit tab becomes a BetterEdit-style move
//    menu (move buttons grouped into small D-pads, 4 per page, plus the other
//    edit buttons in a row underneath)
//  - swap the D-pad with the movement type (step) buttons
#include "ZalithUtils.hpp"
#include <Geode/modify/EditorUI.hpp>
#include <algorithm>
#include <cfloat>
#include <optional>
#include <unordered_set>

using namespace zu;

namespace {

constexpr char const* STYLE_DEFAULT = "Default";
constexpr char const* STYLE_BE_DPAD = "BetterEdit D-Pad";
constexpr char const* STYLE_BE_MENU = "BetterEdit Move Menu";

// GD 2.2's own move commands (left; right/up/down follow).
constexpr int CMD_QUARTER = 21;
constexpr int CMD_EIGHTH = 29;
constexpr int CMD_CUSTOM = 33; // the D-pad's custom step

// How GD's D-pad draws each of its 9 movement types (step buttons 0..8).
struct StepLook {
    char const* suffix; // edit_<dir>Btn<suffix>_001.png
    float scale;
    ccColor3B color;
};
constexpr ccColor3B WHITE = {255, 255, 255};
constexpr ccColor3B YELLOW = {255, 226, 74};
constexpr ccColor3B PINK = {255, 130, 220};
constexpr StepLook STEP_LOOKS[9] = {
    {"3", 1.f, WHITE},   // 5 blocks
    {"2", 1.f, WHITE},   // 1 block
    {"", 1.f, PINK},     // custom
    {"5", 1.f, WHITE},   // 1/2
    {"5", 0.8f, WHITE},  // 1/4
    {"5", 0.7f, WHITE},  // 1/8
    {"", 1.f, YELLOW},   // 2 units
    {"", 0.75f, YELLOW}, // 0.5 units
    {"", 0.5f, YELLOW},  // 0.1 units
};
// GD's D-pad arrows are created in this order.
constexpr char const* ARROW_DIRS[4] = {"left", "right", "up", "down"};

// One group of the move menu: four buttons (left, right, up, down).
struct MoveGroupDef {
    char const* suffix;  // frame suffix: edit_<dir>Btn<suffix>_001.png
    int baseCommand;     // EditCommand for "left"; right/up/down follow
    char const* label;
    float iconScale;
};

// Same order and frames as GD's legacy edit tab, then BetterEdit's extras.
constexpr MoveGroupDef MOVE_GROUPS[] = {
    {"",  1,           "",      1.f},  // small
    {"2", 5,           "",      1.f},  // normal (1 block)
    {"3", 9,           "",      1.f},  // big (5 blocks)
    {"",  13,          "",      0.8f}, // tiny
    {"5", 17,          "1/2",   1.f},  // half
    {"5", CMD_QUARTER, "1/4",   1.f},
    {"5", CMD_EIGHTH,  "1/8",   1.f},
    {"",  CMD_CUSTOM,  "Custom", 1.f}, // GD 2.2's custom move step
};
constexpr size_t GROUPS_PER_PAGE = 4;

std::vector<CCNode*> nodesOf(CCArray* array) {
    std::vector<CCNode*> out;
    if (!array) return out;
    for (auto obj : CCArrayExt<CCObject*>(array)) {
        if (auto node = typeinfo_cast<CCNode*>(obj); node && node->getParent()) out.push_back(node);
    }
    return out;
}

std::optional<CCRect> worldBox(std::vector<CCNode*> const& nodes) {
    float minX = FLT_MAX, minY = FLT_MAX, maxX = -FLT_MAX, maxY = -FLT_MAX;
    bool any = false;
    for (auto node : nodes) {
        auto parent = node->getParent();
        if (!parent) continue;
        auto box = node->boundingBox();
        auto a = parent->convertToWorldSpace(box.origin);
        auto b = parent->convertToWorldSpace({box.getMaxX(), box.getMaxY()});
        minX = std::min({minX, a.x, b.x});
        maxX = std::max({maxX, a.x, b.x});
        minY = std::min({minY, a.y, b.y});
        maxY = std::max({maxY, a.y, b.y});
        any = true;
    }
    if (!any) return std::nullopt;
    return CCRect(minX, minY, maxX - minX, maxY - minY);
}

// Moves a node horizontally by `dx` screen points, whatever its parent's transform.
void shiftWorld(CCNode* node, float dx) {
    auto parent = node ? node->getParent() : nullptr;
    if (!parent) return;
    auto world = parent->convertToWorldSpace(node->getPosition());
    node->setPosition(parent->convertToNodeSpace(world + CCPoint{dx, 0.f}));
}

// Shifts a group of buttons. If they sit alone in their own menu, the menu is
// moved instead (so layouts that get re-applied later keep the change).
void shiftGroup(std::vector<CCNode*> const& nodes, CCNode* extra, CCNode* root, float dx) {
    if (nodes.empty()) return;
    std::unordered_set<CCNode*> members(nodes.begin(), nodes.end());
    if (extra) members.insert(extra);

    auto parent = nodes.front()->getParent();
    bool sameParent = std::all_of(nodes.begin(), nodes.end(), [&](CCNode* n) { return n->getParent() == parent; });
    if (sameParent && parent && parent != root && parent->getParent()) {
        bool exclusive = true;
        for (auto child : CCArrayExt<CCNode*>(parent->getChildren())) {
            if (!members.contains(child)) {
                exclusive = false;
                break;
            }
        }
        if (exclusive) {
            shiftWorld(parent, dx);
            if (extra && extra->getParent() != parent) shiftWorld(extra, dx);
            return;
        }
    }
    for (auto node : nodes) shiftWorld(node, dx);
    if (extra) shiftWorld(extra, dx);
}

void collectButtons(CCNode* node, std::unordered_set<CCObject*> const& skip, std::vector<CCMenuItemSpriteExtra*>& out) {
    if (!node || !node->getChildren()) return;
    for (auto child : CCArrayExt<CCNode*>(node->getChildren())) {
        if (auto btn = typeinfo_cast<CCMenuItemSpriteExtra*>(child)) {
            if (!skip.contains(btn)) out.push_back(btn);
            continue;
        }
        collectButtons(child, skip, out);
    }
}

}

class $modify(ZUDPadUI, EditorUI) {
    struct ArrowState {
        Ref<CCMenuItemSpriteExtra> button;
        Ref<CCNode> image;
        float scale = 1.f;
        float baseScale = 1.f;
        float rotation = 0.f;
        float target = 0.f; // on-screen size of GD's arrow
    };

    // Where a borrowed edit button came from, so it can be put back.
    struct BorrowedButton {
        Ref<CCMenuItemSpriteExtra> button;
        Ref<CCNode> parent;
        CCPoint position;
        float scale = 1.f;
        float baseScale = 1.f;
        int zOrder = 0;
        bool visible = true;
    };

    struct Fields {
        // D-pad tweaks
        CCNode* dpadNode = nullptr;
        std::vector<ArrowState> arrows;
        bool betterEdit = false;
        bool swapped = false;

        // Move menu
        bool moveMenuOn = false;
        CCNode* moveMenuSource = nullptr;
        Ref<CCNode> moveMenu;
        CCNode* groupRow = nullptr;
        std::vector<CCNode*> groups;
        size_t page = 0;
        std::vector<BorrowedButton> borrowed;

        bool uiShown = true;
    };

    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;
        this->queueZUDPad();
        this->schedule(schedule_selector(ZUDPadUI::syncZUMoveMenu));
        return true;
    }

    // GD rebuilds the edit tab here (e.g. when edit tab options change).
    void createMoveMenu() {
        EditorUI::createMoveMenu();
        this->queueZUDPad();
    }

    void showUI(bool show) {
        EditorUI::showUI(show);
        m_fields->uiShown = show;
    }

    // The BetterEdit D-pad's icons follow the selected movement type.
    void setDpadStep(int step) {
        EditorUI::setDpadStep(step);
        if (m_fields->betterEdit) this->applyBetterEditArrows();
    }

    // Wait a frame so GD and Node IDs have finished laying the edit tab out.
    void queueZUDPad() {
        Ref<EditorUI> self = this;
        Loader::get()->queueInMainThread([self] {
            static_cast<ZUDPadUI*>(self.data())->applyZUDPad();
        });
    }

    void onZUNoop(CCObject*) {}

    void applyZUDPad() {
        auto f = m_fields.self();
        auto style = Mod::get()->getSettingValue<std::string>("dpad-style");

        // ---- BetterEdit move menu ----
        bool wantMenu = style == STYLE_BE_MENU;
        CCNode* source = m_dpadMoveNode ? m_dpadMoveNode : static_cast<CCNode*>(m_editButtonBar);
        if (f->moveMenuOn && (!wantMenu || source != f->moveMenuSource)) {
            this->disableMoveMenu();
        }
        if (wantMenu && !f->moveMenuOn && source) {
            this->enableMoveMenu(source);
        }

        // ---- D-pad tweaks (GD's D-pad edit tab only) ----
        if (!m_dpadMoveNode || !m_dpadArrowButtons || !m_dpadStepButtons) return;

        // A rebuilt D-pad starts out vanilla again.
        bool fresh = f->dpadNode != m_dpadMoveNode || f->arrows.size() != m_dpadArrowButtons->count() ||
            (!f->arrows.empty() && f->arrows.front().button.data() != m_dpadArrowButtons->objectAtIndex(0));
        if (fresh) {
            f->dpadNode = m_dpadMoveNode;
            f->arrows.clear();
            f->betterEdit = false;
            f->swapped = false;
            for (auto obj : CCArrayExt<CCObject*>(m_dpadArrowButtons)) {
                auto btn = typeinfo_cast<CCMenuItemSpriteExtra*>(obj);
                ArrowState state;
                state.button = btn;
                if (btn) {
                    state.image = btn->getNormalImage();
                    state.scale = btn->getScale();
                    state.baseScale = btn->m_baseScale;
                    state.rotation = btn->getRotation();
                    auto size = btn->getContentSize();
                    state.target = std::max(size.width, size.height) * state.scale;
                }
                f->arrows.push_back(state);
            }
        }

        bool wantBetterEdit = style == STYLE_BE_DPAD;
        if (wantBetterEdit != f->betterEdit) {
            if (wantBetterEdit) this->applyBetterEditArrows();
            else this->restoreArrows();
            f->betterEdit = wantBetterEdit;
        }

        bool wantSwap = Mod::get()->getSettingValue<bool>("swap-dpad");
        if (wantSwap != f->swapped) {
            this->swapDPadAndSteps();
            f->swapped = wantSwap;
        }
    }

    // ================= BetterEdit D-pad =================

    void applyBetterEditArrows() {
        auto cache = CCSpriteFrameCache::sharedSpriteFrameCache();
        auto const& look = STEP_LOOKS[std::clamp(m_dpadStep, 0, 8)];
        auto& arrows = m_fields->arrows;
        for (size_t i = 0; i < arrows.size() && i < 4; i++) {
            auto& state = arrows[i];
            auto btn = state.button.data();
            if (!btn) continue;
            auto frame = fmt::format("edit_{}Btn{}_001.png", ARROW_DIRS[i], look.suffix);
            if (!cache->spriteFrameByName(frame.c_str())) continue;

            auto tmp = this->getSpriteButton(frame.c_str(), menu_selector(ZUDPadUI::onZUNoop), nullptr, 0.9f);
            auto image = tmp ? typeinfo_cast<CCSprite*>(tmp->getNormalImage()) : nullptr;
            if (!image) continue;
            Ref<CCSprite> keep = image;
            image->removeFromParentAndCleanup(false);
            if (auto bs = typeinfo_cast<ButtonSprite*>(image); bs && bs->m_subSprite) {
                bs->m_subSprite->setScale(bs->m_subSprite->getScale() * look.scale);
                bs->m_subSprite->setColor(look.color);
            }

            btn->setRotation(0.f);
            btn->setSprite(image);
            auto newSize = btn->getContentSize();
            float newMax = std::max(newSize.width, newSize.height);
            if (newMax > 0.f && state.target > 0.f) {
                float k = state.target * 0.97f / newMax;
                btn->setScale(k);
                btn->m_baseScale = k;
            }
        }
    }

    void restoreArrows() {
        for (auto& state : m_fields->arrows) {
            auto btn = state.button.data();
            auto image = typeinfo_cast<CCSprite*>(state.image.data());
            if (!btn || !image) continue;
            if (btn->getNormalImage() != image) {
                image->removeFromParentAndCleanup(false);
                btn->setSprite(image);
            }
            btn->setScale(state.scale);
            btn->m_baseScale = state.baseScale;
            btn->setRotation(state.rotation);
        }
    }

    // Swapping twice puts everything back, so this is also the "undo".
    void swapDPadAndSteps() {
        auto arrows = nodesOf(m_dpadArrowButtons);
        auto steps = nodesOf(m_dpadStepButtons);
        auto arrowBox = worldBox(arrows);
        auto stepBox = worldBox(steps);
        if (!arrowBox || !stepBox) return;

        float dx = stepBox->getMidX() - arrowBox->getMidX();
        shiftGroup(arrows, m_dpadLabel, m_dpadMoveNode, dx);
        shiftGroup(steps, nullptr, m_dpadMoveNode, -dx);
    }

    // ================= BetterEdit move menu =================

    CCMenuItemSpriteExtra* makeMoveButton(char const* dir, MoveGroupDef const& def, int command) {
        auto frame = fmt::format("edit_{}Btn{}_001.png", dir, def.suffix);
        if (!CCSpriteFrameCache::sharedSpriteFrameCache()->spriteFrameByName(frame.c_str())) return nullptr;
        auto btn = this->getSpriteButton(frame.c_str(), menu_selector(ZUDPadUI::onZUMove), nullptr, 0.9f);
        if (!btn) return nullptr;
        btn->setTag(command);
        if (def.iconScale != 1.f) {
            if (auto bs = typeinfo_cast<ButtonSprite*>(btn->getNormalImage()); bs && bs->m_subSprite) {
                bs->m_subSprite->setScale(bs->m_subSprite->getScale() * def.iconScale);
            }
        }
        btn->setScale(.5f);
        btn->m_baseScale = .5f;
        return btn;
    }

    void onZUMove(CCObject* sender) {
        this->moveObjectCall(static_cast<EditCommand>(sender->getTag()));
    }

    void enableMoveMenu(CCNode* source) {
        auto f = m_fields.self();
        auto winSize = CCDirector::sharedDirector()->getWinSize();
        float toolbar = (m_toolbarHeight > 40.f && m_toolbarHeight < 250.f) ? m_toolbarHeight : 90.f;

        // Every edit button that isn't a move button goes in the bottom row.
        std::vector<CCMenuItemSpriteExtra*> others;
        if (source == m_dpadMoveNode) {
            std::unordered_set<CCObject*> skip;
            if (m_dpadArrowButtons) for (auto obj : CCArrayExt<CCObject*>(m_dpadArrowButtons)) skip.insert(obj);
            if (m_dpadStepButtons) for (auto obj : CCArrayExt<CCObject*>(m_dpadStepButtons)) skip.insert(obj);
            collectButtons(m_dpadMoveNode, skip, others);
        } else if (m_editButtonBar && m_editButtonBar->m_buttonArray) {
            for (auto obj : CCArrayExt<CCObject*>(m_editButtonBar->m_buttonArray)) {
                auto btn = typeinfo_cast<CCMenuItemSpriteExtra*>(obj);
                if (btn && !(btn->getTag() >= 1 && btn->getTag() <= 20)) others.push_back(btn);
            }
        }

        auto menu = CCNode::create();
        menu->setID("move-menu"_spr);
        menu->setContentSize({winSize.width / 2.f - 5.f, toolbar - 6.f});
        menu->setAnchorPoint({.5f, 0.f});
        menu->setPosition({winSize.width / 2.f, 5.f});
        this->addChild(menu, 10);
        f->moveMenu = menu;

        // Row of move groups
        auto groupRow = CCNode::create();
        groupRow->setID("move-groups"_spr);
        groupRow->setLayout(RowLayout::create()->setGap(3.f));
        groupRow->setContentWidth(menu->getContentWidth() - 40.f);
        groupRow->setAnchorPoint({.5f, .5f});
        menu->addChildAtPosition(groupRow, Anchor::Center, {0.f, 10.f});
        f->groupRow = groupRow;
        f->groups.clear();

        char const* dirs[4] = {"left", "right", "up", "down"};
        for (auto const& def : MOVE_GROUPS) {
            CCMenuItemSpriteExtra* btns[4];
            bool ok = true;
            for (int d = 0; d < 4; d++) {
                btns[d] = this->makeMoveButton(dirs[d], def, def.baseCommand + d);
                ok = ok && btns[d];
            }
            if (!ok) continue;

            auto group = CCMenu::create();
            group->ignoreAnchorPointForPosition(false);
            group->setAnchorPoint({.5f, .5f});
            group->setContentSize({60.f, 30.f});
            group->addChildAtPosition(btns[2], Anchor::Top, {0.f, -5.f});
            group->addChildAtPosition(btns[3], Anchor::Bottom, {0.f, 5.f});
            group->addChildAtPosition(btns[0], Anchor::Left, {10.f, 0.f});
            group->addChildAtPosition(btns[1], Anchor::Right, {-10.f, 0.f});
            if (def.label[0]) {
                auto label = CCLabelBMFont::create(def.label, "bigFont.fnt");
                label->setScale(.25f);
                group->addChildAtPosition(label, Anchor::Top, {0.f, 10.f});
            }
            groupRow->addChild(group);
            f->groups.push_back(group);
        }

        // Page arrows
        auto pageMenu = CCMenu::create();
        pageMenu->ignoreAnchorPointForPosition(false);
        pageMenu->setAnchorPoint({.5f, .5f});
        pageMenu->setContentSize(menu->getContentSize());
        auto prevSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
        prevSpr->setScale(.5f);
        auto prevBtn = CCMenuItemSpriteExtra::create(prevSpr, this, menu_selector(ZUDPadUI::onZUMovePage));
        prevBtn->setTag(-1);
        pageMenu->addChildAtPosition(prevBtn, Anchor::Left, {10.f, 0.f});
        auto nextSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
        nextSpr->setScale(.5f);
        nextSpr->setFlipX(true);
        auto nextBtn = CCMenuItemSpriteExtra::create(nextSpr, this, menu_selector(ZUDPadUI::onZUMovePage));
        nextBtn->setTag(1);
        pageMenu->addChildAtPosition(nextBtn, Anchor::Right, {-10.f, 0.f});
        menu->addChildAtPosition(pageMenu, Anchor::Center, {0.f, 10.f});

        // Bottom row with the other edit buttons (borrowed, put back when turned off)
        auto bottomRow = CCMenu::create();
        bottomRow->setID("move-menu-buttons"_spr);
        bottomRow->setLayout(RowLayout::create()->setDefaultScaleLimits(.1f, .5f));
        bottomRow->setContentWidth(menu->getContentWidth());
        menu->addChildAtPosition(bottomRow, Anchor::Bottom, {0.f, 15.f});

        f->borrowed.clear();
        for (auto btn : others) {
            BorrowedButton b;
            b.button = btn;
            b.parent = btn->getParent();
            b.position = btn->getPosition();
            b.scale = btn->getScale();
            b.baseScale = btn->m_baseScale;
            b.zOrder = btn->getZOrder();
            b.visible = btn->isVisible();
            f->borrowed.push_back(b);
            btn->removeFromParentAndCleanup(false);
            btn->setVisible(true);
            bottomRow->addChild(btn);
        }
        bottomRow->updateLayout();

        f->page = 0;
        this->updateZUMovePage();
        f->moveMenuSource = source;
        f->moveMenuOn = true;
        this->syncZUMoveMenu(0.f);
    }

    void disableMoveMenu() {
        auto f = m_fields.self();
        for (auto& b : f->borrowed) {
            auto btn = b.button.data();
            if (!btn) continue;
            btn->removeFromParentAndCleanup(false);
            btn->setScale(b.scale);
            btn->m_baseScale = b.baseScale;
            btn->setPosition(b.position);
            btn->setVisible(b.visible);
            if (b.parent) b.parent->addChild(btn, b.zOrder);
        }
        f->borrowed.clear();
        if (f->moveMenu) f->moveMenu->removeFromParent();
        f->moveMenu = nullptr;
        f->groupRow = nullptr;
        f->groups.clear();
        f->moveMenuOn = false;
        f->moveMenuSource = nullptr;

        // Give the edit tab back to GD.
        bool show = f->uiShown && m_selectedMode == 3;
        if (m_dpadMoveNode) m_dpadMoveNode->setVisible(show);
        else if (m_editButtonBar) m_editButtonBar->setVisible(show);
    }

    void onZUMovePage(CCObject* sender) {
        auto f = m_fields.self();
        if (f->groups.empty()) return;
        size_t last = (f->groups.size() - 1) / GROUPS_PER_PAGE;
        if (sender->getTag() > 0) f->page = f->page < last ? f->page + 1 : 0;
        else f->page = f->page > 0 ? f->page - 1 : last;
        this->updateZUMovePage();
    }

    void updateZUMovePage() {
        auto f = m_fields.self();
        if (f->groups.empty() || !f->groupRow) return;
        size_t last = (f->groups.size() - 1) / GROUPS_PER_PAGE;
        f->page = std::min(f->page, last);
        size_t start = f->page * GROUPS_PER_PAGE;
        for (size_t i = 0; i < f->groups.size(); i++) {
            f->groups[i]->setVisible(i >= start && i < start + GROUPS_PER_PAGE);
        }
        f->groupRow->updateLayout();
    }

    // Keep GD's own edit tab hidden while the move menu replaces it, and show
    // the move menu only in the edit tab.
    void syncZUMoveMenu(float) {
        auto f = m_fields.self();
        if (!f->moveMenuOn || !f->moveMenu) return;
        if (m_dpadMoveNode) m_dpadMoveNode->setVisible(false);
        if (m_editButtonBar) m_editButtonBar->setVisible(false);
        f->moveMenu->setVisible(f->uiShown && m_selectedMode == 3);
    }
};

// Apply setting changes straight away if the editor is open.
$execute {
    auto reapply = [] {
        if (auto ui = EditorUI::get()) static_cast<ZUDPadUI*>(ui)->applyZUDPad();
    };
    listenForSettingChanges<std::string>("dpad-style", [reapply](std::string) { reapply(); });
    listenForSettingChanges<bool>("swap-dpad", [reapply](bool) { reapply(); });
}
