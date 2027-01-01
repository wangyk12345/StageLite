#pragma once
#include "design.h"
#include "glass.h"

// Closed form of a critically damped oscillator. Retargeting keeps the current
// velocity, including when a press or a menu opening is reversed mid-flight.
struct Spring {
    float pos=0,velocity=0,target=0;
    void reset(float value){pos=target=value;velocity=0;}
    bool drive(float dt,float omega,bool animate,float epsilon=.001f){
        float d=pos-target;
        if(!animate||(std::abs(d)<epsilon&&std::abs(velocity)<omega*epsilon)){
            bool moved=pos!=target;reset(target);return moved;
        }
        float a=velocity+omega*d,k=std::exp(-omega*dt);
        pos=target+(d+a*dt)*k;
        velocity=(velocity-omega*a*dt)*k;
        return true;
    }
};

// Panel-owned menus consume the existing Win32 command tree, including
// disabled, checked and nested entries. Tray and fallback still use HMENU.
struct Sheet {
    struct Entry {
        wstring title,key;
        HMENU sub{};
        UINT id{};
        int y=0;
        bool disabled=false,checked=false,back=false;
    };
    HMENU root{};
    vector<HMENU> levels;
    vector<Entry> rows;
    int left=0,top=0,w=0,h=0,hot=-1;
    bool upper=false,dirty=false;
    Spring open;
    ~Sheet(){clear();}
    void clear(){
        if(root)DestroyMenu(root);
        root=nullptr;levels.clear();rows.clear();open.reset(0);hot=-1;dirty=false;
    }
    bool active()const{return root&&open.target>0;}
    void load(){
        rows.clear();hot=-1;dirty=true;
        int y=8;
        if(levels.size()>1){rows.push_back({L"‹   返回",L"",nullptr,0,y,false,false,true});y+=34;}
        auto m=levels.back();
        for(int k=0;k<GetMenuItemCount(m);k++){
            MENUITEMINFO mi{};mi.cbSize=sizeof mi;
            wchar_t text[256]{};
            mi.fMask=MIIM_STRING|MIIM_FTYPE|MIIM_ID|MIIM_STATE|MIIM_SUBMENU;
            mi.dwTypeData=text;mi.cch=255;
            if(!GetMenuItemInfo(m,k,TRUE,&mi))continue;
            if(mi.fType&MFT_SEPARATOR){y+=6;continue;}
            wstring label=text;
            auto split=label.find(L'\t');
            rows.push_back({label.substr(0,split),split==wstring::npos?L"":label.substr(split+1),
                            mi.hSubMenu,mi.wID,y,!!(mi.fState&MFS_DISABLED),!!(mi.fState&MFS_CHECKED),false});
            y+=34;
        }
        h=y+8;w=upper?316:200;left=upper?22:40;top=upper?64:582-h;
    }
    void begin(HMENU m,bool above){
        auto prior=open;
        bool resume=root&&upper==above;
        clear();root=m;upper=above;levels.push_back(m);load();
        if(resume)open=prior;
        open.target=1;
    }
    void close(){open.target=0;}
    void back(){
        if(levels.size()==1){close();return;}
        levels.pop_back();load();
    }
    int hit(int x,int y)const{
        if(x<left||x>=left+w)return -1;
        for(size_t k=0;k<rows.size();k++){
            auto& r=rows[k];if(y>=top+r.y&&y<top+r.y+34&&!r.disabled)return int(k);
        }
        return -1;
    }
    void point(int k){if(hot!=k){hot=k;dirty=true;}}
    void step(int dir){
        int n=int(rows.size());if(!n)return;
        int k=hot<0?(dir==1?-1:0):hot;
        for(int tries=0;tries<n;++tries){
            k=(k+n+dir)%n;if(!rows[k].disabled){point(k);break;}
        }
    }
    void choose(HWND host,int k){
        if(k<0){close();return;}
        auto& row=rows[k];
        if(row.disabled)return;
        if(row.back){back();return;}
        if(row.sub){levels.push_back(row.sub);load();return;}
        close();PostMessage(host,WM_COMMAND,row.id,0);
    }
    void key(HWND host,WPARAM key){
        switch(key){
        case VK_ESCAPE:case VK_LEFT:back();break;
        case VK_UP:step(-1);break;
        case VK_DOWN:case VK_TAB:step(1);break;
        case VK_HOME:point(-1);step(1);break;
        case VK_END:point(-1);step(-1);break;
        case VK_RIGHT:if(hot>=0&&rows[hot].sub){choose(host,hot);step(1);}break;
        case VK_SPACE:case VK_RETURN:if(hot>=0)choose(host,hot);break;
        }
    }
    bool upload(optics::Renderer& gpu,int dpi,bool dark){
        if(!dirty)return true;
        auto& t=gpu.menu;
        int pw=scaled(w,dpi),ph=scaled(h,dpi);
        if(t.w!=pw||t.h!=ph){t={};if(!t.init(gpu.dev.Get(),pw,ph))return false;}
        Surface pixels(pw,ph);if(!pixels.pixels)return false;
        {
            gp::Bitmap bmp(pw,ph,pw*4,PixelFormat32bppPARGB,(BYTE*)pixels.pixels);
            gp::Graphics g(&bmp);g.Clear(0);g.ScaleTransform(dpi/96.f,dpi/96.f);Paint p(g,dark,true);
            for(size_t k=0;k<rows.size();k++){
                auto& r=rows[k];int y=r.y;
                bool select=int(k)==hot;
                if(select)p.r(6,y+1,w-12,32,13,dark?0x553f98ff:0x242877eb);
                DWORD color=r.disabled?(p.ink&0xffffff)|0x70000000:p.ink;
                if(r.checked)p.glyph(68,17,y+17,p.accent,15);
                p.label(r.title.c_str(),upper?18:31,y,w-(r.key.empty()?50:138),34,13,color,r.checked);
                if(r.sub)p.label(L"›",w-34,y-1,24,34,20,p.muted,false,1);
                if(!r.key.empty())p.label(r.key.c_str(),w-126,y,109,34,11.2f,p.muted,false,2);
            }
        }
        gpu.transfer(t,pixels);dirty=false;return true;
    }
};
