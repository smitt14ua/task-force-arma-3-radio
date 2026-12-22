#include "audio/ild.hpp"
#include "audio/audioMath.hpp" //volumeAttenuation for the distance curves
#include "core/task_force_radio.hpp" //voiceCone setting
#include "profiling/ProfilerTracy.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <mutex>

//static_assert(static_cast<AngleRadians>(190.0_deg) > 3.f, "");
void applyILD(SampleBuffer& samples, Direction3D direction, AngleRadians viewAngle) {
    auto sampleCount = samples.getSampleCount();
    auto channels = samples.getChannels();
    if (samples.getChannels() == 2) {
        AngleRadians dir = direction.toPolarAngle() + viewAngle;
        float gainFrontLeft = AngleDegrees(-21.5f).toRadians() * dir.cosine() + 0.625f;
        float gainFrontRight = AngleDegrees(21.5f).toRadians() * dir.cosine() + 0.625f;
        //Use https://msdn.microsoft.com/en-us/library/windows/desktop/ee415798(v=vs.85).aspx for more than 2 channels

        samples.applyStereoGain(gainFrontLeft, gainFrontRight);
    }
}
#define _SPEAKER_POSITIONS_
#include <X3daudio.h>
#pragma comment(lib, "x3daudio.lib")
X3DAUDIO_HANDLE x3d_handle;
std::once_flag x3d_initialized; //capture and playback threads can get here at the same time

