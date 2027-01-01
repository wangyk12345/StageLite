#pragma once
#include "discovery.h"

#ifdef STAGELITE_QA
inline DWORD fixturePid=0;
#endif

inline Icon iconFor(HWND w,const wstring& path){
    HICON icon=nullptr;
    DWORD_PTR result=0;
    if(w&&SendMessageTimeout(w,WM_GETICON,ICON_BIG,0,SMTO_ABORTIFHUNG|SMTO_BLOCK,35,&result))
        icon=(HICON)result;
    if(!icon&&w)icon=(HICON)GetClassLongPtr(w,GCLP_HICON);
    HICON copy=icon?CopyIcon(icon):nullptr;
    if(!copy && !path.empty() && path.find(L":\\")!=wstring::npos){
        SHFILEINFO info{};
        if(SHGetFileInfo(path.c_str(),0,&info,sizeof info,SHGFI_ICON|SHGFI_LARGEICON))
            copy=info.hIcon;
    }
    if(!copy)copy=CopyIcon(LoadIcon(nullptr,IDI_APPLICATION));
    return Icon(copy,[](HICON h){if(h)DestroyIcon(h);});
}
struct Desktop {
    Screen screen;
    Model model;
    AppRules rules;
    bool suspended=false;
    bool inMove=false;
    bool permitted(HWND w)const{
#ifdef STAGELITE_QA
        return fixturePid!=0&&pidOf(w)==fixturePid;
#else
        return pidOf(w)!=GetCurrentProcessId();
#endif
    }
    bool local(HWND w)const{
        return MonitorFromWindow(w,MONITOR_DEFAULTTONULL)==screen.monitor;
    }
    WindowCheck inspect(HWND w,HWND front=nullptr,bool details=false)const{
        WindowCheck c;
        if(!w||!IsWindow(w)||!permitted(w)||!IsWindowVisible(w))return c;
        c.pid=pidOf(w);c.kind=classOf(w);
        c.style=DWORD(GetWindowLongPtr(w,GWL_STYLE));
        c.ex=DWORD(GetWindowLongPtr(w,GWL_EXSTYLE));
        c.owner=GetWindow(w,GW_OWNER);
        if(isShellClass(c.kind)||shellDesktop(w)){
            c.status=WindowStatus::System;return c;
        }
        if((c.ex&WS_EX_NOACTIVATE)||(c.style&WS_CHILD)){
            c.status=WindowStatus::Inactive;return c;
        }
        if(cloaked(w)){c.status=WindowStatus::Hidden;return c;}
        c.area=IsIconic(w)?screen.toScreen(placement(w).rcNormalPosition):bounds(w);
        bool large=width(c.area)>=screen.px(220)&&height(c.area)>=screen.px(120);
        if(!local(w))c.status=WindowStatus::Secondary;
        else if(width(c.area)<screen.px(128)||height(c.area)<screen.px(70))
            c.status=WindowStatus::Small;
        else if(coversDisplay(w,screen))c.status=WindowStatus::Fullscreen;
        else c.status=classify(c,c.owner&&IsWindowVisible(c.owner),c.owner&&pidOf(c.owner)==c.pid,
                               GetWindowTextLength(w)>0,front==w,large);
        // Only inspect other processes for actual candidates or an on-demand report.
        if(c.status==WindowStatus::Ready||details){
            auto access=identify(w,c);
            if(access!=WindowStatus::Ready)c.status=access;
            if((c.allowed(true)||c.previewOnly)&&(!IsWindowEnabled(w)||IsHungAppWindow(w))){
                c.status=WindowStatus::Busy;c.previewOnly=false;
            }
        }
        return c;
    }
    // Skip untracked intermediate owners (e.g. invisible framework hosts).
    Item* managedOwner(HWND w,DWORD pid){
        for(int n=0;n<64;++n){
            w=GetWindow(w,GW_OWNER);
            if(!w||pidOf(w)!=pid)break;
            if(auto i=model.get(w);i&&i->pid==pid&&i->available&&!i->previewOnly)return i;
        }
        return nullptr;
    }
    void linkOwners(){
        for(auto& i:model.items)if(i.available&&!i.previewOnly){
            auto parent=managedOwner(i.hwnd,i.pid);
            i.parent=parent?parent->hwnd:nullptr;
        }
        model.alignFamilies();
    }
    bool discover(HWND w,bool together,HWND front=nullptr,bool consent=false){
        auto c=inspect(w,front,consent);
        if((!c.allowed(consent)&&(!c.previewOnly||consent))||!c.pid||c.app.empty())return false;
        Item i;
        if(!c.previewOnly)i.rule=rules.read(c.app);
        if(i.rule==Rule::Ignore)return false;
        i.hwnd=w;i.pid=c.pid;i.title=titleOf(w);
        if(i.title.empty())i.title=c.name;
        i.original=placement(w);i.last=c.area;i.app=std::move(c.app);
        i.optedIn=consent;i.previewOnly=c.previewOnly;
        i.icon=iconFor(i.previewOnly?nullptr:w,i.app);
        if(!i.valid()||!IsWindowVisible(w)||!local(w))return false;
        i.maximized=IsZoomed(w)||(IsIconic(w)&&(i.original.flags&WPF_RESTORETOMAXIMIZED));
        // A framework can publish the owned frame first. Preserve its manual
        // placement when the owner finally becomes eligible for discovery.
        Item* prior=nullptr;
        if(!i.previewOnly){
            if(auto owner=managedOwner(w,i.pid))i.parent=owner->hwnd;
            if(!i.parent)for(auto& member:model.items){
                if(!member.available||member.previewOnly||member.pid!=i.pid)continue;
                HWND p=member.hwnd;
                for(int n=0;n<64&&(p=GetWindow(p,GW_OWNER))&&pidOf(p)==i.pid;++n){
                    if(p==w){prior=&member;break;}
                }
                if(prior)break;
            }
        }
        Group previous=prior?prior->group:0;
        model.add(std::move(i),together);
        if(previous){
            auto& added=model.items.back();
            added.group=previous;
            for(auto& member:model.items)if(&member!=&added&&member.group==previous){
                added.manual=member.manual;added.side=member.side;added.pinned=member.pinned;
                added.dismissed=member.dismissed;break;
            }
            linkOwners();
        }
        return true;
    }
    static bool retain(const Item& i){
        auto w=i.hwnd;
        auto ex=GetWindowLongPtr(w,GWL_EXSTYLE);
        if((ex&(WS_EX_NOACTIVATE|WS_EX_TOPMOST))||(GetWindowLongPtr(w,GWL_STYLE)&WS_CHILD))return false;
        if((ex&WS_EX_TOOLWINDOW)&&!i.optedIn)return false;
        HWND owner=GetWindow(w,GW_OWNER);
        return !owner||(ex&WS_EX_APPWINDOW)||(!IsWindowVisible(owner)&&pidOf(owner)==i.pid);
    }
    // Restoring a background window must not steal focus from the foreground app.
    void restore(Item& i,bool geometry){
        HWND w=i.hwnd;
        if(i.previewOnly||!i.valid()||!IsWindowVisible(w))return;
        bool iconic=IsIconic(w)!=FALSE;
        if(geometry&&i.changed && local(w)){
            auto p=i.original;
            p.flags=WPF_ASYNCWINDOWPLACEMENT;
            bool maximized=p.showCmd==SW_SHOWMAXIMIZED ||
                ((i.original.flags&WPF_RESTORETOMAXIMIZED)!=0);
            if(iconic&&!i.parked){
                p.showCmd=SW_SHOWMINNOACTIVE;
                if(maximized)p.flags|=WPF_RESTORETOMAXIMIZED;
            }else p.showCmd=maximized?SW_SHOWMAXIMIZED:SW_SHOWNOACTIVATE;
            SetWindowPlacement(w,&p);
        }else if(i.parked){
            ShowWindowAsync(w,i.maximized?SW_SHOWMAXIMIZED:SW_SHOWNOACTIVATE);
        }
        i.parked=false;
        if(geometry){i.changed=false;i.fitted=false;i.autoMax=false;}
    }
    bool setRule(const wstring& app,Rule rule,bool together){
        if(app.empty()||!rules.save(app,rule))return false;
        for(auto& i:model.items)if(i.app==app&&!i.previewOnly){
            i.rule=rule;
            if(rule==Rule::Ignore)restore(i,true);
            if(rule==Rule::KeepVisible&&i.parked)restore(i,false);
        }
        auto& v=model.items;
        v.erase(std::remove_if(v.begin(),v.end(),[](const Item& i){return i.rule==Rule::Ignore;}),v.end());
        scan(together);
        model.regroup(together);
        if(!model.active)model.select(visibleFirst());
        return true;
    }
    void release(){
        HWND prior=GetForegroundWindow();
        auto v=model.ordered();
        for(auto& i:model.items)if(!i.available||i.dismissed)restore(i,true);
        for(auto it=v.rbegin();it!=v.rend();++it)restore(**it,true);
        if(prior&&IsWindowVisible(prior)&&!IsIconic(prior)&&model.get(prior)&&!model.get(prior)->previewOnly)
            SetForegroundWindow(prior);
        model={};suspended=false;inMove=false;
    }
    void scan(bool together,HWND front=nullptr){
        auto& v=model.items;
        v.erase(std::remove_if(v.begin(),v.end(),[&](Item& i){
            if(!i.valid())return true;
            if(!IsWindowVisible(i.hwnd)){
                // Windows hides owned frames when the owner is minimized.
                // Do not treat this as a close or rediscover them as new apps.
                HWND p=i.hwnd;
                for(int n=0;i.parent&&n<64&&(p=GetWindow(p,GW_OWNER))&&pidOf(p)==i.pid;++n)
                    if(IsIconic(p))return false;
                return true;
            }
            if(!local(i.hwnd)){
                if(i.parked)restore(i,false);
                return true;
            }
            i.available=!cloaked(i.hwnd);
            if(!i.available)return false;
            if(!retain(i)){
                if(i.parked)restore(i,false);
                return true;
            }
            if(!IsIconic(i.hwnd)){
                if(!i.previewOnly||front==i.hwnd)i.dismissed=false;
                i.parked=false;
                i.last=bounds(i.hwnd);
                i.maximized=IsZoomed(i.hwnd);
            }
            wstring title=titleOf(i.hwnd);if(!title.empty())i.title=title;
            return false;
        }),v.end());
        vector<HWND> windows;
        EnumWindows([](HWND w,LPARAM data)->BOOL{
            if(IsWindowVisible(w))((vector<HWND>*)data)->push_back(w);
            return TRUE;
        },(LPARAM)&windows);
        // Some hosted windows are reported by a foreground event before
        // EnumWindows exposes the top-level handle.
        if(front&&GetAncestor(front,GA_ROOT)==front&&std::find(windows.begin(),windows.end(),front)==windows.end())
            windows.insert(windows.begin(),front);
        for(auto it=windows.rbegin();it!=windows.rend();++it){
            if(!model.get(*it))discover(*it,together,front);
        }
        linkOwners();
        auto current=model.get(model.focus);
        if(!current||!current->available){
            auto list=model.independent(model.active);
            model.select(list.empty()?nullptr:list.front());
        }
    }
    Item* foreground(HWND w){
        Item* i=model.get(w);
        if(!i)i=model.get(root(w));
        i=model.family(i);
        return i&&i->available&&!i->dismissed&&!IsIconic(i->hwnd)?i:nullptr;
    }
    Item* visibleFirst(){
        for(auto i:model.ordered())if(!i->parent&&IsWindowVisible(i->hwnd)&&!IsIconic(i->hwnd))return i;
        return nullptr;
    }
    void park(Item& i){
        HWND w=i.hwnd;
        if(i.parent||i.rule==Rule::KeepVisible||i.previewOnly||i.parked||!i.available||!i.valid()||IsIconic(w)||!IsWindowEnabled(w)||!IsWindowVisible(w))return;
        if((GetWindowLongPtr(w,GWL_EXSTYLE)&WS_EX_TOPMOST)||coversDisplay(w,screen))return;
        if(IsHungAppWindow(w))return;
        i.maximized=IsZoomed(w);i.last=bounds(w);
        // Keep taskbar and Alt+Tab entries, even if our process is terminated.
        i.parked=ShowWindowAsync(w,SW_SHOWMINNOACTIVE)!=FALSE;
    }
    void position(Item& i,RECT target){
        if(i.previewOnly||!i.valid()||!IsWindowEnabled(i.hwnd)||IsHungAppWindow(i.hwnd))return;
        auto p=placement(i.hwnd);
        p.flags=WPF_ASYNCWINDOWPLACEMENT;p.showCmd=SW_SHOWNOACTIVATE;
        p.rcNormalPosition=screen.toWork(target);
        if(SetWindowPlacement(i.hwnd,&p)){
            i.changed=true;i.parked=false;i.last=target;i.maximized=false;i.planned={};
        }
    }
    static RECT rebase(RECT box,RECT from,RECT to){
        auto convert=[](int pos,int oldStart,int oldSize,int start,int size){
            return start+MulDiv(pos-oldStart,size,max(1,oldSize));
        };
        int w=clamp(MulDiv(width(box),width(to),max(1,width(from))),1,max(1,width(to)));
        int h=clamp(MulDiv(height(box),height(to),max(1,height(from))),1,max(1,height(to)));
        int x=convert(box.left,from.left,width(from),to.left,width(to));
        int y=convert(box.top,from.top,height(from),to.top,height(to));
        return rect(clamp(x,int(to.left),int(to.right)-w),clamp(y,int(to.top),int(to.bottom)-h),w,h);
    }
    bool restorePlan(Item& i){
        if(IsRectEmpty(&i.planned)||!IsWindowEnabled(i.hwnd)||IsHungAppWindow(i.hwnd))return false;
        auto p=placement(i.hwnd);
        p.flags=WPF_ASYNCWINDOWPLACEMENT;
        p.showCmd=i.plannedMax?SW_SHOWMAXIMIZED:SW_SHOWNOACTIVATE;
        auto target=rebase(i.planned,i.savedWork,screen.work);
        if(!(GetWindowLongPtr(i.hwnd,GWL_STYLE)&WS_THICKFRAME)){
            auto current=screen.toScreen(p.rcNormalPosition);
            target=nearDrop(current,screen.work,{target.left+width(current)/2,target.top+height(current)/2});
        }
        p.rcNormalPosition=screen.toWork(target);
        if(!SetWindowPlacement(i.hwnd,&p))return false;
        i.changed=i.fitted=true;i.parked=i.autoMax=false;
        i.last=target;i.maximized=i.plannedMax;i.planned={};
        return true;
    }
    void reveal(Item& i,Options& options,int depth,bool explicitPick,POINT* drop=nullptr){
        HWND w=i.hwnd;
        if(i.previewOnly||!i.valid()||!IsWindowVisible(w))return;
        bool minimized=IsIconic(w);
        if(minimized&&!i.parked&&!explicitPick)return;
        if(drop)i.planned={};
        if(restorePlan(i))return;
        bool fresh=!i.fitted && options.fit;
        if((fresh||drop)&&IsWindowEnabled(w)){
            bool sizable=(GetWindowLongPtr(w,GWL_STYLE)&WS_THICKFRAME)!=0;
            auto area=screen.area(options.recent,options.sides);
            i.autoMax=(i.autoMax||i.maximized)&&sizable&&!drop;
            RECT target=centered(i.last,area,i.autoMax,sizable,screen.px(depth*18));
            if(drop) {
                if(sizable && width(target)>width(area)*.8)
                    target.right=target.left+int(width(area)*.65);
                target=nearDrop(target,area,*drop);
            }
            if(!EqualRect(&i.last,&target)||i.maximized||minimized)position(i,target);
            i.fitted=true;
        }else if(minimized||i.parked){
            ShowWindowAsync(w,i.maximized?SW_SHOWMAXIMIZED:SW_SHOWNOACTIVATE);
        }
        i.parked=false;
    }
    void arrange(Options& options,bool explicitPick=false,POINT* drop=nullptr){
        if(suspended||inMove)return;
        auto members=model.independent(model.active);
        for(auto& i:model.items)if(!i.dismissed&&i.group!=model.active)park(i);
        int n=0;
        for(auto it=members.rbegin();it!=members.rend();++it){
            auto& i=**it;
            reveal(i,options,n++%4,explicitPick,(i.hwnd==model.focus)?drop:nullptr);
        }
        if(explicitPick&&model.focus){
            auto w=model.focus;
            if(IsWindowEnabled(w))SetForegroundWindow(w);
            else if(auto popup=GetLastActivePopup(w))SetForegroundWindow(popup);
        }
    }
    Sides overlap() {
        Sides covered=0;
        for(auto i:model.group(model.active)){
            if(IsIconic(i->hwnd)||!IsWindowVisible(i->hwnd))continue;
            if(IsZoomed(i->hwnd))return Both;
            auto r=bounds(i->hwnd);
            if(r.left<screen.work.left+screen.lane()-screen.px(14))covered|=Left;
            if(r.right>screen.work.right-screen.lane()+screen.px(14))covered|=Right;
        }
        return covered;
    }
    void tile(const Options& opts){
        auto v=model.independent(model.active);int n=int(v.size());if(n<2)return;
        auto r=screen.area(opts.recent,opts.sides);int gap=screen.px(10);
        int cols=(int)std::ceil(std::sqrt(double(n))),rows=(n+cols-1)/cols;
        int h=(height(r)-(rows-1)*gap)/rows;
        for(int k=0;k<n;k++){
            int columns=min(cols,n-k/cols*cols);
            int w=(width(r)-(columns-1)*gap)/columns;
            auto box=rect(r.left+(k%cols)*(w+gap),r.top+(k/cols)*(h+gap),w,h);
            if(!(GetWindowLongPtr(v[k]->hwnd,GWL_STYLE)&WS_THICKFRAME))box=centered(v[k]->last,box,false,false);
            position(*v[k],box);v[k]->fitted=true;v[k]->autoMax=false;
        }
    }
};
