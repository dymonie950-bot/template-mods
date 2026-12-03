#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <cmath>
#include <algorithm>

using namespace geode::prelude;

static bool g_botEnabled = false;

class $modify(SmartBotBaseGameLayer, GJBaseGameLayer) {
    void destroyPlayer(PlayerObject* player, GameObject* obj) {
        // In GD 2.2, collisions route through GJBaseGameLayer::destroyPlayer
        if (g_botEnabled && obj != m_anticheatSpike) {
            return;
        }
        GJBaseGameLayer::destroyPlayer(player, obj);
    }
};

class $modify(SmartBotPlayLayer, PlayLayer) {
    struct Fields {
        CCMenuItemSpriteExtra* toggleBtn = nullptr;
        bool isHolding = false;
        int holdFrames = 0;
        int jumpCooldown = 0;
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;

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

    void evaluatePlayer(PlayerObject* player, bool& shouldJump, bool& shouldHold, int& newHoldFrames) {
        if (!player || !m_objects) return;

        auto pPos = player->getPosition();
        float speed = std::max(0.8f, player->m_playerSpeed);
        float lookAhead = 130.f * speed;
        float gravSign = player->m_isUpsideDown ? -1.f : 1.f;

        bool isFlying = player->m_isShip || player->m_isBird || player->m_isDart || player->m_isSwing;
        float dangerBelow = 0.f;
        float dangerAbove = 0.f;

        for (auto* gameObj : CCArrayExt<GameObject*>(m_objects)) {
            if (!gameObj || !gameObj->isVisible() || gameObj == m_anticheatSpike) continue;

            auto oPos = gameObj->getPosition();
            float dx = oPos.x - pPos.x;
            float dy = oPos.y - pPos.y;

            if (dx < -10.f || dx > lookAhead) continue;

            auto objType = gameObj->getType();
            int id = gameObj->m_objectID;

            // 1. Dash Orbs (Green Dash = 1704, Pink Dash = 1751)
            if (id == 1704 || id == 1751) {
                if (std::abs(dx) < 35.f && std::abs(dy) < 35.f) {
                    newHoldFrames = std::max(newHoldFrames, 24);
                    shouldHold = true;
                }
            }
            // 2. Standard Jump Orbs (Yellow=36, Blue=84, Pink=141, Green=1022, Black=1330, Red=1333)
            else if (id == 36 || id == 84 || id == 141 || id == 1022 || id == 1330 || id == 1333) {
                if (std::abs(dx) < 32.f && std::abs(dy) < 32.f) {
                    shouldJump = true;
                    newHoldFrames = std::max(newHoldFrames, 6);
                }
            }
            // 3. Hazards / Spikes
            else if (objType == GameObjectType::Hazard) {
                if (isFlying) {
                    if (std::abs(dy) < 50.f && dx > 0.f) {
                        float weight = (lookAhead - dx) / lookAhead;
                        if (dy * gravSign <= 4.f) dangerBelow += weight * 2.5f;
                        else dangerAbove += weight * 2.5f;
                    }
                } else {
                    if (std::abs(dy) < 34.f && dx > 15.f && dx < lookAhead) {
                        shouldJump = true;
                        newHoldFrames = std::max(newHoldFrames, 10);
                    }
                }
            }
            // 4. Solid Blocks / Walls / Ceilings
            else if (objType == GameObjectType::Solid) {
                if (isFlying) {
                    if (std::abs(dy) < 45.f && dx > 0.f) {
                        float weight = (lookAhead - dx) / lookAhead;
                        if (dy * gravSign <= 0.f) dangerBelow += weight;
                        else dangerAbove += weight;
                    }
                } else {
                    float relY = dy * gravSign;
                    if (relY > -6.f && relY < 32.f && dx > 18.f && dx < lookAhead * 0.9f) {
                        shouldJump = true;
                        newHoldFrames = std::max(newHoldFrames, 10);
                    }
                }
            }
        }

        // Flying / Wave corridor steering
        if (isFlying) {
            float floorY = player->m_isUpsideDown ? 255.f : 75.f;
            bool nearFloor = player->m_isUpsideDown ? (pPos.y > floorY) : (pPos.y < floorY);

            if (nearFloor || dangerBelow > dangerAbove + 0.1f) {
                if (player->m_isBird) {
                    shouldJump = true;
                    newHoldFrames = std::max(newHoldFrames, 3);
                } else {
                    shouldHold = true;
                    newHoldFrames = std::max(newHoldFrames, 4);
                }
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

        if (m_fields->jumpCooldown > 0) m_fields->jumpCooldown--;
        if (m_fields->holdFrames > 0) m_fields->holdFrames--;

        bool shouldJump = false;
        bool shouldHold = false;
        int newHoldFrames = 0;

        evaluatePlayer(m_player1, shouldJump, shouldHold, newHoldFrames);
        if (m_player2 && m_player2->isVisible()) {
            evaluatePlayer(m_player2, shouldJump, shouldHold, newHoldFrames);
        }

        if (newHoldFrames > m_fields->holdFrames) {
            m_fields->holdFrames = newHoldFrames;
        }

        if (shouldHold || m_fields->holdFrames > 0) {
            if (!m_fields->isHolding) {
                m_player1->pushButton(PlayerButton::Jump);
                if (m_player2) m_player2->pushButton(PlayerButton::Jump);
                m_fields->isHolding = true;
            }
        } else if (shouldJump && m_fields->jumpCooldown == 0) {
            m_player1->pushButton(PlayerButton::Jump);
            if (m_player2) m_player2->pushButton(PlayerButton::Jump);
            m_fields->isHolding = true;
            m_fields->holdFrames = 8;
            m_fields->jumpCooldown = 12;
        } else if (m_fields->isHolding) {
            m_player1->releaseButton(PlayerButton::Jump);
            if (m_player2) m_player2->releaseButton(PlayerButton::Jump);
            m_fields->isHolding = false;
        }
    }
};
