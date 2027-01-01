#pragma once
#include "base.h"

using Group=unsigned long long;
using Icon=std::shared_ptr<HICON__>;
inline uint64_t appKey(const wstring& app){
    // Non-secret matching key. The full process path stays in memory.
    uint64_t k=14695981039346656037ULL;
    for(auto c:app)k=(k^c)*1099511628211ULL;
    return k;
}
enum class Rule { Default, Together, Separate, KeepVisible, Ignore };
struct AppRules {
    wstring path;
    Rule read(const wstring& app)const{
        if(path.empty())return Rule::Default;
        auto key=std::to_wstring(appKey(app));
        auto n=GetPrivateProfileInt(L"AppRules",key.c_str(),0,path.c_str());
        return n<=UINT(Rule::Ignore)?Rule(n):Rule::Default;
    }
    bool save(const wstring& app,Rule rule)const{
        auto key=std::to_wstring(appKey(app));
        auto value=std::to_wstring(int(rule));
        return !path.empty()&&WritePrivateProfileString(L"AppRules",key.c_str(),
            rule==Rule::Default?nullptr:value.c_str(),path.c_str());
    }
};
struct Item {
    HWND hwnd{};
    HWND parent{}; // nearest managed owner in the same process
    DWORD pid{};
    uint64_t identity=0; // valid only during this process, never serialized
    wstring app,title;
    Icon icon;
    Group group=0;
    uint64_t when=0;
    WINDOWPLACEMENT original{};
    RECT last{};
    // Background groups adopt saved geometry only when actually shown.
    RECT planned{},savedWork{};
    bool plannedMax=false;
    Rule rule=Rule::Default;
    bool available=true;  // belongs to the current virtual desktop
    bool manual=false;    // user explicitly assigned a group
    bool optedIn=false;   // explicit approval of this HWND only
    bool previewOnly=false; // no automatic window operations across integrity levels
    bool dismissed=false; // still tracked for restore, omitted only from the shelf
    bool parked=false;    // minimized by us, never inferred from IsIconic alone
    bool fitted=false;
    bool changed=false;
    bool maximized=false;
    bool autoMax=false;
    Sides side=0;
    bool pinned=false;
    bool valid() const {return IsWindow(hwnd) && pidOf(hwnd)==pid;}
};
struct Model {
    vector<Item> items;
    Group active=0,counter=0;
    uint64_t clock=0;
    HWND focus=nullptr;
    Item* get(HWND w){
        for(auto& i:items)if(i.hwnd==w)return &i;
        return nullptr;
    }
    Item* family(Item* i){
        for(size_t n=0;i&&i->parent&&n<items.size();++n){
            auto owner=get(i->parent);
            if(!owner||owner->previewOnly||i->previewOnly||owner->pid!=i->pid||
               !owner->available||!i->available)break;
            i=owner;
        }
        return i;
    }
    void alignFamilies(){
        for(auto& i:items){
            auto head=family(&i);
            if(head==&i)continue;
            i.group=head->group;i.manual=head->manual;i.side=head->side;
            i.pinned=head->pinned;i.dismissed=head->dismissed;
        }
        if(auto i=family(get(focus))){active=i->group;focus=i->hwnd;}
    }
    vector<Item*> independent(Group key){
        auto v=group(key);
        v.erase(std::remove_if(v.begin(),v.end(),[&](Item* i){return family(i)!=i;}),v.end());
        return v;
    }
    vector<Item*> ordered(){
        vector<Item*> v;
        for(auto& i:items)if(i.available&&!i.dismissed)v.push_back(&i);
        std::stable_sort(v.begin(),v.end(),[](Item* a,Item* b){return a->when>b->when;});
        return v;
    }
    vector<Item*> group(Group key){
        auto v=ordered();
        v.erase(std::remove_if(v.begin(),v.end(),[key](Item* i){return i->group!=key;}),v.end());
        return v;
    }
    vector<Group> recent(){
        vector<Group> v;
        for(auto i:ordered())if(i->group!=active&&std::find(v.begin(),v.end(),i->group)==v.end())
            v.push_back(i->group);
        return v;
    }
    Group newGroup(const Item& add,bool together){
        if(add.rule==Rule::Together)together=true;
        if(add.rule==Rule::Separate)together=false;
        if(together && !add.app.empty()&&!add.previewOnly)
            for(auto& i:items)
                if(&i!=&add&&i.available&&i.group&&!i.parent&&!i.manual&&!i.previewOnly&&
                    i.rule!=Rule::Separate&&i.app==add.app)return i.group;
        return ++counter;
    }
    void add(Item i,bool together){
        static uint64_t serial=0;
        i.identity=++serial;
        i.group=newGroup(i,together);
        for(auto& member:items)if(member.group==i.group){
            i.side=member.side;i.pinned=member.pinned;break;
        }
        i.when=++clock;items.push_back(std::move(i));
        if(items.back().parent)alignFamilies();
    }
    void assign(Group id,Sides side,bool pin=false){
        for(auto& i:items)if(i.group==id){i.side=side;i.pinned=pin;}
    }
    // Grouping can combine unrelated apps. Dismiss the front app on this
    // card only. All HWNDs stay tracked, so a rescan cannot recreate the card.
    bool dismiss(HWND lead){
        auto target=get(lead);
        if(!target||!target->available||target->dismissed||target->group==active)return false;
        auto members=independent(target->group);
        if(members.empty()||members.front()!=target)return false;
        for(auto i:members)if(i==target||(!target->app.empty()&&i->app==target->app))
            i->dismissed=true;
        alignFamilies();
        return true;
    }
    void returnApp(Item& target){
        auto head=family(&target);
        for(auto& i:items)if(i.available&&i.group==target.group&&
            (family(&i)==head||(!head->app.empty()&&family(&i)->app==head->app)))i.dismissed=false;
    }
    void select(Item* i){
        // When a window is taken off a shelf, the outgoing group takes the
        // vacant slot. Pinned groups always retain their own edge.
        auto prior=get(focus);
        if(i&&prior&&i->group!=active&&i->side&&!prior->pinned)assign(active,i->side);
        active=i?i->group:0;focus=i?i->hwnd:nullptr;
        if(i)i->when=++clock;
    }
    using Lists=std::array<vector<Group>,2>;
    Lists partition(Sides sides){
        Lists lists;
        auto keys=recent();
        if(sides!=Both){
            lists[sideIndex(sides)]=std::move(keys);return lists;
        }
        int load[2]{};
        vector<Item*> leaders;
        for(auto id:keys){
            auto item=group(id).front();
            leaders.push_back(item);
            if(item->side)++load[sideIndex(item->side)];
        }
        for(auto item:leaders)if(!item->side){
            Sides slot=load[0]<=load[1]?Left:Right;
            assign(item->group,slot);++load[sideIndex(slot)];
        }
        // Only move an unpinned group when a close/open leaves an imbalance.
        for(auto it=leaders.rbegin();it!=leaders.rend()&&std::abs(load[0]-load[1])>1;++it){
            auto item=*it;
            Sides heavy=load[0]>load[1]?Left:Right;
            if(item->side!=heavy||item->pinned)continue;
            assign(item->group,otherSide(heavy));
            --load[sideIndex(heavy)];++load[sideIndex(item->side)];
        }
        for(auto item:leaders)lists[sideIndex(item->side)].push_back(item->group);
        return lists;
    }
    void regroup(bool together){
        // Automatic grouping never destroys a manually constructed work set.
        for(auto& i:items)if(i.available&&!i.manual)i.group=0;
        for(auto& i:items)if(i.available&&!i.manual&&family(&i)==&i)i.group=newGroup(i,together);
        alignFamilies();
        for(auto i:ordered()){
            auto list=group(i->group);
            if(list.empty()||list.front()!=i)continue;
            auto pin=std::find_if(list.begin(),list.end(),[](Item* v){return v->pinned;});
            auto lead=pin==list.end()?i:*pin;
            assign(i->group,lead->side,lead->pinned);
        }
        if(auto i=get(focus))active=i->group;
    }
    void merge(Group from,Group to){
        if(!from||!to||from==to)return;
        for(auto& i:items)if(i.previewOnly&&(i.group==from||i.group==to))return;
        auto keep=group(to);if(keep.empty())return;
        auto side=keep.front()->side;bool pinned=keep.front()->pinned;
        for(auto& i:items)if(i.available&&(i.group==from||i.group==to)){
            i.manual=true;i.group=to;i.side=side;i.pinned=pinned;
        }
        if(active==from)active=to;
    }
    bool detach(Item* i){
        if(!i||independent(i->group).size()<2)return false;
        i=family(i);
        bool moveFocus=family(get(focus))==i;
        Group old=i->group;
        i->manual=true;i->group=++counter;i->when=++clock;i->pinned=false;i->side=0;
        alignFamilies();
        if(moveFocus){
            auto members=independent(old);
            select(members.empty()?nullptr:members.front());
        }
        return true;
    }
    void split(Group id){
        for(auto i:independent(id)){i->group=++counter;i->manual=true;}
        alignFamilies();
        if(auto i=get(focus))active=i->group;
    }
};

inline RECT centered(RECT src,RECT area,bool maximized,bool resize,int offset=0){
    int w=width(src), h=height(src);
    if(maximized&&resize){ w=width(area);h=height(area); }
    if(resize){ w=min(w,width(area));h=min(h,height(area)); }
    int x=area.left+max(0,(width(area)-w)/2+offset);
    int y=area.top+max(0,(height(area)-h)/2+offset);
    return rect(min(x,int(area.right)-w),max(int(area.top),min(y,int(area.bottom)-h)),w,h);
}
inline RECT nearDrop(RECT s,RECT area,POINT p){
    int w=width(s),h=height(s);
    int x=clamp(int(p.x)-w/2,int(area.left),max(int(area.left),int(area.right)-w));
    int y=clamp(int(p.y)-h/2,int(area.top),max(int(area.top),int(area.bottom)-h));
    return rect(x,y,w,h);
}
