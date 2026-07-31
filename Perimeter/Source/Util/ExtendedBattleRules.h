#pragma once

#include <algorithm>
#include <cstddef>
#include <limits>
#include <string>

namespace extended_battle {

constexpr int kUiPlayersPerPage = 4;
constexpr int kCertifiedMinPlayers = 1;
constexpr int kCertifiedMaxPlayers = 20;
constexpr int kStandardEconomyPercent = 100;
constexpr int kEliteProfileCode = 130;
constexpr int kNightmareProfileCode = 160;
constexpr int kUnitCapacityMin = 100;
constexpr int kUnitCapacityMax = 5000;
constexpr int kUnitCapacityDefault = 300;
constexpr int kFrameProductionSlots = 5;

enum class AiTier { Standard, Elite, Nightmare };
enum class MapPressure { Relaxed = 0, Standard = 1, Tactical = 2, Harsh = 3 };
enum class SurvivalPressure { Story = 0, Easy = 1, Normal = 2, Hard = 3, Nightmare = 4 };

struct RuntimeSettings {
    int unitCapacity = kUnitCapacityDefault;
    int buildMasters = 2;
    int terrainMasters = 3;
    int mapPressure = static_cast<int>(MapPressure::Standard);
    int survivalPressure = static_cast<int>(SurvivalPressure::Normal);
};

inline RuntimeSettings& runtimeSettings() noexcept {
    static RuntimeSettings settings;
    return settings;
}

constexpr int clampInt(int value, int low, int high) noexcept {
    return value < low ? low : (value > high ? high : value);
}

inline void setUnitCapacity(int value) noexcept {
    runtimeSettings().unitCapacity = clampInt(value, kUnitCapacityMin, kUnitCapacityMax);
}

inline int unitCapacity() noexcept {
    return clampInt(runtimeSettings().unitCapacity, kUnitCapacityMin, kUnitCapacityMax);
}

inline void setStartAllocation(int builders, int terrainMasters) noexcept {
    builders = clampInt(builders, 0, kFrameProductionSlots);
    terrainMasters = clampInt(terrainMasters, 0, kFrameProductionSlots);
    // A Frame exposes five support slots. Preserve the user's Build Master
    // preference and normalize Terrain Masters to the remaining slots.
    if (builders + terrainMasters != kFrameProductionSlots) {
        terrainMasters = kFrameProductionSlots - builders;
    }
    runtimeSettings().buildMasters = builders;
    runtimeSettings().terrainMasters = terrainMasters;
}

inline int startBuildMasters() noexcept {
    return clampInt(runtimeSettings().buildMasters, 0, kFrameProductionSlots);
}

inline int startTerrainMasters() noexcept {
    return kFrameProductionSlots - startBuildMasters();
}

inline void setMapPressure(int value) noexcept {
    runtimeSettings().mapPressure = clampInt(value, 0, 3);
}

inline void setSurvivalPressure(int value) noexcept {
    runtimeSettings().survivalPressure = clampInt(value, 0, 4);
}

constexpr bool isCertifiedPlayerCount(int playerCount) noexcept {
    return kCertifiedMinPlayers <= playerCount && playerCount <= kCertifiedMaxPlayers;
}

constexpr int pageSlotIndex(int page, int uiSlot) noexcept {
    if (page < 0 || uiSlot < 0 || uiSlot >= kUiPlayersPerPage) return -1;
    if (page > (std::numeric_limits<int>::max() - uiSlot) / kUiPlayersPerPage) return -1;
    return page * kUiPlayersPerPage + uiSlot;
}

constexpr bool isScenarioSlotValid(int index, int scenarioPlayerCount, std::size_t playerDataSize) noexcept {
    return index >= 0 && scenarioPlayerCount >= 0 && index < scenarioPlayerCount
        && static_cast<std::size_t>(index) < playerDataSize;
}

inline bool isEnterpriseWorld(const std::string& worldName) noexcept {
    return worldName.rfind("EB7_", 0) == 0;
}

inline bool isEnterpriseSurvivalWorld(const std::string& worldName) noexcept {
    return worldName == "EB7_SURVIVAL_BASTION";
}

constexpr bool isAiProfileCode(int value) noexcept {
    return value == kEliteProfileCode || value == kNightmareProfileCode;
}

constexpr AiTier aiTierFromProfileCode(int value) noexcept {
    if (value == kNightmareProfileCode) return AiTier::Nightmare;
    if (value == kEliteProfileCode) return AiTier::Elite;
    return AiTier::Standard;
}

constexpr int economyHandicapPercent(bool aiPlayer, int storedValue) noexcept {
    return aiPlayer && isAiProfileCode(storedValue) ? kStandardEconomyPercent : storedValue;
}

inline int requiredBuilders(int profileCode) noexcept {
    int base = 2;
    switch (aiTierFromProfileCode(profileCode)) {
        case AiTier::Nightmare: base = 5; break;
        case AiTier::Elite: base = 4; break;
        case AiTier::Standard: base = 2; break;
    }
    if (runtimeSettings().mapPressure >= static_cast<int>(MapPressure::Harsh)) ++base;
    return clampInt(base, 1, 6);
}

inline int constructionParallelism(int profileCode) noexcept {
    int value = 3;
    switch (aiTierFromProfileCode(profileCode)) {
        case AiTier::Nightmare: value = 10; break;
        case AiTier::Elite: value = 7; break;
        case AiTier::Standard: value = 3; break;
    }
    value += std::max(0, runtimeSettings().mapPressure - 1);
    return value;
}

inline int constructionPauseDuration(int baseMilliseconds, int profileCode) noexcept {
    if (baseMilliseconds <= 1) return 1;
    int divisor = 1;
    switch (aiTierFromProfileCode(profileCode)) {
        case AiTier::Nightmare: divisor = 4; break;
        case AiTier::Elite: divisor = 2; break;
        case AiTier::Standard: divisor = 1; break;
    }
    const int pressure = clampInt(runtimeSettings().mapPressure, 0, 3);
    const int pressurePercent[4] = {130, 100, 82, 68};
    const long long scaled = static_cast<long long>(baseMilliseconds) * pressurePercent[pressure];
    return std::max(1, static_cast<int>(scaled / (100 * divisor)));
}

inline int enemyRefinementPasses(int profileCode) noexcept {
    int passes = aiTierFromProfileCode(profileCode) == AiTier::Nightmare ? 9
        : (aiTierFromProfileCode(profileCode) == AiTier::Elite ? 5 : 1);
    passes += clampInt(runtimeSettings().mapPressure, 0, 3);
    return passes;
}

inline float survivalDensityFactor() noexcept {
    static const float factors[5] = {0.28f, 0.45f, 0.70f, 1.0f, 1.35f};
    return factors[clampInt(runtimeSettings().survivalPressure, 0, 4)];
}

inline int survivalGraceSeconds() noexcept {
    static const int seconds[5] = {360, 270, 190, 120, 75};
    return seconds[clampInt(runtimeSettings().survivalPressure, 0, 4)];
}

inline float survivalSleepMultiplier() noexcept {
    static const float factors[5] = {2.8f, 2.1f, 1.5f, 1.0f, 0.72f};
    return factors[clampInt(runtimeSettings().survivalPressure, 0, 4)];
}

// Battle slot combo: Closed, Easy, Normal, Hard, Elite, Nightmare.
constexpr int difficultyFromAiSlotPosition(int position) noexcept {
    switch (position) {
        case 1: return 0;
        case 2: return 1;
        case 3:
        case 4:
        case 5: return 2;
        default: return 2;
    }
}

constexpr int profileCodeFromAiSlotPosition(int position) noexcept {
    if (position == 5) return kNightmareProfileCode;
    if (position == 4) return kEliteProfileCode;
    return kStandardEconomyPercent;
}

constexpr int aiSlotPositionFromDifficultyAndProfile(int difficulty, int profileCode) noexcept {
    if (profileCode == kNightmareProfileCode) return 5;
    if (profileCode == kEliteProfileCode) return 4;
    if (difficulty <= 0) return 1;
    if (difficulty == 1) return 2;
    return 3;
}

constexpr int economyHandicapFromComboPosition(int position) noexcept {
    switch (position) {
        case 1: return 70;
        case 2: return 50;
        case 3: return 30;
        default: return kStandardEconomyPercent;
    }
}

constexpr int economyComboPositionFromHandicap(int handicapPercent) noexcept {
    switch (handicapPercent) {
        case 70: return 1;
        case 50: return 2;
        case 30: return 3;
        default: return 0;
    }
}

} // namespace extended_battle
