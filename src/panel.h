#pragma once
#include "design.h"
#include "sheet.h"
#include "startup.h"

constexpr UINT MSG_PANEL=WM_APP+18;
constexpr int SPACE_MENU=66,STYLE_MENU=67,THEME_ROW=68,STYLE_FIRST=80,THEME_FIRST=84;
constexpr const wchar_t* themeNames[]={L"跟随系统",L"浅色",L"深色"};
constexpr const wchar_t* styleNames[]={L"极速",L"自然",L"灵动"};
constexpr int POSITION_FIRST=30,ANGLE_FIRST=40,DIRECTION_FIRST=50,SPEED_BASE=30000;
constexpr int TAB_ROW=60,OPT_GLASS=61,OPT_PINCH=62,OPT_STARTUP=63,OPT_ADMIN=64,OPT_UPDATE=65;
constexpr const wchar_t* directionLabels[]={L"外侧更近",L"内侧更近"};
constexpr Sides sideChoices[]={Left,Both,Right};
constexpr const wchar_t* sideLabels[]={L"左侧",L"双侧",L"右侧"};
constexpr const wchar_t* angleLabels[]={L"24°",L"40°",L"54°"};
inline int choiceIndex(Sides s){return s==Left?0:s==Both?1:2;}
inline constexpr wchar_t panelType[]=L"StageLite.Controls";
inline bool darkMode(){
    DWORD light=1,size=4;
    RegGetValue(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&light,&size);
    return light==0;
}
struct Panel{
    static constexpr int W=360,H=694;
    static constexpr int order[]={0,SPACE_MENU,TAB_ROW,8,9,11,1,2,3,4,5,STYLE_MENU,10,6,7};
    static constexpr int more[]={0,SPACE_MENU,TAB_ROW,OPT_GLASS,OPT_PINCH,OPT_STARTUP,OPT_ADMIN,OPT_UPDATE,THEME_ROW,6,7};
    static constexpr int speedStart=128,speedEnd=270;
    HWND owner{},window{};
    Options* opt=nullptr;
    bool enabled=true,dark=false,hotkey=true,keyboard=false;
    bool general=false,admin=false,checking=false,acrylic=false,highContrast=false;
    Startup startup;
    Startup::State login=Startup::State::Off;
    int dpi=96,hover=-1,focus=0,pressed=-1,windows=0,sets=0;
    int dragSpeed=0;
    static int rateAt(int x){
        int raw=speedMin+MulDiv(clamp(x,speedStart,speedEnd)-speedStart,speedMax-speedMin,speedEnd-speedStart);
        return snapSpeed(raw);
    }
    static int rateX(int rate){return speedStart+MulDiv(rate-speedMin,speedEnd-speedStart,speedMax-speedMin);}
    void track(int x){
        int value=rateAt(x);
        if(value!=dragSpeed){dragSpeed=value;refresh();}
    }
    std::unique_ptr<optics::Renderer> gpu;
    motion::Clock renderClock;
    Sheet sheet;
    std::array<Spring,13> values{};
    Spring mx,my,reach,lift,pressure,cx,cy,rx,ry,tab,mode;
    bool followMotion=true,painting=false,betweenDisplays=false;
    LONGLONG lastTick=0,lastChange=0;
    static constexpr UINT idle=50,reconnect=51;
    bool themeDark()const{return highContrast?GetRValue(GetSysColor(COLOR_WINDOW))<128:
        opt->theme==0?darkMode():opt->theme==2;}
    void wake(){
        if(!gpu)return;
        KillTimer(window,idle);renderClock.request();
    }
    void refresh(){
        if(gpu){gpu->upload=true;wake();}
        else if(window&&IsWindowVisible(window))InvalidateRect(window,nullptr,FALSE);
    }
    void endGlass(){
        KillTimer(window,idle);KillTimer(window,reconnect);
        sheet.clear();gpu.reset();renderClock.close();
    }
    void clipWindow(){
        RECT r{};GetClientRect(window,&r);
        gp::GraphicsPath mask;continuous(mask,0,0,float(width(r)),float(height(r)),scaled(28,dpi));
        gp::Graphics graphics(window);gp::Region shape(&mask);
        HRGN region=shape.GetHRGN(&graphics);
        if(region&&!SetWindowRgn(window,region,TRUE))DeleteObject(region);
    }
    void setTheme(){
        dark=themeDark();
        int flag=dark;
        DwmSetWindowAttribute(window,backdrop::darkMode,&flag,sizeof flag);
        mode.target=dark;sheet.dirty=sheet.active();refresh();
    }
    void systemMaterial(bool allow){
        int type=allow?backdrop::transient:backdrop::none;
        auto hr=DwmSetWindowAttribute(window,backdrop::systemType,&type,sizeof type);
        acrylic=allow&&SUCCEEDED(hr);
        MARGINS margin=acrylic?MARGINS{-1,-1,-1,-1}:MARGINS{1,1,1,1};
        if(FAILED(DwmExtendFrameIntoClientArea(window,&margin)))acrylic=false;
    }
    void material(){
        endGlass();
        HIGHCONTRAST hc{};hc.cbSize=sizeof hc;
        highContrast=SystemParametersInfo(SPI_GETHIGHCONTRAST,sizeof hc,&hc,0)&&(hc.dwFlags&HCF_HIGHCONTRASTON);
        BOOL motion=TRUE;SystemParametersInfo(SPI_GETCLIENTAREAANIMATION,0,&motion,0);followMotion=motion;
        systemMaterial(false);setTheme();
        if(IsWindowVisible(window))startGlass();
    }
    void fallback(){
        endGlass();
        systemMaterial(opt->glass&&!highContrast);
        InvalidateRect(window,nullptr,FALSE);
    }
    // Desktop duplication is per output. Never stretch the last column of
    // one monitor across the other half of a panel that straddles two GPUs.
    bool spansDisplays()const{
        if(GetSystemMetrics(SM_CMONITORS)<2)return false;
        RECT r{};GetWindowRect(window,&r);
        HMONITOR main=MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST);
        for(int x:{int(r.left),int(r.right-1)})for(int y:{int(r.top),int(r.bottom-1)}){
            HMONITOR at=MonitorFromPoint({x,y},MONITOR_DEFAULTTONULL);
            if(at&&at!=main)return true;
        }
        return false;
    }
    void startGlass(){
        betweenDisplays=false;
        if(!opt->glass||highContrast||gpu)return;
        if(spansDisplays()){betweenDisplays=true;fallback();return;}
        auto device=std::make_unique<optics::Renderer>();
        if(!device->init(window,dpi)||!device->sample(75)){
            device.reset();fallback();return;
        }
        if(acrylic)systemMaterial(false);
        gpu=std::move(device);
        renderClock.init(window);
        MONITORINFOEX m{};m.cbSize=sizeof m;
        DEVMODE current{};current.dmSize=sizeof current;
        if(GetMonitorInfo(gpu->display,&m)&&EnumDisplaySettings(m.szDevice,ENUM_CURRENT_SETTINGS,&current)&&
           current.dmDisplayFrequency>=24&&current.dmDisplayFrequency<=600){
            renderClock.period=motion::frequency()/min(120ul,current.dmDisplayFrequency);
        }
        tab.reset(general);mode.reset(dark);lift.reset(0);pressure.reset(0);
        cx.reset(-200);cy.reset(-200);rx.reset(12);ry.reset(12);
        mx.reset(70);my.reset(30);reach.reset(0);
        lastTick=lastChange=motion::ticks();
        frame(true);
    }
    optics::Vec control(int id,int x)const{
        if(id==0)return {319,35,24,15};
        if(id==SPACE_MENU)return {235,26,48,13};
        if(id==TAB_ROW)return {x<180?100.5f:259.5f,86,79.5f,14};
        if(id==STYLE_MENU)return {89.5f,604,25,12};
        if(id==6)return {66,660,50,16};
        if(id==7)return {310,660,32,16};
        if(id>=OPT_GLASS&&id<=OPT_UPDATE){
            if(id>=OPT_ADMIN)return {286,float(rowY(id)+35),43,16};
            return {310,float(rowY(id)+35),21,13};
        }
        if(id==10)return {float(rateX(dragSpeed?dragSpeed:opt->speed)),604,12,12};
        if(id==3)return {x<270?241.f:299.f,472,29,12};
        if(id>=1&&id<=5)return {310,float(384+(id-1)*44),21,13};
        if(id==11)return {x<237?191.f:282.f,328,45,13};
        if(id==8||id==9||id==THEME_ROW)return {176.f+clamp((x-146)/60,0,2)*60.f,
            id==8?240.f:id==9?284.f:606.f,30,13};
        return {-200,-200,1,1};
    }
    void point(int x,int y,int id){
        if(!gpu)return;
        mx.target=float(x);my.target=float(y);reach.target=1;
        lift.target=id>=0&&!sheet.active()?1.f:0.f;
        if(lift.target>0){
            auto c=control(id,x);
            if(lift.pos<.025f||std::abs(cx.pos-c.x)+std::abs(cy.pos-c.y)>150){
                cx.reset(c.x);cy.reset(c.y);rx.reset(c.z);ry.reset(c.w);
            }
            cx.target=c.x;cy.target=c.y;rx.target=c.z;ry.target=c.w;
        }
        wake();
    }
    bool step(float dt,bool snap){
        bool animate=!snap&&followMotion&&opt->motion;
        dt*=opt->speed*.01f;
        bool active=false;
        for(auto s:{&mx,&my,&cx,&cy,&rx,&ry})active|=s->drive(dt,40,animate,.045f);
        for(auto s:{&lift,&reach,&pressure})active|=s->drive(dt,36,animate);
        tab.target=general;
        active|=tab.drive(dt,30,animate);
        active|=mode.drive(dt,26,animate);
        active|=sheet.open.drive(dt,23,animate);
        auto& uniforms=gpu->scene;
        uniforms.state={clamp(mode.pos,0.f,1.f),float(general),tab.pos,0};
        uniforms.light={mx.pos,my.pos,reach.pos,pressure.pos};
        uniforms.button={cx.pos,cy.pos,rx.pos,ry.pos};
        int targets[]={enabled,opt->recent,opt->fit,opt->desktop,opt->motion,opt->glass,opt->pinch,
            login==Startup::State::On,choiceIndex(opt->sides),opt->depth-1,!opt->outerNear,!opt->together,opt->theme};
        static_assert(std::size(targets)==std::tuple_size<decltype(values)>::value);
        for(size_t k=0;k<values.size();++k){
            values[k].target=float(targets[k]);
            active|=values[k].drive(dt,32,animate);
        }
        uniforms.switches={values[0].pos,values[1].pos,values[2].pos,values[3].pos};
        uniforms.extra={values[4].pos,values[5].pos,values[6].pos,values[7].pos};
        uniforms.choice={values[8].pos,values[9].pos,values[10].pos,values[11].pos};
        uniforms.hover={lift.pos,0,0,0};
        uniforms.slide={min(12.f,std::abs(tab.velocity)*1.18f),values[12].pos,0,0};
        uniforms.pop={float(sheet.left),float(sheet.top),float(sheet.w),float(sheet.h)};
        uniforms.reveal={sheet.open.pos,sheet.upper?238.f:90.f,sheet.upper?26.f:604.f,0};
        return active;
    }
    void frame(bool first=false){
        if(!gpu||painting)return;
        painting=true;
        auto now=motion::ticks();
        float dt=clamp(float(now-lastTick)/motion::frequency(),.001f,.045f);
        lastTick=now;
        bool animation=step(dt,first);
        bool changed=!first&&gpu->sample();
        if(changed)lastChange=now;
        if(sheet.root&&!sheet.active()&&sheet.open.pos==0)sheet.clear();
        bool repaint=first||animation||changed||gpu->upload||sheet.dirty;
        if(gpu->upload){
            Surface pixels(gpu->widthPx,gpu->heightPx);
            if(!pixels.pixels)gpu->lost=true;
            else{
                paint(pixels,false,true);gpu->transfer(gpu->day,pixels);
                paint(pixels,true,true);gpu->transfer(gpu->night,pixels);
            }
            gpu->upload=false;
        }
        if(sheet.root&&!sheet.upload(*gpu,dpi,dark))gpu->lost=true;
        if(repaint&&!gpu->lost)gpu->present();
        painting=false;
        if(gpu->lost){fallback();return;}
        if(animation||gpu->compare||now-lastChange<motion::frequency()/5){
            if(gpu->cheap)SetTimer(window,idle,32,nullptr);
            else renderClock.request();
        }else SetTimer(window,idle,80,nullptr);
    }
    static int rowY(int id){return 218+(id-OPT_GLASS)*70+(id>=OPT_ADMIN?14:0);}
    void drawGeneral(Paint& p){
        p.section(218,210);p.section(442,140);
        auto startupHint=login==Startup::State::Moved?L"启动路径已变更，点按更新":
            login==Startup::State::Unavailable?L"启动文件夹不可用，请检查权限":L"登录 Windows 时以普通权限启动";
        auto sheet=[&](int id,const wchar_t* title,const wchar_t* detail,const wchar_t* action=nullptr,bool inactive=false){
            int y=rowY(id);
            p.glyph(id,40,y+24,p.muted);
            if(!p.liquid&&hover==id&&!inactive)p.r(22,y+4,316,62,12,p.hot);
            p.label(title,56,y+10,180,26,14,p.ink,true);
            p.label(detail,56,y+33,action?183:228,24,11.6f,p.muted);
            if(action){
                p.r(243,y+19,86,32,16,p.night?0x38a6c5ff:0x18ffffff);
                p.label(action,243,y+19,86,32,12.5f,inactive?p.muted:p.accent,true,1);
            }else p.toggle(292,y+24,id==OPT_GLASS?opt->glass:id==OPT_PINCH?opt->pinch:login==Startup::State::On);
        };
        sheet(OPT_GLASS,L"液态玻璃",highContrast?L"高对比度模式下使用实色背景":(!opt->glass?L"开启后实时采样面板后方的桌面":gpu?L"实时折射 · 不保存屏幕内容":L"兼容模式 · 实时折射不可用"));
        sheet(OPT_PINCH,L"双指捏合移出侧栏",L"在预览上向内捏合，应用继续运行");
        sheet(OPT_STARTUP,L"开机自启动",startupHint);
        sheet(OPT_ADMIN,L"兼容管理员应用",admin?L"本次运行已获得管理员权限":L"管理以更高权限运行的窗口",admin?L"已启用":L"本次启用",admin);
        sheet(OPT_UPDATE,L"软件更新",L"从 GitHub 检查最新正式版",checking?L"检查中…":L"检查更新",checking);
        p.glyph(69,40,606,p.muted);
        p.label(L"外观",56,584,60,44,14,p.ink);
        p.segment(584,opt->theme,themeNames);
    }
    void paint(Surface& temp,bool night,bool live){
        if(!temp.pixels)return;
        {
            gp::Bitmap bitmap(temp.w,temp.h,temp.w*4,PixelFormat32bppPARGB,(BYTE*)temp.pixels);
            gp::Graphics g(&bitmap);g.ScaleTransform(dpi/96.f,dpi/96.f);
            Paint p(g,night,live);
            DWORD base=night?0xff1a1d25u:0xffeff2f7u;
            if(acrylic)base=(base&0x00ffffff)|0xac000000;
            g.Clear(gp::Color(live?0u:base));
            p.emblem(20,15,40);
            p.label(L"轻台",70,10,126,28,18,p.ink,true);
            wstring detail=enabled?L"主屏   ·   "+std::to_wstring(windows)+L" 个窗口   ·   "+std::to_wstring(sets)+L" 组":L"已暂停，窗口已还原";
            p.label(detail.c_str(),69,37,211,20,12,p.muted);
            p.toggle(298,23,enabled,1.18f);
            if(enabled){
                p.r(187,13,96,26,13,!live&&hover==SPACE_MENU?p.hot:p.chip);
                p.glyph(66,200,26,p.ink,13);
                p.label(L"工作空间",209,13,60,26,12,p.ink,true,1);
                p.glyph(67,272,26,p.ink,10);
            }
            p.tabs(general,hover==TAB_ROW);
            p.illustration(enabled,*opt,general);
            if(general)drawGeneral(p);
            else{
            p.section(218,132);
            for(int j=0;j<3;j++)p.glyph(j==2?11:8+j,40,240+44*j,p.muted);
            if(!live&&(hover==8||hover==9))p.r(22,221+(hover-8)*44,316,38,9,p.hot);
            p.label(L"侧栏位置",56,218,106,44,14,p.ink);
            p.segment(218,choiceIndex(opt->sides),sideLabels);
            p.label(L"立体角度",56,262,106,44,14,p.ink);
            p.segment(262,opt->depth-1,angleLabels);
            if(!live&&hover==11)p.r(22,309,316,38,9,p.hot);
            p.label(L"景深方向",56,306,106,44,14,p.ink);
            p.segment(306,!opt->outerNear,directionLabels,2);
            auto settings=g.Save();g.TranslateTransform(0,44);
            p.section(318,264);
            const wchar_t* labels[]={L"",L"显示最近使用的窗口",L"自动居中并留出侧边空间",L"同一应用的窗口",L"点按桌面收起窗口",L"切换动画"};
            for(int i=1;i<=5;i++){
                int y=318+(i-1)*44;
                p.glyph(i,40,y+22,p.muted);
                if(!live&&hover==i)p.r(22,y+3,316,38,9,p.hot);
                p.label(labels[i],56,y,190,44,14,p.ink);
                if(i==3){
                    p.r(211,y+8,118,28,14,p.chip);
                    if(!live)p.r(opt->together?213:270,y+10,57,24,12,night?0xcc5a6271:0xdfffffff);
                    p.label(L"一起",212,y,59,44,12.8f,p.ink,opt->together,1);
                    p.label(L"逐个",270,y,58,44,12.8f,p.ink,!opt->together,1);
                }else p.toggle(292,y+11.5f,*opt->option(i));
            }
            if(!live&&hover==10&&opt->motion)p.r(22,541,316,38,9,p.hot);
            auto value=dragSpeed?dragSpeed:opt->speed;
            int cx=rateX(value);
            p.label(L"动画",31,538,34,44,14,opt->motion?p.ink:p.muted);
            p.r(65,548,49,24,12,!live&&hover==STYLE_MENU?p.hot:p.chip);
            p.label((wstring(styleNames[opt->style])+L" ▾").c_str(),65,548,49,24,12,
                    opt->motion?p.accent:p.muted,true,1);
            p.r(speedStart,558,speedEnd-speedStart,4,2,p.chip);
            if(cx>speedStart)p.r(speedStart,558,cx-speedStart,4,2,opt->motion?p.accent:p.track);
            for(int v:{50,100,150,200})
                p.dot(rateX(v),560,1.25f,v<value&&opt->motion?0x99ffffff:p.track);
            p.dot(cx,561,9.5f,0x16041435);p.dot(cx,560.5f,8.9f,0x22000000);
            p.dot(cx,560,8.1f,opt->motion?0xffffffff:0xffdfdfe4);
            if(dragSpeed)p.dot(cx,560,3,p.accent);
            p.label(speedLabel(value).c_str(),282,538,49,44,13,opt->motion?p.accent:p.muted,true,2);
            g.Restore(settings);
            }
            auto footer=g.Save();g.TranslateTransform(0,44);
            if(!live&&hover==6)p.r(12,598,108,36,9,p.hot);
            p.label(L"退出并还原",20,598,108,36,13,p.muted,false,0);
            p.label(hotkey?L"开关   Ctrl + Alt + 空格":L"快捷键被占用",116,598,150,36,12,p.muted,false,2);
            p.r(278,600,64,32,16,!live&&hover==7?0xff0069e4:0xff006cdf);
            p.label(L"完成",278,598,64,36,14,0xffffffff,true,1);
            g.Restore(footer);
            if(keyboard){
                gp::Pen pen(gp::Color(p.accent),1.5f);gp::GraphicsPath path;
                if((focus>=1&&focus<=7)||focus==10)g.TranslateTransform(0,44);
                if(focus==THEME_ROW)roundPath(path,20,585,320,42,16);
                else if(focus==SPACE_MENU)roundPath(path,185,11,100,30,13);
                else if(focus==STYLE_MENU)roundPath(path,63,590,53,28,9);
                else if(focus==0)roundPath(path,294,19,51,33,15);
                else if(focus==TAB_ROW)roundPath(path,18,69,324,34,16);
                else if(focus>=OPT_GLASS&&focus<=OPT_UPDATE)roundPath(path,21,rowY(focus)+3,318,64,12);
                else if(focus==10)roundPath(path,21,540,318,40,10);
                else if(focus==11)roundPath(path,21,308,318,40,10);
                else if(focus>=8)roundPath(path,21,220+44*(focus-8),318,40,10);
                else if(focus<=5)roundPath(path,21,320+44*(focus-1),318,40,10);
                else if(focus==6)roundPath(path,12,598,108,36,9);
                else roundPath(path,275,597,70,38,10);
                g.DrawPath(&pen,&path);
            }
        }
    }
    void draw(HDC dest,RECT rc){
        Surface temp(width(rc),height(rc));if(!temp.pixels)return;
        paint(temp,dark,false);
        BitBlt(dest,0,0,temp.w,temp.h,temp.dc,0,0,SRCCOPY);
    }
    int hit(int x,int y){
        if(sheet.active())return sheet.hit(x,y)>=0?SPACE_MENU:-1;
        if(x<12||x>346)return -1;
        if(enabled&&x>=187&&x<=282&&y>=13&&y<=39)return SPACE_MENU;
        if(x>=283&&y>=10&&y<=60)return 0;
        if(y>=69&&y<103&&x>=18&&x<342)return TAB_ROW;
        if(y>=641&&y<=680)return x<120?6:x>273?7:-1;
        if(general){
            if(y>=584&&y<628)return THEME_ROW;
            for(int id=OPT_GLASS;id<=OPT_UPDATE;id++)
                if(y>=rowY(id)&&y<rowY(id)+70){
                    if((id==OPT_ADMIN&&admin)||(id==OPT_UPDATE&&checking))return -1;
                    return id;
                }
            return -1;
        }
        if(y>=218&&y<306)return (y-218)/44+8;
        if(y>=306&&y<350)return 11;
        if(y>=350)y-=44;
        if(y>=318&&y<538)return (y-318)/44+1;
        if(y>=548&&y<=572&&x>=65&&x<=114&&opt->motion)return STYLE_MENU;
        if(y>=538&&y<582&&x>=speedStart-12&&opt->motion)return 10;
        return -1;
    }
    int setting(int row,int x=-1,int dir=1)const{
        if(row==THEME_ROW)return THEME_FIRST+(x>=144?clamp((x-146)/60,0,2):(opt->theme+dir+3)%3);
        if(row==11)return DIRECTION_FIRST+(x>=144?int(x>=237):int(opt->outerNear));
        int old=row==8?choiceIndex(opt->sides):opt->depth-1;
        int next=x>=144?clamp((x-146)/60,0,2):(old+dir+3)%3;
        return (row==8?POSITION_FIRST:ANGLE_FIRST)+next;
    }
    void act(int what,int x=-1,int dir=1){
        if(what==TAB_ROW){
            general=x<0?!general:x>=180;focus=TAB_ROW;hover=-1;
            if(general)login=startup.state();
            refresh();
        }
        else if(what==10&&opt->motion)PostMessage(owner,MSG_PANEL,SPEED_BASE+100,0);
        else if(what==8||what==9||what==11||what==THEME_ROW)PostMessage(owner,MSG_PANEL,setting(what,x,dir),0);
        else if(what==7)ShowWindow(window,SW_HIDE);
        else if(what>=0)PostMessage(owner,MSG_PANEL,what,0);
    }
