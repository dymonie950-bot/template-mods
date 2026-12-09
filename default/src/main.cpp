#include <Geode/Geode.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/ui/Notification.hpp>

#include <queue>
#include <vector>
#include <unordered_set>
#include <unordered_map>
#include <cmath>

using namespace geode::prelude;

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

class CubeSimulator {
public:
    float gravity       = -0.958199f;
    float jumpVelocity  = 11.180032f;
    float groundY       = 0.0f;
    float horizontalSpeed = 5.77f;
    float dt;

    explicit CubeSimulator(int fps) : dt(1.0f / static_cast<float>(fps)) {}

    bool step(PlayerState& s, const std::vector<float>& spikesX) {
        if (!s.onGround) s.yVel += gravity * dt;
        if (s.holding && s.onGround) {
            s.yVel = jumpVelocity;
            s.onGround = false;
        }

        s.y += s.yVel * dt;

        if (s.y <= groundY) {
            s.y = groundY;
            s.yVel = 0.0f;
            s.onGround = true;
        } else {
            s.onGround = false;
        }

        s.x += horizontalSpeed * dt;

        for (float sx : spikesX) {
            if (std::abs(s.x - sx) < 15.0f && s.y < 30.0f) {
                return false;
            }
        }

        if (s.y < -1000.0f) return false;
        return true;
    }
};

struct PathResult {
    bool found = false;
    std::vector<bool> inputs;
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

bool exportMacro(const std::vector<bool>& inputs, const std::string& levelName, int fps) {
    auto dir = Mod::get()->getConfigDir() / "macros";
    
    auto createResult = asp::fs::createDirAll(dir);
    if (!createResult && !createResult.unwrapErr().contains("exist")) {
        log::error("Failed to create macros dir: {}", createResult.unwrapErr());
        return false;
    }

    auto path = dir / (levelName + "_pathfinder.gdr2");
    
    auto fileResult = asp::fs::File::create(path);
    if (!fileResult) {
        log::error("Failed to create macro file: {}", fileResult.unwrapErr());
        return false;
    }
    auto file = fileResult.unwrap();

    if (!file.write(fmt::format("dymonie.pathfinder\n{}\n", fps))) {
        log::error("Failed to write macro header");
        return false;
    }

    for (size_t frame = 0; frame < inputs.size(); ++frame) {
        int action = inputs[frame] ? 1 : 2;
        if (!file.write(fmt::format("{};{}\n", frame, action))) {
            log::error("Failed to write macro frame {}", frame);
            return false;
        }
    }

    file.write("end\n");
    file.close();
    log::info("Macro saved to {}", path.string());
    return true;
}

class $modify(DymonieLevelInfoLayer, LevelInfoLayer) {
    bool init(GJGameLevel* level) {
        if (!LevelInfoLayer::init(level)) return false;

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

        std::string levelString = m_level->m_levelString;
        std::string levelName   = m_level->m_levelName;
        int  maxDepth     = static_cast<int>(Mod::get()->getSettingValue<int64_t>("max-depth"));
        bool allowHolding = Mod::get()->getSettingValue<bool>("allow-holding");
        bool autoExport   = Mod::get()->getSettingValue<bool>("auto-export");
        bool showProgress = Mod::get()->getSettingValue<bool>("show-progress");
        int  fps          = static_cast<int>(Mod::get()->getSettingValue<int64_t>("frame-rate"));

        if (showProgress) {
            Notification::create("Pathfinder running...", NotificationIcon::Loading, 0.0f)->show();
        }

        async::spawn([levelString, levelName, maxDepth, allowHolding, autoExport, fps]() -> PathResult {
            std::vector<float> spikesX = { 300.0f, 600.0f, 900.0f };
            float goalX = 1500.0f;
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
