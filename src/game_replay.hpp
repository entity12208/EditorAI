#pragma once
#include "sessions.hpp"
#include <functional>
struct EditorAIReplayInput { float time; int player, button; bool down; };
bool editoraiRunGameReplay(const std::shared_ptr<GenSession>& session,
    std::vector<EditorAIReplayInput> inputs, float duration,
    std::function<void(std::string)> done, std::string& err,
    bool authoringTool=false, std::function<void(std::string)> imageReady={},
    std::vector<double> captureTimes={});
bool editoraiReplayRecordedJumps(const std::shared_ptr<GenSession>& session, std::string& err);
void editoraiCancelGameReplay(const std::shared_ptr<GenSession>& session);
void editoraiGameReplayTick();
