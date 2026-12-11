// Tweaks for GD 2.2's built-in edit tab D-pad:
//  - "BetterEdit" style: the D-pad arrows become GD's classic blue move buttons
//  - swap the D-pad with the movement type (step) buttons
#include "ZalithUtils.hpp"
#include <Geode/modify/EditorUI.hpp>
#include <algorithm>
#include <cfloat>
#include <optional>
#include <unordered_set>

using namespace zu;

namespace {

// GD's classic move button icons, by D-pad arrow tag (EditCommand Left/Right/Up/Down = 5..8).
char const* classicFrame(int tag) {
    switch (tag) {
        case 5: return "edit_leftBtn_001.png";
        case 6: return "edit_rightBtn_001.png";
        case 7: return "edit_upBtn_001.png";
        case 8: return "edit_downBtn_001.png";
        default: return nullptr;
    }
}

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

}

class $modify(ZUDPadUI, EditorUI) {
    struct ArrowState {
        Ref<CCMenuItemSpriteExtra> button;
        Ref<CCNode> image;
        float scale = 1.f;
        float baseScale = 1.f;
        float rotation = 0.f;
    };

    struct Fields {
        CCNode* dpadNode = nullptr;
        std::vector<ArrowState> arrows;
        bool betterEdit = false;
        bool swapped = false;
    };

    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;
        this->queueZUDPad();
        return true;
    }

    // GD rebuilds the D-pad here (e.g. when edit tab options change).
    void createMoveMenu() {
        EditorUI::createMoveMenu();
        this->queueZUDPad();
    }

    // Wait a frame so GD and Node IDs have finished laying the D-pad out.
    void queueZUDPad() {
        Ref<EditorUI> self = this;
        Loader::get()->queueInMainThread([self] {
            static_cast<ZUDPadUI*>(self.data())->applyZUDPad();
        });
    }

    void onZUNoop(CCObject*) {}

    void applyZUDPad() {
        auto f = m_fields.self();
        // Only GD's D-pad edit menu is changed (not the legacy button grid).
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
                }
                f->arrows.push_back(state);
            }
        }

        bool wantBetterEdit = Mod::get()->getSettingValue<std::string>("dpad-style") == "BetterEdit";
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

    void applyBetterEditArrows() {
        auto cache = CCSpriteFrameCache::sharedSpriteFrameCache();
        for (auto& state : m_fields->arrows) {
            auto btn = state.button.data();
            if (!btn) continue;
            auto frame = classicFrame(btn->getTag());
            if (!frame || !cache->spriteFrameByName(frame)) continue;

            auto size = btn->getContentSize();
            float target = std::max(size.width, size.height) * state.scale;

            auto tmp = this->getSpriteButton(frame, menu_selector(ZUDPadUI::onZUNoop), nullptr, 0.9f);
            auto image = tmp ? typeinfo_cast<CCSprite*>(tmp->getNormalImage()) : nullptr;
            if (!image) continue;
            Ref<CCSprite> keep = image;
            image->removeFromParentAndCleanup(false);

            btn->setRotation(0.f);
            btn->setSprite(image);
            auto newSize = btn->getContentSize();
            float newMax = std::max(newSize.width, newSize.height);
            if (newMax > 0.f && target > 0.f) {
                float k = target * 0.97f / newMax;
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
};

// Apply setting changes straight away if the editor is open.
$execute {
    auto reapply = [] {
        if (auto ui = EditorUI::get()) static_cast<ZUDPadUI*>(ui)->applyZUDPad();
    };
    listenForSettingChanges<std::string>("dpad-style", [reapply](std::string) { reapply(); });
    listenForSettingChanges<bool>("swap-dpad", [reapply](bool) { reapply(); });
}
