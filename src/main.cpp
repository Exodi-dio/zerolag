#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include "optimizer.hpp"

using namespace geode::prelude;

/**
 * ZeroLag hooks PlayLayer only. It never touches objects, collision data or triggers;
 * it just watches frame time and adjusts presentation-related engine settings.
 */
class $modify(ZLPlayLayer, PlayLayer) {
    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        zerolag::Optimizer::get().attach(this);
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        zerolag::Optimizer::get().tick(this);
    }

    void onExit() {
        zerolag::Optimizer::get().detach();
        PlayLayer::onExit();
    }
};

$on_mod(Loaded) {
    log::info("ZeroLag v0.1.0 loaded");

    auto markDirty = []() {
        zerolag::Optimizer::get().markSettingsDirty();
    };

    listenForSettingChanges<bool>("enabled", [markDirty](bool) { markDirty(); });
    listenForSettingChanges<bool>("adaptive", [markDirty](bool) { markDirty(); });
    listenForSettingChanges<int>("target-fps", [markDirty](int) { markDirty(); });
    listenForSettingChanges<int>("min-tier", [markDirty](int) { markDirty(); });
    listenForSettingChanges<int>("max-tier", [markDirty](int) { markDirty(); });
    listenForSettingChanges<int>("fixed-tier", [markDirty](int) { markDirty(); });
    listenForSettingChanges<bool>("hide-visuals", [markDirty](bool) { markDirty(); });
    listenForSettingChanges<bool>("show-hud", [markDirty](bool) { markDirty(); });
    listenForSettingChanges<bool>("diagnostics", [markDirty](bool) { markDirty(); });
}
