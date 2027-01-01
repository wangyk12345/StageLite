#pragma once
#include "motion.h"
#include <d3d11.h>
#include <dxgi1_2.h>
#include "../build/glass_shaders.h"

namespace optics {
struct Vec {float x=0,y=0,z=0,w=0;};
struct Scene {
    Vec pixel,crop,state,light,button,hover,pop,reveal,slide,switches,extra,choice;
};
struct Texture {
    ComPtr<ID3D11Texture2D> tex;
    ComPtr<ID3D11ShaderResourceView> srv;
    ComPtr<ID3D11RenderTargetView> rtv;
    int w=0,h=0;
    bool init(ID3D11Device* dev,int width,int height,bool writable=false){
        w=width;h=height;
        D3D11_TEXTURE2D_DESC d{};
        d.Width=w;d.Height=h;d.ArraySize=d.MipLevels=d.SampleDesc.Count=1;
        d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE|(writable?D3D11_BIND_RENDER_TARGET:0);
        return SUCCEEDED(dev->CreateTexture2D(&d,nullptr,&tex))&&
            SUCCEEDED(dev->CreateShaderResourceView(tex.Get(),nullptr,&srv))&&
            (!writable||SUCCEEDED(dev->CreateRenderTargetView(tex.Get(),nullptr,&rtv)));
    }
};
struct Renderer {
    HWND hwnd{};
    RECT monitor{},region{};
    HMONITOR display{};
    int widthPx=0,heightPx=0,guard=0;
    bool excluded=false,ready=false,lost=false,compare=false,upload=true,cheap=false;
    unsigned presentations=0;
    int slow=0;
    Scene scene;
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIOutputDuplication> duplication;
    ComPtr<IDCompositionDevice> compositor;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> root;
    ComPtr<IDXGISwapChain1> chain;
    ComPtr<ID3D11RenderTargetView> output;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> down,blurX,blurY,finish,difference;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11Query> predicate;
    Texture raw,next,small,scratch,day,night,menu;
    Renderer()=default;
    Renderer(const Renderer&)=delete;
    ~Renderer(){
        duplication.Reset();
        if(target){target->SetRoot(nullptr);compositor->Commit();}
        if(context)context->ClearState();
        if(excluded&&IsWindow(hwnd))SetWindowDisplayAffinity(hwnd,0);
    }
    bool connect(){
        ComPtr<IDXGIFactory2> factory;
        if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))return false;
        for(UINT n=0;;++n){
            ComPtr<IDXGIAdapter1> a;
            if(FAILED(factory->EnumAdapters1(n,&a)))return false;
            for(UINT k=0;;++k){
                ComPtr<IDXGIOutput> o;
                if(FAILED(a->EnumOutputs(k,&o)))break;
                DXGI_OUTPUT_DESC desc{};
                if(FAILED(o->GetDesc(&desc))||desc.Monitor!=display||!desc.AttachedToDesktop)continue;
                if(desc.Rotation!=DXGI_MODE_ROTATION_IDENTITY)return false;
                monitor=desc.DesktopCoordinates;
                ComPtr<IDXGIOutput1> out;
                if(FAILED(o.As(&out))||FAILED(D3D11CreateDevice(a.Get(),D3D_DRIVER_TYPE_UNKNOWN,nullptr,
                    D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,&context))||
                   dev->GetFeatureLevel()<D3D_FEATURE_LEVEL_10_0||
                   FAILED(out->DuplicateOutput(dev.Get(),&duplication)))return false;
                DXGI_SWAP_CHAIN_DESC1 sc{};
                sc.Width=widthPx;sc.Height=heightPx;sc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
                sc.SampleDesc.Count=1;sc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;sc.BufferCount=2;
                sc.SwapEffect=DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;sc.Scaling=DXGI_SCALING_STRETCH;
                sc.AlphaMode=DXGI_ALPHA_MODE_PREMULTIPLIED;
                ComPtr<ID3D11Texture2D> back;
                ComPtr<IDXGIDevice1> dxgi;
                if(FAILED(factory->CreateSwapChainForComposition(dev.Get(),&sc,nullptr,&chain))||
                   FAILED(chain->GetBuffer(0,IID_PPV_ARGS(&back)))||
                   FAILED(dev->CreateRenderTargetView(back.Get(),nullptr,&output))||
                   FAILED(dev.As(&dxgi)))return false;
                dxgi->SetMaximumFrameLatency(1);
                return SUCCEEDED(DCompositionCreateDevice(dxgi.Get(),IID_PPV_ARGS(&compositor)))&&
                    SUCCEEDED(compositor->CreateTargetForHwnd(hwnd,TRUE,&target))&&
                    SUCCEEDED(compositor->CreateVisual(&root))&&SUCCEEDED(root->SetContent(chain.Get()));
            }
        }
    }
    bool init(HWND window,int dpi){
        hwnd=window;display=MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST);
        RECT r{};GetClientRect(hwnd,&r);widthPx=width(r);heightPx=height(r);
        if(widthPx<1||heightPx<1||GetSystemMetrics(SM_REMOTESESSION))return false;
        using Version=LONG(WINAPI*)(OSVERSIONINFOW*);
        auto version=(Version)(void*)GetProcAddress(GetModuleHandle(L"ntdll.dll"),"RtlGetVersion");
        OSVERSIONINFOW os{};os.dwOSVersionInfoSize=sizeof os;
        if(!version||version(&os)||os.dwBuildNumber<19041)return false;
        // Never sample an unexcluded panel. Win10 pre-2004 returns a black
        // rectangle for this flag, hence the build check above.
        DWORD affinity=0;
        excluded=SetWindowDisplayAffinity(hwnd,0x11)!=FALSE;
        if(!excluded||!GetWindowDisplayAffinity(hwnd,&affinity)||affinity!=0x11)return false;
        DwmFlush();
        if(!connect())return false;
        guard=scaled(22,dpi);
        int w=widthPx+2*guard,h=heightPx+2*guard;
        scene.pixel={float(widthPx),float(heightPx),dpi/96.f,float(guard)};
        auto d=dev.Get();
        D3D11_BUFFER_DESC cb{};cb.ByteWidth=sizeof(Scene);cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SAMPLER_DESC sample{};sample.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sample.AddressU=sample.AddressV=sample.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        sample.ComparisonFunc=D3D11_COMPARISON_NEVER;sample.MaxLOD=D3D11_FLOAT32_MAX;
        D3D11_QUERY_DESC query{D3D11_QUERY_OCCLUSION_PREDICATE,0};
        if(FAILED(d->CreateVertexShader(vertex,sizeof vertex,nullptr,&vs))||
            FAILED(d->CreatePixelShader(reduce,sizeof reduce,nullptr,&down))||
            FAILED(d->CreatePixelShader(horizontal,sizeof horizontal,nullptr,&blurX))||
            FAILED(d->CreatePixelShader(vertical,sizeof vertical,nullptr,&blurY))||
            FAILED(d->CreatePixelShader(glass,sizeof glass,nullptr,&finish))||
            FAILED(d->CreatePixelShader(changed,sizeof changed,nullptr,&difference))||
            FAILED(d->CreateSamplerState(&sample,&sampler))||FAILED(d->CreateBuffer(&cb,nullptr,&constants))||
            FAILED(d->CreateQuery(&query,&predicate))||!raw.init(d,w,h)||!next.init(d,w,h)||
            !small.init(d,(w+3)/4,(h+3)/4,true)||!scratch.init(d,small.w,small.h,true)||
            !day.init(d,widthPx,heightPx)||!night.init(d,widthPx,heightPx))return false;
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vs.Get(),nullptr,0);
        context->PSSetSamplers(0,1,sampler.GetAddressOf());
        context->PSSetConstantBuffers(0,1,constants.GetAddressOf());
        return true;
    }
    void pass(ID3D11RenderTargetView* out,int w,int h,ID3D11PixelShader* ps,
              Texture& input,Texture* second=nullptr,bool ui=false){
        D3D11_VIEWPORT viewport{0,0,float(w),float(h),0,1};
        context->RSSetViewports(1,&viewport);
        context->OMSetRenderTargets(1,&out,nullptr);
        ID3D11ShaderResourceView* textures[]={input.srv.Get(),second?second->srv.Get():nullptr,
            ui?day.srv.Get():nullptr,ui?night.srv.Get():nullptr,ui?menu.srv.Get():nullptr};
        context->PSSetShaderResources(0,5,textures);
        context->PSSetShader(ps,nullptr,0);
        context->Draw(3,0);
        ID3D11ShaderResourceView* clear[5]{};
        context->PSSetShaderResources(0,5,clear);
        context->OMSetRenderTargets(0,nullptr,nullptr);
    }
    void blur(){
        context->UpdateSubresource(constants.Get(),0,nullptr,&scene,0,0);
        auto w=small.w,h=small.h;
        pass(small.rtv.Get(),w,h,down.Get(),raw);
        pass(scratch.rtv.Get(),w,h,blurX.Get(),small);
        pass(small.rtv.Get(),w,h,blurY.Get(),scratch);
    }
    bool relevant(DXGI_OUTDUPL_FRAME_INFO info,RECT area){
        if(info.TotalMetadataBufferSize==0)return true;
        RECT dirty[64],intersection{};
        UINT bytes=0;
        if(FAILED(duplication->GetFrameDirtyRects(sizeof dirty,dirty,&bytes)))return true;
        for(UINT j=0;j<bytes/sizeof(RECT);j++)if(IntersectRect(&intersection,&dirty[j],&area))return true;
        DXGI_OUTDUPL_MOVE_RECT moves[32];
        if(FAILED(duplication->GetFrameMoveRects(sizeof moves,moves,&bytes)))return true;
        for(UINT j=0;j<bytes/sizeof(moves[0]);j++)
            if(IntersectRect(&intersection,&moves[j].DestinationRect,&area))return true;
        return false;
    }
    bool sample(UINT wait=0){
        bool updated=false;
        if(compare){
            BOOL different=FALSE;
            HRESULT hr=context->GetData(predicate.Get(),&different,sizeof different,D3D11_ASYNC_GETDATA_DONOTFLUSH);
            if(hr==S_FALSE)return false;
            if(FAILED(hr)){lost=true;return false;}
            compare=false;
            if(different){std::swap(raw,next);blur();updated=true;}
        }
        POINT pt{};ClientToScreen(hwnd,&pt);
        RECT box=rect(pt.x-guard,pt.y-guard,raw.w,raw.h),clip{};
        if(!IntersectRect(&clip,&box,&monitor)){lost=true;return false;}
        bool moved=!EqualRect(&box,&region);
        DXGI_OUTDUPL_FRAME_INFO info{};ComPtr<IDXGIResource> resource;
        auto hr=duplication->AcquireNextFrame(wait,&info,&resource);
        if(hr==DXGI_ERROR_WAIT_TIMEOUT)return updated;
        if(FAILED(hr)){lost=true;return false;}
        RECT src=clip;OffsetRect(&src,-monitor.left,-monitor.top);
        bool needed=moved||(info.LastPresentTime.QuadPart&&relevant(info,src));
        if(needed){
            ComPtr<ID3D11Texture2D> texture;
            if(FAILED(resource.As(&texture)))lost=true;
            else{
                D3D11_BOX area{UINT(src.left),UINT(src.top),0,UINT(src.right),UINT(src.bottom),1};
                context->CopySubresourceRegion(next.tex.Get(),0,clip.left-box.left,clip.top-box.top,0,texture.Get(),0,&area);
            }
        }
        if(FAILED(duplication->ReleaseFrame()))lost=true;
        if(!needed||lost)return updated;
        if(moved){
            region=box;
            scene.crop={float(clip.left-box.left),float(clip.top-box.top),float(clip.right-box.left),float(clip.bottom-box.top)};
            std::swap(raw,next);blur();ready=true;return true;
        }
        // DWM may mark the excluded HWND dirty after our own Present. Do not
        // feed those events into a redraw loop. Poll the query on a later tick.
        context->Begin(predicate.Get());
        pass(scratch.rtv.Get(),scratch.w,scratch.h,difference.Get(),next,&raw);
        context->End(predicate.Get());context->Flush();compare=true;
        return updated;
    }
    void transfer(Texture& t,Surface& s){
        GdiFlush();
        context->UpdateSubresource(t.tex.Get(),0,nullptr,s.pixels,s.w*4,0);
    }
    bool present(){
        if(!ready||lost)return false;
        auto now=motion::ticks();
        scene.state.w=cheap;
        context->UpdateSubresource(constants.Get(),0,nullptr,&scene,0,0);
        pass(output.Get(),widthPx,heightPx,finish.Get(),raw,&small,true);
        auto hr=chain->Present(0,0);
        if(FAILED(hr)){lost=true;return false;}
        if(!presentations&&(FAILED(target->SetRoot(root.Get()))||FAILED(compositor->Commit()))){lost=true;return false;}
        ++presentations;
        slow=motion::ticks()-now>motion::frequency()/40?slow+1:max(0,slow-1);
        if(slow>=4)cheap=true;
        return true;
    }
};
}