#ifdef STAGELITE_QA
    const POINT* fixtureCursor=nullptr; // screen position on the isolated test desktop
#endif
    bool clientCursor(HWND w){
        // WM_SETCURSOR carries the hit-test code, not mouse coordinates.
        POINT pt{};
#ifdef STAGELITE_QA
        if(fixtureCursor)pt=*fixtureCursor;
        else
#endif
        if(!GetCursorPos(&pt))return false;
        if(!ScreenToClient(w,&pt))return false;
        int part=hit(MulDiv(pt.x,96,dpi),MulDiv(pt.y,96,dpi));
        auto cursor=LoadCursor(nullptr,part>=0?IDC_HAND:IDC_ARROW);
        if(!cursor)return false;
        if(GetCursor()!=cursor)SetCursor(cursor);
        return true;
    }
    static LRESULT CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
        if(msg==WM_NCCREATE)SetWindowLongPtr(w,GWLP_USERDATA,(LONG_PTR)((CREATESTRUCT*)lp)->lpCreateParams);
        auto self=(Panel*)GetWindowLongPtr(w,GWLP_USERDATA);
        if(!self)return DefWindowProc(w,msg,wp,lp);
        // Handle the client cursor before DefWindowProc can restore the class
        // arrow. Leave the frame and other windows to the system.
        if(msg==WM_SETCURSOR){
            if(HWND(wp)==w&&LOWORD(lp)==HTCLIENT&&self->clientCursor(w))return TRUE;
            return DefWindowProc(w,msg,wp,lp);
        }
        int x=MulDiv(GET_X_LPARAM(lp),96,self->dpi),y=MulDiv(GET_Y_LPARAM(lp),96,self->dpi);
        int part=self->hit(x,y);
        switch(msg){
        case motion::frame:
            self->renderClock.pending=false;self->frame();return 0;
        case WM_TIMER:
            if(wp==idle||wp==motion::fallbackTimer){
                KillTimer(w,wp);
                if(wp==motion::fallbackTimer)self->renderClock.pending=false;
                self->frame();return 0;
            }
            if(wp==reconnect){
                KillTimer(w,wp);
                if(IsWindowVisible(w)){self->endGlass();self->clipWindow();self->startGlass();self->refresh();}
                return 0;
            }
            break;
        case WM_SHOWWINDOW:if(!wp){self->betweenDisplays=false;self->endGlass();}break;
        case WM_DESTROY:self->endGlass();break;
        case WM_MOVE:
            if(self->gpu||self->betweenDisplays){
                bool split=self->spansDisplays();
                bool recreate=!self->gpu||self->gpu->display!=MonitorFromWindow(w,MONITOR_DEFAULTTONEAREST);
                self->betweenDisplays=split;
                if(split||recreate){
                    if(self->gpu)self->fallback();
                    if(!split&&IsWindowVisible(w))SetTimer(w,reconnect,95,nullptr);
                }else self->wake();
            }
            break;
        case WM_DPICHANGED:{
            auto r=(RECT*)lp;
            self->endGlass();
            MONITORINFO m{};m.cbSize=sizeof m;
            GetMonitorInfo(MonitorFromRect(r,MONITOR_DEFAULTTONEAREST),&m);
            self->dpi=min(int(HIWORD(wp)),(height(m.rcWork)-18)*96/H);
            SetWindowPos(w,nullptr,r->left,r->top,scaled(W,self->dpi),scaled(H,self->dpi),SWP_NOZORDER|SWP_NOACTIVATE);
            SetTimer(w,reconnect,90,nullptr);return 0;
        }
        case WM_NCCALCSIZE:return 0;
        case WM_CLOSE:ShowWindow(w,SW_HIDE);return 0;
        case WM_ACTIVATE:
            if(LOWORD(wp)==WA_INACTIVE)ShowWindow(w,SW_HIDE);
            return 0;
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:{
            PAINTSTRUCT ps{};HDC dc=BeginPaint(w,&ps);RECT rc{};GetClientRect(w,&rc);
            if(!self->gpu)self->draw(dc,rc);
            EndPaint(w,&ps);
            return 0;
        }
        case WM_MOUSEMOVE:{
            TRACKMOUSEEVENT t{sizeof t,TME_LEAVE,w,0};TrackMouseEvent(&t);
            if(self->sheet.active()){
                self->sheet.point(self->sheet.hit(x,y));self->point(x,y,-1);return 0;
            }
            if(self->pressed==10&&self->dragSpeed)self->track(x);
            self->point(x,y,part);
            if(self->hover!=part||self->keyboard){
                bool redraw=!self->gpu||self->keyboard;
                self->hover=part;self->keyboard=false;if(redraw)self->refresh();
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            self->hover=-1;self->lift.target=self->reach.target=0;
            if(self->gpu)self->wake();else self->refresh();
            return 0;
        case WM_LBUTTONDOWN:
            if(self->sheet.active()){
                self->sheet.point(self->sheet.hit(x,y));self->wake();SetCapture(w);return 0;
            }
            if(part>=0){self->point(x,y,part);self->pressure.target=1;self->pressure.velocity=26;}
            if(part<0&&y<65){SendMessage(w,WM_NCLBUTTONDOWN,HTCAPTION,0);return 0;}
            if(part==10&&x<284)self->track(x);
            self->pressed=part;SetCapture(w);return 0;
        case WM_LBUTTONUP:{
            self->pressure.target=0;self->wake();
            if(self->sheet.active()){
                ReleaseCapture();self->sheet.choose(self->owner,self->sheet.hit(x,y));self->wake();return 0;
            }
            int last=self->pressed;bool dragged=self->dragSpeed!=0;
            self->pressed=-1;self->dragSpeed=0;
            ReleaseCapture();
            if(last==10&&dragged){
                self->focus=10;PostMessage(self->owner,MSG_PANEL,SPEED_BASE+rateAt(x),0);
            }else if(last==part && part>=0){
                self->focus=part;
                if(part!=3||x<210||(x>=270)==self->opt->together)self->act(part,x);
            }
            return 0;
        }
        case WM_CAPTURECHANGED:case WM_CANCELMODE:
            self->pressure.target=0;self->wake();
            if(self->pressed!=-1){self->pressed=-1;self->dragSpeed=0;self->refresh();}
            return 0;
        case WM_KEYDOWN:
            if(self->sheet.active()){self->sheet.key(self->owner,wp);self->wake();return 0;}
            if(wp==VK_ESCAPE)self->act(7);
            else if(wp==VK_TAB&&(GetKeyState(VK_CONTROL)&0x8000)){
                self->keyboard=true;self->act(TAB_ROW);
            }
            else if(wp==VK_TAB||wp==VK_DOWN||wp==VK_UP){
                auto list=self->general?more:order;
                int count=int(self->general?std::size(more):std::size(order));
                int ix=int(std::find(list,list+count,self->focus)-list);
                int dir=wp==VK_UP||(wp==VK_TAB&&(GetKeyState(VK_SHIFT)&0x8000))?-1:1;
                do{ix=(ix+dir+count)%count;}while(((list[ix]==10||list[ix]==STYLE_MENU)&&!self->opt->motion)||
                    (list[ix]==SPACE_MENU&&!self->enabled)||
                    (list[ix]==OPT_ADMIN&&self->admin)||(list[ix]==OPT_UPDATE&&self->checking));
                self->focus=list[ix];
                self->keyboard=true;self->refresh();
            }else if((wp==VK_LEFT||wp==VK_RIGHT||wp==VK_HOME||wp==VK_END)&&self->focus==10&&self->opt->motion){
                int value=wp==VK_HOME?speedMin:wp==VK_END?speedMax:
                          snapSpeed(self->opt->speed+(wp==VK_LEFT?-speedStep:speedStep));
                self->keyboard=true;PostMessage(self->owner,MSG_PANEL,SPEED_BASE+value,0);
            }else if((wp==VK_LEFT||wp==VK_RIGHT)&&self->focus==TAB_ROW){
                self->keyboard=true;self->act(TAB_ROW,wp==VK_LEFT?30:250);
            }else if((wp==VK_LEFT||wp==VK_RIGHT)&&((self->focus>=8&&self->focus<=11)||self->focus==THEME_ROW)){
                self->keyboard=true;self->act(self->focus,-1,wp==VK_LEFT?-1:1);
            }else if(wp==VK_SPACE||wp==VK_RETURN)self->act(self->keyboard?self->focus:7);
            return 0;
        }
        return DefWindowProc(w,msg,wp,lp);
    }
    void init(HWND parent,Options* settings){
        owner=parent;opt=settings;
        startup.init();
        registerType(panelType,proc);
        window=CreateWindowEx(WS_EX_TOOLWINDOW|WS_EX_TOPMOST,panelType,brand,WS_POPUP|WS_THICKFRAME,
            0,0,W,H,owner,nullptr,module,this);
        MARGINS margins{1,1,1,1};DwmExtendFrameIntoClientArea(window,&margins);
        int round=2;DwmSetWindowAttribute(window,backdrop::cornerPreference,&round,sizeof round);
    }
    void open(const Screen& frame,bool centered=false){
        endGlass();
        if(general)login=startup.state();
        dpi=min(frame.dpi,(height(frame.work)-18)*96/H);
        int w=scaled(W,dpi),h=scaled(H,dpi);
        int x=frame.work.right-w-frame.px(12),y=frame.work.bottom-h-frame.px(12);
        if(!centered&&(opt->sides&Right)&&frame.work.right-frame.work.left>2*frame.lane()+w+frame.px(32))
            x-=frame.lane();
        if(centered){
            x=frame.work.left+(width(frame.work)-w)/2;y=frame.work.top+(height(frame.work)-h)/2;
        }
        keyboard=false;hover=-1;focus=0;
        SetWindowPos(window,HWND_TOPMOST,x,y,w,h,SWP_NOACTIVATE);
        clipWindow();material();
        if(!IsWindowVisible(window))startGlass();
        ShowWindow(window,SW_SHOW);
        SetForegroundWindow(window);if(!gpu)refresh();
    }
};