void applyILD(SampleBuffer& samples, Position3D myPosition, Direction3D myViewDirection, Position3D emitterPosition, Direction3D emitterViewDirection, bool shouldPlayerHear, int emitterVoiceVolume) {
    ProfileFunction;
    std::call_once(x3d_initialized, [] {
        X3DAudioInitialize(
            SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT,
            X3DAUDIO_SPEED_OF_SOUND,
            x3d_handle
        );
    });
    auto channels = samples.getChannels();


    //#X3DAudio cache if position didn't change.
    //#X3DAudio make player local effect so X3DAudio objects are local to every player.
    //#X3DAudio fix up vector problem
    X3DAUDIO_LISTENER listener{};


   
    std::tie(listener.OrientFront.x, listener.OrientFront.y, listener.OrientFront.z) = myViewDirection.get();
    //listener.OrientFront.z = std::clamp(listener.OrientFront.z, -0.65f, 1.f);
    //listener.OrientFront.x = listener.OrientFront.x;//East and West are mixed up
    //listener.OrientFront.y = listener.OrientFront.y;//North and South are mixed up   
    //listener.OrientFront.z = 0;


    /*
onEachFrame {

drawLine3D [ASLToAGL eyePos player2, ASLToAGL (eyePos player2) vectorAdd ((getCameraViewDirection player2) vectorMultiply 20), [1,0,1,1]];

rightVec = (getCameraViewDirection player2) vectorCrossProduct [0,0,1];
drawLine3D [ASLToAGL eyePos player2, ASLToAGL (eyePos player2) vectorAdd (rightVec vectorMultiply 20), [1,0,1,1]];

upVec = rightVec vectorCrossProduct (getCameraViewDirection player2);
drawLine3D [ASLToAGL eyePos player2, ASLToAGL (eyePos player2) vectorAdd (upVec vectorMultiply 20), [1,0,1,1]];
}
     */

    auto myRightVector = myViewDirection.crossProduct({ 0,0,1 });
    auto myUpVector = myRightVector.crossProduct(myViewDirection);
    //Looking straight up/down the view is parallel to z and the up vector degenerates to 0 (X3DAudio then yields NaN).
    //Any horizontal vector is orthogonal to a vertical view, so use north. Normal views are unchanged.
    constexpr float degenerateLengthSqr = 1e-8f;
    if (!(myUpVector.lengthSqr() > degenerateLengthSqr))
        myUpVector = Vector3D(0.f, 1.f, 0.f);

    //listener.OrientFront = { 0,-1,0 };



    std::tie(listener.OrientTop.x, listener.OrientTop.y, listener.OrientTop.z) = myUpVector.get();// Direction3D(0/*-std::get<0>(myViewDirection.get())*/, -std::get<2>(myViewDirection.get()), std::get<1>(myViewDirection.get())).get();
    
    //std::tie(listener.OrientTop.x, listener.OrientTop.y, listener.OrientTop.z) = Direction3D(-std::get<0>(myViewDirection.get()), -std::get<1>(myViewDirection.get()), 1.f).get();

    
    
    //listener.OrientTop = { 0,0,1 };
    std::tie(listener.Position.x, listener.Position.y, listener.Position.z) = emitterPosition.get();
    listener.pCone = nullptr;

    X3DAUDIO_EMITTER emitter{};
    X3DAUDIO_CONE emitterCone{};

    emitterCone.InnerAngle = DegToRad(90);
    emitterCone.OuterAngle = DegToRad(135); //https://www.researchgate.net/figure/Directivity-diagrams-Top-row-Azimuth-directivity-diagrams-for-EE-mouth-clicks-at-40cm_fig3_319413904
    emitterCone.InnerVolume = 1.8f;
    emitterCone.OuterVolume = 1.f;

    if (TFAR::config.get<bool>(Setting::voiceCone))
        emitter.pCone = &emitterCone;


    std::tie(emitter.Position.x, emitter.Position.y, emitter.Position.z) = myPosition.get();
    std::tie(emitter.OrientFront.x, emitter.OrientFront.y, emitter.OrientFront.z) = emitterViewDirection.normalized().get();
    emitter.OrientFront.y *= -1.f;
    emitter.OrientFront.x *= -1.f;

    auto emitterRightVector = emitterViewDirection.normalized().crossProduct({ 0,0,1 });
    auto emitterUpVector = emitterRightVector.crossProduct(emitterViewDirection.normalized());
    if (!(emitterUpVector.lengthSqr() > degenerateLengthSqr)) //see listener
        emitterUpVector = Vector3D(0.f, 1.f, 0.f);
    //emitter.OrientFront = { 0,1,0 };
    std::tie(emitter.OrientTop.x, emitter.OrientTop.y, emitter.OrientTop.z) = emitterUpVector.get();
    emitter.ChannelCount = 1;
    //The curve distances are relative to this: 0 (voice volume 0) divides by zero
    emitter.CurveDistanceScaler = static_cast<float>(std::max(emitterVoiceVolume, 1));
    emitter.ChannelRadius = 1.f;

    //The curve only depends on these two, cache it instead of 23 powf per call (per audio thread, few distinct volumes)
    using DistanceCurve = std::array<X3DAUDIO_DISTANCE_CURVE_POINT, 25>;
    static thread_local std::map<std::pair<bool, int>, DistanceCurve> curveCache;
    auto cachedCurve = curveCache.find({ shouldPlayerHear, emitterVoiceVolume });
    if (cachedCurve == curveCache.end()) {
        if (curveCache.size() > 64) curveCache.clear(); //bound it, the voice volume comes from other clients
        const float volumePerMeter = emitterVoiceVolume / 20.f;
        const DistanceCurve distanceCurves{
            X3DAUDIO_DISTANCE_CURVE_POINT{0.f, 1.f},
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.05, volumeAttenuation(volumePerMeter, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.10, volumeAttenuation(volumePerMeter*2, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.15, volumeAttenuation(volumePerMeter*3, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.20, volumeAttenuation(volumePerMeter*4, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.25, volumeAttenuation(volumePerMeter*5, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.30, volumeAttenuation(volumePerMeter*6, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.35, volumeAttenuation(volumePerMeter*7, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.40, volumeAttenuation(volumePerMeter*8, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.45, volumeAttenuation(volumePerMeter*9, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.50, volumeAttenuation(volumePerMeter*10, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.55, volumeAttenuation(volumePerMeter*11, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.60, volumeAttenuation(volumePerMeter*12, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.65, volumeAttenuation(volumePerMeter*13, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.70, volumeAttenuation(volumePerMeter*14, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.75, volumeAttenuation(volumePerMeter*15, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.80, volumeAttenuation(volumePerMeter*16, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.85, volumeAttenuation(volumePerMeter*17, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.90, volumeAttenuation(volumePerMeter*18, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 0.95, volumeAttenuation(volumePerMeter*19, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 1.05, volumeAttenuation(volumePerMeter*20, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 1.10, volumeAttenuation(volumePerMeter*24, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 1.15, volumeAttenuation(volumePerMeter*28, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 1.20, volumeAttenuation(volumePerMeter*32, shouldPlayerHear, emitterVoiceVolume) },
            X3DAUDIO_DISTANCE_CURVE_POINT{ 1.25, 0.0 }
        };
        cachedCurve = curveCache.emplace(std::make_pair(shouldPlayerHear, emitterVoiceVolume), distanceCurves).first;
    }
    X3DAUDIO_DISTANCE_CURVE dCurve;
    dCurve.pPoints = cachedCurve->second.data();
    dCurve.PointCount = static_cast<UINT32>(cachedCurve->second.size());
    emitter.pVolumeCurve = &dCurve;


    X3DAUDIO_DSP_SETTINGS output{ 0 };

    //The handle was initialized for front left + right
    if (channels != 2) return;
    output.SrcChannelCount = 1;
    output.DstChannelCount = channels;
    std::array<float, 2> volumeMatrix{};//#X3DAudio minimum 2 channels
    output.pMatrixCoefficients = volumeMatrix.data();

    X3DAudioCalculate(
        x3d_handle,
        &listener,
        &emitter,
        X3DAUDIO_CALCULATE_MATRIX,
        &output
    );

    float gainFrontLeft = volumeMatrix[0];
    float gainFrontRight = volumeMatrix[1];
    //Last line of defence (e.g. zero view direction): never let NaN reach the samples, fall back to plain distance attenuation
    if (!std::isfinite(gainFrontLeft) || !std::isfinite(gainFrontRight)) {
        gainFrontLeft = gainFrontRight = volumeAttenuation(myPosition.distanceTo(emitterPosition), shouldPlayerHear, emitterVoiceVolume);
    }


    samples.applyStereoGain(gainFrontLeft, gainFrontRight);
}
