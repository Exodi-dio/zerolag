#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include "optimizer.hpp"

using namespace geode::prelude;

namespace {

// Levels at or above this object count get low detail mode forced while they are
// being built. GD resolves LDM during object creation, so this is the only point
// where it can actually reduce work; toggling it mid-level does nothing.
constexpr int kLoadLdmObjectThreshold = 25000;

int readTierSetting(char const* key, int fallback) {
    int value = Mod::get()->getSettingValue<int>(key);
    return value > 0 ? value : fallback;
}

} // namespace

/**
 * ZeroLag hooks PlayLayer only. It never touches objects, collision data or triggers;
 * it just watches frame time and adjusts presentation-related engine settings.
 */
class $modify(ZLPlayLayer, PlayLayer) {
    void processCreateObjectsFromSetup() {
        applyLoadTimeQuality();
        PlayLayer::processCreateObjectsFromSetup();
    }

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

    void applyLoadTimeQuality() {
        auto* mod = Mod::get();

        if (!mod->getSettingValue<bool>("enabled") || !mod->getSettingValue<bool>("load-ldm")) {
            zerolag::Optimizer::get().noteLoadLdm(false, false);
            return;
        }

        // Respect whatever quality ceiling the user configured: if they never let the
        // governor reach tier 2, do not silently strip detail at load either.
        const bool adaptive = mod->getSettingValue<bool>("adaptive");
        const int ceiling = adaptive
            ? readTierSetting("max-tier", 3)
            : readTierSetting("fixed-tier", 1);

        if (ceiling < 2) {
            zerolag::Optimizer::get().noteLoadLdm(false, false);
            return;
        }

        const int objects = m_level ? static_cast<int>(m_level->m_objectCount) : 0;
        if (objects < kLoadLdmObjectThreshold) {
            zerolag::Optimizer::get().noteLoadLdm(false, false);
            return;
        }

        const bool extra = ceiling >= 3;
        m_lowDetailMode = true;
        m_extraLDM = extra;
        zerolag::Optimizer::get().noteLoadLdm(true, extra);

        log::info("heavy level ({} objects): forcing LDM{} at load",
            objects, extra ? " + extra LDM" : "");
    }
};

$on_mod(Loaded) {
    log::info("ZeroLag v0.1.2 loaded");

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
    listenForSettingChanges<bool>("load-ldm", [markDirty](bool) { markDirty(); });
    listenForSettingChanges<bool>("show-hud", [markDirty](bool) { markDirty(); });
    listenForSettingChanges<bool>("diagnostics", [markDirty](bool) { markDirty(); });
}
