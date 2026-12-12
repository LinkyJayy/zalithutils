#pragma once

#include <Geode/Geode.hpp>
#include <vector>

using namespace geode::prelude;

namespace zu {

// Trigger object IDs
inline constexpr int MOVE_TRIGGER = 901;
inline constexpr int ROTATE_TRIGGER = 1346;
inline constexpr int SCALE_TRIGGER = 2067;

// ---------- Onion Skin ----------

// One ghost: where (and how) an object ends up after a trigger step.
struct Ghost {
    int objectID = 0;
    CCPoint pos;
    float rotX = 0.f, rotY = 0.f;
    float scaleX = 1.f, scaleY = 1.f;
    bool flipX = false, flipY = false;
    int step = 0;   // 1-based index of this step for its object
    int steps = 0;  // total steps for its object

    bool sameAs(Ghost const& other) const;
};

// One trigger's change, played over time for the animated preview.
struct AnimStep {
    enum class Kind { Move, Rotate, Scale } kind = Kind::Move;
    float start = 0.f;      // seconds
    float duration = 0.f;
    int easing = 0;         // EasingType
    float easingRate = 2.f;
    CCPoint offset;         // move
    float degrees = 0.f;    // rotate
    bool lockRotation = false;
    bool hasPivot = false;  // rotate / scale around a center group
    CCPoint pivot;
    float scaleX = 1.f, scaleY = 1.f; // scale
    bool onlyMove = false;
};

// The animated copy of one selected object.
struct AnimTrack {
    int objectID = 0;
    CCPoint pos;
    float rotX = 0.f, rotY = 0.f, scaleX = 1.f, scaleY = 1.f;
    bool flipX = false, flipY = false;
    std::vector<AnimStep> steps;
};

struct OnionResult {
    std::vector<Ghost> ghosts;
    // One path per previewed object: its start position followed by every step.
    std::vector<std::vector<CCPoint>> paths;
    std::vector<AnimTrack> tracks;
    float animLength = 0.f; // seconds until every track has finished
    std::vector<float> signature; // everything above, for change detection

    bool sameAs(OnionResult const& other) const;
};

// Works out where each of `objects` ends up after every move, rotate and
// scale trigger that targets one of its groups (in trigger X order).
OnionResult computeOnionSkin(LevelEditorLayer* editor, CCArray* objects);

// Redraws the ghosts in `container` (a node inside the editor's object layer).
void drawOnionSkin(CCNode* container, OnionResult const& result);

// Moves the animated copies to where they are `time` seconds into the (looping) preview.
void animateOnionSkin(CCNode* container, OnionResult const& result, float time);

// ---------- Flood Fill ----------

// Fills the rectangle between the two selected (identical) objects.
void floodFill(EditorUI* ui);

// ---------- helpers ----------

void notify(std::string const& text, NotificationIcon icon = NotificationIcon::Info);

}
