#include "native_studio.hpp"
#include "game_replay.hpp"
#include "sessions.hpp"
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/CreatorLayer.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/TextArea.hpp>
#include <Geode/ui/MDTextArea.hpp>
#include <Geode/ui/NineSlice.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/ui/BasedButtonSprite.hpp>
#include <algorithm>
using namespace geode::prelude;
#ifdef EDITORAI_HAS_IMGUI
bool editoraiOpenOverlayStudio();
#endif
namespace {
Ref<TextInput> focusedStudioInput;
constexpr ccColor3B muted{180,182,187};
constexpr ccColor3B surface{39,41,45};
constexpr ccColor3B accent{61,99,112};
void fitLabel(CCLabelBMFont* node, std::string text, float width, float scale);
NineSlice* plate(float width, float height, ccColor3B color) {
    auto* node=NineSlice::create("square02b_001.png",{0,0,80,80},{20,20,20,20});
    node->setScaleMultiplier(.25f);
    node->setContentSize({width,height}); node->setColor(color); return node;
}
NineSlice* flatButton(std::string const& text, float width, float height=28.f, bool primary=false) {
    auto* node=plate(width,height,primary?accent:surface);
    node->setCascadeOpacityEnabled(true);
    auto* title=CCLabelBMFont::create(text.c_str(),"chatFont.fnt");
    fitLabel(title,text,width-12.f,.6f); title->setPosition({width/2.f,height/2.f});
    title->setColor({235,242,250}); node->addChild(title); return node;
}
void fitLabel(CCLabelBMFont* node, std::string text, float width, float scale) {
    node->setString(text.c_str());
    bool clipped=false;
    while(text.size()>3 && node->getContentSize().width*.45f>width) {
        GenSession::utf8Trim(text,text.size()-1);clipped=true;
        node->setString((text+"...").c_str());
    }
    if(clipped) node->setString((text+"...").c_str());
    node->limitLabelWidth(width,scale,.45f);
}
CCLabelBMFont* label(CCNode* parent, std::string const& text, CCPoint p, float width, float scale=.5f) {
    auto* node=CCLabelBMFont::create(text.c_str(), "chatFont.fnt");
    node->setPosition(p); fitLabel(node,text,width,scale); node->setColor(muted);
    parent->addChild(node); return node;
}
class ChoicePopup : public Popup {
    std::vector<std::string> m_choices;
    geode::Function<void(int)> m_choose;
    CCNode* m_list = nullptr;
    std::vector<Ref<CCNode>> m_controls;
    size_t m_page = 0, m_perPage = 5;
    void choose(CCObject* sender) {
        int index=static_cast<CCNode*>(sender)->getTag();
        auto callback=std::move(m_choose);
        onClose(nullptr); if(callback) callback(index);
    }
    void page(CCObject* sender) {
        int direction=static_cast<CCNode*>(sender)->getTag();
        if(direction<0 && m_page>0) --m_page;
        if(direction>0 && (m_page+1)*m_perPage<m_choices.size()) ++m_page;
        rebuild();
    }
    void rebuild() {
        for(auto const& node:m_controls) node->removeFromParent();m_controls.clear();
        if(m_list) m_list->removeFromParent();
        m_list=CCNode::create();m_mainLayer->addChild(m_list);
        // Popup owns modal touch priority; a separate default-priority CCMenu
        // lets the parent composer consume taps on the lower choice rows.
        auto* menu=m_buttonMenu;
        auto position=[&](CCPoint point){return menu->convertToNodeSpace(m_mainLayer->convertToWorldSpace(point));};
        size_t start=m_page*m_perPage,end=std::min(m_choices.size(),start+m_perPage);
        for(size_t i=start;i<end;++i) {
            auto* item=CCMenuItemSpriteExtra::create(flatButton(m_choices[i],m_size.width-52.f),this,menu_selector(ChoicePopup::choose));
            item->setTag(int(i));item->setPosition(position({m_size.width/2.f,m_size.height-62.f-(i-start)*36.f}));menu->addChild(item);m_controls.emplace_back(item);
        }
        size_t pages=(m_choices.size()+m_perPage-1)/m_perPage;
        if(pages>1) {
            for(int direction:{-1,1}) {
                auto* sprite=flatButton(direction<0?"Previous":"Next",82.f);
                bool enabled=direction<0?m_page>0:m_page+1<pages;
                sprite->setCascadeOpacityEnabled(true);sprite->setOpacity(enabled?255:90);
                auto* item=CCMenuItemSpriteExtra::create(sprite,this,menu_selector(ChoicePopup::page));
                item->setTag(direction);item->setEnabled(enabled);
                item->setPosition(position({direction<0?66.f:m_size.width-66.f,22.f}));menu->addChild(item);m_controls.emplace_back(item);
            }
            auto* pageLabel=CCLabelBMFont::create(fmt::format("{} / {}",m_page+1,pages).c_str(),"chatFont.fnt");
            pageLabel->setScale(.5f);pageLabel->setColor(muted);pageLabel->setPosition({m_size.width/2.f,22.f});m_list->addChild(pageLabel);
        }
    }
public:
    static ChoicePopup* create(std::string const& title,std::vector<std::string> choices,geode::Function<void(int)> choose) {
        auto* p=new ChoicePopup();auto size=CCDirector::sharedDirector()->getWinSize();
        if(!p->Popup::init(std::min(360.f,size.width-20.f),std::min(270.f,size.height-20.f))) {delete p;return nullptr;}
        p->m_choices=std::move(choices);p->m_choose=std::move(choose);
        p->m_perPage=std::max<size_t>(1,static_cast<size_t>((p->m_size.height-88.f)/36.f));
        p->m_bgSprite->setColor({20,27,39});p->setTitle(title,"chatFont.fnt",.85f);
        p->m_title->setLimitLabelWidth(p->m_size.width-55.f,.85f,.45f);
        p->rebuild();p->autorelease();return p;
    }
};
class NativeStudio : public Popup {
    enum View { Create, Chats, Review, Settings };
    View m_view=Create;
    int m_mode=0;
    CCNode* m_body=nullptr;
    CCMenu* m_actions=nullptr;
    std::vector<Ref<CCMenuItem>> m_actionItems;
    CCLabelBMFont* m_status=nullptr;
    TextInput* m_input=nullptr;
    ScrollLayer* m_promptScroll=nullptr;
    SimpleTextArea* m_promptArea=nullptr;
    std::vector<TextInput*> m_inputs;
    int m_sessionID=-1, m_target=-1;
    bool m_replace=false, m_showArchived=false;
    bool m_modalBlocked=false;
    std::string m_prompt, m_reply, m_message, m_signature;
    float m_reviewScroll = 0.f;
    bool m_restoreReviewScroll = false;
    bool m_followLatest = true;
    int m_reviewSessionID = -1;
    float m_messageAge=0.f;
    std::shared_ptr<GenSession> selected() {
        for(auto const& s:genSessions()) if(s && s->id==m_sessionID) return s;
        return nullptr;
    }
    CCMenuItemSpriteExtra* button(std::string const& title, CCPoint pos, float width, SEL_MenuHandler callback, int tag=0) {
        auto* sprite=flatButton(title,width,28.f,title=="Send" || title=="Resume" || title=="Keep" || title=="Build reply");
        auto* item=CCMenuItemSpriteExtra::create(sprite,this,callback);
        item->setCascadeOpacityEnabled(true);
        item->setPosition(pos); item->setTag(tag); m_actions->addChild(item);m_actionItems.emplace_back(item); return item;
    }
    TextInput* input(std::string const& placeholder, std::string const& value, CCPoint pos, float width, geode::Function<void(std::string const&)> change, bool password=false, bool withPaste=false) {
        auto* field=TextInput::create(withPaste?width-68.f:width,placeholder,"chatFont.fnt");
        field->setCommonFilter(CommonFilter::Text); field->setMaxCharCount(4096);
        field->setAlignment(Label::Alignment::Left); field->setString(value);
        field->setPasswordMode(password); field->setPosition(withPaste?CCPoint{pos.x-34.f,pos.y}:pos); field->setCallback(std::move(change));
        if(withPaste) {
            auto* sprite=flatButton("Paste",58);
            auto* paste=CCMenuItemExt::createSpriteExtra(sprite,[field=Ref<TextInput>(field)](auto*) {
                auto value=utils::clipboard::read();GenSession::utf8Trim(value,4095);
                field->setString(value,true);
            });
            paste->setPosition({pos.x+width/2.f-29.f,pos.y});m_actions->addChild(paste);m_actionItems.emplace_back(paste);
        }
        // The SDK owns caret scrolling and clipping, including password text.
        field->setOverflowMode(TextInput::OverflowMode::Clip);
        field->setFontScale(.6f);
        field->setPlaceholderScale(.6f);
        m_body->addChild(field);
        m_inputs.push_back(field); return field;
    }
    void message(std::string value) { m_message=std::move(value); m_messageAge=8.f; }
    void switchTab(CCObject* sender) { m_view=static_cast<View>(static_cast<CCNode*>(sender)->getTag()); rebuild(); }
    void newChat(CCObject*) { m_sessionID=-1;m_reply.clear();m_prompt.clear();editoraiSetSavedStr("ov-gen-prompt","");m_view=Create;rebuild(); }
    void chatOptions(CCObject*) {
        Ref<NativeStudio> self=this;
        auto choices=m_view==Create?
            std::vector<std::string>{"Build a level","Plan without changes","Chat without changes","Creation options","Build into..."}:
            std::vector<std::string>{"Edit the level","Plan without changes","Chat without changes","Level actions"};
        bool buildPlan=m_view==Review && selected() && selected()->draftObjects.size()==0 && selected()->state!=GenSession::State::Running;
        if(buildPlan)choices.push_back("Build this plan in a new level");
        else if(m_view==Review && editoraiCanResumeBuild(selected()))choices.push_back("Resume build");
        if(auto* picker=ChoicePopup::create("Message options",std::move(choices),[self](int index) {
                if(self->m_view==Create) {
                    if(index<3){self->m_mode=index;editoraiSetSavedInt("ov-chat-mode",index);self->rebuild();}
                    else if(index==3)self->creationOptions(nullptr);
                    else if(index==4)self->chooseTarget(nullptr);
                    else self->replaceToggle(nullptr);
                } else if(index==4) {std::string error;
                    if(self->selected() && self->selected()->draftObjects.size()==0){if(editoraiBuildFromPlan(self->selected(),error))self->onClose(nullptr);else{self->message(error);self->rebuild();}}
                    else {if(!editoraiResumeBuild(self->selected(),error))self->message(error);self->rebuild();}
                }
                else if(index==3) self->more(nullptr);
                else {self->m_mode=index;if(auto s=self->selected()){s->conversationMode=index;editoraiMarkSessionsDirty();}editoraiSetSavedInt("ov-chat-mode",index);self->rebuild();}
            })) picker->show();
    }
    void settingsAll(CCObject*) { openSettingsPopup(Mod::get()); }
    void utilities(CCObject*) {
        if(auto* picker=ChoicePopup::create("Editor tools",{"Palette designer","Prompt library","Generation history","Request inspector","Classic settings"},[](int index) {
            editoraiOpenUtility(index);
        })) picker->show();
    }
    void creationOptions(CCObject*) {
        Ref<NativeStudio> self=this;
        auto quality=editoraiGetStr("quality-profile");
        if(!editoraiQualityProfileMatches(quality))quality="custom";
        if(auto* options=ChoicePopup::create("Creation options",{"Difficulty","Length","Visual style","Quality: "+quality,"Advanced settings"},[self](int kind) {
            if(kind==4) {openSettingsPopup(Mod::get());return;}
            if(kind==3) {
                if(auto* picker=ChoicePopup::create("Quality",{"Premium","Balanced","Fast"},[self](int index) {
                    editoraiApplyQualityProfile(index==0?"premium":index==1?"balanced":"fast");self->rebuild();self->message("Quality preset applied.");
                }))picker->show();return;
            }
            std::string key=kind==0?"difficulty":kind==1?"length":"style";
            std::vector<std::string> values=kind==0?std::vector<std::string>{"easy","medium","hard","insane","easy demon","medium demon","hard demon","insane demon","extreme demon"}:
                kind==1?std::vector<std::string>{"short","medium","long","xl","xxl"}:
                std::vector<std::string>{"modern","glow","design","art","tech","retro","nature","industrial","minimalist"};
            auto displayed=values;
            if(auto* picker=ChoicePopup::create(key,std::move(displayed),[self,key,values=std::move(values)](int index) {
                editoraiSetStr(key.c_str(),values[index]);self->rebuild();
            })) picker->show();
        })) options->show();
    }

