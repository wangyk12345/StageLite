#pragma once
#include "model.h"
#include "motion.h"
#include "pinch.h"

constexpr UINT MSG_PICK=WM_APP+11, MSG_JOIN=WM_APP+12, MSG_MENU=WM_APP+13;
constexpr UINT MSG_EDGE=WM_APP+14, MSG_WHEEL=WM_APP+15;
constexpr UINT MSG_TRANSFER=WM_APP+16,MSG_DISMISS=WM_APP+17;
constexpr DWORD floating=WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE;
inline constexpr wchar_t cardType[]=L"StageLite.Preview";
inline constexpr wchar_t edgeType[]=L"StageLite.Edge";
inline constexpr wchar_t tipType[]=TOOLTIPS_CLASS;

// Each page has one DWM thumbnail and one perspective transform on supported
// systems. A public DWM-only fallback remaps narrow source bands on older builds.
struct Page {
    HWND view{},source{};
    HTHUMBNAIL thumb{};
    SharedPage shared;
    vector<HTHUMBNAIL> strips;
    RECT box{};
    PageShape shape;
    SIZE native{};
    bool projected=false;
    void release(){
        shared.clear();projected=false;
        for(auto h:strips)DwmUnregisterThumbnail(h);
        strips.clear();thumb=nullptr;source=nullptr;
        if(view)DestroyWindow(view);
        view=nullptr;box={};native={};
    }
    void registerStrip(){
        HTHUMBNAIL h{};
        if(SUCCEEDED(DwmRegisterThumbnail(view,source,&h)))strips.push_back(h);
    }
    void bands(int layer){
        auto& p=shape.project;
        int w=width(box),h=height(box);
        int count=min({layer?10:18,max(1,w/6),max(1,int(native.cx)/4)});
        if(native.cx<=1||native.cy<=1)count=1;
        while(int(strips.size())<count){
            auto n=strips.size();registerStrip();if(n==strips.size())break;
        }
        count=(int)strips.size();
        if(!count)return;
        thumb=strips[0];
        for(int i=0;i<count;i++){
            int x0=w*i/count,x1=w*(i+1)/count;
            float u0=p.uv((float)x0,0).X,u1=p.uv((float)x1,0).X;
            int a=int(lround(u0*native.cx)),b=int(lround(u1*native.cx));
            int pad=max(0,int(std::floor(min(p.at(u0,0).Y,p.at(u1,0).Y))));
            DWM_THUMBNAIL_PROPERTIES props{};
            props.dwFlags=DWM_TNP_VISIBLE|DWM_TNP_RECTDESTINATION|DWM_TNP_OPACITY|DWM_TNP_SOURCECLIENTAREAONLY;
            if(count>1)props.dwFlags|=DWM_TNP_RECTSOURCE;
            props.fVisible=TRUE;props.opacity=255;
            props.rcSource=rect(a,0,max(b-a,1),native.cy);
            props.rcDestination=rect(x0,pad,x1-x0,h-2*pad);
            DwmUpdateThumbnailProperties(strips[i],&props);
        }
        gp::GraphicsPath path;p.path(path,shape.radius);
        gp::Region reg(&path);gp::Graphics g(view);
        auto region=reg.GetHRGN(&g);
        if(region&&!SetWindowRgn(view,region,FALSE))DeleteObject(region);
    }
    void configure(PerspectiveDevice& device,HWND owner,void* card,HWND src,
                   const PageShape& geometry,int layer){
        if(source!=src)release();
        source=src;box=geometry.box;shape=geometry;
        auto create=[&](DWORD style){
            view=CreateWindowEx(floating|style,cardType,L"",WS_POPUP,0,0,width(box),height(box),
                                owner,nullptr,module,card);
            excludeFromPeek(view);
        };
        if(!view){
            bool attempt=device.ready();
            create(attempt?WS_EX_NOREDIRECTIONBITMAP:0);
            HTHUMBNAIL measure{};
            if(SUCCEEDED(DwmRegisterThumbnail(view,source,&measure))){
                DwmQueryThumbnailSourceSize(measure,&native);DwmUnregisterThumbnail(measure);
            }
            if(native.cx<=0||native.cy<=0){
                auto r=placement(src).rcNormalPosition;
                native={width(r),height(r)};
            }
            if(attempt){
                projected=shared.init(device,view,source,native.cx,native.cy,shape);
                if(projected){thumb=shared.thumb;return;}
                DestroyWindow(view);create(0);
            }
        }else if(projected){
            if(shared.fit(device,shape.project,shape.radius))return;
            shared.clear();projected=false;thumb=nullptr;
            DestroyWindow(view);create(0);
        }
        bands(layer);
    }
};

