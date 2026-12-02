#pragma once
#include <string>
#include <string_view>
class GJGameLevel;
namespace editorai::provenance {
inline std::string headerValue(std::string_view raw, std::string_view key) {
    auto header=raw.substr(0,raw.find(';'));
    while(!header.empty()) {
        auto split=header.find(',');if(split==std::string_view::npos)break;
        auto name=header.substr(0,split);header.remove_prefix(split+1);
        split=header.find(',');auto value=header.substr(0,split);
        if(name==key)return std::string(value);
        if(split==std::string_view::npos)break;
        header.remove_prefix(split+1);
    }
    return {};
}
inline bool validLocalIdentity(std::string_view value) {
    if(value.size()!=36)return false;
    for(size_t i=0;i<value.size();++i) {
        if(i==8 || i==13 || i==18 || i==23) {if(value[i]!='-')return false;}
        else if(!((value[i]>='0' && value[i]<='9') || (value[i]>='a' && value[i]<='f') || (value[i]>='A' && value[i]<='F')))return false;
    }
    return true;
}
// Unknown header metadata survives the native compressed level save. Unlike
// hook-only fields, it can be read even when GD loaded levels before our hooks.
inline std::string stampLocalIdentity(std::string_view raw,std::string_view identity) {
    if(!validLocalIdentity(identity))return std::string(raw);
    auto end=raw.find(';');auto header=raw.substr(0,end);std::string out;
    while(!header.empty()) {
        auto split=header.find(',');if(split==std::string_view::npos)break;
        auto name=header.substr(0,split);header.remove_prefix(split+1);
        split=header.find(',');auto value=header.substr(0,split);
        if(name!="kEAILocal") {
            if(!out.empty())out+=',';
            out.append(name);out+=',';out.append(value);
        }
        if(split==std::string_view::npos)break;
        header.remove_prefix(split+1);
    }
    if(!out.empty())out+=',';
    out+="kEAILocal,";out.append(identity);
    if(end!=std::string_view::npos)out.append(raw.substr(end));else out+=';';
    return out;
}
// Private header metadata, never a visible/collidable GameObject.
inline bool hasHeaderMark(std::string_view raw) {
    auto header = raw.substr(0, raw.find(';'));
    while (!header.empty()) {
        auto split = header.find(',');
        if (split == std::string_view::npos) return false;
        auto name = header.substr(0, split); header.remove_prefix(split + 1);
        split = header.find(','); auto value = header.substr(0, split);
        if (name == "kEAI" && value == "1") return true;
        if (split == std::string_view::npos) break;
        header.remove_prefix(split + 1);
    }
    return false;
}
inline std::string stampHeader(std::string_view raw) {
    auto end = raw.find(';'); auto header = raw.substr(0, end);
    std::string out;
    while (!header.empty()) {
        auto split = header.find(','); if (split == std::string_view::npos) break;
        auto name = header.substr(0, split); header.remove_prefix(split + 1);
        split = header.find(','); auto value = header.substr(0, split);
        if (name != "kEAI") {
            if (!out.empty()) out += ',';
            out.append(name); out += ','; out.append(value);
        }
        if (split == std::string_view::npos) break;
        header.remove_prefix(split + 1);
    }
    if (!out.empty()) out += ',';
    out += "kEAI,1";
    if (end != std::string_view::npos) out.append(raw.substr(end)); else out += ';';
    return out;
}
// Each local copy has its own identity, independent of its displayed name.
std::string localIdentity(GJGameLevel* level, bool create = false);
bool bindLocalIdentity(GJGameLevel* level,std::string_view identity);
bool marked(GJGameLevel* level);
void mark(GJGameLevel* level);
std::string stampStored(std::string_view data);
}
