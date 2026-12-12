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
    if (signature.size() != o.signature.size()) return false;
    for (size_t i = 0; i < signature.size(); i++) {
        if (!approxEq(signature[i], o.signature[i])) return false;
    }
    return true;
}

namespace {

// When a trigger fires, in seconds (from its X position, using the level's speed changes).
float triggerTime(LevelEditorLayer* editor, EffectGameObject* t) {
    float time = editor->timeForPos(t->getPosition(), 0, 0, false, 0);
    if (!std::isfinite(time) || time < 0.f) time = t->getPositionX() / 311.58f;
    return time;
}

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

        AnimTrack track;
        track.objectID = obj->m_objectID;
        track.pos = s.pos;
        track.rotX = s.rotX;
        track.rotY = s.rotY;
        track.scaleX = s.scaleX;
        track.scaleY = s.scaleY;
        track.flipX = obj->isFlipX();
        track.flipY = obj->isFlipY();
        float chainEnd = 0.f; // spawn / touch triggered triggers run after the previous one

        for (auto t : triggers) {
            if (!mine.contains(t->m_targetGroupID)) continue;
            State next = s;
            AnimStep anim;
            anim.duration = std::max(0.f, t->m_duration);
            anim.easing = static_cast<int>(t->m_easingType);
            anim.easingRate = t->m_easingRate;
            anim.start = (t->m_isSpawnTriggered || t->m_isTouchTriggered) ? chainEnd : triggerTime(editor, t);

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
                anim.kind = AnimStep::Kind::Move;
                anim.offset = offset;
            }
            else if (t->m_objectID == ROTATE_TRIGGER) {
                // Aim / follow modes depend on the game state, so they can't be previewed.
                if (t->m_useMoveTarget) continue;
                float degrees = t->m_rotationDegrees + 360.f * t->m_times360;
                anim.kind = AnimStep::Kind::Rotate;
                anim.degrees = degrees;
                anim.lockRotation = t->m_lockObjectRotation;
                if (auto center = pointOf(t->m_centerGroupID)) {
                    next.pos = rotateAround(s.pos, center->getPosition(), degrees);
                    anim.hasPivot = true;
                    anim.pivot = center->getPosition();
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
                anim.kind = AnimStep::Kind::Scale;
                anim.scaleX = sx;
                anim.scaleY = sy;
                anim.onlyMove = scale->m_onlyMove;
                if (auto center = pointOf(t->m_centerGroupID)) {
                    CCPoint pivot = center->getPosition();
                    next.pos = CCPoint{pivot.x + (s.pos.x - pivot.x) * sx, pivot.y + (s.pos.y - pivot.y) * sy};
                    anim.hasPivot = true;
                    anim.pivot = pivot;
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
            if (changed) {
                steps.push_back(s);
                chainEnd = anim.start + anim.duration;
                track.steps.push_back(anim);
            }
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

        // Start the animation when this object's first trigger fires.
        if (!track.steps.empty()) {
            float first = track.steps.front().start;
            for (auto const& a : track.steps) first = std::min(first, a.start);
            for (auto& a : track.steps) {
                a.start -= first;
                result.animLength = std::max(result.animLength, a.start + a.duration);
                for (float v : {a.start, a.duration, (float)a.easing, a.easingRate, a.offset.x, a.offset.y,
                                a.degrees, a.pivot.x, a.pivot.y, a.scaleX, a.scaleY}) {
                    result.signature.push_back(v);
                }
            }
            for (float v : {(float)track.objectID, track.pos.x, track.pos.y, track.rotX, track.rotY, track.scaleX, track.scaleY}) {
                result.signature.push_back(v);
            }
            // keep steps in the order they start
            std::stable_sort(track.steps.begin(), track.steps.end(), [](auto const& a, auto const& b) { return a.start < b.start; });
            result.tracks.push_back(std::move(track));
        }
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

constexpr int ANIM_TAG = 7700;

void drawOnionSkin(CCNode* container, OnionResult const& result) {
    if (!container) return;
    container->removeAllChildren();

    auto mode = Mod::get()->getSettingValue<std::string>("onion-mode");
    bool showGhosts = mode != "Animation";
    bool showAnimation = mode != "Ghosts";

    auto tint = Mod::get()->getSettingValue<ccColor3B>("onion-color");
    ccColor4F lineColor = {tint.r / 255.f, tint.g / 255.f, tint.b / 255.f, 0.55f};

    if (showGhosts) {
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

    if (showAnimation) {
        // One animated copy per object, drawn above the ghosts.
        for (size_t i = 0; i < result.tracks.size(); i++) {
            auto const& track = result.tracks[i];
            auto obj = GameObject::createWithKey(track.objectID);
            if (!obj) continue;
            if (track.flipX) obj->setFlipX(true);
            if (track.flipY) obj->setFlipY(true);
            tintRecursive(obj, 220, {255, 255, 255});
            obj->setTag(ANIM_TAG + static_cast<int>(i));
            container->addChild(obj, 2);
        }
        animateOnionSkin(container, result, 0.f);
    }
}

namespace {

constexpr float PI = 3.14159265f;

float bounceOut(float t) {
    if (t < 1.f / 2.75f) return 7.5625f * t * t;
    if (t < 2.f / 2.75f) { t -= 1.5f / 2.75f; return 7.5625f * t * t + 0.75f; }
    if (t < 2.5f / 2.75f) { t -= 2.25f / 2.75f; return 7.5625f * t * t + 0.9375f; }
    t -= 2.625f / 2.75f;
    return 7.5625f * t * t + 0.984375f;
}

// GD's easing curves (the cocos2d actions it uses), with the trigger's rate.
float ease(int type, float rate, float t) {
    t = std::clamp(t, 0.f, 1.f);
    if (rate <= 0.f) rate = 1.f;
    switch (static_cast<EasingType>(type)) {
        case EasingType::EaseInOut:
            t *= 2.f;
            return t < 1.f ? 0.5f * std::pow(t, rate) : 1.f - 0.5f * std::pow(2.f - t, rate);
        case EasingType::EaseIn: return std::pow(t, rate);
        case EasingType::EaseOut: return std::pow(t, 1.f / rate);
        case EasingType::ElasticIn: {
            if (t == 0.f || t == 1.f) return t;
            float period = rate, s = period / 4.f;
            t -= 1.f;
            return -std::pow(2.f, 10.f * t) * std::sin((t - s) * PI * 2.f / period);
        }
        case EasingType::ElasticOut: {
            if (t == 0.f || t == 1.f) return t;
            float period = rate, s = period / 4.f;
            return std::pow(2.f, -10.f * t) * std::sin((t - s) * PI * 2.f / period) + 1.f;
        }
        case EasingType::ElasticInOut: {
            if (t == 0.f || t == 1.f) return t;
            float period = rate, s = period / 4.f;
            t = t * 2.f - 1.f;
            if (t < 0.f) return -0.5f * std::pow(2.f, 10.f * t) * std::sin((t - s) * PI * 2.f / period);
            return std::pow(2.f, -10.f * t) * std::sin((t - s) * PI * 2.f / period) * 0.5f + 1.f;
        }
        case EasingType::BounceIn: return 1.f - bounceOut(1.f - t);
        case EasingType::BounceOut: return bounceOut(t);
        case EasingType::BounceInOut:
            return t < 0.5f ? (1.f - bounceOut(1.f - t * 2.f)) * 0.5f : bounceOut(t * 2.f - 1.f) * 0.5f + 0.5f;
        case EasingType::ExponentialIn: return t == 0.f ? 0.f : std::pow(2.f, 10.f * (t - 1.f)) - 0.001f;
        case EasingType::ExponentialOut: return t == 1.f ? 1.f : 1.f - std::pow(2.f, -10.f * t);
        case EasingType::ExponentialInOut:
            if (t == 0.f || t == 1.f) return t;
            t *= 2.f;
            return t < 1.f ? 0.5f * std::pow(2.f, 10.f * (t - 1.f)) : 0.5f * (2.f - std::pow(2.f, -10.f * (t - 1.f)));
        case EasingType::SineIn: return 1.f - std::cos(t * PI / 2.f);
        case EasingType::SineOut: return std::sin(t * PI / 2.f);
        case EasingType::SineInOut: return -0.5f * (std::cos(PI * t) - 1.f);
        case EasingType::BackIn: { float k = 1.70158f; return t * t * ((k + 1.f) * t - k); }
        case EasingType::BackOut: { float k = 1.70158f; t -= 1.f; return t * t * ((k + 1.f) * t + k) + 1.f; }
        case EasingType::BackInOut: {
            float k = 1.70158f * 1.525f;
            t *= 2.f;
            if (t < 1.f) return t * t * ((k + 1.f) * t - k) / 2.f;
            t -= 2.f;
            return (t * t * ((k + 1.f) * t + k)) / 2.f + 1.f;
        }
        default: return t;
    }
}

}

void animateOnionSkin(CCNode* container, OnionResult const& result, float time) {
    if (!container || result.tracks.empty()) return;
    // Play, hold the end for a moment, then loop.
    float period = std::max(result.animLength, 0.f) + 0.75f;
    float t = std::fmod(std::max(time, 0.f), period);

    for (size_t i = 0; i < result.tracks.size(); i++) {
        auto node = container->getChildByTag(ANIM_TAG + static_cast<int>(i));
        if (!node) continue;
        auto const& track = result.tracks[i];
        State s{track.pos, track.rotX, track.rotY, track.scaleX, track.scaleY};

        for (auto const& step : track.steps) {
            float p;
            if (t <= step.start) p = 0.f;
            else if (step.duration <= 0.f || t >= step.start + step.duration) p = 1.f;
            else p = ease(step.easing, step.easingRate, (t - step.start) / step.duration);
            if (p == 0.f) continue;

            switch (step.kind) {
                case AnimStep::Kind::Move:
                    s.pos = s.pos + step.offset * p;
                    break;
                case AnimStep::Kind::Rotate: {
                    float deg = step.degrees * p;
                    if (step.hasPivot) s.pos = rotateAround(s.pos, step.pivot, deg);
                    if (!step.lockRotation) {
                        s.rotX += deg;
                        s.rotY += deg;
                    }
                    break;
                }
                case AnimStep::Kind::Scale: {
                    float fx = 1.f + (step.scaleX - 1.f) * p;
                    float fy = 1.f + (step.scaleY - 1.f) * p;
                    if (step.hasPivot) {
                        s.pos = CCPoint{step.pivot.x + (s.pos.x - step.pivot.x) * fx, step.pivot.y + (s.pos.y - step.pivot.y) * fy};
                    }
                    if (!step.onlyMove) {
                        s.scaleX *= fx;
                        s.scaleY *= fy;
                    }
                    break;
                }
            }
        }

        node->setPosition(s.pos);
        node->setRotationX(s.rotX);
        node->setRotationY(s.rotY);
        node->setScaleX(s.scaleX);
        node->setScaleY(s.scaleY);
    }
}

}
