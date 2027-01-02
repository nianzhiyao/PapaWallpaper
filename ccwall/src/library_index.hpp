#pragma once
#include "json.hpp"
#include <algorithm>
#include <map>
#include <set>
namespace cc {
// Preserve first-match order, including a replacement whose id or path changes.
template<class Exists> bool NormalizeLibrary(Json& rows, Exists exists) {
    std::map<std::string,std::set<size_t>> ids,paths;
    bool dirty=false;
    size_t count=0;
    for(size_t i=0;i<rows.a.size();++i){
        auto& row=rows.a[i];
        const auto id=row.Str("id",""),path=row.Str("localPath","");
        const auto& key=id.empty()?path:id;
        size_t at=count;
        auto find=[&](auto& index,const std::string& k){
            if(k.empty())return;
            auto it=index.find(k);
            if(it!=index.end()&&!it->second.empty())at=std::min(at,*it->second.begin());
        };
        find(ids,key);find(paths,key);find(paths,path);
        if(at<count){
            dirty=true;
            auto& prev=rows.a[at];
            if(row.Str("note","")!="原始文件" || prev.Str("note","")=="原始文件")continue;
            ids[prev.Str("id","")].erase(at);
            paths[prev.Str("localPath","")].erase(at);
        }else ++count;
        if(!path.empty()){
            bool missing=!exists(path);
            auto* prior=row.Get("missing");
            if(!prior||prior->type!=Json::BOOL||prior->b!=missing){
                row.SetB("missing",missing);dirty=true;
            }
        }
        if(!id.empty())ids[id].insert(at);
        if(!path.empty())paths[path].insert(at);
        if(at!=i)rows.a[at]=std::move(row);
    }
    rows.a.resize(count);
    return dirty;
}
}
