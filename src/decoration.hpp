#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
namespace editorai::decoration {
struct Piece { int id, channel, order; float x,y,rotation,sx,sy; };
struct Spec { float x=0,y=300,width=180,height=150,radius=90; int body=2,trim=10,detail=3; };
inline bool valid(Spec const& s) {
    return std::isfinite(s.x)&&std::isfinite(s.y)&&std::isfinite(s.width)&&
        std::isfinite(s.height)&&std::isfinite(s.radius)&&s.width>=30&&s.width<=600&&
        s.height>=30&&s.height<=600&&s.radius>=20&&s.radius<=300;
}
// Explicit authoring primitives, never automatic density padding. Every piece
// is non-interactive when emitted by EAS. Dimensions use the GD 30-unit grid.
inline std::vector<Piece> panel(Spec const& s) {
    if(!valid(s)) return {};
    std::vector<Piece> out;
    int columns=std::clamp(int(std::ceil(s.width/30)),1,20);
    int rows=std::clamp(int(std::ceil(s.height/30)),1,20);
    float cw=s.width/columns,ch=s.height/rows;
    for(int y=0;y<rows;++y) for(int x=0;x<columns;++x)
        out.push_back({211,s.body,0,s.x-s.width/2+(x+.5f)*cw,s.y-s.height/2+(y+.5f)*ch,0,cw/30,ch/30});
    // Filled 30-unit squares supply measurable trim thickness. The thin-line
    // sprite is approximately one unit tall and did not produce readable rails.
    // Top/bottom rails and short inset seams, rather than a second full tile grid.
    for(int x=0;x<columns;++x) for(int side:{-1,1})
        out.push_back({211,s.trim,2,s.x-s.width/2+(x+.5f)*cw,s.y+side*(s.height/2-3),0,cw/30,.12f});
    for(int side:{-1,1}) for(int y=0;y<rows;++y)
        out.push_back({211,s.detail,1,s.x+side*(s.width/2-3),s.y-s.height/2+(y+.5f)*ch,90,ch/30,.12f});
    for(int side:{-1,1})
        out.push_back({1764,s.trim,3,s.x+side*(s.width/2-12),s.y+s.height/2-12,0,.35f,.35f});
    // Inset rails, service seams and routed circuit details give the
    // explicit architecture primitive a readable face rather than a blank
    // rectangle. These are sized details, not automatic level padding.
    if(s.width>=90 && s.height>=90) {
        float inset=15.f;
        float innerW=s.width-2*inset,innerH=s.height-2*inset;
        int horizontal=std::max(1,int(std::ceil(innerW/270)));
        int vertical=std::max(1,int(std::ceil(innerH/270)));
        for(int side:{-1,1}) {
            for(int part=0;part<horizontal;++part)
                out.push_back({211,s.detail,1,s.x-innerW/2+(part+.5f)*innerW/horizontal,
                    s.y+side*(s.height/2-inset),0,innerW/horizontal/30,.12f});
            for(int part=0;part<vertical;++part)
                out.push_back({211,s.detail,1,s.x+side*(s.width/2-inset),
                    s.y-innerH/2+(part+.5f)*innerH/vertical,90,innerH/vertical/30,.12f});
        }
        int bays=std::clamp(int(s.width/90),1,6);
        float bayW=(s.width-48)/bays;
        for(int bay=0;bay<bays;++bay) {
            float cx=s.x-s.width/2+24+(bay+.5f)*bayW;
            float cy=s.y+s.height*.13f;
            // Each bay has a recessed-looking geometric frame, a short
            // vent stack and small status lights; leave the lower face quiet.
            float bw=std::max(20.f,bayW-12),bh=std::max(24.f,s.height*.35f);
            for(int side:{-1,1}) {
                out.push_back({211,s.detail,2,cx,cy+side*bh/2,0,bw/30,.14f});
                out.push_back({211,s.detail,2,cx+side*bw/2,cy,90,bh/30,.14f});
            }
            for(int line=0;line<3;++line)
                out.push_back({211,s.trim,3,cx,cy-6+line*6.f,0,bw*.6f/30,.1f});
            out.push_back({211,s.trim,3,cx-bw*.35f,s.y-s.height*.29f,0,.18f,.18f});
            out.push_back({211,s.detail,2,cx,s.y-s.height*.29f,0,bw*.45f/30,.1f});
        }
    }
    return out;
}
inline std::vector<Piece> ring(Spec const& s) {
    if(!valid(s)) return {};
    std::vector<Piece> out;
    constexpr float pi=3.14159265358979323846f;
    for(int i=0;i<32;++i) {
        float angle=2*pi*(i+.5f)/32;
        // GD's positive rotation is clockwise, world Y grows upward.
        out.push_back({211,s.trim,2,s.x+s.radius*std::cos(angle),s.y+s.radius*std::sin(angle),
            std::remainder(-angle*180/pi-90,360.f),2*s.radius*std::tan(pi/32)/30,.2f});
    }
    for(int i=0;i<4;++i) {
        float angle=i*pi/2;
        out.push_back({1764,s.detail,3,s.x+s.radius*std::cos(angle),s.y+s.radius*std::sin(angle),0,.6f,.6f});
    }
    // Layer a segmented inner rim and eight radial connectors around an
    // offset hub so the ring reads as machinery instead of an empty circle.
    for(int i=0;i<24;++i) {
        if(i%6==5)continue; // purposeful breaks in the inner rim
        float angle=2*pi*(i+.5f)/24,r=s.radius*.78f;
        out.push_back({211,s.detail,1,s.x+r*std::cos(angle),s.y+r*std::sin(angle),
            std::remainder(-angle*180/pi-90,360.f),std::max(.1f,2*r*std::tan(pi/24)/30),.14f});
    }
    for(int i=0;i<8;++i) {
        float angle=2*pi*i/8,r=s.radius*.88f;
        out.push_back({211,s.trim,2,s.x+r*std::cos(angle),s.y+r*std::sin(angle),
            -angle*180/pi,std::max(.1f,s.radius*.24f/30),.16f});
    }
    out.push_back({1764,s.detail,3,s.x,s.y,0,1.5f,1.5f});
    out.push_back({211,s.trim,3,s.x,s.y,0,std::max(.1f,s.radius*.6f/30),.16f});
    out.push_back({211,s.trim,3,s.x,s.y,90,std::max(.1f,s.radius*.6f/30),.16f});
    return out;
}
}
