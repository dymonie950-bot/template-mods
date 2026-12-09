#include <Geode/Geode.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/ui/Notification.hpp>

#include <queue>
#include <vector>
#include <unordered_set>
#include <unordered_map>
#include <fstream>
#include <filesystem>
#include <cmath>

using namespace geode::prelude;

// ============================================================================
// 1. PLAYER STATE & HASHING
// ============================================================================

struct PlayerState {
    float x, y;
    float yVel;
    bool onGround;
    bool holding;

    bool operator==(const PlayerState& o) const {
        return std::abs(x - o.x) < 0.5f
            && std::abs(y - o.y) < 0.5f
            && std::abs(yVel - o.yVel) < 0.5f
            && onGround == o.onGround;
    }
};

struct StateHash {
    size_t operator()(const PlayerState& s) const {
        size_t h1 = std::hash<int>()(static_cast<int>(s.x * 10.0f));
        size_t h2 = std::hash<int>()(static_cast<int>(s.y * 10.0f));
        size_t h3 = std::hash<int>()(static_cast<int>(s.yVel * 100.0f));
        size_t h4 = std::hash<bool>()(s.onGround);
        return h1 ^ (h2 << 1) ^ (h3 << 2) ^ (h4 << 3);
    }
};

// ============================================================================
// 2. PHYSICS SIMULATOR (replace constants with exact 2.2091 values)
// ============================================================================

class CubeSimulator {
public:
    // TODO: Replace these with the real 2.2091 values from decompilation.
    float gravity       = -0.958199f;
    float jumpVelocity  = 11.180032f;
    float groundY       = 0.0f;
    float horizontalSpeed = 5.77f;
    float dt;

    explicit CubeSimulator(int fps) : dt(1.0f / static_cast<float>(fps)) {}

    // Returns true if the state is still alive after this step.
    bool step(PlayerState& s, const std::vector<float>& spikesX) {
        // Vertical physics
        if (!s.onGround) s.yVel += gravity * dt;
        if (s.holding && s.onGround) {
            s.yVel = jumpVelocity;
            s.onGround = false;
        }

        s.y += s.yVel * dt;

        // Ground collision
        if (s.y <= groundY) {
            s.y = groundY;
            s.yVel = 0.0f;
            s.onGround = true;
        } else {
            s.onGround = false;
        }

        // Horizontal movement
        s.x += horizontalSpeed * dt;

        // Spike collision (simplified: flat spike, 1 unit tall)
        for (float sx : spikesX) {
            if (std::abs(s.x - sx) < 15.0f && s.y < 30.0f) {
                return false;
            }
        }

        // Out-of-bounds check
        if (s.y < -1000.0f) return false;
        return true;
    }
};

// ============================================================================
// 3. BFS PATHFINDER
// ============================================================================

struct PathResult {
    bool found = false;
    std::vector<bool> inputs;   // true = hold, false = release
    size_t visitedStates = 0;
};

PathResult findPath(
    float startX,
    float goalX,
    const std::vector<float>& spikesX,
    int maxDepth,
    bool allowHolding,
    int fps
) {
    CubeSimulator sim(fps);
    std::queue<PlayerState> q;
    std::unordered_set<PlayerState, StateHash> visited;
    std::unordered_map<PlayerState, PlayerState, StateHash> parent;
    std::unordered_map<PlayerState, bool, StateHash> actionTaken;

    PlayerState start{startX, 0.0f, 0.0f, true, false};
    q.push(start);
    visited.insert(start);

    PathResult result;
    int framesExplored = 0;

    while (!q.empty() && framesExplored < maxDepth) {
        PlayerState current = q.front();
        q.pop();
        ++framesExplored;

        // Goal reached — reconstruct inputs
        if (current.x >= goalX) {
            std::vector<bool> inputs;
            PlayerState cur = current;
            while (!(cur == start)) {
                inputs.push_back(actionTaken[cur]);
                cur = parent[cur];
            }
            std::reverse(inputs.begin(), inputs.end());
            result.found = true;
            result.inputs = std::move(inputs);
            result.visitedStates = visited.size();
            return result;
        }

        // Explore inputs
        std::vector<bool> actions = allowHolding ? std::vector<bool>{false, true}
                                                 : std::vector<bool>{false};
        for (bool hold : actions) {
            PlayerState next = current;
            next.holding = hold;

            if (!sim.step(next, spikesX)) continue;

            if (visited.find(next) == visited.end()) {
                visited.insert(next);
                parent[next] = current;
                actionTaken[next] = hold;
                q.push(next);
            }
        }
    }

    result.visitedStates = visited.size();
    return result;
}

