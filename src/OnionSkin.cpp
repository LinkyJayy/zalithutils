#include "ZalithUtils.hpp"
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace zu {

namespace {

constexpr size_t MAX_PREVIEWED_OBJECTS = 200;
constexpr size_t MAX_TOTAL_GHOSTS = 600;

bool approxEq(float a, float b) {
    return std::fabs(a - b) < 0.01f;
}

std::vector<int> groupsOf(GameObject* obj) {
    std::vector<int> out;
    if (!obj || !obj->m_groups) return out;
    int count = std::clamp<int>(obj->m_groupCount, 0, 10);
    for (int i = 0; i < count; i++) {
        int g = (*obj->m_groups)[i];
        if (g > 0) out.push_back(g);
    }
    return out;
}

// Rotates `p` clockwise (cocos rotation direction) by `degrees` around `pivot`.
CCPoint rotateAround(CCPoint p, CCPoint pivot, float degrees) {
    float rad = CC_DEGREES_TO_RADIANS(degrees);
    float c = std::cos(rad), s = std::sin(rad);
    float dx = p.x - pivot.x, dy = p.y - pivot.y;
    return {pivot.x + dx * c + dy * s, pivot.y - dx * s + dy * c};
}

struct State {
    CCPoint pos;
    float rotX, rotY, scaleX, scaleY;
};

}

bool Ghost::sameAs(Ghost const& o) const {
    return objectID == o.objectID && approxEq(pos.x, o.pos.x) && approxEq(pos.y, o.pos.y) &&
        approxEq(rotX, o.rotX) && approxEq(rotY, o.rotY) && approxEq(scaleX, o.scaleX) &&
        approxEq(scaleY, o.scaleY) && flipX == o.flipX && flipY == o.flipY &&
        step == o.step && steps == o.steps;
}

bool OnionResult::sameAs(OnionResult const& o) const {
    if (ghosts.size() != o.ghosts.size() || paths.size() != o.paths.size()) return false;
    for (size_t i = 0; i < ghosts.size(); i++) {
        if (!ghosts[i].sameAs(o.ghosts[i])) return false;
    }
    for (size_t i = 0; i < paths.size(); i++) {
        if (paths[i].size() != o.paths[i].size()) return false;
        for (size_t j = 0; j < paths[i].size(); j++) {
            if (!approxEq(paths[i][j].x, o.paths[i][j].x) || !approxEq(paths[i][j].y, o.paths[i][j].y)) return false;
        }
    }
    return true;
}

OnionResult computeOnionSkin(LevelEditorLayer* editor, CCArray* objects) {
    OnionResult result;
    if (!editor || !editor->m_objects || !objects || objects->count() == 0) return result;

    // Groups used by the objects being previewed.
    std::unordered_set<int> wantedGroups;
    std::vector<GameObject*> previewed;
    for (auto obj : CCArrayExt<GameObject*>(objects)) {
        // Triggers are invisible in game, and making copies of them is unsafe.
        if (!obj || obj->m_isTrigger) continue;
        auto groups = groupsOf(obj);
        if (groups.empty()) continue;
        previewed.push_back(obj);
        wantedGroups.insert(groups.begin(), groups.end());
        if (previewed.size() >= MAX_PREVIEWED_OBJECTS) break;
    }
    if (previewed.empty()) return result;

    // Pass 1: find the move / rotate / scale triggers that target those groups.
    std::vector<EffectGameObject*> triggers;
    std::unordered_set<int> pointGroups; // groups used as centers / targets
    for (auto obj : CCArrayExt<GameObject*>(editor->m_objects)) {
        if (!obj) continue;
        int id = obj->m_objectID;
        if (id != MOVE_TRIGGER && id != ROTATE_TRIGGER && id != SCALE_TRIGGER) continue;
        auto trigger = typeinfo_cast<EffectGameObject*>(obj);
        if (!trigger || !wantedGroups.contains(trigger->m_targetGroupID)) continue;
        triggers.push_back(trigger);
        if (trigger->m_centerGroupID > 0) pointGroups.insert(trigger->m_centerGroupID);
        if (trigger->m_targetModCenterID > 0) pointGroups.insert(trigger->m_targetModCenterID);
    }
    if (triggers.empty()) return result;

    // Triggers run left to right.
    std::stable_sort(triggers.begin(), triggers.end(), [](auto a, auto b) {
        return a->getPositionX() < b->getPositionX();
    });

    // Pass 2: find one object for every center / target group.
    std::unordered_map<int, GameObject*> groupPoint;
    if (!pointGroups.empty()) {
        for (auto obj : CCArrayExt<GameObject*>(editor->m_objects)) {
            if (!obj || !obj->m_groups) continue;
            for (int g : groupsOf(obj)) {
                if (pointGroups.contains(g)) groupPoint.try_emplace(g, obj);
            }
            if (groupPoint.size() == pointGroups.size()) break;
        }
    }
    auto pointOf = [&](int group) -> GameObject* {
        if (group <= 0) return nullptr;
        auto it = groupPoint.find(group);
        return it == groupPoint.end() ? nullptr : it->second;
    };

    int maxSteps = std::max<int>(1, Mod::get()->getSettingValue<int64_t>("onion-max-steps"));

    for (auto obj : previewed) {
        auto groups = groupsOf(obj);
        std::unordered_set<int> mine(groups.begin(), groups.end());

        State s{obj->getPosition(), obj->getRotationX(), obj->getRotationY(), obj->getScaleX(), obj->getScaleY()};
        CCPoint startPos = s.pos;
        std::vector<State> steps;

        for (auto t : triggers) {
            if (!mine.contains(t->m_targetGroupID)) continue;
            State next = s;

            if (t->m_objectID == MOVE_TRIGGER) {
                CCPoint offset = t->m_moveOffset;
                if (t->m_useMoveTarget) {
                    // "Move to target" mode: move the group's center onto the target.
                    auto target = pointOf(t->m_centerGroupID);
                    if (!target) continue;
                    CCPoint from = s.pos;
                    if (auto center = pointOf(t->m_targetModCenterID)) {
                        // the center object moves along with the group
                        from = center->getPosition() + (s.pos - startPos);
                    }
                    offset = target->getPosition() - from;
                    if (t->m_moveTargetMode == MoveTargetType::XOnly) offset.y = 0.f;
                    if (t->m_moveTargetMode == MoveTargetType::YOnly) offset.x = 0.f;
                }
                next.pos = s.pos + offset;
            }
            else if (t->m_objectID == ROTATE_TRIGGER) {
                // Aim / follow modes depend on the game state, so they can't be previewed.
                if (t->m_useMoveTarget) continue;
                float degrees = t->m_rotationDegrees + 360.f * t->m_times360;
                if (auto center = pointOf(t->m_centerGroupID)) {
                    next.pos = rotateAround(s.pos, center->getPosition(), degrees);
                }
                if (!t->m_lockObjectRotation) {
                    next.rotX += degrees;
                    next.rotY += degrees;
                }
            }
            else if (t->m_objectID == SCALE_TRIGGER) {
                auto scale = typeinfo_cast<TransformTriggerGameObject*>(t);
                if (!scale) continue;
                float sx = scale->m_objectScaleX, sy = scale->m_objectScaleY;
                if (scale->m_divideX && sx != 0.f) sx = 1.f / sx;
                if (scale->m_divideY && sy != 0.f) sy = 1.f / sy;
                if (auto center = pointOf(t->m_centerGroupID)) {
                    CCPoint pivot = center->getPosition();
                    next.pos = CCPoint{pivot.x + (s.pos.x - pivot.x) * sx, pivot.y + (s.pos.y - pivot.y) * sy};
                }
                if (!scale->m_onlyMove) {
                    next.scaleX *= sx;
                    next.scaleY *= sy;
                }
            }

            bool changed = !approxEq(next.pos.x, s.pos.x) || !approxEq(next.pos.y, s.pos.y) ||
                !approxEq(std::fmod(next.rotX - s.rotX, 360.f), 0.f) ||
                !approxEq(std::fmod(next.rotY - s.rotY, 360.f), 0.f) ||
                !approxEq(next.scaleX, s.scaleX) || !approxEq(next.scaleY, s.scaleY);
            s = next;
            if (changed) steps.push_back(s);
            if ((int)steps.size() >= maxSteps) break;
        }

        if (steps.empty()) continue;

        std::vector<CCPoint> path{startPos};
        int total = (int)steps.size();
        for (int i = 0; i < total; i++) {
            Ghost g;
            g.objectID = obj->m_objectID;
            g.pos = steps[i].pos;
            g.rotX = steps[i].rotX;
            g.rotY = steps[i].rotY;
            g.scaleX = steps[i].scaleX;
            g.scaleY = steps[i].scaleY;
            g.flipX = obj->isFlipX();
            g.flipY = obj->isFlipY();
            g.step = i + 1;
            g.steps = total;
            result.ghosts.push_back(g);
            path.push_back(g.pos);
        }
        result.paths.push_back(std::move(path));
        if (result.ghosts.size() >= MAX_TOTAL_GHOSTS) break;
    }
    return result;
}

namespace {

void tintRecursive(CCNode* node, GLubyte opacity, ccColor3B color) {
    if (auto sprite = typeinfo_cast<CCSprite*>(node)) {
        sprite->setOpacity(opacity);
        sprite->setColor(color);
    }
    if (auto children = node->getChildren()) {
        for (auto child : CCArrayExt<CCNode*>(children)) {
            tintRecursive(child, opacity, color);
        }
    }
}

}

void drawOnionSkin(CCNode* container, OnionResult const& result) {
    if (!container) return;
    container->removeAllChildren();
    if (result.ghosts.empty()) return;

    auto tint = Mod::get()->getSettingValue<ccColor3B>("onion-color");
    ccColor4F lineColor = {tint.r / 255.f, tint.g / 255.f, tint.b / 255.f, 0.55f};

    // Motion paths underneath the ghosts.
    auto draw = CCDrawNode::create();
    for (auto const& path : result.paths) {
        for (size_t i = 1; i < path.size(); i++) {
            draw->drawSegment(path[i - 1], path[i], 1.f, lineColor);
        }
        for (size_t i = 1; i < path.size(); i++) {
            draw->drawDot(path[i], 2.5f, lineColor);
        }
    }
    container->addChild(draw, 0);

    for (auto const& g : result.ghosts) {
        auto ghost = GameObject::createWithKey(g.objectID);
        if (!ghost) continue;
        ghost->setPosition(g.pos);
        ghost->setRotationX(g.rotX);
        ghost->setRotationY(g.rotY);
        ghost->setScaleX(g.scaleX);
        ghost->setScaleY(g.scaleY);
        if (g.flipX) ghost->setFlipX(true);
        if (g.flipY) ghost->setFlipY(true);

        // Earlier steps are stronger, later ones fade out (classic onion skin).
        float t = g.steps > 1 ? float(g.step - 1) / float(g.steps - 1) : 0.f;
        auto opacity = static_cast<GLubyte>(150.f - 80.f * t);
        tintRecursive(ghost, opacity, tint);
        container->addChild(ghost, 1);
    }
}

}
