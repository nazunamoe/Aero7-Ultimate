"""Render the mod's actual pixels over a neutral simulated backdrop and native glyphs."""
import subprocess
from pathlib import Path
import tempfile

root = Path(__file__).resolve().parents[1]
src = (root / "aero7-ultimate.wh.cpp").read_text()
renderer = src[src.index("DWORD GlassPixel"):src.index("bool titleGlow")]
code = r"""
#include <cstdio>
#include <vector>
#include <cstdint>
using DWORD=uint32_t;
struct RECT { int left,top,right,bottom; };
""" + renderer + r"""
int main() {
    constexpr int w=534,h=30;
    unsigned char ink[w*h]{};
    if(fread(ink,1,w*h,stdin)!=w*h) return 1;
    std::vector<unsigned char> glow;
    printf("P3\n534 150\n255\n");
    for (int state=0;state<4;++state) {
        auto b=MeasureButtons(w,h,[&](int x,int){
            int i=(w-1-x)/(state==0?31:46);
            return i<(state==0?1:3)?i:-1;
        });
        Compact group{};
        group.Build(b,96,h,w,state==3);
        for(int step=0;step<5;++step) group.keys.Animate(state>=2?0:-1,state==3);
        DWORD pix[w*h]{};
        GlowMask(ink,w,h,4,state?80:53,glow);
        for(int y=0;y<h;++y) for(int x=0;x<w;++x) {
            auto px=GlassPixel(x,y,w,h,80);
            pix[y*w+x]=Light(px,glow[y*w+x],false);
        }

        for(int y=0;y<(state==3?h:h+10);++y) for(int x=0;x<w;++x) {
            if(y>=h){printf("255 255 255 ");continue;}
            DWORD p=pix[y*w+x];
            int bx=x-w+group.width;
            int i=group.keys.At(bx,y);
            if(i>=0){
                RECT box=group.keys.boxes[i];
                p=ClassicPixel(bx-box.left,y,box.right-box.left,box.bottom,i,state!=0,
                    group.zoom,group.keys.heat[i],group.keys.pressed==i);
            }
            for(int k=2;k>=0;--k){
                int base=206+x/24;


                printf("%u ",((p>>(8*k))&255)+base*(255-(p>>24))/255);
            }
        }
    }
}
"""
with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / 'render'
    subprocess.run(['g++','-std=c++17','-x','c++','-','-o',exe],input=code,text=True,check=True)
    mask=subprocess.check_output(['convert','-size','534x30','xc:black','-font','DejaVu-Sans',
        '-pointsize','12','-fill','white','-draw',"text 9,19 'Aero7 Ultimate'",'-depth','8','gray:-'])
    subprocess.run(['convert','ppm:-' , '-font', 'DejaVu-Sans', '-pointsize','12',
                    '-fill','#171717','-draw'," ".join(
                    f"text 9,{19+i*40} 'Aero7 Ultimate'" for i in range(4)),
                    str(root/'docs'/'caption.png')],input=subprocess.check_output([exe],input=mask),check=True)
