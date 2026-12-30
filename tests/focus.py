"""Exercise the actual target selection and overlay placement without a desktop."""
from pathlib import Path
import subprocess
import tempfile

src = (Path(__file__).resolve().parents[1] / "aero7-ultimate.wh.cpp").read_text()
logic = src[src.index("bool CanDecorate"):src.index("DWORD WINAPI Watch")]
mock = r"""
#include <cassert>
#include <cstdint>
using HWND=int;
using BOOL=int;
using DWORD=unsigned;
using UINT=unsigned;
using ULONG_PTR=uintptr_t;
using LPARAM=intptr_t;
struct POINT {int x,y;};
struct RECT {int left,top,right,bottom;};
#define CALLBACK
#define Wh_Log(...) ((void)0)
#define SUCCEEDED(x) ((x)>=0)
#define FAILED(x) ((x)<0)
#define CreateWindowExW(...) 3
enum {FALSE=0,TRUE=1,GWL_EXSTYLE,WS_EX_TOPMOST,DWMWA_CLOAKED,
      DWMWA_EXTENDED_FRAME_BOUNDS,WS_EX_LAYERED,GW_HWNDPREV};
enum {HWND_TOP=0,SWP_NOACTIVATE=1,SWP_SHOWWINDOW=2,SWP_NOSIZE=4,SWP_NOZORDER=8};
int borderWidth=7,intensity=80,above=2,paints=0,placements=0;
bool minimized=false,hidden=false,cloaked=false;
int GetWindowThreadProcessId(HWND w,DWORD* p){*p=w;return 1;}
int GetCurrentProcessId(){return 1;}
bool IsWindowVisible(HWND w){return w!=1 || !hidden;}
bool IsIconic(HWND){return minimized;}
int GetPropW(HWND,const wchar_t*){return 1;}
int GetWindowLongPtrW(HWND,int){return 0;}
int DwmGetWindowAttribute(HWND,int id,void* data,int){
    if(id==DWMWA_CLOAKED) *static_cast<DWORD*>(data)=cloaked;
    else *static_cast<RECT*>(data)={10,10,546,482};
    return 0;
}
bool ClientToScreen(HWND,POINT* p){p->y=41;return true;}
bool IsZoomed(HWND){return false;}
int GetDpiForWindow(HWND){return 96;}
int MulDiv(int x,int a,int b){return x*a/b;}
bool PaintGlass(HWND,HWND,POINT,int,int,int,int){++paints;return true;}
HWND GetWindow(HWND w,int){assert(w==1);return above;}
bool SetWindowPos(HWND w,HWND after,int,int,int,int,UINT flags){
    assert(w==3 && after==above && (flags&SWP_NOACTIVATE));
    ++placements;above=w;return true;
}
"""
checks = r"""
int main(){
    Reflection fx;
    auto data=reinterpret_cast<LPARAM>(&fx.target);
    assert(FindDialog(2,data) && !fx.target);
    assert(!FindDialog(1,data) && fx.target==1);
    assert(fx.Update() && placements==1); // another app above winver
    assert(fx.Update() && placements==1);
    above=0; assert(fx.Update()); // brought to front
    above=2; assert(fx.Update() && placements==3 && paints==1);
    minimized=true; assert(!fx.Update()); minimized=false;
    hidden=true; assert(!fx.Update()); hidden=false;
    cloaked=true; assert(!fx.Update()); cloaked=false;
    assert(fx.Update());
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "focus"
    subprocess.run(["g++", "-std=c++17", "-x", "c++", "-", "-o", exe],
                   input=mock + logic + checks, text=True, check=True)
    subprocess.run([exe], check=True)
print("Background discovery and stacking tests passed")
