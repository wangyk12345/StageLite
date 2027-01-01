#pragma once
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <gdiplus.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <memory>
#include <vector>
#include <array>
#include <cstdint>

using std::wstring;
using std::vector;
using std::min;
using std::max;
using std::clamp;
using std::lround;
namespace gp = Gdiplus;
inline HINSTANCE module;
// Stable Windows 11 DWM values, also usable with older MinGW-w64 headers.
// Unsupported attributes simply fail on older versions of Windows.
namespace backdrop {
constexpr DWORD darkMode=20,cornerPreference=33,systemType=38;
constexpr int none=1,transient=3;
}
inline constexpr wchar_t brand[] = L"轻台 · 台前调度";
inline constexpr wchar_t versionText[]=L"3.1.0";
inline int width(RECT r) { return r.right-r.left; }
inline int height(RECT r) { return r.bottom-r.top; }
inline RECT rect(int x,int y,int w,int h) {return {x,y,x+w,y+h};}
inline RECT bounds(HWND w) {RECT r{}; GetWindowRect(w,&r);return r;}
inline POINT mouse() {POINT p{}; GetCursorPos(&p);return p;}
inline bool inside(RECT r,POINT p) {return PtInRect(&r,p)!=0;}
inline int scaled(int value,int dpi) {return MulDiv(value,dpi,96);}
inline DWORD pidOf(HWND w){DWORD p=0; GetWindowThreadProcessId(w,&p);return p;}
inline wstring classOf(HWND w){wchar_t s[150]{};GetClassNameW(w,s,150);return s;}
inline wstring titleOf(HWND w){wchar_t s[320]{};GetWindowTextW(w,s,320);return s;}
inline HWND root(HWND w){return GetAncestor(w,GA_ROOTOWNER);}
inline bool cloaked(HWND w){
    DWORD c=0;
    return SUCCEEDED(DwmGetWindowAttribute(w,DWMWA_CLOAKED,&c,sizeof c)) && c;
}
inline WINDOWPLACEMENT placement(HWND w){
    WINDOWPLACEMENT p{};p.length=sizeof p;GetWindowPlacement(w,&p);return p;
}
inline void excludeFromPeek(HWND w){
    BOOL b=TRUE;
    DwmSetWindowAttribute(w,DWMWA_EXCLUDED_FROM_PEEK,&b,sizeof b);
    DwmSetWindowAttribute(w,DWMWA_TRANSITIONS_FORCEDISABLED,&b,sizeof b);
}
inline void registerType(const wchar_t *id,WNDPROC proc,HCURSOR cursor=nullptr,HBRUSH brush=nullptr){
    WNDCLASSEX wc{};wc.cbSize=sizeof wc;wc.lpfnWndProc=proc;wc.hInstance=module;
    wc.hCursor=cursor?cursor:LoadCursor(nullptr,IDC_ARROW);
    wc.lpszClassName=id;wc.hbrBackground=brush;
    wc.hIcon=LoadIcon(module,MAKEINTRESOURCE(1));
    RegisterClassEx(&wc);
}
// The same two bits describe the configured, covered and temporarily visible sides.
using Sides=unsigned;
constexpr Sides Left=1,Right=2,Both=Left|Right;
inline int sideIndex(Sides side){return side==Right?1:0;}
inline Sides otherSide(Sides side){return side==Right?Left:Right;}
inline int tiltAngle(int depth){return depth==1?24:depth==3?54:40;}
constexpr int speedMin=50,speedMax=200,speedStep=5;
inline int snapSpeed(int percent){
    percent=clamp(percent,speedMin,speedMax);
    return ((percent+speedStep/2)/speedStep)*speedStep;
}
inline wstring speedLabel(int percent){
    wstring s=std::to_wstring(percent/100);
    if(percent%100){
        s+=L".";s+=wchar_t(L'0'+(percent/10)%10);
        if(percent%10)s+=wchar_t(L'0'+percent%10);
    }
    return s+L"×";
}
struct Screen {
    HMONITOR monitor{};
    RECT work{},full{};
    int dpi=96;
    void read(){
        monitor=MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO m{};m.cbSize=sizeof m;GetMonitorInfo(monitor,&m);
        work=m.rcWork;full=m.rcMonitor;dpi=GetDpiForSystem();
    }
    int px(int x) const{return scaled(x,dpi);}
    int thumb() const{
        return min(clamp(int(width(work)*.103),px(124),px(184)),int(height(work)*.205));
    }
    int lane() const{return min(thumb()+px(40),max(1,width(work)/4));}
    int capacity(Sides sides=Left) const{
        int cap=clamp((height(work)-px(20))/(thumb()*73/100+px(38)),2,6);
        return sides==Both?min(cap,4):cap;
    }
    int pitch(Sides sides=Left) const{
        return min((height(work)-px(16))/capacity(sides),thumb()*84/100+px(46));
    }
    RECT area(bool recent,Sides sides=Left) const{
        RECT r=work;
        r.left+=recent&&(sides&Left)?lane():px(16);
        r.right-=recent&&(sides&Right)?lane():px(16);
        r.top+=px(16);r.bottom-=px(16);
        return r;
    }
    Sides edgeAt(POINT p,Sides sides,int reach) const{
        if(!inside(work,p))return 0;
        if((sides&Left)&&p.x<work.left+reach)return Left;
        if((sides&Right)&&p.x>=work.right-reach)return Right;
        return 0;
    }
    RECT toWork(RECT r) const{
        OffsetRect(&r,full.left-work.left,full.top-work.top);return r;
    }
    RECT toScreen(RECT r) const{
        OffsetRect(&r,work.left-full.left,work.top-full.top);return r;
    }
};
struct Options {
    bool recent=true, fit=true, together=true, desktop=true, motion=true,outerNear=true;
    bool glass=false,pinch=true;
    Sides sides=Both;
    int depth=2,speed=100,style=1,theme=0;
    int travelMs()const{return duration(style==0?120:style==2?360:240);}
    int hoverMs()const{return duration(style==0?105:style==2?260:175);}
    int duration(int normal) const{return MulDiv(normal,100,snapSpeed(speed));}
    wstring path;
    bool first=true;
    bool *option(int i) {
        switch(i){
        case 1:return &recent;case 2:return &fit;case 3:return &together;
        case 4:return &desktop;default:return &motion;
        }
    }
    void load(){
        wchar_t dir[MAX_PATH]{};
        if(FAILED(SHGetFolderPath(nullptr,CSIDL_LOCAL_APPDATA,nullptr,0,dir)))return;
        path=wstring(dir)+L"\\StageLite";
        CreateDirectory(path.c_str(),nullptr);path+=L"\\preferences.ini";
        readFile();
    }
    void readFile(){
        first=GetFileAttributes(path.c_str())==INVALID_FILE_ATTRIBUTES;
        for(int i=1;i<=5;i++) *option(i)=GetPrivateProfileInt(L"Stage",key(i),1,path.c_str())!=0;
        sides=GetPrivateProfileInt(L"Stage",L"Sides",0,path.c_str());
        if(sides<Left||sides>Both){sides=Both;first=true;}
        depth=int(GetPrivateProfileInt(L"Stage",L"Depth",2,path.c_str()));
        if(depth<1||depth>3)depth=2;
        outerNear=GetPrivateProfileInt(L"Stage",L"OuterNear",1,path.c_str())!=0;
        theme=int(GetPrivateProfileInt(L"Stage",L"Theme",0,path.c_str()));
        if(theme<0||theme>2)theme=0;
        glass=GetPrivateProfileInt(L"Stage",L"Glass",first?1:0,path.c_str())==1;
        pinch=GetPrivateProfileInt(L"Stage",L"Pinch",1,path.c_str())!=0;
        style=int(GetPrivateProfileInt(L"Stage",L"MotionStyle",1,path.c_str()));
        if(style<0||style>2)style=1;
        speed=int(GetPrivateProfileInt(L"Stage",L"Speed",100,path.c_str()));
        speed=speed>=speedMin&&speed<=speedMax?snapSpeed(speed):100;
    }
    static const wchar_t *key(int i){
        static const wchar_t *keys[]={L"",L"Recent",L"Center",L"GroupApp",L"Desktop",L"Animation"};
        return keys[i];
    }
    void save(){
        if(path.empty())return;
        for(int i=1;i<=5;i++)WritePrivateProfileString(L"Stage",key(i),*option(i)?L"1":L"0",path.c_str());
        WritePrivateProfileString(L"Stage",L"Sides",std::to_wstring(sides).c_str(),path.c_str());
        WritePrivateProfileString(L"Stage",L"Depth",std::to_wstring(depth).c_str(),path.c_str());
        WritePrivateProfileString(L"Stage",L"MotionStyle",std::to_wstring(style).c_str(),path.c_str());
        WritePrivateProfileString(L"Stage",L"Speed",std::to_wstring(speed).c_str(),path.c_str());
        WritePrivateProfileString(L"Stage",L"OuterNear",outerNear?L"1":L"0",path.c_str());
        WritePrivateProfileString(L"Stage",L"Theme",std::to_wstring(theme).c_str(),path.c_str());
        WritePrivateProfileString(L"Stage",L"Glass",glass?L"1":L"0",path.c_str());
        WritePrivateProfileString(L"Stage",L"Pinch",pinch?L"1":L"0",path.c_str());
    }
};
// Top-down, premultiplied BGRA store. Retained only while a frame is being painted.
struct Surface {
    int w,h;
    HDC dc=CreateCompatibleDC(nullptr);
    DWORD* pixels=nullptr;
    HBITMAP dib=nullptr;
    HGDIOBJ old=nullptr;
    Surface(int W,int H):w(W),h(H){
        BITMAPINFO bi{};auto& b=bi.bmiHeader;
        b.biSize=sizeof b;b.biWidth=w;b.biHeight=-h;b.biPlanes=1;b.biBitCount=32;
        dib=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,(void**)&pixels,nullptr,0);
        old=SelectObject(dc,dib);
    }
    Surface(const Surface&)=delete;
    ~Surface(){SelectObject(dc,old);DeleteObject(dib);DeleteDC(dc);}
    void present(HWND hwnd,int x,int y, BYTE opacity=255){
        POINT origin{x,y},zero{};SIZE size{w,h};
        BLENDFUNCTION blend{AC_SRC_OVER,0,opacity,AC_SRC_ALPHA};
        UpdateLayeredWindow(hwnd,nullptr,&origin,&size,dc,&zero,0,&blend,ULW_ALPHA);
    }
};
inline void roundPath(gp::GraphicsPath& path,float x,float y,float w,float h,float r){
    float d=min(2*r,min(w,h));
    path.AddArc(x,y,d,d,180,90);path.AddArc(x+w-d,y,d,d,270,90);
    path.AddArc(x+w-d,y+h-d,d,d,0,90);path.AddArc(x,y+h-d,d,d,90,90);
    path.CloseFigure();
}
inline void rounded(gp::Graphics& g,float x,float y,float w,float h,float r,DWORD color){
    gp::GraphicsPath p;roundPath(p,x,y,w,h,r);
    gp::SolidBrush b{gp::Color(color)};g.FillPath(&b,&p);
}
inline void mark(gp::Graphics& g,float x,float y,float size){
    auto saved=g.Save();g.TranslateTransform(x,y);g.ScaleTransform(size/64,size/64);
    gp::GraphicsPath base;roundPath(base,0,0,64,64,15);
    gp::LinearGradientBrush b(gp::Point(8,0),gp::Point(48,64),gp::Color(0xff50bcff),gp::Color(0xff3345d9));
    b.SetWrapMode(gp::WrapModeTileFlipXY);
    g.FillPath(&b,&base);
    for(int j=0;j<3;j++)rounded(g,8,13+j*14,10,10,2.3f,0xe5ffffff);
    rounded(g,23,13,33,38,5,0xffffffff);
    rounded(g,26,20,27,28,3,0xff729dff);
    g.Restore(saved);
}
