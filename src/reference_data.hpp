#pragma once
#include <charconv>
#include <string>
#include <string_view>
#include <algorithm>
#include <utility>
#include <vector>

// Native reference data.
namespace editorai::reference {
struct RuntimeSource {
    bool ok=false;std::string data,error;size_t removedStarts=0;
};
// Published gameplay ignores editor Start Position markers. A test-mode
// research copy must strip these markers before GD's deferred object setup,
// rather than accidentally beginning at the creator's last editor test point.
// Everything else, including the header and unknown properties, stays byte exact.
inline RuntimeSource runtimeSource(std::string_view raw) {
    RuntimeSource out;
    auto header=raw.find(';');
    if(raw.size()>24*1024*1024||header==raw.npos){out.error="Reference runtime source exceeds budget or lacks a native header.";return out;}
    out.data.reserve(raw.size());out.data.append(raw.substr(0,header+1));
    size_t at=header+1,records=0;
    while(at<raw.size()) {
        auto end=raw.find(';',at);if(end==raw.npos)end=raw.size();
        auto record=raw.substr(at,end-at);bool start=false;
        if(!record.empty()&&++records>250000){out.data.clear();out.error="Reference runtime source exceeds250000 records.";return out;}
        size_t field=0;
        while(field<record.size()) {
            auto middle=record.find(',',field);if(middle==record.npos)break;
            auto finish=record.find(',',middle+1);if(finish==record.npos)finish=record.size();
            if(record.substr(field,middle-field)=="1") {
                auto value=record.substr(middle+1,finish-middle-1);int id=0;
                auto parsed=std::from_chars(value.data(),value.data()+value.size(),id);
                start=parsed.ec==std::errc{}&&parsed.ptr==value.data()+value.size()&&id==31;
            }
            field=finish+1;
        }
        if(start)++out.removedStarts;
        else out.data.append(raw.substr(at,end-at+(end<raw.size()?1:0)));
        at=end+1;
    }
    out.ok=true;return out;
}
}

// Reference views.
namespace editorai::reference {
// Only engine-rendered PNGs enter this cache. It performs no fetches and keeps
// at most two bounded views; a consultant never inherits unbounded chat images.
struct View {std::string key,caption,image;};
class Views {
    std::vector<View> m_views;
public:
    bool remember(std::string key,std::string caption,std::string image) {
        if(key.empty()||key.size()>256||caption.size()>1200||image.empty()||image.size()>3600000)return false;
        std::erase_if(m_views,[&](auto const& v){return v.key==key;});
        if(m_views.size()==2)m_views.erase(m_views.begin());
        m_views.push_back({std::move(key),std::move(caption),std::move(image)});return true;
    }
    auto const& entries() const{return m_views;}
    void clear(){m_views.clear();}
};
// One latest native draft contact sheet, usable only for its exact revision.
// A failed/empty new capture clears the previous image even on the same draft.
class NativeDraftView {
    int m_revision=-1;
    View m_view;
public:
    bool remember(int revision,std::string caption,std::string image) {
        clear();
        if(revision<0||caption.size()>3000||image.empty()||image.size()>3600000)return false;
        m_revision=revision;m_view={"native-draft",std::move(caption),std::move(image)};return true;
    }
    View const* get(int revision) const {return revision>=0&&revision==m_revision?&m_view:nullptr;}
    void clear(){m_revision=-1;m_view={};}
};
}
