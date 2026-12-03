#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <cmath>
#include <algorithm>
#include <unordered_map>

using namespace geode::prelude;

static bool g_botEnabled = false;

// getType() is a virtual + big switch — cache it per object ID.
static std::unordered_map<int, GameObjectType> s_typeCache;

static GameObjectType cachedType(GameObject* obj) {
    int id = obj->m_objectID;
    if (id <= 0) return obj->getType();      // generic objects — don't cache
    auto it = s_typeCache.find(id);
    if (it != s_typeCache.end()) return it->second;
    auto t = obj->getType();
    s_typeCache[id] = t;
    return t;
}

class $modify(SmartBotPlayLayer, PlayLayer) {
    struct Fields {
        CCMenuItemSpriteExtra* toggleBtn = nullptr;
        CCLabelBMFont*         toggleLabel = nullptr;
        bool   isHolding        = false;
        int    holdFrames       = 0;
        int    jumpCooldown     = 0;
        int    teleportCooldown = 0;
        CCPoint lastPlayerPos   = ccp(0, 0);
        bool    hasLastPos      = false;
    };

    struct Decision {
        bool jump = false;
        bool hold = false;
        int  holdFrames = 0;
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;

        g_botEnabled = Mod::get()->getSavedValue<bool>("botEnabled", false);

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        m_fields->toggleLabel = CCLabelBMFont::create(
            g_botEnabled ? "Bot: ON" : "Bot: OFF", "bigFont.fnt");
        m_fields->toggleLabel->setScale(0.45f);
        m_fields->toggleLabel->setColor(
            g_botEnabled ? ccColor3B{100, 255, 100} : ccColor3B{255, 255, 255});
        m_fields->toggleLabel->setOpacity(255);

        m_fields->toggleBtn = CCMenuItemSpriteExtra::create(
            m_fields->toggleLabel, this,
            menu_selector(SmartBotPlayLayer::onToggleBot));

        auto menu = CCMenu::create();
        menu->addChild(m_fields->toggleBtn);
        menu->setPosition({75.f, winSize.height - 25.f});
        menu->setID("smartbot-menu"_spr);
        this->addChild(menu, 100);

        return true;
    }

    void onToggleBot(CCObject*) {
        g_botEnabled = !g_botEnabled;
        Mod::get()->setSavedValue("botEnabled", g_botEnabled);
        if (m_fields->toggleLabel) {
            m_fields->toggleLabel->setString(g_botEnabled ? "Bot: ON" : "Bot: OFF");
            m_fields->toggleLabel->setColor(
                g_botEnabled ? ccColor3B{100, 255, 100} : ccColor3B{255, 255, 255});
        }
    }

    // ── Input runs BEFORE PlayLayer::update() → zero input latency ────────────
    void update(float dt) {
        if (g_botEnabled) applyBotInput();
        PlayLayer::update(dt);
    }

    void releaseAll() {
        if (!m_fields->isHolding) return;
        if (m_player1) m_player1->releaseButton(PlayerButton::Jump);
        if (m_player2) m_player2->releaseButton(PlayerButton::Jump);
        m_fields->isHolding = false;
    }

    void applyBotInput() {
        auto* p1 = m_player1;
        if (!p1) return;

        // Practice mode uses checkpoints that desync our tracking state.
        if (m_isPracticeMode) { releaseAll(); return; }

        // ── Teleport / portal detection ──────────────────────────────────────
        // A single-frame jump of >80px means a portal moved us. Don't spam
        // input while the player is mid-teleport.
        auto curPos = p1->getPosition();
        if (m_fields->hasLastPos) {
            float dx = curPos.x - m_fields->lastPlayerPos.x;
            float dy = curPos.y - m_fields->lastPlayerPos.y;
            if (dx * dx + dy * dy > 6400.f) m_fields->teleportCooldown = 10;
        }
        m_fields->lastPlayerPos = curPos;
        m_fields->hasLastPos    = true;

        if (m_fields->teleportCooldown > 0) {
            m_fields->teleportCooldown--;
            releaseAll();
            return;
        }

        if (p1->m_isDead || m_hasCompletedLevel) { releaseAll(); return; }

        auto* p2 = m_player2;
        bool p2Active = p2 && p2->isVisible() && !p2->m_isDead;

        if (m_fields->jumpCooldown > 0) m_fields->jumpCooldown--;
        if (m_fields->holdFrames   > 0) m_fields->holdFrames--;

        Decision d1 = evaluatePlayer(p1);
        Decision d2 = p2Active ? evaluatePlayer(p2) : Decision{};

        bool shouldJump = d1.jump || d2.jump;
        bool shouldHold = d1.hold || d2.hold;
        int  newHold    = std::min(20, std::max(d1.holdFrames, d2.holdFrames));

        if (newHold > m_fields->holdFrames) m_fields->holdFrames = newHold;

        if (shouldHold || m_fields->holdFrames > 0) {
            if (!m_fields->isHolding) {
                p1->pushButton(PlayerButton::Jump);
                if (p2Active) p2->pushButton(PlayerButton::Jump);
                m_fields->isHolding = true;
            }
        } else if (shouldJump && m_fields->jumpCooldown == 0) {
            p1->pushButton(PlayerButton::Jump);
            if (p2Active) p2->pushButton(PlayerButton::Jump);
            m_fields->isHolding   = true;
            m_fields->holdFrames  = 6;
            m_fields->jumpCooldown = 4;
        } else if (m_fields->isHolding) {
            releaseAll();
        }
    }

