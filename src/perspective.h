#pragma once
#include "base.h"
#include <dcomp.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

// Rotate a plane around its vertical axis. In both columns the outer edge
// (at the screen border) is nearest by default. The inner edge recedes.
// x and y are not reflected: even on the right the contents read left to right.
struct Projection {
    float w=1,h=1,d0=1,d1=1;
    static constexpr float rad=.01745329251994329577f;
    static float depth(float angle){return .26f*std::sin(angle*rad);}
    static float widthPerHeight(float angle){
        return std::cos(angle*rad)/(1+depth(angle));
    }
    Projection()=default;
    Projection(float width,float height,Sides side,float angle,bool outerNear=true):w(width),h(height){
        float k=depth(angle);
        bool nearLeft=(side==Left)==outerNear;
        (nearLeft?d1:d0)=(1+k)/(1-k);
    }
    gp::PointF at(float u,float v)const{
        float q=d0+(d1-d0)*u;
        return {w*d1*u/q,h*(.5f+(v-.5f)/q)};
    }
    gp::PointF uv(float x,float y)const{
        float u=x*d0/(w*d1-x*(d1-d0));
        return {u,.5f+(y/h-.5f)*(d0+(d1-d0)*u)};
    }
    D3DMATRIX matrix(float inputW,float inputH)const{
        D3DMATRIX m{};
        m._11=w*d1/inputW;m._12=.5f*h*(d1-d0)/inputW;m._14=(d1-d0)/inputW;
        m._22=h/inputH;m._33=1.f;m._42=.5f*h*(d0-1);m._44=d0;
        return m;
    }
    void path(gp::GraphicsPath& p,float radius)const{
        float r=min(radius,.28f*min(w,h));
        float rx=r/w,ry=r/h;
        // Sample only the corners. Edges are exactly straight after projection.
        gp::PointF pts[28];int n=0;
        for(int c=0;c<4;c++){
            float u=(c==0||c==3)?rx:1-rx,v=c<2?ry:1-ry;
            for(int j=0;j<=6;j++){
                float a=(180+c*90+j*15)*rad;
                pts[n++]=at(u+rx*std::cos(a),v+ry*std::sin(a));
            }
        }
        p.AddPolygon(pts,n);
    }
};
struct PageShape {
    RECT box{};
    Projection project;
    float radius=0;
};
// Insets and perspective are applied in local coordinates before anchoring the
// card to the monitor. Deeper pages peek out at the vanishing side.
inline PageShape pageShape(int cw,int ch,int availableW,int dpi,int count,int layer,
                           double aspect,Sides side,int depth,float open,bool outerNear=true){
    auto px=[&](int n){return scaled(n,dpi);};
    float angle=(tiltAngle(depth)+layer*2.5f)*(1-open)+open*layer*2;
    float ratio=float(aspect)*Projection::widthPerHeight(angle);
    int step=min(px(14),availableW/10);
    int maxW=availableW-(count-1)*step+int(px(13)*open);
    int maxH=ch-px(32)-(count-1)*px(7)+int(px(7)*open);
    int h=max(8,min(maxH,int(lround(maxW/ratio))));
    int w=max(8,min(maxW,int(lround(h*ratio))));
    int x=px(14)+(maxW-w)/2+step*(outerNear?layer:count-layer-1);
    int y=(ch-h)/2-px(3)+(count-1)*px(4)-layer*px(10);
    if(side==Right)x=cw-w-x;
    return {rect(x,y,w,h),Projection(float(w),float(h),side,angle,outerNear),
        min(min(w,h)*.082f,9.f*dpi/96.f)};
}

