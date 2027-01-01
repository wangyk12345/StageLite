#pragma once
#include "model.h"

// Status shared by passive scanning and the on-demand window inspector. Never
// persist captions, process paths, window IDs or manual enrollment consent.
enum class WindowStatus {
    Ready, Custom, Tool, Owned, Dialog, System, Unavailable, Hidden, Secondary,
    Protected, Access, Elevated, Small, Fullscreen, Topmost, Inactive, Busy
};
struct WindowCheck {
    WindowStatus status=WindowStatus::Unavailable;
    DWORD pid=0,style=0,ex=0;
    wstring app,name,kind;
    HWND owner=nullptr;
    RECT area{};
    bool previewOnly=false;
    bool explicitOnly()const {return status==WindowStatus::Custom||status==WindowStatus::Tool;}
    bool allowed(bool consent=false)const {
        return status==WindowStatus::Ready||(consent&&explicitOnly());
    }
};
inline const wchar_t* statusText(WindowStatus state){
    switch(state){
    case WindowStatus::Ready:return L"可加入";
    case WindowStatus::Custom:return L"自绘或非标准窗口，可手动加入";
    case WindowStatus::Tool:return L"工具窗口，仅可手动加入";
    case WindowStatus::Owned:return L"附属窗口，请选择主窗口";
    case WindowStatus::Dialog:return L"对话框，请先关闭对话框";
    case WindowStatus::System:return L"系统界面，已跳过";
    case WindowStatus::Hidden:return L"已隐藏或不在当前桌面";
    case WindowStatus::Secondary:return L"不在主屏";
    case WindowStatus::Protected:return L"无法确认应用权限";
    case WindowStatus::Access:return L"系统不允许读取应用信息";
    case WindowStatus::Elevated:return L"权限高于轻台，点按查看兼容方式";
    case WindowStatus::Small:return L"窗口太小，请放大后再试";
    case WindowStatus::Fullscreen:return L"全屏窗口，请先退出全屏";
    case WindowStatus::Topmost:return L"已置顶，请先取消置顶";
    case WindowStatus::Inactive:return L"不可激活的辅助窗口";
    case WindowStatus::Busy:return L"窗口暂不可用，请先完成弹窗操作";
    default:return L"找不到这个窗口，请重新检查";
    }
}
inline bool isShellClass(const wstring& name){
    for(auto s:{L"Progman",L"WorkerW",L"Shell_TrayWnd",L"Shell_SecondaryTrayWnd",L"#32768",
                L"Windows.UI.Core.CoreWindow",L"TaskManagerWindow",L"Windows.UI.Composition.DesktopWindowContentBridge",
                L"MultitaskingViewFrame",L"ApplicationManager_ImmersiveShellWindow",L"tooltips_class32",
                L"TaskListThumbnailWnd",L"SysShadow",L"DirectUIHWND",L"XamlExplorerHostIslandWindow",
                L"NotifyIconOverflowWindow",L"TopLevelWindowForOverflowXamlIsland",L"DV2ControlHost",
                L"Windows.UI.Input.InputSite.WindowClass",L"ForegroundStaging",L"IME",L"MSCTFIME UI"})
        if(name==s)return true;
    return false;
}
inline bool isShellProcess(const wstring& name){
    for(auto s:{L"startmenuexperiencehost.exe",L"shellexperiencehost.exe",L"searchhost.exe",
                L"searchui.exe",L"searchapp.exe",L"textinputhost.exe",L"widgetservice.exe",
                L"widgets.exe",L"lockapp.exe",L"systemsettingsadminflows.exe",L"tabtip.exe",
                L"snippingtooloverlay.exe",L"ctfmon.exe",L"sihost.exe",L"winlogon.exe",L"logonui.exe"})
        if(name==s)return true;
    return false;
}
inline DWORD integrity(HANDLE process){
    HANDLE token=nullptr;
    if(!OpenProcessToken(process,TOKEN_QUERY,&token))return 0;
    alignas(TOKEN_MANDATORY_LABEL) BYTE buf[256]{};DWORD n=0,rid=0;
    if(GetTokenInformation(token,TokenIntegrityLevel,buf,sizeof buf,&n)){
        auto sid=((TOKEN_MANDATORY_LABEL*)buf)->Label.Sid;
        auto count=*GetSidSubAuthorityCount(sid);
        if(count)rid=*GetSidSubAuthority(sid,count-1);
    }
    CloseHandle(token);return rid;
}
inline WindowStatus permission(DWORD own,DWORD target){
    if(!own||!target)return WindowStatus::Protected;
    return target>own?WindowStatus::Elevated:WindowStatus::Ready;
}
inline bool sameDesktopUser(HANDLE process){
    struct User {
        alignas(TOKEN_USER) BYTE bytes[sizeof(TOKEN_USER)+SECURITY_MAX_SID_SIZE]{};
        PSID read(HANDLE p){
            HANDLE token=nullptr;
            if(!OpenProcessToken(p,TOKEN_QUERY,&token))return nullptr;
            DWORD n=0;
            BOOL ok=GetTokenInformation(token,TokenUser,bytes,sizeof bytes,&n);
            CloseHandle(token);
            if(!ok)return nullptr;
            return reinterpret_cast<TOKEN_USER*>(bytes)->User.Sid;
        }
    } ours,theirs;
    auto a=ours.read(GetCurrentProcess()),b=theirs.read(process);
    return a&&b&&EqualSid(a,b);
}
// A same-user elevated application can have a DWM preview without granting
// permission to park, position, tile or otherwise manage its window.
inline bool canPreviewElevated(const WindowCheck& c,DWORD own,DWORD target,bool sameUser){
    return c.status==WindowStatus::Ready&&own>=SECURITY_MANDATORY_MEDIUM_RID&&
        own<SECURITY_MANDATORY_HIGH_RID&&target==SECURITY_MANDATORY_HIGH_RID&&sameUser&&
        !c.owner&&c.kind!=L"#32770"&&!isShellClass(c.kind)&&!c.name.empty()&&!isShellProcess(c.name)&&
        (c.style&WS_MINIMIZEBOX)&&((c.style&WS_CAPTION)==WS_CAPTION||(c.ex&WS_EX_APPWINDOW))&&
        !(c.ex&(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TOPMOST|WS_EX_TRANSPARENT));
}
inline WindowStatus identify(HWND w,WindowCheck& c){
    HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,c.pid);
    if(!p)return WindowStatus::Access;
    static DWORD own=integrity(GetCurrentProcess());
    DWORD level=integrity(p);
    auto access=permission(own,level);
    wchar_t buffer[2048]{};DWORD count=2048;
    bool got=QueryFullProcessImageName(p,0,buffer,&count)!=FALSE;
    if(!got&&GetLastError()==ERROR_INSUFFICIENT_BUFFER){
        wstring longer(32768,0);count=DWORD(longer.size());
        if(QueryFullProcessImageName(p,0,longer.data(),&count)){
            longer.resize(count);c.app=std::move(longer);
        }
    }else if(got)c.app.assign(buffer,count);
    if(!c.app.empty()){
        CharLowerBuff(c.app.data(),DWORD(c.app.size()));
        c.name=c.app.substr(c.app.find_last_of(L"\\/")+1);
    }
    if(access==WindowStatus::Elevated&&level==SECURITY_MANDATORY_HIGH_RID)
        c.previewOnly=canPreviewElevated(c,own,level,sameDesktopUser(p));
    CloseHandle(p);
    if(access!=WindowStatus::Ready)return access;
    if(c.name.empty())return WindowStatus::Access;
    if(isShellProcess(c.name))return WindowStatus::System;
    if(c.name==L"applicationframehost.exe"||c.name==L"dllhost.exe"||c.name==L"rundll32.exe")
        c.app+=L"#"+std::to_wstring((uintptr_t)w);
