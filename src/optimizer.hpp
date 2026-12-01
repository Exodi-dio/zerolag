#pragma once

#include <chrono>

class PlayLayer;

namespace cocos2d {
class CCLabelBMFont;
class CCNode;
}

namespace zerolag {

struct Settings {
    bool enabled = true;
    bool adaptive = true;
    int targetFps = 60;
    int minTier = 0;
    int maxTier = 3;
    int fixedTier = 1;
    bool hideVisuals = true;
    bool loadLdm = true;
    bool showHud = true;
    bool diagnostics = false;
};

/**
 * Per-level state: the engine values we changed, so they can be restored exactly.
 */
struct OriginalEngineState {
    bool valid = false;
    bool lowDetail = false;
    bool extraLdm = false;
    bool disableCustomParticles = false;
    int particleLimit = 0;
    bool backgroundVisible = true;
    bool middlegroundVisible = true;
    bool groundLayer2Visible = true;
    bool shaderLayerVisible = true;
};

/**
 * Adaptive quality governor.
 *
 * Reads frame time once per rendered frame, picks a quality tier and applies it to the
 * running PlayLayer. It only touches presentation-related engine fields, never object
 * positions, collision data or trigger state, so runs stay deterministic.
 */
class Optimizer {
public:
    static Optimizer& get();

    void attach(PlayLayer* layer);
    void detach();
    void tick(PlayLayer* layer);
    void markSettingsDirty();

    // Low detail mode can only be applied while a level's objects are being created.
    // The PlayLayer hook tells the optimizer whether it forced LDM at load time, so
    // later tier changes never try to turn it back off.
    void noteLoadLdm(bool lowDetail, bool extraLdm);

private:
    Optimizer() = default;

    void readSettings();
    void applyTier(PlayLayer* layer, int tier);
    void restoreEngine();
    void updateHud(PlayLayer* layer, int tier);
    void auditObjects(PlayLayer* layer, int tier);
    void ensureHud();
    void removeHud();

    PlayLayer* m_layer = nullptr;
    OriginalEngineState m_original;
    Settings m_settings;

    int m_tier = -1;         // selected tier, -1 = not chosen yet
    int m_appliedTier = -1;  // tier currently applied to the engine

    bool m_loadLdm = false;
    bool m_loadExtraLdm = false;

    double m_emaMs = 16.7;
    double m_overSeconds = 0.0;
    double m_underSeconds = 0.0;
    double m_hardSeconds = 0.0;
    bool m_haveLastFrame = false;
    std::chrono::steady_clock::time_point m_lastFrame;

    double m_settingsTimer = 0.0;
    double m_hudTimer = 0.0;
    double m_auditTimer = 0.0;
    bool m_settingsDirty = true;

    int m_sampleTotal = 0;
    int m_sampleVisible = 0;
    int m_sampleNear = 0;

    cocos2d::CCLabelBMFont* m_hud = nullptr;
};

} // namespace zerolag