inline void iconOn(Surface& s,HICON icon,int x,int y,int size){
    if(!icon||x<0||y<0||x+size>s.w||y+size>s.h)return;
    // Resolve both old mask icons and 32-bit icons against black and white.
    Surface pair(size*2,size);
    if(!pair.pixels)return;
    PatBlt(pair.dc,0,0,size,size,BLACKNESS);PatBlt(pair.dc,size,0,size,size,WHITENESS);
    DrawIconEx(pair.dc,0,0,icon,size,size,0,nullptr,DI_NORMAL);
    DrawIconEx(pair.dc,size,0,icon,size,size,0,nullptr,DI_NORMAL);
    GdiFlush();
    for(int v=0;v<size;v++)for(int u=0;u<size;u++){
        DWORD a=pair.pixels[v*size*2+u],b=pair.pixels[v*size*2+u+size];
        int remain=clamp(int(b&255)-int(a&255),0,255);
        auto& d=s.pixels[(y+v)*s.w+x+u];
        DWORD pixel=0;
        for(int k=0;k<32;k+=8){
            int c=k==24?255-remain:int((a>>k)&255);
            pixel|=DWORD(min(255,c+int((d>>k)&255)*remain/255))<<k;
        }
        d=pixel;
    }
}
struct Card {
    PerspectiveDevice& device;
    Sides side=Left,sides=Left;
    int depth=2;
    bool outerNear=true;
    bool glass=false,pinchEnabled=false;
    Pinch pinch;
    float open=0,startOpen=0;
    float reflection=.3f,goal=.3f;
    LONGLONG lastLight=0;
    HWND owner{},overlay{},tip{};
    Screen screen{};
    Group key{};
    HWND lead{};
    vector<HWND> windows;
    vector<Icon> icons;
    vector<double> aspects;
    wstring caption;
    Page pages[3];
    int left=0,top=0,targetY=0,baseY=0,baseX=0,cw=0,ch=0;
    int startX=0,startY=0,decks=0;
    int duration=175,style=1;
    LONGLONG start=0;
    bool moving=false;
    bool hover=false,motion=true,press=false,drag=false,shown=false;
    POINT down{};
    bool owns(HWND w)const{
        return w&&(w==overlay||w==pages[0].view||w==pages[1].view||w==pages[2].view);
    }
    void requestDismiss(){
        if(pinchEnabled&&shown&&!press&&!drag&&owns(Pinch::hit()))
            PostMessage(owner,MSG_DISMISS,(WPARAM)overlay,(LPARAM)lead);
    }
    static LRESULT CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
        if(msg==WM_NCCREATE)SetWindowLongPtr(w,GWLP_USERDATA,(LONG_PTR)((CREATESTRUCT*)lp)->lpCreateParams);
        auto self=(Card*)GetWindowLongPtr(w,GWLP_USERDATA);
        if(!self)return DefWindowProc(w,msg,wp,lp);
        switch(msg){
        case WM_CREATE:
            if(self->pinchEnabled)Pinch::enable(w,true);
            return 0;
        case WM_POINTERDOWN:case WM_POINTERUPDATE:case WM_POINTERUP:
            if(self->pinchEnabled&&!self->press&&self->pinch.pointer(GET_POINTERID_WPARAM(wp)))
                self->requestDismiss();
            // Preserve Windows' own two-finger scrolling and input processing.
            break;
        case WM_POINTERCAPTURECHANGED:self->pinch.reset();break;
        case WM_GESTURE:{
            GESTUREINFO gi{};gi.cbSize=sizeof gi;
            if(!self->pinchEnabled||!GetGestureInfo((HGESTUREINFO)lp,&gi)||gi.dwID!=GID_ZOOM)break;
            if(!self->press&&self->pinch.scale(double(DWORD(gi.ullArguments)),(gi.dwFlags&GF_BEGIN)!=0))
                self->requestDismiss();
            if(gi.dwFlags&GF_END)self->pinch.reset();
            CloseGestureInfoHandle((HGESTUREINFO)lp);return 0;
        }
        case WM_CLOSE:return 0;
        case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
        case WM_MOUSEMOVE:
            if(!self->press){
                TRACKMOUSEEVENT track{sizeof track,TME_LEAVE,w,0};
                TrackMouseEvent(&track);self->enter();
                if(self->glass&&self->motion){
                    auto pt=mouse();
                    self->goal=clamp((pt.x-self->left+.55f*(pt.y-self->top))/
                                     max(1.f,self->cw+.55f*self->ch),0.f,1.f);
                    if(!self->moving&&std::abs(self->goal-self->reflection)>.016f){
                        self->moving=true;self->lastLight=motion::ticks();
                        PostMessage(self->owner,motion::wake,0,0);
                    }
                }
            }else self->dragMove();
            return 0;
        case WM_MOUSELEAVE:if(!self->press) SetTimer(self->overlay,3,65,nullptr);return 0;
        case WM_LBUTTONDOWN:
            self->press=true;self->down=mouse();self->hideTip();
            SetForegroundWindow(w);SetCapture(w);
            SetTimer(self->overlay,4,20,nullptr);return 0;
        case WM_LBUTTONUP:if(self->press)self->drop(false);return 0;
        case WM_CANCELMODE:case WM_CAPTURECHANGED:
            if(self->press)self->drop(true);
            break;
        case WM_KEYDOWN:
            if(wp==VK_ESCAPE&&self->press)self->drop(true);
            return 0;
        case WM_MOUSEWHEEL:
            if((GET_KEYSTATE_WPARAM(wp)&MK_CONTROL)&&self->pinchEnabled){
                if(!self->press&&self->pinch.wheel(GET_WHEEL_DELTA_WPARAM(wp),GetTickCount64()))
                    self->requestDismiss();
                return 0;
            }
            PostMessage(self->owner,MSG_WHEEL,GET_WHEEL_DELTA_WPARAM(wp)<0,self->side);
            return 0;
        case WM_RBUTTONUP:
            self->hideTip();PostMessage(self->owner,MSG_MENU,(WPARAM)self->lead,0);return 0;
        case WM_TIMER:
            if(wp==2){KillTimer(w,2);if(self->hover&&!self->press)self->showTip();}
            if(wp==3){
                KillTimer(w,3);
                auto here=WindowFromPoint(mouse());
                if(here!=self->overlay && here!=self->pages[0].view && here!=self->pages[1].view &&
                    here!=self->pages[2].view && !self->press)self->leave();
            }
            if(wp==4 && self->press){
                if(GetAsyncKeyState(VK_ESCAPE)&0x8000)self->drop(true);
                else if(!(GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON)?VK_RBUTTON:VK_LBUTTON)&0x8000))self->drop(false);
                else self->dragMove();
            }
            return 0;
        case WM_PAINT:{
            PAINTSTRUCT ps{};HDC dc=BeginPaint(w,&ps);
            if(w!=self->overlay&&!(GetWindowLongPtr(w,GWL_EXSTYLE)&WS_EX_NOREDIRECTIONBITMAP)){
                FillRect(dc,&ps.rcPaint,(HBRUSH)GetStockObject(DKGRAY_BRUSH));
                if(!self->icons.empty()){
                    RECT r{};GetClientRect(w,&r);int z=min(width(r),height(r))/2;
                    DrawIconEx(dc,(width(r)-z)/2,(height(r)-z)/2,self->icons[0].get(),z,z,0,nullptr,DI_NORMAL);
                }
            }
            EndPaint(w,&ps);return 0;
        }
        case WM_ERASEBKGND:return 1;
        }
        return DefWindowProc(w,msg,wp,lp);
    }
    Card(PerspectiveDevice& d,HWND own,Group id):device(d),owner(own),key(id){
        overlay=CreateWindowEx(floating|WS_EX_LAYERED,cardType,L"",WS_POPUP,0,0,1,1,owner,nullptr,module,this);
        excludeFromPeek(overlay);
    }
    ~Card(){
        press=false;hideTip();
        for(auto& p:pages)p.release();
        if(overlay)DestroyWindow(overlay);
    }
    void hideTip(){
        KillTimer(overlay,2);
        if(tip){DestroyWindow(tip);tip=nullptr;}
    }
    void showTip(){
        hideTip();
        tip=CreateWindowEx(floating|WS_EX_TRANSPARENT,tipType,L"",WS_POPUP|TTS_NOPREFIX|TTS_ALWAYSTIP,
            0,0,0,0,owner,nullptr,module,nullptr);
        if(!tip)return;
        TOOLINFO ti{};ti.cbSize=sizeof ti;ti.hwnd=overlay;ti.uFlags=TTF_TRACK|TTF_ABSOLUTE;ti.uId=1;
        ti.lpszText=caption.data();
        SendMessage(tip,TTM_ADDTOOL,0,(LPARAM)&ti);
        SendMessage(tip,TTM_SETMAXTIPWIDTH,0,screen.px(300));
        int tx=side==Left?left+cw-px(6):left;
        int ty=top+ch/2-px(10);
        SendMessage(tip,TTM_TRACKPOSITION,0,MAKELPARAM(tx,ty));
        SendMessage(tip,TTM_TRACKACTIVATE,TRUE,(LPARAM)&ti);
        if(side==Right){
            tx=max((int)screen.work.left,left-width(bounds(tip))+px(6));
            SendMessage(tip,TTM_TRACKPOSITION,0,MAKELPARAM(tx,ty));
        }
    }
    int px(int n)const{return screen.px(n);}
    static void decorate(gp::Graphics& g,const PageShape& page,int layer,Sides edge,
                         int dpi,float focus,bool glass=false,float shine=.3f){
        auto save=g.Save();g.TranslateTransform(float(page.box.left),float(page.box.top));
        gp::GraphicsPath outline;
        auto& proj=page.project;proj.path(outline,page.radius);
        float unit=dpi/96.f;
        float toward=edge==Left?-1.f:1.f;
        auto stroke=[&](DWORD color,float width){
            gp::Pen p(gp::Color(color),width);p.SetLineJoin(gp::LineJoinRound);
            g.DrawPath(&p,&outline);
        };
        // The contact shadow is tight where pages overlap and diffuses beyond
        // the outer silhouette. All decoration follows the projected outline.
        auto shadow=g.Save();
        g.TranslateTransform(toward*1.6f*unit,(3.5f+focus*1.4f)*unit);
        for(int n=7;n>=1;n--){
            BYTE a=BYTE(4+(7-n)*(layer?4:3));
            stroke((DWORD(a)<<24)|0x0005122c,(3.3f*n+focus*n*.35f)*unit);
        }
        g.Restore(shadow);
        float thick=(1-focus)*unit;
        if(thick>.05f){
            auto bevel=g.Save();g.TranslateTransform(-1.8f*toward*thick,1.2f*thick);
            stroke(0x8820334e,2.4f*unit);
            g.TranslateTransform(.75f*toward*thick,-.65f*thick);
            stroke(0xb0a7b5cd,1.6f*unit);
            g.Restore(bevel);
        }
        // Alpha inside is just enough for hit testing. The small lateral tint
        // gives the side facing away from the viewer a little more depth.
        g.SetCompositingMode(gp::CompositingModeSourceCopy);
        int shade=int((1-focus)*42)+layer*21+1;
        gp::Color dark(BYTE(shade),6,14,36),light(BYTE(1+layer*10),15,20,41);
        gp::LinearGradientBrush tint(gp::PointF(0,0),gp::PointF(proj.w,0),
                                     edge==Left?light:dark,edge==Left?dark:light);
        tint.SetWrapMode(gp::WrapModeTileFlipX);
        g.FillPath(&tint,&outline);
        g.SetCompositingMode(gp::CompositingModeSourceOver);
        if(!glass)stroke((DWORD(123+int(106*focus))<<24)|0x00ffffff,max(1.f,(.85f+.5f*focus)*unit));
        else{
            // Keep the application itself crisp. Light is confined to the
            // projected rim with a second, slightly inset reflection.
            auto inner=g.Save();g.TranslateTransform(.35f*unit,1.15f*unit);
            stroke(0x35121e36,1.5f*unit);g.Restore(inner);
            gp::LinearGradientBrush rim(gp::PointF(0,0),gp::PointF(proj.w,proj.h*.55f),
                gp::Color(0xbaffffff),gp::Color(0x46172a40));
            float spot=.19f+clamp(shine,0.f,1.f)*.62f;
            gp::Color glints[]={gp::Color(0xddffffff),gp::Color(0x69ffffff),
                gp::Color((DWORD(150+105*focus)<<24)|0xffffff),gp::Color(0x57eff8ff),gp::Color(0x6e142741)};
            float pos[]={0,spot-.18f,spot,spot+.18f,1};
            rim.SetInterpolationColors(glints,pos,5);rim.SetWrapMode(gp::WrapModeTileFlipXY);
            gp::Pen edgeLight(&rim,1.15f*unit);g.DrawPath(&edgeLight,&outline);
        }
        g.Restore(save);
    }
    void render(){
        int avail=min(screen.thumb(),screen.lane()-px(34));
        avail=max(px(44),avail);
        for(int k=decks-1;k>=0;k--){
            auto geometry=pageShape(cw,ch,avail,screen.dpi,decks,k,aspects[k],side,depth,open,outerNear);
            pages[k].configure(device,owner,this,windows[k],geometry,k);
        }
        for(int k=decks;k<3;k++)pages[k].release();
        overlayImage(avail);
        move(left,top,true);
    }
    void overlayImage(int avail){
        Surface s(cw,ch);if(!s.pixels)return;
        int size=clamp(avail/4,px(22),px(35)),space=int(size*.9);
        int count=min(int(icons.size()),3);
        auto b=pages[0].box;
        int span=size+(count-1)*space;
        int ix=side==Left?b.left-px(2):b.right-span+px(2);
        ix=clamp(ix,px(4),max(px(4),cw-px(4)-span));
        float nearIcon=side==Left?.20f:.80f;
        int floor=int(lround(pages[0].shape.project.at(nearIcon,1).Y))+b.top;
        int iy=clamp(floor-int(size*.55),px(2),max(px(2),ch-size-px(2)));
        {
            gp::Bitmap bmp(cw,ch,cw*4,PixelFormat32bppPARGB,(BYTE*)s.pixels);
            gp::Graphics g(&bmp);g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
            g.Clear(0);
            for(int k=decks-1;k>=0;k--)decorate(g,pages[k].shape,k,outerNear?side:otherSide(side),screen.dpi,open,glass,reflection);
            for(int j=0;j<count;j++){
                int x=ix+j*space;
                for(int d=3;d>=0;d--)rounded(g,x-d,iy+px(2)-d,size+d*2,size+d*2,size*.29f,0x17041123);
                rounded(g,x,iy,size,size,size*.24f,0xf9ffffff);
            }
        }
        int inset=max(1,size/13);
        for(int k=0;k<count;k++)iconOn(s,icons[k].get(),ix+k*space+inset,iy+inset,size-inset*2);
        s.present(overlay,left,top);
    }
    void move(int x,int y,bool raise=false){
        left=x;top=y;
        UINT flags=SWP_NOACTIVATE|SWP_NOOWNERZORDER|(raise?SWP_SHOWWINDOW:SWP_NOZORDER);
        HDWP batch=BeginDeferWindowPos(decks+1);
        for(int k=decks-1;k>=0&&batch;k--){
            auto b=pages[k].box;
            batch=DeferWindowPos(batch,pages[k].view,HWND_TOPMOST,x+b.left,y+b.top,width(b),height(b),flags);
        }
        if(batch)batch=DeferWindowPos(batch,overlay,HWND_TOPMOST,x,y,cw,ch,flags|SWP_NOSIZE);
        if(batch)EndDeferWindowPos(batch);
    }
    void glide(){
        targetY=baseY-(hover?px(3):0);
        startOpen=open;
        if(!motion || (left==baseX&&top==targetY&&open==float(hover))){
            moving=false;
            if(open!=float(hover)){open=float(hover);render();}
            move(baseX,targetY);return;
        }
        start=motion::ticks();startX=left;startY=top;
        moving=true;PostMessage(owner,motion::wake,0,0);
    }
    void animate(LONGLONG now){
        double t=motion::elapsed(start,now,duration);
        double a=motion::curve(t,style);
        float tilt=clamp(startOpen+(float(hover)-startOpen)*float(a),0.f,1.f);
        int oldX=left,oldY=top;
        left=int(lround(startX+(baseX-startX)*a));top=int(lround(startY+(targetY-startY)*a));
        bool shine=glass&&hover&&std::abs(goal-reflection)>.016f;
        if(shine){
            float dt=clamp(float(now-lastLight)/motion::frequency(),.001f,.032f);
            reflection+=(goal-reflection)*(1-std::exp(-28*dt));
        }
        lastLight=now;
        if(std::abs(tilt-open)>.01f||(t>=1&&tilt!=open)){open=tilt;render();}
        else{
            if(shine)overlayImage(max(px(44),min(screen.thumb(),screen.lane()-px(34))));
            if(left!=oldX||top!=oldY)move(left,top);
        }
        moving=t<1.||shine;
    }
    void update(const Screen& frame,const vector<Item*>& group,int y,bool animated,
                Sides newSide,const Options& opts){
        if(press||group.empty())return;
        vector<HWND> ids;vector<double> ratios;
        vector<Icon> badges;vector<wstring> names;
        for(auto i:group){
            ids.push_back(i->hwnd);
            double ratio=double(width(i->last))/max(1,height(i->last));
            ratios.push_back(clamp(ratio,.55,2.6));
            if(std::find(names.begin(),names.end(),i->app)==names.end()){
                names.push_back(i->app);badges.push_back(i->icon);
            }
        }
        if(lead!=ids[0]||pinchEnabled!=opts.pinch)pinch={};
        if(pinchEnabled!=opts.pinch){
            pinchEnabled=opts.pinch;
            Pinch::enable(overlay,pinchEnabled);
            for(auto& page:pages)Pinch::enable(page.view,pinchEnabled);
        }
        lead=ids[0];auto nextTitle=group[0]->title.substr(0,74);
        if(group[0]->previewOnly)nextTitle=L"仅预览  ·  "+nextTitle;
        if(group.size()>1)nextTitle+=L"   ·   "+std::to_wstring(group.size())+L" 个窗口";
        if(caption!=nextTitle){hideTip();caption=std::move(nextTitle);SetWindowText(overlay,caption.c_str());}
        bool newAnchor=!shown||side!=newSide||sides!=opts.sides;
        bool dirty=newAnchor||windows!=ids||ratios!=aspects||screen.dpi!=frame.dpi||glass!=opts.glass||
                   screen.thumb()!=frame.thumb()||screen.lane()!=frame.lane()||
                   screen.pitch(sides)!=frame.pitch(opts.sides)||icons!=badges||depth!=opts.depth||outerNear!=opts.outerNear;
        side=newSide;sides=opts.sides;depth=opts.depth;
        outerNear=opts.outerNear;glass=opts.glass;
        style=opts.style;duration=opts.hoverMs();
        screen=frame;motion=animated;windows=std::move(ids);icons=std::move(badges);aspects=std::move(ratios);
        decks=min(3,int(windows.size()));
        cw=screen.lane();ch=screen.pitch(sides);
        int x=side==Left?screen.work.left:screen.work.right-cw;
        bool relocate=newAnchor||baseY!=y||baseX!=x;
        baseX=x;baseY=y;
        if(newAnchor){
            moving=false;hover=false;open=0;top=y;
            int travel=(side==Left?-1:1)*screen.thumb()*2/3;
            if((side==Left&&screen.full.left>GetSystemMetrics(SM_XVIRTUALSCREEN))||
               (side==Right&&screen.full.right<GetSystemMetrics(SM_XVIRTUALSCREEN)+GetSystemMetrics(SM_CXVIRTUALSCREEN)))
                travel=0;
            left=baseX+(motion?travel:0);
        }
        if(dirty){hideTip();render();}
        if(relocate||!animated)glide();
        shown=true;
    }
    void enter(){
        KillTimer(overlay,3);
        if(!hover&&shown){hover=true;glide();SetTimer(overlay,2,440,nullptr);}
    }
    void leave(){
        if(hover){hideTip();hover=false;glide();}
    }
    void dragMove(){
        POINT p=mouse();int dx=p.x-down.x,dy=p.y-down.y;
        if(!drag&&abs(dx)+abs(dy)<px(8))return;
        if(!drag){drag=true;moving=false;open=1;hover=true;render();}
        move(baseX+dx,baseY+dy);
        SetCursor(LoadCursor(nullptr,IDC_SIZEALL));
    }
    UINT actionAt(POINT p,bool dragged,bool shift)const{
        if(!dragged)return shift?MSG_JOIN:MSG_PICK;
        if(!inside(screen.work,p))return 0;
        auto hit=screen.edgeAt(p,sides,screen.lane());
        if(hit==side)return 0;
        return hit?MSG_TRANSFER:MSG_JOIN;
    }
    void drop(bool cancel){
        if(!press)return;
        POINT point=mouse();
        press=false;KillTimer(overlay,4);ReleaseCapture();
        UINT msg=actionAt(point,drag,(GetAsyncKeyState(VK_SHIFT)&0x8000)!=0);
        if(!cancel&&msg){
            LPARAM arg=msg==MSG_TRANSFER?LPARAM(otherSide(side)):(drag?MAKELPARAM(point.x,point.y):0);
            PostMessage(owner,msg,(WPARAM)lead,arg);
        }
        drag=false;leave();glide();
    }
};
struct Rail {
    HWND owner{},edge[2]{};
    PerspectiveDevice device;
    vector<std::unique_ptr<Card>> cards;
    int offset[2]{};
    Sides revealed=0;
    static LRESULT CALLBACK edgeProc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
        if(msg==WM_MOUSEMOVE||msg==WM_LBUTTONDOWN){
            PostMessage(GetWindow(w,GW_OWNER),MSG_EDGE,GetWindowLongPtr(w,GWLP_USERDATA),0);return 0;
        }
        if(msg==WM_MOUSEACTIVATE)return MA_NOACTIVATE;
        return DefWindowProc(w,msg,wp,lp);
    }
    void init(HWND parent){
        owner=parent;
        registerType(cardType,Card::proc,LoadCursor(nullptr,IDC_HAND));
        registerType(edgeType,edgeProc,nullptr,(HBRUSH)GetStockObject(BLACK_BRUSH));
        for(auto side:{Left,Right}){
            auto& w=edge[sideIndex(side)];
            w=CreateWindowEx(floating|WS_EX_LAYERED,edgeType,L"",WS_POPUP,0,0,1,1,owner,nullptr,module,nullptr);
            SetWindowLongPtr(w,GWLP_USERDATA,side);
            SetLayeredWindowAttributes(w,0,1,LWA_ALPHA);
        }
    }
    bool busy() const{for(auto& c:cards)if(c->press)return true;return false;}
    void rewind(){offset[0]=offset[1]=0;}
    void hide(){
        cards.clear();
        for(auto w:edge)if(w)ShowWindow(w,SW_HIDE);
        device.reset();rewind();revealed=0;
    }
    void display(Model& m,const Screen& s,bool motion,Sides hidden,const Options& options){
        if(busy())return;
        auto lists=m.partition(options.sides);
        if(lists[0].empty()&&lists[1].empty()){hide();return;}
        revealed&=options.sides&hidden;
        vector<std::unique_ptr<Card>> now;
        for(auto side:{Left,Right}){
            int ix=sideIndex(side);auto& order=lists[ix];
            int count=min(s.capacity(options.sides),int(order.size()));
            auto sensor=edge[ix];
            if(!count){
                ShowWindow(sensor,SW_HIDE);revealed&=~side;offset[ix]=0;continue;
            }
            if((hidden&side)&&!(revealed&side)){
                auto a=s.work;
                int w=max(2,s.px(2)),x=side==Left?a.left:a.right-w;
                SetWindowPos(sensor,HWND_TOPMOST,x,a.top+s.px(20),w,height(a)-s.px(40),SWP_SHOWWINDOW|SWP_NOACTIVATE);
                continue;
            }
            ShowWindow(sensor,SW_HIDE);
            offset[ix]=clamp(offset[ix],0,int(order.size())-count);
            int pitch=s.pitch(options.sides),y=s.work.top+(height(s.work)-count*pitch)/2;
            for(int k=0;k<count;k++){
                auto key=order[offset[ix]+k];
                std::unique_ptr<Card> c;
                for(auto& old:cards)if(old&&old->key==key){c=std::move(old);break;}
                if(!c)c=std::make_unique<Card>(device,owner,key);
                c->update(s,m.independent(key),y+k*pitch,motion,side,options);
                now.push_back(std::move(c));
            }
        }
        cards=std::move(now);
        if(cards.empty())device.reset();
    }
};

