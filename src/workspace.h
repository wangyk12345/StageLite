#pragma once
#include "desktop.h"

// The file contains only a user supplied name, opaque application keys and
// layout data. Never reopen a process or persist an HWND, title or document.
namespace spaces {
constexpr int count=9,limit=128;
constexpr UINT saveGroup=70,saveAll=71,open=1000,replace=1010,erase=1020,rename=1030;
constexpr DWORD magic=0x31574c53; // SLW1, little endian Windows x64
enum : DWORD { Pinned=1,Maximized=2,Ambiguous=4 };
struct Row {
    uint64_t app{};
    RECT box{};
    DWORD group{},side{},flags{},reserved{};
};
struct Header {
    DWORD format=magic,size=0,all=0,reserved=0;
    RECT work{};
    wchar_t name[33]{},padding[3]{};
};
static_assert(sizeof(Header)==104&&sizeof(Row)==40);
inline bool reasonable(RECT r){
    return r.left>=-100000&&r.top>=-100000&&r.right<=100000&&r.bottom<=100000&&
           r.right>r.left&&r.bottom>r.top;
}
inline bool eligible(const Item& i){
    return !i.parent&&i.available&&!i.dismissed&&!i.previewOnly&&!i.app.empty()&&i.valid()&&
           (i.parked||!IsIconic(i.hwnd))&&IsWindowVisible(i.hwnd)&&!cloaked(i.hwnd)&&IsWindowEnabled(i.hwnd)&&
           !IsHungAppWindow(i.hwnd)&&Desktop::retain(i);
}
struct Layout {
    Header header;
    vector<Row> rows;
    vector<uint64_t> identities; // live instance hints, intentionally not written
    bool valid()const{
        if(header.format!=magic||header.all>1||header.reserved||header.size==0||
           header.size>limit||header.size!=rows.size()||!reasonable(header.work)||
           !header.name[0]||header.name[32]||rows.front().group!=0)return false;
        for(auto ch:header.name)if(ch&&ch<32)return false;
        for(auto& r:rows)if(r.group>=rows.size()||(!header.all&&r.group)||
            r.side>Right||((r.flags&Pinned)&&!r.side)||r.flags>7||r.reserved||
            !reasonable(r.box))return false;
        return true;
    }
    bool read(const wstring& path){
        HANDLE f=CreateFile(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        if(f==INVALID_HANDLE_VALUE)return false;
        Layout next;
        DWORD got=0;
        LARGE_INTEGER length{};
        auto& h=next.header;
        bool ok=GetFileSizeEx(f,&length)&&ReadFile(f,&h,sizeof h,&got,nullptr)&&got==sizeof h&&
                h.size&&h.size<=limit&&length.QuadPart==LONGLONG(sizeof h+h.size*sizeof(Row));
        if(ok){
            next.rows.resize(h.size);
            DWORD bytes=DWORD(h.size*sizeof(Row));
            ok=ReadFile(f,next.rows.data(),bytes,&got,nullptr)&&got==bytes&&next.valid();
        }
        CloseHandle(f);
        if(ok)*this=std::move(next);
        return ok;
    }
    bool write(const wstring& path)const{
        if(path.empty()||!valid())return false;
        wstring tmp=path+L".tmp";
        HANDLE f=CreateFile(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,0,nullptr);
        if(f==INVALID_HANDLE_VALUE)return false;
        DWORD sent=0,bytes=DWORD(rows.size()*sizeof(Row));
        bool ok=WriteFile(f,&header,sizeof header,&sent,nullptr)&&sent==sizeof header&&
            WriteFile(f,rows.data(),bytes,&sent,nullptr)&&sent==bytes&&FlushFileBuffers(f);
        CloseHandle(f);
        if(ok&&MoveFileEx(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
        DeleteFile(tmp.c_str());return false;
    }
    bool capture(Desktop& d,bool all){
        auto& m=d.model;
        if(!m.active||d.suspended||d.inMove)return false;
        header.work=d.screen.work;header.all=all;
        rows.clear();identities.clear();
        vector<Group> groups{m.active};
        if(all)for(auto id:m.recent())groups.push_back(id);
        DWORD group=0;
        for(auto id:groups){
            size_t before=rows.size();
            for(auto i:m.independent(id)){
                if(!eligible(*i))continue;
                Row r{};r.group=group;r.app=appKey(i->app);r.side=i->side;
                if(i->pinned)r.flags|=Pinned;
                if(!IsRectEmpty(&i->planned)){
                    r.box=Desktop::rebase(i->planned,i->savedWork,header.work);
                    if(i->plannedMax)r.flags|=Maximized;
                }else{
                    auto place=placement(i->hwnd);
                    r.box=d.screen.toScreen(place.rcNormalPosition);
                    if(IsZoomed(i->hwnd)||(IsIconic(i->hwnd)&&i->maximized))r.flags|=Maximized;
                }
                for(auto& other:m.items)if(&other!=i&&other.app==i->app&&!other.parent&&other.available)
                    r.flags|=Ambiguous;
                if(rows.size()>=limit)return false;
                rows.push_back(r);identities.push_back(i->identity);
            }
            if(rows.empty())return false;
            if(rows.size()>before)++group;
        }
        header.size=DWORD(rows.size());
        return !rows.empty();
    }
    // Resolve unique identities first so a duplicate cannot consume another
    // row's exact match. A cancelled picker leaves the entire desktop intact.
    template<class Picker>
    bool resolve(Desktop& d,vector<Item*>& match,Picker pick)const{
        if(!valid())return false;
        match.assign(rows.size(),nullptr);
        auto candidates=d.model.ordered();
        candidates.erase(std::remove_if(candidates.begin(),candidates.end(),[&](Item* i){
            return !eligible(*i)||!d.local(i->hwnd)||coversDisplay(i->hwnd,d.screen);
        }),candidates.end());
        for(size_t n=0;n<rows.size()&&n<identities.size();++n){
            for(auto i:candidates)if(i->identity==identities[n]&&appKey(i->app)==rows[n].app){
                match[n]=i;break;
            }
        }
        for(size_t n=0;n<rows.size();++n)if(!match[n]){
            vector<Item*> choices;
            for(auto i:candidates)if(appKey(i->app)==rows[n].app&&
                std::find(match.begin(),match.end(),i)==match.end())choices.push_back(i);
            if(choices.empty())continue;
            if(choices.size()==1&&!(rows[n].flags&Ambiguous))match[n]=choices.front();
            else if(!pick(n,rows[n],choices,match[n]))return false;
        }
        return true;
    }
    bool stage(Desktop& d,const vector<Item*>& match){
        if(!valid()||match.size()!=rows.size()||d.suspended||d.inMove)return false;
        auto& m=d.model;
        Item* focus=nullptr;
        for(size_t n=0;n<rows.size();++n)if(auto i=match[n]){
            if(!eligible(*i)||!d.local(i->hwnd)||coversDisplay(i->hwnd,d.screen)||
               appKey(i->app)!=rows[n].app)return false;
            if(!focus&&!rows[n].group)focus=i;
        }
        if(!focus)return false;
        vector<Group> groups(rows.size());
        identities.resize(rows.size());
        for(size_t n=rows.size();n-->0;)if(auto i=match[n]){
            auto& r=rows[n];
            auto& g=groups[r.group];
            if(!g)g=++m.counter;
            i->group=g;i->manual=true;i->when=++m.clock;
            i->side=r.side;i->pinned=r.flags&Pinned;
            i->savedWork=header.work;i->planned=r.box;i->plannedMax=r.flags&Maximized;
            identities[n]=i->identity;
        }
        m.focus=focus->hwnd;m.active=focus->group;m.alignFamilies();
        return true;
    }
};

inline INT_PTR CALLBACK nameProc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    if(msg==WM_INITDIALOG){
        SetWindowLongPtr(w,DWLP_USER,lp);
        SendDlgItemMessage(w,102,EM_SETLIMITTEXT,32,0);
        SetDlgItemText(w,102,(wchar_t*)lp);
        SendDlgItemMessage(w,102,EM_SETSEL,0,-1);
        return TRUE;
    }
    if(msg==WM_COMMAND&&LOWORD(wp)==IDOK){
        auto name=(wchar_t*)GetWindowLongPtr(w,DWLP_USER);
        if(!GetDlgItemText(w,102,name,33)||wstring(name).find_first_not_of(L" ")==wstring::npos){
            MessageBeep(MB_ICONWARNING);return TRUE;
        }
        EndDialog(w,IDOK);return TRUE;
    }
    if(msg==WM_COMMAND&&LOWORD(wp)==IDCANCEL){EndDialog(w,IDCANCEL);return TRUE;}
    return FALSE;
}
struct Library {
    std::array<Layout,count> slots;
    std::array<bool,count> keys{};
    wstring folder;
    wstring file(int n)const{
        return folder.empty()?L"":folder+L"workspace-"+std::to_wstring(n+1)+L".slw";
    }
    void load(const wstring& preferences){
        folder=preferences.substr(0,preferences.find_last_of(L"\\/")+1);
        if(!folder.empty())for(int n=0;n<count;n++)slots[n].read(file(n));
    }
    void bind(HWND host,bool enabled){
        for(int n=0;n<count;n++){
            bool want=enabled&&!slots[n].rows.empty();
            if(!want&&keys[n]){UnregisterHotKey(host,open+n);keys[n]=false;}
#ifndef STAGELITE_QA
            if(want&&!keys[n])keys[n]=RegisterHotKey(host,open+n,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,'1'+n);
#endif
        }
    }
    int freeSlot()const{
        for(int n=0;n<count;n++)if(slots[n].rows.empty()&&
            GetFileAttributes(file(n).c_str())==INVALID_FILE_ATTRIBUTES)return n;
        return -1;
    }
    HMENU menu(bool active)const{
        auto m=CreatePopupMenu();
        bool canSave=active&&freeSlot()>=0;
        AppendMenu(m,MF_STRING|(canSave?0:MF_GRAYED),saveGroup,L"保存当前组…");
        AppendMenu(m,MF_STRING|(canSave?0:MF_GRAYED),saveAll,L"保存全部分组…");
        HMENU manage=CreatePopupMenu();
        bool any=false;
        for(int n=0;n<count;n++)if(!slots[n].rows.empty()){
            if(!any)AppendMenu(m,MF_SEPARATOR,0,nullptr);
            any=true;
            wstring name=slots[n].header.name;
            std::replace(name.begin(),name.end(),L'&',L'＆');
            auto label=std::to_wstring(n+1)+L"   "+name;
            auto line=label+L"  ·  "+std::to_wstring(slots[n].rows.size())+L" 个窗口";
            if(keys[n])line+=L"\tCtrl + Alt + "+std::to_wstring(n+1);
            AppendMenu(m,MF_STRING,open+n,line.c_str());
            auto edit=CreatePopupMenu();
            AppendMenu(edit,MF_STRING|(active?0:MF_GRAYED),replace+n,
                       slots[n].header.all?L"用全部分组覆盖…":L"用当前组覆盖…");
            AppendMenu(edit,MF_STRING,rename+n,L"重命名…");
            AppendMenu(edit,MF_STRING,erase+n,L"删除…");
            AppendMenu(manage,MF_POPUP,(UINT_PTR)edit,label.c_str());
        }
        if(any){
            AppendMenu(m,MF_SEPARATOR,0,nullptr);
            AppendMenu(m,MF_POPUP,(UINT_PTR)manage,L"管理工作空间");
        }else DestroyMenu(manage);
        return m;
    }
};
}
