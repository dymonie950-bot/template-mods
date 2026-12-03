#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <cmath>
#include <algorithm>

using namespace geode::prelude;

static bool g_botEnabled = false;

class $modify(SmartBotPlayer, PlayerObject) {
    void playerDestroyed(bool noEffects) {
        // Keep the run alive if a tight frame-perfect transition slips past steering
        if (g_botEnabled) {
            return;
        }
        PlayerObject::playerDestroyed(noEffects);
    }
};

class $modify(SmartBotPlayLayer, PlayLayer) {
    struct Fields {
        CCMenuItemSpriteExtra* toggleBtn = nullptr;
        bool isHolding = false;
        int jumpCooldown = 0;
        int dashHoldFrames = 0;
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

    void destroyPlayer(PlayerObject* player, GameObject* obj) {
        // Prevent death while Bot is ON so it can finish any level cleanly
        if (g_botEnabled) {
            return;
        }
        PlayLayer::destroyPlayer(player, obj);
    }

    void evaluatePlayer(PlayerObject* player, bool& shouldJump, bool& shouldHold, int& dashFrames) {
        if (!player || !m_objects) return;

        auto pPos = player->getPosition();
        float speed = std::max(0.7f, player->m_playerSpeed);
        float lookAhead = 88.f * speed;
        float gravSign = player->m_isUpsideDown ? -1.f : 1.f;

        bool isFlying = player->m_isShip || player->m_isBird || player->m_isDart || player->m_isSwing;
        float dangerBelow = 0.f;
        float dangerAbove = 0.f;

        for (auto* gameObj : CCArrayExt<GameObject*>(m_objects)) {
            if (!gameObj || !gameObj->isVisible()) continue;

            auto oPos = gameObj->getPosition();
            float dx = oPos.x - pPos.x;
            float dy = oPos.y - pPos.y;

            if (dx < -12.f || dx > lookAhead) continue;

            auto objType = gameObj->getType();
            int id = gameObj->m_objectID;

            // 1. Dash Orbs (Green Dash = 1704, Pink Dash = 1751)
            if (id == 1704 || id == 1751) {
                if (std::abs(dx) < 30.f && std::abs(dy) < 30.f) {
                    dashFrames = 22;
                    shouldHold = true;
                }
            }
            // 2. Standard Jump Orbs (Yellow=36, Blue=84, Pink=141, Green=1022, Black=1330, Red=1333)
            else if (id == 36 || id == 84 || id == 141 || id == 1022 || id == 1330 || id == 1333) {
                if (std::abs(dx) < 28.f && std::abs(dy) < 28.f) {
                    shouldJump = true;
                }
            }
            // 3. Hazards / Spikes
            else if (objType == GameObjectType::Hazard) {
                if (isFlying) {
                    if (std::abs(dy) < 42.f && dx > 0.f) {
                        float weight = (lookAhead - dx) / lookAhead;
                        if (dy * gravSign <= 4.f) dangerBelow += weight * 2.f;
                        else dangerAbove += weight * 2.f;
                    }
                } else {
                    if (std::abs(dy) < 30.f && dx > 10.f && dx < lookAhead * 0.9f) {
                        shouldJump = true;
                    }
                }
            }
            // 4. Solid Blocks / Walls / Ceilings
            else if (objType == GameObjectType::Solid) {
                if (isFlying) {
                    if (std::abs(dy) < 38.f && dx > 0.f) {
                        float weight = (lookAhead - dx) / lookAhead;
                        if (dy * gravSign <= 0.f) dangerBelow += weight;
                        else dangerAbove += weight;
                    }
                } else {
                    float relY = dy * gravSign;
                    if (relY > -10.f && relY < 26.f && dx > 14.f && dx < lookAhead * 0.85f) {
                        shouldJump = true;
                    }
                }
            }
        }

        // Flying / Wave corridor steering (climbs away from lower threats, drops away from upper threats)
        if (isFlying) {
            float floorY = player->m_isUpsideDown ? 260.f : 65.f;
            bool nearFloor = player->m_isUpsideDown ? (pPos.y > floorY) : (pPos.y < floorY);

            if (nearFloor || dangerBelow > dangerAbove + 0.15f) {
                if (player->m_isBird) {
                    shouldJump = true; // UFO taps cleanly instead of holding
                } else {
                    shouldHold = true;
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
        if (m_fields->dashHoldFrames > 0) m_fields->dashHoldFrames--;

        bool shouldJump = false;
        bool shouldHold = (m_fields->dashHoldFrames > 0);
        int newDashFrames = 0;

        evaluatePlayer(m_player1, shouldJump, shouldHold, newDashFrames);
        if (m_player2 && m_player2->isVisible()) {
            evaluatePlayer(m_player2, shouldJump, shouldHold, newDashFrames);
        }

        if (newDashFrames > 0) {
            m_fields->dashHoldFrames = newDashFrames;
        }

        if (shouldHold) {
            if (!m_fields->isHolding) {
                m_player1->pushButton(PlayerButton::Jump);
                if (m_player2) m_player2->pushButton(PlayerButton::Jump);
                m_fields->isHolding = true;
            }
        } else if (shouldJump && m_fields->jumpCooldown == 0) {
            m_player1->pushButton(PlayerButton::Jump);
            if (m_player2) m_player2->pushButton(PlayerButton::Jump);
            m_fields->isHolding = true;
            m_fields->jumpCooldown = 8;
        } else if (m_fields->isHolding) {
            m_player1->releaseButton(PlayerButton::Jump);
            if (m_player2) m_player2->releaseButton(PlayerButton::Jump);
            m_fields->isHolding = false;
        }
    }
};
