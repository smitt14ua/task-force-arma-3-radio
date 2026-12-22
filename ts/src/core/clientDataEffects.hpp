#pragma once
#include "core/common.hpp"
#include "audio/audioConstants.hpp" //MAX_CHANNELS
#include <atomic>
#include <cmath>
#include <map>
#include "audio/RadioEffect.hpp"
#include "containers/SampleBuffer.hpp"
#include "audio/Clunk.hpp"
#include "simpleSource/SimpleComp.h"
#include <memory>
#include "profiling/locks.hpp"

class clientDataEffects {
public:
    clientDataEffects();
    ~clientDataEffects();


    //The getters return shared_ptrs: the audio thread keeps using an object while another thread
    //(resetVoices, resetRadioEffect, remove*) erases it from the map; it is freed when the last user drops it.
    std::shared_ptr<Dsp::SimpleFilter<Dsp::Butterworth::BandPass<2>, MAX_CHANNELS>> getSpeakerPhone(const std::string& key) {
        return getOrCreate(filtersPhone, key, [](auto& filter) { filter.setup(2, 48000, 1850, 1550); });
    }

    std::shared_ptr<Dsp::SimpleFilter<Dsp::Butterworth::BandPass<1>, MAX_CHANNELS>> getSpeakerFilter(const std::string& key) {
        return getOrCreate(filtersSpeakers, key, [](auto& filter) { filter.setup(1, 48000, 2000, 1000); });
    }

    void removeSpeakerFilter(const std::string& key) {
        LockGuard_exclusive lock_shared(m_lock);
        filtersSpeakers.erase(key);
    }

    //The effect/clunk getters also drop state left over from the previous transmission (see EffectStateResetTracker),
    //so call them on the thread that processes the returned object.
    std::shared_ptr<PersonalRadioEffect> getSwRadioEffect(const std::string& key) {
        return withFreshState(getOrCreate(swEffects, key));
    }

    std::shared_ptr<LongRangeRadioEffect> getLrRadioEffect(const std::string& key) {
        return withFreshState(getOrCreate(lrEffects, key));
    }

    std::shared_ptr<AirborneRadioEffect> getAirborneRadioEffect(const std::string& key) {
        return withFreshState(getOrCreate(airborneEffects, key));
    }


    std::shared_ptr<UnderWaterRadioEffect> getUnderwaterRadioEffect(const std::string& key) {
        return withFreshState(getOrCreate(ddEffects, key));
    }

    std::shared_ptr<Clunk> getClunk(const std::string& key) {
        return withFreshState(getOrCreate(clunks, key));
    }

    //Called when the client starts talking or transmitting (any thread). The objects reset lazily on their audio thread.
    void requestStateReset() {
        stateGeneration.fetch_add(1, std::memory_order_relaxed);
    }

    void removeClunk(const std::string& key) {
        LockGuard_exclusive lock(m_lock);
        clunks.erase(key);
    }

    std::shared_ptr<Dsp::SimpleFilter<Dsp::Butterworth::LowPass<4>, MAX_CHANNELS>> getFilterCantSpeak(const std::string& key) {
        return getOrCreate(filtersCantSpeak, key, [](auto& filter) { filter.setup(4, 48000, 100); });
    }

    void removeFilterCantSpeak(const std::string& key) {
        LockGuard_exclusive lock(m_lock);
        filtersCantSpeak.erase(key);
    }

    std::shared_ptr<Dsp::SimpleFilter<Dsp::Butterworth::LowPass<2>, MAX_CHANNELS>> getFilterVehicle(const std::string& key, float vehicleVolumeLoss) {
        //One filter per key and loss, at the granularity of the old key + std::to_string(loss) (6 decimals),
        //without building a string per buffer
        const auto lossKey = static_cast<int32_t>(std::lround(vehicleVolumeLoss * 1000000.f));
        {
            LockGuard_shared lock_shared(m_lock);
            if (const auto byKey = filtersVehicle.find(key); byKey != filtersVehicle.end())
                if (const auto found = byKey->second.find(lossKey); found != byKey->second.end())
                    return found->second;
        }
        LockGuard_exclusive lock_exclusive(m_lock);
        auto [it, inserted] = filtersVehicle[key].try_emplace(lossKey);
        if (inserted) {
            it->second = std::make_shared<Dsp::SimpleFilter<Dsp::Butterworth::LowPass<2>, MAX_CHANNELS>>();
            it->second->setup(2, 48000, 20000 * (1.0 - vehicleVolumeLoss) / 4.0);
        }
        return it->second;
    }