#ifdef STAGELITE_QA
    c.app+=L"#"+std::to_wstring((uintptr_t)GetProp(w,L"FixtureApp"));
#endif
    return WindowStatus::Ready;
}
inline bool shellDesktop(HWND w){
    if(!w)return false;
    auto name=classOf(w);
    return w==GetShellWindow() || name==L"Progman" || name==L"WorkerW";
}
inline bool coversDisplay(HWND w,const Screen& s){
    if(!w||!IsWindowVisible(w)||IsIconic(w)||IsZoomed(w)||shellDesktop(w))return false;
    auto r=bounds(w);auto a=s.full;
    return r.left<=a.left && r.top<=a.top && r.right>=a.right && r.bottom>=a.bottom;
}
inline bool possibleMain(HWND w){
    if(!w||GetAncestor(w,GA_ROOT)!=w)return false;
    auto ex=GetWindowLongPtr(w,GWL_EXSTYLE);
    if(ex&(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TOPMOST))return false;
    auto owner=GetWindow(w,GW_OWNER);
    if(!owner||(ex&WS_EX_APPWINDOW))return true;
    // Keep the show-event fast path consistent with classify() for frameworks
    // which give a main frame an invisible owner in their own process.
    return (GetWindowLongPtr(w,GWL_STYLE)&WS_MINIMIZEBOX)&&
           !IsWindowVisible(owner)&&pidOf(owner)==pidOf(w);
}
// A minimize button is one signal, not a requirement. Unframed popups
// without clear application identity need foreground use or explicit consent.
inline WindowStatus classify(const WindowCheck& c,bool ownerShown,bool ownerSame,
                             bool titled,bool front,bool substantial){
    const auto ex=c.ex,style=c.style;
    if(isShellClass(c.kind))return WindowStatus::System;
    if((style&WS_CHILD)||(ex&WS_EX_NOACTIVATE))return WindowStatus::Inactive;
    if(ex&WS_EX_TOPMOST)return WindowStatus::Topmost;
    bool task=ex&WS_EX_APPWINDOW, framed=(style&WS_CAPTION)==WS_CAPTION;
    bool minimize=style&WS_MINIMIZEBOX,resizable=style&WS_THICKFRAME;
    if(c.kind==L"#32770"&&(!minimize||c.owner))return WindowStatus::Dialog;
    if(c.owner&&!task&&(ownerShown||!ownerSame))return WindowStatus::Owned;
    if(ex&WS_EX_TOOLWINDOW){
        if(c.owner||!substantial||!titled||(ex&WS_EX_TRANSPARENT))return WindowStatus::Inactive;
        return WindowStatus::Tool;
    }
    if(c.owner&&!task&&!minimize)return WindowStatus::Custom;
    if(task||minimize||resizable)return WindowStatus::Ready;
    if(framed&&(style&WS_SYSMENU)&&titled&&!(style&WS_POPUP))return WindowStatus::Ready;
    if(substantial&&titled&&front&&(style&WS_POPUP)&&
       !(ex&(WS_EX_TRANSPARENT|WS_EX_LAYERED|WS_EX_DLGMODALFRAME)))return WindowStatus::Ready;
    return WindowStatus::Custom;
}
