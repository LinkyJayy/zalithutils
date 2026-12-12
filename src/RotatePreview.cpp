// "Edit Rotate Action" (sawblades and other rotating objects): show a spinning
// preview of the object being edited, at the speed the popup is set to.
#include "ZalithUtils.hpp"
#include <Geode/modify/SetupRotatePopup.hpp>
#include <algorithm>
#include <cmath>

namespace {

constexpr int PROP_DEGREES = 97; // custom degrees per second
constexpr int PROP_DISABLE = 98; // rotation disabled

void copyLook(GameObject* from, GameObject* to) {
    to->setColor(from->getColor());
    to->setOpacity(255);
    if (from->m_colorSprite && to->m_colorSprite) {
        to->m_colorSprite->setColor(from->m_colorSprite->getColor());
        to->m_colorSprite->setOpacity(255);
    }
    to->setFlipX(from->isFlipX());
    to->setFlipY(from->isFlipY());
}

}

class $modify(ZURotatePopup, SetupRotatePopup) {
    struct Fields {
        GameObject* preview = nullptr;
        float defaultSpeed = 180.f;
    };

    bool init(EnhancedGameObject* object, CCArray* objects) {
        if (!SetupRotatePopup::init(object, objects)) return false;

        GameObject* source = object;
        if (!source && objects && objects->count() > 0) source = typeinfo_cast<GameObject*>(objects->objectAtIndex(0));
        if (!source) return true;

        auto preview = GameObject::createWithKey(source->m_objectID);
        if (!preview) return true;

        // Make room: move the Degrees/s controls (group 2) to the right.
        constexpr float SHIFT = 75.f;
        if (auto group = this->getGroupContainer(2)) {
            for (auto obj : CCArrayExt<CCObject*>(group)) {
                if (auto node = typeinfo_cast<CCNode*>(obj)) node->setPositionX(node->getPositionX() + SHIFT);
            }
        }

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        CCPoint center = {winSize.width / 2.f - 81.f, winSize.height / 2.f - 21.f};
        float boxSize = 80.f;

        auto box = CCScale9Sprite::create("square02_001.png", {0.f, 0.f, 80.f, 80.f});
        box->setContentSize({boxSize, boxSize});
        box->setColor({0, 0, 0});
        box->setOpacity(70);
        box->setPosition(center);
        box->setID("rotate-preview-box"_spr);
        m_mainLayer->addChild(box, 5);

        copyLook(source, preview);
        auto size = preview->getContentSize();
        float fit = boxSize * 0.8f / std::max({size.width, size.height, 1.f});
        preview->setScale(std::min(fit, 3.f));
        preview->setRotation(source->getRotation());
        preview->setPosition(center);
        preview->setID("rotate-preview"_spr);
        m_mainLayer->addChild(preview, 6);
        m_fields->preview = preview;

        if (auto enhanced = typeinfo_cast<EnhancedGameObject*>(source)) {
            if (enhanced->m_rotationAnimationSpeed != 0.f) m_fields->defaultSpeed = enhanced->m_rotationAnimationSpeed;
        }

        this->schedule(schedule_selector(ZURotatePopup::zuSpin));
        return true;
    }

    // Default: the object's normal spin. Custom: Degrees/s. Disable: still.
    void zuSpin(float dt) {
        auto preview = m_fields->preview;
        if (!preview) return;
        float speed;
        if (this->getValue(PROP_DISABLE) != 0.f) speed = 0.f;
        else if (this->getValue(PROP_DEGREES) != 0.f) speed = this->getValue(PROP_DEGREES);
        else speed = m_fields->defaultSpeed;
        preview->setRotation(std::fmod(preview->getRotation() + speed * dt, 360.f));
    }
};
