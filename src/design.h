#pragma once
#include "perspective.h"

// Superelliptic corners. The local curvature tends to zero where the corner
// joins each straight edge. This is the same fourth-power profile as the SDF.
inline void continuous(gp::GraphicsPath& path,float x,float y,float w,float h,float r){
    r=min(r,min(w,h)*.5f);
    if(r<.5f){path.AddRectangle(gp::RectF(x,y,w,h));return;}
    constexpr int steps=14;
    gp::PointF points[4*(steps+1)];
    for(int c=0;c<4;c++)for(int k=0;k<=steps;k++){
        float a=k*(1.570796327f/steps);
        float u=std::sqrt(max(0.f,std::cos(a))),v=std::sqrt(max(0.f,std::sin(a)));
        if(c&1)std::swap(u,v);
        bool left=c==0||c==3,top=c<2;
        points[c*(steps+1)+k]={left?x+r*(1-u):x+w-r*(1-u),top?y+r*(1-v):y+h-r*(1-v)};
    }
    path.AddPolygon(points,int(std::size(points)));
}
struct Paint {
    gp::Graphics& g;
    DWORD ink,muted,accent,box,line,track,hot,chip;
    bool night,liquid;
    Paint(gp::Graphics& gc,bool dark,bool glass=false):g(gc),night(dark),liquid(glass){
        ink=dark?0xfff8faff:0xff0d1824;muted=dark?0xffe1e8f1:0xff354357;
        accent=dark?0xffb5dcff:0xff004c9e;
        box=dark?0xff292c35:0xfffdfefe;line=dark?0x20ffffff:0x170a1c32;
        track=dark?0x88b7c3d4:0x5662798f;hot=dark?0x21ffffff:0x4cffffff;
        chip=dark?0x40333847:0x19172b42;
        g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(gp::TextRenderingHintAntiAliasGridFit);
    }
    void r(float x,float y,float w,float h,float radius,DWORD fill){
        if(radius>=min(w,h)*.49f){rounded(g,x,y,w,h,radius,fill);return;}
        gp::GraphicsPath path;continuous(path,x,y,w,h,radius);
        gp::SolidBrush brush{gp::Color(fill)};g.FillPath(&brush,&path);
    }
    void dot(float x,float y,float rad,DWORD color){
        gp::SolidBrush brush{gp::Color(color)};g.FillEllipse(&brush,x-rad,y-rad,rad*2,rad*2);
    }
    void label(const wchar_t *s,float x,float y,float w,float h,float size,DWORD color,
               bool bold=false,int align=0){
        gp::Font f(L"Microsoft YaHei UI",size,bold?gp::FontStyleBold:gp::FontStyleRegular,gp::UnitPixel);
        gp::StringFormat fmt;
        fmt.SetAlignment((gp::StringAlignment)align);fmt.SetLineAlignment(gp::StringAlignmentCenter);
        fmt.SetFormatFlags(gp::StringFormatFlagsNoWrap);fmt.SetTrimming(gp::StringTrimmingEllipsisCharacter);
        gp::SolidBrush b{gp::Color(color)};g.DrawString(s,-1,&f,gp::RectF(x,y,w,h),&fmt,&b);
    }
    void glyph(int id,float x,float y,DWORD color,float size=17){
        auto state=g.Save();g.TranslateTransform(x-size/2,y-size/2);g.ScaleTransform(size/20,size/20);
        gp::Pen pen(gp::Color(color),1.62f);
        pen.SetLineCap(gp::LineCapRound,gp::LineCapRound,gp::DashCapRound);pen.SetLineJoin(gp::LineJoinRound);
        auto l=[&](float a,float b,float c,float d){g.DrawLine(&pen,a,b,c,d);};
        auto frame=[&](float a,float b,float w,float h){
            gp::GraphicsPath p;roundPath(p,a,b,w,h,2.2f);g.DrawPath(&pen,&p);
        };
        switch(id){
        case 1:g.DrawEllipse(&pen,2,2,16,16);l(10,5,10,10);l(10,10,14,12);break;
        case 2:frame(4,5,12,10);l(1,10,4,10);l(16,10,19,10);l(10,2,10,5);l(10,15,10,18);break;
        case 3:frame(2,6,12,11);l(6,3,16,3);l(16,3,18,5);l(18,5,18,13);break;
        case 4:frame(1.5f,3,17,12);l(10,15,10,18);l(6,18,14,18);break;
        case 5:case 63:l(3,10,17,10);l(12,5,17,10);l(12,15,17,10);if(id==63)l(3,4,3,16);else {l(3,5,7,5);l(3,15,7,15);}break;
        case 8:frame(1.5f,3,17,14);l(7,3,7,17);break;
        case 9:l(3,5,15,2);l(15,2,15,18);l(15,18,3,15);l(3,15,3,5);l(18,6,18,14);break;
        case 11:l(2,7,10,3);l(10,3,18,7);l(18,7,10,11);l(10,11,2,7);
            l(2,11,10,15);l(10,15,18,11);l(2,15,10,19);l(10,19,18,15);break;
        case 61:g.DrawEllipse(&pen,2,2,16,16);g.DrawArc(&pen,5,5,10,10,190,73);break;
        case 62:l(2,9,9,2);l(2,4,2,9);l(2,9,7,9);l(18,11,11,18);l(18,16,18,11);l(18,11,13,11);break;
        case 64:g.DrawPolygon(&pen,std::array<gp::PointF,6>{{{10,1},{17,4},{17,12},{10,19},{3,12},{3,4}}}.data(),6);
            l(7,10,9,12);l(9,12,13,8);break;
        case 65:g.DrawArc(&pen,2,2,16,16,-42,302);l(17,2,17,7);l(17,7,12,7);break;
        case 66:for(int i=0;i<4;i++)frame(2+(i%2)*9,2+(i/2)*9,6.4f,6.4f);break;
        case 67:l(3,7,10,14);l(10,14,17,7);break;
        case 68:l(4,10,8,14);l(8,14,16,5);break;
        case 69:g.DrawEllipse(&pen,2,2,16,16);l(10,2,10,18);g.DrawArc(&pen,6,2,8,16,90,180);break;
        default:
            l(2,6,5,6);l(10,6,18,6);g.DrawEllipse(&pen,5.f,3.5f,5.f,5.f);
            l(2,14,10,14);l(15,14,18,14);g.DrawEllipse(&pen,10.f,11.5f,5.f,5.f);
        }
        g.Restore(state);
    }
    void emblem(float x,float y,float side){
        auto s=g.Save();g.TranslateTransform(x,y);g.ScaleTransform(side/40,side/40);
        r(0,1.5f,40,40,13,0x26224d85);
        gp::GraphicsPath shape;continuous(shape,0,0,40,40,13);
        gp::LinearGradientBrush b(gp::PointF(6,0),gp::PointF(32,40),gp::Color(0xff47bffc),gp::Color(0xff2054dc));
        g.FillPath(&b,&shape);
        r(7,10,5,9,2,0xdfffffff);r(7,21,5,9,2,0xdfffffff);
        r(15,10,18,20,5,0xeeffffff);r(17,14,14,14,3,0xff3885ef);
        g.Restore(s);
    }
    void section(int y,int h){
        if(!liquid){
            r(18,y+1,324,h,21,0x0e0d1625);
            r(18,y,324,h,21,box);
        }
    }
    void toggle(float x,float y,bool value,float scale=1){
        if(liquid)return;
        auto state=g.Save();g.TranslateTransform(x,y);g.ScaleTransform(scale,scale);
        r(0,0,36,21,10.5f,value?0xff087af1:track);
        r(1,1,34,19,9.5f,0x0fffffff);
        float cx=value?25.5f:10.5f;
        dot(cx,11.6f,8.9f,0x300a1426);dot(cx,10.5f,8.6f,0xfffbfdff);
        g.Restore(state);
    }
    void tabs(bool general,bool hover){
        r(18,69,324,34,17,chip);
        if(!liquid){
            float x=general?180:21;
            r(x,73,159,28,14,0x180a1526);
            r(x,72,159,28,14,night?0xff505663:0xfffefeff);
            if(hover)r(general?21:180,72,159,28,14,hot);
        }
        for(int i=0;i<2;i++){
            auto color=general==i?ink:muted;
            glyph(i?70:8,63+159*i,86,color,15);
            label(i?L"通用与外观":L"窗口与动画",74+159*i,69,90,34,13,color,general==i);
        }
    }
    void sky(){
        gp::LinearGradientBrush sky(gp::Point(0,0),gp::Point(0,112),gp::Color(0xff619cde),gp::Color(0xffd8f4ff));
        gp::Color stops[]={gp::Color(0xff487ed0),gp::Color(0xfff7cbbb),gp::Color(0xffa2d4ec),gp::Color(0xff497dc6)};
        float positions[]={0,.54f,.61f,1};sky.SetInterpolationColors(stops,positions,4);sky.SetWrapMode(gp::WrapModeTileFlipXY);
        g.FillRectangle(&sky,0,0,324,117);dot(247,37,12,0xffffedc9);
        for(int k=0;k<3;k++){
            gp::GraphicsPath ridge;
            ridge.AddLine(-1,62,0,38+k*10);
            for(int i=0;i<163;i++){
                float x=i*2.f;
                float y=48+k*9-std::cos(x*.023f+k)*14+std::sin(x*.049f+1.7f*k)*6+
                    std::sin(x*.165f)*1.35f+std::sin(x*.278f+.4f*k)*.6f;
                ridge.AddLine(x,y,x+2,y+.2f);
            }
            ridge.AddLine(325,76+k*6,-1,76+k*6);ridge.CloseFigure();
            gp::SolidBrush hill(gp::Color(k==0?0xff8589bd:k==1?0xff496da6:0xff25538d));
            g.FillPath(&hill,&ridge);
        }
        for(int k=0;k<21;k++){
            int w=8+(k*19)%31;
            r(247-w*.5f+std::sin(k*4.f)*6,89+k*1.3f,w,.7f,.3f,0x68ffdbc1);
        }
    }
    void mini(float x,float y,float w,float h,DWORD color,bool detailed,bool icon=false){
        auto state=g.Save();g.TranslateTransform(x,y);g.ScaleTransform(w/136,h/86);
        for(int j=1;j<=5;++j)r(-j,2-j,136+2*j,86+2*j,7+j,0x0b102046);
        r(0,0,136,86,7,0xfaffffff);
        r(0,0,37,86,7,0xffe8ecf6);r(17,0,20,86,0.1f,0xffe8ecf6);
        for(int j=0;j<3;j++)dot(7+j*5.5f,7,1.85f,j==0?0xffff6259:j==1?0xffffba31:0xff26c244);
        r(5,19,27,7,2,0xffc8d7f5);
        for(int j=0;j<4;j++)r(8,31+j*9,18+(j&1)*4,3,1.5f,0xffc3cbd8);
        r(45,9,34,4,2,0xffaebbcf);
        if(detailed){
            r(45,20,82,32,4,color);
            r(52,27,26,4,2,0xe0ffffff);r(52,36,43,2,1,0xb0ffffff);
            dot(113,34,9,0x33ffffff);dot(113,34,5,0x70ffffff);
            for(int j=0;j<3;j++){
                r(45+j*29,59,24,17,3,j==0?0xffd9e5ff:j==1?0xffd4f2ed:0xffffe7c9);
                r(45+j*29,79,15,2,1,0xffd4d9e3);
            }
        }else{
            r(45,20,82,42,4,color);r(45,67,56,4,2,0xffd4d9e3);
        }
        g.Restore(state);
        if(icon){r(x-2,y+h-6,10,10,2.5f,0xffffffff);r(x-.8f,y+h-4.8f,7.6f,7.6f,1.8f,color);}
    }
    void shelf(float y,Sides side,int depth,DWORD color,bool outerNear,bool behind=false){
        float h=25,w=1.65f*h*Projection::widthPerHeight((float)tiltAngle(depth));
        float x=26.f-w*.5f+(behind?(outerNear?4.f:-4.f):0.f);
        if(side==Right)x=324-x-w;
        auto state=g.Save();g.TranslateTransform(x,y-(behind?4.f:0.f));
        Projection p(w,h,side,float(tiltAngle(depth)),outerNear);
        gp::GraphicsPath shape;p.path(shape,2.5f);
        g.TranslateTransform(0,1.3f);
        for(float d:{5.f,3.f,1.f}){
            gp::Pen shadow(gp::Color(0x200f1c46),d);g.DrawPath(&shadow,&shape);
        }
        g.TranslateTransform(0,-1.3f);
        gp::SolidBrush front(gp::Color(behind?0xffd4dcef:0xfff8fbff));g.FillPath(&front,&shape);
        auto quad=[&](float l,float t,float r,float b,DWORD col){
            gp::PointF corners[]={p.at(l,t),p.at(r,t),p.at(r,b),p.at(l,b)};
            gp::SolidBrush br{gp::Color(col)};g.FillPolygon(&br,corners,4);
        };
        quad(.04f,.08f,.28f,.93f,0xffd4def0);
        quad(.34f,.18f,.94f,.63f,color);
        quad(.34f,.72f,.81f,.78f,0xffbcc5da);quad(.34f,.83f,.68f,.87f,0xffc8d0e2);
        if(!behind){
            float iconX=side==Left?-2:w-8;
            r(iconX,15,10,10,2.6f,0xffffffff);r(iconX+1,16,8,8,2,color);
        }
        g.Restore(state);
    }
    void segment(int y,int selected,const wchar_t* const labels[],int n=3){
        r(144,y+7,185,30,15,chip);
        float w=181.f/n;
        if(!liquid){
            r(146+selected*w,y+10,w,25,12.5f,0x160a1524);
            r(146+selected*w,y+9,w,25,12.5f,night?0xcc5a6271:0xdfffffff);
        }
        for(int k=0;k<n;k++)label(labels[k],146+w*k,y,w,44,12.8f,ink,selected==k,1);
    }
    void illustration(bool on,const Options& o,bool general){
        auto state=g.Save();g.TranslateTransform(18,114);g.ScaleTransform(1,.795f);
        gp::GraphicsPath crop;continuous(crop,0,0,324,117,21);g.SetClip(&crop);
        sky();
        if(general){
            r(80,23,164,73,24,0x3306173a);
            r(80,20,164,73,24,0xc0233855);
            g.TranslateTransform(97,31);g.ScaleTransform(1,1.26f);
            emblem(0,0,40);
            label(L"StageLite",50,-2,94,25,16.5f,0xfff8fcff,true);
            label((wstring(L"版本 ")+versionText).c_str(),50,20,97,20,12,0xffdfedff);
        }else if(on){
            for(auto side:{Left,Right})if(o.sides&side){
                if(o.recent){
                    bool left=side==Left;
                    shelf(10,side,o.depth,left?0xff287fe7:0xff8270d6,o.outerNear);
                    if(o.together)shelf(46,side,o.depth,0xff7489cb,o.outerNear,true);
                    shelf(46,side,o.depth,left?0xff27a691:0xffef795e,o.outerNear);
                    shelf(82,side,o.depth,left?0xffeda34c:0xff168fb8,o.outerNear);
                }else r(side==Left?0:321,42,3,33,1.5f,0xeafafaff);
            }
            float shift=o.recent?(o.sides==Left?18.f:o.sides==Right?-18.f:0.f):0.f;
            mini(o.fit?94.f+shift:66.f,14,137,88,0xff518dec,true);
        }else{
            mini(31,12,126,80,0xff3cbca4,true);
            mini(174,26,130,82,0xffff9152,true);mini(86,19,128,81,0xff548ffc,true);
        }
        g.Restore(state);
    }
};
