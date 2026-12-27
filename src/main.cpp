// Collision handling informed by OverHack (MIT). See THIRD_PARTY_NOTICES.md.
#include <Geode/Geode.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace geode::prelude;

namespace {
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
                      object->m_objectType == GameObjectType::AnimatedHazard);
}

float rectFactor(GameObject* object) {
    auto layer = PlayLayer::get();
    if (!layer) return 1.f;
    if (object == static_cast<GameObject*>(layer->m_player1) ||
        object == static_cast<GameObject*>(layer->m_player2))
        return values().player;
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
}

class $modify(MultiplierLayer, GJBaseGameLayer) {
    void collisionCheckObjects(PlayerObject* player, std::vector<GameObject*>* objects, int count, float dt) {
        RadiusChanges changes;
        float factor = values().hazard;
        if (PlayLayer::get() && objects && std::isfinite(factor) && factor > 0.f && factor != 1.f) {
            int limit = std::min(count, static_cast<int>(objects->size()));
            for (int i = 0; i < limit; ++i) {
                auto object = (*objects)[i];
                if (!hazardType(object) || object->m_objectRadius <= 0.f) continue;
                auto found = std::find_if(changes.saved.begin(), changes.saved.end(),
                    [object](auto const& entry) { return entry.first == object; });
                if (found != changes.saved.end()) continue;
                changes.saved.emplace_back(object, object->m_objectRadius);
                object->m_objectRadius *= factor;
            }
        }
        GJBaseGameLayer::collisionCheckObjects(player, objects, count, dt);
    }
};

class $modify(MultiplierObject, GameObject) {
    CCRect const& getObjectRect() {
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

$execute {
    listenForKeybindSettingPresses("open-menu", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat && CCDirector::sharedDirector()->getRunningScene()) {
            if (auto popup = HitboxPopup::create()) popup->show();
        }
    });
}