    //Removes the filters of key for every loss (the old string key + loss never matched here, so they leaked)
    void removeFilterVehicle(const std::string& key) {
        LockGuard_exclusive lock(m_lock);
        filtersVehicle.erase(key);
    }

    std::map<uint8_t, std::shared_ptr<Dsp::SimpleFilter<Dsp::Butterworth::LowPass<2>, MAX_CHANNELS>>> filtersObjectInterception;

    //created (optional) is set to true when a new filter was made (which has no history yet)
    std::shared_ptr<Dsp::SimpleFilter<Dsp::Butterworth::LowPass<2>, MAX_CHANNELS>> getFilterObjectInterception(int objectCount, bool* created = nullptr);


    chunkware_simple::SimpleComp compressor;
    chunkware_simple::SimpleComp radioCompressor;
    void resetRadioEffect() {
        LockGuard_exclusive lock(m_lock);
        swEffects.clear();
        lrEffects.clear();
        ddEffects.clear();
        filtersSpeakers.clear();
        filtersPhone.clear();
    }

    void resetVoices() {
        LockGuard_exclusive lock(m_lock);
        //clunks.clear();
        filtersCantSpeak.clear();
        filtersVehicle.clear();
    }
private:
    ReadWriteLock m_lock{"clientDataEffects"};
    std::atomic<uint32_t> stateGeneration{ 0 };
    //objectInterceptionStrength the cached object interception filters were built with (per client, the setting can change)
    std::atomic<float> objectInterceptionFilterStrength{ -1.f };

    template<typename T>
    std::shared_ptr<T> withFreshState(std::shared_ptr<T> effect) {
        effect->resetStateIfNewTransmission(stateGeneration.load(std::memory_order_relaxed));
        return effect;
    }

    //Returns the entry for key, creating (and initializing) it if missing.
    //try_emplace under the exclusive lock: a concurrent creator never replaces an object that is already handed out.
    template<typename Map>
    typename Map::mapped_type getOrCreate(Map& map, const typename Map::key_type& key) {
        return getOrCreate(map, key, [](auto&) {});
    }

    template<typename Map, typename Init>
    typename Map::mapped_type getOrCreate(Map& map, const typename Map::key_type& key, Init&& init) {
        {
            LockGuard_shared lock_shared(m_lock);
            if (const auto found = map.find(key); found != map.end())
                return found->second;
        }
        LockGuard_exclusive lock_exclusive(m_lock);
        auto [it, inserted] = map.try_emplace(key);
        if (inserted) {
            it->second = std::make_shared<typename Map::mapped_type::element_type>();
            init(*it->second);
        }
        return it->second;
    }

    //Filters and Effects
    template<typename T>
    using effectMap = std::map<std::string, std::shared_ptr<T>, std::less<>>;

    effectMap<PersonalRadioEffect> swEffects;
    effectMap<LongRangeRadioEffect> lrEffects;
    effectMap<AirborneRadioEffect> airborneEffects;
    effectMap<UnderWaterRadioEffect> ddEffects;
    effectMap<Clunk> clunks;

    effectMap<Dsp::SimpleFilter<Dsp::Butterworth::LowPass<4>, MAX_CHANNELS>> filtersCantSpeak;
    //key -> (vehicle volume loss * 1e6 -> filter)
    std::map<std::string, std::map<int32_t, std::shared_ptr<Dsp::SimpleFilter<Dsp::Butterworth::LowPass<2>, MAX_CHANNELS>>>, std::less<>> filtersVehicle;
    effectMap<Dsp::SimpleFilter<Dsp::Butterworth::BandPass<1>, MAX_CHANNELS>> filtersSpeakers;
    effectMap<Dsp::SimpleFilter<Dsp::Butterworth::BandPass<2>, MAX_CHANNELS>> filtersPhone;
};
