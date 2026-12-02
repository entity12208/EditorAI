#pragma once
#include <cctype>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <array>

// Duration request.
namespace editorai {
// An explicit duration in the user's brief takes precedence over the generic
// Short/Long preset. Only duration units qualify; object IDs and BPM do not.
inline std::optional<std::pair<float,float>> requestedDuration(std::string_view brief) {
    std::string text(brief);
    for(auto& c:text) c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    auto spaces=[&](size_t& at) {while(at<text.size() && std::isspace(static_cast<unsigned char>(text[at]))) ++at;};
    auto number=[&](size_t& at,float& value) {
        // Ordinary briefs often spell out short study lengths. Recognize a
        // bounded English integer, still requiring a duration unit below.
        static constexpr std::array<std::string_view,20> smallNumbers={"zero","one","two","three","four","five","six","seven","eight","nine","ten","eleven","twelve","thirteen","fourteen","fifteen","sixteen","seventeen","eighteen","nineteen"};
        static constexpr std::array<std::string_view,8> tens={"twenty","thirty","forty","fifty","sixty","seventy","eighty","ninety"};
        auto word=[&](size_t& pos)->int {
            size_t end=pos;while(end<text.size()&&std::isalpha(static_cast<unsigned char>(text[end])))++end;
            auto token=std::string_view(text).substr(pos,end-pos);
            for(size_t n=0;n<smallNumbers.size();++n)if(token==smallNumbers[n]){pos=end;return int(n);}
            for(size_t n=0;n<tens.size();++n)if(token==tens[n]){pos=end;return int(n+2)*10;}
            return -1;
        };
        if(at<text.size()&&std::isalpha(static_cast<unsigned char>(text[at]))) {
            int parsed=word(at);if(parsed<0)return false;
            if(parsed>=20) {
                size_t next=at;spaces(next);if(next<text.size()&&text[next]=='-')++next;spaces(next);
                int units=word(next);if(units>0&&units<10){parsed+=units;at=next;}
            }
            value=float(parsed);return true;
        }
        size_t begin=at;double parsed=0,place=.1;bool dot=false,digits=false;
        while(at<text.size()) {
            char c=text[at];
            if(c=='.') {if(dot)return false;dot=true;++at;continue;}
            if(c<'0' || c>'9')break;
            digits=true;
            if(dot) {parsed+=(c-'0')*place;place*=.1;}
            else parsed=parsed*10+(c-'0');
            ++at;
        }
        value=static_cast<float>(parsed);
        return at>begin && digits && std::isfinite(value);
    };
    for(size_t i=0;i<text.size();++i) {
        if(!std::isalnum(static_cast<unsigned char>(text[i])) ||
           (i && (std::isalnum(static_cast<unsigned char>(text[i-1])) || text[i-1]=='.' || text[i-1]=='-'))) continue;
        size_t at=i;float first=0,last=0;
        if(!number(at,first)) continue;
        last=first;spaces(at);
        // A hyphen can introduce a numeric range OR join a number to its unit
        // ("12-second"). Only consume a range when a second number follows.
        for(std::string_view separator:{"-","–","—","‑","to"}) {
            if(std::string_view(text).substr(at).starts_with(separator)) {
                size_t candidate=at+separator.size();spaces(candidate);float end=0;
                if(number(candidate,end)) {last=end;at=candidate;}
                break;
            }
        }
        spaces(at);
        for(std::string_view joiner:{"-","‑"})if(std::string_view(text).substr(at).starts_with(joiner)) {
            at+=joiner.size();spaces(at);break;
        }
        size_t start=at;
        while(at<text.size() && std::isalpha(static_cast<unsigned char>(text[at]))) ++at;
        auto unit=std::string_view(text).substr(start,at-start);
        float factor=0;
        if(unit=="s" || unit=="sec" || unit=="secs" || unit=="second" || unit=="seconds")factor=1;
        if(unit=="min" || unit=="mins" || unit=="minute" || unit=="minutes")factor=60;
        first*=factor;last*=factor;
        if(factor && first>=1 && last>=first && last<=1800) return std::pair{first,last};
    }
    return std::nullopt;
}
}

// Generation scope.
namespace editorai {
// Conservative recognition of an explicit bare-layout scope. Do not infer it
// merely from a request to prototype gameplay before decorating the full level.
inline bool requestsBareLayout(std::string_view brief) {
    std::string text;
    for(unsigned char c:brief) {
        char next=c=='-'?' ':char(std::tolower(c));
        if(std::isspace(static_cast<unsigned char>(next))) {
            if(!text.empty()&&text.back()!=' ')text+=' ';
        } else text+=next;
    }
    for(std::string_view later:{"then decorate","then fully decorate","then add art","then add decoration","followed by decoration","decorate afterward","decorate afterwards"})
        if(text.find(later)!=std::string::npos)return false;
    auto boundary=[&](size_t at){return at>=text.size()||!std::isalnum(static_cast<unsigned char>(text[at]));};
    for(std::string_view phrase:{"layout only","gameplay only","no scenery","no detailed scenery","without scenery","no decoration","without decoration","no art","without art","undecorated layout","do not add decoration","don't add decoration","do not add art","don't add art","no hazards or art","no hazards or decoration"}) {
        size_t from=0;
        while((from=text.find(phrase,from))!=std::string::npos) {
            size_t end=from+phrase.size();
            bool whole=(from==0||boundary(from-1))&&boundary(end);
            auto before=std::string_view(text).substr(0,from);
            bool negated=before.ends_with("not ")||before.ends_with("not a ")||before.ends_with("not make a ");
            bool artDirection=phrase=="no art"&&std::string_view(text).substr(end).starts_with(" direction");
            if(whole&&!negated&&!artDirection)return true;
            from=end;
        }
    }
    // Allow mode/style adjectives in an explicit bare-layout request without
    // interpreting unrelated "bare structures" as the whole level's scope.
    for(std::string_view prefix:{"bare","undecorated"}) {
        size_t from=0;
        while((from=text.find(prefix,from))!=std::string::npos) {
            size_t end=from+prefix.size();auto before=std::string_view(text).substr(0,from);
            bool whole=(from==0||boundary(from-1))&&boundary(end);
            bool negated=before.ends_with("not ")||before.ends_with("not a ")||before.ends_with("not make a ");
            if(whole&&!negated)for(int word=0;word<5;++word) {
                while(end<text.size()&&text[end]==' ')++end;
                size_t start=end;while(end<text.size()&&std::isalnum(static_cast<unsigned char>(text[end])))++end;
                auto token=std::string_view(text).substr(start,end-start);
                if(token=="layout"||token=="gameplay"||token=="prototype")return true;
                bool qualifier=false;
                for(auto allowed:{"flow","memory","normal","mini","cube","ship","ball","ufo","wave","robot","spider","swing","mixed","mode"})
                    if(token==allowed)qualifier=true;
                if(!qualifier)break;
            }
            from+=prefix.size();
        }
    }
    return false;
}
}
