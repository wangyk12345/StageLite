#include "desktop.h"
#include "rail.h"
#include "workspace.h"
#include "panel.h"
#include "instance.h"
#include "inspector.h"
#include "updates.h"

constexpr UINT MSG_TRAY=WM_APP+23,MSG_OTHER=WM_APP+24;
constexpr UINT T_SYNC=1,T_RETRACT=2,T_SETTLE=3,T_DISPLAY=4,T_TRAY=5,T_FLIGHT=6,T_RECHECK=7;
enum : UINT { ACT_TOGGLE=10,ACT_RECENT,ACT_DETACH,ACT_DESKTOP,ACT_TILE,ACT_OPTIONS,
    ACT_EXIT,ACT_ADD,ACT_SPLIT,ACT_SELECT,ACT_FOCUS,ACT_MOVE,ACT_AUTO,ACT_RESCAN,ACT_DISMISS,ACT_GROUPS=100,
    ACT_RULE=90,ACT_WINDOW=2000,ACT_CHECK=12000 };
#ifdef STAGELITE_QA
constexpr auto controlType=L"StageLite.TestOwner";
#else
constexpr auto controlType=instance::control;
#endif

struct Manager {
    HWND host{};
    Desktop desk;
    Model& model=desk.model;
    Screen& frame=desk.screen;
    Rail rail;
    PinchGuard pinchGuard;
    Flight flight;
    motion::Clock clock;
    Options options;
    spaces::Library library;
    Panel panel;
    vector<HWINEVENTHOOK> hooks;
    HWINEVENTHOOK moveHook{};
    HWND watched{},pendingFocus{},moveSource{};
    UINT taskbarCreated{};
    bool enabled=false,ending=false,menuOpen=false,trayAdded=false;
    bool userDesktop=false,systemMotion=true,primaryKey=false,recentKey=false,detachKey=false;
    bool syncPending=false;
    ULONGLONG quietUntil=0;
    int trayRetries=0;
    static inline Manager* current{};
    void tray(bool add){
#ifndef STAGELITE_QA
        NOTIFYICONDATA data{};data.cbSize=sizeof data;data.hWnd=host;data.uID=1;
        data.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;data.uCallbackMessage=MSG_TRAY;
        data.hIcon=LoadIcon(module,MAKEINTRESOURCE(1));
        lstrcpyn(data.szTip,enabled?L"轻台 · 台前调度  |  已开启":L"轻台 · 台前调度  |  已暂停",128);
        if(!add){Shell_NotifyIcon(NIM_DELETE,&data);trayAdded=false;return;}
        trayAdded=Shell_NotifyIcon(trayAdded?NIM_MODIFY:NIM_ADD,&data)!=FALSE;
        if(!trayAdded&&++trayRetries<=4)SetTimer(host,T_TRAY,1800,nullptr);
#else
        (void)add;
#endif
    }
    void schedule(UINT delay=65){
        if(ending||!enabled||syncPending)return;
        syncPending=SetTimer(host,T_SYNC,delay,nullptr)!=0;
    }
    void revisit(){
        // Let splash screens, delayed titles, and initially tiny frames settle.
        // One deferred pass per burst of events, never an idle polling loop.
        if(enabled&&!ending)SetTimer(host,T_RECHECK,1250,nullptr);
    }
    static void CALLBACK event(HWINEVENTHOOK,DWORD e,HWND w,LONG obj,LONG child,DWORD,DWORD){
        auto a=current;
        if(!a||!a->enabled||a->ending)return;
        if(e==EVENT_SYSTEM_DESKTOPSWITCH){a->schedule(150);return;}
        if(!w||child!=CHILDID_SELF)return;
#ifdef STAGELITE_QA
        // After destroy the old HWND may no longer resolve to the fixture PID.
        if(!a->desk.permitted(w)&&!(e==EVENT_OBJECT_DESTROY&&a->model.get(w)))return;
#endif
        if(e==EVENT_SYSTEM_MOVESIZESTART){
            if(a->model.get(w)){a->desk.inMove=true;a->moveSource=w;}
            return;
        }
        if(e==EVENT_SYSTEM_MOVESIZEEND){
            if(w==a->moveSource){
                a->desk.inMove=false;a->moveSource=nullptr;
                auto i=a->model.get(w);auto p=mouse();
                auto edge=a->frame.edgeAt(p,a->options.sides,a->frame.lane()/2);
                if(i)i->autoMax=false;
                if(i&&i->group==a->model.active&&edge&&a->model.group(i->group).size()>1)
                    PostMessage(a->host,WM_COMMAND,MAKEWPARAM(ACT_DETACH,edge),(LPARAM)w);
                a->schedule();
            }
            return;
        }
        if(e==EVENT_SYSTEM_FOREGROUND){
            a->userDesktop=false;
            if(!a->model.get(w)&&possibleMain(w)&&!shellDesktop(w))a->revisit();
            if(a->options.desktop&&shellDesktop(w)&&a->model.active && GetTickCount64()>=a->quietUntil){
                POINT p=mouse();
                a->userDesktop=inside(a->frame.work,p)&&shellDesktop(GetAncestor(WindowFromPoint(p),GA_ROOT));
            }
            a->schedule(42);return;
        }
        if(e>=EVENT_OBJECT_CREATE){
            if(obj!=OBJID_WINDOW)return;
            if(e==EVENT_OBJECT_LOCATIONCHANGE){
                if(w==a->watched&&!a->desk.inMove)a->schedule(105);
                return;
            }
            if(e==EVENT_OBJECT_SHOW||e==EVENT_OBJECT_UNCLOAKED){
                if(!possibleMain(w)&&!a->model.get(w))return;
                if(!a->model.get(w))a->revisit();
            }else if(!a->model.get(w))return;
            if(e==EVENT_OBJECT_DESTROY&&w==a->moveSource){
                a->desk.inMove=false;a->moveSource=nullptr;
            }
        }
        a->schedule();
    }
    void watch(HWND window){
        if(watched==window)return;
        if(moveHook)UnhookWinEvent(moveHook);
        moveHook=nullptr;watched=window;
        if(watched){
            DWORD pid=0;DWORD tid=GetWindowThreadProcessId(watched,&pid);
            if(tid)moveHook=SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE,EVENT_OBJECT_LOCATIONCHANGE,
                nullptr,event,pid,tid,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
        }
    }
    void install(){
        auto add=[&](DWORD from,DWORD to){
            if(auto hook=SetWinEventHook(from,to,nullptr,event,0,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS))
                hooks.push_back(hook);
        };
        add(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND);
        add(EVENT_SYSTEM_MOVESIZESTART,EVENT_SYSTEM_MOVESIZEEND);
        add(EVENT_SYSTEM_MINIMIZESTART,EVENT_SYSTEM_MINIMIZEEND);
        add(EVENT_OBJECT_DESTROY,EVENT_OBJECT_HIDE);
        add(EVENT_OBJECT_CLOAKED,EVENT_OBJECT_UNCLOAKED);
        add(EVENT_SYSTEM_DESKTOPSWITCH,EVENT_SYSTEM_DESKTOPSWITCH);
    }
    void uninstall(){
        if(moveHook)UnhookWinEvent(moveHook);
        moveHook=nullptr;watched=nullptr;moveSource=nullptr;
        for(auto hook:hooks)UnhookWinEvent(hook);
        hooks.clear();
    }
    void redraw(){
        if(!enabled||desk.suspended)rail.hide();
        else{
            Sides hide=options.recent?desk.overlap():Both;
            rail.display(model,frame,options.motion&&systemMotion,hide,options);
            if(rail.revealed)SetTimer(host,T_RETRACT,360,nullptr);
            if(IsWindowVisible(panel.window))
                SetWindowPos(panel.window,HWND_TOPMOST,0,0,0,0,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE);
            watch(model.focus);
        }
        int windows=0;
        for(auto& i:model.items)if(i.available&&!i.dismissed)windows++;
        int sets=int(model.recent().size())+(model.active?1:0);
        if(panel.enabled!=enabled||panel.windows!=windows||panel.sets!=sets){
            panel.enabled=enabled;panel.windows=windows;panel.sets=sets;panel.refresh();
        }
    }
    void settledSoon(HWND focus=nullptr){
        pendingFocus=focus;
        quietUntil=GetTickCount64()+135;userDesktop=false;
        SetTimer(host,T_SETTLE,165,nullptr);
    }
    void apply(bool pick=false,POINT* destination=nullptr,bool preserveFlight=false){
        if(!preserveFlight)stopFlight();
        rail.rewind();
        desk.arrange(options,pick,destination);
        settledSoon(pick?model.focus:nullptr);redraw();
    }
    void sync(bool initial=false){
        if(!enabled||ending)return;
        if(menuOpen||rail.busy()||desk.inMove)return;
        if(!initial&&GetTickCount64()<quietUntil)return;
        HWND front=GetForegroundWindow();
#ifdef STAGELITE_QA
        if(!desk.permitted(front))front=nullptr;
#endif
        updateForeground(front,initial);
    }
    void updateForeground(HWND front,bool initial){
        if(coversDisplay(front,frame)){
            desk.suspended=true;stopFlight();rail.hide();watch(front);return;
        }
        bool resume=desk.suspended;desk.suspended=false;
        auto old=model.focus;Group was=model.active;
        desk.scan(options.together,front);
        Item* target=desk.foreground(front);
        if(userDesktop&&options.desktop&&shellDesktop(front)&&model.active){
            userDesktop=false;model.select(nullptr);apply();return;
        }
        userDesktop=false;
        if((initial||resume)&&!target)target=desk.visibleFirst();
        if(target){
            if(model.focus!=target->hwnd)model.select(target);
        }else if(model.active){
            auto m=model.independent(model.active);
            auto visible=std::find_if(m.begin(),m.end(),[](Item* i){return !IsIconic(i->hwnd);});
            if(visible==m.end())model.select(nullptr);
            else if(IsIconic(model.focus))model.select(*visible);
        }
        if(initial||resume||was!=model.active||old!=model.focus){
            if(model.active)apply();
            else {rail.rewind();redraw();}
        }else{
            // A new background window may have appeared without taking focus.
            bool newWindow=false;
            for(auto& i:model.items)if(i.available&&!i.previewOnly&&!i.dismissed&&!i.parked&&!IsIconic(i.hwnd)&&
                i.group!=model.active&&model.active&&!IsHungAppWindow(i.hwnd)&&IsWindowEnabled(i.hwnd)){
                desk.park(i);newWindow|=i.parked;
            }
            if(newWindow)settledSoon();
            redraw();
        }
    }
    void setEnabled(bool value){
        if(enabled==value)return;
        enabled=value;quietUntil=0;syncPending=false;pendingFocus=nullptr;userDesktop=false;
        library.bind(host,enabled);
        if(enabled){
            frame.read();install();sync(true);revisit();
#ifndef STAGELITE_QA
            recentKey=RegisterHotKey(host,ACT_RECENT,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,VK_OEM_3);
            detachKey=RegisterHotKey(host,ACT_DETACH,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,'G');
#endif
        }else{
            uninstall();stopFlight();rail.hide();
            for(UINT t:{T_SYNC,T_SETTLE,T_RETRACT,T_RECHECK})KillTimer(host,t);
            if(recentKey)UnregisterHotKey(host,ACT_RECENT);
            if(detachKey)UnregisterHotKey(host,ACT_DETACH);
            recentKey=detachKey=false;
            desk.release();
        }
        if(!ending){tray(true);redraw();}
    }
    void nextFrame(){
        clock.pending=false;
        auto now=motion::ticks();
        bool more=false;
        if(flight.view&&!flight.composed)more=flight.step(now);
        for(auto& card:rail.cards)if(card->moving){
            card->animate(now);more|=card->moving;
        }
        if(more)clock.request();
    }
    void stopFlight(){
        if(flight.view){KillTimer(host,T_FLIGHT);flight.clear();}
    }
    void choose(HWND w,bool add,POINT* dest=nullptr){
        auto i=model.get(w);
        if(!enabled||!i||!i->available||!i->valid()||desk.suspended)return;
        i=model.family(i);
        if(i->dismissed)model.returnApp(*i);
        if(i->previewOnly){
            // Only respond to an explicit switch. Let Windows decide whether
            // activation is allowed. Never send commands to the target app.
            if(add||dest||!IsWindowEnabled(w)||IsHungAppWindow(w))return;
            if(IsIconic(w)&&!ShowWindowAsync(w,SW_RESTORE)){
                MessageBox(host,L"Windows 未允许还原此管理员窗口。请从任务栏打开，"
                              L"或在“通用与外观”中选择“兼容管理员应用”。",brand,MB_ICONINFORMATION|MB_TOPMOST);
                redraw();return;
            }
            SetForegroundWindow(w);schedule(160);revisit();return;
        }
        if(auto active=model.get(model.focus);add&&active&&active->previewOnly)return;
        HWND previous=model.focus;Group before=model.active;
        bool zoom=options.motion&&systemMotion&&!add&&before&&i->group!=before&&
            !rail.cards.empty()&&previous&&!IsIconic(previous)&&IsWindowVisible(previous);
        RECT origin=zoom?bounds(previous):RECT{};
        if(add&&model.active&&model.active!=i->group)model.merge(i->group,model.active);
        bool returning=zoom&&flight.source==i->hwnd;
        model.select(i);apply(true,dest,returning);
        if(returning)KillTimer(host,T_FLIGHT);
        if(!zoom)return;
        bool began=returning?flight.reverse():flight.begin(rail,previous,before,origin,options);
        if(began){
            if(!flight.composed)clock.request();
            else if(!SetTimer(host,T_FLIGHT,flight.duration,nullptr))flight.clear();
        }else if(returning)stopFlight();
    }
    bool dismiss(HWND w){
        auto i=model.get(w);
        if(!enabled||ending||desk.suspended||menuOpen||rail.busy()||!i||!i->valid()||
           (!i->previewOnly&&!IsIconic(w))||!model.dismiss(w))return false;
        stopFlight();redraw();return true;
    }
    bool pinchAt(HWND overlay,HWND lead,HWND underCursor){
        if(!options.pinch||rail.busy()||menuOpen)return false;
        auto match=std::find_if(rail.cards.begin(),rail.cards.end(),[&](auto& c){
            return c->overlay==overlay&&c->lead==lead&&c->owns(underCursor);
        });
        if(match==rail.cards.end()||!pinchGuard.accept(GetTickCount64()))return false;
        return dismiss(lead);
    }
    void transfer(HWND w,Sides edge){
        auto i=model.get(w);
        if(!i||!i->available||options.sides!=Both||edge>Right||i->group==model.active)return;
        i->when=++model.clock;
        model.assign(i->group,edge,edge!=0);
        rail.rewind();
        if(edge&&(!options.recent||(desk.overlap()&edge)))rail.revealed=edge;
        redraw();
    }
    void detach(HWND w,Sides edge=0){
        auto i=model.get(w?w:model.focus);
        if(!i||!i->available||model.group(i->group).size()<2)return;
        bool onStage=i->group==model.active;
        if(!model.detach(i))return;
        if(edge&&options.sides==Both)model.assign(i->group,edge,true);
        if(onStage)apply(true);else redraw();
    }
    HMENU styleMenu(){
        HMENU style=CreatePopupMenu();
        AppendMenu(style,MF_STRING,STYLE_FIRST,L"极速     120 ms");
        AppendMenu(style,MF_STRING,STYLE_FIRST+1,L"自然     240 ms");
        AppendMenu(style,MF_STRING,STYLE_FIRST+2,L"灵动     360 ms");
        CheckMenuRadioItem(style,STYLE_FIRST,STYLE_FIRST+2,STYLE_FIRST+options.style,MF_BYCOMMAND);
        return style;
    }
    void option(int idx){
        if(idx>=THEME_FIRST&&idx<THEME_FIRST+3){
            options.theme=idx-THEME_FIRST;options.save();panel.setTheme();return;
        }
        if(idx==SPACE_MENU||idx==STYLE_MENU){
            if(menuOpen||(!enabled&&idx==SPACE_MENU))return;
            auto m=idx==STYLE_MENU?styleMenu():library.menu(model.active&&!desk.suspended);
            if(panel.gpu&&IsWindowVisible(panel.window)){
                panel.sheet.begin(m,idx==SPACE_MENU);
                if(panel.keyboard)panel.sheet.step(1);
                panel.lift.target=0;panel.wake();return;
            }
            RECT r=bounds(panel.window);
            int x=r.left+scaled(idx==STYLE_MENU?65:198,panel.dpi);
            int y=r.top+scaled(idx==STYLE_MENU?616:38,panel.dpi);
            menuOpen=true;
            UINT id=TrackPopupMenuEx(m,TPM_RETURNCMD|TPM_NONOTIFY,x,y,panel.window,nullptr);
            DestroyMenu(m);menuOpen=false;
            if(id)command(id);
            schedule();return;
        }
        if(idx==0){setEnabled(!enabled);return;}
        if(idx==6){PostMessage(host,WM_CLOSE,0,0);return;}
        if(idx==OPT_GLASS||idx==OPT_PINCH){
            if(idx==OPT_GLASS){options.glass=!options.glass;panel.material();}
            else {options.pinch=!options.pinch;pinchGuard={};}
            options.save();redraw();panel.refresh();return;
        }
        if(idx==OPT_STARTUP){
            bool want=panel.startup.state()!=Startup::State::On;
            bool changed=panel.startup.set(want);
            panel.login=panel.startup.state();panel.refresh();
#ifndef STAGELITE_QA
            if(!changed)MessageBox(host,L"未能更改开机自启动。请检查当前用户的启动文件夹和轻台快捷方式。",
                brand,MB_ICONWARNING|MB_TOPMOST);
#else
            (void)changed;
#endif
            return;
        }
        if(idx==OPT_ADMIN){
            if(!panel.admin)instance::offerAdmin(host);
            return;
        }
        if(idx==OPT_UPDATE){
            if(panel.checking)return;
            panel.checking=true;panel.refresh();
            if(!updates::begin(host))PostMessage(host,updates::complete,0,updates::offline);
            return;
        }
        if(idx==DIRECTION_FIRST||idx==DIRECTION_FIRST+1){
            options.outerNear=idx==DIRECTION_FIRST;
            stopFlight();options.save();redraw();panel.refresh();return;
        }
        if(idx>=SPEED_BASE+speedMin&&idx<=SPEED_BASE+speedMax){
            int next=snapSpeed(idx-SPEED_BASE);
            if(next!=options.speed){
                options.speed=next;options.save();
                for(auto& c:rail.cards)c->duration=options.hoverMs();
            }
            panel.refresh();return;
        }
        if(idx>=POSITION_FIRST&&idx<POSITION_FIRST+3){
            Sides next=sideChoices[idx-POSITION_FIRST];
            if(next!=options.sides){
                options.sides=next;options.save();
                if(enabled){
                    rail.revealed=0;
                    for(auto& i:model.items)i.fitted=false;
                    apply();
                }
            }
            panel.refresh();return;
        }
        if(idx>=ANGLE_FIRST&&idx<ANGLE_FIRST+3){
            options.depth=idx-ANGLE_FIRST+1;
            options.save();redraw();panel.refresh();return;
        }
        if(idx<1||idx>5)return;
        bool& val=*options.option(idx);val=!val;
        options.save();
        if(enabled){
            if(idx==1||idx==2){
                for(auto& i:model.items){
                    i.fitted=false;
                    if(idx==2&&!val&&i.available&&i.changed){
                        if(i.parked||IsIconic(i.hwnd)){
                            auto p=i.original;
                            p.flags=WPF_ASYNCWINDOWPLACEMENT|(i.original.showCmd==SW_SHOWMAXIMIZED?WPF_RESTORETOMAXIMIZED:0);
                            p.showCmd=SW_SHOWMINNOACTIVE;
                            SetWindowPlacement(i.hwnd,&p);i.changed=false;
                            i.maximized=(p.flags&WPF_RESTORETOMAXIMIZED)!=0;
                        }else desk.restore(i,true);
                    }
                }
                rail.revealed=0;apply();
            }else if(idx==3){
                model.regroup(val);apply();
            }else {
                if(!options.motion)stopFlight();
                redraw();
            }
        }
        panel.refresh();
    }
    void workspace(UINT cmd){
        using namespace spaces;
        auto notice=[&](const wchar_t* msg){
            MessageBox(host,msg,L"轻台 · 工作空间",MB_TOPMOST|MB_ICONINFORMATION);
        };
        auto confirm=[&](const wstring& msg){
            return MessageBox(host,msg.c_str(),L"轻台 · 工作空间",
                MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION|MB_TOPMOST)==IDYES;
        };
        bool fresh=cmd==saveGroup||cmd==saveAll;
        int n=fresh?library.freeSlot():int(cmd-open)%10;
        if(n<0||n>=spaces::count||library.folder.empty())return;
        auto& slot=library.slots[n];
        if(!fresh&&slot.rows.empty())return;
        auto path=library.file(n);
        if(cmd==erase+n){
            if(!confirm(wstring(L"删除工作空间「")+slot.header.name+L"」？已打开的窗口不会关闭。"))return;
            if(DeleteFile(path.c_str())||GetLastError()==ERROR_FILE_NOT_FOUND)slot={};
            else notice(L"删除失败，请检查文件权限。");
            return;
        }
        if(desk.suspended||desk.inMove||rail.busy())return;
        desk.scan(options.together);
        if(cmd==spaces::open+n){
            vector<Item*> match;
            auto pick=[&](size_t k,const Row& r,const vector<Item*>& choices,Item*& selected){
                auto m=CreatePopupMenu();
                auto title=L"第 "+std::to_wstring(k+1)+L" 个窗口  ·  "+
                           std::to_wstring(width(r.box))+L" × "+std::to_wstring(height(r.box))+
                           L"  ·  请选择对应窗口";
                AppendMenu(m,MF_STRING|MF_GRAYED,0,title.c_str());
                for(size_t j=0;j<choices.size();++j)
                    AppendMenu(m,MF_STRING,1+j,menuLabel(choices[j]).c_str());
                AppendMenu(m,MF_SEPARATOR,0,nullptr);
                AppendMenu(m,MF_STRING,choices.size()+1,L"跳过此窗口");
                POINT p=mouse();SetForegroundWindow(host);
                UINT id=TrackPopupMenuEx(m,TPM_RETURNCMD|TPM_NONOTIFY,p.x,p.y,host,nullptr);
                DestroyMenu(m);
                if(id&&id<=choices.size())selected=choices[id-1];
                return id!=0;
            };
            if(!slot.resolve(desk,match,pick))return;
            size_t missing=std::count(match.begin(),match.end(),nullptr);
            bool found=false;
            for(size_t j=0;j<match.size();j++)if(match[j]&&!slot.rows[j].group)found=true;
            if(!found){notice(L"没有找到保存时的台前窗口。请先打开对应应用，再恢复工作空间。");return;}
            if(missing&&!confirm(L"有 "+std::to_wstring(missing)+L" 个窗口未匹配。只恢复其余窗口吗？"))return;
            if(ending||!enabled)return;
            if(slot.stage(desk,match))apply(true);
            else notice(L"窗口状态发生了变化，请重新选择工作空间。");
            return;
        }
        Layout draft=slot;
        if(cmd!=spaces::rename+n){
            if(!fresh&&!confirm(wstring(L"覆盖工作空间「")+slot.header.name+L"」的布局？"))return;
            if(!draft.capture(desk,fresh?cmd==saveAll:slot.header.all)){
                notice(L"无法保存。请确保台前有可管理的窗口，每个工作空间最多保存 128 个窗口。");return;
            }
        }
        if(fresh||cmd==spaces::rename+n){
            if(fresh)lstrcpyn(draft.header.name,(L"工作空间 "+std::to_wstring(n+1)).c_str(),33);
            if(DialogBoxParam(module,MAKEINTRESOURCE(101),host,spaces::nameProc,(LPARAM)draft.header.name)!=IDOK)return;
        }
        if(draft.write(path))slot=std::move(draft);
        else notice(L"保存失败。请检查名称和本地存储权限，原有布局未被覆盖。");
    }
    void command(UINT cmd,HWND source=nullptr){
        if(cmd==spaces::saveGroup||cmd==spaces::saveAll||(cmd>=spaces::open&&cmd<spaces::rename+spaces::count)){
            if(enabled&&!ending&&!menuOpen){
                menuOpen=true;workspace(cmd);menuOpen=false;
                library.bind(host,enabled);schedule();
            }
            return;
        }
        if(cmd>=THEME_FIRST&&cmd<THEME_FIRST+3){option(int(cmd));return;}
        if(cmd>=STYLE_FIRST&&cmd<=STYLE_FIRST+2){
            options.style=int(cmd-STYLE_FIRST);options.save();stopFlight();redraw();panel.refresh();return;
        }
        if(cmd>=OPT_GLASS&&cmd<=OPT_UPDATE){option(int(cmd));return;}
        if((cmd>=POSITION_FIRST&&cmd<POSITION_FIRST+3)||(cmd>=ANGLE_FIRST&&cmd<ANGLE_FIRST+3)||
           (cmd>=DIRECTION_FIRST&&cmd<DIRECTION_FIRST+2)){
            option(int(cmd));return;
        }
        switch(cmd){
        case ACT_TOGGLE:setEnabled(!enabled);break;
        case ACT_RECENT:{
            auto v=model.recent();if(!v.empty())choose(model.independent(v.front()).front()->hwnd,false);
            break;
        }
        case ACT_DETACH:detach(source);break;
        case ACT_TILE:desk.tile(options);settledSoon();break;
        case ACT_DESKTOP:
            if(model.active){model.select(nullptr);apply();}else command(ACT_RECENT);
            break;
        case ACT_OPTIONS:panel.open(frame);break;
        case ACT_RESCAN:revisit();sync(true);break;
        case ACT_EXIT:PostMessage(host,WM_CLOSE,0,0);break;
        case ACT_ADD:choose(source,true);break;
        case ACT_DISMISS:dismiss(source);break;
        case ACT_MOVE:if(auto i=model.get(source))transfer(source,otherSide(i->side));break;
        case ACT_AUTO:transfer(source,0);break;
        case ACT_SPLIT:
            if(auto i=model.get(source)){model.split(i->group);apply();}
            break;
        case ACT_SELECT:choose(source,false);break;
        case ACT_FOCUS:if(model.focus)choose(model.focus,false);break;
        }
    }
    static wstring menuLabel(Item* i){
        auto s=i->title.substr(0,52);
        if(i->title.size()>52)s+=L"…";
        for(auto& c:s)if(c==L'&'||c==L'\t'||c==L'\n'||c==L'\r')c=L' ';
        return s;
    }
    bool tryEnroll(const InspectTarget& target){
        if(!enabled||ending||desk.suspended||!target.valid())return false;
        auto w=target.window;
        if(model.get(w)||!desk.discover(w,options.together,nullptr,true))return false;
        choose(w,false);
        return true;
    }
    void setRule(wstring app,Rule rule){
        if(desk.setRule(app,rule,options.together)){
            if(model.active)apply();else redraw();
        }else MessageBox(host,L"无法写入应用规则，请检查配置文件权限。",brand,MB_ICONWARNING);
    }
    void explain(const InspectTarget& target){
        if(!target.valid())return;
        auto w=target.window;
        auto c=desk.inspect(w,nullptr,true);
        if(auto item=model.get(w);item&&item->dismissed&&(c.allowed(true)||c.previewOnly)&&!desk.suspended){
            choose(w,false);return;
        }
        if(c.allowed(true)&&!model.get(w)&&desk.rules.read(c.app)==Rule::Ignore){
            menuOpen=true;
            auto result=MessageBox(host,(L"取消忽略 "+inspectName(c)+L"，恢复默认调度规则吗？").c_str(),
                                   brand,MB_TOPMOST|MB_YESNO|MB_ICONQUESTION);
            menuOpen=false;
            if(result==IDYES&&enabled&&target.valid())setRule(c.app,Rule::Default);
            return;
        }
        bool offer=enabled&&!desk.suspended&&c.allowed(true)&&!model.get(w);
        bool elevated=enabled&&!panel.admin&&c.status==WindowStatus::Elevated;
        auto msg=reportFor(c,windowState(desk,rail,options,w,c),offer);
        if(elevated){
            if(c.previewOnly)msg+=L"\n\n普通权限下可显示预览并请求切换，轻台不会自动最小化或调整此窗口。";
            msg+=L"\n\n完整管理可用普通权限重新打开目标应用，或让轻台本次使用管理员权限。"
                 L"\n\n查看兼容管理员应用选项吗？";
        }
        auto buttons=(offer||elevated)?MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION:MB_OK|MB_ICONINFORMATION;
        menuOpen=true;
        auto answer=MessageBox(host,msg.c_str(),L"轻台 3.0 · 窗口检查",buttons|MB_TOPMOST);
        menuOpen=false;
        if(elevated&&answer==IDYES){
            panel.general=true;panel.open(frame);panel.focus=OPT_ADMIN;panel.keyboard=true;return;
        }
        if(offer&&answer==IDYES&&!tryEnroll(target))
            MessageBox(host,L"窗口状态已改变，请重新检查。",brand,MB_ICONINFORMATION);
    }
    void menu(HWND from=nullptr){
        if(menuOpen)return;
        menuOpen=true;
        HMENU m=CreatePopupMenu();
        auto entry=[&](UINT id,const wchar_t* label,bool allow=true){
            AppendMenu(m,MF_STRING|(allow?0:MF_GRAYED),id,label);
        };
        auto line=[&](){AppendMenu(m,MF_SEPARATOR,0,nullptr);};
        vector<HWND> slots,recent;
        vector<InspectTarget> inspected;
        auto i=model.get(from);
        auto ruleTarget=from?i:model.get(model.focus);
        wstring ruleApp=ruleTarget&&!ruleTarget->previewOnly?ruleTarget->app:L"";
        if(i){
            entry(ACT_SELECT,i->previewOnly?L"切换到此应用（仅预览）":L"切换到此组");SetMenuDefaultItem(m,ACT_SELECT,FALSE);
            auto active=model.get(model.focus);
            entry(ACT_ADD,L"加入当前组\tShift + 点按",!i->previewOnly&&active&&!active->previewOnly);
            entry(ACT_DISMISS,options.pinch?L"从侧栏移出此应用\t双指捏合":L"从侧栏移出此应用",i->previewOnly||IsIconic(from));
            if(options.sides==Both){
                entry(ACT_MOVE,i->side==Left?L"固定到右侧":L"固定到左侧");
                if(i->pinned)entry(ACT_AUTO,L"恢复自动分配");
            }
            auto members=model.independent(i->group);
            if(members.size()>1){
                entry(ACT_SPLIT,L"拆分为独立窗口");line();
                for(auto item:members){
                    entry(ACT_WINDOW+UINT(slots.size()),menuLabel(item).c_str());
                    slots.push_back(item->hwnd);
                }
            }
            line();
        }
        entry(ACT_TOGGLE,enabled?(primaryKey?L"暂停并还原\tCtrl + Alt + 空格":L"暂停并还原"):
            (primaryKey?L"开启台前调度\tCtrl + Alt + 空格":L"开启台前调度"));
        if(enabled){
            AppendMenu(m,MF_POPUP,(UINT_PTR)library.menu(model.active!=0&&!desk.suspended),L"工作空间");
            if(!ruleApp.empty()){
                HMENU rules=CreatePopupMenu();
                const wchar_t* labels[]={L"跟随全局设置",L"同一应用自动成组",L"各主窗口独立",
                                        L"切换时不最小化",L"忽略此应用并还原窗口"};
                for(int k=0;k<5;k++)AppendMenu(rules,MF_STRING,ACT_RULE+k,labels[k]);
                CheckMenuRadioItem(rules,ACT_RULE,ACT_RULE+4,ACT_RULE+int(ruleTarget->rule),MF_BYCOMMAND);
                auto name=ruleApp.substr(ruleApp.find_last_of(L"\\/")+1,35);
                std::replace(name.begin(),name.end(),L'&',L'＆');
                AppendMenu(m,MF_POPUP,(UINT_PTR)rules,(L"应用规则  ·  "+name).c_str());
            }
            HMENU inspect=makeInspector(desk,rail,options,inspected,ACT_RESCAN,ACT_CHECK);
            AppendMenu(m,MF_POPUP,(UINT_PTR)inspect,L"窗口检查与手动加入");
            HMENU removed=nullptr;
            for(auto& item:model.items)if(item.available&&item.dismissed&&item.valid()){
                if(!removed)removed=CreatePopupMenu();
                AppendMenu(removed,MF_STRING,ACT_WINDOW+UINT(slots.size()),menuLabel(&item).c_str());
                slots.push_back(item.hwnd);
            }
            if(removed)AppendMenu(m,MF_POPUP,(UINT_PTR)removed,L"已移出侧栏");
            auto groups=model.recent();
            entry(ACT_DESKTOP,model.active?L"显示桌面":L"返回最近一组",model.active||!groups.empty());
            if(model.independent(model.active).size()>1){
                entry(ACT_TILE,L"平铺当前组");
                entry(ACT_DETACH,detachKey?L"将当前窗口移出组\tCtrl + Alt + G":L"将当前窗口移出组");
            }
            if(!groups.empty()){
                HMENU sub=CreatePopupMenu();
                for(auto id:groups){
                    auto items=model.independent(id);auto name=menuLabel(items[0]);
                    if(items.size()>1)name+=L"  ("+std::to_wstring(items.size())+L")";
                    AppendMenu(sub,MF_STRING,ACT_GROUPS+UINT(recent.size()),name.c_str());
                    recent.push_back(items[0]->hwnd);
                }
                AppendMenu(m,MF_POPUP,(UINT_PTR)sub,L"最近使用的窗口");
            }
        }
        line();
        HMENU pos=CreatePopupMenu(),angle=CreatePopupMenu();
        for(int k=0;k<3;k++){
            AppendMenu(pos,MF_STRING,POSITION_FIRST+k,sideLabels[k]);
            AppendMenu(angle,MF_STRING,ANGLE_FIRST+k,angleLabels[k]);
        }
        CheckMenuRadioItem(pos,POSITION_FIRST,POSITION_FIRST+2,POSITION_FIRST+choiceIndex(options.sides),MF_BYCOMMAND);
        CheckMenuRadioItem(angle,ANGLE_FIRST,ANGLE_FIRST+2,ANGLE_FIRST+options.depth-1,MF_BYCOMMAND);
        AppendMenu(m,MF_POPUP,(UINT_PTR)pos,L"侧栏位置");
        AppendMenu(m,MF_POPUP,(UINT_PTR)angle,L"立体角度");
        auto direction=CreatePopupMenu();
        for(int i=0;i<2;i++)AppendMenu(direction,MF_STRING,DIRECTION_FIRST+i,directionLabels[i]);
        CheckMenuRadioItem(direction,DIRECTION_FIRST,DIRECTION_FIRST+1,DIRECTION_FIRST+!options.outerNear,MF_BYCOMMAND);
        AppendMenu(m,MF_POPUP,(UINT_PTR)direction,L"景深方向");
        auto style=styleMenu();
        AppendMenu(m,MF_POPUP|(options.motion?0:MF_GRAYED),(UINT_PTR)style,L"动画风格（1×）");
        HMENU speed=CreatePopupMenu();
        for(int rate:{50,75,100,125,150,175,200}){
            auto text=speedLabel(rate);
            if(rate==100)text+=L"    默认";
            AppendMenu(speed,MF_STRING|(rate==options.speed?MF_CHECKED:0),SPEED_BASE+rate,text.c_str());
        }
        auto label=L"动画速率    "+speedLabel(options.speed);
        AppendMenu(m,MF_POPUP|(options.motion?0:MF_GRAYED),(UINT_PTR)speed,label.c_str());
        HMENU more=CreatePopupMenu();
        auto task=[&](UINT id,const wchar_t* title,bool on){
            AppendMenu(more,MF_STRING|(on?MF_CHECKED:0),id,title);
        };
        HMENU theme=CreatePopupMenu();
        for(int k=0;k<3;k++)AppendMenu(theme,MF_STRING,THEME_FIRST+k,themeNames[k]);
        CheckMenuRadioItem(theme,THEME_FIRST,THEME_FIRST+2,THEME_FIRST+options.theme,MF_BYCOMMAND);
        AppendMenu(more,MF_POPUP,(UINT_PTR)theme,L"外观模式");
        task(OPT_GLASS,L"液态玻璃",options.glass);
        task(OPT_PINCH,L"双指捏合移出侧栏",options.pinch);
        panel.login=panel.startup.state();
        task(OPT_STARTUP,panel.login==Startup::State::Moved?L"更新开机启动路径":L"开机自启动",panel.login==Startup::State::On);
        AppendMenu(more,MF_STRING|(panel.admin?MF_GRAYED:0),OPT_ADMIN,
                   panel.admin?L"已启用管理员兼容":L"兼容管理员应用…");
        AppendMenu(m,MF_POPUP,(UINT_PTR)more,L"通用与外观");
        line();
        entry(OPT_UPDATE,panel.checking?L"正在检查更新…":L"检查更新…",!panel.checking);
        entry(ACT_OPTIONS,L"台前调度设置…");entry(ACT_EXIT,L"退出并还原");
        POINT p=mouse();SetForegroundWindow(host);
        UINT cmd=TrackPopupMenuEx(m,TPM_RIGHTBUTTON|TPM_RETURNCMD|TPM_NONOTIFY,p.x,p.y,host,nullptr);
        DestroyMenu(m);PostMessage(host,WM_NULL,0,0);menuOpen=false;
        if(cmd>=SPEED_BASE+speedMin&&cmd<=SPEED_BASE+speedMax)option((int)cmd);
        else if(cmd>=ACT_RULE&&cmd<=ACT_RULE+4&&enabled&&!ruleApp.empty())setRule(ruleApp,Rule(cmd-ACT_RULE));
        else if(cmd>=ACT_CHECK&&cmd-ACT_CHECK<inspected.size())explain(inspected[cmd-ACT_CHECK]);
        else if(cmd>=ACT_WINDOW && cmd-ACT_WINDOW<slots.size())choose(slots[cmd-ACT_WINDOW],false);
        else if(cmd>=ACT_GROUPS&&cmd-ACT_GROUPS<recent.size())choose(recent[cmd-ACT_GROUPS],false);
        else if(cmd)command(cmd,cmd==ACT_DETACH?nullptr:from);
        schedule();
    }
    void screenChanged(){
        BOOL animate=TRUE;
        SystemParametersInfo(SPI_GETCLIENTAREAANIMATION,0,&animate,0);systemMotion=animate;
        auto prior=frame;
        stopFlight();clock.refresh();frame.read();
        if(enabled&&(frame.dpi!=prior.dpi||!EqualRect(&frame.work,&prior.work))){
            desk.scan(options.together);
            for(auto& i:model.items)i.fitted=false;
            rail.hide();apply();
        }
        if(IsWindowVisible(panel.window))panel.open(frame);
        schedule();
    }
    void timer(UINT t){
        if(t==T_FLIGHT){
            if(flight.composed&&flight.step(motion::ticks()))SetTimer(host,t,10,nullptr);
            else KillTimer(host,t);
            return;
        }
        KillTimer(host,t);
        switch(t){
        case motion::fallbackTimer:nextFrame();break;
        case T_SYNC:syncPending=false;sync();break;
        case T_RECHECK:sync();break;
        case T_RETRACT:{
            auto hit=frame.edgeAt(mouse(),rail.revealed,frame.lane()+frame.px(12));
            if(rail.busy()||menuOpen||hit){
                if(rail.revealed)SetTimer(host,T_RETRACT,430,nullptr);
            }else {rail.revealed=0;redraw();}
            break;
        }
        case T_SETTLE:{
            auto front=GetForegroundWindow();
            if(pendingFocus&&IsWindow(pendingFocus)&&!IsIconic(pendingFocus)&&
               (pidOf(front)==GetCurrentProcessId()||!front||shellDesktop(front)))
                SetForegroundWindow(pendingFocus);
            pendingFocus=nullptr;quietUntil=0;sync();break;
        }
        case T_DISPLAY:if(menuOpen)SetTimer(host,T_DISPLAY,300,nullptr);else screenChanged();break;
        case T_TRAY:tray(true);break;
        }
    }
    void start(bool atLogin=false){
        current=this;
        registerType(controlType,proc);
        registerType(Flight::type,[](HWND w,UINT msg,WPARAM wp,LPARAM lp)->LRESULT{
            if(msg==WM_NCHITTEST)return HTTRANSPARENT;
            if(msg==WM_MOUSEACTIVATE)return MA_NOACTIVATE;
            return DefWindowProc(w,msg,wp,lp);
        });
        host=CreateWindowEx(WS_EX_TOOLWINDOW,controlType,brand,WS_POPUP,0,0,1,1,nullptr,nullptr,module,nullptr);
        taskbarCreated=RegisterWindowMessage(L"TaskbarCreated");
        frame.read();
        BOOL animate=TRUE;SystemParametersInfo(SPI_GETCLIENTAREAANIMATION,0,&animate,0);systemMotion=animate;
        clock.init(host);panel.init(host,&options);rail.init(host);
        panel.admin=instance::elevated();
#ifndef STAGELITE_QA
        options.load();desk.rules.path=options.path;library.load(options.path);
        primaryKey=RegisterHotKey(host,ACT_TOGGLE,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,VK_SPACE);
        panel.hotkey=primaryKey;
        setEnabled(true);
        if((options.first&&!atLogin)||!trayAdded){
            options.save();
            panel.open(frame);
        }
#else
        (void)atLogin;
#endif
    }
    void stop(){
        if(ending)return;
        ending=true;setEnabled(false);tray(false);
        if(primaryKey)UnregisterHotKey(host,ACT_TOGGLE);
        panel.endGlass();clock.close();rail.hide();DestroyWindow(host);current=nullptr;
    }
    LRESULT state(WPARAM field)const{
        switch(field){
        case instance::Version:return instance::majorVersion;
        case instance::Revision:return instance::revision;
        case instance::OuterNear:return options.outerNear;
        case instance::Enabled:return enabled;
        case instance::ShelfMode:return options.sides;
        case instance::Angle:return tiltAngle(options.depth);
        case instance::Rate:return options.speed;
        case instance::Motion:return options.motion&&systemMotion;
        case instance::PinchEnabled:return options.pinch;
        case instance::GlassEnabled:return options.glass;
        case instance::Administrator:return panel.admin;
        case instance::LimitedCount:return std::count_if(model.items.begin(),model.items.end(),
            [](const Item& i){return i.previewOnly&&i.available&&!i.dismissed;});
        case instance::LimitedCards:{
            int count=0;
            for(auto& card:rail.cards){
                auto i=model.get(card->lead);
                if(i&&i->previewOnly&&card->pages[0].thumb)count++;
            }
            return count;
        }
        case instance::LeftCount:case instance::RightCount:case instance::DirectCount:{
            int count=0;
            for(auto& card:rail.cards){
                if(field==instance::DirectCount)count+=card->pages[0].projected;
                else count+=card->side==(field==instance::LeftCount?Left:Right);
            }
            return count;
        }
        default:return 0;
        }
    }
    static LRESULT CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
        auto a=current;
        if(!a||!a->host)return DefWindowProc(w,msg,wp,lp);
        if(a->menuOpen&&(msg==MSG_PICK||msg==MSG_JOIN||msg==MSG_TRANSFER||msg==MSG_DISMISS))return 0;
        if(a->taskbarCreated&&msg==a->taskbarCreated){
            a->trayAdded=false;a->trayRetries=0;a->tray(true);return 0;
        }
        switch(msg){
        case instance::inspect:return a->state(wp);
        case updates::complete:
            if(a->panel.checking&&!a->ending){
                a->panel.checking=false;a->panel.refresh();
#ifndef STAGELITE_QA
                updates::show(w,int(lp));
#endif
            }
            return 0;
        case motion::wake:if(a->enabled)a->clock.request();return 0;
        case motion::frame:if(!a->ending)a->nextFrame();return 0;
        case MSG_TRAY:
            if(lp==WM_RBUTTONUP||lp==WM_CONTEXTMENU)a->menu();
            else if(lp==WM_LBUTTONUP||lp==NIN_SELECT||lp==NIN_KEYSELECT)a->panel.open(a->frame);
            return 0;
        case WM_TIMER:a->timer(UINT(wp));return 0;
        case WM_HOTKEY:case WM_COMMAND:
            if(a->menuOpen)return 0;
            if(msg==WM_COMMAND&&LOWORD(wp)==ACT_DETACH)a->detach((HWND)lp,HIWORD(wp));
            else a->command(LOWORD(wp),msg==WM_COMMAND?(HWND)lp:nullptr);
            return 0;
        case MSG_TRANSFER:a->transfer((HWND)wp,Sides(lp));return 0;
        case MSG_DISMISS:a->pinchAt((HWND)wp,(HWND)lp,Pinch::hit());return 0;
        case MSG_PICK:case MSG_JOIN:{
            POINT p={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            a->choose((HWND)wp,msg==MSG_JOIN,lp?&p:nullptr);
            return 0;
        }
        case MSG_MENU:a->menu((HWND)wp);return 0;
        case MSG_PANEL:if(!a->menuOpen)a->option(int(wp));return 0;
        case MSG_OTHER:a->panel.open(a->frame);return 0;
        case MSG_EDGE:
            if(a->enabled&&!a->desk.suspended&&(wp&a->options.sides)&&!(wp&a->rail.revealed)){
                a->rail.revealed=Sides(wp);a->redraw();
            }return 0;
        case MSG_WHEEL:a->rail.offset[sideIndex(Sides(lp))]+=wp?1:-1;a->redraw();return 0;
        case WM_SETTINGCHANGE:
            if(lp&&!lstrcmpi((LPCWSTR)lp,L"ImmersiveColorSet")){
                if(!a->options.theme&&IsWindowVisible(a->panel.window))a->panel.setTheme();
                return 0;
            }
            [[fallthrough]];
        case WM_DPICHANGED:case WM_DISPLAYCHANGE:
            SetTimer(w,T_DISPLAY,300,nullptr);return 0;
        case WM_QUERYENDSESSION:return TRUE;
        case WM_ENDSESSION:if(!wp)return 0;[[fallthrough]];
        case WM_CLOSE:a->stop();PostQuitMessage(0);return 0;
        }
        return DefWindowProc(w,msg,wp,lp);
    }
};

#ifndef STAGELITE_QA
int WINAPI wWinMain(HINSTANCE handle,HINSTANCE,PWSTR args,int){
    module=handle;
    instance::Single single;
    if(!single.acquire(args,MSG_OTHER))return 0;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    gp::GdiplusStartupInput input;ULONG_PTR token=0;gp::GdiplusStartup(&token,&input,nullptr);
    INITCOMMONCONTROLSEX controls{sizeof controls,ICC_WIN95_CLASSES};InitCommonControlsEx(&controls);
    Manager app;app.start(args&&!wcscmp(args,Startup::args));
    MSG msg{};
    while(GetMessage(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessage(&msg);}
    app.stop();gp::GdiplusShutdown(token);CoUninitialize();
    return 0;
}
#endif
