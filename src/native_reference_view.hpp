#pragma once
#include "sessions.hpp"
#include "reference_study.hpp"
#include "replay_input.hpp"
#include <functional>
// A temporary native scene for visual research only. It never records draft
// gameplay evidence, imports objects, or saves an online completion.
bool editoraiViewNativeReference(const std::shared_ptr<GenSession>& session,
    const editorai::reference::Document& document, double duration,
    std::vector<double> captureTimes, std::vector<editorai::replay::TimedInput> inputs,
    std::function<void(std::string,std::string)> done, std::string& error);
bool editoraiCancelNativeReference(const std::shared_ptr<GenSession>& session,
    std::function<void()> returned={});
void editoraiNativeReferenceTick();
bool editoraiNativeReferenceActive();
void editoraiNativeReferenceCommands(GJBaseGameLayer* layer,float dt);
void editoraiNativeReferenceEvent(GJBaseGameLayer* layer,GJGameEvent event,int playerID);
