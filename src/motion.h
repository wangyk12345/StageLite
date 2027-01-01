#pragma once
#include "perspective.h"

namespace motion {
constexpr UINT wake=WM_APP+33,frame=WM_APP+34;
constexpr UINT fallbackTimer=8;
inline LONGLONG ticks(){
    LARGE_INTEGER now{};QueryPerformanceCounter(&now);return now.QuadPart;
}
inline LONGLONG frequency(){
    static LONGLONG hz=[](){LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return f.QuadPart;}();
    return hz;
}
inline double elapsed(LONGLONG start,LONGLONG now,int ms){
    return clamp(double(now-start)*1000./(frequency()*ms),0.,1.);
}
// Closed-form springs: no velocity integration or dependency on frame count.
// Normalize the final sample to avoid snapping on a missed presentation.
inline double curve(double t,int style){
    if(t<=0||t>=1)return clamp(t,0.,1.);
    if(style==0)return 1.-std::pow(1.-t,3);
    if(style==2){
        auto response=[](double a){
            return 1.-std::exp(-7.*a)*(std::cos(5.*a)+1.4*std::sin(5.*a));
        };
        return response(t)/response(1.);
    }
    return (1.-(1.+8.*t)*std::exp(-8.*t))/(1.-9.*std::exp(-8.));
}

// One outstanding wake for the entire shelf. Only the UI thread touches
// the visual tree. The wait callback does nothing except post a message.
struct Clock {
    HWND host{};
    HANDLE timer{};
    PTP_WAIT wait{};
    bool pending=false;
    LONGLONG period=0,epoch=0;
    Clock()=default;
    Clock(const Clock&)=delete;
    ~Clock(){close();}
    void refresh(){
        DWM_TIMING_INFO info{};info.cbSize=sizeof info;
        if(SUCCEEDED(DwmGetCompositionTimingInfo(nullptr,&info))&&
           LONGLONG(info.qpcRefreshPeriod)>=frequency()/600&&LONGLONG(info.qpcRefreshPeriod)<=frequency()/20){
            period=info.qpcRefreshPeriod;epoch=info.qpcVBlank;
        }else{
            DEVMODE mode{};mode.dmSize=sizeof mode;
            DWORD hz=EnumDisplaySettings(nullptr,ENUM_CURRENT_SETTINGS,&mode)?mode.dmDisplayFrequency:0;
            period=frequency()/(hz>=20&&hz<=600?hz:60);epoch=ticks();
        }
    }
    static void CALLBACK signal(PTP_CALLBACK_INSTANCE,void* context,PTP_WAIT,TP_WAIT_RESULT){
        PostMessage((HWND)context,frame,0,0);
    }
    void init(HWND owner){
        host=owner;refresh();
        constexpr DWORD highResolution=2;
        timer=CreateWaitableTimerEx(nullptr,nullptr,highResolution,TIMER_MODIFY_STATE|SYNCHRONIZE);
        if(!timer)timer=CreateWaitableTimer(nullptr,FALSE,nullptr);
        if(timer)wait=CreateThreadpoolWait(signal,host,nullptr);
    }
    void close(){
        if(wait){
            SetThreadpoolWait(wait,nullptr,nullptr);WaitForThreadpoolWaitCallbacks(wait,TRUE);
            CloseThreadpoolWait(wait);wait=nullptr;
        }
        if(timer){CloseHandle(timer);timer=nullptr;}
        if(host)KillTimer(host,fallbackTimer);
        host=nullptr;pending=false;
    }
    void request(){
        if(!host||pending)return;
        pending=true;
        // Aim slightly before composition. Missed deadlines skip ahead
        // instead of queuing a burst of stale frames on a busy UI thread.
        auto phase=(ticks()-epoch+period/5)%period;
        auto delay=period-(phase+period)%period;
        if(delay<frequency()/2000)delay+=period;
        LARGE_INTEGER due{};due.QuadPart=-max(1LL,delay*10000000/frequency());
        if(wait&&SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE)){
            SetThreadpoolWait(wait,timer,nullptr);return;
        }
        if(!SetTimer(host,fallbackTimer,UINT(max(1LL,period*1000/frequency())),nullptr))
            PostMessage(host,frame,0,0);
    }
};

// Sample the projected plane into a short set of cubic Hermite segments.
// DComp evaluates them on its own clock, even while the UI thread is busy.
template<class MatrixAt>
bool submit(PerspectiveDevice& device,SharedPage& page,int ms,MatrixAt at){
    constexpr int segments=12;
    D3DMATRIX samples[segments+1]{};
    for(int k=0;k<=segments;k++)samples[k]=at(double(k)/segments);
    auto transform=page.transform.Get();
    if(!transform||FAILED(transform->SetMatrix(samples[0])))return false;
    double dt=ms/(1000.*segments);
    for(int row=0;row<4;row++)for(int col=0;col<4;col++){
        auto v=[&](int k){return double(samples[k].m[row][col]);};
        if(v(0)==v(segments)&&v(0)==v(segments/2))continue;
        ComPtr<IDCompositionAnimation> anim;
        if(FAILED(device.dcomp->CreateAnimation(anim.GetAddressOf())))return false;
        for(int k=0;k<segments;k++){
            double delta=v(k+1)-v(k);
            double a=k?(v(k+1)-v(k-1))*.5:delta;
            double b=k+1<segments?(v(k+2)-v(k))*.5:0;
            if(FAILED(anim->AddCubic(k*dt,float(v(k)),float(a/dt),
                    float((3*delta-2*a-b)/(dt*dt)),float((a+b-2*delta)/(dt*dt*dt)))))return false;
        }
        if(FAILED(anim->End(ms/1000.,float(v(segments))))||
           FAILED(transform->SetMatrixElement(row,col,anim.Get())))return false;
    }
    return SUCCEEDED(device.dcomp->Commit());
}
}
