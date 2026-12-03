#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <random>
#include <string>

using namespace geode::prelude;

class $modify(MyAutoBuilderUI, EditorUI) {
    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;

        auto winSize = CCDirector::sharedDirector()->getWinSize();

        auto btnSpr = ButtonSprite::create("Build", "goldFont.fnt", "GJ_button_01.png", 0.7f);
        auto buildBtn = CCMenuItemSpriteExtra::create(
            btnSpr,
            this,
            menu_selector(MyAutoBuilderUI::onAutoBuild)
        );

        auto menu = CCMenu::create();
        menu->addChild(buildBtn);
        menu->setPosition({winSize.width - 55.f, winSize.height - 95.f});
        menu->setID("autobuilder-menu"_spr);
        this->addChild(menu, 100);

        return true;
    }

    void onAutoBuild(CCObject*) {
        auto editor = LevelEditorLayer::get();
        if (!editor) return;

        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<> patternDist(0, 3);

        std::string levelStr = "";
        float x = 300.f;
        float y = 15.f;

        // Generate 25 varied gameplay segments
        for (int i = 0; i < 25; ++i) {
            int pattern = patternDist(gen);

            if (pattern == 0) {
                // Single spike jump over flat ground
                for (int b = 0; b < 5; ++b) {
                    levelStr += fmt::format("1,1,2,{},3,{};", x + b * 30.f, y);
                }
                levelStr += fmt::format("1,8,2,{},3,{};", x + 60.f, y + 30.f);
                x += 150.f;
            } else if (pattern == 1) {
                // Elevated platform step-up
                levelStr += fmt::format("1,1,2,{},3,{};", x, y);
                levelStr += fmt::format("1,1,2,{},3,{};", x + 60.f, y + 30.f);
                levelStr += fmt::format("1,1,2,{},3,{};", x + 90.f, y + 30.f);
                levelStr += fmt::format("1,1,2,{},3,{};", x + 150.f, y + 60.f);
                levelStr += fmt::format("1,1,2,{},3,{};", x + 180.f, y + 60.f);
                x += 210.f;
            } else if (pattern == 2) {
                // Yellow jump orb gap
                levelStr += fmt::format("1,1,2,{},3,{};", x, y);
                levelStr += fmt::format("1,36,2,{},3,{};", x + 75.f, y + 45.f);
                levelStr += fmt::format("1,1,2,{},3,{};", x + 150.f, y + 30.f);
                levelStr += fmt::format("1,1,2,{},3,{};", x + 180.f, y + 30.f);
                x += 210.f;
            } else {
                // Jump pad launch onto high platform
                levelStr += fmt::format("1,1,2,{},3,{};", x, y);
                levelStr += fmt::format("1,35,2,{},3,{};", x, y + 18.f);
                levelStr += fmt::format("1,1,2,{},3,{};", x + 120.f, y + 90.f);
                levelStr += fmt::format("1,1,2,{},3,{};", x + 150.f, y + 90.f);
                x += 180.f;
            }
        }

        editor->createObjectsFromString(levelStr, true, true);
        FLAlertLayer::create("AutoBuilder", "Generated 25 layout segments!", "OK")->show();
    }
};
