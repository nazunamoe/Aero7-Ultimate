"""Run the mod's window callback against fake DWM and Win32 properties on Linux."""
from pathlib import Path
import subprocess
import tempfile

src = (Path(__file__).resolve().parents[1] / "aero7-ultimate.wh.cpp").read_text()
callback = src[src.index("bool useGlass;"):src.index("bool titleGlow")]
mock = r"""
#include <cassert>
#include <map>
#include <vector>
#include <string>
#include <cstdint>
#define CALLBACK
#define TRUE 1
#define WS_CAPTION 1
#define GWL_STYLE 0
#define RDW_INVALIDATE 1
#define RDW_FRAME 2
#define SPI_GETHIGHCONTRAST 0
#define HCF_HIGHCONTRASTON 1
#define RGB(r,g,b) (r | (g<<8) | (b<<16))
#define Wh_Log(...) ((void)0)
#define SUCCEEDED(x) ((x)>=0)
#define FAILED(x) ((x)<0)
using DWORD=uint32_t; using ULONG_PTR=uintptr_t; using LPCWSTR=const wchar_t*;
using HANDLE=void*; using HWND=int; using BOOL=int; using HRESULT=int; using LPARAM=long;
struct RECT {int left,top,right,bottom;};
struct HIGHCONTRASTW {DWORD cbSize,dwFlags;};
bool contrastOn=false, failRead=false;
DWORD failWrite=0, pid=1;
int writes=0;
std::map<std::wstring,HANDLE> props;
std::map<DWORD,DWORD> values{{34,0},{35,12},{36,14},{38,2}};
HANDLE GetPropW(HWND,LPCWSTR k){return props.count(k)?props.at(k):nullptr;}
bool SetPropW(HWND,LPCWSTR k,HANDLE h){props[k]=h;return true;}
void RemovePropW(HWND,LPCWSTR k){props.erase(k);}
DWORD GetLastError(){return 0;}
int DwmGetWindowAttribute(HWND,DWORD id,DWORD* v,int){
    if(failRead)return -1;
    *v=values.at(id);return 0;
}
int DwmSetWindowAttribute(HWND,DWORD id,DWORD* v,int){
    ++writes;if(id==failWrite)return -1;
    values.at(id)=*v;return 0;
}
void GetWindowThreadProcessId(HWND,DWORD* p){*p=pid;}
DWORD GetCurrentProcessId(){return 1;}
bool IsWindowVisible(HWND){return true;}
int GetWindowLongPtrW(HWND,int){return 1;}
bool SystemParametersInfoW(int,int,HIGHCONTRASTW* p,int){p->dwFlags=contrastOn;return true;}
void RedrawWindow(HWND,void*,void*,int){}
"""
checks = r"""
int main(){
    for (int power : {0, 80, 100}) {
        for (int y=0; y<31; ++y) for (int x=0; x<534; ++x) {
            DWORD pixel=GlassPixel(x,y,534,31,power);
            if (!power) assert(pixel==0);
            for (int shift : {0,8,16})
                assert(((pixel>>shift)&255) == (pixel>>24));
        }
    }
    assert(GlassPixel(267,15,534,31,100)==0);
    assert(GlassPixel(0,0,534,31,100)==0);
    assert(GlassPixel(160,10,534,31,80)>GlassPixel(290,10,534,31,80));
    // Bound horizontal channel changes outside the rounded corners.
    for (int scale : {1, 2, 3}) {
        int w=534*scale, h=30*scale;
        for (int y=1; y<h-1; ++y) for (int x=h/4+1; x<w-h/4; ++x) {
            DWORD left=GlassPixel(x-1,y,w,h,100), right=GlassPixel(x,y,w,h,100);
            for (int shift : {0,8,16,24}) {
                int delta=int((left>>shift)&255)-int((right>>shift)&255);
                assert(delta>=-3 && delta<=3);
            }
        }
    }
    for (int side : {0, 1, 7, 11, 14, 16, 32}) {
        int w=534, h=470;
        for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) {
            DWORD p=FramePixel(x,y,w,h,side,30,0);
            if (!side) assert(!p);
            if (x>=side && x<w-side && y>30 && y<h-side)
                assert(!FramePixel(x,y,w,h,side,30,80));
            if ((y==h/2 && (x<side || x>=w-side)) ||
                (x==w/2 && (y>=h-side || (side && y==30)))) assert(p);
            assert(p==FramePixel(w-1-x,y,w,h,side,30,0));
            assert((p&255)==((p>>8)&255) && (p&255)==((p>>16)&255));
            assert((p&255)<=(p>>24));
        }
    }
    for (int y=0;y<24;++y) for (int x=0;x<44;++x) {
        DWORD p=ButtonPixel(x,y,44,24,0);
        assert((p>>24)<255 && (p&255)<=(p>>24));
        assert((p&255)==((p>>8)&255) && (p&255)==((p>>16)&255));
        assert(p==ButtonPixel(43-x,y,44,24,0));
    }
    for (auto p : {FramePixel(3,200,550,478,7,30,80),
                   FramePixel(546,200,550,478,7,30,80),
                   FramePixel(275,474,550,478,7,30,80)}) {
        assert((p>>24)<=37 && (p>>24)>0 && p==(p>>24)*0x01010101u);
    }
    borderOpacity=0;
    assert(!FramePixel(3,200,550,478,7,30,80));
    assert(!FramePixel(546,200,550,478,7,30,80));
    assert(!FramePixel(275,474,550,478,7,30,80));
    borderOpacity=12;
    // Screenshot: 536x472 frame, 1px inset, native red starts at screen x=504.
    for (int scale : {1,2,3}) for (int buttonWidth : {31,46}) {
        int w=534*scale, h=30*scale;
        int left=w-buttonWidth*scale;
        int calls=0;
        auto hit=[&](int x,int y){
            ++calls;
            return x>=left && x<w && y>=0 && y<h;
        };
        auto rect=CloseBounds(w,h,hit);
        assert(rect.left==left && rect.right==w && rect.top==0 && rect.bottom==h);
        assert(calls<40);
    }
    auto inset=CloseBounds(534,30,[](int x,int y){
        return x>=502 && x<532 && y>=2 && y<29;
    });
    assert(inset.left==502 && inset.right==532 && inset.top==2 && inset.bottom==29);
    assert(!CloseBounds(534,30,[](int,int){return false;}).right);
    assert(!CloseBounds(534,30,[](int,int){return true;}).right);
    for (int scale : {1,2,3}) {
        int w=534*scale, h=30*scale;
        auto layout=MeasureButtons(w,h,[&](int x,int y) {
            int index=(w-1-x)/(46*scale);
            return index<3 ? index : -1;
        });
        for (int i=0;i<3;++i) {
            assert(layout.boxes[i].left==w-(i+1)*46*scale);
            assert(layout.At(w-1-i*46*scale,0)==i);
            assert(layout.At(w-1-i*46*scale,h)==-1);
        }
        assert(layout.At(w-139*scale,h/2)==-1);
        for(int i=0;i<5;++i) layout.Animate(0,false);
        assert(layout.heat[0]==100 && layout.heat[1]==0);
        assert(layout.Animate(0,true) && layout.pressed==0);
        auto pixels=new DWORD[w*h]();
        ShadeButtons(pixels,w,h,layout,true);
        for(int i=0;i<w*h;++i) for(int shift:{0,8,16})
            assert(((pixels[i]>>shift)&255)<=(pixels[i]>>24));
        delete[] pixels;
        for(int i=0;i<10;++i) layout.Animate(-1,false);
        assert(!layout.heat[0] && layout.pressed==-1);
    }
    unsigned char ink[90*30]{};
    for(int y=8;y<22;++y) for(int x:{10,11,60,61}) ink[y*90+x]=255;
    std::vector<unsigned char> glow;
    GlowMask(ink,90,30,4,80,glow);
    assert(!glow[15*90+10] && glow[15*90+12]>glow[15*90+17]);
    assert(!glow[15*90+35] && glow[15*90+59]>0);
    GlowMask(ink,90,30,4,0,glow);
    for(auto a:glow) assert(!a);
    for (int dpi : {96,120,144,192}) {
        Buttons native{};
        native.boxes[0]={488,0,534,30};
        Compact group{};
        assert(group.Build(native,dpi,30*dpi/96,534,false));
        assert(group.keys.At(0,0)==0 && group.keys.At(group.width-1,0)==-1);
        assert(group.keys.At(0,group.height)==-1);
        assert(group.keys.boxes[0].right==(47*dpi+48)/96);
        // Measure only the white X, excluding the offset drop shadow.
        int bw=group.keys.boxes[0].right, bh=group.height;
        int left=bw,right=0,top=bh,bottom=0;
        for (int y=0;y<bh;++y) for (int x=0;x<bw;++x) {
            if (ClassicPixel(x,y,bw,bh,0,true,false,0,false)!=0xFFFFFFFFu) continue;
            if (x<left) left=x;
            if (x>right) right=x;
            if (y<top) top=y;
            if (y>bottom) bottom=y;
        }
        assert(left+right==bw-1 && top+bottom==bh-1);
        int diff=(right-left)-(bottom-top);
        assert(diff>=-1 && diff<=1);
        if (dpi==96) assert(right-left==8 && bottom-top==8);
        native.boxes[1]={442,0,488,30};
        native.boxes[2]={396,0,442,30};
        assert(group.Build(native,dpi,30*dpi/96,534,true));
        for(int x=0;x<group.width;++x) for(int y=0;y<group.height;++y) {
            int id=group.keys.At(x,y);
            assert(id>=0 && id<3);
            auto r=group.keys.boxes[id];
            for (int heat : {0,100}) {
                DWORD p=ClassicPixel(x-r.left,y,r.right-r.left,r.bottom,id,true,true,heat,false);
                for(int shift:{0,8,16}) assert(((p>>shift)&255)<=(p>>24));
            }
        }
    }
    auto before=values;
    useGlass=true;
    pid=2;Visit(1,0);pid=1;
    contrastOn=true;Visit(1,0);contrastOn=false;
    assert(!writes);
    Visit(1,0);Visit(1,0);
    assert(writes==2 && values[38]==3 && values[35]==12 && values[36]==14);
    Visit(1,1);assert(values==before && props.empty());
    failWrite=38;Visit(1,0);
    assert(values[35]==caption.target && values[36]==textColor.target);
    Visit(1,1);assert(values==before && props.empty());
    useGlass=false;failWrite=36;Visit(1,0);
    assert(values[35]==12 && values[38]==2);
    Visit(1,1);assert(values==before && props.empty());
    failWrite=0;Visit(1,0);values[35]=42;Visit(1,1);
    assert(values[35]==42 && props.empty());
    useGlass=true;failRead=true;Visit(1,0);Visit(1,1);
    assert(values[38]==0 && values[34]==systemColor && props.empty());
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "check"
    subprocess.run(["g++", "-std=c++17", "-x", "c++", "-", "-o", exe],
                   input=mock + callback + checks, text=True, check=True)
    subprocess.run([exe], check=True)
print("Window callback tests passed")