    void chooseTarget(CCObject*) {
        auto locals=editoraiListLocalLevels(); std::vector<std::string> choices{"Current editor","New level",m_replace?"Replace existing objects: on":"Replace existing objects: off"};
        for(auto const& item:locals) choices.push_back(item.name);
        Ref<NativeStudio> self=this;
        if(auto* picker=ChoicePopup::create("Build into",std::move(choices),[self](int index) {
            if(index==2){self->m_replace=!self->m_replace;editoraiSetSavedInt("ov-gen-replace",self->m_replace?1:0);}else self->m_target=index==0?-1:index==1?-2:index-3; self->rebuild();
        })) picker->show();
    }
    void replaceToggle(CCObject*) { m_replace=!m_replace; rebuild(); }
    void paste(CCObject*) {
        m_prompt=utils::clipboard::read(); GenSession::utf8Trim(m_prompt,4095);
        editoraiSetSavedStr("ov-gen-prompt",m_prompt); rebuild();
    }
    void generate(CCObject*) {
        if(m_prompt.empty()) { message("Describe a level first."); return; }
        if(m_mode>0) {
            std::string error;
            if(!editoraiStartReadOnly(m_prompt,m_mode,error)){message(error);return;}
            if(!genSessions().empty())m_sessionID=genSessions().back()->id;
            m_prompt.clear();editoraiSetSavedStr("ov-gen-prompt","");m_view=Review;rebuild();return;
        }
        auto start=[self=Ref<NativeStudio>(this)] {
            std::string err; bool manual=editoraiGetStr("ai-provider")=="manual";
            if(manual && self->m_target!=-1) { self->message("Manual mode builds into an open editor."); return; }
            auto levels=editoraiListLocalLevels();
            std::string expected=self->m_target>=0 && self->m_target<int(levels.size())?levels[self->m_target].name:"";
            bool ok=manual?editoraiManualCopy(self->m_prompt,self->m_replace,err):
                editoraiStartGeneration(self->m_target,self->m_prompt,self->m_replace,err,expected);
            if(!ok) { self->message(err); return; }
            if(!genSessions().empty()) self->m_sessionID=genSessions().back()->id;
            self->message(manual?"Prompt copied. Copy the AI reply, then Build.":"Generation started. You can close this menu.");
            if(!manual) {self->m_prompt.clear();editoraiSetSavedStr("ov-gen-prompt","");}
            if(self->m_target==-1) { self->m_view=manual?Create:Review; self->rebuild(); }
            else self->onClose(nullptr);
        };
        if(m_replace && m_target!=-2)
            createQuickPopup("Replace level?","The current objects will be replaced. A recovery snapshot is kept. You can build into a new level instead.","Cancel","Replace",[start](FLAlertLayer*,bool yes) { if(yes) start(); });
        else start();
    }
    void manualBuild(CCObject*) {
        std::string err;
        if(!editoraiManualBuild(err)) { message(err); return; }
        if(!genSessions().empty()) m_sessionID=genSessions().back()->id;
        m_view=Review; rebuild();
    }
    void archiveToggle(CCObject*) { m_showArchived=!m_showArchived; rebuild(); }
    void chooseSession(CCObject* sender) { m_sessionID=static_cast<CCNode*>(sender)->getTag();if(auto s=selected())m_mode=s->conversationMode; m_view=Review; rebuild(); }
    void reviewAction(CCObject* sender) {
        auto session=selected(); if(!session) return;
        int action=static_cast<CCNode*>(sender)->getTag(); std::string err;
        bool ok=action==3?editoraiResumeBuild(session,err):action==0?editoraiPlayDraft(session,err):editoraiReviewDraft(session,action,err);
        if(!ok) { message(err); return; }
        if(action!=0)rebuild(); // playback closes the studio before GD changes menus
    }
    void cancel(CCObject*) { editoraiCancelSession(selected()); rebuild(); }
    void more(CCObject*) {
        Ref<NativeStudio> self=this;
        if(auto* picker=ChoicePopup::create("Draft actions",{"Save draft","Save play trace","Export conversation","Recover original as new level","Open target editor","Keep and edit manually","Replay recorded jumps","Archive or restore chat","Rate generation","Save draft views"},[self](int choice) {
            auto session=self->selected(); std::string err; bool ok=false;
            if(choice<2) ok=editoraiExportDraft(session,choice==1,err);
            else if(choice==2) ok=editoraiExportSession(session,err);
            else if(choice==3) ok=editoraiRecoverOriginal(session,err);
            else if(choice==4) { ok=editoraiGoToSessionLevel(session); err=ok?"Opening target editor":!session||!session->targetLevel?"Target level could not be matched. Recovery is available in this menu.":"Save and leave the current level first."; }
            else if(choice==5) ok=editoraiReviewDraft(session,3,err);
            else if(choice==6) ok=editoraiReplayRecordedJumps(session,err);
            else if(choice==9) ok=editoraiExportViews(session,err);
            else if(choice==8 && session) {
                std::vector<std::string> ratings;
                for(int score=1;score<=10;++score) ratings.push_back(std::to_string(score)+" / 10");
                if(auto* rating=ChoicePopup::create("Rate this generation",std::move(ratings),[session](int index){editoraiRateSession(session,index+1);})) rating->show();
                return;
            }
            else if(session && (session->state==GenSession::State::Done || session->state==GenSession::State::Failed)) {
                session->archived=!session->archived;session->enginePtr=nullptr;session->engineRef=nullptr;
                editoraiMarkSessionsDirty();err=session->archived?"Chat archived; draft and recovery retained.":"Chat restored.";ok=true;
            } else err="Finish this conversation before archiving it.";
            self->message(err); if(ok && (choice==4 || choice==6)) self->onClose(nullptr);
        })) picker->show();
    }
    void send(CCObject*) {
        if(m_reply.empty() || !selected()) { message("Type a follow-up first."); return; }
        editoraiSendFollowUp(selected(),m_reply,m_mode);m_reply.clear();rebuild();
    }
    void provider(CCObject*) {
        static std::vector<std::string> providers{"gemini","claude","openai","openrouter","ministral","huggingface","deepseek","groq","ollama","lm-studio","llama-cpp","custom","manual"};
        Ref<NativeStudio> self=this;
        if(auto* picker=ChoicePopup::create("AI provider",providers,[self](int index) {
            editoraiSetStr("ai-provider",providers[index]); self->rebuild();
        })) picker->show();
    }
    void test(CCObject*) { editoraiTestProvider(); message("Testing connection..."); }
    void transcript(std::string const& text,float y,float height) {
        auto* area=MDTextArea::create(text,{m_size.width-36.f,height});
        if(!area)return;
        area->setID("studio-markdown"_spr);area->setAnchorPoint({0,0});area->setPosition({18.f,y});m_body->addChild(area);
        auto* scroll=area->getScrollLayer();auto* content=scroll->m_contentLayer;
        float h=std::max(height,content->getContentHeight());
        if(m_followLatest)content->setPositionY(0.f);
        else if(m_restoreReviewScroll)content->setPositionY(std::clamp(height-h+m_reviewScroll,height-h,0.f));
    }
    void refreshPrompt() {
        if(!m_promptArea || !m_promptScroll) return;
        m_promptArea->setText(m_prompt.empty()?"What would you like to create?":m_prompt);
        float height=std::max(m_promptScroll->getContentHeight(),m_promptArea->getContentHeight()+12.f);
        m_promptScroll->m_contentLayer->setContentSize({m_size.width-40.f,height});
        m_promptArea->setAnchorPoint({0,1});m_promptArea->setPosition({8.f,height-6.f});m_promptScroll->scrollToTop();
    }
    void rebuild() {
        m_restoreReviewScroll=false;
        if(m_body && m_view==Review) {
            if(auto* markdown=typeinfo_cast<MDTextArea*>(m_body->getChildByID("studio-markdown"_spr))) {
                auto* old=markdown->getScrollLayer();
                m_followLatest=old->m_contentLayer->getPositionY()>=-8.f;
                m_reviewScroll=old->m_contentLayer->getPositionY()+old->m_contentLayer->getContentHeight()-old->getContentHeight();
                m_restoreReviewScroll=true;
            }
        }
        if(m_view==Review && m_reviewSessionID!=m_sessionID) {m_reviewSessionID=m_sessionID;m_followLatest=true;m_restoreReviewScroll=false;}
        if(m_input) m_input->unfocus(); m_input=nullptr; m_inputs.clear();
        for(auto& item:m_actionItems)if(item)item->removeFromParent();m_actionItems.clear();
        if(m_body) m_body->removeFromParent();
        m_promptScroll=nullptr;m_promptArea=nullptr;m_modalBlocked=false;
        m_body=CCNode::create(); m_mainLayer->addChild(m_body);
        // Popup owns touch priority/lifecycle; keep only menu items here.
        // A separate default-priority CCMenu lost taps after editor playtests.
        m_actions=m_buttonMenu;m_actions->setZOrder(100);m_actions->setTouchEnabled(true);m_actions->setVisible(true);
        float w=m_size.width,h=m_size.height;
        m_status=label(m_body,"",{w/2,9.f},w-24.f,.45f);
        button("Chats",{55.f,h-53.f},72,menu_selector(NativeStudio::switchTab),Chats);
        button("New chat",{w/2,h-53.f},92,menu_selector(NativeStudio::newChat));
        button(m_view==Settings?"Back":"Settings",{w-62.f,h-53.f},88,menu_selector(NativeStudio::switchTab),m_view==Settings?(selected()?Review:Create):Settings);
        if(m_view==Create) {
            m_promptScroll=ScrollLayer::create({w-40.f,std::max(30.f,h-185.f)});
            m_promptScroll->setPosition({20.f,103.f});m_body->addChild(m_promptScroll);
            m_promptArea=SimpleTextArea::create("","chatFont.fnt",.55f,w-56.f);
            m_promptScroll->m_contentLayer->addChild(m_promptArea);
            refreshPrompt();
            m_input=input("Describe your level",m_prompt,{w/2,64.f},w-40.f,[this](std::string const& value) {
                m_prompt=value;editoraiSetSavedStr("ov-gen-prompt",value);refreshPrompt();
            },false,true);
            button("+",{37.f,30.f},34,menu_selector(NativeStudio::chatOptions));
            std::string target=m_target==-1?"Current editor":m_target==-2?"New level":"Saved level";
            label(m_body,m_mode==1?"Plan only":m_mode==2?"Chat only":target,{w/2-20.f,30.f},w-190.f,.45f);
            bool manual=editoraiGetStr("ai-provider")=="manual";
            if(manual && editoraiManualPending()) button("Build reply",{w-82.f,30.f},125,menu_selector(NativeStudio::manualBuild));
            else button(manual?"Copy prompt":"Send",{w-72.f,30.f},104,menu_selector(NativeStudio::generate));
        } else if(m_view==Chats) {
            button(m_showArchived?"Hide archived":"Show archived",{w/2,h-82.f},160,menu_selector(NativeStudio::archiveToggle));
            auto* scroll=ScrollLayer::create(CCSize{w-36.f,h-119.f}); scroll->setPosition({18.f,20.f}); m_body->addChild(scroll);
            scroll->setStealingTouches(true);
            auto& sessions=genSessions();
            auto count=std::count_if(sessions.begin(),sessions.end(),[this](auto const& s){return s && (m_showArchived || !s->archived);});
            float content=std::max(h-119.f,54.f*count);
            scroll->m_contentLayer->setContentSize({w-36.f,content});
            size_t row=0;
            for(auto it=sessions.rbegin();it!=sessions.rend();++it) {
                if(!*it || ((*it)->archived && !m_showArchived)) continue;auto const& s=*it;
                std::string name=fmt::format("#{}  {}",s->id,s->title.empty()?"Untitled":s->title);
                GenSession::utf8Trim(name,55);
                auto* title=flatButton(name,w-64.f);
                auto* item=CCMenuItemSpriteExtra::create(title,this,menu_selector(NativeStudio::chooseSession));
                // GenericContentLayer culls direct children by their bounds.
                // A zero-origin menu containing the whole tall list was culled
                // at scroll-to-top, leaving only the status labels visible.
                auto* list=CCMenu::create();list->setContentSize({w-36.f,34.f});
                list->setAnchorPoint({.5f,.5f});list->ignoreAnchorPointForPosition(false);
                list->setPosition({(w-36.f)/2,content-17.f-row*54.f});
                scroll->m_contentLayer->addChild(list);
                item->setPosition({(w-36.f)/2,17.f}); item->setTag(s->id); list->addChild(item);
                label(scroll->m_contentLayer,s->stateName(),{(w-36.f)/2,content-38.f-row*54.f},w-52.f,.5f); ++row;
            }
            if(sessions.empty()) label(m_body,"Your conversations will appear here.",{w/2,h/2},w-30.f);
            scroll->scrollToTop();
        } else if(m_view==Review) {
            auto session=selected();
            if(!session) { transcript("Choose a conversation from Chats to review its draft or send a follow-up.",70.f,h-150.f); return; }
            std::string text;
            // Limit visible messages after filtering progress/tool noise, so
            // busy tool turns do not erase the last useful explanation.
            auto append=[&](GenSession::Entry const& e) {
                if(!GenSession::isDialogue(e.kind)) return;
                text+=(e.kind==GenSession::Entry::Kind::User?"### You\n\n":e.kind==GenSession::Entry::Kind::Assistant?"### EditorAI\n\n":e.kind==GenSession::Entry::Kind::Review?"### Visual review (same model)\n\n":"### Message\n\n")+e.text+"\n\n";
            };
            for(auto const& e:session->recoveredDialogue()) append(e);
            auto start=editorai::history::visibleTail(session->transcript,20,[](auto const& e){return GenSession::isDialogue(e.kind);});
            for(size_t i=start;i<session->transcript.size();++i) append(session->transcript[i]);
            bool staged=session->state==GenSession::State::Staged;
            float base=staged?120.f:88.f;
            transcript(text,base,std::max(24.f,h-78.f-base));
            if(staged) {
                bool resumable=editoraiCanResumeBuild(session);
                button(resumable?"Resume":"Play",{65.f,100.f},80,menu_selector(NativeStudio::reviewAction),resumable?3:0);
                button("Keep",{w/2-30.f,100.f},80,menu_selector(NativeStudio::reviewAction),1);
                button("Discard",{w/2+63.f,100.f},86,menu_selector(NativeStudio::reviewAction),2);
            }
            m_input=input(m_mode==0?"Ask EditorAI to change your level":m_mode==1?"Plan your level":"Message EditorAI",m_reply,{w/2,64.f},w-40.f,[this](std::string const& value) {m_reply=value;},false,true);
            button("+",{37.f,30.f},34,menu_selector(NativeStudio::chatOptions));
            label(m_body,session->flowPhase=="cancelled"?"Build stopped - draft unfinished":m_mode==0?"Edit level":m_mode==1?"Plan only":"Chat only",{w/2-20.f,30.f},w-190.f,.45f);
            if(session->state==GenSession::State::Running) button("Stop",{w-72.f,30.f},104,menu_selector(NativeStudio::cancel));
            else button("Send",{w-72.f,30.f},104,menu_selector(NativeStudio::send));
        } else {
            std::string p=editoraiGetStr("ai-provider");
            button("Provider: "+p,{w/2,h-94.f},w-60.f,menu_selector(NativeStudio::provider));
            std::string model=p=="claude"?"claude-model":p=="ministral"?"ministral-model":p=="huggingface"?"huggingface-model":p=="lm-studio"?"lm-studio-model":p=="llama-cpp"?"llama-cpp-model":p=="custom"?"custom-provider-model":p+"-model";
            if(p!="manual") {
                input("Model",editoraiGetStr(model.c_str()),{w/2,h-128.f},w-40.f,[model](std::string const& value) {editoraiSetStr(model.c_str(),value);},false,true);
                bool local=p=="ollama"||p=="lm-studio"||p=="llama-cpp";
                if(p=="custom") input("Endpoint URL",editoraiGetStr("custom-provider-url"),{w/2,h-163.f},w-40.f,[](std::string const& value) {editoraiSetStr("custom-provider-url",value);},false,true);
                if(!local) {
                    std::string key=p=="custom"?"custom-provider-api-key":p+"-api-key";
                    input("API key (optional for local servers)",editoraiGetStr(key.c_str()),{w/2,h-(p=="custom"?198.f:163.f)},w-40.f,[key](std::string const& value) {editoraiSetStr(key.c_str(),value);},true,true);
                } else {
                    std::string endpoint=p=="lm-studio"?"lm-studio-url":p=="llama-cpp"?"llama-cpp-url":"ollama-url";
                    input("Computer server URL",editoraiGetStr(endpoint.c_str()),{w/2,h-171.f},w-40.f,[endpoint](std::string const& value){editoraiSetStr(endpoint.c_str(),value);},false,true);
                }
            } else label(m_body,"Copy the prompt into any AI, then copy its reply back.",{w/2,h-142.f},w-32.f);
            if(p!="manual") button("Test",{w/2-67.f,54.f},105,menu_selector(NativeStudio::test));
            button("All settings",{p=="manual"?w/2:w/2+65.f,54.f},130,menu_selector(NativeStudio::settingsAll));
            button("Editor tools",{w/2,24.f},150,menu_selector(NativeStudio::utilities));
        }
    }
    bool anotherDialogOnTop() {
        auto* parent=getParent();if(!parent)return false;
        for(auto* child:CCArrayExt<CCNode*>(parent->getChildren())) {
            auto* dialog=typeinfo_cast<FLAlertLayer*>(child);
            if(dialog && dialog!=this && dialog->isVisible() &&
                (dialog->getZOrder()>getZOrder() ||
                 (dialog->getZOrder()==getZOrder() && dialog->getOrderOfArrival()>getOrderOfArrival()))) return true;
        }
        return false;
    }
    void tick(float dt) {
        if(auto* editor=LevelEditorLayer::get();editor&&editor->m_playbackMode==PlaybackMode::Playing) {
            onClose(nullptr);return;
        }
        // Text inputs register their own touch delegates. A nested choice must
        // own every tap, including rows over the composer's input viewport.
        bool blocked=anotherDialogOnTop();
        if(blocked!=m_modalBlocked) {
            m_modalBlocked=blocked;
            for(auto* field:m_inputs) {if(blocked) field->unfocus();field->setEnabled(!blocked);}
            if(m_actions) m_actions->setTouchEnabled(!blocked);
        }
        if(auto* editor=LevelEditorLayer::get();editor && editor->m_editorUI)
            if(auto* tray=editor->m_editorUI->getChildByID("ai-preview-menu"_spr)) tray->setVisible(false);
        m_messageAge-=dt;
        if(m_view==Create && !anotherDialogOnTop() && !editoraiIsGDTextInputActive()) {
            auto saved=editoraiGetSavedStr("ov-gen-prompt");
            if(saved!=m_prompt) {m_prompt=std::move(saved);rebuild();}
        }
        auto session=selected();
        std::string status=m_messageAge>0?m_message:m_view==Settings?editoraiTestStatus():session?session->liveStatus:"";
        if(status.empty() && m_view==Settings) status=editoraiGetStr("ai-provider");
        if(m_status) fitLabel(m_status,status,m_size.width-24.f,.5f);
        std::string signature=fmt::format("{}:{}:{}:{}",genSessions().size(),session?session->transcriptVersion:0,session?int(session->state):0,session?session->draftRevision:0);
        if(signature!=m_signature && !anotherDialogOnTop() && !editoraiIsGDTextInputActive() && m_view==Review) {m_signature=signature;rebuild();}
    }
    void onClose(CCObject* sender) override {
        if(m_input) m_input->unfocus();
        if(auto* editor=LevelEditorLayer::get();editor && editor->m_playbackMode==PlaybackMode::Not && editor->m_editorUI)
            if(auto* tray=editor->m_editorUI->getChildByID("ai-preview-menu"_spr)) tray->setVisible(true);
        editoraiPersistSessionsIfDirty(); Popup::onClose(sender);
    }
    void visit() override {
        // A tool can start playtest between UI ticks. Keep even its first
        // completed camera frame free of the modal chat window.
        if(auto* editor=LevelEditorLayer::get();editor&&editor->m_playbackMode==PlaybackMode::Playing)return;
        Popup::visit();
    }
public:
    void closeForPlayback(){onClose(nullptr);}
    static NativeStudio* create() {
        auto* p=new NativeStudio(); auto size=CCDirector::sharedDirector()->getWinSize();
        if(!p->Popup::init(std::min(400.f,size.width-18.f),std::min(290.f,size.height-18.f))) {delete p;return nullptr;}
        p->setID("native-studio"_spr);p->setTitle("EditorAI","chatFont.fnt",.85f);
        p->m_title->setLimitLabelWidth(p->m_size.width-62.f,.85f,.45f);
        p->m_title->setColor({235,235,237});p->m_bgSprite->setColor({15,16,18});
        p->m_prompt=editoraiGetSavedStr("ov-gen-prompt");
        p->m_mode=std::clamp(int(editoraiGetSavedInt("ov-chat-mode",0)),0,2);
        if(!LevelEditorLayer::get()) p->m_target=-2;
        if(!genSessions().empty()) {p->m_sessionID=genSessions().back()->id;p->m_mode=genSessions().back()->conversationMode;p->m_view=Review;}
        p->rebuild();p->schedule(schedule_selector(NativeStudio::tick),.3f);p->autorelease();return p;
    }
};
#ifndef EDITORAI_HAS_IMGUI
class NativeService : public CCNode {
    float age=0.f;
public:
    void tick(float dt) { editoraiOAuthTick(dt);editoraiGameReplayTick();age+=dt;if(age>=5.f) {age=0.f;editoraiPersistSessionsIfDirty();} }
    static void start() {
        static Ref<NativeService> service;
        if(service) return;
        auto* node=new NativeService();node->init();service=node;node->release();
        CCDirector::sharedDirector()->getScheduler()->scheduleSelector(schedule_selector(NativeService::tick),service,.25f,false);
    }
};
#endif
void attachStudioButton(CCNode* parent) {
    if(parent->getChildByID("studio-launcher"_spr)) return;
    if(auto* editor=typeinfo_cast<EditorUI*>(parent))
        if(editor->getChildByIDRecursive("ai-button"_spr))return;
    auto* text=CCLabelBMFont::create("AI","bigFont.fnt"); text->setScale(.45f);
    auto* sprite=CircleButtonSprite::create(text,CircleBaseColor::Blue,CircleBaseSize::Small);
    auto* item=CCMenuItemExt::createSpriteExtra(sprite,[](auto*) {
#ifdef EDITORAI_HAS_IMGUI
        if(!editoraiUseNativeStudio()){editoraiOpenOverlayStudio();return;}
#endif
        editoraiOpenNativeStudio();
    });
    if(auto* editor=typeinfo_cast<EditorUI*>(parent)) {
        if(auto* menu=typeinfo_cast<CCMenu*>(editor->getChildByID("editor-buttons-menu"))) {
            item->setID("ai-button"_spr); menu->addChild(item); menu->updateLayout();
        }
    } else {
        auto* menu=CCMenu::create();menu->setID("studio-launcher"_spr);
        menu->setPosition({CCDirector::sharedDirector()->getWinSize().width-28.f,CCDirector::sharedDirector()->getWinSize().height-72.f});
        menu->addChild(item);parent->addChild(menu,99);
    }
#ifndef EDITORAI_HAS_IMGUI
    NativeService::start();
#endif
}
}
// Track all SDK inputs, including legacy settings and other Geode dialogs.
// The owned listener survives scene changes; detached inputs do not block E.
$execute {
    static auto listener=TextInput::FocusEvent().listen([](TextInput* field, TextInput::FocusState state) {
        if(state==TextInput::FocusState::Focused) focusedStudioInput=field;
        else if(focusedStudioInput==field) focusedStudioInput=nullptr;
    });
}
bool editoraiIsNativeTextInputActive() {
    auto* field=focusedStudioInput.data();
    if(!field || !field->getParent() || !field->isRunning() || !field->isFocused()) return false;
    for(CCNode* node=field;node;node=node->getParent()) if(!node->isVisible()) return false;
    return true;
}
bool editoraiUseNativeStudio() {
#ifdef GEODE_IS_MOBILE
    return true;
#else
    return Mod::get()->getSettingValue<bool>("native-interface");
#endif
}
bool editoraiOpenNativeStudio() {
    if(PlayLayer::get() || (LevelEditorLayer::get() && LevelEditorLayer::get()->m_playbackMode==PlaybackMode::Playing)) return false;
    auto* scene=CCDirector::sharedDirector()->getRunningScene();
    if(!scene || scene->getChildByIDRecursive("native-studio"_spr)) return false;
    if(auto* popup=NativeStudio::create()) {
        if(auto* editor=LevelEditorLayer::get();editor && editor->m_editorUI)
            if(auto* tray=editor->m_editorUI->getChildByID("ai-preview-menu"_spr)) tray->setVisible(false);
        popup->show();return true;
    }return false;
}
class $modify(EditorAIStudioMenu, MenuLayer) {
    bool init() {if(!MenuLayer::init()) return false;attachStudioButton(this);return true;}
};
class $modify(EditorAIStudioCreator, CreatorLayer) {
    bool init() {if(!CreatorLayer::init()) return false;attachStudioButton(this);return true;}
};
class $modify(EditorAIStudioEditor, EditorUI) {
    bool init(LevelEditorLayer* editor) {if(!EditorUI::init(editor)) return false;attachStudioButton(this);return true;}
    void showUI(bool show) {EditorUI::showUI(show);if(auto* node=getChildByID("studio-launcher"_spr)) node->setVisible(show);}
};

void editoraiCloseNativeStudioForPlayback() {
    auto* scene=CCDirector::sharedDirector()->getRunningScene();
    if(scene)if(auto* popup=typeinfo_cast<NativeStudio*>(scene->getChildByIDRecursive("native-studio"_spr)))popup->closeForPlayback();
}
