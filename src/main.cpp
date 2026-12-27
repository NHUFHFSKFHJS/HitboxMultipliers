#include <Geode/Geode.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/binding/OBB2D.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace geode::prelude;

namespace {
thread_local PlayerObject* collisionPlayer = nullptr;
thread_local bool readingRect = false;

struct Values {
    float player = Mod::get()->getSavedValue<float>("player", 1.f);
    float solid = Mod::get()->getSavedValue<float>("solid", 1.f);
    float hazard = Mod::get()->getSavedValue<float>("hazard", 1.f);
};
Values& values() {
    static Values v;
    return v;
}

struct CollisionScope {
    PlayerObject* previous;
    explicit CollisionScope(PlayerObject* p) : previous(collisionPlayer) { collisionPlayer = p; }
    ~CollisionScope() { collisionPlayer = previous; }
};
struct RectScope {
    bool previous = readingRect;
    RectScope() { readingRect = true; }
    ~RectScope() { readingRect = previous; }
};

float multiplier(GameObject* object) {
    if (!collisionPlayer || !object) return 1.f;
    if (object == static_cast<GameObject*>(collisionPlayer))
        return values().player;
    switch (object->getType()) {
        case GameObjectType::Solid:
        case GameObjectType::Slope:
        case GameObjectType::Breakable:
            return values().solid;
        case GameObjectType::Hazard:
        case GameObjectType::AnimatedHazard:
            return values().hazard;
        default: return 1.f;
    }
}

CCRect scaled(CCRect r, float factor) {
    if (!std::isfinite(factor) || factor <= 0.f) return r;
    float w = r.size.width * factor;
    float h = r.size.height * factor;
    r.origin.x += (r.size.width - w) * .5f;
    r.origin.y += (r.size.height - h) * .5f;
    r.size.width = w;
    r.size.height = h;
    return r;
}

OBB2D* scaledBox(OBB2D* original, float factor) {
    if (!original || !std::isfinite(factor) || factor <= 0.f || factor == 1.f)
        return original;
    // Collision code also tests oriented boxes directly. Keep copies so the
    // game's cached boxes remain untouched between collision checks.
    static thread_local OBB2D* copies[16] = {};
    static thread_local unsigned next = 0;
    auto& copy = copies[next++ % 16];
    if (!copy) {
        copy = OBB2D::create(original->m_center, 1.f, 1.f, 0.f);
        if (!copy) return original;
        copy->retain();
    }
    auto center = original->m_center;
    copy->m_center = center;
    for (size_t i = 0; i < 4; ++i) {
        copy->m_corners[i] = center + (original->m_corners[i] - center) * factor;
        copy->m_positions[i] = center + (original->m_positions[i] - center) * factor;
    }
    copy->computeAxes();
    return copy;
}

class HitboxPopup : public Popup {
    bool setup() {
        setTitle("Hitbox Multipliers");
        m_bgSprite->setColor({28, 28, 28});
        char const* keys[] = {"player", "solid", "hazard"};
        char const* labels[] = {"Player Multiplier", "Solid Multiplier", "Hazard Multiplier"};
        for (int i = 0; i < 3; ++i) {
            auto key = std::string(keys[i]);
            float y = 28.f - i * 32.f;
            auto input = TextInput::create(76.f, "1.00");
            input->setFilter("0123456789.");
            input->setMaxCharCount(5);
            char value[32];
            std::snprintf(value, sizeof(value), "%.2f", Mod::get()->getSavedValue<float>(key, 1.f));
            input->setString(value);
            input->setCallback([key](std::string const& s) {
                char* end = nullptr;
                float v = std::strtof(s.c_str(), &end);
                if (end != s.c_str() && *end == '\0' && std::isfinite(v) && v >= .1f && v <= 5.f) {
                    if (key == "player") values().player = v;
                    if (key == "solid") values().solid = v;
                    if (key == "hazard") values().hazard = v;
                    Mod::get()->setSavedValue<float>(key, v);
                }
            });
            m_mainLayer->addChildAtPosition(input, Anchor::Center, {-86.f, y});
            auto label = CCLabelBMFont::create(labels[i], "bigFont.fnt");
            label->setScale(.42f);
            label->setAnchorPoint({0.f, .5f});
            m_mainLayer->addChildAtPosition(label, Anchor::Center, {-36.f, y});
        }
        return true;
    }
public:
    static HitboxPopup* create() {
        auto p = new HitboxPopup();
        if (p->init(270.f, 150.f, "square01_001.png") && p->setup()) {
            p->autorelease();
            return p;
        }
        delete p;
        return nullptr;
    }
};
}

