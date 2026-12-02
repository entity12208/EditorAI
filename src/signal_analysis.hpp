#pragma once
#include <algorithm>
#include <vector>
namespace editorai::audio {
// Cache each onset correlation once; harmonic tempo candidates reuse it.
// Preserve the original exclusion of the last lag (one-sample correlation).
inline std::vector<double> correlations(const std::vector<float>& flux,int maxLag) {
    int limit=std::max(0,std::min(maxLag,int(flux.size())-2));
    std::vector<double> values(size_t(limit)+1,0.0);
    for(int lag=2;lag<=limit;++lag) {
        double sum=0;
        for(size_t i=0;i+size_t(lag)<flux.size();++i) sum+=flux[i]*flux[i+lag];
        values[lag]=sum/double(flux.size()-lag);
    }
    return values;
}
}
