#pragma once
#include <algorithm>
#include <cstddef>
#include <vector>

namespace editorai::history {
// Keep conversation turns when short-lived tool activity fills the display log.
template<class Entries, class IsDialogue>
void reserveEntry(Entries& entries, std::size_t capacity, IsDialogue dialogue) {
    while (capacity && entries.size() >= capacity) {
        auto activity=std::find_if(entries.begin(),entries.end(),[&](auto const& e){return !dialogue(e);});
        entries.erase(activity==entries.end()?entries.begin():activity);
    }
}
template<class Entries, class IsVisible>
std::size_t visibleTail(Entries const& entries, std::size_t count, IsVisible visible) {
    std::size_t seen=0;
    for(std::size_t i=entries.size();i>0;--i)
        if(visible(entries[i-1]) && ++seen>count) return i;
    return 0;
}
}