class $modify(MultiplierLayer, GJBaseGameLayer) {
    bool playerCircleCollision(PlayerObject* player, GameObject* object) {
        CollisionScope scope(player);
        if (!object) return GJBaseGameLayer::playerCircleCollision(player, object);
        auto type = object->getType();
        if (type != GameObjectType::Hazard && type != GameObjectType::AnimatedHazard)
            return GJBaseGameLayer::playerCircleCollision(player, object);
        // Circular hazards use the radius directly, bypassing rectangle getters.
        struct RadiusScope {
            GameObject* object;
            float original;
            explicit RadiusScope(GameObject* obj, float factor)
              : object(obj), original(obj->m_objectRadius) { obj->m_objectRadius *= factor; }
            ~RadiusScope() { object->m_objectRadius = original; }
        } radius(object, values().hazard);
        return GJBaseGameLayer::playerCircleCollision(player, object);
    }
    int checkCollisions(PlayerObject* player, float dt, bool ignoreDamage) {
        CollisionScope scope(player);
        return GJBaseGameLayer::checkCollisions(player, dt, ignoreDamage);
    }
    void collisionCheckObjects(PlayerObject* player, std::vector<GameObject*>* objects, int count, float dt) {
        CollisionScope scope(player);
        GJBaseGameLayer::collisionCheckObjects(player, objects, count, dt);
    }
};

class $modify(MultiplierObject, GameObject) {
    OBB2D* getOrientedBox() {
        if (readingRect || !collisionPlayer) return GameObject::getOrientedBox();
        RectScope scope;
        auto box = GameObject::getOrientedBox();
        return scaledBox(box, multiplier(this));
    }
    CCRect const& getObjectRect2(float width, float height) {
        if (readingRect || !collisionPlayer)
            return GameObject::getObjectRect2(width, height);
        RectScope scope;
        auto const& rect = GameObject::getObjectRect2(width, height);
        float factor = multiplier(this);
        if (factor == 1.f) return rect;
        static thread_local CCRect results[16];
        static thread_local unsigned index = 0;
        auto& result = results[index++ % 16];
        result = scaled(rect, factor);
        return result;
    }
    CCRect getObjectRect(float width, float height) {
        if (readingRect) return GameObject::getObjectRect(width, height);
        RectScope scope;
        auto rect = GameObject::getObjectRect(width, height);
        return scaled(rect, multiplier(this));
    }
    CCRect const& getObjectRect() {
        if (readingRect || !collisionPlayer) return GameObject::getObjectRect();
        RectScope scope;
        auto const& rect = GameObject::getObjectRect();
        float factor = multiplier(this);
        if (factor == 1.f) return rect;
        // Keep separate storage so the game's cached rectangle is never changed.
        static thread_local CCRect results[16];
        static thread_local unsigned index = 0;
        auto& result = results[index++ % 16];
        result = scaled(rect, factor);
        return result;
    }
};

class $modify(MultiplierPlayer, PlayerObject) {
    OBB2D* getOrientedBox() {
        if (readingRect || !collisionPlayer) return PlayerObject::getOrientedBox();
        RectScope scope;
        auto box = PlayerObject::getOrientedBox();
        return scaledBox(box, multiplier(this));
    }
};

$execute {
    listenForKeybindSettingPresses("open-menu", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat && CCDirector::sharedDirector()->getRunningScene()) {
            if (auto popup = HitboxPopup::create()) popup->show();
        }
    });
}