// ============================================================================
// 4. MACRO EXPORT (.gdr2 format — compatible with xdBot & other bots)
// ============================================================================

bool exportMacro(const std::vector<bool>& inputs, const std::string& levelName, int fps) {
    auto dir = Mod::get()->getConfigDir() / "macros";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        log::error("Failed to create macros dir: {}", ec.message());
        return false;
    }

    auto path = dir / (levelName + "_pathfinder.gdr2");
    std::ofstream out(path);
    if (!out.is_open()) return false;

    // gdr2 header: bot name, framerate, then "frame;action" lines
    // Action bit 1 = player 1, value as int
    out << "dymonie.pathfinder\n";
    out << fps << "\n";

    for (size_t frame = 0; frame < inputs.size(); ++frame) {
        // 1 = press, 2 = release (xdBot convention: bitmask, 1=p1 press, 2=p1 release)
        int action = inputs[frame] ? 1 : 2;
        out << frame << ";" << action << "\n";
    }
    out << "end\n";
    out.close();

    log::info("Macro saved to {}", path.string());
    return true;
}

// ============================================================================
// 5. GEODE HOOK
// ============================================================================

class $modify(DymonieLevelInfoLayer, LevelInfoLayer) {
    bool init(GJGameLevel* level) {
        if (!LevelInfoLayer::init(level)) return false;

        // Add "Pathfind (BFS)" button next to the play button
        auto playMenu = this->getChildByID("play-menu");
        if (!playMenu) {
            log::warn("Could not find play-menu; button not added.");
            return true;
        }

        auto sprite = ButtonSprite::create("Pathfind (BFS)", "bigFont.fnt", "GJ_button_01.png", 0.8f);
        auto button = CCMenuItemSpriteExtra::create(
            sprite,
            this,
            menu_selector(DymonieLevelInfoLayer::onPathfindButton)
        );
        button->setID("pathfinder-button"_spr);
        playMenu->addChild(button);
        playMenu->updateLayout();

        return true;
    }

    void onPathfindButton(CCObject*) {
        if (!m_level) return;

        // Capture everything needed inside the async lambda
        std::string levelString = m_level->m_levelString;
        std::string levelName   = m_level->m_levelName;
        int  maxDepth     = static_cast<int>(Mod::get()->getSettingValue<int64_t>("max-depth"));
        bool allowHolding = Mod::get()->getSettingValue<bool>("allow-holding");
        bool autoExport   = Mod::get()->getSettingValue<bool>("auto-export");
        bool showProgress = Mod::get()->getSettingValue<bool>("show-progress");
        int  fps          = static_cast<int>(Mod::get()->getSettingValue<int64_t>("frame-rate"));

        // Show loading notification
        if (showProgress) {
            Notification::create("Pathfinder running...", NotificationIcon::Loading, 0.0f)->show();
        }

        // Launch BFS on a background thread
        async::spawn([levelString, levelName, maxDepth, allowHolding, autoExport, fps]() -> PathResult {
            // TODO: Parse levelString into spikesX and goalX.
            // For now, use a placeholder obstacle layout so the pipeline is testable.
            std::vector<float> spikesX = { 300.0f, 600.0f, 900.0f };
            float goalX = 1500.0f;

            // Hook the level parser here. GD level string is base64+gzip;
            // see camila314/pathfinder's `gd-sim` for a full parser reference.
            (void)levelString;

            auto res = findPath(0.0f, goalX, spikesX, maxDepth, allowHolding, fps);

            if (res.found && autoExport) {
                exportMacro(res.inputs, levelName, fps);
            }
            return res;
        }).listen([](PathResult result) {
            if (result.found) {
                Notification::create(
                    fmt::format("Path found! {} inputs, {} states explored",
                                result.inputs.size(), result.visitedStates),
                    NotificationIcon::Success
                )->show();
            } else {
                Notification::create(
                    fmt::format("No path found ({} states explored). "
                                "Level may be unsolvable under this physics model.",
                                result.visitedStates),
                    NotificationIcon::Error
                )->show();
            }
        });
    }
};
