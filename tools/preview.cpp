#include "../src/rail.h"
#include "../src/panel.h"

// Offline layout example. The preview shares the real panel, placement,
// projective coordinates, edge falloff and contact shadows. Source interfaces
// are synthetic and contain no desktop image or user information.
namespace {
const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
constexpr int W=1500,H=980;
constexpr DWORD accent[]={0xff318bfa,0xffff594b,0xff05a48d,0xff805af1,0xffffad20,0xff1d8ad9,0xff6174d7,0xff19ad83};
void canvas(gp::Graphics& g){
    gp::LinearGradientBrush sky(gp::Point(300,0),gp::Point(540,H),gp::Color(0xffb9dfff),gp::Color(0xffe9c1ef));
    sky.SetWrapMode(gp::WrapModeTileFlipXY);g.FillRectangle(&sky,0,0,W,H);
    auto arc=[&](int y,int y1,int y2,int end,DWORD a,DWORD b){
        gp::GraphicsPath path;path.StartFigure();
        path.AddBezier(-30,y,480,y1,790,y2,W+20,end);path.AddLine(W+20,H+20,-30,H+20);path.CloseFigure();
        gp::LinearGradientBrush grad(gp::Point(0,y),gp::Point(W,end+150),gp::Color(a),gp::Color(b));
        grad.SetWrapMode(gp::WrapModeTileFlipXY);g.FillPath(&grad,&path);
    };
    arc(262,595,25,52,0xffa6aaec,0xff819fff);
    arc(340,710,245,114,0xfffde1a4,0xffffb596);
    arc(554,200,1000,265,0xffff818e,0xffea6f8a);
    arc(24,691,385,746,0xff487ce4,0xffa452c9);
    arc(420,1040,428,772,0xff375cd4,0xff673fbd);
    arc(826,770,998,552,0xff183cb0,0xff4662cb);
    arc(590,1090,924,870,0xff173572,0xff3156b9);
}
void app(Paint& p,int k){
    auto& g=p.g;
    g.Clear(gp::Color(k==3?0xff20263a:0xfffafbfe));
    p.r(0,0,640,45,1,k==3?0xff303b50:0xffeff1f6);
    for(int n=0;n<3;n++)p.r(514+n*45,20,13,3,1,k==3?0xffdae1f2:0xffa0a6b1);
    const wchar_t* names[]={L"收件箱",L"日历",L"照片",L"数据概览",L"笔记",L"文件",L"联系人",L"任务清单"};
    p.r(15,12,22,22,5,accent[k]);
    p.label(names[k],46,0,150,45,18,k==3?0xffefeff7:0xff393a4d,true);
    if(k==1){
        p.label(L"12 月",22,53,150,52,29,0xff333342,true);
        p.r(503,65,108,26,13,0xffffe1df);
        for(int n=0;n<35;n++){
            int x=18+n%7*87,y=110+n/7*57;
            p.r(x,y,85,55,3,0xfff1f3f7);
            if(n==15)p.dot(x+16,y+15,13,accent[k]);
            p.label(std::to_wstring(n+1).c_str(),x+2,y+1,28,28,15,n==15?0xffffffff:0xff333543,true,1);
            if(n%4==1||n%7==0)p.r(x+4,y+30,74,15,5,n%2?0xff98c5ff:0xfffeb5a2);
        }
    }else if(k==2){
        gp::LinearGradientBrush sea(gp::Point(0,45),gp::Point(0,385),gp::Color(0xff348aba),gp::Color(0xffcbf4e9));
        g.FillRectangle(&sea,0,45,640,350);
        p.dot(469,140,47,0xffffe9b6);
        for(int n=0;n<3;n++){
            int y=150+n*57;
            gp::GraphicsPath mountain;
            mountain.AddBezier(0,y+25,210,y-128,331,y+250,640,y);
            mountain.AddLine(640,410,0,410);mountain.CloseFigure();
            gp::SolidBrush b(gp::Color(n==0?0xff72c2b5:n==1?0xff248b89:0xff185761));g.FillPath(&b,&mountain);
        }
    }else if(k==3){
        p.label(L"2,841.76",25,56,380,69,40,0xfff6f8ff,true);
        p.r(26,130,111,21,7,0xff22696c);
        gp::Pen line(gp::Color(0xff70ebd1),5);
        gp::PointF prev{26,256};
        for(int n=0;n<29;n++){
            float v=238-n*3+26*std::sin(.72f*n)+float((n*47)%31);
            gp::PointF here{float(32+n*20),v};g.DrawLine(&line,prev,here);prev=here;
            p.r(here.X,315+(n*7)%35,11,78-(n*7)%35,3,n%4?0xff556dbc:0xffb29eff);
        }
    }else{
        p.r(0,45,165,355,1,k==4?0xfffff4ce:0xffe5eaf2);
        for(int n=0;n<7;n++){
            int y=69+n*34;
            if(n==0)p.r(10,y-6,145,31,8,k==4?0xffffe79a:0xffccddfd);
            p.r(21,y+2,16,16,4,accent[k]);p.r(50,y+5,69+n%3*12,8,4,0xffa7afbc);
        }
        if(k==0||k==6||k==7){
            for(int n=0;n<5;n++){
                int y=53+n*69;
                if(!n)p.r(177,y,450,65,8,0xffe7f2ff);
                p.dot(219,y+31,20,accent[(n+2)%6]);
                p.r(257,y+13,91,9,4,0xff455263);p.r(257,y+31,248-n*12,7,3,0xffa5b1c4);
                p.r(257,y+46,329-n*17,6,3,0xffd7dce3);
            }
        }else if(k==4){
            p.label(L"周末计划",202,60,280,49,24,0xff303442,true);
            for(int n=0;n<7;n++){
                int y=126+31*n;
                p.dot(221,y,8,n<3?0xfff5b133:0xffdce1eb);
                p.r(247,y-4,183+n%3*63,8,4,0xffb6bdca);
            }
        }else{
            for(int n=0;n<9;n++){
                int x=210+n%3*145,y=75+n/3*108;
                p.r(x,y,44,32,6,0xff368bdc);p.r(x,y+12,91,51,6,0xff6bc5fd);
                p.r(x+12,y+75,62,7,3,0xffb5bac8);
            }
        }
    }
}
void icon(Paint& p,int x,int y,int k){
    auto state=p.g.Save();p.g.TranslateTransform((float)x,(float)y);
    for(int j=3;j>=0;j--)p.r(-j,2-j,38+2*j,38+2*j,10+j,0x2008122d);
    p.r(0,0,38,38,10,0xfffdfdff);p.r(3,3,32,32,8,accent[k]);
    auto white=DWORD(0xffffffff);
    if(k==0){
        p.r(7,11,24,16,2,white);gp::Pen pen(gp::Color(accent[k]),1.6f);
        p.g.DrawLine(&pen,6,11,19,21);p.g.DrawLine(&pen,19,21,32,11);
    }else if(k==1){
        p.r(3,12,32,21,4,white);p.label(L"28",3,11,32,23,17,0xff252a3b,true,1);
    }else if(k==2){
        p.dot(24,13,4,white);gp::Point pts[]={{7,28},{16,15},{22,23},{26,19},{32,28}};
        gp::SolidBrush snow{gp::Color(white)};p.g.FillPolygon(&snow,pts,5);
    }else if(k==3){
        for(int j=0;j<3;j++)p.r(9+j*8,21-j*6,5,8+j*6,2,white);
    }else if(k==4){
        p.r(8,9,22,21,3,white);
        for(int j=0;j<3;j++)p.r(11,13+j*5,15-j*2,2,1,accent[k]);
    }else if(k==6){
        p.dot(19,14,5,white);p.r(10,21,18,9,5,white);
    }else if(k==7){
        gp::Pen pen(gp::Color(white),3.f);
        p.g.DrawLine(&pen,10,19,16,25);p.g.DrawLine(&pen,16,25,28,12);
    }else{
        p.r(7,11,11,9,2,white);p.r(7,15,24,13,3,white);
    }
    p.g.Restore(state);
}
void thumbnail(gp::Graphics& g,const PageShape& page,int k){
    Surface src(640,400);
    {gp::Graphics flat(src.dc);Paint ui(flat,false);app(ui,k);}
    GdiFlush();
    auto& proj=page.project;
    int w=width(page.box),h=height(page.box);
    vector<DWORD> dst(w*h,0);
    for(int y=0;y<h;y++)for(int x=0;x<w;x++){
        int r=0,b=0,green=0,a=0;
        for(int i=0;i<3;i++)for(int j=0;j<3;j++){
            auto uv=proj.uv(x+(i+.5f)/3,y+(j+.5f)/3);
            float dx=max(0.f,page.radius-w*min(uv.X,1-uv.X));
            float dy=max(0.f,page.radius-h*min(uv.Y,1-uv.Y));
            if(dx*dx+dy*dy>page.radius*page.radius)continue;
            auto color=src.pixels[clamp(int(uv.Y*400),0,399)*640+clamp(int(uv.X*640),0,639)];
            r+=int((color>>16)&255);green+=int((color>>8)&255);b+=int(color&255);a+=255;
        }
        dst[y*w+x]=(DWORD(a/9)<<24)|(DWORD(r/9)<<16)|(DWORD(green/9)<<8)|DWORD(b/9);
    }
    gp::Bitmap image(w,h,w*4,PixelFormat32bppPARGB,(BYTE*)dst.data());
    g.DrawImage(&image,int(page.box.left),int(page.box.top),w,h);
}
int render(){
    Screen s;s.dpi=120;s.work=rect(0,0,W,H);
    int cw=s.lane(),ch=s.pitch(Both),avail=min(s.thumb(),cw-s.px(34));
    gp::Bitmap out(W,H,PixelFormat32bppPARGB);
    {
        gp::Graphics g(&out);Paint p(g,false);canvas(g);
        for(Sides side:{Left,Right})for(int row=0;row<3;row++){
            auto state=g.Save();
            g.TranslateTransform(side==Left?0.f:float(W-cw),float((H-3*ch)/2+row*ch));
            int n=row==1?2:1,k=row+(side==Right?3:0);
            gp::Bitmap overlay(cw,ch,PixelFormat32bppPARGB);gp::Graphics glass(&overlay);
            glass.SetSmoothingMode(gp::SmoothingModeAntiAlias);glass.Clear(0);
            PageShape front;
            for(int j=n-1;j>=0;j--){
                front=pageShape(cw,ch,avail,120,n,j,1.60,side,2,0);
                thumbnail(g,front,j?6+sideIndex(side):k);Card::decorate(glass,front,j,side,120,0,true);
            }
            glass.Flush();g.DrawImage(&overlay,0,0,cw,ch);
            int y=front.box.top+int(front.project.at(side==Left?.20f:.80f,1).Y)-20;
            int x=side==Left?front.box.left-2:front.box.right+2-38;
            icon(p,x,y,k);if(n==2)icon(p,x+(side==Left?35:-35),y,6+sideIndex(side));
            g.Restore(state);
        }
        Options settings;settings.glass=true;
        Panel panel;panel.dpi=120;panel.opt=&settings;panel.windows=9;panel.sets=7;
        int pw=scaled(Panel::W,120),ph=scaled(Panel::H,120),x=(W-pw)/2,y=(H-ph)/2;
        Surface content(pw,ph);panel.draw(content.dc,rect(0,0,pw,ph));GdiFlush();
        gp::Bitmap image(pw,ph,pw*4,PixelFormat32bppRGB,(BYTE*)content.pixels);
        for(int j=18;j>=1;j--)p.r(x-j*1.2f,y-j+7,pw+j*2.4f,ph+j*2,35+j,0x0209193c);
        gp::GraphicsPath crop;continuous(crop,x,y,pw,ph,scaled(28,panel.dpi));g.SetClip(&crop);g.DrawImage(&image,x,y,pw,ph);
    }
    return out.Save(L"build/dual-preview.png",&png,nullptr)==gp::Ok?0:1;
}
}
int main(){
    gp::GdiplusStartupInput init;ULONG_PTR token{};gp::GdiplusStartup(&token,&init,nullptr);
    int result=render();gp::GdiplusShutdown(token);return result;
}
