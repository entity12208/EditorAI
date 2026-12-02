#include "native_reference_view.hpp"
#include "native_studio.hpp"
#include "png_encode.hpp"
#include "replay_input.hpp"
#include "reference_data.hpp"
#include <Geode/modify/PlayLayer.hpp>
#ifdef GEODE_IS_IOS
#include <Geode/modify/GameStatsManager.hpp>
#endif
#include <Geode/modify/CCEGLView.hpp>
#include <Geode/utils/base64.hpp>
#include <chrono>
#include <cmath>
#include <span>
#include <thread>
using namespace geode::prelude;
namespace {
Ref<PlayLayer> referenceLayer;
Ref<CCLayer> referenceScene;
Ref<CCScene> parentScene;
Ref<LevelEditorLayer> previousEditor;
Ref<GJBaseGameLayer> previousGameLayer;
bool previousEditorEnabled=false,previousInMenu=false;
bool previousTouchDispatch=true;
#ifdef GEODE_IS_WINDOWS
bool previousShutdownCalled=false;
#endif
std::function<void()> afterReferenceScene;
bool constructingReference=false;
bool referenceCancelled=false;
std::function<void()> cancelledReturn;
constexpr int frameWidth=720,frameHeight=405;
struct SavedNode {
    Ref<CCNode> node;bool paused=false,touch=false,keypad=false,keyboard=false,mouse=false;
};
std::vector<SavedNode> suspendedNodes;
std::vector<std::pair<Ref<CCNode>,bool>> hiddenRoots;
Ref<CCSet> suspendedActions;
void suspendParent() {
    auto* director=CCDirector::sharedDirector();auto* scheduler=director->getScheduler();
    std::vector<CCNode*> pending;
    for(auto* node:CCArrayExt<CCNode*>(parentScene->getChildren())) {
        hiddenRoots.emplace_back(node,node->isVisible());node->setVisible(false);pending.push_back(node);
    }
    while(!pending.empty()) {
        auto* node=pending.back();pending.pop_back();SavedNode saved;saved.node=node;
        saved.paused=scheduler->isTargetPaused(node);scheduler->pauseTarget(node);
        if(auto* layer=typeinfo_cast<CCLayer*>(node)) {
            saved.touch=layer->isTouchEnabled();saved.keypad=layer->isKeypadEnabled();
            saved.keyboard=layer->isKeyboardEnabled();saved.mouse=layer->isMouseEnabled();
            if(saved.touch)layer->setTouchEnabled(false);if(saved.keypad)layer->setKeypadEnabled(false);
            if(saved.keyboard)layer->setKeyboardEnabled(false);if(saved.mouse)layer->setMouseEnabled(false);
        }
        suspendedNodes.push_back(std::move(saved));
        for(auto* child:CCArrayExt<CCNode*>(node->getChildren()))pending.push_back(child);
    }
    // Cocos exposes the exact set of previously running action targets. Keep
    // only this scene suspended and immediately resume all unrelated targets.
    auto* actions=director->getActionManager();auto* running=actions->pauseAllRunningActions();
    suspendedActions=CCSet::create();
    for(auto it=running->begin();it!=running->end();++it) {
        bool inside=false;
        for(auto* node=typeinfo_cast<CCNode*>(*it);node;node=node->getParent())if(node==parentScene.data()){inside=true;break;}
        if(inside)suspendedActions->addObject(*it);else actions->resumeTarget(*it);
    }
}
void resumeParent() {
    auto* director=CCDirector::sharedDirector();auto* scheduler=director->getScheduler();
    for(auto& saved:suspendedNodes) {
        if(!saved.paused&&saved.node->isRunning())scheduler->resumeTarget(saved.node.data());
        if(auto* layer=typeinfo_cast<CCLayer*>(saved.node.data())) {
            if(saved.touch)layer->setTouchEnabled(true);if(saved.keypad)layer->setKeypadEnabled(true);
            if(saved.keyboard)layer->setKeyboardEnabled(true);if(saved.mouse)layer->setMouseEnabled(true);
        }
    }
    if(suspendedActions)director->getActionManager()->resumeTargets(suspendedActions.data());
    for(auto const& [node,visible]:hiddenRoots)node->setVisible(visible);
    suspendedNodes.clear();hiddenRoots.clear();suspendedActions=nullptr;
}
}
class $modify(EditorAINativeReference, PlayLayer) {
public:
    struct Fields {
        bool active=false,finishing=false,pendingCapture=false;
        std::weak_ptr<GenSession> owner;
        double duration=0,captureTime=0;
        size_t slot=0;
        std::vector<double> times,observed;
        std::vector<CCPoint> positions;
        std::vector<std::vector<uint8_t>> frames;
        std::chrono::steady_clock::time_point wallStart;
        std::function<void(std::string,std::string)> done;
        std::string identity;
        editorai::replay::InputClock clock;
        std::vector<editorai::replay::TimedInput> inputs;
        size_t inputCursor=0;
        std::vector<std::string> events;
    };
    void finishReference(std::string reason,bool deliver=true) {
        auto* f=m_fields.self();if(!f->active||f->finishing)return;
        f->finishing=true;f->pendingCapture=false;
        for(int player=1;player<=2;++player)for(int button=1;button<=3;++button)handleButton(false,button,player==1);
        auto done=deliver?std::move(f->done):std::function<void(std::string,std::string)>{};f->done={};
        std::string image;
        if(!f->frames.empty()) {
            int columns=f->frames.size()>1?2:1,rows=int((f->frames.size()+columns-1)/columns);
            std::vector<uint8_t> sheet(size_t(frameWidth)*columns*frameHeight*rows*3,16);
            for(size_t i=0;i<f->frames.size();++i)for(int row=0;row<frameHeight;++row)
                std::copy_n(f->frames[i].data()+size_t(row)*frameWidth*3,frameWidth*3,
                    sheet.data()+(size_t(i/columns*frameHeight+row)*frameWidth*columns+i%columns*frameWidth)*3);
            auto png=editorai::png::encode(sheet,frameWidth*columns,frameHeight*rows,3);
            if(!png.empty()&&png.size()<2700000) {
                image=utils::base64::encode(std::span<const uint8_t>(png.data(),png.size()),utils::base64::Base64Variant::Normal);
                auto stamp=std::chrono::duration_cast<std::chrono::milliseconds>(f->wallStart.time_since_epoch()).count();
                auto path=Mod::get()->getSaveDir()/fmt::format("native-reference-{}.png",stamp);
                std::string binary(reinterpret_cast<const char*>(png.data()),png.size());
                std::thread([path,binary=std::move(binary)]{auto saved=utils::file::writeString(path,binary);if(!saved)log::warn("Reference image save failed: {}",saved.unwrapErr());}).detach();
            }
        }
        reason=f->identity+"\n"+reason;
        reason+=fmt::format(" Research flythrough: damage is ignored; {} of {} requested input changes supplied before native command steps. These are actual drawn native frames with running triggers/camera, not the creator's verified route. Missing song/SFX files and path-dependent events can change the result. No gameplay proof or online completion is recorded. Not the current draft. Contact sheet reads left-to-right then top-to-bottom.",f->inputCursor,f->inputs.size());
        for(size_t i=0;i<f->observed.size();++i)reason+=fmt::format(" [frame {}: native t={:.3f}s player=({:.1f},{:.1f})]",i+1,f->observed[i],f->positions[i].x,f->positions[i].y);
        if(image.empty())reason+=" Image unavailable; do not infer visual quality.";
        if(f->observed.size()<f->times.size())reason+=fmt::format(" Captured {}/{} requested views; unobserved times have no evidence.",f->observed.size(),f->times.size());
        reason+="\nResearch-only native interactions (not current draft evidence):";
        for(auto const& event:f->events)reason+="\n"+event;
        // Remove the research overlay outside native update. The original
        // scene stays initialized underneath; it never leaves the director's
        // scene stack or loses its native editor input lifecycle.
        Loader::get()->queueInMainThread([done=std::move(done),reason=std::move(reason),image=std::move(image)]() mutable {
            if(referenceScene&&referenceScene->getParent())referenceScene->removeFromParentAndCleanup(true);
            afterReferenceScene=[done=std::move(done),reason=std::move(reason),image=std::move(image)]() mutable {
                bool returned=CCDirector::sharedDirector()->getRunningScene()==parentScene.data();
                referenceLayer=nullptr;referenceScene=nullptr;
                if(returned) {
                    auto* manager=GameManager::sharedState();manager->m_playLayer=nullptr;
                    manager->m_levelEditorLayer=previousEditor.data();manager->m_gameLayer=previousGameLayer.data();
                    // Object construction/saveActiveColors branches on this
                    // global flag. Restoring pointers alone leaves editor
                    // objects on the gameplay path with no effect manager.
                    manager->m_editorEnabled=previousEditorEnabled;manager->m_inMenuLayer=previousInMenu;
                    CCDirector::sharedDirector()->getTouchDispatcher()->setDispatchEvents(previousTouchDispatch);
#ifdef GEODE_IS_WINDOWS
                    CCApplication::sharedApplication()->setShutdownCalled(previousShutdownCalled);
#endif
                    log::info("Reference returned: editor={}, editor_enabled={}, game_layer={}",bool(previousEditor),manager->m_editorEnabled,bool(previousGameLayer));
                }
                resumeParent();
                previousEditor=nullptr;previousGameLayer=nullptr;parentScene=nullptr;
                bool cancelled=referenceCancelled;referenceCancelled=false;
                auto onReturn=std::move(cancelledReturn);cancelledReturn={};
                if(onReturn)onReturn();
                if(!cancelled&&done)done(std::move(reason),std::move(image));
            };
        });
    }
    void readReferenceFrame() {
        auto* f=m_fields.self();if(!f->active||f->finishing||!f->pendingCapture||f->frames.size()>=4)return;
        f->pendingCapture=false;
        GLint viewport[4]{};glGetIntegerv(GL_VIEWPORT,viewport);int w=viewport[2],h=viewport[3];
        if(w<=0||h<=0||w>4096||h>4096||size_t(w)*h>9000000)return;
        std::vector<uint8_t> raw(size_t(w)*h*4),frame(size_t(frameWidth)*frameHeight*3);
        GLint pack=4;glGetIntegerv(GL_PACK_ALIGNMENT,&pack);glPixelStorei(GL_PACK_ALIGNMENT,1);
        glReadPixels(viewport[0],viewport[1],w,h,GL_RGBA,GL_UNSIGNED_BYTE,raw.data());glPixelStorei(GL_PACK_ALIGNMENT,pack);
        size_t visible=0;for(size_t i=0;i<raw.size();i+=64)if(std::max({raw[i],raw[i+1],raw[i+2]})>8)++visible;
        if(visible*20<raw.size()/64)return;
        for(int y=0;y<frameHeight;++y)for(int x=0;x<frameWidth;++x)
            std::copy_n(raw.data()+(size_t(h-1-y*h/frameHeight)*w+x*w/frameWidth)*4,3,
                frame.data()+(size_t(y)*frameWidth+x)*3);
        f->frames.push_back(std::move(frame));f->observed.push_back(f->captureTime);
        f->positions.push_back(m_player1?m_player1->getPosition():CCPoint{});
    }
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);auto* f=m_fields.self();if(!f->active||f->finishing)return;
        double elapsed=f->clock.elapsed;
        if(!std::isfinite(elapsed)||elapsed<-.01){finishReference("Reference clock reset; partial view only.");return;}
        if(!f->pendingCapture&&f->slot<f->times.size()&&elapsed>=f->times[f->slot]) {
            f->pendingCapture=true;f->captureTime=elapsed;++f->slot;
        }
        if(elapsed>=f->duration&&!f->pendingCapture)finishReference("Native reference view finished.");
    }
    void destroyPlayer(PlayerObject* player,GameObject* object) {
        if(m_fields->active)return;PlayLayer::destroyPlayer(player,object);
    }
    void checkForEnd() {if(!m_fields->active)PlayLayer::checkForEnd();}
    void levelComplete() {if(!m_fields->active)PlayLayer::levelComplete();}