// Shared DWM visuals are an optional Windows-specific fast path. All mutable
// state lives on the UI thread. No D3D renderer, capture session or texture
// readback is created by the application.
struct PerspectiveDevice {
    using SharedVisual=HRESULT(WINAPI*)(HWND,HWND,DWORD,DWM_THUMBNAIL_PROPERTIES*,
                                       void*,void**,HTHUMBNAIL*);
    ComPtr<IDCompositionDesktopDevice> dcomp;
    SharedVisual shared=nullptr;
    bool checked=false;
    HRESULT status=S_FALSE;
    bool ready(){
        if(checked)return shared&&dcomp;
        checked=true;
        // This internal export has no public ABI guarantee. Restrict the fast
        // path to Windows 10/11 builds with its known signature. Fall back to
        // standard DWM thumbnails if it or DirectComposition is unavailable.
        auto dwm=GetModuleHandle(L"dwmapi.dll");
        if(!dwm)return false;
        using Version=LONG(WINAPI*)(OSVERSIONINFOW*);
        OSVERSIONINFOW version{};version.dwOSVersionInfoSize=sizeof version;
        auto getVersion=(Version)(void*)GetProcAddress(GetModuleHandle(L"ntdll.dll"),"RtlGetVersion");
        if(!getVersion||getVersion(&version)!=0||version.dwMajorVersion!=10||
           version.dwBuildNumber<19041||version.dwBuildNumber>27999)return false;
        auto proc=GetProcAddress(dwm,MAKEINTRESOURCEA(147));
        if(!proc)return false;
        status=DCompositionCreateDevice2(nullptr,IID_PPV_ARGS(dcomp.GetAddressOf()));
        if(FAILED(status))return false;
        shared=(SharedVisual)(void*)proc;
        return true;
    }
    void reset(){dcomp.Reset();shared=nullptr;checked=false;status=S_FALSE;}
};
struct SharedPage {
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual2> plane,frame,image;
    ComPtr<IDCompositionMatrixTransform3D> transform;
    ComPtr<IDCompositionRectangleClip> clip;
    HTHUMBNAIL thumb{};
    int tw=0,th=0;
    HRESULT status=S_FALSE;
    SharedPage()=default;
    SharedPage(const SharedPage&)=delete;
    SharedPage& operator=(const SharedPage&)=delete;
    ~SharedPage(){clear();}
    void clear(){
        if(target)target->SetRoot(nullptr);
        if(thumb)DwmUnregisterThumbnail(thumb);
        thumb=nullptr;
        image.Reset();frame.Reset();plane.Reset();transform.Reset();clip.Reset();target.Reset();
    }
    bool fit(PerspectiveDevice& dev,const Projection& projection,float radius){
        if(!transform||!clip)return false;
        const float rx=radius*tw/projection.w,ry=radius*th/projection.h;
        clip->SetTopLeftRadiusX(rx);clip->SetTopRightRadiusX(rx);
        clip->SetBottomLeftRadiusX(rx);clip->SetBottomRightRadiusX(rx);
        clip->SetTopLeftRadiusY(ry);clip->SetTopRightRadiusY(ry);
        clip->SetBottomLeftRadiusY(ry);clip->SetBottomRightRadiusY(ry);
        status=transform->SetMatrix(projection.matrix(float(tw),float(th)));
        if(SUCCEEDED(status))status=dev.dcomp->Commit();
        return SUCCEEDED(status);
    }
    bool init(PerspectiveDevice& dev,HWND view,HWND src,int sourceW,int sourceH,const PageShape& shape,int pixelBudget=0){
        if(!dev.ready()||sourceW<1||sourceH<1)return false;
        // Use a thumbnail-sized intermediate rather than a full app-sized texture.
        float scale=min(1.f,1.6f*shape.project.h/sourceH);
        if(pixelBudget>0)scale=min(scale,std::sqrt(float(pixelBudget)/sourceW/sourceH));
        tw=max(1,int(lround(sourceW*scale)));th=max(1,int(lround(sourceH*scale)));
        DWM_THUMBNAIL_PROPERTIES props{};
        constexpr DWORD enable3D=0x04000000;
        props.dwFlags=DWM_TNP_VISIBLE|DWM_TNP_RECTDESTINATION|DWM_TNP_OPACITY|
                      DWM_TNP_SOURCECLIENTAREAONLY|DWM_TNP_RECTSOURCE|enable3D;
        props.fVisible=TRUE;props.opacity=255;
        props.rcSource=rect(0,0,sourceW,sourceH);props.rcDestination=rect(0,0,tw,th);
        auto d=dev.dcomp.Get();
        auto ok=[&](HRESULT hr){status=hr;return SUCCEEDED(hr);};
        if(!ok(d->CreateTargetForHwnd(view,TRUE,target.GetAddressOf()))||
           !ok(d->CreateVisual(plane.GetAddressOf()))||
           !ok(d->CreateVisual(frame.GetAddressOf()))||
           !ok(d->CreateMatrixTransform3D(transform.GetAddressOf()))||
           !ok(d->CreateRectangleClip(clip.GetAddressOf()))||
           !ok(dev.shared(view,src,2,&props,d,(void**)image.GetAddressOf(),&thumb))||!thumb||!image||
           !ok(clip->SetLeft(0.f))||!ok(clip->SetTop(0.f))||
           !ok(clip->SetRight(float(tw)))||!ok(clip->SetBottom(float(th)))||
           !ok(frame->AddVisual(image.Get(),TRUE,nullptr))||!ok(frame->SetClip(clip.Get()))||
           !ok(plane->AddVisual(frame.Get(),TRUE,nullptr))||
           !ok(plane->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR))||
           !ok(plane->SetEffect(transform.Get()))||!ok(target->SetRoot(plane.Get()))||
           !fit(dev,shape.project,shape.radius)){
            clear();return false;
        }
        return true;
    }
};
