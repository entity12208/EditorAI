#include "provenance.hpp"
#include <Geode/Geode.hpp>
#include <Geode/utils/random.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#ifdef GEODE_IS_IOS
#include <Geode/modify/ShareLevelLayer.hpp>
#else
#include <Geode/modify/GameLevelManager.hpp>
#endif
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/ui/BasedButtonSprite.hpp>
#include <Geode/cocos/support/zip_support/ZipUtils.h>
using namespace geode::prelude;
namespace {
std::string unpack(std::string_view data) {
    if (data.empty()) return {};
    if (data.find(';') != std::string_view::npos) return std::string(data);
    return cocos2d::ZipUtils::decompressString(std::string(data.data(), data.size()), false, 0);
}
bool storedMark(std::string_view data) {
    return editorai::provenance::hasHeaderMark(unpack(data));
}
}
class $modify(EditorAIProvenanceLevel, GJGameLevel) {
public:
    struct Fields { bool everGenerated = false; std::string localIdentity; bool identityInspected=false; };
    void dataLoaded(DS_Dictionary* dict) {
        // Native loading can move the dictionary cursor. Read our fields
        // while it still points at this level, then initialize native data.
        std::string identity=dict ? std::string(dict->getStringForKey("editorai-local-identity")) : std::string{};
        bool generated=dict && dict->getBoolForKey("editorai-ever-generated");
        GJGameLevel::dataLoaded(dict);
        m_fields->localIdentity=std::move(identity);
        if (generated) m_fields->everGenerated = true;
        // Inspect the payload lazily when opened/copied/saved. Decompressing
        // every cached level here would stall the game's startup.
    }
    void encodeWithCoder(DS_Dictionary* dict) {
        bool generated = editorai::provenance::marked(this);
        if (generated && !m_levelString.empty()) m_levelString = editorai::provenance::stampStored(m_levelString);
        auto identity=editorai::provenance::localIdentity(this);
        if(!identity.empty() && !m_levelString.empty()) {
            auto raw=unpack(m_levelString);
            m_levelString=cocos2d::ZipUtils::compressString(editorai::provenance::stampLocalIdentity(raw,identity),false,-1,0);
        }
        GJGameLevel::encodeWithCoder(dict);
        if (dict && generated) dict->setBoolForKey("editorai-ever-generated", true);
        if(dict && !m_fields->localIdentity.empty()) {
#ifdef GEODE_IS_IOS
            // setObjectForKey supports CCString and has an iOS binding;
            // both setStringForKey overloads are unavailable on this platform.
            dict->setObjectForKey("editorai-local-identity",CCString::create(m_fields->localIdentity));
#else
            dict->setStringForKey("editorai-local-identity",m_fields->localIdentity);
#endif
        }
    }
    void copyLevelInfo(GJGameLevel* source) {
        bool generated = editorai::provenance::marked(this) || editorai::provenance::marked(source);
        GJGameLevel::copyLevelInfo(source);
        if(source!=this) {
            m_fields->localIdentity.clear();m_fields->identityInspected=true;
            if(!editorai::provenance::localIdentity(source).empty())
                editorai::provenance::localIdentity(this,true);
        }
        if (generated) editorai::provenance::mark(this);
    }
};
namespace editorai::provenance {
std::string localIdentity(GJGameLevel* level,bool create) {
    if(!level) return {};
    auto* hook=static_cast<EditorAIProvenanceLevel*>(level);
    if(hook->m_fields->localIdentity.empty() && !hook->m_fields->identityInspected && !level->m_levelString.empty()) {
        auto identity=headerValue(unpack(level->m_levelString),"kEAILocal");
        if(validLocalIdentity(identity))hook->m_fields->localIdentity=std::move(identity);
        hook->m_fields->identityInspected=true;
    }
    if(create && hook->m_fields->localIdentity.empty())bindLocalIdentity(level,utils::random::generateUUID());
    return hook->m_fields->localIdentity;
}
bool bindLocalIdentity(GJGameLevel* level,std::string_view identity) {
    if(!level || !validLocalIdentity(identity))return false;
    auto* hook=static_cast<EditorAIProvenanceLevel*>(level);
    if(!hook->m_fields->localIdentity.empty() && hook->m_fields->localIdentity!=identity)return false;
    hook->m_fields->localIdentity=identity;hook->m_fields->identityInspected=true;
    if(!level->m_levelString.empty()) {
        auto raw=stampLocalIdentity(unpack(level->m_levelString),identity);
        level->m_levelString=cocos2d::ZipUtils::compressString(raw,false,-1,0);
    }
    return true;
}
bool marked(GJGameLevel* level) {
    if (!level) return false;
    auto* hook = static_cast<EditorAIProvenanceLevel*>(level);
    if (!hook->m_fields->everGenerated && storedMark(level->m_levelString)) hook->m_fields->everGenerated = true;
    return hook->m_fields->everGenerated;
}
void mark(GJGameLevel* level) {
    if (level) static_cast<EditorAIProvenanceLevel*>(level)->m_fields->everGenerated = true;
}
std::string stampStored(std::string_view data) {
    auto raw = unpack(data);
    if (raw.empty()) return std::string(data);
    auto stamped = stampHeader(raw);
    if (data.find(';') != std::string_view::npos) return stamped;
    return cocos2d::ZipUtils::compressString(stamped, false, -1, 0);
}
}
#ifdef GEODE_IS_IOS
// uploadLevel has no iOS address. Stamp before the native share callback
// serializes the same level, without disabling upload provenance on mobile.
class $modify(EditorAIProvenanceShare, ShareLevelLayer) {
    void onShare(CCObject* sender) {
        if (editorai::provenance::marked(m_level) && !m_level->m_levelString.empty())
            m_level->m_levelString = editorai::provenance::stampStored(m_level->m_levelString);
        ShareLevelLayer::onShare(sender);
    }
};
#else
class $modify(EditorAIProvenanceUpload, GameLevelManager) {
    void uploadLevel(GJGameLevel* level) {
        if (editorai::provenance::marked(level) && !level->m_levelString.empty())
            level->m_levelString = editorai::provenance::stampStored(level->m_levelString);
        GameLevelManager::uploadLevel(level);
    }
};
#endif
class $modify(EditorAIOnlineBadge, LevelInfoLayer) {
    struct Fields {
        async::TaskHolder<web::WebResponse> request;
        Ref<CCMenu> badge;
    };
    void refreshEditorAIBadge() {
        if (!Mod::get()->getSettingValue<bool>("show-ai-provenance") || !m_level ||
            m_level->m_levelID.value() <= 0 || !editorai::provenance::marked(m_level) || m_fields->badge) return;
        auto* label = CCLabelBMFont::create("AI", "bigFont.fnt"); label->setScale(0.45f);
        auto* sprite = CircleButtonSprite::create(label, CircleBaseColor::Blue, CircleBaseSize::Small);
        auto* button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(EditorAIOnlineBadge::onEditorAIInfo));
        button->setID("provenance-icon"_spr);
        auto* menu = CCMenu::create(); menu->setID("provenance-menu"_spr); menu->addChild(button);
        auto size = CCDirector::sharedDirector()->getWinSize();
        // Keep both native top-corner navigation controls clear.
        menu->setPosition({28.f, size.height - 80.f});
        addChild(menu, 100); m_fields->badge = menu;
        log::info("EditorAI provenance badge: online level {}", m_level->m_levelID.value());
    }
    void onEditorAIInfo(CCObject*) {
        FLAlertLayer::create("AI-assisted level", "This level contains an <cb>EditorAI provenance marker</c>. EditorAI generated or modified it at some point.\n\nThis does not certify gameplay, visual quality, or a rating.", "OK")->show();
    }
    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;
        refreshEditorAIBadge();
        if (!Mod::get()->getSettingValue<bool>("show-ai-provenance") || !level ||
            level->m_levelID.value() <= 0 || editorai::provenance::marked(level)) return true;
        if (!level->m_levelString.empty() && !level->m_levelNotDownloaded) return true;
        // Listing responses omit the header. Never hijack GD's singleton
        // download delegate; this request is owned by this page and cancels on exit.
        int id = level->m_levelID.value();
        auto request = web::WebRequest(); request.userAgent("");
        request.header("Content-Type", "application/x-www-form-urlencoded");
        request.bodyString(fmt::format("levelID={}&secret=Wmfd2893gb7&gameVersion=22&binaryVersion=42", id));
        request.timeout(asp::Duration::fromSecs(20));
        m_fields->request.spawn(request.post("https://www.boomlings.com/database/downloadGJLevel22.php"),
            [this, id](web::WebResponse response) {
                if (!response.ok() || !m_level || m_level->m_levelID.value() != id) return;
                auto result = response.string(); if (!result) return;
                std::string body = std::move(result).unwrap(); if (body.size() > 20'000'000) return;
                std::string_view pairs(body); pairs = pairs.substr(0, pairs.find('#'));
                while (!pairs.empty()) {
                    auto split = pairs.find(':'); if (split == std::string_view::npos) break;
                    auto key = pairs.substr(0,split); pairs.remove_prefix(split+1);
                    split = pairs.find(':'); auto value = pairs.substr(0,split);
                    if (key == "4") {
                        if (storedMark(value)) { editorai::provenance::mark(m_level); refreshEditorAIBadge(); }
                        break;
                    }
                    if (split == std::string_view::npos) break;
                    pairs.remove_prefix(split+1);
                }
            });
        return true;
    }
    void levelDownloadFinished(GJGameLevel* level) {
        LevelInfoLayer::levelDownloadFinished(level); refreshEditorAIBadge();
    }
    void levelUpdateFinished(GJGameLevel* level, UpdateResponse response) {
        LevelInfoLayer::levelUpdateFinished(level, response); refreshEditorAIBadge();
    }
};
