#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace editorai::compat {
// Local equivalents for helpers missing callable bindings on Apple platforms. Keep these
// independent of SDK objects so their state transitions can be host-tested.
template<class Object> void refreshBounds(Object* object) {
    object->m_isObjectRectDirty = true;
    object->m_isOrientedBoxDirty = true;
    object->m_shouldUseOuterOb = false;
    int type = static_cast<int>(object->m_objectType);
    if (type == 7 || ((type == 0 || type == 21 || type == 25) && !object->m_isNoTouch)) return;
    if (static_cast<int>(object->getRotation()) % 90 == 0 || object->m_objectRadius > 0) return;
    object->m_shouldUseOuterOb = true;
    object->updateOrientedBox();
    object->getObjectRect();
}
template<class Object> void setZLayer(Object* object, int value) {
    // Matches the upstream inline setter. Native section insertion performs
    // batch placement after all authoring properties have been assigned.
    if (!object->m_zFixedZLayer) object->m_zLayer = static_cast<decltype(object->m_zLayer)>(value);
}
template<class Effect> int targetColor(Effect* object) {
    switch (object->m_objectID) {
        case 29: return 1000; case 30: return 1001; case 105: return 1004;
        case 744: return 1003; case 900: return 1009; case 915: return 1002;
        default: return object->m_targetColor;
    }
}
template<class Level> void levelAltered(Level* level) {
    level->m_isVerifiedRaw = false; level->m_hasBeenModified = true; level->m_isVerified = false;
    level->m_firstCoinVerified = 0; level->m_secondCoinVerified = 0; level->m_thirdCoinVerified = 0;
    level->m_capacityString.clear(); level->m_bestTime = 0; level->m_bestPoints = 0;
    level->m_savedTime = false; level->m_savedPoints = false;
    level->m_platformerSave.clear(); level->m_platformerSaveReplay.clear();
    level->m_platformerSaveLevelVersion = 0; level->m_platformerSaveFormatVersion = 0;
    if (level->m_levelType == decltype(level->m_levelType)::Editor) {
        level->m_normalPercent = 0; level->m_practicePercent = 0;
        level->m_orbCompletion = 0; level->m_newNormalPercent2 = 0;
        level->m_clicks = 0; level->m_attemptTime = 0;
        level->m_personalBests.clear(); level->m_chk = 0;
    }
    if (level->m_isUploaded) { level->m_isUploaded = false; ++level->m_levelVersion; }
}
// Static-reference preview only; native runtime colors still belong to GD.
inline std::array<unsigned char,3> transformColor(std::array<unsigned char,3> rgb,
    float hue, float saturation, float value, bool absoluteS, bool absoluteV) {
    float r=rgb[0]/255.f,g=rgb[1]/255.f,b=rgb[2]/255.f;
    float hi=std::max({r,g,b}),lo=std::min({r,g,b}),delta=hi-lo,h=0;
    if(delta>0) {
        if(hi==r)h=60*std::fmod((g-b)/delta,6.f);
        else if(hi==g)h=60*((b-r)/delta+2);
        else h=60*((r-g)/delta+4);
    }
    h=std::fmod(h+hue,360.f);if(h<0)h+=360;
    float s=hi==0?0:delta/hi;
    s=std::clamp(absoluteS?s+saturation:s*saturation,0.f,1.f);
    float v=std::clamp(absoluteV?hi+value:hi*value,0.f,1.f);
    float c=v*s,x=c*(1-std::abs(std::fmod(h/60,2.f)-1)),m=v-c;
    std::array<float,3> out;
    if(h<60)out={c,x,0};else if(h<120)out={x,c,0};else if(h<180)out={0,c,x};
    else if(h<240)out={0,x,c};else if(h<300)out={x,0,c};else out={c,0,x};
    return {static_cast<unsigned char>(std::clamp(std::lround((out[0]+m)*255),0l,255l)),
        static_cast<unsigned char>(std::clamp(std::lround((out[1]+m)*255),0l,255l)),
        static_cast<unsigned char>(std::clamp(std::lround((out[2]+m)*255),0l,255l))};
}
}