// On an explicit switch, let the outgoing window shrink into its own slot.
// Use a temporary DWM view, never move/resize a real app for an animation.
struct Flight {
    HWND view{},source{};
    HTHUMBNAIL thumb{};
    PerspectiveDevice device;
    SharedPage projected;
    Sides side=Left;
    bool outerNear=true;
    float angle=0,radius=0;
    int duration=240,style=1;
    bool composed=false;
    double fromProgress=0,toProgress=1;
    double progress(double t)const{
        return fromProgress+(toProgress-fromProgress)*motion::curve(t,style);
    }
    LONGLONG started=0;
    RECT origin{},dest{};
    static constexpr auto type=L"StageLite.Transition";
    void clear(){
        if(thumb&&!projected.thumb)DwmUnregisterThumbnail(thumb);
        projected.clear();device.reset();
        thumb=nullptr;
        if(view)DestroyWindow(view);
        view=nullptr;source=nullptr;composed=false;
    }
    ~Flight(){clear();}
    bool compose(){
        RECT area{};UnionRect(&area,&origin,&dest);
        if(!SetWindowPos(view,HWND_TOPMOST,area.left,area.top,width(area),height(area),
                         SWP_NOACTIVATE|SWP_NOOWNERZORDER))return false;
        auto matrix=[&](double time){
            float t=float(progress(time));
            auto mix=[&](int x,int y){return x+(y-x)*t;};
            float w=max(1.f,mix(width(origin),width(dest)));
            float h=max(1.f,mix(height(origin),height(dest)));
            float x=mix(origin.left,dest.left)-area.left;
            float y=mix(origin.top,dest.top)-area.top;
            Projection p(w,h,side,angle*t,outerNear);
            auto m=p.matrix(float(projected.tw),float(projected.th));
            // Translation in homogeneous coordinates, including perspective.
            m._11+=x*m._14;m._12+=y*m._14;m._41=x*m._44;m._42+=y*m._44;
            return m;
        };
        if(!motion::submit(device,projected,duration,matrix))return false;
        ShowWindow(view,SW_SHOWNOACTIVATE);
        return true;
    }
    bool paint(double t){
        auto lerp=[&](int a,int b){return int(lround(a+(b-a)*t));};
        int x=lerp(origin.left,dest.left),y=lerp(origin.top,dest.top);
        int w=lerp(width(origin),width(dest)),h=lerp(height(origin),height(dest));
        if(!SetWindowPos(view,HWND_TOPMOST,x,y,w,h,SWP_NOACTIVATE|SWP_NOOWNERZORDER|SWP_NOCOPYBITS))return false;
        if(projected.thumb){
            Projection intermediate(float(w),float(h),side,angle*float(t),outerNear);
            if(!projected.fit(device,intermediate,radius))return false;
        }else{
            DWM_THUMBNAIL_PROPERTIES p{};
            p.dwFlags=DWM_TNP_VISIBLE|DWM_TNP_RECTDESTINATION|DWM_TNP_OPACITY;
            p.fVisible=TRUE;p.opacity=255;p.rcDestination=rect(0,0,w,h);
            if(FAILED(DwmUpdateThumbnailProperties(thumb,&p)))return false;
        }
        if(!IsWindowVisible(view))ShowWindow(view,SW_SHOWNOACTIVATE);
        return true;
    }
    bool begin(Rail& rail,HWND from,Group group,RECT start,const Options& options){
        clear();
        duration=options.travelMs();style=options.style;fromProgress=0;toProgress=1;
        if(!from||!IsWindow(from)||GetSystemMetrics(SM_REMOTESESSION)||
            width(start)<=0||height(start)<=0||int64_t(width(start))*height(start)>9000000)return false;
        for(auto& c:rail.cards)if(c->key==group&&c->lead==from&&c->pages[0].thumb){
            dest=c->pages[0].box;OffsetRect(&dest,c->baseX,c->baseY);
            origin=start;source=from;
            auto& page=c->pages[0];
            side=c->side;angle=(float)tiltAngle(c->depth);radius=page.shape.radius;outerNear=c->outerNear;
            DWORD windowStyle=floating|WS_EX_TRANSPARENT;
            if(page.projected)windowStyle|=WS_EX_NOREDIRECTIONBITMAP;
            view=CreateWindowEx(windowStyle,type,L"",WS_POPUP,start.left,start.top,
                    width(start),height(start),rail.owner,nullptr,module,nullptr);
            if(!view)break;
            excludeFromPeek(view);
            int rounded=2;
            DwmSetWindowAttribute(view,backdrop::cornerPreference,&rounded,sizeof rounded);
            if(page.projected){
                device=rail.device;
                PageShape first{start,Projection(float(width(start)),float(height(start)),side,0),radius};
                // Bound the temporary surface on 4K screens while retaining
                // the source's full geometry in the compositor transform.
                if(!projected.init(device,view,source,page.native.cx,page.native.cy,first,2000000))break;
                thumb=projected.thumb;
            }else if(FAILED(DwmRegisterThumbnail(view,from,&thumb)))break;
            composed=projected.thumb&&compose();
            if(composed||paint(0)){
                started=motion::ticks();return true;
            }
            break;
        }
        clear();return false;
    }
    // A quick second click can reverse the same visual in place. Its source
    // and transform survive even when the corresponding shelf card disappears.
    bool reverse(){
        if(!view||!thumb||!IsWindow(source)||toProgress==0)return false;
        auto now=motion::ticks();
        fromProgress=clamp(progress(motion::elapsed(started,now,duration)),0.,1.);
        toProgress=0;
        duration=max(60,int(lround(duration*fromProgress)));
        composed=projected.thumb&&compose();
        if(!composed&&!paint(fromProgress)){clear();return false;}
        started=motion::ticks();
        return true;
    }
    bool step(LONGLONG now){
        double t=motion::elapsed(started,now,duration);
        if(!thumb||!IsWindow(source)||t>=1.||(!composed&&!paint(clamp(progress(t),0.,1.)))){
            clear();return false;
        }
        return true;
    }
};
