#include "game_replay.hpp"
#include "native_reference_view.hpp"
#include "png_encode.hpp"
#include "replay_input.hpp"
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/modify/CCEGLView.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/DrawGridLayer.hpp>
#include <Geode/utils/base64.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <span>
#include <thread>
using namespace geode::prelude;
class $modify(EditorAINativeReplay, LevelEditorLayer) {
public:
    struct Fields {
        bool active=false;
        std::weak_ptr<GenSession> session;
        std::vector<EditorAIReplayInput> inputs;
        size_t cursor=0;
        float duration=0.f;
        double start=0;
        float lastTime=0.f;
        std::chrono::steady_clock::time_point wallStart;
        std::function<void(std::string)> done;
        std::function<void(std::string)> imageReady;
        std::vector<std::vector<uint8_t>> frames;
        std::vector<float> frameTimes;
        std::vector<float> captureTimes;
        std::vector<cocos2d::CCPoint> framePositions;
        bool captureRequested=false;
        float captureTime=0.f;
        size_t captureSlot=0;
        editorai::replay::InputClock inputClock;
        double maximumInputDelay=0;
        size_t deliveredInputs=0;
        std::string timingFailure;
        Ref<cocos2d::CCNode> diagnosticGrid,cancelMenu;
        std::weak_ptr<GenSession> cancelOwner;
        bool diagnosticGridVisible=false;
        ~Fields() {
            if(done) {
                auto callback=std::move(done);
                Loader::get()->queueInMainThread([callback=std::move(callback)] {callback("Native editor replay interrupted: editor closed. No completion evidence.");});
            }
        }
    };
    // Keep cancellation reachable between automatic tests as well as during
    // playback. A modal chat can close exactly as a replay starts; its Stop
    // button must not be the only way to cancel the ongoing build.
    void syncCancelControl() {
        auto* f=m_fields.self();std::shared_ptr<GenSession> busy;
        for(auto it=genSessions().rbegin();it!=genSessions().rend();++it)
            if(*it && (*it)->state==GenSession::State::Running && (*it)->enginePtr && (*it)->targetLevel==m_level){busy=*it;break;}
        if(f->cancelMenu && busy && f->cancelOwner.lock()==busy)return;
        if(f->cancelMenu)f->cancelMenu->removeFromParent();f->cancelMenu=nullptr;f->cancelOwner=busy;
        if(!busy || !m_editorUI)return;
        auto* plate=CCScale9Sprite::create("square02b_001.png");plate->setContentSize({70,30});plate->setColor({65,32,39});
        auto* label=CCLabelBMFont::create("Stop AI","chatFont.fnt");label->setScale(.55f);label->setPosition({35,15});plate->addChild(label);
        std::weak_ptr<GenSession> weak=busy;
        auto* stop=CCMenuItemExt::createSpriteExtra(plate,[weak](auto*){if(auto session=weak.lock())editoraiCancelSession(session);});
        auto size=CCDirector::sharedDirector()->getWinSize();stop->setPosition({size.width-125.f,size.height-22.f});
        auto* menu=CCMenu::create();menu->setID("native-replay-controls"_spr);stop->setID("stop-ai"_spr);
        menu->setPosition({0,0});menu->addChild(stop);menu->setTouchPriority(-1000);
        m_editorUI->addChild(menu,100000);f->cancelMenu=menu;
    }
    // Queue a read of the next completely drawn native frame. Reading during
    // postUpdate (or re-visiting GD's shader layer there) reads an intermediate
    // framebuffer, which can be black despite a perfectly visible game.
    void captureFrame(float time) {
        auto* f=m_fields.self();if(!f->imageReady||f->frames.size()>=8)return;
        f->captureRequested=true;f->captureTime=time;
    }
    void readDrawnFrame() {
        constexpr int W=720,H=405;
        auto* f=m_fields.self();
        if(!f->active||!f->imageReady||!f->captureRequested||f->frames.size()>=8)return;
        f->captureRequested=false;
        GLint viewport[4]{};glGetIntegerv(GL_VIEWPORT,viewport);
        GLint framebuffer=0;glGetIntegerv(GL_FRAMEBUFFER_BINDING,&framebuffer);
        int w=viewport[2],h=viewport[3];
        if(w<=0||h<=0||w>4096||h>4096||size_t(w)*h>9000000)return;
        std::vector<uint8_t> raw(size_t(w)*h*4),resized(size_t(W)*H*3);
        GLint pack=4;glGetIntegerv(GL_PACK_ALIGNMENT,&pack);glPixelStorei(GL_PACK_ALIGNMENT,1);
        glReadPixels(viewport[0],viewport[1],w,h,GL_RGBA,GL_UNSIGNED_BYTE,raw.data());glPixelStorei(GL_PACK_ALIGNMENT,pack);
        size_t visible=0;
        for(size_t pixel=0;pixel<raw.size();pixel+=64)if(std::max({raw[pixel],raw[pixel+1],raw[pixel+2]})>8)++visible;
        log::debug("Native replay frame at {:.3f}s: viewport {} {} {} {}, framebuffer {}, visible {}/{}, GL error {}",f->captureTime,viewport[0],viewport[1],w,h,framebuffer,visible,raw.size()/64,glGetError());
        // A black/empty capture is unavailable evidence, not a valid art review.
        if(visible*20<raw.size()/64)return;
        for(int y=0;y<H;++y)for(int x=0;x<W;++x) {
            size_t source=(size_t(h-1-y*h/H)*w+x*w/W)*4,target=(size_t(y)*W+x)*3;
            std::copy_n(raw.data()+source,3,resized.data()+target);
        }
        f->frames.push_back(std::move(resized));f->frameTimes.push_back(f->captureTime);
        f->framePositions.push_back(m_player1?m_player1->getPosition():CCPoint{});
    }
    void sendDueInputs(double time) {
        auto* f=m_fields.self();
        while(f->cursor<f->inputs.size() && f->inputs[f->cursor].time<=time+1e-6) {
            auto const& input=f->inputs[f->cursor++];
            handleButton(input.down,input.button,input.player==1);
            if(auto session=f->session.lock())session->playInputs.push_back({time,input.player,input.button,input.down});
            ++f->deliveredInputs;f->maximumInputDelay=std::max(f->maximumInputDelay,std::max(0.,time-input.time));
        }
    }
    void recordMechanic(GJGameEvent event,int playerID) {
        auto* f=m_fields.self();auto session=f->session.lock();
        if(!f->active||!session||!session->traceActive)return;
        PlayerObject* player=nullptr;int index=0;
        if(m_player1&&int(m_player1->m_uniqueID)==playerID){player=m_player1;index=1;}
        else if(m_player2&&m_gameState.m_isDualMode&&int(m_player2->m_uniqueID)==playerID){player=m_player2;index=2;}
        if(!player)return; // never guess a player from an unrelated event ID
        const char* name=nullptr;
        switch(event) {
            case GJGameEvent::OrbTouched:name="orb touched";break;
            case GJGameEvent::OrbActivated:name="orb activated";break;
            case GJGameEvent::PadActivated:name="pad activated";break;
            case GJGameEvent::NormalJump:name="normal jump";break;
            case GJGameEvent::RobotBoostStart:name="robot boost start";break;
            case GJGameEvent::RobotBoostStop:name="robot boost stop";break;
            case GJGameEvent::UFOJump:name="UFO jump";break;
            case GJGameEvent::SpiderTeleport:name="spider teleport";break;
            case GJGameEvent::BallSwitch:name="ball gravity switch";break;
            case GJGameEvent::SwingSwitch:name="swing gravity switch";break;
            case GJGameEvent::DashStart:name="dash start";break;
            case GJGameEvent::DashStop:name="dash stop";break;
            case GJGameEvent::Teleported:name="teleported";break;
            case GJGameEvent::PortalShip:name="ship portal";break;
            case GJGameEvent::PortalNormal:name="cube portal";break;
            case GJGameEvent::PortalBall:name="ball portal";break;
            case GJGameEvent::PortalUFO:name="UFO portal";break;
            case GJGameEvent::PortalWave:name="wave portal";break;
            case GJGameEvent::PortalRobot:name="robot portal";break;
            case GJGameEvent::PortalSpider:name="spider portal";break;
            case GJGameEvent::PortalSwing:name="swing portal";break;
            default:break;
        }
        if(!name)return;
        if(session->playMechanics.size()>=10000){session->traceMechanicsTruncated=true;return;}
        // The rendered game clock can lag several command steps. Native
        // events and delivered controls must share one causal time bin; positions
        // still come directly from the player at the native event hook.
        if(!f->timingFailure.empty())return;
        double time=f->inputClock.stepStart;
        if(!std::isfinite(time)||time<0)return;
        auto held=player->m_holdingButtons.find(1);
        session->playMechanics.push_back({time,name,index,player->getPositionX(),player->getPositionY(),
            held!=player->m_holdingButtons.end()&&held->second,double(m_gameState.m_levelTime-f->start)});
    }
    void beforePhysicsCommand(float dt) {
        auto* f=m_fields.self();if(!f->active||!f->timingFailure.empty())return;
        double before=f->inputClock.elapsed;
        if(!f->inputClock.advance(dt)) {f->timingFailure="Native command timestep is unsupported; input replay stopped without completion evidence.";return;}
        if(f->inputClock.steps<=3)log::debug("Native replay command step {}: delta={}, elapsed={:.6f}s, native clock={:.6f}s",f->inputClock.steps,dt,before,m_gameState.m_levelTime-f->start);
        if(auto session=f->session.lock();session&&session->traceActive) {
            auto sample=[&](PlayerObject* player,int index) {
                if(!player)return;
                if(session->playPhysicsTrace.size()>=90000){session->traceTruncated=true;return;}
                int mode=player->m_isShip?1:player->m_isBall?2:player->m_isBird?3:player->m_isDart?4:
                    player->m_isRobot?5:player->m_isSpider?6:player->m_isSwing?7:0;
                auto button=player->m_holdingButtons.find(1);
                session->playPhysicsTrace.push_back({float(before),player->getPositionX(),player->getPositionY(),
                    player->m_yVelocity,player->m_isOnGround,player->m_isUpsideDown,mode,index,player->m_vehicleSize,
                    button!=player->m_holdingButtons.end()&&button->second});
                session->traceDied=session->traceDied||player->m_isDead;
            };
            sample(m_player1,1);if(m_gameState.m_isDualMode)sample(m_player2,2);
            session->traceDamageIgnored=session->traceDamageIgnored||m_ignoreDamage;
        }
        sendDueInputs(before);
    }
    void finish(std::string reason, bool stop) {
        if(!m_fields->active) return;
        m_fields->active=false;
        reason+=fmt::format(" Inputs submitted before native command steps: {} changes, {} steps, maximum submission lateness {:.5f}s, physics elapsed {:.3f}s. Trajectory samples remain per rendered update; recorded human input timing is approximate.",m_fields->deliveredInputs,m_fields->inputClock.steps,m_fields->maximumInputDelay,m_fields->inputClock.elapsed);
        auto callback=std::move(m_fields->done);
        m_fields->captureRequested=false;
        if(m_fields->imageReady&&m_fields->frames.empty())reason+=" Native gameplay image unavailable; do not infer visual quality from this replay.";
        if(auto imageReady=std::move(m_fields->imageReady);imageReady&&!m_fields->frames.empty()) {
            constexpr int W=720,H=405;
            int columns=m_fields->frames.size()>4?2:1,rows=int((m_fields->frames.size()+columns-1)/columns);
            std::vector<uint8_t> strip(size_t(W)*columns*H*rows*3,16);
            for(size_t i=0;i<m_fields->frames.size();++i)for(int row=0;row<H;++row)
                std::copy_n(m_fields->frames[i].data()+size_t(row)*W*3,W*3,
                    strip.data()+(size_t(i/columns*H+row)*W*columns+(i%columns)*W)*3);
            // Lossless compression supports eight views without sacrificing
            // native detail. The hard attachment cap still applies to noise.
            auto png=editorai::png::encode(strip,W*columns,H*rows,3);
            if(!png.empty()&&png.size()<2700000) {
                if(auto session=m_fields->session.lock()) {
                    auto stamp=std::chrono::duration_cast<std::chrono::milliseconds>(m_fields->wallStart.time_since_epoch()).count();
                    auto path=Mod::get()->getSaveDir()/fmt::format("session-{}-native-replay-revision-{}-{}.png",session->id,session->draftRevision,stamp);
                    std::string binary(reinterpret_cast<char const*>(png.data()),png.size());
                    std::thread([path,binary=std::move(binary)] {
                        auto saved=utils::file::writeString(path,binary);
                        if(!saved)log::warn("Could not save native replay frames: {}",saved.unwrapErr());
                    }).detach();
                }
                imageReady(utils::base64::encode(std::span<const uint8_t>(png.data(),png.size()),utils::base64::Base64Variant::Normal));
                reason+=fmt::format(" Native gameplay frames attached in {} column(s), left-to-right then top-to-bottom (unused last cell is blank), at",columns);
                for(size_t i=0;i<m_fields->frameTimes.size();++i)reason+=fmt::format(" [frame {}: t={:.3f}s player=({:.1f},{:.1f})]",i+1,m_fields->frameTimes[i],m_fields->framePositions[i].x,m_fields->framePositions[i].y);
                if(m_fields->frames.size()<m_fields->captureTimes.size())reason+=fmt::format(" Captured {}/{} requested views; unobserved times have no visual evidence.",m_fields->frames.size(),m_fields->captureTimes.size());
                reason+=". Native screen includes editor controls, actual camera and trigger transforms. Standalone completion is not certified.";
            } else reason+=" Native gameplay images could not be encoded within the attachment limit; visual review remains unavailable.";
        }
        m_fields->frames.clear();m_fields->frameTimes.clear();m_fields->framePositions.clear();
        for(int player=1;player<=2;++player) for(int button=1;button<=3;++button)
            handleButton(false,button,player==1);
        if(stop && m_playbackMode!=PlaybackMode::Not) {
            if(m_editorUI)m_editorUI->onStopPlaytest(nullptr);else onStopPlaytest();
        }
        if(m_fields->diagnosticGrid&&m_fields->diagnosticGrid->getParent())
            m_fields->diagnosticGrid->setVisible(m_fields->diagnosticGridVisible);
        m_fields->diagnosticGrid=nullptr;
        if(auto session=m_fields->session.lock()) {
            session->push(GenSession::Entry::Kind::Status,reason);
            editoraiMarkSessionsDirty();
        }
        if(callback) Loader::get()->queueInMainThread([callback=std::move(callback),reason=std::move(reason)] {callback(reason);});
    }
    void postUpdate(float dt) {
        LevelEditorLayer::postUpdate(dt);
        if(!m_fields->active) return;
        if(m_ignoreDamage) {finish("Ignore Damage was enabled during replay; attempt does not qualify gameplay evidence.",true);return;}
        // Native grid/trigger guides and recorded player paths are editor
        // diagnostics. Keep actual level sprites/camera visible for art review.
        if(m_fields->diagnosticGrid)m_fields->diagnosticGrid->setVisible(false);
        float time=float(m_gameState.m_levelTime-m_fields->start);
        if(!std::isfinite(time) || time<0.f || time<m_fields->lastTime || (m_fields->session.lock() && m_fields->session.lock()->traceReset)) {finish("Native replay restarted; partial attempt only.",true);return;}
        m_fields->lastTime=time;
        if(m_fields->timingFailure.empty()&&time>.2f&&
           (m_fields->inputClock.steps==0||std::abs(m_fields->inputClock.elapsed-time)>.1))
            m_fields->timingFailure="Native command clock does not match the observed game clock; partial replay only. Recalibrate this game/backend before using automatic inputs.";
        if(!m_fields->timingFailure.empty()) {finish(m_fields->timingFailure,true);return;}
        if((m_fields->session.lock() && m_fields->session.lock()->traceDied) || (m_player1 && m_player1->m_isDead) || (m_gameState.m_isDualMode && m_player2 && m_player2->m_isDead)) {
            finish(fmt::format("Native replay: death observed at {:.3f}s; inspect get_playtest_trace and repair.",time),true);return;
        }
        if(m_playbackMode==PlaybackMode::Not) {finish("Native replay stopped before its requested interval ended.",false);return;}
        if(m_fields->imageReady && !m_fields->captureRequested &&
            m_fields->captureSlot<m_fields->captureTimes.size() &&
            time>=m_fields->captureTimes[m_fields->captureSlot] && time<m_fields->duration) {
            ++m_fields->captureSlot;captureFrame(time);
        }
        if(time>=m_fields->duration) finish(fmt::format("Native replay observed {:.3f}s without a sampled death. This is an interval check, not a verified full clear.",time),true);
    }
    void onStopPlaytest() {
        // Native stop resets player state before the next rendered sample.
        // Preserve an actually set death flag; never infer death from an early stop.
        if(m_fields->active)if(auto session=m_fields->session.lock())
            session->traceDied=session->traceDied||(m_player1&&m_player1->m_isDead)||
                (m_gameState.m_isDualMode&&m_player2&&m_player2->m_isDead);
        LevelEditorLayer::onStopPlaytest();
        if(m_fields->active) finish("Native replay stopped before the requested interval ended; no completion claim. The native editor may stop on collision, or the user may stop it.",false);
    }
};
class $modify(EditorAIReplayCommands, GJBaseGameLayer) {
    struct Fields {
        PlayerObject* padEventPlayer=nullptr; // synchronous native collision only
    };
    void bumpPlayer(PlayerObject* player,EffectGameObject* object) {
        // Windows 2.2081's native pad collision emits PadActivated with
        // playerID=0. Scope its real player pointer around the original call;
        // never attribute unrelated zero-ID events to player 1 by default.
        auto* previous=m_fields->padEventPlayer;
        m_fields->padEventPlayer=player;
        GJBaseGameLayer::bumpPlayer(player,object);
        m_fields->padEventPlayer=previous;
    }
    void gameEventTriggered(GJGameEvent event,int material,int playerID) {
        GJBaseGameLayer::gameEventTriggered(event,material,playerID);
        if(event==GJGameEvent::PadActivated&&playerID==0&&m_fields->padEventPlayer)
            playerID=int(m_fields->padEventPlayer->m_uniqueID);
        editoraiNativeReferenceEvent(this,event,playerID);
        if(auto* editor=LevelEditorLayer::get();editor&&static_cast<GJBaseGameLayer*>(editor)==this)
            static_cast<EditorAINativeReplay*>(editor)->recordMechanic(event,playerID);
    }
    void processCommands(float dt,bool half,bool last) {
        editoraiNativeReferenceCommands(this,dt);
        if(auto* editor=LevelEditorLayer::get();editor&&static_cast<GJBaseGameLayer*>(editor)==this)
            static_cast<EditorAINativeReplay*>(editor)->beforePhysicsCommand(dt);
        GJBaseGameLayer::processCommands(dt,half,last);
    }
};
// Native editor updates can re-enable its guide layer after postUpdate. Hide
// that draw pass itself during the measured replay, without changing settings
// or the native object/shader layers. Ordinary editor guidance resumes on Stop.
class $modify(EditorAIReplayGuides, DrawGridLayer) {
    void draw() {
        if(auto* editor=LevelEditorLayer::get();editor&&
           static_cast<EditorAINativeReplay*>(editor)->m_fields->active)return;
        DrawGridLayer::draw();
    }
};
// GD has finished its shader passes here, immediately before presenting the
// screen. At most eight requested frames are read per replay, never every tick.
class $modify(EditorAIReplayFrame, cocos2d::CCEGLView) {
    void swapBuffers() {
        if(auto* editor=LevelEditorLayer::get())
            static_cast<EditorAINativeReplay*>(editor)->readDrawnFrame();
        cocos2d::CCEGLView::swapBuffers();
    }
};
bool editoraiRunGameReplay(const std::shared_ptr<GenSession>& session,
    std::vector<EditorAIReplayInput> inputs,float duration,std::function<void(std::string)> done,std::string& err,
    bool authoringTool,std::function<void(std::string)> imageReady,std::vector<double> captureTimes) {
    auto* editor=LevelEditorLayer::get();
    if(!session || !editor || editor->m_level!=session->targetLevel || editor->m_playbackMode!=PlaybackMode::Not) {
        err="Open the target editor and stop its current playtest first.";return false;
    }
    if(editor->m_ignoreDamage) {err="Turn off the editor's Ignore Damage option before a measured replay. Its setting was not changed.";return false;}
    if(!std::isfinite(duration) || duration<.1f || duration>180.f || inputs.size()>5000) {
        err="Replay duration must be 0.1–180 seconds, with at most 5000 input changes.";return false;
    }
    std::vector<float> capturePlan;
    if(!editorai::replay::captureSchedule(duration,std::move(captureTimes),capturePlan,err))return false;
    float previous=0.f;
    for(auto const& input:inputs) {
        if(!std::isfinite(input.time)||input.time<previous||input.time>duration || input.player<1||input.player>2||input.button<1||input.button>3) {
            err="Inputs must be time ordered, within the interval, with players 1/2 and buttons 1/2/3.";return false;
        }
        previous=input.time;
    }
    auto* hook=static_cast<EditorAINativeReplay*>(editor);
    if(hook->m_fields->active) {err="Another native replay is active.";return false;}
    Ref<cocos2d::CCNode> diagnosticGrid=editor->m_drawGridLayer;
    bool diagnosticGridVisible=diagnosticGrid&&diagnosticGrid->isVisible();
    std::string playErr;
    if(!editoraiPlayDraft(session,playErr,authoringTool)) {err=playErr;return false;}
    session->traceReplayCommands=true;session->traceMechanicsRecorded=true;
    hook->m_fields->session=session;hook->m_fields->inputs=std::move(inputs);hook->m_fields->cursor=0;
    hook->m_fields->duration=duration;hook->m_fields->start=editor->m_gameState.m_levelTime;
    hook->m_fields->wallStart=std::chrono::steady_clock::now();hook->m_fields->done=std::move(done);
    hook->m_fields->imageReady=std::move(imageReady);hook->m_fields->frames.clear();hook->m_fields->frameTimes.clear();
    hook->m_fields->captureTimes=std::move(capturePlan);hook->m_fields->framePositions.clear();
    hook->m_fields->diagnosticGrid=diagnosticGrid;
    hook->m_fields->diagnosticGridVisible=diagnosticGridVisible;
    if(hook->m_fields->diagnosticGrid)hook->m_fields->diagnosticGrid->setVisible(false);
    hook->m_fields->captureSlot=0;hook->m_fields->captureRequested=false;
    hook->m_fields->inputClock={};hook->m_fields->maximumInputDelay=0;hook->m_fields->deliveredInputs=0;hook->m_fields->timingFailure.clear();
    hook->m_fields->lastTime=0.f;hook->m_fields->active=true;hook->sendDueInputs(0.f);
    if(authoringTool)hook->syncCancelControl();
    err="Running native editor replay. Pause/Stop remains available.";return true;
}
bool editoraiReplayRecordedJumps(const std::shared_ptr<GenSession>& session,std::string& err) {
    if(!session || session->playTrace.empty() || session->traceRevision!=session->draftRevision || session->traceTruncated || session->traceReset) {
        err="Record a playtest of this exact draft revision first.";return false;
    }
    std::vector<EditorAIReplayInput> inputs;bool held[2]={false,false};
    for(auto const& sample:session->playTrace) {
        if(sample.player<1||sample.player>2) continue;
        if(sample.held!=held[sample.player-1]) {inputs.push_back({sample.t,sample.player,1,sample.held});held[sample.player-1]=sample.held;}
    }
    float duration=std::min(180.f,session->traceTime);
    return editoraiRunGameReplay(session,std::move(inputs),duration,[](std::string result) {
        Notification::create(result,NotificationIcon::Info)->show();
    },err,false,[](std::string) {});
}
void editoraiCancelGameReplay(const std::shared_ptr<GenSession>& session) {
    if(auto* editor=LevelEditorLayer::get()) {
        auto* hook=static_cast<EditorAINativeReplay*>(editor);
        if(hook->m_fields->session.lock()==session && hook->m_fields->active) {
            hook->m_fields->done={};hook->m_fields->imageReady={};hook->finish("Native replay cancelled.",true);
        }
    }
}
void editoraiGameReplayTick() {
    editoraiNativeReferenceTick();
    if(auto* editor=LevelEditorLayer::get()) {
        auto* hook=static_cast<EditorAINativeReplay*>(editor);
        hook->syncCancelControl();
        if(hook->m_fields->active && std::chrono::duration<float>(std::chrono::steady_clock::now()-hook->m_fields->wallStart).count()>hook->m_fields->duration+15.f)
            hook->finish("Native replay timed out or remained paused; partial attempt only.",true);
    }
}
