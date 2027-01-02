#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>
#include <utility>

namespace cc::visibility {
struct Rect { long left,top,right,bottom; };
// Clip to the monitor work area, then union y intervals in each x strip.
// Overlapping windows count only once, including on negative-coordinate screens.
inline double Cover(const Rect& area, const std::vector<Rect>& windows) {
    if (area.left>=area.right || area.top>=area.bottom) return 0;
    std::vector<Rect> clipped;
    std::vector<long> edges;
    for (auto w:windows) {
        w.left=std::max(w.left,area.left); w.top=std::max(w.top,area.top);
        w.right=std::min(w.right,area.right); w.bottom=std::min(w.bottom,area.bottom);
        if(w.left>=w.right || w.top>=w.bottom) continue;
        if(w.left==area.left && w.top==area.top && w.right==area.right && w.bottom==area.bottom) return 1;
        edges.push_back(w.left); edges.push_back(w.right); clipped.push_back(w);
    }
    std::sort(edges.begin(),edges.end());
    std::vector<std::pair<long,long>> spans;
    double total=0;
    for(size_t i=1;i<edges.size();++i) {
        const long x=edges[i-1],end=edges[i];
        if(end==x) continue;
        spans.clear();
        for(auto w:clipped) if(w.left<=x && w.right>x) spans.emplace_back(w.top,w.bottom);
        std::sort(spans.begin(),spans.end());
        long cursor=area.top;
        for(auto [a,b]:spans) if(b>cursor) {
            total+=double(end-x)*(b-std::max(cursor,a));
            cursor=b;
        }
    }
    return total/(double(area.right-area.left)*(area.bottom-area.top));
}
struct Gate {
    bool covered=false,pending=false;
    uint64_t since=0;
    bool Update(double ratio,uint64_t now) {
        if(ratio<0.95) pending=false;
        if(ratio<=0.90) covered=false;
        if(!covered && ratio>=0.95) {
            if(!pending){pending=true;since=now;}
            if(now-since>=1000) covered=true;
        }
        return covered;
    }
};
}
