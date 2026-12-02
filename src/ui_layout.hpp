#pragma once
#include <algorithm>
#include <cmath>
namespace editorai::layout {
struct Desktop { float scale, width, height; };
inline float advanceAnimation(float value,float target,float dt,float duration) {
    value=std::clamp(value,0.f,1.f);target=std::clamp(target,0.f,1.f);
    if(duration<=0.f) return target;
    float step=std::max(0.f,dt)/duration;
    if(value<target) return std::min(target,value+step);
    if(value>target) return std::max(target,value-step);
    return value;
}
inline Desktop desktop(float width, float height, int percent = 100) {
    width = std::max(1.f, width); height = std::max(1.f, height);
    float scale = std::clamp(height / 800.f, 1.f, 1.7f) *
        std::clamp(percent, 75, 150) / 100.f;
    float roomW = std::max(1.f, width - 32.f), roomH = std::max(1.f, height - 32.f);
    return {scale, std::min(roomW, std::max(width * .70f, 820.f * scale)),
                   std::min(roomH, std::max(height * .80f, 480.f * scale))};
}
}
