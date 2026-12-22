#pragma once
#include <Arduino.h>
#include <vector>
struct TFT_eSPI{
 uint16_t fb[240*240]={}; long pixels=0,calls=0;
 struct{uint16_t gCount,spaceWidth,maxAscent,ascent,descent,yAdvance;}gFont;
 std::vector<uint16_t> gUnicode; std::vector<uint8_t> gHeight,gWidth,gxAdvance; std::vector<int16_t> gdY; std::vector<int8_t> gdX; std::vector<uint32_t> gBitmap;
 static uint32_t rd(const uint8_t*p){return p[0]<<24|p[1]<<16|p[2]<<8|p[3];}
 void loadFont(const uint8_t*f){unloadFont();int n=rd(f);int yAdv=rd(f+8);gFont={(uint16_t)n,(uint16_t)((rd(f+16)+rd(f+20))*2/7),(uint16_t)rd(f+16),(uint16_t)rd(f+16),(uint16_t)rd(f+20),(uint16_t)(rd(f+16)+rd(f+20))};(void)yAdv;uint32_t o=24+28*n;int md=gFont.descent,ma=gFont.ascent;
  for(int i=0;i<n;i++){const uint8_t*g=f+24+28*i;int u=rd(g),h=rd(g+4),w=rd(g+8),a=rd(g+12),dy=(int)rd(g+16),dx=(int)rd(g+20);gUnicode.push_back(u);gHeight.push_back(h);gWidth.push_back(w);gxAdvance.push_back(a);gdY.push_back(dy);gdX.push_back(dx);gBitmap.push_back(o);o+=w*h;
   if((u>0x20&&u<0xA0&&u!=0x7F)||u>0xA0){if(dy>ma)ma=dy;if(h-dy>md)md=h-dy;}}
  gFont.maxAscent=ma;gFont.yAdvance=ma+md;}
 void unloadFont(){gUnicode.clear();gHeight.clear();gWidth.clear();gxAdvance.clear();gdY.clear();gdX.clear();gBitmap.clear();}
 int fontHeight(){return gFont.yAdvance;}
 int st=0;uint16_t cp=0;
 uint16_t decodeUTF8(uint8_t c){if(st==0){if(c<0x80)return c;if((c&0xE0)==0xC0){cp=c&31;st=1;return 0;}if((c&0xF0)==0xE0){cp=c&15;st=2;return 0;}return c;}cp=cp<<6|(c&63);if(--st)return 0;return cp;}
 bool getUnicodeIndex(uint16_t u,uint16_t*n){for(size_t i=0;i<gUnicode.size();i++)if(gUnicode[i]==u){*n=i;return true;}return false;}
 int textWidth(const char*t){int w=0;while(*t){uint16_t c=decodeUTF8(*t++),n;if(!c)continue;if(c==' '||!getUnicodeIndex(c,&n))w+=gFont.spaceWidth;else w+=gxAdvance[n];}return w;}
 void setSwapBytes(bool){}
 void pushImage(int x,int y,int w,int h,uint16_t*b){if(x<0||y<0||x+w>240||y+h>240)abort();calls++;pixels+=w*h;for(int j=0;j<h;j++)memcpy(fb+(y+j)*240+x,b+j*w,w*2);}
};
