#pragma once
#include <string>
#include <string_view>
#include <cmath>

namespace editorai::draft {
// GD playtesting can clear temporary blueprint editor-layer assignments.
// Compare every serialized property except editor-only layers (20 and 61).
// Ordering, coordinates, groups and gameplay/visual flags remain exact.
// The opaque local copy ID is bookkeeping, not gameplay or visual content.
inline std::string contentIdentity(std::string_view data) {
    auto headerEnd = data.find(';');
    if (headerEnd == std::string_view::npos) return std::string(data);
    std::string result;
    auto header=data.substr(0,headerEnd);size_t h=0;
    while(h<header.size()) {
        auto separator=header.find(',',h);if(separator==std::string_view::npos) {result+=header.substr(h);break;}
        auto next=header.find(',',separator+1);if(next==std::string_view::npos)next=header.size();
        if(header.substr(h,separator-h)!="kEAILocal") {
            if(!result.empty())result+=',';
            result+=header.substr(h,next-h);
        }
        h=next+1;
    }
    result+=';';
    size_t begin = headerEnd + 1;
    while (begin < data.size()) {
        auto end = data.find(';', begin);
        if (end == std::string_view::npos) end = data.size();
        auto object = data.substr(begin, end - begin);
        bool first = true;
        size_t at = 0;
        while (at < object.size()) {
            auto separator = object.find(',', at);
            if (separator == std::string_view::npos) { result += object.substr(at); break; }
            auto next = object.find(',', separator + 1);
            if (next == std::string_view::npos) next = object.size();
            auto key = object.substr(at, separator - at);
            if (key != "20" && key != "61") {
                if (!first) result += ',';
                result += object.substr(at, next - at);
                first = false;
            }
            at = next + 1;
        }
        if (end < data.size()) result += ';';
        begin = end + 1;
    }
    return result;
}
inline bool sameContent(std::string_view a, std::string_view b) {
    return !a.empty() && !b.empty() && contentIdentity(a) == contentIdentity(b);
}
// Used only to migrate old session targets lacking readable persistent IDs.
// Native sprite rotation quantization can change serialized angles by <0.05
// degrees. This tolerance NEVER qualifies a revision for gameplay replay.
inline bool sameTargetContent(std::string_view a,std::string_view b) {
    if(a.empty() || b.empty())return false;
    auto aa=contentIdentity(a),bb=contentIdentity(b);
    if(aa==bb)return true;
    auto headA=aa.find(';'),headB=bb.find(';');
    if(headA==std::string::npos || headB==std::string::npos || aa.substr(0,headA)!=bb.substr(0,headB))return false;
    std::string_view av(aa),bv(bb);av.remove_prefix(headA+1);bv.remove_prefix(headB+1);
    auto part=[](std::string_view& v,char delimiter) {
        auto end=v.find(delimiter);auto token=v.substr(0,end);
        if(end==std::string_view::npos)v={};else v.remove_prefix(end+1);
        return token;
    };
    while(!av.empty() || !bv.empty()) {
        if(av.empty() || bv.empty())return false;
        auto ao=part(av,';'),bo=part(bv,';');
        while(!ao.empty() || !bo.empty()) {
            if(ao.empty() || bo.empty())return false;
            auto ak=part(ao,','),bk=part(bo,',');if(ak!=bk || ao.empty() || bo.empty())return false;
            auto va=part(ao,','),vb=part(bo,',');if(va==vb)continue;
            if(ak!="6")return false;
            // Android libc++ does not provide floating from_chars. Native
            // angles are decimal; reject other spellings rather than guess.
            auto number=[](std::string_view v,float& out) {
                if(v.empty())return false;
                bool negative=v.front()=='-';
                if(v.front()=='-' || v.front()=='+')v.remove_prefix(1);
                bool dot=false,digit=false;double value=0,place=.1;
                for(char c:v) {
                    if(c=='.' && !dot) {dot=true;continue;}
                    if(c<'0' || c>'9')return false;
                    digit=true;
                    if(dot) {value+=(c-'0')*place;place*=.1;}else value=value*10+c-'0';
                }
                out=static_cast<float>(negative?-value:value);
                return digit && std::isfinite(out);
            };
            float x=0,y=0;
            if(!number(va,x) || !number(vb,y) || std::abs(x-y)>.05001f)return false;
        }
    }
    return true;
}
}
