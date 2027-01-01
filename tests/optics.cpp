#define STAGELITE_QA
#include "../src/main.cpp"
#include <cstdio>

// Explicit, visible check on a composited desktop. The only live pixel read
// is a color swatch in this test's own window. Saved previews always use an
// injected, fully synthetic background, never a captured desktop image.
namespace {
int failures=0;
void expect(bool ok,const char* label){
    printf("%s  %s\n",ok?"PASS":"FAIL",label);
    if(!ok)++failures;
}
void pump(int ms){
    auto until=GetTickCount64()+ms;
    do{
        MSG msg{};
        while(PeekMessage(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessage(&msg);}
        auto now=GetTickCount64();if(now>=until)return;
        MsgWaitForMultipleObjects(0,nullptr,FALSE,DWORD(until-now),QS_ALLINPUT);
    }while(true);
}
bool readTexture(optics::Renderer& g,optics::Texture& in,Surface& dest,int x=0,int y=0){
    D3D11_TEXTURE2D_DESC d{};in.tex->GetDesc(&d);
    d.Width=dest.w;d.Height=dest.h;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    d.Usage=D3D11_USAGE_STAGING;d.BindFlags=0;
    ComPtr<ID3D11Texture2D> tex;
    if(FAILED(g.dev->CreateTexture2D(&d,nullptr,&tex)))return false;
    D3D11_BOX box{UINT(x),UINT(y),0,UINT(x+dest.w),UINT(y+dest.h),1};
    auto c=g.context.Get();
    c->CopySubresourceRegion(tex.Get(),0,0,0,0,in.tex.Get(),0,&box);
    D3D11_MAPPED_SUBRESOURCE map{};
    if(FAILED(c->Map(tex.Get(),0,D3D11_MAP_READ,0,&map)))return false;
    for(int k=0;k<dest.h;k++)memcpy(dest.pixels+k*dest.w,(BYTE*)map.pData+k*map.RowPitch,dest.w*4);
    c->Unmap(tex.Get(),0);return true;
}
bool swatch(Panel& p,DWORD color){
    if(!p.gpu)return false;
    auto& g=*p.gpu;
    Surface s(1,1);
    return readTexture(g,g.raw,s,g.guard+20,g.guard+120)&&(*s.pixels&0xffffff)==color;
}
void fill(HWND w,COLORREF color){
    HDC dc=GetDC(w);RECT r{};GetClientRect(w,&r);
    HBRUSH b=CreateSolidBrush(color);FillRect(dc,&r,b);DeleteObject(b);ReleaseDC(w,dc);DwmFlush();
}
void landscape(Surface& s){
    gp::Bitmap b(s.w,s.h,s.w*4,PixelFormat32bppPARGB,(BYTE*)s.pixels);
    gp::Graphics g(&b);g.ScaleTransform(s.w/520.f,s.h/850.f);
    g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
    gp::LinearGradientBrush sky(gp::Point(0,20),gp::Point(290,850),gp::Color(0xff5698e7),gp::Color(0xff98e4f0));
    sky.SetWrapMode(gp::WrapModeTileFlipXY);g.FillRectangle(&sky,0,0,520,850);
    auto wave=[&](int start,int a,int c,int end,DWORD one,DWORD two){
        gp::GraphicsPath shape;
        shape.AddBezier(-2,start,135,a,372,c,522,end);shape.AddLine(522,855,-2,855);shape.CloseFigure();
        gp::LinearGradientBrush brush(gp::Point(0,start),gp::Point(510,end+280),gp::Color(one),gp::Color(two));
        brush.SetWrapMode(gp::WrapModeTileFlipXY);g.FillPath(&brush,&shape);
    };
    wave(410,128,485,34,0xff7b65be,0xffc1b1e9);
    wave(398,272,580,83,0xfffd8962,0xffffebcb);
    wave(228,464,677,229,0xfffcd4ac,0xffe65772);
    wave(255,517,353,595,0xff60a6f4,0xff323d8f);
    wave(521,713,363,795,0xff5ee0d5,0xff508aca);
    wave(801,603,759,467,0xff2072b1,0xff273087);
}
bool preview(Panel& p,const wchar_t* name){
    if(!p.gpu)return false;
    auto& g=*p.gpu;
    int margin=scaled(68,p.dpi);
    Surface canvas(g.widthPx+2*margin,g.heightPx+2*margin);
    landscape(canvas);
    Surface test(g.raw.w,g.raw.h);
    for(int y=0;y<test.h;++y)memcpy(test.pixels+y*test.w,
        canvas.pixels+canvas.w*(y+margin-g.guard)+margin-g.guard,test.w*4);
    g.transfer(g.raw,test);g.blur();
    optics::Texture result;
    if(!result.init(g.dev.Get(),g.widthPx,g.heightPx,true))return false;
    g.pass(result.rtv.Get(),g.widthPx,g.heightPx,g.finish.Get(),g.raw,&g.small,true);
    Surface frame(g.widthPx,g.heightPx);
    if(!readTexture(g,result,frame))return false;
    const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    gp::Bitmap picture(canvas.w,canvas.h,canvas.w*4,PixelFormat32bppPARGB,(BYTE*)canvas.pixels);
    {
        gp::Graphics view(&picture);
        gp::GraphicsPath path;continuous(path,float(margin),float(margin),float(frame.w),float(frame.h),float(scaled(28,p.dpi)));
        view.SetClip(&path);
        gp::Bitmap src(frame.w,frame.h,frame.w*4,PixelFormat32bppPARGB,(BYTE*)frame.pixels);
        view.DrawImage(&src,margin,margin,frame.w,frame.h);
    }
    return picture.Save(name,&png,nullptr)==gp::Ok;
}
int run(){
    Manager app;app.start();
    auto& p=app.panel;
    app.options.glass=true;app.options.theme=1;p.windows=9;p.sets=7;p.enabled=true;
    Screen s=app.frame;s.dpi=min(120,s.dpi);
    registerType(L"StageLite.GlassTest",DefWindowProc);
    RECT pos=centered(rect(0,0,scaled(506,s.dpi),scaled(786,s.dpi)),s.work,false,false);
    HWND ground=CreateWindowEx(WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_NOACTIVATE,L"StageLite.GlassTest",L"",
        WS_POPUP|WS_VISIBLE,pos.left,pos.top,width(pos),height(pos),nullptr,nullptr,module,nullptr);
    UpdateWindow(ground);fill(ground,RGB(46,137,193));pump(100);
    p.open(s,true);pump(475);
    if(!p.gpu){puts("FAIL  hardware or exclusion unavailable");app.stop();DestroyWindow(ground);return 2;}
    expect(swatch(p,0x2e89c1),"panel excluded from desktop source");
    fill(ground,RGB(192,120,74));pump(400);
    expect(swatch(p,0xc0784a),"live GPU background follows changes without recursion");
    if(!p.gpu)return 3;
    POINT single{20,120};MapWindowPoints(p.window,ground,&single,1);
    HDC dc=GetDC(ground);SetPixelV(dc,single.x,single.y,RGB(9,56,74));ReleaseDC(ground,dc);DwmFlush();
    pump(385);
    expect(swatch(p,0x09384a),"a one-pixel change behind the glass is detected");
    if(!p.gpu)return 3;
    auto before=p.gpu->presentations;pump(350);
    if(!p.gpu)return 3;
    printf("idle presents=%u\n",p.gpu->presentations-before);
    expect(p.gpu->presentations-before<3,"static background stops redundant presents");
    auto begin=motion::ticks();auto frames=p.gpu->presentations;
    for(int n=0;n<55;n++){p.point(120+n*2,86,TAB_ROW);pump(16);}
    if(!p.gpu)return 3;
    printf("interactive elapsed=%.3fs presents=%u\n",double(motion::ticks()-begin)/motion::frequency(),p.gpu->presentations-frames);
    p.reach.target=0;p.lift.target=0;p.wake();pump(410);
    expect(preview(p,L"build/glass-light.png"),"light live shader preview");
    p.act(TAB_ROW,241);p.login=Startup::State::Off;app.option(THEME_FIRST+2);pump(520);
    expect(p.general&&p.dark&&p.mode.pos>.99f,"tab and dark theme reach their target");
    expect(preview(p,L"build/glass-dark.png"),"dark live shader preview");
    if(!p.gpu||!IsWindowVisible(p.window)){app.stop();DestroyWindow(ground);return 4;}
    app.enabled=true;
    spaces::Layout example;
    lstrcpy(example.header.name,L"设计与开发");example.rows.resize(3);
    app.library.slots[0]=example;
    app.option(SPACE_MENU);pump(520);
    expect(p.sheet.active()&&p.sheet.open.pos>.99f,"workspace sheet opens");
    expect(preview(p,L"build/glass-menu.png"),"workspace sheet shader preview");
    SendMessage(p.window,WM_KEYDOWN,VK_ESCAPE,0);pump(460);
    expect(!p.sheet.root,"menu closes and releases its command tree");
    if(!p.gpu||!IsWindowVisible(p.window)){app.stop();DestroyWindow(ground);return 5;}
    p.act(TAB_ROW,80);app.option(STYLE_MENU);pump(100);
    SendMessage(p.window,WM_KEYDOWN,VK_DOWN,0);SendMessage(p.window,WM_KEYDOWN,VK_RETURN,0);pump(400);
    expect(app.options.style==0,"menu dispatch preserves original commands");
    ShowWindow(p.window,SW_HIDE);
    DWORD flag=0;
    expect(!p.gpu&&!p.renderClock.host&&(!GetWindowDisplayAffinity(p.window,&flag)||flag==0),"hide releases capture and affinity");
    // Reopen at the real monitor DPI and exercise the same commands a user
    // clicks to make the panel visible to a screen-sharing program.
    s=app.frame;
    pos=centered(rect(0,0,scaled(416,s.dpi),min(height(s.work),scaled(748,s.dpi))),s.work,false,false);
    SetWindowPos(ground,HWND_TOPMOST,pos.left,pos.top,width(pos),height(pos),SWP_NOACTIVATE);
    fill(ground,RGB(65,117,214));pump(100);
    p.open(s,true);pump(460);
    expect(swatch(p,0x4175d6),"reopening at monitor scale resumes live sampling");
    if(p.gpu){
        auto start=motion::ticks();auto first=p.gpu->presentations;
        for(int n=0;n<44;n++){p.point(128+n*3,604,10);pump(16);}
        if(p.gpu)printf("native dpi=%d interactive elapsed=%.3fs presents=%u\n",p.dpi,
            double(motion::ticks()-start)/motion::frequency(),p.gpu->presentations-first);
        app.option(OPT_GLASS);pump(150);
        expect(!p.gpu&&!app.options.glass&&IsWindowVisible(p.window)&&
               (!GetWindowDisplayAffinity(p.window,&flag)||!flag),"glass off keeps panel and removes capture exclusion");
        app.option(OPT_GLASS);pump(415);
        expect(swatch(p,0x4175d6),"glass on reacquires live surface");
        app.option(THEME_FIRST);pump(400);
        expect(p.dark==darkMode()&&std::abs(p.mode.pos-float(p.dark))<.01f,"system appearance resolves and settles");
    }
    ShowWindow(p.window,SW_HIDE);
    DestroyWindow(ground);app.stop();return failures;
}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=2||wcscmp(argv[1],L"--preview")){puts("Use --preview for a visible self-test.");return 0;}
    setvbuf(stdout,nullptr,_IONBF,0);
    module=GetModuleHandle(nullptr);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    gp::GdiplusStartupInput init;ULONG_PTR token=0;gp::GdiplusStartup(&token,&init,nullptr);
    INITCOMMONCONTROLSEX controls{sizeof controls,ICC_WIN95_CLASSES};InitCommonControlsEx(&controls);
    int result=run();gp::GdiplusShutdown(token);CoUninitialize();return result;
}
