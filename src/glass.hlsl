// All geometry is expressed in 96-dpi panel coordinates. Only the cropped
// pixels under the panel (plus a small blur guard band) enter these passes.
cbuffer Scene : register(b0) {
    float4 pixel;     // panel pixel size, physical px per dip, guard band
    float4 crop;      // valid source bounds, in texels
    float4 state;     // theme, general page, selected tab position, low power
    float4 light;     // spring-filtered pointer, presence, click pressure
    float4 button;    // interactive lens center and half extents
    float4 hover;     // lens presence
    float4 pop;       // floating menu x,y,w,h
    float4 reveal;    // menu progress, anchor x,y, selection y
    float4 slide;     // moving tab stretch, theme selector position
    float4 switches;  // enabled, recent windows, automatic fit, desktop
    float4 extra;     // animation, glass, pinch, autostart
    float4 choice;    // side, angle, depth direction, grouping
};
Texture2D image:register(t0);
Texture2D soft:register(t1);
Texture2D day:register(t2);
Texture2D night:register(t3);
Texture2D menu:register(t4);
SamplerState linearClamp:register(s0);

struct VertexOut { float4 pos:SV_POSITION; float2 uv:TEXCOORD; };
VertexOut vertex(uint id:SV_VertexID){
    VertexOut o;
    o.uv=float2((id<<1)&2,id&2);
    o.pos=float4(o.uv*float2(2,-2)+float2(-1,1),0,1);
    return o;
}
float2 extent(){return pixel.xy+2*pixel.w;}
float2 safeUV(float2 xy){return clamp(xy,crop.xy+.5,crop.zw-.5)/extent();}
float4 reduce(VertexOut input):SV_TARGET{
    float2 p=input.uv*extent();
    float2 d=float2(1,1);
    return .25*(image.SampleLevel(linearClamp,safeUV(p-d),0)+image.SampleLevel(linearClamp,safeUV(p+d),0)
          +image.SampleLevel(linearClamp,safeUV(p+float2(-1,1)),0)+image.SampleLevel(linearClamp,safeUV(p+float2(1,-1)),0));
}
float4 blur(float2 uv,float2 dir){
    // Bilinear pairs, separable, about 16 dip support.
    float4 v=image.SampleLevel(linearClamp,uv,0)*.227027;
    float2 a=dir*1.384615,b=dir*3.230769;
    v+=(image.SampleLevel(linearClamp,uv+a,0)+image.SampleLevel(linearClamp,uv-a,0))*.316216;
    v+=(image.SampleLevel(linearClamp,uv+b,0)+image.SampleLevel(linearClamp,uv-b,0))*.070270;
    return v;
}
float4 horizontal(VertexOut i):SV_TARGET{return blur(i.uv,float2(4.7*pixel.z/extent().x,0));}
float4 vertical(VertexOut i):SV_TARGET{return blur(i.uv,float2(0,4.7*pixel.z/extent().y));}
// Compare current and previous background in GPU memory. Only an occlusion
// predicate crosses back to the CPU, never a desktop pixel.
float4 changed(VertexOut i):SV_TARGET{
    // Each fragment covers one 4x4 block. Account for even single-pixel
    // edits without downloading a bitmap. Out-of-bounds loads are zero.
    int2 origin=int2(i.pos.xy)*4;
    float3 delta=0;
    [unroll] for(int y=0;y<4;y++)[unroll] for(int x=0;x<4;x++){
        int3 loc=int3(origin+int2(x,y),0);
        delta=max(delta,abs(image.Load(loc).rgb-soft.Load(loc).rgb));
    }
    clip(max(delta.r,max(delta.g,delta.b))-.003);
    return 0;
}
float lens(float2 p,float2 center,float2 halfSize,float radius){
    float2 q=abs(p-center)-halfSize+radius;
    float2 z=max(q,0);z*=z;
    return sqrt(sqrt(dot(z,z)))+min(max(q.x,q.y),0)-radius;
}
float capsule(float2 p,float2 center,float2 halfSize){
    float2 q=abs(p-center);
    q.x=max(q.x-halfSize.x+halfSize.y,0);
    return length(q)-halfSize.y;
}
float join(float a,float b,float k){
    float h=saturate(.5+.5*(b-a)/k);
    return lerp(b,a,h)-k*h*(1-h);
}
float3 clearGlass(float2 p,float2 normal,float edge,float strength,float dark){
    float2 px=p*pixel.z+pixel.w;
    float2 bend=normal*(strength*pixel.z*edge);
    float2 uv=safeUV(px-bend);
    float3 base=soft.SampleLevel(linearClamp,uv,0).rgb;
    float3 sharp=image.SampleLevel(linearClamp,uv,0).rgb;
    [branch] if(edge>.025&&state.w<.5){
        float2 split=normal*(.52*pixel.z*edge);
        sharp.r=image.SampleLevel(linearClamp,safeUV(px-bend+split),0).r;
        sharp.b=image.SampleLevel(linearClamp,safeUV(px-bend-split),0).b;
    }
    base=lerp(base,sharp,.025+edge*.62);
    float luma=dot(base,float3(.2126,.7152,.0722));
    base=saturate(lerp(luma.xxx,base,1.42));
    // A 16% color wash plus a luminance-dependent exposure curve. Dark
    // wallpaper needs more fill in light mode, bright wallpaper less.
    float3 tint=lerp(float3(.96,.98,1),float3(.058,.075,.105),dark);
    float3 c=lerp(base,tint,.16);
    float fill=lerp(.65*(1-smoothstep(.08,.98,luma)),.67*smoothstep(.02,.95,luma),dark);
    c=lerp(c,tint,fill*(1-.7*edge));
    return lerp(c,dot(c,float3(.2126,.7152,.0722)).xxx,dark*.27);
}
float3 bevel(float3 c,float2 p,float dist,float2 n,float depth,float weight,float dark){
    float2 v=light.xy-p;
    float pointer=light.z*exp2(-dot(v,v)/7000);
    float facing=dot(n,float2(-.56,-.8285));
    float3 N=normalize(float3(n*depth*.94,1-.65*depth));
    float3 H=normalize(float3(v*.014,1.22)+float3(-.48,-.68,.8));
    float shine=pow(saturate(dot(N,H)),27)*pointer;
    float fresnel=.035+.965*pow(1-saturate(N.z),4);
    float rim=1-smoothstep(.18,1.32,abs(dist+.56));
    float spec=rim*(.20+.42*saturate(facing)+pointer*.32)+depth*(.105*fresnel+.085*saturate(facing))+.29*shine;
    c*=1-weight*(depth*.16+rim*.13)*saturate(-facing);
    c*=1-weight*.052*exp2(-abs(dist+3.3)*.58);
    return lerp(c,float3(.99,1,1),saturate(spec*weight*(1-dark*.19)));
}
float3 toggle(float3 c,float2 p,float2 center,float progress,float scale,float dark){
    float2 local=(p-center)/scale;
    float border=capsule(local,0,float2(18,10.5));
    float aa=.60/pixel.z;
    float t=saturate(progress);
    float3 off=lerp(c,lerp(.22,.85,dark).xxx,.34);
    float3 track=lerp(off,float3(.018,.458,.954),t);
    track+=.07*saturate(-local.y/11)*exp2(-abs(border+1)*1.1);
    c=lerp(c,track,1-smoothstep(-aa,aa,border));
    float2 z=local-float2(15*(t-.5),0);
    float cap=capsule(z,0,float2(8.65+8*t*(1-t),8.65));
    c*=1-.19*exp2(-abs(cap-1.2)*.9)*saturate(z.y*.21);
    float3 knob=lerp(float3(.96,.975,1),float3(1,1,1),saturate(-z.y*.15+.42));
    return lerp(c,knob,1-smoothstep(-aa,aa,cap));
}
float4 glass(VertexOut input):SV_TARGET{
    float2 p=input.pos.xy/pixel.z;
    float2 size=pixel.xy/pixel.z;
    float dark=state.x;
    float outer=lens(p,size*.5,size*.5,28);
    float sectionA=lens(p,float2(180,284+39*state.y),float2(162,66+39*state.y),21);
    float sectionB=lens(p,float2(180,494+18*state.y),float2(162,132-62*state.y),21);
    float d=min(sectionA,sectionB);
    float tab=capsule(p,float2(100.5+159*state.z,86),float2(79.5+slide.x,14));
    float selectPill;
    if(state.y>.5){
        selectPill=capsule(p,float2(176.16+60.33*slide.y,606),float2(30.16,12.5));
    }else{
        selectPill=capsule(p,float2(176.16+60.33*choice.x,240),float2(30.16,12.5));
        selectPill=min(selectPill,capsule(p,float2(176.16+60.33*choice.y,284),float2(30.16,12.5)));
        selectPill=min(selectPill,capsule(p,float2(191.25+90.5*choice.z,328),float2(45.25,12.5)));
        selectPill=min(selectPill,capsule(p,float2(241.5+57*choice.w,472),float2(28.5,12)));
    }
    float2 center=button.xy+float2(0,light.w*.85);
    float2 halfSize=button.zw*(1+.037*hover.x-.068*light.w);
    float touch=lens(p,center,max(halfSize,1),min(14,max(1,halfSize.y)))+(1-hover.x)*20;
    float pills=min(tab,selectPill);
    float pool=join(pills,touch,9);
    float dist=outer;
    float weight=1;
    float radius=14;
    if(abs(d)<abs(dist)){dist=d;weight=.54;radius=7;}
    if(abs(pool)<abs(dist)){dist=pool;weight=.66;radius=6;}
    float2 grad=float2(ddx(dist),ddy(dist))*pixel.z;
    float2 normal=grad*rsqrt(max(.001,dot(grad,grad)));
    float edge=pow(saturate(1-smoothstep(0,radius,-dist)),1.65)*smoothstep(-.4,.8,-dist);
    float3 c=clearGlass(p,normal,edge*weight,7.9,dark);
    float3 wash=lerp(float3(.99,.997,1),float3(.04,.055,.085),dark);
    float body=1-smoothstep(-.65,.55,d);
    c=lerp(c,wash,body*(.17+dark*.09));
    c*=1-.077*exp2(-abs(d-2)*.39)*(1-body);
    float3 bubble=lerp(float3(1,1,1),float3(.42,.49,.59),dark);
    c=lerp(c,bubble,(1-smoothstep(-.42,.42,pills))*lerp(.84,.64,dark));
    float2 toLight=p-light.xy;
    float local=light.z*exp2(-dot(toLight,toLight)/12000);
    c+=local*.036;
    c=lerp(c,float3(.92,.97,1),hover.x*(1-smoothstep(-.6,.65,touch))*(.12+.065*local));
    c=bevel(c,p,dist,normal,edge,weight,dark);
    float inflate=hover.x*.035-light.w*.065;
    float2 q=p-(p-center)*inflate*saturate(1-touch/3)-float2(0,light.w*.8)*saturate(1-touch/3);
    float2 uv=q/size;
    // Keep type and glyphs legible as contrast passes through middle gray.
    float4 lightInk=day.SampleLevel(linearClamp,uv,0),darkInk=night.SampleLevel(linearClamp,uv,0);
    float luminance=dot(c,float3(.2126,.7152,.0722));
    float contrast=1-smoothstep(.405,.52,luminance);
    float adaptive=smoothstep(.19,.47,abs(lightInk.g-darkInk.g));
    float4 content=lerp(lightInk,darkInk,lerp(dark,contrast,adaptive));
    c=c*(1-content.a)+content.rgb;
    [branch] if(q.x>264){
        if(q.y<56)c=toggle(c,q,float2(319.25,35.4),switches.x,1.18,dark);
        if(state.y>.5){
            if(q.y>228&&q.y<414){
                int k=clamp(int((q.y-218)/70),0,2);
                c=toggle(c,q,float2(310,252.5+70*k),extra[k+1],1,dark);
            }
        }else if(q.y>364&&q.y<580){
            int k=clamp(int((q.y-362)/44),0,4);
            if(k!=2)c=toggle(c,q,float2(310,384+44*k),k==0?switches.y:k==1?switches.z:k==3?switches.w:extra.x,1,dark);
        }
    }
    float progress=saturate(reveal.x);
    float2 mCenter=lerp(reveal.yz,pop.xy+pop.zw*.5,progress);
    float2 halfMenu=lerp(float2(28,12),pop.zw*.5,progress);
    float md=lens(p,mCenter,halfMenu,min(19,halfMenu.y));
    float2 mg=float2(ddx(md),ddy(md));
    float2 mn=mg*rsqrt(max(.00001,dot(mg,mg)));
    [branch] if(progress>0){
        c*=1-.145*progress*exp2(-abs(md-3)*.14);
        if(md<1){
            float rim=1-smoothstep(0,9,abs(md));
            float3 lensColor=clearGlass(p,mn,rim,5.5,dark);
            lensColor=bevel(lerp(lensColor,wash,.49),p,md,mn,rim,.86,dark);
            float2 mu=(p-mCenter)/(halfMenu*2)+.5;
            if(progress>.999)mu=(input.pos.xy-round(pop.xy*pixel.z))/round(pop.zw*pixel.z);
            float4 text=menu.SampleLevel(linearClamp,mu,0);
            float3 result=lensColor*(1-text.a)+text.rgb;
            c=lerp(c,result,smoothstep(0,.32,progress)*(1-smoothstep(-.65,.55,md)));
        }
    }
    return float4(saturate(c),1);
}
