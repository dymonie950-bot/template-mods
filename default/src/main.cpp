
#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <vector>
#include <cmath>
#include <algorithm>

using namespace geode::prelude;

namespace Pathfinder {

struct Point {
    float x;
    float y;
};

struct Rect {
    float left;
    float right;
    float bottom;
    float top;
};

struct PathNode {
    Point position;
    float time;
};

struct Obstacle {
    Rect bounds;
    bool dangerous = true;
};

static std::vector<PathNode> currentPath;
static std::vector<Obstacle> obstacles;

bool collides(Rect a, Rect b) {
    return a.left < b.right &&
           a.right > b.left &&
           a.bottom < b.top &&
           a.top > b.bottom;
}

std::vector<PathNode> calculateJump(
    Point start,
    float horizontalSpeed,
    float jumpPower,
    float gravity,
    float duration
) {
    std::vector<PathNode> path;

    for (int i = 0; i <= 50; i++) {
        float t = duration * i / 50.f;

        Point p {
            start.x + horizontalSpeed * t,
            start.y + jumpPower * t
                - 0.5f * gravity * t * t
        };

        path.push_back({p, t});
    }

    return path;
}

bool isPathClear(
    const std::vector<PathNode>& path,
    Rect player,
    const std::vector<Obstacle>& objects
) {
    for (const auto& node : path) {
        Rect test {
            node.position.x + player.left,
            node.position.x + player.right,
            node.position.y + player.bottom,
            node.position.y + player.top
        };

        for (const auto& obstacle : objects) {
            if (obstacle.dangerous &&
                collides(test, obstacle.bounds)) {
                return false;
            }
        }
    }

    return true;
}

void clearAnalysis() {
    currentPath.clear();
    obstacles.clear();
}

}

// Main menu integration
class $modify(PathfinderMenu, MenuLayer) {
    void onMoreGames(CCObject* sender) {
        FLAlertLayer::create(
            "PATHFINDER ULTIMATE",
            "Pathfinder Ultimate loaded!\\n\\n"
            "Jump calculations: Ready\\n"
            "Collision mathematics: Ready\\n"
            "Route analysis: Foundation ready\\n\\n"
            "Live level scanning is not implemented yet.",
            "OK"
        )->show();
    }
};

// Gameplay integration
class $modify(PathfinderPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        if (!PlayLayer::init(level, useReplay, dontCreateObjects))
            return false;

        Pathfinder::clearAnalysis();

        return true;
    }

    void onQuit() {
        Pathfinder::clearAnalysis();
        PlayLayer::onQuit();
    }
};
