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

struct OnionResult {
    std::vector<Ghost> ghosts;
    // One path per previewed object: its start position followed by every step.
    std::vector<std::vector<CCPoint>> paths;

    bool sameAs(OnionResult const& other) const;
};

// Works out where each of `objects` ends up after every move, rotate and
// scale trigger that targets one of its groups (in trigger X order).
OnionResult computeOnionSkin(LevelEditorLayer* editor, CCArray* objects);

// Redraws the ghosts in `container` (a node inside the editor's object layer).
void drawOnionSkin(CCNode* container, OnionResult const& result);

// ---------- Flood Fill ----------

// Fills the rectangle between the two selected (identical) objects.
void floodFill(EditorUI* ui);

// ---------- helpers ----------

void notify(std::string const& text, NotificationIcon icon = NotificationIcon::Info);

}