    Decision evaluatePlayer(PlayerObject* p) {
        Decision d;
        if (!p || !m_objects) return d;

        auto pRect   = p->getObjectRect();
        float pCX    = pRect.origin.x + pRect.size.width  * 0.5f;
        float pCY    = pRect.origin.y + pRect.size.height * 0.5f;
        float pH     = pRect.size.height;

        bool flying  = p->m_isShip || p->m_isBird || p->m_isDart || p->m_isSwing;
        bool swing   = p->m_isSwing;
        bool wave    = p->m_isDart;
        bool shipUfo = p->m_isShip || p->m_isBird;

        float speedMult = std::max(0.5f, p->m_playerSpeed);
        float lookAhead = 150.f * speedMult * (flying ? 1.5f : 1.f);
        float vRange    = flying ? (80.f + pH) : (40.f + pH);

        float dangerBelow = 0.f, dangerAbove    = 0.f;
        float immedBelow  = 0.f, immedAbove     = 0.f;
        bool  hazardAhead = false;
        float hazardDist  = 9999.f;
        bool  orbNearby   = false;
        bool  dashOrbNear = false;

        for (auto* obj : CCArrayExt<GameObject*>(m_objects)) {
            if (!obj) continue;

            // Coarse cull by position — cheap
            auto oPos = obj->getPosition();
            float dx  = oPos.x - pCX;
            if (dx < -30.f || dx > lookAhead) continue;

            // Fine cull by AABB
            auto oRect = obj->getObjectRect();
            if (oRect.size.width <= 0.f || oRect.size.height <= 0.f) continue;

            float oCY = oRect.origin.y + oRect.size.height * 0.5f;
            float dy  = oCY - pCY;
            if (std::abs(dy) > vRange) continue;

            auto type = cachedType(obj);
            int  id   = obj->m_objectID;

            // ── Dash orbs (green 1704 / pink 1751) ───────────────────────────
            if (id == 1704 || id == 1751) {
                if (std::abs(dx) < 45.f && std::abs(dy) < 45.f)
                    dashOrbNear = true;
                continue;
            }
            // ── Regular orbs (yellow/blue/pink/green/black/red) ──────────────
            if (id == 36 || id == 84 || id == 141 || id == 1022 ||
                id == 1330 || id == 1333) {
                if (std::abs(dx) < 40.f && std::abs(dy) < 40.f)
                    orbNearby = true;
                continue;
            }

            // Portals — teleport detection handles the state change
            if (type == GameObjectType::Portal) continue;

            // ── Hazards (static + animated) ─────────────────────────────────
            if (type == GameObjectType::Hazard ||
                type == GameObjectType::AnimatedHazard) {
                if (flying) {
                    float w = (lookAhead - dx) / lookAhead;
                    if (dy < 0.f) dangerBelow += w;
                    else          dangerAbove += w;
                    if (dx < 70.f) {
                        if (dy < 0.f) immedBelow = std::max(immedBelow, w);
                        else          immedAbove = std::max(immedAbove, w);
                    }
                } else {
                    // Ignore hazards well above head-height — jumping into them is bad.
                    float relY = p->m_isUpsideDown ? -dy : dy;
                    if (relY < pH * 0.5f && dx > 10.f && dx < lookAhead) {
                        hazardAhead = true;
                        hazardDist  = std::min(hazardDist, dx);
                    }
                }
                continue;
            }

            // ── Solids / blocks ─────────────────────────────────────────────
            if (type == GameObjectType::Solid) {
                if (flying) {
                    float w = (lookAhead - dx) / lookAhead;
                    if (dy < 0.f) dangerBelow += w;
                    else          dangerAbove += w;
                } else {
                    float relY = p->m_isUpsideDown ? -dy : dy;
                    // Only feet/body-level obstacles require a jump.
                    if (relY > -pH * 0.8f && relY < pH * 0.5f &&
                        dx > 15.f && dx < lookAhead * 0.9f) {
                        hazardAhead = true;
                        hazardDist  = std::min(hazardDist, dx);
                    }
                }
            }
        }

        // ── Decide ──────────────────────────────────────────────────────────
        if (flying) {
            if (swing) {
                // Swing copter: tap to flip. Do not hold.
                if (immedBelow > immedAbove + 0.15f && !m_fields->isHolding) {
                    d.jump = true;
                    d.holdFrames = 1;
                }
            } else if (wave) {
                if (dangerBelow > dangerAbove + 0.1f) {
                    d.hold = true;
                    d.holdFrames = 3;
                }
            } else if (shipUfo) {
                bool nearFloor = pRect.origin.y < 90.f && !p->m_isUpsideDown;
                if (dangerBelow > dangerAbove + 0.2f || nearFloor) {
                    d.hold = true;
                    d.holdFrames = 4;
                }
            }
        } else {
            // Cube / ball / robot / spider
            bool nearGround =
                std::abs(p->m_yVelocity) < 1.5f &&
                (pRect.origin.y < 90.f ||
                 (p->m_isUpsideDown && pRect.origin.y > 240.f));

            if (hazardAhead && (nearGround || hazardDist < 30.f)) {
                d.jump = true;
                d.holdFrames = std::max(d.holdFrames, 5);
            }
            if (orbNearby) {
                d.jump = true;
                d.holdFrames = std::max(d.holdFrames, 4);
            }
            if (dashOrbNear) {
                d.hold = true;
                d.holdFrames = std::max(d.holdFrames, 12);
            }
        }

        return d;
    }
};
