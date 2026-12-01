#include "optimizer.hpp"

#include <Geode/Geode.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace geode::prelude;

namespace zerolag {

namespace {

constexpr int kMaxTier = 3;

using Clock = std::chrono::steady_clock;

inline void setVisibleSafe(cocos2d::CCNode* node, bool visible) {
    if (node) {
        node->setVisible(visible);
    }
}

inline int particleLimitForTier(int original, int tier) {
    // 0 means "unlimited" in GD. Only ever lower the limit, never raise it.
    int cap = 0;
    switch (tier) {
        case 1: cap = 400; break;
        case 2: cap = 150; break;
        case 3: cap = 48; break;
        default: return original;
    }
    if (original <= 0) {
        return cap;
    }
    return std::min(original, cap);
}

} // namespace

Optimizer& Optimizer::get() {
    static Optimizer instance;
    return instance;
}

void Optimizer::attach(PlayLayer* layer) {
    if (!layer) {
        return;
    }

    detach();

    m_layer = layer;
    m_original = {};
    m_original.valid = true;
    m_original.lowDetail = layer->m_lowDetailMode;
    m_original.extraLdm = layer->m_extraLDM;
    m_original.disableCustomParticles = layer->m_disableCustomParticles;
    m_original.particleLimit = layer->m_particleSystemLimit;
    m_original.backgroundVisible = layer->m_background ? layer->m_background->isVisible() : true;
    m_original.middlegroundVisible = layer->m_middleground ? layer->m_middleground->isVisible() : true;
    m_original.groundLayer2Visible = layer->m_groundLayer2 ? layer->m_groundLayer2->isVisible() : true;
    m_original.shaderLayerVisible = layer->m_shaderLayer ? layer->m_shaderLayer->isVisible() : true;

    m_tier = -1;
    m_appliedTier = -1;
    m_emaMs = 16.7;
    m_overSeconds = 0.0;
    m_underSeconds = 0.0;
    m_hardSeconds = 0.0;
    m_haveLastFrame = false;
    m_settingsTimer = 0.0;
    m_hudTimer = 0.0;
    m_auditTimer = 0.0;
    m_settingsDirty = true;
    m_sampleTotal = 0;
    m_sampleVisible = 0;
    m_sampleNear = 0;

    readSettings();

    if (m_settings.showHud) {
        ensureHud();
    }
}

void Optimizer::detach() {
    if (m_layer) {
        restoreEngine();
    }
    removeHud();
    m_layer = nullptr;
    m_original = {};
    m_tier = -1;
    m_appliedTier = -1;
    m_haveLastFrame = false;
}

void Optimizer::markSettingsDirty() {
    m_settingsDirty = true;
}

void Optimizer::noteLoadLdm(bool lowDetail, bool extraLdm) {
    m_loadLdm = lowDetail;
    m_loadExtraLdm = extraLdm;
    log::info("load-time LDM: lowDetail={} extraLdm={}", lowDetail, extraLdm);
}

void Optimizer::readSettings() {
    const Settings previous = m_settings;

    auto* mod = Mod::get();
    m_settings.enabled = mod->getSettingValue<bool>("enabled");
    m_settings.adaptive = mod->getSettingValue<bool>("adaptive");
    m_settings.targetFps = mod->getSettingValue<int>("target-fps");
    m_settings.minTier = mod->getSettingValue<int>("min-tier");
    m_settings.maxTier = mod->getSettingValue<int>("max-tier");
    m_settings.fixedTier = mod->getSettingValue<int>("fixed-tier");
    m_settings.hideVisuals = mod->getSettingValue<bool>("hide-visuals");
    m_settings.loadLdm = mod->getSettingValue<bool>("load-ldm");
    m_settings.showHud = mod->getSettingValue<bool>("show-hud");
    m_settings.diagnostics = mod->getSettingValue<bool>("diagnostics");

    // target-fps has a minimum of 30 in mod.json, so 0 can only mean the integer
    // settings failed to load (seen on some Android builds). Fall back to sane
    // defaults instead of freezing the governor at tier 0.
    if (m_settings.targetFps <= 0) {
        log::warn("integer settings failed to load; using defaults");
        m_settings.targetFps = 60;
        m_settings.minTier = 0;
        m_settings.maxTier = 3;
        m_settings.fixedTier = 1;
    }

    m_settings.minTier = std::clamp(m_settings.minTier, 0, kMaxTier);
    m_settings.maxTier = std::clamp(m_settings.maxTier, m_settings.minTier, kMaxTier);
    m_settings.fixedTier = std::clamp(m_settings.fixedTier, 0, kMaxTier);
    m_settings.targetFps = std::clamp(m_settings.targetFps, 20, 480);

    m_settingsDirty = false;

    const bool changed = previous.enabled != m_settings.enabled
        || previous.adaptive != m_settings.adaptive
        || previous.targetFps != m_settings.targetFps
        || previous.minTier != m_settings.minTier
        || previous.maxTier != m_settings.maxTier
        || previous.fixedTier != m_settings.fixedTier
        || previous.hideVisuals != m_settings.hideVisuals
        || previous.loadLdm != m_settings.loadLdm
        || previous.showHud != m_settings.showHud
        || previous.diagnostics != m_settings.diagnostics;

    if (changed) {
        log::info("settings: enabled={} adaptive={} target={} min={} max={} fixed={} hide={} loadLdm={} hud={} diag={}",
            m_settings.enabled, m_settings.adaptive, m_settings.targetFps,
            m_settings.minTier, m_settings.maxTier, m_settings.fixedTier,
            m_settings.hideVisuals, m_settings.loadLdm, m_settings.showHud, m_settings.diagnostics);
        m_appliedTier = -1; // force a re-apply with the new configuration
        if (m_tier >= 0) {
            m_tier = std::clamp(m_tier, m_settings.minTier, m_settings.maxTier);
        }
    }
}

void Optimizer::tick(PlayLayer* layer) {
    if (!layer || !layer->m_level) {
        return;
    }
    m_layer = layer;

    auto now = Clock::now();
    double frameMs = m_emaMs;
    if (m_haveLastFrame) {
        frameMs = std::chrono::duration<double, std::milli>(now - m_lastFrame).count();
    }
    m_lastFrame = now;
    m_haveLastFrame = true;

    // Pauses, loading screens and debugger breaks produce huge gaps. Don't let them
    // poison the average.
    if (frameMs <= 0.0 || frameMs > 200.0) {
        frameMs = m_emaMs;
    }
    m_emaMs = m_emaMs * 0.90 + frameMs * 0.10;

    m_settingsTimer += frameMs;
    if (m_settingsDirty || m_settingsTimer >= 500.0) {
        m_settingsTimer = 0.0;
        readSettings();
    }

    if (m_settings.showHud) {
        ensureHud();
    } else {
        removeHud();
    }

    if (!m_settings.enabled) {
        if (m_appliedTier >= 0) {
            restoreEngine();
        }
        m_tier = -1;
        m_appliedTier = -1;
        updateHud(layer, -1);
        return;
    }

    int tier = 0;

    if (m_settings.adaptive) {
        const double budgetMs = 1000.0 / static_cast<double>(m_settings.targetFps);
        const double frameSeconds = frameMs / 1000.0;

        if (m_tier < 0) {
            // Start at the best allowed quality and degrade only if we need to.
            m_tier = m_settings.minTier;
        }

        if (m_emaMs > budgetMs * 1.12) {
            m_overSeconds += frameSeconds;
            m_underSeconds = 0.0;
        } else if (m_emaMs < budgetMs * 0.85) {
            m_underSeconds += frameSeconds;
            m_overSeconds = std::max(0.0, m_overSeconds - frameSeconds * 0.5);
        } else {
            m_overSeconds = std::max(0.0, m_overSeconds - frameSeconds * 0.5);
            m_underSeconds = 0.0;
        }

        if (m_overSeconds > 0.7 && m_tier < m_settings.maxTier) {
            ++m_tier;
            m_overSeconds = 0.0;
        } else if (m_underSeconds > 3.0 && m_tier > m_settings.minTier) {
            --m_tier;
            m_underSeconds = 0.0;
        }

        // Way over budget: do not wait for the slow path, drop straight to the
        // cheapest tier the user allows.
        if (m_emaMs > budgetMs * 1.6) {
            m_hardSeconds += frameSeconds;
        } else {
            m_hardSeconds = 0.0;
        }
        if (m_hardSeconds > 0.3 && m_tier < m_settings.maxTier) {
            m_tier = m_settings.maxTier;
            m_hardSeconds = 0.0;
            m_overSeconds = 0.0;
            log::info("hard drop to tier {}", m_tier);
        }

        tier = m_tier;
    } else {
        tier = m_settings.fixedTier;
        m_tier = tier;
    }

    tier = std::clamp(tier, 0, kMaxTier);

    if (tier != m_appliedTier) {
        log::info("tier {} -> {} (ema {:.1f} ms, budget {:.1f} ms)",
            m_appliedTier, tier, m_emaMs, 1000.0 / static_cast<double>(m_settings.targetFps));
        applyTier(layer, tier);
        m_appliedTier = tier;
    }

    m_hudTimer += frameMs;
    if (m_hudTimer >= 200.0) {
        m_hudTimer = 0.0;
        updateHud(layer, tier);
    }

    m_auditTimer += frameMs;
    if (m_auditTimer >= 2000.0) {
        m_auditTimer = 0.0;
        auditObjects(layer, tier);
    }
}

void Optimizer::applyTier(PlayLayer* layer, int tier) {
    if (!layer) {
        return;
    }

    layer->m_lowDetailMode = m_loadLdm || tier >= 2;
    layer->m_extraLDM = m_loadExtraLdm || tier >= 3;
    layer->m_disableCustomParticles = tier >= 2;
    layer->m_particleSystemLimit = particleLimitForTier(m_original.particleLimit, tier);

    const bool hideVisuals = m_settings.hideVisuals && tier >= 3;
    if (m_original.backgroundVisible) {
        setVisibleSafe(layer->m_background, !hideVisuals);
    }
    if (m_original.middlegroundVisible) {
        setVisibleSafe(layer->m_middleground, !hideVisuals);
    }
    if (m_original.groundLayer2Visible) {
        setVisibleSafe(layer->m_groundLayer2, !hideVisuals);
    }
    if (m_original.shaderLayerVisible) {
        setVisibleSafe(layer->m_shaderLayer, !hideVisuals);
    }

    log::debug("tier {}: ldm={} extraLdm={} particles={} customParticles={}",
        tier, layer->m_lowDetailMode, layer->m_extraLDM,
        layer->m_particleSystemLimit, layer->m_disableCustomParticles);
}

void Optimizer::restoreEngine() {
    if (!m_layer || !m_original.valid) {
        return;
    }

    auto* layer = m_layer;
    layer->m_lowDetailMode = m_original.lowDetail;
    layer->m_extraLDM = m_original.extraLdm;
    layer->m_disableCustomParticles = m_original.disableCustomParticles;
    layer->m_particleSystemLimit = m_original.particleLimit;

    setVisibleSafe(layer->m_background, m_original.backgroundVisible);
    setVisibleSafe(layer->m_middleground, m_original.middlegroundVisible);
    setVisibleSafe(layer->m_groundLayer2, m_original.groundLayer2Visible);
    setVisibleSafe(layer->m_shaderLayer, m_original.shaderLayerVisible);
}

void Optimizer::ensureHud() {
    if (m_hud || !m_layer) {
        return;
    }

    m_hud = cocos2d::CCLabelBMFont::create(" ", "bigFont.fnt");
    if (!m_hud) {
        return;
    }
    m_hud->setAnchorPoint({0.f, 1.f});
    m_hud->setScale(0.30f);
    m_hud->setOpacity(180);

    auto win = cocos2d::CCDirector::sharedDirector()->getWinSize();
    m_hud->setPosition({8.f, win.height - 8.f});
    m_hud->setID("zerolag-hud"_spr);
    m_layer->addChild(m_hud, 999);
}

void Optimizer::removeHud() {
    if (m_hud) {
        m_hud->removeFromParentAndCleanup(true);
        m_hud = nullptr;
    }
}

void Optimizer::updateHud(PlayLayer* layer, int tier) {
    if (!m_hud) {
        return;
    }

    const int total = layer->m_objects ? static_cast<int>(layer->m_objects->count()) : 0;
    char buffer[256];
    if (!m_settings.enabled) {
        std::snprintf(buffer, sizeof(buffer), "ZEROLAG  disabled  %4.0f fps", 1000.0 / m_emaMs);
    } else {
        std::snprintf(buffer, sizeof(buffer),
            "ZEROLAG %4.0f fps %5.1f ms  T%d/%d %s%s | obj %d vis %d/%d near %d p%d",
            1000.0 / m_emaMs, m_emaMs, tier, m_settings.maxTier,
            m_settings.adaptive ? "A" : "F", m_loadLdm ? " LDM" : "",
            total, m_sampleTotal, m_sampleVisible, m_sampleNear, layer->m_particleCount);
    }
    m_hud->setString(buffer);
}

void Optimizer::auditObjects(PlayLayer* layer, int tier) {
    if (!layer) {
        return;
    }

    const int total = layer->m_objects ? static_cast<int>(layer->m_objects->count()) : 0;
    const float cameraX = layer->m_player1 ? layer->m_player1->getPositionX() : 0.f;
    const float halfWidth = layer->m_halfCameraWidth > 1.f ? layer->m_halfCameraWidth : 320.f;

    m_sampleTotal = 0;
    m_sampleVisible = 0;
    m_sampleNear = 0;
    const int stride = std::max(1, total / 1000);

    for (int i = 0; i < total; i += stride) {
        auto* object = static_cast<GameObject*>(layer->m_objects->objectAtIndex(static_cast<unsigned int>(i)));
        if (!object) {
            continue;
        }
        ++m_sampleTotal;
        if (object->isVisible()) {
            ++m_sampleVisible;
        }
        if (std::abs(object->getPositionX() - cameraX) <= halfWidth + 480.f) {
            ++m_sampleNear;
        }
    }

    if (!m_settings.diagnostics) {
        return;
    }

    log::info(
        "fps={:.1f} ms={:.2f} tier={}/{} objects={} sampled={} visible={} near={} particles={} limit={}",
        1000.0 / m_emaMs, m_emaMs, tier, m_settings.maxTier, total,
        m_sampleTotal, m_sampleVisible, m_sampleNear,
        layer->m_particleCount, layer->m_particleSystemLimit);
}

} // namespace zerolag
