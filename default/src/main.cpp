#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <cmath>

using namespace geode::prelude;

static bool g_botEnabled = false;

class $modify(SmartBotPlayLayer, PlayLayer) {
    struct Fields {
        CCMenuItemSpriteExtra* toggleBtn = nullptr;
        bool isHolding = false;
        int jumpCooldown = 0;
    };

    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        if (!PlayLayer::init(level, useReplay, dontCreateObjects)) return false;

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        auto label = CCLabelBMFont::create(g_botEnabled ? "Bot: ON" : "Bot: OFF", "bigFont.fnt");
        label->setScale(0.45f);
        label->setColor(g_botEnabled ? ccColor3B{100, 255, 100} : ccColor3B{255, 255, 255});

        m_fields->toggleBtn = CCMenuItemSpriteExtra::create(
            label,
            this,
            menu_selector(SmartBotPlayLayer::onToggleBot)
        );

        auto menu = CCMenu::create();
        menu->addChild(m_fields->toggleBtn);
        menu->setPosition({75.f, winSize.height - 25.f});
        menu->setID("smartbot-menu"_spr);
        this->addChild(menu, 100);

        return true;
    }

    void onToggleBot(CCObject*) {
        g_botEnabled = !g_botEnabled;
        if (m_fields->toggleBtn) {
            if (auto label = typeinfo_cast<CCLabelBMFont*>(m_fields->toggleBtn->getNormalImage())) {
                label->setString(g_botEnabled ? "Bot: ON" : "Bot: OFF");
                label->setColor(g_botEnabled ? ccColor3B{100, 255, 100} : ccColor3B{255, 255, 255});
            }
        }
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);

        if (!g_botEnabled || !m_player1 || m_player1->m_isDead || m_hasCompletedLevel) {
            if (m_fields->isHolding && m_player1) {
                m_player1->releaseButton(PlayerButton::Jump);
                m_fields->isHolding = false;
            }
            return;
        }

        if (m_fields->jumpCooldown > 0) {
            m_fields->jumpCooldown--;
        }

        auto pPos = m_player1->getPosition();
        float speed = m_player1->m_playerSpeed;
        float lookAhead = 72.f * speed;
        bool shouldJump = false;
        bool shouldHold = false;

        if (m_objects) {
            for (auto* gameObj : CCArrayExt<GameObject*>(m_objects)) {
                if (!gameObj || !gameObj->isVisible()) continue;

                auto oPos = gameObj->getPosition();
                float dx = oPos.x - pPos.x;
                float dy = oPos.y - pPos.y;

                if (dx < -10.f || dx > lookAhead) continue;

                auto objType = gameObj->getType();
                int id = gameObj->m_objectID;

                // 1. Jump over hazards/spikes
                if (objType == GameObjectType::Hazard) {
                    if (std::abs(dy) < 28.f && dx > 12.f) {
                        shouldJump = true;
                    }
                }
                // 2. Jump onto solid blocks/steps directly in path
                else if (objType == GameObjectType::Solid) {
                    if (dy > -8.f && dy < 24.f && dx > 15.f && dx < lookAhead * 0.85f) {
                        shouldJump = true;
                    }
                }
                // 3. Click jump orbs (Yellow=36, Blue=84, Pink=141, Green=1022, Black=1330, Red=1333)
                else if (id == 36 || id == 84 || id == 141 || id == 1022 || id == 1330 || id == 1333) {
                    if (std::abs(dx) < 26.f && std::abs(dy) < 26.f) {
                        shouldJump = true;
                    }
                }
            }
        }

        // Ship/UFO/Wave altitude control (prevents floor crashes without spamming)
        if (m_player1->m_isShip || m_player1->m_isBird || m_player1->m_isDart) {
            if (pPos.y < 75.f) {
                shouldHold = true;
            }
        }

        if (shouldHold) {
            if (!m_fields->isHolding) {
                m_player1->pushButton(PlayerButton::Jump);
                m_fields->isHolding = true;
            }
        } else if (shouldJump && m_fields->jumpCooldown == 0) {
            m_player1->pushButton(PlayerButton::Jump);
            m_fields->isHolding = true;
            m_fields->jumpCooldown = 10;
        } else if (m_fields->isHolding) {
            m_player1->releaseButton(PlayerButton::Jump);
            m_fields->isHolding = false;
        }
    }
};