#ifndef GEODE_IS_IOS
    void commitJumps() {if(!m_fields->active)PlayLayer::commitJumps();}
#endif
    void updateAttemptTime(float time) {if(!m_fields->active)PlayLayer::updateAttemptTime(time);}
    void updateAttempts() {if(!constructingReference&&!m_fields->active)PlayLayer::updateAttempts();}
    void onQuit() {if(m_fields->active){finishReference("Reference view closed by user.");return;}PlayLayer::onQuit();}
    void onExit() {
        // Native PlayLayer::onExit changes application-wide exit/input flags.
        // A research layer returns to an already initialized scene, so use
        // the Cocos exit lifecycle without those normal game-navigation effects.
        if(m_fields->active){CCLayer::onExit();return;}
        PlayLayer::onExit();
    }
    void pauseGame(bool unfocused) {if(m_fields->active){finishReference("Reference view returned from pause.");return;}PlayLayer::pauseGame(unfocused);}
    void referenceCommands(float dt) {
        auto* f=m_fields.self();if(!f->active||f->finishing||!m_started)return;
        double before=f->clock.elapsed;
        if(!f->clock.advance(dt)){finishReference("Unsupported native command timestep; partial research only.");return;}
        while(f->inputCursor<f->inputs.size()&&f->inputs[f->inputCursor].time<=before+1e-6) {
            auto const& input=f->inputs[f->inputCursor++];handleButton(input.down,input.button,input.player==1);
        }
    }
    void referenceEvent(GJGameEvent event,int playerID) {
        auto* f=m_fields.self();if(!f->active||f->finishing||f->events.size()>=80)return;
        const char* name=nullptr;
        switch(event) {
            case GJGameEvent::NormalJump:name="normal jump";break;
            case GJGameEvent::OrbTouched:name="orb touched";break;
            case GJGameEvent::OrbActivated:name="orb activated";break;
            case GJGameEvent::PadActivated:name="pad activated";break;
            case GJGameEvent::PortalShip:name="ship portal";break;
            case GJGameEvent::PortalNormal:name="cube portal";break;
            case GJGameEvent::PortalBall:name="ball portal";break;
            case GJGameEvent::PortalUFO:name="UFO portal";break;
            case GJGameEvent::PortalWave:name="wave portal";break;
            case GJGameEvent::Teleported:name="teleported";break;
            default:break;
        }
        if(!name)return;
        auto* player=m_player1&&int(m_player1->m_uniqueID)==playerID?m_player1:
            m_player2&&int(m_player2->m_uniqueID)==playerID?m_player2:nullptr;
        if(!player)return;
        f->events.push_back(fmt::format("t={:.4f}s {} at ({:.1f},{:.1f})",f->clock.stepStart,name,player->getPositionX(),player->getPositionY()));
    }
};
class $modify(EditorAIReferenceFrame, CCEGLView) {
    void swapBuffers() {
        if(referenceLayer&&referenceScene&&referenceScene->getParent()==CCDirector::sharedDirector()->getRunningScene())
            static_cast<EditorAINativeReference*>(referenceLayer.data())->readReferenceFrame();
        editoraiNativeReferenceTick();
        CCEGLView::swapBuffers();
    }
};
bool editoraiViewNativeReference(const std::shared_ptr<GenSession>& session,
    const editorai::reference::Document& document,double duration,std::vector<double> captureTimes,std::vector<editorai::replay::TimedInput> inputs,
    std::function<void(std::string,std::string)> done,std::string& error) {
    if(!session||referenceLayer||PlayLayer::get()){error="Finish the current native view/play first.";return false;}
    if(document.raw.empty()||document.raw.size()>24*1024*1024||!std::isfinite(duration)||duration<.5||duration>30||captureTimes.empty()||captureTimes.size()>4) {
        error="Native reference view requires 0.5..30s, 1..4 capture times and <=24MiB native data.";return false;
    }
    for(double t:captureTimes)if(!std::isfinite(t)||t<0||t>duration){error="Capture times must be finite within the requested native duration.";return false;}
    if(inputs.size()>300||!editorai::replay::validPlan(inputs)||(!inputs.empty()&&inputs.back().time>duration)){error="Reference inputs require <=300 ordered alternating controls within the requested duration.";return false;}
    std::sort(captureTimes.begin(),captureTimes.end());captureTimes.erase(std::unique(captureTimes.begin(),captureTimes.end()),captureTimes.end());
    auto source=editorai::reference::runtimeSource(document.raw);
    if(!source.ok){error=source.error;return false;}
    auto* manager=GameManager::sharedState();previousEditor=manager->m_levelEditorLayer;previousGameLayer=manager->m_gameLayer;
    previousEditorEnabled=manager->m_editorEnabled;previousInMenu=manager->m_inMenuLayer;
    previousTouchDispatch=CCDirector::sharedDirector()->getTouchDispatcher()->isDispatchEvents();
#ifdef GEODE_IS_WINDOWS
    previousShutdownCalled=CCApplication::sharedApplication()->getShutdownCalled();
#endif
    auto* level=GJGameLevel::create();if(!level){error="Could not create temporary reference level.";previousEditor=nullptr;previousGameLayer=nullptr;return false;}
    level->m_levelString=std::move(source.data);level->m_levelName="EditorAI reference research";
    // Saved follows the normal online-level entry, ignoring editor StartPos
    // records that may remain in a downloaded creator's data. It is still an
    // unsaved ID0 copy, and test mode is enabled after native setup.
    level->m_levelType=GJLevelType::Saved;level->m_dontSave=true;level->m_levelID=0;
    level->m_audioTrack=document.audioTrack;level->m_songID=document.songID;
    // GD normally destroys the editor before entering a PlayLayer. Keeping the
    // editor alive below the scene stack must not leave its global pointer set:
    // native object/trigger setup can otherwise take the editor-specific path.
    manager->m_levelEditorLayer=nullptr;manager->m_gameLayer=nullptr;manager->m_editorEnabled=false;manager->m_inMenuLayer=false;
    constructingReference=true;
    auto* play=PlayLayer::create(level,false);
    constructingReference=false;
    if(!play){manager->m_levelEditorLayer=previousEditor.data();manager->m_gameLayer=previousGameLayer.data();manager->m_playLayer=nullptr;manager->m_editorEnabled=previousEditorEnabled;manager->m_inMenuLayer=previousInMenu;previousEditor=nullptr;previousGameLayer=nullptr;error="Native PlayLayer could not load this reference.";return false;}
    auto* hook=static_cast<EditorAINativeReference*>(play);auto* f=hook->m_fields.self();
    f->active=true;f->owner=session;f->duration=duration;f->times=std::move(captureTimes);f->inputs=std::move(inputs);f->done=std::move(done);
    f->identity="UNTRUSTED REFERENCE DATA: online level "+document.id+" '"+document.name+"'. "+editorai::reference::recognition(document);
    f->identity+=fmt::format(" Omitted {} editor-only Start Position markers for ordinary level entry; remaining native records are unchanged.",source.removedStarts);
    f->wallStart=std::chrono::steady_clock::now();play->m_isTestMode=true;
    auto* scene=CCLayer::create();scene->addChild(play);referenceLayer=play;referenceScene=scene;
    parentScene=CCDirector::sharedDirector()->getRunningScene();
    auto* menu=CCMenu::create();menu->setPosition({0,0});menu->setID("reference-controls"_spr);
    auto* stop=CCMenuItemExt::createSpriteExtra(ButtonSprite::create("Return"),[hook](auto*){hook->finishReference("Reference view returned by user.");});
    stop->setScale(.6f);auto size=CCDirector::sharedDirector()->getWinSize();stop->setPosition({size.width-45,size.height-24});menu->addChild(stop);scene->addChild(menu,100000);
    std::weak_ptr<GenSession> weak=session;
    auto* cancel=CCMenuItemExt::createSpriteExtra(ButtonSprite::create("Stop AI"),[weak](auto*){if(auto owner=weak.lock())editoraiCancelSession(owner);});
    cancel->setScale(.6f);cancel->setPosition({size.width-130,size.height-24});menu->addChild(cancel);
    editoraiCloseNativeStudioForPlayback();
    suspendParent();parentScene->addChild(scene,1000000);
    return true;
}
bool editoraiCancelNativeReference(const std::shared_ptr<GenSession>& session,std::function<void()> returned) {
    if(referenceLayer) {
        auto* hook=static_cast<EditorAINativeReference*>(referenceLayer.data());
        if(hook->m_fields->owner.lock()==session) {
            referenceCancelled=true;cancelledReturn=std::move(returned);
            hook->finishReference("Reference view cancelled.",false);return true;
        }
    }
    return false;
}
void editoraiNativeReferenceTick() {
    if(afterReferenceScene&&referenceScene&&!referenceScene->getParent()) {
        auto callback=std::move(afterReferenceScene);afterReferenceScene={};callback();return;
    }
    if(!referenceLayer)return;auto* hook=static_cast<EditorAINativeReference*>(referenceLayer.data());auto* f=hook->m_fields.self();
    if(f->finishing)return;
    if(!f->owner.lock()){hook->finishReference("Reference owner closed.",false);return;}
    if(std::chrono::duration<double>(std::chrono::steady_clock::now()-f->wallStart).count()>f->duration+30)
        hook->finishReference("Reference timed out or paused; partial view only.");
}
void editoraiNativeReferenceCommands(GJBaseGameLayer* layer,float dt) {
    if(referenceLayer&&static_cast<GJBaseGameLayer*>(referenceLayer.data())==layer)
        static_cast<EditorAINativeReference*>(referenceLayer.data())->referenceCommands(dt);
}
bool editoraiNativeReferenceActive() {return bool(referenceLayer);}
#ifdef GEODE_IS_IOS
// iOS inlines commitJumps, so intercept its actual statistic sink instead.
// The parent scene is suspended while this private research layer is alive.
class $modify(EditorAIReferenceJumpStats, GameStatsManager) {
    void incrementStat(char const* key, int amount) {
        if ((constructingReference || referenceLayer) && key && std::string_view(key) == "1") return;
        GameStatsManager::incrementStat(key, amount);
    }
};
#endif
void editoraiNativeReferenceEvent(GJBaseGameLayer* layer,GJGameEvent event,int playerID) {
    if(referenceLayer&&static_cast<GJBaseGameLayer*>(referenceLayer.data())==layer)
        static_cast<EditorAINativeReference*>(referenceLayer.data())->referenceEvent(event,playerID);
}
