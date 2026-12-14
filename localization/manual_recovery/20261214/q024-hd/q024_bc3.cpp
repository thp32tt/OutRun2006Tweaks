// Q024 source-pinned local BC3 proof. Reads only the binary stream emitted
// by verify.py's input gate; no font drawing or whole-atlas resampling.
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>
using namespace std;
using U = uint8_t;
struct Pixel { U r,g,b,a; };
static_assert(sizeof(Pixel)==4);
struct Box { int l,t,r,b; };
static_assert(sizeof(Box)==16);
static constexpr int W=4096,L=1024,N=384;
static inline void require(bool ok){ if(!ok) throw runtime_error("Q024 invariant failed"); }
static void read_bytes(void* ptr, size_t n){ require(bool(cin.read((char*)ptr,n))); }
static int sq(int v){return v*v;}
static int dist(Pixel a,Pixel b){return sq(int(a.r)-b.r)+sq(int(a.g)-b.g)+sq(int(a.b)-b.b);}
static int rgb565(Pixel p){
    return ((int(p.r)*31+127)/255<<11)|((int(p.g)*63+127)/255<<5)|((int(p.b)*31+127)/255);
}
static Pixel color(int c){
    int r=c>>11,g=(c>>5)&63,b=c&31;
    return {U(r*8+(r>>2)),U(g*4+(g>>4)),U(b*8+(b>>2)),255};
}
static Pixel blend(Pixel a,Pixel b){
    return {U((2*a.r+b.r)/3),U((2*a.g+b.g)/3),U((2*a.b+b.b)/3),255};
}
static void le(U* out,uint64_t v,int n){for(int i=0;i<n;++i)out[i]=U(v>>(8*i));}
static void encode(U* out, const Pixel* block){
    int lo=255,hi=0;
    for(int i=0;i<16;++i){lo=min(lo,int(block[i].a));hi=max(hi,int(block[i].a));}
    require(hi>0);
    out[0]=U(hi);out[1]=U(lo);
    uint64_t bits=0;
    if(hi>lo){
        int pal[8]={hi,lo};
        for(int j=2;j<8;++j)pal[j]=((8-j)*hi+(j-1)*lo)/7;
        for(int i=0;i<16;++i){
            int best=0;
            for(int j=1;j<8;++j)
                if(abs(int(block[i].a)-pal[j])<abs(int(block[i].a)-pal[best])) best=j;
            bits|=uint64_t(best)<<(3*i);
        }
    }
    le(out+2,bits,6);
    // Endpoints from the cell's native material samples. Only score pixels
    // visible in this block; never carry original English into the palette.
    int c0=0,c1=0,maxd=-1;
    for(int i=0;i<16;++i) if(block[i].a)
        for(int j=i;j<16;++j) if(block[j].a){
            int score=dist(block[i],block[j]);
            if(score>maxd){maxd=score;c0=rgb565(block[i]);c1=rgb565(block[j]);}
        }
    if(c0<c1)swap(c0,c1);
    if(c0==c1){if(c0<65535)++c0;else --c1;}
    Pixel p[4]={color(c0),color(c1),blend(color(c0),color(c1)),blend(color(c1),color(c0))};
    uint32_t idx=0;
    for(int i=0;i<16;++i){
        int best=0;
        if(block[i].a)
            for(int j=1;j<4;++j)if(dist(p[j],block[i])<dist(p[best],block[i]))best=j;
        idx|=uint32_t(best)<<(2*i);
    }
    le(out+8,c0,2);le(out+10,c1,2);le(out+12,idx,4);
}
struct Samples {
    vector<U> a[3];
    void add(Pixel p){a[0].push_back(p.r);a[1].push_back(p.g);a[2].push_back(p.b);}
    size_t size() const{return a[0].size();}
    Pixel median(){
        require(size()>0);U q[3]{};
        for(int c=0;c<3;++c){
            auto& v=a[c];auto it=v.begin()+v.size()/2;nth_element(v.begin(),it,v.end());q[c]=*it;
        }
        return {q[0],q[1],q[2],255};
    }
};
struct Layer {
    static constexpr int Bands=16;
    Pixel dark{},rim{},face[Bands]{};
    explicit Layer(const vector<Pixel>& src,Box box,Box cell){
        Samples line,light,field,rows[Bands];
        for(int y=cell.t;y<cell.b;++y)
        for(int x=cell.l;x<cell.r;++x){
            Pixel p=src[y*W+x]; if(p.a<224)continue;
            if(p.b<96)line.add(p);
            if(p.r>185 && p.g>214)light.add(p);
            if(p.r<170 && p.b>236 && p.g>92){
                field.add(p);
                rows[clamp((y-box.t)*Bands/(box.b-box.t),0,Bands-1)].add(p);
            }
        }
        require(line.size()>150 && light.size()>150 && field.size()>1000);
        dark=line.median();rim=light.median();Pixel global=field.median();
        for(int i=0;i<Bands;++i)face[i]=rows[i].size()>=45?rows[i].median():global;
    }
    Pixel at(Pixel key,double fy) const{
        // B209 is a registration guide for stroke, rim and face only.
        // No source RGB from the old DXT3 painting is copied into the DDS.
        double k=clamp(fy*Bands-0.5,0.,Bands-1.);
        int i=int(k),j=min(i+1,Bands-1);double f=k-i;
        double darkw=key.a==0?1.:clamp((207.-key.b)/122.,0.,1.);
        double rimw=(1-darkw)*clamp((key.r-157.)/51.,0.,1.);
        double facew=1-darkw-rimw;
        auto channel=[&](U Pixel::*m){
            return U(clamp(lround(double(dark.*m)*darkw+double(rim.*m)*rimw+
                     ((1-f)*(face[i].*m)+f*(face[j].*m))*facew),0L,255L));
        };
        return {channel(&Pixel::r),channel(&Pixel::g),channel(&Pixel::b),255};
    }
};
int main(int argc,char** argv){
    require(argc==3);
    vector<U> dds(128+W*W),mask(L*L);
    vector<Pixel> src(W*W),keys(L*L);
    read_bytes(dds.data(),dds.size());
    require(memcmp(dds.data(),"DDS ",4)==0 && memcmp(dds.data()+84,"DXT5",4)==0);
    vector<U> clean=dds;
    read_bytes(src.data(),src.size()*4);
    read_bytes(keys.data(),keys.size()*4);read_bytes(mask.data(),mask.size());
    for(int n=0;n<26;++n){
        Box cell{},glyph{};read_bytes(&cell,sizeof(cell));read_bytes(&glyph,sizeof(glyph));
        require(cell.l>=0 && cell.t>=0 && cell.r<=W && cell.b<=W && cell.l%4==0 &&
                cell.t%4==0 && cell.r-cell.l==N && cell.b-cell.t==N);
        require(glyph.l*4>=cell.l && glyph.r*4<=cell.r && glyph.t*4>=cell.t &&
                glyph.b*4<=cell.b && glyph.l<glyph.r && glyph.t<glyph.b);
        Box b{cell.r,cell.b,cell.l,cell.t};
        for(int y=cell.t;y<cell.b;++y)for(int x=cell.l;x<cell.r;++x)
            if(src[y*W+x].a){b.l=min(b.l,x);b.r=max(b.r,x+1);b.t=min(b.t,y);b.b=max(b.b,y+1);}
        require(b.l<b.r && b.t<b.b);
        Layer palette(src,b,cell);
        double cx=2.*(glyph.l+glyph.r),cy=2.*(glyph.t+glyph.b);
        double gw=glyph.r-glyph.l,gh=glyph.b-glyph.t;
        // Strict contain: one uniform scale, fixed center, two-pixel margin.
        double scale=min({4.,2*(cx-b.l-2)/gw,2*(b.r-2-cx)/gw,
                          2*(cy-b.t-2)/gh,2*(b.b-2-cy)/gh});
        require(scale>=3.75 && scale<=4.);
        cerr<<char('A'+n)<<" scale="<<scale<<" bbox="<<b.l<<","<<b.t<<","<<b.r<<","<<b.b<<"\n";
        // Reconstruct continuous contours from the registered shape, not from
        // the old block-compressed colour or a resized sheet. Separate coverage
        // fields keep the blue face and bright keyline distinct at native scale.
        struct Field {double ink{},rim{},blue{};};
        vector<Field> field(L*96);
        const int top=cell.t/4;
        for(int y=glyph.t;y<glyph.b;++y)for(int x=glyph.l;x<glyph.r;++x){
            if(!mask[y*L+x]) continue;
            auto& v=field[(y-top)*L+x];
            Pixel q=keys[y*L+x];
            v.ink=1.;
            v.rim=q.a==0?0.:clamp((q.b-100.)/107.,0.,1.);
            v.blue=v.rim*clamp((209.-q.r)/52.,0.,1.);
        }
        auto ease=[](double low,double high,double x){
            double t=clamp((x-low)/(high-low),0.,1.);
            return t*t*(3.-2.*t);
        };
        // Precompute a compact separable Gaussian for fractional positions.
        constexpr int bins=256;
        constexpr int radius=4;
        array<array<double,2*radius+1>,bins> table{};
        for(int i=0;i<bins;++i){
            double total=0;
            for(int k=-radius;k<=radius;++k){
                double d=(k-double(i)/bins)/1.24;
                table[i][k+radius]=exp(-0.5*d*d);
                total+=table[i][k+radius];
            }
            for(double& q:table[i])q/=total;
        }
        auto sample=[&](int x,int y)->Pixel{
            if(x<b.l+2 || x>=b.r-2 || y<b.t+2 || y>=b.b-2)return {};
            double px=(x+.5-cx)/scale+glyph.l+.5*gw;
            double py=(y+.5-cy)/scale+glyph.t+.5*gh;
            if(px<glyph.l || px>=glyph.r || py<glyph.t || py>=glyph.b)return {};
            double sx=px-.5,sy=py-.5;
            int i=int(floor(sx)),j=int(floor(sy));
            const auto& wx=table[clamp(int((sx-i)*bins),0,bins-1)];
            const auto& wy=table[clamp(int((sy-j)*bins),0,bins-1)];
            Field f{};
            for(int yy=max(j-radius,glyph.t); yy<=min(j+radius,glyph.b-1);++yy){
                for(int xx=max(i-radius,glyph.l);xx<=min(i+radius,glyph.r-1);++xx){
                    double w=wy[yy-j+radius]*wx[xx-i+radius];
                    const auto& v=field[(yy-top)*L+xx];
                    f.ink+=w*v.ink; f.rim+=w*v.rim; f.blue+=w*v.blue;
                }
            }
            if(f.ink<.27)return {};
            double opacity=.14*ease(.27,.54,f.ink)+.86*ease(.46,.59,f.ink);
            double r=ease(.52,.68,f.rim);
            double blue=ease(.14,.94,f.blue);
            Pixel face=palette.at({0,110,255,255},(py-glyph.t)/gh);
            auto component=[&](U Pixel::*m){
                double v=(1-r)*(palette.dark.*m)+r*((1-blue)*(palette.rim.*m)+blue*(face.*m));
                return U(clamp(lround(v),0L,255L));
            };
            return {component(&Pixel::r),component(&Pixel::g),component(&Pixel::b),U(lround(255.*opacity))};
        };
        for(int y=cell.t;y<cell.b;y+=4)for(int x=cell.l;x<cell.r;x+=4){
            Pixel block[16]{};bool had=false,has=false;
            for(int dy=0;dy<4;++dy)for(int dx=0;dx<4;++dx){
                had|=src[(y+dy)*W+x+dx].a!=0;
                Pixel p=sample(x+dx,y+dy);
                block[(3-dy)*4+dx]=p;
                has|=p.a!=0;
            }
            if(!had && !has)continue;
            if(had)memset(clean.data()+128+((W-y-4)/4*(W/4)+x/4)*16,0,8);
            U* dst=dds.data()+128+((W-y-4)/4*(W/4)+x/4)*16;
            if(has)encode(dst,block);
            else memset(dst,0,8); // blank alpha only; preserve the original colour block
        }
    }
    require(cin.peek()==EOF);
    ofstream plate(argv[2],ios::binary);require(bool(plate.write((char*)clean.data(),clean.size())));
    ofstream result(argv[1],ios::binary);require(bool(result.write((char*)dds.data(),dds.size())));
}

