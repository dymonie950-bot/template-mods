
#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <queue>
#include <vector>
#include <cmath>

using namespace geode::prelude;

class $modify(PathfinderPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        if (!PlayLayer::init(level, useReplay, dontCreateObjects))
            return false;

        log::info("Pathfinder initialized!");
        return true;
    }

    void onQuit() {
        log::info("Pathfinder: gameplay ended");
        PlayLayer::onQuit();
    }
};

$execute {
    log::info("Pathfinder Geode mod loaded!");
}
