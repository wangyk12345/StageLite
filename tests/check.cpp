#define STAGELITE_QA
#include "../src/main.cpp"
#include <psapi.h>
#include <cstdio>

// The controller in this binary has no access to manage arbitrary windows.
// All commands are confined to the dedicated fixture process.
namespace {
int failures=0;
int renderPanel(){
    Options prefs;
    Panel panel;
    panel.opt=&prefs;panel.windows=9;panel.sets=7;
    const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    int rc=0;
    for(int n=0;n<8;n++){
        panel.dark=n%2==1;panel.enabled=n!=3;
        panel.general=n>=4;
        prefs.glass=n==2||n==3||n==4||n==5;
        prefs.recent=true;prefs.together=n!=1;
        prefs.sides=n==1?Right:n==2?Left:Both;prefs.depth=n==1?3:n==2?1:2;
        prefs.speed=n==1?125:n==2?55:100;
        panel.dpi=(std::array<int,8>{120,120,192,96,144,120,120,144})[n];
        Surface s(scaled(Panel::W,panel.dpi),scaled(Panel::H,panel.dpi));
        panel.draw(s.dc,rect(0,0,s.w,s.h));GdiFlush();
        gp::Bitmap copy(s.w,s.h,s.w*4,PixelFormat32bppRGB,(BYTE*)s.pixels);
        auto name=L"build/panel-"+std::to_wstring(n)+L".png";
        auto status=copy.Save(name.c_str(),&png,nullptr);
        if(status!=gp::Ok){printf("PNG error %d\n",int(status));rc=1;}
    }
    return rc;
}
void check(bool test,const char* label){
    printf("%s  %s\n",test?"PASS":"FAIL",label);fflush(stdout);
    if(!test)failures++;
}
// Dispatching messages can rebuild the vector, including on a late startup
// scan. Resolve by group again instead of holding a reference to a moved slot.
Card* cardFor(Rail& rail,Group key){
    for(auto& c:rail.cards)if(c->key==key)return c.get();
    return nullptr;
}
void pump(int ms){
    auto end=GetTickCount64()+ms;
    for(;;){
        MSG msg{};
        while(PeekMessage(&msg,nullptr,0,0,PM_REMOVE)){
            TranslateMessage(&msg); DispatchMessage(&msg);
        }
        auto now=GetTickCount64();
        if(now>=end)break;
        MsgWaitForMultipleObjects(0,nullptr,FALSE,DWORD(end-now),QS_ALLINPUT);
    }
}
constexpr wchar_t testClass[]=L"StageLite.Fixture";
constexpr UINT spawnCase=WM_APP+61;
LRESULT CALLBACK fixtureProc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    if(msg==spawnCase){
        DWORD ex=0,style=WS_POPUP;
        const wchar_t* title=L"Example custom window";
        if(wp==0){style=WS_OVERLAPPEDWINDOW;title=L"";}
        if(wp==1)ex=WS_EX_APPWINDOW;
        if(wp==2)style|=WS_THICKFRAME;
        if(wp==3)ex=WS_EX_LAYERED;
        if(wp==4)ex=WS_EX_TOPMOST;
        if(wp==5){ex=WS_EX_APPWINDOW;title=L"";}
        if(wp==6)ex=WS_EX_NOACTIVATE;
        HWND owner=nullptr;
        if(wp==8){style=WS_OVERLAPPEDWINDOW;ex=WS_EX_APPWINDOW;owner=w;}
        if(wp==7){
            style=WS_OVERLAPPEDWINDOW;
            owner=CreateWindowEx(WS_EX_TOOLWINDOW,testClass,L"",WS_POPUP,0,0,1,1,
                                 nullptr,nullptr,module,nullptr);
            if(!owner)return 0;
        }
        HWND fresh=CreateWindowEx(ex,testClass,title,style,130,170,wp==5?60:485,wp==5?40:308,
                                  owner,nullptr,module,nullptr);
        if(!fresh)return 0;
        SetProp(fresh,L"FixtureApp",(HANDLE)(wp+40));
        if(ex&WS_EX_LAYERED)SetLayeredWindowAttributes(fresh,0,255,LWA_ALPHA);
        ShowWindow(fresh,SW_SHOWNOACTIVATE);
        if(wp==5)SetTimer(fresh,99,330,nullptr);
        return (LRESULT)fresh;
    }
    if(msg==WM_TIMER&&wp==99){
        KillTimer(w,99);
        SetWindowPos(w,nullptr,0,0,516,334,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        SetWindowText(w,L"Ready after initial show");
        return 0;
    }
    if(msg==WM_PAINT){
        PAINTSTRUCT ps{};HDC dc=BeginPaint(w,&ps);
        RECT b{};GetClientRect(w,&b);
        int n=int((intptr_t)GetProp(w,L"FixtureNo"));
        HBRUSH bg=CreateSolidBrush(RGB(21+17*n,100+6*n,195-8*n));FillRect(dc,&b,bg);DeleteObject(bg);
        for(int j=0;j<5;j++){
            RECT line=rect(42,41+22*j,140+j*28,9);
            FillRect(dc,&line,(HBRUSH)GetStockObject(WHITE_BRUSH));
        }
        EndPaint(w,&ps);return 0;
    }
    if(msg==WM_APP+60){PostQuitMessage(0);return 0;}
    if(msg==WM_TIMER){PostQuitMessage(0);return 0;}
    return DefWindowProc(w,msg,wp,lp);
}
constexpr int N=10;
int fixtures(){
    registerType(testClass,fixtureProc);
    HWND windows[N]{};
    for(int k=N-1;k>=0;k--){
        auto title=L"StageLite fixture "+std::to_wstring(k+1);
        HWND w=CreateWindowEx(k==4?WS_EX_TOOLWINDOW:0,testClass,title.c_str(),WS_OVERLAPPEDWINDOW,
                           30+k*22,38+k*16,525+k*9,350+k*5,nullptr,nullptr,module,nullptr);
        if(!w)return 20;
        windows[k]=w;
        SetProp(w,L"FixtureNo",(HANDLE)(intptr_t)(k+1));
        SetProp(w,L"FixtureApp",(HANDLE)(intptr_t)(k==5?1:k+1));
        ShowWindow(w,k==3?SW_SHOWMINNOACTIVE:k==2?SW_SHOWMAXIMIZED:SW_SHOWNOACTIVATE);
        UpdateWindow(w);
    }
    SetTimer(windows[0],1,70000,nullptr);
    MSG msg{};while(GetMessage(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessage(&msg);}
    for(auto w:windows)if(IsWindow(w))DestroyWindow(w);
    return 0;
}
PROCESS_INFORMATION launch(const wstring& arg,const wstring& desktop){
    wchar_t path[1024]{};GetModuleFileName(nullptr,path,1024);
    wstring args=L"\""+wstring(path)+L"\" "+arg;
    wstring desk=desktop;
    STARTUPINFO si{};si.cb=sizeof si;
    si.lpDesktop=desk.empty()?nullptr:desk.data();
    PROCESS_INFORMATION pi{};
    if(!CreateProcess(path,args.data(),nullptr,nullptr,TRUE,0,nullptr,nullptr,&si,&pi)){
        printf("CreateProcess failed: %lu\n",GetLastError());return {};
    }
    CloseHandle(pi.hThread);return pi;
}
uint64_t cpu(){
    FILETIME c{},e{},k{},u{};GetProcessTimes(GetCurrentProcess(),&c,&e,&k,&u);
    return (uint64_t(k.dwHighDateTime)<<32)+k.dwLowDateTime+(uint64_t(u.dwHighDateTime)<<32)+u.dwLowDateTime;
}
void profile(Manager& app){
    auto start=GetTickCount64();auto time=cpu();
    pump(6500);
    auto wall=GetTickCount64()-start;auto ticks=cpu()-time;
    PROCESS_MEMORY_COUNTERS_EX mem{};mem.cb=sizeof mem;
    GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS*)&mem,sizeof mem);
    printf("IDLE windows=%d cards=%zu elapsed=%llu ms cpu=%.4f ms per_core=%.5f%% working_set=%.2f MiB private=%.2f MiB GDI=%lu USER=%lu\n",
        app.panel.windows,app.rail.cards.size(),wall,ticks/10000.,ticks/(100.*wall),
        mem.WorkingSetSize/1048576.,mem.PrivateUsage/1048576.,
        GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS),GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS));
    check(ticks/(100.*wall)<1.0,"idle CPU below 1% of one core");
}
void gesturePolicy(){
    Pinch gesture;
    POINTER_TOUCH_INFO fingers[3]{};
    for(UINT32 n=0;n<3;n++){
        auto& f=fingers[n].pointerInfo;f.pointerType=PT_TOUCHPAD;
        f.pointerId=n+1;f.pointerFlags=POINTER_FLAG_INCONTACT;
    }
    auto frame=[&](LONG x,LONG y,LONG distance){
        fingers[0].pointerInfo.ptHimetricLocation={x-distance/2,y};
        fingers[1].pointerInfo.ptHimetricLocation={x+distance/2,y};
        return gesture.contacts(fingers,2);
    };
    check(!frame(4000,1200,2400)&&!frame(4000,1200,2020)&&frame(4000,1200,1780)&&
          !frame(4000,1200,1100),"two-finger inward pinch fires once past threshold");
    gesture.reset();
    check(!frame(4000,1200,2400)&&!frame(4000,2300,2350)&&!frame(4000,3200,1700),
          "two-finger pan does not dismiss");
    gesture.reset();
    check(!frame(2500,2600,1600)&&!frame(2500,2600,2430)&&!frame(2500,2600,1030),
          "spread and release are ignored");
    gesture.reset();frame(3000,1800,2200);
    check(!gesture.contacts(fingers,3)&&!frame(3000,1800,1200)&&!gesture.contacts(fingers,1),
          "a third contact or lifting a finger resets the gesture");
    frame(3000,1800,3200);fingers[1].pointerInfo.pointerFlags|=POINTER_FLAG_CANCELED;
    check(!frame(3000,1800,1200)&&!gesture.initial,"canceled touchpad contacts cannot dismiss");
    check(!gesture.scale(380,true)&&!gesture.scale(360,false)&&gesture.scale(270,false)&&
          !gesture.scale(240,false),"legacy zoom requires an inward movement");
    check(!gesture.wheel(-40,500)&&!gesture.wheel(-40,520)&&gesture.wheel(-40,540)&&
          !gesture.wheel(120,570)&&!gesture.wheel(-30,580)&&!gesture.wheel(-90,1000),
          "zoom-wheel accumulation rejects positive and stale deltas");
    gesture.frameAt=1000;
    check(!gesture.wheel(-120,1001),"native zoom is not counted a second time as a wheel message");
    PinchGuard guard;
    check(guard.accept(1000)&&!guard.accept(1040)&&!guard.accept(1750)&&guard.accept(2600),
          "continuous pinch cannot dismiss a second card sliding under the pointer");
    Model m;
    for(int k=1;k<=4;k++){
        Item i;i.hwnd=(HWND)intptr_t(k);i.app=k==1?L"active":k==2?L"other":L"chosen";
        m.add(i,true);
    }
    m.select(&m.items[0]);m.merge(m.items[2].group,m.items[1].group);
    auto key=m.items[1].group;
    check(!m.dismiss(m.focus)&&!m.dismiss(m.items[1].hwnd)&&m.dismiss(m.items[3].hwnd)&&
          m.group(key).size()==1&&m.group(key).front()->app==L"other"&&m.items[2].dismissed&&
          m.items[3].dismissed&&m.items.size()==4,"a mixed stack retains every other app and all window records");
    m.returnApp(m.items[3]);
    check(m.group(key).size()==3,"restoring a removed app brings back its grouped windows");
}
void updatePolicy(){
    using namespace updates;
    check(current()==3001000&&format(current())==versionText&&instance::majorVersion==3&&instance::revision==1000,"release, app and instance version 3.1.0");
    check(releaseLocation(L"https://github.com/wangyk12345/StageLite/releases/tag/v2.1.0")==2001000&&
          releaseLocation(L"/wangyk12345/StageLite/releases/tag/v2.4.7")==2004007,
          "public latest release link identifies only this repository's tag");
    check(releaseLocation(L"https://example.org/wangyk12345/StageLite/releases/tag/v3.1.0")==unknown&&
          releaseLocation(L"/somebody/StageLite/releases/tag/v3.1.0")==unknown&&
          releaseLocation(L"/wangyk12345/StageLite/releases/tag/v3.1.0.exe")==unknown,
          "external, wrong-owner, or non-version redirects are not trusted");
    check(readTag(R"({"tag_name":"v3.10.0","body":"details"})")>current()&&
          readTag(R"({"tag_name":"3.1.0"})")==current()&&
          readTag(R"({"tag_name":"v2.1.0"})")<current(),"release comparison uses numeric version components");
    check(readTag(R"({"asset":{"tag_name":"v8.0.0"},"body":"\"tag_name\":\"9.0.0\"","tag_name" : "v2.3.1"})")==2003001,
          "only a top-level release tag is considered");
    check(readTag(R"({"tag_name":null})")==unknown&&readTag(R"({"tag_name":"v2.3.1"}junk)")==unknown&&
          readTag(R"({"tag_name":"v3.0.0-rc1"})")==unknown&&parseVersion("4.01.0")==unknown&&
          parseVersion("2.3.4.exe")==unknown&&parseVersion("2000.0.0")==unknown&&parseVersion("v2.0")==unknown,
          "malformed or pre-release responses are rejected");
    check(result(offline)!=result(current())&&result(busy)!=result(offline)&&result(2001000)!=result(3001001),
          "offline, rate limit, older release and upgrade notices are distinct");
}
void policy(){
    gesturePolicy();updatePolicy();
    for(int k=0;k<=2;k++){
        Options o;o.style=k;
        bool ok=motion::curve(0,k)==0&&motion::curve(1,k)==1;
        for(int hz:{60,120,144,165,240}){
            auto ms=o.travelMs();double prev=0;
            for(int n=0;n<=hz;++n){
                double t=motion::elapsed(0,motion::frequency()*n/hz,ms);
                double a=motion::curve(t,k);
                ok&=a>=0&&a<1.02&&(k==2||a>=prev);prev=a;
            }
            ok&=prev==1.;
        }
        check(ok,"sampling the motion curve at 60 to 240 Hz converges at the same deadline");
    }
    {
        WindowCheck c;c.kind=L"wxWindowNR";c.style=0x17cf0000;c.ex=0x100;
        auto match=[&](bool visibleOwner=false,bool same=true,bool title=true,bool front=false){
            return classify(c,visibleOwner,same,title,front,true);
        };
        check(match()==WindowStatus::Ready,"wxWidgets maximized frame from Code::Blocks 25.03");
        c.kind=L"FLUTTER_RUNNER_WIN32_WINDOW";c.style=0x34cf0000;
        check(match()==WindowStatus::Ready&&permission(8192,12288)==WindowStatus::Elevated&&
              permission(12288,12288)==WindowStatus::Ready&&permission(12288,16384)==WindowStatus::Elevated,
              "Clash Plus 1.5.0 observed flags and integrity levels require consented parity");
        c.status=match();c.name=L"myclash.exe";
        check(canPreviewElevated(c,8192,12288,true)&&!canPreviewElevated(c,8192,12288,false)&&
              !canPreviewElevated(c,8192,16384,true)&&!canPreviewElevated(c,0,12288,true),
              "Clash Plus can have a same-user preview without controlling elevated windows");
        c.name=L"searchhost.exe";
        bool safe=!canPreviewElevated(c,8192,12288,true);
        c.name=L"testapp.exe";c.ex|=WS_EX_TOPMOST;
        safe&=!canPreviewElevated(c,8192,12288,true);
        c.ex=0;c.status=WindowStatus::Fullscreen;
        check(safe&&!canPreviewElevated(c,8192,12288,true),"system, topmost and fullscreen windows cannot enter limited preview mode");
        c.kind=L"wxWindowNR";
        c.style=0x96000000;c.ex=WS_EX_TOOLWINDOW;c.owner=(HWND)1;
        check(match(false,true,false)!=WindowStatus::Ready,"wxWidgets startup splash excluded");
        c.kind=L"CustomFrame";c.style=WS_POPUP|WS_MINIMIZEBOX;c.ex=0;
        check(match()==WindowStatus::Ready&&match(true)==WindowStatus::Owned&&
              match(false,false)==WindowStatus::Owned,"hidden owner accepted only in same process");
        c.owner=nullptr;c.style=WS_POPUP;
        check(match()==WindowStatus::Custom&&match(false,true,true,true)==WindowStatus::Ready,
              "plain popup requires active foreground or consent");
        c.ex=WS_EX_TRANSPARENT;
        check(match(false,true,true,true)!=WindowStatus::Ready,"transparent overlay never auto-enrolled");
        c.ex=0;c.kind=L"#32770";c.style=WS_CAPTION|WS_SYSMENU;
        check(match()==WindowStatus::Dialog,"ordinary dialog still excluded");
        c.kind=L"Shell_TrayWnd";c.ex=WS_EX_APPWINDOW;
        check(match()==WindowStatus::System&&isShellProcess(L"searchui.exe"),"Win10 shell and search stay out of the inventory");
        check(permission(0x2000,0x3000)==WindowStatus::Elevated&&
              permission(0,0x2000)==WindowStatus::Protected&&permission(0x2000,0)==WindowStatus::Protected&&
              permission(0x2000,0x2000)==WindowStatus::Ready,"privilege and unknown-token safeguards");
        bool deny=true;
        for(auto status:{WindowStatus::Topmost,WindowStatus::Elevated,WindowStatus::Protected,
                  WindowStatus::System,WindowStatus::Access,WindowStatus::Fullscreen,WindowStatus::Busy,
                  WindowStatus::Dialog,WindowStatus::Hidden,WindowStatus::Inactive,WindowStatus::Secondary}){
            c.status=status;deny&=!c.allowed(true);
        }
        check(deny,"manual enrollment cannot bypass protected, modal, or fullscreen exclusions");
    }
    Options opts;Panel panel;panel.opt=&opts;
    check(!opts.glass&&opts.pinch&&panel.hit(249,86)==TAB_ROW,"glass opt-in, pinch enabled, settings tabs reachable");
    check(panel.hit(235,24)==SPACE_MENU&&panel.hit(86,604)==STYLE_MENU,"workspace and animation menu hit targets");
    panel.general=true;
    bool rows=true;
    for(int id=OPT_GLASS;id<=OPT_UPDATE;id++)rows&=panel.hit(300,Panel::rowY(id)+32)==id;
    check(rows&&panel.hit(200,604)==THEME_ROW&&panel.hit(301,661)==7,"appearance settings and theme have independent hit targets");
    panel.checking=panel.admin=true;
    check(panel.hit(303,480)<0&&panel.hit(304,550)<0,"busy and already-elevated buttons do not submit twice");
    panel.general=false;panel.checking=panel.admin=false;
    check(opts.sides==Both&&tiltAngle(opts.depth)==40,"new defaults use both edges at 40 degrees");
    bool hit=true;
    for(int i=0;i<3;i++){
        int x=176+60*i;
        hit&=panel.hit(x,240)==8&&panel.hit(x,284)==9&&
             panel.setting(8,x)==POSITION_FIRST+i&&panel.setting(9,x)==ANGLE_FIRST+i;
    }
    check(hit&&panel.hit(304,657)==7&&panel.hit(60,657)==6,"panel segments and footer hit targets");
    check(opts.outerNear&&panel.hit(180,330)==11&&panel.setting(11,180)==DIRECTION_FIRST&&
        panel.setting(11,285)==DIRECTION_FIRST+1,"outer edge is larger by default and both directions are selectable");
    bool rates=Panel::rateAt(-1)==50&&Panel::rateAt(700)==200;
    for(int v=50;v<=200;v+=5){
        opts.speed=v;rates&=Panel::rateAt(Panel::rateX(v))==v;
        rates&=std::abs(opts.duration(176)*v/100.-176.)<=1.01;
    }
    check(rates&&speedLabel(50)==L"0.5×"&&speedLabel(125)==L"1.25×"&&speedLabel(200)==L"2×",
          "31 speed settings round-trip through slider pixels and duration calculation");
    check(panel.hit(200,604)==10&&panel.hit(318,604)==10,"rate slider and reset target both active");
    opts.motion=false;check(panel.hit(200,604)==-1,"slider disabled with animation off");
    check(panel.setting(8,-1,-1)==POSITION_FIRST&&panel.setting(8,-1,1)==POSITION_FIRST+2,
          "keyboard changes side selection");
    for(auto edge:{Left,Right})for(int depth=1;depth<=3;depth++){
        Projection pr(172,126,edge,float(tiltAngle(depth)));
        auto m=pr.matrix(832,528);
        bool pass=(edge==Left?pr.at(0,0).Y<pr.at(1,0).Y:pr.at(0,0).Y>pr.at(1,0).Y);
        for(int x=0;x<=10;x++)for(int y=0;y<=6;y++){
            float u=x/10.f,v=y/6.f;auto p=pr.at(u,v);auto q=pr.uv(p.X,p.Y);
            float divisor=832*u*m._14+m._44;
            float sx=(832*u*m._11)/divisor,sy=(832*u*m._12+528*v*m._22+m._42)/divisor;
            pass&=std::abs(sx-p.X)<.001f&&std::abs(sy-p.Y)<.001f&&std::abs(q.X-u)<.0001f&&std::abs(q.Y-v)<.0001f;
        }
        check(pass&&pr.at(0,0).X<pr.at(1,0).X,"3D projection, upright content and inverse match");
    }
    bool validShapes=true;
    for(int dpi:{96,120,144,192,240})for(int depth=1;depth<=3;depth++)
        for(auto size:{SIZE{1024,640},SIZE{1366,728},SIZE{1920,1040},SIZE{2560,1400},SIZE{3840,2120}}){
            Screen s;s.dpi=dpi;s.work=rect(0,0,size.cx,size.cy);
            if(width(s.work)<s.px(768)||height(s.work)<s.px(510))continue;
            for(int count=1;count<=3;count++)for(int k=0;k<count;k++)for(float open:{0.f,.5f,1.f})
            for(double aspect:{.55,1.,1.6,2.6})for(auto mode:{Left,Both}){
                int w=s.lane(),h=s.pitch(mode),avail=max(s.px(44),min(s.thumb(),s.lane()-s.px(34)));
                auto a=pageShape(w,h,avail,dpi,count,k,aspect,Left,depth,open);
                auto b=pageShape(w,h,avail,dpi,count,k,aspect,Right,depth,open);
                validShapes&=a.box.left>=0&&a.box.top>=0&&a.box.right<=w&&a.box.bottom<=h&&
                    a.box.left+b.box.right==w&&a.box.right+b.box.left==w&&a.box.top==b.box.top;
            }
        }
    check(validShapes,"all three angles and both mirrored stacks stay in bounds across sizes and DPI");
    Options persisted;wchar_t dir[MAX_PATH]{};GetCurrentDirectory(MAX_PATH,dir);
    persisted.path=wstring(dir)+L"\\build\\test-preferences.ini";
    persisted.glass=true;persisted.pinch=false;persisted.style=2;persisted.theme=2;
    persisted.sides=Right;persisted.depth=3;persisted.motion=false;persisted.speed=135;persisted.outerNear=false;persisted.save();
    Options loaded;loaded.path=persisted.path;loaded.readFile();
    check(loaded.sides==Right&&loaded.depth==3&&loaded.speed==135&&!loaded.motion&&!loaded.first&&!loaded.outerNear,
          "side, depth, direction and speed persist with existing settings");
    check(loaded.glass&&!loaded.pinch&&loaded.style==2&&loaded.theme==2,"glass, motion profile and gesture choices persist independently");
    WritePrivateProfileString(L"Stage",L"Glass",nullptr,loaded.path.c_str());
    WritePrivateProfileString(L"Stage",L"Pinch",nullptr,loaded.path.c_str());loaded.readFile();
    check(!loaded.glass&&loaded.pinch&&loaded.sides==Right&&loaded.speed==135&&!loaded.first,
          "existing 2.1/2.2 profiles keep prior preferences during upgrade");
    WritePrivateProfileString(L"Stage",L"OuterNear",nullptr,loaded.path.c_str());loaded.readFile();
    check(loaded.outerNear&&loaded.sides==Right&&loaded.speed==135&&!loaded.first,"2.0 migration reverses perspective without resetting speed or side");
    WritePrivateProfileString(L"Stage",L"Sides",L"9",loaded.path.c_str());
    WritePrivateProfileString(L"Stage",L"Depth",L"0",loaded.path.c_str());loaded.readFile();
    check(loaded.sides==Both&&loaded.depth==2&&loaded.first,"missing or invalid settings migrate safely");
    WritePrivateProfileString(L"Stage",L"Theme",L"9",loaded.path.c_str());loaded.readFile();
    check(loaded.theme==0,"unknown appearance follows system");
    Spring reversible;
    reversible.target=1;reversible.drive(.04f,30,true);
    float progress=reversible.pos;
    reversible.target=0;reversible.drive(.001f,30,true);
    check(progress>0&&progress<1&&reversible.pos>progress,"spring reverses without a jump or velocity reset");
    reversible.drive(.01f,30,false);
    check(reversible.pos==0&&reversible.velocity==0,"reduced motion goes straight to the requested value");
    Model m;
    for(int k=1;k<=4;k++){
        Item i;i.hwnd=(HWND)intptr_t(k);i.app=k<=2?L"test":k==3?L"notes":L"editor";
        m.add(i,true);
    }
    m.select(&m.items[0]);
    check(m.group(m.active).size()==2&&m.recent().size()==2,"automatic by-application groups");
    m.merge(m.items[2].group,m.active);m.regroup(false);
    check(m.group(m.active).size()==3,"manual group survives policy changes");
    m.detach(&m.items[0]);
    check(m.group(m.active).size()==2&&m.focus!=m.items[0].hwnd,"detach promotes another member");
    m.items[3].available=false;
    check(m.recent().size()==1,"other desktops are excluded");
    Model perApp;
    Item first;first.app=L"pair";first.rule=Rule::Together;
    first.hwnd=HWND(41);perApp.add(first,false);
    first.hwnd=HWND(42);perApp.add(first,false);
    check(perApp.recent().size()==1,"application grouping overrides individual mode");
    for(auto& i:perApp.items)i.rule=Rule::Separate;
    perApp.regroup(true);
    check(perApp.recent().size()==2,"application separation overrides global merging");
    Model balance;
    for(int k=1;k<=9;k++){
        Item i;i.hwnd=(HWND)intptr_t(k);balance.add(i,false);
    }
    balance.select(&balance.items[0]);
    auto lists=balance.partition(Both);
    check(lists[0].size()==4&&lists[1].size()==4,"balanced initial sides");
    auto source=balance.group(lists[1][1]).front();
    balance.select(source);auto now=balance.partition(Both);
    check(now[0]==lists[0]&&balance.items[0].side==Right,"switch reuses vacated side without moving the other column");
    balance.assign(balance.items[0].group,Left,true);balance.partition(Both);
    check(balance.items[0].side==Left&&balance.items[0].pinned,"pinned group survives rebalancing");
    for(int dpi:{96,120,144,192,240}){
        Screen s;s.dpi=dpi;s.work=rect(8,40,scaled(1440,dpi),scaled(900,dpi));
        s.full=rect(0,0,scaled(1440,dpi)+8,scaled(900,dpi)+40);
        auto area=s.area(true);auto r=centered(rect(-400,-500,4200,3300),area,true,true);auto p=s.toScreen(s.toWork(r));
        check(EqualRect(&p,&area)&&s.capacity()<=6&&s.pitch()*s.capacity()<=height(s.work),"scaled layout and work-area coordinate round trip");
        auto l=s.area(true,Left),rgt=s.area(true,Right),both=s.area(true,Both);
        check(l.left==both.left&&rgt.right==both.right&&width(l)==width(rgt)&&
            both.left-s.work.left==s.work.right-both.right&&width(both)<width(l),"work-area margins follow the selected sides");
    }
}
void testRails(Manager& app,HWND* f){
    auto& rail=app.rail;auto& s=app.frame;
    auto count=[&](Sides side){
        int n=0;
        for(auto& c:rail.cards)if(c->side==side)n++;
        return n;
    };
    auto anchored=[&](){
        if(rail.cards.empty())return false;
        for(auto& c:rail.cards){
            auto r=bounds(c->overlay);
            if(c->side==Left?r.left!=s.work.left:r.right!=s.work.right)return false;
            auto b=bounds(c->pages[0].view);auto local=c->pages[0].box;
            OffsetRect(&local,r.left,r.top);if(!EqualRect(&b,&local))return false;
        }
        return true;
    };
    auto toggle=[&](int command){SendMessage(app.host,MSG_PANEL,command,0);pump(390);};
    toggle(POSITION_FIRST+2);
    check(count(Left)==0&&count(Right)==s.capacity(Right)&&anchored(),"right-only anchors all native preview windows");
    auto first=bounds(f[0]);auto work=s.area(true,Right);
    check(abs(first.left+first.right-work.left-work.right)<=3,"right-only shifts foreground centre to the left");
    toggle(1);
    check(rail.cards.empty()&&IsWindowVisible(rail.edge[1])&&!IsWindowVisible(rail.edge[0])&&bounds(rail.edge[1]).right==s.work.right,
          "right-only hidden sensor uses right border");
    PostMessage(app.host,MSG_EDGE,Left,0);pump(75);
    check(rail.cards.empty(),"disabled edge cannot reveal cards");
    PostMessage(app.host,MSG_EDGE,Right,0);pump(210);
    check(count(Right)>0&&count(Left)==0,"right edge reveals previews");
    toggle(1);toggle(POSITION_FIRST+1);
    check(count(Left)==s.capacity(Both)&&count(Right)==s.capacity(Both)&&anchored(),"dual rails use independent physical edges");
    auto centeredWindow=bounds(f[0]);
    check(abs(centeredWindow.left+centeredWindow.right-s.work.left-s.work.right)<=3,
        "both sides recenter foreground window on the monitor");
    bool directions=!rail.cards.empty(),gesture=true;
    HWND transferItem=nullptr;
    for(auto& c:rail.cards){
        auto& pr=c->pages[0].shape.project;
        directions&=c->side==Left?pr.d0<pr.d1:pr.d1<pr.d0;
        POINT l{s.work.left+1,s.work.top+250},r{s.work.right-2,s.work.top+250};
        POINT mid{(s.work.right+s.work.left)/2,(s.work.bottom+s.work.top)/2};
        gesture&=c->actionAt(mid,true,false)==MSG_JOIN&&c->actionAt(mid,false,true)==MSG_JOIN&&
                 c->actionAt(mid,false,false)==MSG_PICK&&c->actionAt({s.work.left-1,0},true,false)==0;
        gesture&=c->actionAt(c->side==Left?l:r,true,false)==0&&
                 c->actionAt(c->side==Left?r:l,true,false)==MSG_TRANSFER;
        if(!transferItem&&c->side==Left)transferItem=c->lead;
    }
    check(directions,"left edge tallest on the left and right edge tallest on the right");
    toggle(DIRECTION_FIRST+1);
    bool inside=!rail.cards.empty();
    for(auto& c:rail.cards){
        const auto& p=c->pages[0].shape.project;
        inside&=c->side==Left?p.d0>p.d1:p.d0<p.d1;
    }
    check(inside&&anchored(),"invert direction without moving to a different edge");
    toggle(DIRECTION_FIRST);
    check(app.options.outerNear&&anchored(),"restore outer-near direction");
    check(gesture,"drag gesture distinguishes centre, opposite edge, origin and outside");
    if(transferItem){
        auto originalFocus=app.model.focus;
        SendMessage(app.host,MSG_TRANSFER,(WPARAM)transferItem,Right);pump(350);
        auto member=app.model.get(transferItem);
        check(member&&member->side==Right&&member->pinned&&IsIconic(transferItem)&&originalFocus==app.model.focus,
              "transfer pins to opposite side without changing stage");
        app.command(ACT_AUTO,transferItem);pump(350);
        check(!app.model.get(transferItem)->pinned,"return transferred group to automatic layout");
    }
    for(int setting:{0,2,1}){
        toggle(ANGLE_FIRST+setting);
        bool rotated=true;
        for(auto& c:rail.cards){
            auto pr=c->pages[0].shape.project;
            float k=Projection::depth(float(tiltAngle(setting+1)));
            rotated&=std::abs(max(pr.d0,pr.d1)-(1+k)/(1-k))<.001f;
        }
        check(rotated&&anchored(),"angle control updates perspective without changing edge");
    }
    if(!rail.cards.empty()){
        auto key=rail.cards.back()->key;
        rail.cards.back()->enter();pump(230);
        auto c=cardFor(rail,key);
        check(c&&c->open==1.f&&c->pages[0].shape.project.d0==1&&c->pages[0].shape.project.d1==1,
              "hover rotates selected thumbnail to front");
        if(c)c->leave();
        pump(250);c=cardFor(rail,key);
        check(c&&c->open==0.f&&anchored(),"leave returns thumbnail to 3D");
    }
    toggle(1);
    check(IsWindowVisible(rail.edge[0])&&IsWindowVisible(rail.edge[1])&&rail.cards.empty(),
          "dual auto-hide leaves both edge targets and no active thumbnails");
    SendMessage(app.host,MSG_EDGE,Right,0);pump(185);
    check(count(Right)>0&&count(Left)==0&&IsWindowVisible(rail.edge[0]),"right reveal leaves left side hidden");
    SendMessage(app.host,MSG_EDGE,Left,0);pump(185);
    check(count(Left)>0&&count(Right)==0&&IsWindowVisible(rail.edge[1]),"left reveal leaves right side hidden");
    toggle(1);
    app.desk.position(*app.model.get(f[0]),rect(s.work.left,s.work.top+40,480,320));pump(300);app.redraw();
    check(count(Left)==0&&count(Right)>0&&IsWindowVisible(rail.edge[0]),"overlap on the left does not hide right previews");
    app.desk.position(*app.model.get(f[0]),rect(s.work.right-480,s.work.top+40,480,320));pump(300);app.redraw();
    check(count(Right)==0&&count(Left)>0&&IsWindowVisible(rail.edge[1]),"overlap on the right does not hide left previews");
    app.desk.position(*app.model.get(f[0]),centeredWindow);pump(360);app.redraw();pump(300);
    check(count(Left)>0&&count(Right)>0&&anchored(),"both rails return when unobscured");
    app.choose(f[2],false);pump(450);
    auto wide=bounds(f[2]);
    check(wide.left>=s.work.left+s.lane()-10&&wide.right<=s.work.right-s.lane()+10,
        "maximized app fits between both sides");
    toggle(POSITION_FIRST+2);
    check(width(bounds(f[2]))>width(wide),"auto-fit expands again after switching from two sides to one");
    toggle(POSITION_FIRST+1);
    app.choose(f[0],false);pump(420);
    check(rail.cards.size()==size_t(2*s.capacity(Both))&&anchored(),"stable dual layout after repeated settings changes");
}
void speedTests(Manager& app,HWND* f){
    auto& rail=app.rail;auto& panel=app.panel;
    panel.dpi=120;
    auto press=[&](int x,UINT msg){
        SendMessage(panel.window,msg,msg==WM_LBUTTONUP?0:MK_LBUTTON,
                    MAKELPARAM(scaled(x,120),scaled(604,120)));
    };
    press(Panel::speedStart,WM_LBUTTONDOWN);press(Panel::rateX(135),WM_MOUSEMOVE);
    check(panel.dragSpeed==135&&app.options.speed==100,"slider previews on drag without writing a preference per frame");
    press(Panel::rateX(135),WM_LBUTTONUP);pump(40);
    check(app.options.speed==135,"release commits a fractional speed");
    SendMessage(panel.window,WM_KEYDOWN,VK_RIGHT,0);pump(40);
    check(app.options.speed==140,"keyboard changes speed in 0.05x increments");
    press(312,WM_LBUTTONDOWN);press(312,WM_LBUTTONUP);pump(40);
    check(app.options.speed==100,"clicking speed label resets to 1x");
    for(int rate:{50,200,100}){
        SendMessage(app.host,MSG_PANEL,SPEED_BASE+rate,0);
        if(rail.cards.empty()){check(false,"missing cards during timing test");break;}
        auto c=rail.cards.front().get();auto key=c->key;
        auto start=GetTickCount64();c->enter();
        while(GetTickCount64()-start<700&&c&&c->open<1.f){pump(3);c=cardFor(rail,key);}
        if(!c){check(false,"card removed during hover");break;}
        int hover=int(GetTickCount64()-start);
        c->leave();pump(450);
        app.choose(app.model.focus==f[0]?f[1]:f[0],false);
        bool began=app.flight.view!=nullptr;start=GetTickCount64();
        while(GetTickCount64()-start<750&&app.flight.view)pump(4);
        int travel=int(GetTickCount64()-start);
        printf("SPEED %d%% hover=%d ms switch=%d ms expected=%d/%d ms\n",rate,hover,travel,
               app.options.hoverMs(),app.options.travelMs());
        check(hover>=app.options.hoverMs()-8&&hover<app.options.hoverMs()+125,
              "measured hover time follows selected rate");
        check(GetSystemMetrics(SM_REMOTESESSION)||(began&&travel>=app.options.travelMs()-8&&travel<app.options.travelMs()+125),
              "measured switch time follows selected rate");
        pump(270);
    }
    if(app.model.focus!=f[0]){app.choose(f[0],false);pump(410);}
    check(instance::ask(app.host,instance::Version)==3&&instance::ask(app.host,instance::Rate)==100&&
          instance::ask(app.host,instance::ShelfMode)==Both,"running version reports active layout and speed");
}
void cursorTests(Manager& app){
    auto& p=app.panel;
    auto hand=LoadCursor(nullptr,IDC_HAND),arrow=LoadCursor(nullptr,IDC_ARROW);
    auto prior=GetCursor();
    int oldDpi=p.dpi;
    bool oldMotion=app.options.motion;
    POINT screen{};
    p.fixtureCursor=&screen;
    int moves=0,flips=0;
    auto sweep=[&](int x,int y,HCURSOR expected){
        bool ok=true;
        SetCursor(expected==hand?arrow:hand);
        for(int n=0;n<100;n++){
            POINT client{scaled(x+n%4,p.dpi),scaled(y,p.dpi)};
            screen=client;
            ok&=ClientToScreen(p.window,&screen)!=FALSE;
            auto before=GetCursor();
            auto handled=SendMessage(p.window,WM_SETCURSOR,WPARAM(p.window),MAKELPARAM(HTCLIENT,WM_MOUSEMOVE));
            auto after=GetCursor();
            SendMessage(p.window,WM_MOUSEMOVE,0,MAKELPARAM(client.x,client.y));
            flips+=before==hand&&after==arrow&&GetCursor()==hand;
            ok&=handled&&after==expected&&GetCursor()==expected;
            ++moves;
        }
        return ok;
    };
    for(int dpi:{96,120,192})for(bool motion:{true,false}){
        p.dpi=dpi;app.options.motion=motion;
        bool ok=sweep(235,24,hand);
        ok&=sweep(165,86,hand);
        ok&=sweep(40,220,hand);
        ok&=sweep(52,135,arrow);
        ok&=sweep(86,604,motion?hand:arrow);
        ok&=sweep(185,604,motion?hand:arrow);
        p.general=true;
        ok&=sweep(310,251,hand);
        p.general=false;
        check(ok,"panel cursor stable on controls, blank space and disabled settings");
    }
    printf("CURSOR moves=%d hand-arrow-hand=%d\n",moves,flips);
    check(flips==0,"no intermittent arrow during repeated motion over buttons");
    p.fixtureCursor=nullptr;p.dpi=oldDpi;p.hover=-1;app.options.motion=oldMotion;
    SetCursor(prior);
}
void generalTests(Manager& app,HWND* f){
    auto& panel=app.panel;auto& rail=app.rail;
    wchar_t dir[MAX_PATH]{};GetCurrentDirectory(MAX_PATH,dir);
    auto& link=panel.startup;
    check(link.file.empty(),"QA never points to the real Windows Startup folder");
    link.file=wstring(dir)+L"\\build\\StageLite-login-"+std::to_wstring(GetCurrentProcessId())+L".lnk";
    auto click=[&](int x,int y){
        auto pos=MAKELPARAM(scaled(x,panel.dpi),scaled(y,panel.dpi));
        SendMessage(panel.window,WM_LBUTTONDOWN,MK_LBUTTON,pos);
        SendMessage(panel.window,WM_LBUTTONUP,0,pos);pump(60);
    };
    click(251,87);
    check(panel.general&&panel.login==Startup::State::Off,"general tab opens with no startup shortcut");
    click(302,382);
    check(link.state()==Startup::State::On&&panel.login==Startup::State::On,"login switch creates an ordinary test shortcut");
    auto exe=link.exe;link.exe=wstring(dir)+L"\\build\\StageLite.exe";
    check(link.state()==Startup::State::Moved&&link.set(true)&&link.state()==Startup::State::On,
          "relocated executable updates the old shortcut only on request");
    click(302,382);
    check(link.state()==Startup::State::Off&&GetFileAttributes(link.file.c_str())==INVALID_FILE_ATTRIBUTES,
          "turning off login launch removes only our shortcut");
    HANDLE file=CreateFile(link.file.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file!=INVALID_HANDLE_VALUE){
        CloseHandle(file);
        check(link.state()==Startup::State::Unavailable&&!link.set(true)&&!link.set(false)&&
              GetFileAttributes(link.file.c_str())!=INVALID_FILE_ATTRIBUTES,"foreign shortcut is never overwritten or deleted");
        DeleteFile(link.file.c_str());
    }else check(false,"could not create unrelated test file");
    link.file.clear();link.exe=exe;
    click(309,247);pump(230);
    bool effect=app.options.glass&&!rail.cards.empty();
    for(auto& card:rail.cards)effect&=card->glass&&card->pages[0].thumb;
    check(effect,"liquid glass enabled from panel, all card thumbnails remain registered");
    printf("MATERIAL acrylic=%d touchpad_register=%d touchpad_frame=%d\n",panel.acrylic,
           !!Pinch::api().enable,!!Pinch::api().frame);
    click(308,321);
    bool disabled=!app.options.pinch;
    for(auto& card:rail.cards)disabled&=!card->pinchEnabled;
    check(disabled&&app.options.glass,"pinch setting can be disabled without changing glass");
    click(307,321);click(93,85);
    check(!panel.general&&app.options.pinch&&panel.hit(200,604)==10,"returning to window settings restores gesture and speed controls");
    if(rail.cards.empty()){check(false,"missing cards for gesture test");return;}
    auto pos=std::find_if(rail.cards.begin(),rail.cards.end(),[&](auto& c){
        return c->lead!=f[3]&&app.model.get(c->lead)->parked&&IsIconic(c->lead);
    });
    if(pos==rail.cards.end()){check(false,"missing parked fixture");return;}
    auto overlay=(*pos)->overlay,lead=(*pos)->lead,source=(*pos)->pages[0].view;
    auto key=(*pos)->key;auto old=app.model.focus;auto n=app.model.items.size();
    check(!Pinch::api().enable||!Pinch::api().frame||Pinch::enable(overlay,true),
          "touchpad-capable registration succeeds when native API is present");
    auto passive=*app.model.get(old);passive.previewOnly=true;
    auto was=bounds(old);passive.changed=false;
    app.desk.park(passive);app.desk.position(passive,rect(20,30,360,200));pump(150);
    auto after=bounds(old);
    check(!passive.parked&&!passive.changed&&!IsIconic(old)&&EqualRect(&was,&after),
          "preview-only windows are never parked or repositioned automatically");
    auto minimized=*app.model.get(lead);minimized.previewOnly=true;
    app.desk.restore(minimized,true);app.desk.reveal(minimized,app.options,0,true);pump(130);
    check(IsIconic(lead),"preview-only windows stay untouched by layout and release");
    check(!app.pinchAt(overlay,lead,app.host)&&!app.pinchAt(overlay,old,overlay)&&!app.dismiss(old),
          "wrong hit, stale lead, and foreground window are ignored");
    app.option(OPT_PINCH);
    check(!app.pinchAt(overlay,lead,overlay),"disabled gesture cannot change the shelf");
    app.option(OPT_PINCH);
    Pinch::fixtureHit=source;
    SendMessage(overlay,WM_MOUSEWHEEL,MAKEWPARAM(MK_CONTROL,120),0);pump(50);
    check(!app.model.get(lead)->dismissed,"zoom-outward message cannot remove a card");
    SendMessage(overlay,WM_MOUSEWHEEL,MAKEWPARAM(MK_CONTROL,-120),0);pump(150);
    Pinch::fixtureHit=nullptr;
    bool accepted=app.model.get(lead)&&app.model.get(lead)->dismissed;
    app.sync(true);pump(170);
    auto entry=app.model.get(lead);
    check(accepted&&entry&&entry->dismissed&&!cardFor(rail,key)&&IsWindow(lead)&&IsIconic(lead)&&
          app.model.items.size()==n&&app.model.focus==old,"dismiss keeps app alive, minimized, and absent after rescan");
    if(!rail.cards.empty()){
        auto& next=rail.cards.front();
        check(!app.pinchAt(next->overlay,next->lead,next->overlay),"queued continuation cannot clear the next card");
    }
    app.choose(lead,false);pump(370);
    check(app.model.get(lead)&&!app.model.get(lead)->dismissed&&!IsIconic(lead)&&app.model.focus==lead,
          "tray restore opens the removed app and makes it manageable again");
    app.choose(old,false);pump(400);
    app.command(ACT_DISMISS,lead);
    check(app.model.get(lead)&&app.model.get(lead)->dismissed&&!cardFor(rail,key),
          "context-menu removal uses the same reversible operation");
    ShowWindowAsync(lead,SW_SHOWNOACTIVATE);pump(40);app.updateForeground(lead,false);pump(370);
    check(app.model.get(lead)&&!app.model.get(lead)->dismissed&&app.model.focus==lead,
          "external taskbar restore returns app to normal scheduling");
    app.choose(old,false);pump(390);
    check(cardFor(rail,key)&&IsIconic(lead),"restored app gets a thumbnail again on next switch");
}
void workspaceCommands(Manager& app,HWND* f){
    wchar_t here[MAX_PATH]{};GetCurrentDirectory(MAX_PATH,here);
    wstring folder=wstring(here)+L"\\build\\space-qa-"+std::to_wstring(GetCurrentProcessId());
    if(!CreateDirectory(folder.c_str(),nullptr)){check(false,"create isolated workspace store");return;}
    auto prefs=folder+L"\\preferences.ini";
    app.library.load(prefs);
    // Operate only on this controller's own modal resource on the test desktop.
    auto answer=[](HWND owner,UINT,UINT_PTR timer,DWORD){
        HWND dialog=GetLastActivePopup(owner);
        if(dialog==owner||pidOf(dialog)!=GetCurrentProcessId()||!GetDlgItem(dialog,102))return;
        KillTimer(owner,timer);
        SetDlgItemText(dialog,102,L"专注");
        PostMessage(dialog,WM_COMMAND,IDOK,0);
    };
    SetTimer(app.host,77,55,answer);
    app.command(spaces::saveGroup);
    KillTimer(app.host,77);
    auto path=app.library.file(0);
    app.library={};app.library.load(prefs);
    auto& saved=app.library.slots[0];
    auto menu=app.library.menu(true);
    check(menu&&GetMenuState(menu,spaces::open,MF_BYCOMMAND)!=UINT(-1)&&
          !wcscmp(saved.header.name,L"专注")&&saved.rows.size()==1&&saved.identities.empty(),
          "save using the real name dialog and reload workspace menu from disk");
    DestroyMenu(menu);
    if(saved.rows.size()==1){
        app.choose(f[0],false);pump(395);
        SendMessage(app.host,WM_HOTKEY,spaces::open,0);pump(415);
        check(app.model.focus==f[1]&&!IsIconic(f[1])&&IsIconic(f[0]),
              "workspace hotkey message restores saved active app after reloading");
    }
    DeleteFile(path.c_str());RemoveDirectory(folder.c_str());app.library={};
}
void workspaceTests(Manager& app,HWND* f){
    using namespace spaces;
    auto& m=app.model;auto& d=app.desk;
    Layout saved;
    lstrcpy(saved.header.name,L"编程 & QA");
    auto a=bounds(f[0]),b=bounds(f[1]);
    check(saved.capture(d,false)&&saved.valid()&&saved.rows.size()==2,"snapshot active pair only");
    wchar_t here[MAX_PATH]{};GetCurrentDirectory(MAX_PATH,here);
    auto path=wstring(here)+L"\\build\\test-workspace.slw";
    Layout disk;
    check(saved.write(path)&&disk.read(path)&&!wcscmp(disk.header.name,saved.header.name)&&
          disk.identities.empty(),"workspace round trip preserves Unicode and drops live window identities");
    vector<Item*> match;
    auto cancel=[](size_t,const Row&,const vector<Item*>&,Item*&){return false;};
    check(!disk.resolve(d,match,cancel)&&m.group(m.active).size()==2,"cancel ambiguous app without changing groups");
    auto pick=[&](size_t,const Row&,const vector<Item*>& options,Item*& out){
        for(auto i:options)if(i->hwnd==f[0])out=i;
        return out!=nullptr;
    };
    auto old=m.active;
    m.split(old);
    d.position(*m.get(f[0]),rect(120,80,403,283));pump(265);
    check(disk.resolve(d,match,pick)&&disk.stage(d,match),"rematch duplicates and rebuild manual group");
    app.apply(true);pump(380);
    auto a1=bounds(f[0]),b1=bounds(f[1]);
    check(m.focus==f[0]&&m.group(m.active).size()==2&&EqualRect(&a,&a1)&&EqualRect(&b,&b1),
          "restore exact tiled bounds and last focused window");
    check(saved.resolve(d,match,cancel)&&match.front()==m.get(f[0]),"live identity avoids duplicate prompts");
    auto prior=m.active;
    std::fill(match.begin(),match.end(),nullptr);
    check(!disk.stage(d,match)&&prior==m.active,"no matching stage leaves desktop unchanged");
    Layout all;all.header.name[0]=L'A';
    auto pinned=m.get(f[2]);
    m.assign(pinned->group,Right,true);
    check(all.capture(d,true)&&all.valid()&&all.rows.size()>2&&all.rows.size()<m.items.size(),
          "whole desktop snapshot excludes previously minimized windows");
    m.assign(pinned->group,Left,false);
    check(all.resolve(d,match,cancel)&&all.stage(d,match)&&pinned->pinned&&pinned->side==Right&&
          !IsRectEmpty(&pinned->planned)&&IsIconic(f[2]),"all-group restore pins the side and defers background placement");
    app.apply(true);pump(385);
    auto bad=disk;bad.rows[0].side=99;
    check(!bad.write(path)&&disk.read(path),"invalid replacement leaves previous file intact");
    auto box=Desktop::rebase(rect(1900,880,800,400),rect(0,0,2560,1440),rect(0,40,1280,720));
    check(box.right==1280&&box.bottom<=760&&width(box)==400,"rescale and clamp layout to new work area");
    DeleteFile(path.c_str());
}
void compatibility(Manager& app,HWND fixture){
    auto add=[&](UINT kind){
        DWORD_PTR result=0;
        SendMessageTimeout(fixture,spawnCase,kind,0,SMTO_ABORTIFHUNG|SMTO_BLOCK,1000,&result);
        return HWND(result);
    };
    app.choose(fixture,false);pump(330);
    auto attached=add(8);pump(330);
    auto& m=app.model;
    check(attached&&m.get(attached)&&m.family(m.get(attached))==m.get(fixture),
          "owned task window links to a tracked manual owner");
    if(m.get(attached)){
        auto identity=m.get(attached)->identity;
        m.regroup(false);m.split(m.get(fixture)->group);
        check(m.get(attached)->group==m.get(fixture)->group&&!m.detach(m.get(attached)),
              "split and individual mode cannot separate an owned family");
        app.command(ACT_DESKTOP);pump(400);
        check(IsIconic(fixture)&&!IsWindowVisible(attached)&&m.get(attached)&&m.get(attached)->identity==identity,
              "hidden owned window survives parking and rescan");
        check(app.dismiss(fixture)&&m.get(attached)&&m.get(attached)->dismissed,
              "dismiss moves the entire owned family");
        app.choose(fixture,false);pump(420);
        check(IsWindowVisible(attached)&&!IsIconic(attached)&&m.get(attached)&&!m.get(attached)->dismissed,
              "restoring owner also restores its task window");
        Desktop reverse;reverse.screen=app.frame;
        bool reverseOrder=reverse.discover(attached,false);
        if(reverseOrder)reverse.model.get(attached)->manual=true;
        check(reverseOrder&&reverse.discover(fixture,false)&&reverse.model.get(fixture)->manual&&
              reverse.model.get(fixture)->group==reverse.model.get(attached)->group,
              "late owner adopts the child's existing manual group");
        PostMessage(attached,WM_CLOSE,0,0);pump(260);
    }
    auto blank=add(0),task=add(1),resize=add(2),custom=add(3),top=add(4),helper=add(6);
    pump(460);
    auto item=app.model.get(blank);
    check(item&&!item->title.empty()&&titleOf(blank).empty(),"untitled main window has a nonempty app fallback label");
    check(task&&app.model.get(task)&&!(GetWindowLongPtr(task,GWL_STYLE)&WS_MINIMIZEBOX),
          "frameless task window enters through show notification without minimize style");
    check(resize&&app.model.get(resize),"resizable custom frame enters without standard caption");
    check(top&&helper&&!app.model.get(top)&&!app.model.get(helper)&&!IsIconic(top)&&!IsIconic(helper),
          "topmost and nonactivating helpers stay untouched");
    check(custom&&!app.model.get(custom),"ambiguous layered popup is left alone");
    auto delayed=add(5);pump(160);
    check(delayed&&!app.model.get(delayed),"tiny startup frame not mistaken for a main window");
    pump(1400);
    check(app.model.get(delayed)!=nullptr,"one deferred scan picks up expanded window after initialization");
    auto owned=add(7);pump(370);
    check(owned&&GetWindow(owned,GW_OWNER)&&possibleMain(owned)&&app.model.get(owned),
          "show event discovers main frame with hidden same-process owner");
    vector<InspectTarget> inspected;
    auto sub=makeInspector(app.desk,app.rail,app.options,inspected,ACT_RESCAN,ACT_CHECK);
    auto target=[&](HWND w){
        for(auto& t:inspected)if(t.window==w)return t;
        return InspectTarget{};
    };
    check(sub&&target(custom).valid()&&target(top).valid()&&!target(helper).valid(),
          "on-demand inspector shows custom and topmost windows, skips inactive helpers");
    if(sub)DestroyMenu(sub);
    auto ck=app.desk.inspect(custom,nullptr,true);
    auto report=reportFor(ck,windowState(app.desk,app.rail,app.options,custom,ck),true);
    check(ck.status==WindowStatus::Custom&&report.find(L"Example custom window")==wstring::npos&&
          report.find(L":\\")==wstring::npos&&report.find(L"0x")!=wstring::npos,
          "report describes class and style without caption or executable path");
    auto wrong=target(custom);wrong.pid=0;
    check(!app.tryEnroll(wrong)&&!app.tryEnroll(target(top)),"revalidates target identity and restrictions before adding");
    bool entered=app.tryEnroll(target(custom));pump(360);
    check(entered&&app.model.get(custom)&&app.model.focus==custom,"explicitly enroll a nonstandard application window");
    app.choose(fixture,false);pump(420);
    check(app.model.get(custom)&&IsIconic(custom)&&app.model.get(custom)->optedIn,
          "manual selection survives rescans and parks with the group");
    app.choose(task,false);pump(400);
    check(app.model.focus==task&&!IsIconic(task),"frameless window returns to foreground");
    app.choose(fixture,false);pump(390);
    check(IsIconic(task)&&IsIconic(resize),"nonstandard frames minimize on switch");
    if(auto item=app.model.get(task)){
        auto key=item->app;
        wchar_t here[MAX_PATH]{};GetCurrentDirectory(MAX_PATH,here);
        app.desk.rules.path=wstring(here)+L"\\build\\test-rules.ini";
        app.setRule(key,Rule::KeepVisible);pump(370);
        check(app.desk.rules.read(key)==Rule::KeepVisible&&!IsIconic(task),"keep-visible rule survives a scan and a settings read");
        app.setRule(key,Rule::Ignore);pump(350);
        check(!app.model.get(task)&&!IsIconic(task),"ignored apps are restored and stay outside management");
        app.setRule(key,Rule::Default);pump(360);
        check(app.model.get(task)&&app.desk.rules.read(key)==Rule::Default,"resetting the rule enrolls the app again");
        DeleteFile(app.desk.rules.path.c_str());app.desk.rules.path.clear();
    }
    app.setEnabled(false);pump(410);
    check(!IsIconic(task)&&!IsIconic(custom)&&!IsIconic(resize)&&!IsIconic(blank),
          "manual and frameless windows restored on pause");
    for(auto w:{blank,task,resize,custom,top,helper,delayed,owned})if(w&&pidOf(w)==fixturePid)PostMessage(w,WM_CLOSE,0,0);
    pump(200);
    check(!target(custom).valid(),"closing a manually added window invalidates its inspector entry");
    auto opening=add(5);
    app.setEnabled(true);
    bool pending=opening&&!app.model.get(opening);
    pump(1530);
    check(pending&&app.model.get(opening),"enable rechecks a window already initializing before hooks were installed");
    app.setEnabled(false);pump(410);
    if(opening&&pidOf(opening)==fixturePid)PostMessage(opening,WM_CLOSE,0,0);
}
int suite(const wstring& desk){
    policy();
    auto child=launch(L"--fixture",desk);
    if(!child.hProcess)return 3;
    fixturePid=child.dwProcessId;
    HWND f[N]{};
    for(int n=0;n<50;n++){
        pump(80);
        EnumWindows([](HWND w,LPARAM target)->BOOL{
            if(pidOf(w)==fixturePid){
                int k=int((intptr_t)GetProp(w,L"FixtureNo"))-1;
                if(k>=0&&k<N)((HWND*)target)[k]=w;
            }
            return TRUE;
        },(LPARAM)f);
        if(f[0]&&IsWindowVisible(f[0]))break;
    }
    if(!std::all_of(f,f+N,[](HWND w){return w&&IsWindow(w);})){
        printf("Fixture creation failed, error %lu\n",GetLastError());return 4;
    }
    pump(300);RECT original=bounds(f[0]),tools=bounds(f[4]),orig1=bounds(f[1]);
    check(IsIconic(f[3])&&IsZoomed(f[2]),"fixture has minimized and maximized windows");
    Manager app;app.start();cursorTests(app);
    app.options.together=false;app.options.sides=Left;app.setEnabled(true);pump(600);
    check(app.model.items.size()==N-1 && !app.model.get(f[4]),"tool windows excluded from inventory");
    check(app.hooks.size()>=5,"WinEvent subscriptions established");
    if(!app.model.get(f[0])||!app.model.get(f[1])){
        printf("Cannot proceed without fixture windows.\n");
        app.stop();PostMessage(f[0],WM_APP+60,0,0);CloseHandle(child.hProcess);return 5;
    }
    if(app.model.focus!=f[0])app.choose(f[0],false);
    pump(400);
    check(!IsIconic(f[0])&&IsIconic(f[1])&&IsIconic(f[2])&&IsIconic(f[3]),"select one while parking background windows");
    check(bounds(f[0]).left>=app.frame.lane()-16,"main window leaves room for thumbnails");
    auto count=app.rail.cards.size();
    check(count>0&&int(count)==app.frame.capacity(),"visible thumbnail count is capped by screen size");
    int dwm=0,direct=0;
    for(auto& c:app.rail.cards){
        if(c->pages[0].thumb)dwm++;
        if(c->pages[0].projected)direct++;
    }
    BOOL comp=FALSE;DwmIsCompositionEnabled(&comp);
    printf("DWM composition=%d thumbnails=%d/%zu, screen=%d x %d DPI=%d\n",comp,dwm,count,width(app.frame.work),height(app.frame.work),app.frame.dpi);
    check(!comp||dwm==int(count),"DWM registration for minimized sources");
    printf("3D pages=%d/%zu\n",direct,count);
    check(!app.rail.device.ready()||direct==int(count),"perspective visuals enabled on compatible systems");
    if(count){
        auto key=app.rail.cards.front()->key;
        app.rail.cards.front()->enter();pump(510);
        auto c=cardFor(app.rail,key);
        check(c && c->hover && c->tip && IsWindowVisible(c->overlay),"hover title and composited icon overlay");
        if(c)c->leave();
        pump(220);
        PostMessage(app.host,MSG_WHEEL,1,Left);pump(250);
        check(app.rail.offset[0]==1,"wheel reveals overflow");
    }
    app.systemMotion=true;
    testRails(app,f);
    speedTests(app,f);
    generalTests(app,f);
    SendMessage(app.host,MSG_PICK,(WPARAM)f[1],0);
    check(!comp||GetSystemMetrics(SM_REMOTESESSION)||app.flight.thumb,"DWM transition starts for a visible source");
    check(!app.flight.projected.thumb||app.flight.composed,"DirectComposition accepts the complete outgoing keyframe sequence");
    check(!app.rail.device.ready()||GetSystemMetrics(SM_REMOTESESSION)||app.flight.projected.thumb,
          "outgoing window rotates in 3D during transition");
    pump(390);
    check(!app.flight.thumb&&!app.flight.view,"transition resources released on completion");
    app.choose(f[0],false);pump(75);
    auto returning=app.flight.view;
    app.choose(f[1],false);
    check(!returning||(app.flight.view==returning&&app.flight.toProgress==0&&app.flight.fromProgress>0),
          "reverse a flight in place from its current transform");
    pump(325);
    for(int k=0;k<8;k++){app.choose(f[k%2],false);pump(46);}
    pump(450);
    check(app.model.focus==f[1]&&!IsIconic(f[1])&&IsIconic(f[0])&&!app.flight.view&&!app.clock.pending,
          "animated rapid reversal converges on latest request and stops its frame clock");
    check(IsIconic(f[0])&&!IsIconic(f[1])&&app.model.focus==f[1],"switch using a rail command");
    workspaceCommands(app,f);
    app.rail.hide();app.rail.device.checked=true;app.redraw();
    app.choose(f[0],false);
    check(!comp||GetSystemMetrics(SM_REMOTESESSION)||(app.flight.thumb&&!app.flight.composed),
          "public DWM fallback starts without a shared visual");
    pump(480);
    check(!app.flight.view&&!app.clock.pending,"fallback releases its thumbnail and disarms the clock");
    app.rail.hide();app.redraw();app.choose(f[1],false);pump(410);
    SendMessage(app.host,MSG_JOIN,(WPARAM)f[0],MAKELPARAM(420,330));pump(390);
    check(!IsIconic(f[1])&&!IsIconic(f[0])&&app.model.group(app.model.active).size()==2,"drop into current stage");
    app.command(ACT_TILE);pump(370);
    RECT a=bounds(f[0]),b=bounds(f[1]),both{};
    check(!IntersectRect(&both,&a,&b),"tile two windows");
    workspaceTests(app,f);
    app.choose(f[2],false);pump(400);app.choose(f[0],false);pump(390);
    auto anew=bounds(f[0]),bnew=bounds(f[1]);
    check(!IsIconic(f[1])&&EqualRect(&a,&anew)&&EqualRect(&b,&bnew),"group layout survives round trip");
    app.detach(f[0]);pump(390);
    check(IsIconic(f[0])&&!IsIconic(f[1])&&app.model.focus==f[1],"remove a window from a stage");
    app.command(ACT_DESKTOP);pump(370);
    check(!app.model.active&&IsIconic(f[1])&&!app.rail.cards.empty(),"show desktop leaves recent groups visible");
    app.command(ACT_DESKTOP);pump(380);
    check(app.model.active&&!IsIconic(f[1]),"return from desktop");
    app.option(1);pump(350);
    check(app.rail.cards.empty()&&IsWindowVisible(app.rail.edge[0])&&IsWindowVisible(app.rail.edge[1]),"auto-hide frees both columns of previews");
    PostMessage(app.host,MSG_EDGE,Left,0);pump(180);
    check(!app.rail.cards.empty(),"edge reveal");
    app.option(1);pump(370);
    app.option(3);pump(360);
    check(app.model.get(f[0])->group!=app.model.get(f[5])->group,"manual groups take priority over app grouping");
    registerType(testClass,fixtureProc);
    HWND full=CreateWindowEx(WS_EX_TOOLWINDOW,testClass,L"QA fullscreen",WS_POPUP,
              app.frame.full.left,app.frame.full.top,width(app.frame.full),height(app.frame.full),
              nullptr,nullptr,module,nullptr);
    check(full!=nullptr,"fullscreen fixture created in test controller");
    ShowWindow(full,SW_SHOWNOACTIVATE);app.updateForeground(full,false);
    check(app.desk.suspended&&app.rail.cards.empty()&&!IsWindowVisible(app.rail.edge[0])&&!IsWindowVisible(app.rail.edge[1]),"fullscreen releases previews and both edge sensors");
    DestroyWindow(full);app.updateForeground(f[1],false);pump(390);
    check(!app.desk.suspended&&!app.rail.cards.empty(),"rail returns after leaving fullscreen");
    ShowWindowAsync(f[7],SW_SHOWNOACTIVATE);pump(20);app.updateForeground(f[7],false);pump(370);
    check(app.model.focus==f[7]&&IsIconic(f[1]),"focus change from outside the rail selects the new group");
    app.option(5);pump(290);
    if(!app.rail.cards.empty()){
        auto& c=app.rail.cards.front();c->enter();
        check(c->open==1&&c->motion==false,"motion off opens immediately");c->leave();
    }
    // A restored background layout can cover one edge and hide four cards.
    // Measure the same selected group and visible shelf at both endpoints.
    app.choose(f[1],false);pump(520);
    auto beforeCards=app.rail.cards.size();
    auto beforeGdi=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    auto beforeUser=GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS);
    for(int k=0;k<24;k++){
        app.choose(f[k%2],false);pump(65);
    }
    pump(700);
    auto afterGdi=GetGuiResources(GetCurrentProcess(),GR_GDIOBJECTS);
    auto afterUser=GetGuiResources(GetCurrentProcess(),GR_USEROBJECTS);
    printf("SWITCH x24 GDI %lu->%lu USER %lu->%lu\n",beforeGdi,afterGdi,beforeUser,afterUser);
    printf("SHELF before=%zu after=%zu\n",beforeCards,app.rail.cards.size());
    check(app.model.focus==f[1]&&beforeCards==app.rail.cards.size()&&beforeCards!=0,
          "handle samples compare the same foreground and visible shelf size");
    check(afterGdi<=beforeGdi+5&&afterUser<=beforeUser+6,"no accumulating UI handles after rapid switching");
    app.option(5);pump(420);
    profile(app);
    check(app.dismiss(f[2])&&app.dismiss(f[3]),"both auto-minimized and previously minimized windows can be removed");
    app.setEnabled(false);pump(600);
    a=bounds(f[0]);b=bounds(f[1]);auto toolNow=bounds(f[4]);
    check(EqualRect(&a,&original)&&EqualRect(&b,&orig1),"restore original positions and dimensions");
    check(!IsIconic(f[2])&&IsZoomed(f[2]),"restore maximized state");
    check(IsIconic(f[3]),"do not restore windows minimized before launch");
    check(EqualRect(&tools,&toolNow)&&!IsIconic(f[4]),"tool window remains untouched");
    check(!app.moveHook&&app.hooks.empty()&&app.rail.cards.empty(),"pause releases event hooks and thumbnail windows");
    app.setEnabled(true);pump(430);app.choose(f[0],false);app.setEnabled(false);pump(390);
    check(!IsIconic(f[1])&&!IsIconic(f[2])&&!IsIconic(f[0])&&!app.flight.view,"pause during an asynchronous switch restores visible windows");
    app.options.together=true;app.setEnabled(true);pump(500);
    check(app.model.get(f[0])->group==app.model.get(f[5])->group,"same executable grouped automatically");
    app.choose(f[1],false);pump(380);
    ShowWindowAsync(f[1],SW_SHOWMINNOACTIVE);pump(430);
    check(IsIconic(f[1])&&!app.model.get(f[1])->parked,"manual minimization stays distinct");
    PostMessage(f[8],WM_CLOSE,0,0);
    for(int k=0;k<25&&app.model.get(f[8]);k++)pump(55);
    if(app.model.get(f[8]))printf("Destroyed valid=%d hooks=%zu busy=%d pending=%d moving=%d suspended=%d\n",
        IsWindow(f[8]),app.hooks.size(),app.rail.busy(),app.syncPending,app.desk.inMove,app.desk.suspended);
    check(!app.model.get(f[8]),"destroyed windows removed by event notification");
    compatibility(app,f[0]);
    app.stop();pump(400);
    check(IsIconic(f[1])&&IsIconic(f[3]),"exit keeps user-minimized windows minimized");
    PostMessage(f[0],WM_APP+60,0,0);WaitForSingleObject(child.hProcess,1600);CloseHandle(child.hProcess);
    printf("RESULT failures=%d\n",failures);
    return failures?1:0;
}
}
int wmain(int argc,wchar_t** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    wstring mode=argc>1?argv[1]:L"";
    if(mode==L"--release"){
        int v=updates::latest();
        printf("Release check current=%d latest=%d\n",updates::current(),v);return v<0?1:0;
    }
    if(mode==L"--running"){
        HWND w=FindWindow(instance::control,brand);
        if(!w){puts("No StageLite instance");return 1;}
        printf("revision=%lld outerNear=%lld\n",instance::ask(w,instance::Revision),instance::ask(w,instance::OuterNear));
        if(instance::ask(w,instance::Version)>=3||instance::ask(w,instance::Revision)>=3)
            printf("administrator=%lld limited=%lld limitedCards=%lld pinch=%lld glass=%lld\n",
                   instance::ask(w,instance::Administrator),instance::ask(w,instance::LimitedCount),
                   instance::ask(w,instance::LimitedCards),instance::ask(w,instance::PinchEnabled),
                   instance::ask(w,instance::GlassEnabled));
        printf("StageLite pid=%lu version=%lld enabled=%lld sides=%lld angle=%lld speed=%lld%% motion=%lld left=%lld right=%lld 3D=%lld\n",
               pidOf(w),instance::ask(w,instance::Version),instance::ask(w,instance::Enabled),
               instance::ask(w,instance::ShelfMode),instance::ask(w,instance::Angle),instance::ask(w,instance::Rate),
               instance::ask(w,instance::Motion),instance::ask(w,instance::LeftCount),instance::ask(w,instance::RightCount),
               instance::ask(w,instance::DirectCount));
        return instance::ask(w,instance::Version)==3?0:2;
    }
    if(mode.empty()){
        wstring name=L"StageLiteQA_"+std::to_wstring(GetCurrentProcessId());
        HDESK desktop=CreateDesktop(name.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
        if(!desktop){printf("Cannot create isolated test desktop: %lu\n",GetLastError());return 10;}
        auto child=launch(L"--suite "+name,name);if(!child.hProcess){CloseDesktop(desktop);return 11;}
        WaitForSingleObject(child.hProcess,90000);
        DWORD code=0;GetExitCodeProcess(child.hProcess,&code);
        CloseHandle(child.hProcess);CloseDesktop(desktop);return (int)code;
    }
    if(mode==L"--policy"){policy();return failures;}
    module=GetModuleHandle(nullptr);
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    gp::GdiplusStartupInput init;ULONG_PTR token=0;gp::GdiplusStartup(&token,&init,nullptr);
    INITCOMMONCONTROLSEX controls{sizeof controls,ICC_WIN95_CLASSES};InitCommonControlsEx(&controls);
    int status=0;
    if(mode==L"--render")status=renderPanel();
    else if(mode==L"--fixture")status=fixtures();
    else if(mode==L"--suite"&&argc==3)status=suite(argv[2]);
    else if(mode==L"--panel"){
        Manager a;a.start();a.setEnabled(true);
        // Make the normally transient tray popup independently targetable in QA.
        SetWindowLongPtr(a.panel.window,GWLP_HWNDPARENT,0);
        SetWindowLongPtr(a.panel.window,GWL_EXSTYLE,WS_EX_APPWINDOW|WS_EX_TOPMOST);
        a.panel.open(a.frame,true);
        for(int t=0;t<1200&&IsWindowVisible(a.panel.window);t++)pump(100);
        a.stop();
    }
    gp::GdiplusShutdown(token);CoUninitialize();return status;
}
