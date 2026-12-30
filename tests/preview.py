"""Render the mod's actual pixels over a neutral simulated backdrop and native glyphs."""
import subprocess
from pathlib import Path
import tempfile

root = Path(__file__).resolve().parents[1]
src = (root / "aero7-ultimate.wh.cpp").read_text()
renderer = src[src.index("DWORD GlassPixel"):src.index("bool titleGlow")]
code = r"""
#include <cstdio>
#include <cstdint>
using DWORD=uint32_t;
struct RECT { int left,top,right,bottom; };
""" + renderer + r"""
int main() {
    constexpr int w=534,h=30;
    printf("P3\n534 150\n255\n");
    for (int state=0;state<4;++state) {
        auto b=MeasureButtons(w,h,[&](int x,int){
            int i=(w-1-x)/(state==0?31:46);
            return i<(state==0?1:3)?i:-1;
        });
        for(int step=0;step<5;++step) b.Animate(state>=2?0:-1,state==3);
        DWORD pix[w*h]{};
        for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
            auto px=GlassPixel(x,y,w,h,80);
            pix[y*w+x]=Light(px,Halo(x,y,9,112,30,state?100:65),false);
        }
        ShadeButtons(pix,w,h,b,state!=0);
        for(int y=0;y<(state==3?h:h+10);++y) for(int x=0;x<w;++x) {
            if(y>=h){printf("255 255 255 ");continue;}
            DWORD p=pix[y*w+x];
            int i=b.At(x,y);
            bool glyph=false;
            if(i>=0){
                auto box=b.boxes[i];
                int dx=x-(box.left+box.right)/2,dy=y-14;
                if(i==0)glyph=dx>=-5 && dx<=5 && (dx==dy || dx==-dy);
                if(i==1)glyph=dx>=-5 && dx<=5 && dy>=-5 && dy<=5 &&
                    (dx==-5 || dx==5 || dy==-5 || dy==5);
                if(i==2)glyph=dy==0 && dx>=-5 && dx<=5;
            }
            for(int k=2;k>=0;--k){
                int base=206+x/24;
                if(i==0 && state>=2)base=(k==2?(state==2?225:174):22);
                if(glyph)base=(i==0 && state>=2)?255:12;
                printf("%u ",((p>>(8*k))&255)+base*(255-(p>>24))/255);
            }
        }
    }
}
"""
with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / 'render'
    subprocess.run(['g++','-std=c++17','-x','c++','-','-o',exe],input=code,text=True,check=True)
    subprocess.run(['convert','ppm:-', '-font', 'DejaVu-Sans', '-pointsize','12',
                    '-fill','#171717','-draw'," ".join(
                    f"text 9,{19+i*40} 'Aero7 Ultimate'" for i in range(4)),
                    str(root/'docs'/'caption.png')],input=subprocess.check_output([exe]),check=True)
