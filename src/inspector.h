#pragma once
#include "desktop.h"
#include "rail.h"

// Created only on demand. Display short executable names (no captions or
// document paths). Double check identity and eligibility after the menu closes.
struct InspectTarget {
    HWND window{};
    DWORD pid=0;
    wstring kind;
    bool valid()const{return window&&pid&&IsWindow(window)&&pidOf(window)==pid&&classOf(window)==kind;}
};
inline wstring inspectName(const WindowCheck& c){
    auto s=c.name.empty()?c.kind:c.name;
    for(auto& ch:s)if(ch==L'&'||ch<L' ')ch=L' ';
    if(s.size()>36)s=s.substr(0,33)+L"…";
    return s;
}
inline wstring windowState(Desktop& desk,const Rail& rail,const Options& opt,HWND w,const WindowCheck& c){
    auto i=desk.model.get(w);
    if(c.previewOnly&&i&&i->previewOnly&&i->available){
        if(i->dismissed)return L"预览已移出，点按可恢复";
        return i->group==desk.model.active?L"已在台前 · 管理员应用，仅预览":L"已加入 · 管理员应用，仅预览";
    }
    if(!c.allowed(true))return statusText(c.status);
    if(!i&&desk.rules.read(c.app)==Rule::Ignore)return L"已忽略，点按可恢复管理";
    if(i&&i->parent)return L"附属窗口，随主窗口一起切换";
    if(!i||!i->valid()||!i->available)return statusText(c.status);
    if(i->dismissed)return L"已从侧栏移出，点按可恢复";
    if(desk.suspended)return L"全屏期间已暂停侧栏";
    auto group=desk.model.group(i->group);
    if(i->group==desk.model.active){
        if(group.size()>1)return L"已在台前组，可在设置中切换为“逐个”";
        return L"已在台前，切到其他应用后显示预览";
    }
    if(!IsIconic(w))return L"已识别，窗口未响应最小化";
    for(auto& card:rail.cards)if(card->key==i->group){
        if(!card->pages[0].thumb)return L"已加入，系统未提供预览";
        if(group.size()>1)return L"已合并显示，可在设置中切换为“逐个”";
        return card->side==Left?L"已在左侧栏":L"已在右侧栏";
    }
    auto side=opt.sides==Both?i->side:opt.sides;
    if(!opt.recent||(desk.overlap()&side))
        return side==Left?L"侧栏隐藏，鼠标移到左边缘唤出":L"侧栏隐藏，鼠标移到右边缘唤出";
    return L"已加入，请在侧栏滚动查看";
}
inline HMENU makeInspector(Desktop& desk,const Rail& rail,const Options& opt,
                           vector<InspectTarget>& targets,UINT refresh,UINT first){
    auto sub=CreatePopupMenu();
    AppendMenu(sub,MF_STRING,refresh,L"重新检测窗口");
    AppendMenu(sub,MF_SEPARATOR,0,nullptr);
    vector<HWND> windows;
    EnumWindows([](HWND w,LPARAM p)->BOOL{
        if(IsWindowVisible(w))((vector<HWND>*)p)->push_back(w);
        return TRUE;
    },(LPARAM)&windows);
    for(auto w:windows){
        auto c=desk.inspect(w,nullptr,true);
        if(!c.pid||c.status==WindowStatus::Hidden||c.status==WindowStatus::System||
           c.status==WindowStatus::Inactive||c.status==WindowStatus::Unavailable||
           (width(c.area)<48||height(c.area)<40))continue;
        wstring label=inspectName(c)+L"  ·  "+windowState(desk,rail,opt,w,c);
        if(AppendMenu(sub,MF_STRING,first+UINT(targets.size()),label.c_str()))
            targets.push_back({w,c.pid,c.kind});
    }
    if(targets.empty())AppendMenu(sub,MF_STRING|MF_GRAYED,0,L"没有可检查的可见窗口");
    return sub;
}
inline wstring reportFor(const WindowCheck& c,const wstring& message,bool allow){
    wchar_t flags[80]{};
    swprintf(flags,80,L"0x%08lX   /   0x%08lX",c.style,c.ex);
    wstring note=inspectName(c)+L"\n"+message+L"\n\n窗口类　"+c.kind+L"\n窗口样式　"+flags;
    note+=L"\n尺寸　"+std::to_wstring(width(c.area))+L" × "+std::to_wstring(height(c.area));
    if(c.owner)note+=L"　·　有所属窗口";
    note+=L"\n\n按 Ctrl+C 可复制这份检查结果。";
    if(allow){
        if(c.status==WindowStatus::Tool)note+=L"\n工具窗口可能没有任务栏入口，请确认这是要管理的主窗口。";
        note+=L"\n\n本次启用期间，将此窗口加入台前调度并切换到它吗？";
    }
    return note;
}
