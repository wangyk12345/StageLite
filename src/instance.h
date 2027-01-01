#pragma once
#include "base.h"
#include "startup.h"
#include "discovery.h"

// One process per user session, including the previous version. No process is
// forcibly stopped. A successful hand-off waits for the previous manager's
// normal window restoration and hotkey cleanup before taking ownership.
namespace instance {
constexpr int majorVersion=3,revision=1000;
inline bool elevated(){return integrity(GetCurrentProcess())>=SECURITY_MANDATORY_HIGH_RID;}
inline bool sameExecutable(HANDLE process){
    wstring path(32768,0),ours=Startup::executable();
    DWORD n=DWORD(path.size());
    return !ours.empty()&&QueryFullProcessImageName(process,0,path.data(),&n)&&
           !_wcsicmp(ours.c_str(),path.c_str());
}
inline wstring adminArgs(DWORD pid){return L"--admin-session="+std::to_wstring(pid);}
inline void offerAdmin(HWND owner){
#ifndef STAGELITE_QA
    if(elevated())return;
    if(MessageBox(owner,L"轻台将请求 Windows 授权，以便管理 Clash Plus 等以管理员身份运行的应用。"
        L"\n\n切换时会还原窗口并清空临时分组。仅本次运行使用管理员权限，不会改变开机启动权限。"
        L"\n\n现在以管理员身份重新启动轻台吗？",brand,MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2|MB_TOPMOST)!=IDYES)return;
    auto path=Startup::executable(),args=adminArgs(GetCurrentProcessId());
    if(path.empty())return;
    SHELLEXECUTEINFO si{};si.cbSize=sizeof si;
    si.hwnd=owner;si.lpVerb=L"runas";si.lpFile=path.c_str();
    si.lpParameters=args.c_str();si.nShow=SW_SHOWNORMAL;si.fMask=SEE_MASK_NOASYNC|SEE_MASK_FLAG_NO_UI;
    if(!ShellExecuteEx(&si)&&GetLastError()!=ERROR_CANCELLED)
        MessageBox(owner,L"无法启动兼容模式，轻台仍按原来的权限运行。",brand,MB_ICONWARNING);
#else
    (void)owner;
#endif
}
constexpr auto name=L"Local\\StageLite.9D06E4C1";
constexpr auto control=L"StageLite.Background";
constexpr UINT inspect=WM_APP+72;
enum Field:WPARAM { Version=1,Enabled,ShelfMode,Angle,Rate,LeftCount,RightCount,DirectCount,Motion,Revision,OuterNear,
                   LimitedCount,LimitedCards,PinchEnabled,GlassEnabled,Administrator };
inline LRESULT ask(HWND host,Field field){
    DWORD_PTR answer=0;
    if(!host||!SendMessageTimeout(host,inspect,field,0,SMTO_BLOCK|SMTO_ABORTIFHUNG,1200,&answer))return 0;
    return LRESULT(answer);
}
inline bool knownPrevious(HANDLE process){
    wchar_t previous[2048]{},current[2048]{};
    DWORD n=2048;
    if(!QueryFullProcessImageName(process,0,previous,&n)||!GetModuleFileName(nullptr,current,2048))return false;
    auto slash=wcsrchr(current,L'\\');
    if(!slash)return false;
    slash[1]=0;
    for(auto exe:{L"StageLite.exe",L"StageLite-3D.exe",L"StageLite-2.1.exe",L"StageLite-2.2.exe",L"StageLite-2.3.exe"})
        if(_wcsicmp((wstring(current)+exe).c_str(),previous)==0)return true;
    return false;
}
struct Single {
    HANDLE handle=nullptr;
    ~Single(){if(handle)CloseHandle(handle);}
    bool acquire(const wchar_t* args,UINT showPanel){
        handle=CreateMutex(nullptr,FALSE,name);
        if(!handle)return false;
        if(GetLastError()!=ERROR_ALREADY_EXISTS)return true;
        CloseHandle(handle);handle=nullptr;
        if(args&&!wcscmp(args,Startup::args))return false;
        HWND old=FindWindow(control,brand);
        if(!old)return false;
        DWORD pid=pidOf(old);
        auto major=ask(old,Version);
        bool restart=args&&adminArgs(pid)==args&&elevated();
        if(!restart&&(major>majorVersion||(major==majorVersion&&ask(old,Revision)>=revision))){
            AllowSetForegroundWindow(pid);PostMessage(old,showPanel,0,0);return false;
        }
        HANDLE process=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        wstring requested=L"--upgrade="+std::to_wstring(pid);
        if(restart&&(!process||!sameExecutable(process)||integrity(process)!=SECURITY_MANDATORY_MEDIUM_RID)){
            if(process)CloseHandle(process);
            MessageBox(nullptr,L"未能确认原来的轻台进程。请先退出旧实例，再手动以管理员身份运行。",brand,MB_ICONWARNING);
            return false;
        }
        bool accepted=restart||(process&&args&&requested==args&&knownPrevious(process));
        if(!accepted&&process){
            accepted=MessageBox(nullptr,
                L"检测到旧版轻台正在运行。切换时会还原窗口并清空这次的临时分组，其他应用会保持打开。\n\n现在切换到新版吗？",
                brand,MB_YESNO|MB_ICONINFORMATION|MB_DEFBUTTON2)==IDYES;
        }
        if(!accepted){if(process)CloseHandle(process);return false;}
        bool closed=pidOf(old)==pid&&PostMessage(old,WM_CLOSE,0,0)&&
                    WaitForSingleObject(process,6000)==WAIT_OBJECT_0;
        CloseHandle(process);
        if(!closed){
            MessageBox(nullptr,L"旧版仍在运行。请先在旧版托盘菜单选择“退出并还原”，再启动新版。",brand,MB_OK|MB_ICONINFORMATION);
            return false;
        }
        DwmFlush();
        handle=CreateMutex(nullptr,FALSE,name);
        return handle&&GetLastError()!=ERROR_ALREADY_EXISTS;
    }
};
}
