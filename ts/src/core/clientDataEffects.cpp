#include "core/clientDataEffects.hpp"
#include "core/task_force_radio.hpp"
#include <algorithm>

extern float debugDisplayThing;
extern float debugDisplayThing2;

clientDataEffects::clientDataEffects() {

    compressor.setSampleRate(48000);
    compressor.setThresh(80);
    compressor.setRelease(300);
    compressor.setAttack(1);
    compressor.setRatio(0.1);
    compressor.initRuntime();

    //Same tuning, own envelope: the radio stream is compressed separately from direct speech
    radioCompressor.setSampleRate(48000);
    radioCompressor.setThresh(80);
    radioCompressor.setRelease(300);
    radioCompressor.setAttack(1);
    radioCompressor.setRatio(0.1);
    radioCompressor.initRuntime();

    resetRadioEffect();
}

clientDataEffects::~clientDataEffects() = default;

std::shared_ptr<Dsp::SimpleFilter<Dsp::Butterworth::LowPass<2>, MAX_CHANNELS>>
 clientDataEffects::getFilterObjectInterception(int objectCount, bool* created) {
    objectCount = std::clamp(objectCount, 0, 5);
    //Per instance: a function-static "last strength" cleared only the cache of the client that noticed the change first
    const auto strength = TFAR::config.get<float>(Setting::objectInterceptionStrength);
    if (strength != objectInterceptionFilterStrength.load()) {
        LockGuard_exclusive lock_exclusive(m_lock);
        if (strength != objectInterceptionFilterStrength.load()) {
            filtersObjectInterception.clear();
            objectInterceptionFilterStrength = strength;
        }
    }

    //strength goes up to 1800, so 2000 - count * strength can reach 0 or below: an unstable filter that outputs NaN forever
    const auto cutoff = std::max(2000.f - (objectCount * strength), 50.f);
    debugDisplayThing = cutoff;
    debugDisplayThing2 = static_cast<float>(objectCount);
    //#TODO not happy with that..
    return getOrCreate(filtersObjectInterception, static_cast<uint8_t>(objectCount), [cutoff, created](auto& filter) {
        filter.setup(2, 48000, cutoff);
        if (created) *created = true;
    });
}
