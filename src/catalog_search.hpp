#pragma once
#include <algorithm>
#include <charconv>
#include <cctype>
#include <string>
#include <unordered_map>
#include <vector>

namespace editorai::catalog {
inline std::string normalized(std::string const& text) {
    std::string out;
    for(unsigned char c:text) {
        if(std::isalnum(c))out+=char(std::tolower(c));
        else if(!out.empty()&&out.back()!=' ')out+=' ';
    }
    if(!out.empty()&&out.back()==' ')out.pop_back();
    return out;
}
struct Query {std::string phrase;std::vector<std::string> terms;int id=-1;};
inline Query query(std::string const& text) {
    Query q;q.phrase=normalized(text);
    if(!q.phrase.empty()) {
        int numeric=0;auto result=std::from_chars(q.phrase.data(),q.phrase.data()+q.phrase.size(),numeric);
        if(result.ec==std::errc()&&result.ptr==q.phrase.data()+q.phrase.size())q.id=numeric;
    }
    size_t begin=0;
    while(begin<q.phrase.size()&&q.terms.size()<12) {
        auto end=q.phrase.find(' ',begin);if(end==std::string::npos)end=q.phrase.size();
        auto term=q.phrase.substr(begin,end-begin);
        if(term=="leaves")term="leaf";
        else if(term.size()>3&&term.back()=='s'&&term[term.size()-2]!='s')term.pop_back();
        if(!term.empty()&&std::find(q.terms.begin(),q.terms.end(),term)==q.terms.end())q.terms.push_back(std::move(term));
        begin=end+1;
    }
    return q;
}
struct Hit {int id=0,score=0;std::string name;};
inline bool better(Hit const& a,Hit const& b) {
    if(a.score!=b.score)return a.score>b.score;
    if(a.name.size()!=b.name.size())return a.name.size()<b.name.size();
    return a.name<b.name;
}
// Multi-keyword queries match ANY keyword; matching all and matching the full
// phrase rank first. These are actual catalog names, not invented semantic tags.
// Alias deduplication preserves distinct-object capacity in the bounded result.
template<class Registry>
std::vector<Hit> search(Registry const& registry,Query const& q,size_t limit=30) {
    std::unordered_map<int,Hit> byId;
    if(q.phrase.empty())return {};
    for(auto const& [name,id]:registry) {
        if(name.starts_with("particle_"))continue;
        int score=0;
        if(q.id>=0) {if(id!=q.id)continue;score=2000;}
        else {
            auto text=normalized(name);size_t matched=0;
            for(auto const& word:q.terms)if(text.find(word)!=std::string::npos)++matched;
            if(!matched)continue;
            score=int(matched)*10+(matched==q.terms.size()?100:0)+(text.find(q.phrase)!=std::string::npos?1000:0);
        }
        Hit candidate{id,score,name};auto it=byId.find(id);
        if(it==byId.end()||better(candidate,it->second))byId[id]=std::move(candidate);
    }
    std::vector<Hit> hits;hits.reserve(byId.size());
    for(auto& [id,hit]:byId)hits.push_back(std::move(hit));
    std::sort(hits.begin(),hits.end(),better);if(hits.size()>limit)hits.resize(limit);
    return hits;
}
}
