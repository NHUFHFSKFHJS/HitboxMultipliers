// Collision handling informed by OverHack (MIT). See THIRD_PARTY_NOTICES.md.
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
#include <vector>
#include <set>
#include <map>

using namespace geode::prelude;

namespace {
thread_local bool readingRect = false;
struct RectScope {
    bool previous = readingRect;
    RectScope() { readingRect = true; }
    ~RectScope() { readingRect = previous; }
};

OBB2D* scaleSlopeBox(OBB2D* original, float factor) {
    if (!original || !std::isfinite(factor) || factor <= 0.f || factor == 1.f)
        return original;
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
struct Values {
    float player = Mod::get()->getSavedValue<float>("player", 1.f);
    float solid = Mod::get()->getSavedValue<float>("solid", 1.f);
    float hazard = Mod::get()->getSavedValue<float>("hazard", 1.f);
};
Values& values() {
    static Values v;
    return v;
}

bool hazardType(GameObject* object) {
    return object && (object->m_objectType == GameObjectType::Hazard ||
                      object->m_objectType == GameObjectType::AnimatedHazard ||
                      (object->m_objectType == GameObjectType::Slope && object->m_slopeIsHazard));
}

void tracePath(char const* path, GameObject* object, float factor) {
    if (!object || factor == 1.f) return;
    static std::map<std::string, std::set<int>> seen;
    auto& ids = seen[path];
    if (ids.size() >= 15 || !ids.insert(object->m_objectID).second) return;
    log::info("[HitboxMultipliers] {} id={} type={} slopeHazard={} radius={} factor={}",
        path, object->m_objectID, static_cast<int>(object->m_objectType),
        object->m_slopeIsHazard, object->m_objectRadius, factor);
}

float rectFactor(GameObject* object) {
    auto layer = PlayLayer::get();
    if (!layer) return 1.f;
    if (object == static_cast<GameObject*>(layer->m_player1) ||
        object == static_cast<GameObject*>(layer->m_player2))
        return values().player;
    if (hazardType(object)) return values().hazard;
    switch (object->m_objectType) {
        case GameObjectType::Solid:
        case GameObjectType::Slope:
        case GameObjectType::Breakable: return values().solid;
        case GameObjectType::Hazard:
        case GameObjectType::AnimatedHazard: return values().hazard;
        default: return 1.f;
    }
}

// Restore the original radii before returning to the game.
struct RadiusChanges {
    std::vector<std::pair<GameObject*, float>> saved;
    void apply(GameObject* object, float factor) {
        if (!hazardType(object) || object->m_objectRadius <= 0.f) return;
        auto found = std::find_if(saved.begin(), saved.end(),
            [object](auto const& entry) { return entry.first == object; });
        if (found != saved.end()) return;
        saved.emplace_back(object, object->m_objectRadius);
        object->m_objectRadius *= factor;
    }
    ~RadiusChanges() {
        for (auto const& [object, radius] : saved) object->m_objectRadius = radius;
    }
};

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
    void updateDebugDraw() {
        RadiusChanges changes;
        float factor = values().hazard;
        if (PlayLayer::get() && std::isfinite(factor) && factor > 0.f && factor != 1.f) {
            // The game's overlay reads radii directly, outside collision checks.
            int first = std::max(0, m_leftSectionIndex - 1);
            int last = std::min(static_cast<int>(m_sections.size()), m_rightSectionIndex + 2);
            for (int x = first; x < last; ++x) {
                auto sections = m_sections[x];
                if (!sections) continue;
                for (auto objects : *sections) {
                    if (!objects) continue;
                    for (auto object : *objects) changes.apply(object, factor);
                }
            }
        }
        GJBaseGameLayer::updateDebugDraw();
    }
    bool playerCircleCollision(PlayerObject* player, GameObject* object) {
        RadiusChanges changes;
        float factor = values().hazard;
        if (PlayLayer::get() && std::isfinite(factor) && factor > 0.f && factor != 1.f) {
            tracePath("circle", object, factor);
            changes.apply(object, factor);
        }
        return GJBaseGameLayer::playerCircleCollision(player, object);
    }
};

class $modify(MultiplierObject, GameObject) {
    OBB2D* getOrientedBox() {
        if (readingRect || !PlayLayer::get())
            return GameObject::getOrientedBox();
        RectScope scope;
        auto box = GameObject::getOrientedBox();
        float factor = rectFactor(this);
        tracePath("box", this, factor);
        return scaleSlopeBox(box, factor);
    }
    CCRect const& getObjectRect2(float width, float height) {
        if (readingRect || !PlayLayer::get())
            return GameObject::getObjectRect2(width, height);
        RectScope scope;
        auto const& rect = GameObject::getObjectRect2(width, height);
        float factor = rectFactor(this);
        tracePath("rect", this, factor);
        if (!std::isfinite(factor) || factor <= 0.f || factor == 1.f) return rect;
        static thread_local CCRect results[16];
        static thread_local unsigned index = 0;
        auto& result = results[index++ % 16];
        float w = rect.size.width * factor, h = rect.size.height * factor;
        result = CCRect(rect.getMidX() - w * .5f, rect.getMidY() - h * .5f, w, h);
        return result;
    }
    CCRect const& getObjectRect() {
        if (readingRect) return GameObject::getObjectRect();
        RectScope scope;
        auto const& rect = GameObject::getObjectRect();
        float factor = rectFactor(this);
        if (!std::isfinite(factor) || factor <= 0.f || factor == 1.f) return rect;
        static thread_local CCRect results[16];
        static thread_local unsigned index = 0;
        auto& result = results[index++ % 16];
        float width = rect.size.width * factor;
        float height = rect.size.height * factor;
        result = CCRect(rect.getMidX() - width * .5f, rect.getMidY() - height * .5f, width, height);
        return result;
    }
};

class $modify(MultiplierPlayer, PlayerObject) {
    OBB2D* getOrientedBox() {
        if (readingRect || !PlayLayer::get()) return PlayerObject::getOrientedBox();
        RectScope scope;
        auto box = PlayerObject::getOrientedBox();
        return scaleSlopeBox(box, values().player);
    }
};

$execute {
    listenForKeybindSettingPresses("open-menu", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat && CCDirector::sharedDirector()->getRunningScene()) {
            if (auto popup = HitboxPopup::create()) popup->show();
        }
    });
}

