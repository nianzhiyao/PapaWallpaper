#pragma once
#include "playback.hpp"
#include <mpv/client.h>
namespace cc {
struct MpvCalls {
    int (*set)(void*,const char*,int,void*);
    int (*setText)(void*,const char*,const char*);
    int (*get)(void*,const char*,int,void*);
    char* (*getText)(void*,const char*);
    void (*release)(void*);
    int (*command)(void*,const char**);
    int (*async)(void*,unsigned long long,const char**);
};
class MpvPlayback final: public Playback {
    void* ctx;
    MpvCalls api;
public:
    MpvPlayback(void* handle,MpvCalls calls):ctx(handle),api(calls){}
    bool Load(const std::string& path) override {
        const char* cmd[]={"loadfile",path.c_str(),"replace",nullptr};
        if(api.async && api.async(ctx,0,cmd)>=0) return true;
        return api.command(ctx,cmd)>=0;
    }
    void SetAudio(double volume, bool muted, bool volumeChanged, bool muteChanged) {
        int flag = muted ? 1 : 0;
        // Apply a new level before unmuting, so stale volume never leaks through.
        if (muteChanged && muted) api.set(ctx, "mute", MPV_FORMAT_FLAG, &flag);
        if (volumeChanged) api.set(ctx, "volume", MPV_FORMAT_DOUBLE, &volume);
        if (muteChanged && !muted) api.set(ctx, "mute", MPV_FORMAT_FLAG, &flag);
    }
    void Apply(const PlaybackSettings& s) override {
        auto flag=[&](const char* key,bool value){int v=value?1:0;api.set(ctx,key,MPV_FORMAT_FLAG,&v);};
        auto number=[&](const char* key,double value){api.set(ctx,key,MPV_FORMAT_DOUBLE,&value);};
        flag("pause",s.paused);number("volume",s.volume);flag("mute",s.muted);
        number("speed",s.speed);number("brightness",s.brightness);number("contrast",s.contrast);
        number("saturation",s.saturation);number("hue",s.hue);
        api.setText(ctx,"panscan",s.fit=="cover"?"1.0":"0");
        api.setText(ctx,"keepaspect",s.fit=="stretch"?"no":"yes");
    }
    PlaybackStats Stats() const override {
        PlaybackStats result;
        auto read=[&](const char* key,std::string& out){
            if(char* p=api.getText(ctx,key)){out=p;api.release(p);}
        };
        read("video-codec",result.codec);read("hwdec-current",result.decoder);
        api.get(ctx,"estimated-vf-fps",MPV_FORMAT_DOUBLE,&result.fps);
        if(result.fps<=0) api.get(ctx,"container-fps",MPV_FORMAT_DOUBLE,&result.fps);
        return result;
    }
};
}
