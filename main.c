/* USB Media Player - PS3  |  SDL2 + SDL2_image + SDL2_ttf + ffmpeg  |  UNTESTED first draft */
#include <SDL.h>
#include <SDL_image.h>
#include <SDL_ttf.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef HAVE_FFMPEG
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#endif
#include <ctype.h>
#include <strings.h>
#include <math.h>
#include <time.h>

#define W 1280
#define H 720
#define MAXF 4000
/* SDL_PSL1GHT joystick button indices (verify on your build with the debug overlay) */
enum { B_SEL=0,B_L3,B_R3,B_START,B_UP,B_RIGHT,B_DOWN,B_LEFT,B_L2,B_R2,B_L1,B_R1,B_TRI,B_CIR,B_CRO,B_SQU };

typedef struct { char path[512], name[256]; long long size; time_t mtime; int type; SDL_Texture*thumb; } File; /* type 1 img 2 vid 0 other 3 dir */
static File files[MAXF]; static int nf=0;
static SDL_Window*win; static SDL_Renderer*ren; static TTF_Font*fb,*fs;
static int sortmode=0, lang=0; /* 0 name 1 date 2 size */
static const char*SORTN[]={"Name","Date","Size"};
static const char*SEC[]={"Photos","Videos","All Files","Settings"};
static const char*SECAR[]={"Photos","Videos","Files","Settings"};

static void text(TTF_Font*f,const char*s,int x,int y,SDL_Color c,int center){
  if(!s||!*s)return; SDL_Surface*sf=TTF_RenderUTF8_Blended(f,s,c); if(!sf)return;
  SDL_Texture*t=SDL_CreateTextureFromSurface(ren,sf); SDL_Rect r={center?x-sf->w/2:x,y,sf->w,sf->h};
  SDL_RenderCopy(ren,t,NULL,&r); SDL_DestroyTexture(t); SDL_FreeSurface(sf);}
static const char*lower_ext(const char*n){const char*d=strrchr(n,'.');return d?d+1:"";}
static int ftype(const char*n){char e[8]={0};strncpy(e,lower_ext(n),7);for(char*p=e;*p;p++)*p=tolower(*p);
  const char*im[]={"jpg","jpeg","png","bmp","gif",0},*vi[]={"mp4","mkv","avi","mov","m4v","wmv","ts","flv","webm","mpg","mpeg",0};
  for(int i=0;im[i];i++)if(!strcmp(e,im[i]))return 1; for(int i=0;vi[i];i++)if(!strcmp(e,vi[i]))return 2; return 0;}

/* ---------- USB ---------- */
static int usbs[8],nusb=0;
static void detect_usb(void){nusb=0;char p[32];for(int i=0;i<8;i++){snprintf(p,32,"/dev_usb%03d",i);DIR*d=opendir(p);if(d){usbs[nusb++]=i;closedir(d);}}}
static void scan(const char*dir,int filt,int depth){
  DIR*d=opendir(dir); if(!d)return; struct dirent*e;
  while((e=readdir(d))&&nf<MAXF){ if(e->d_name[0]=='.')continue; File*f=&files[nf]; memset(f,0,sizeof *f);
    snprintf(f->path,512,"%s/%s",dir,e->d_name); strncpy(f->name,e->d_name,255); struct stat st; if(stat(f->path,&st))continue;
    if(S_ISDIR(st.st_mode)){ if(depth<5)scan(f->path,filt,depth+1); continue; }
    f->type=ftype(f->name); if(filt&&f->type!=filt)continue; f->size=st.st_size; f->mtime=st.st_mtime; nf++; }
  closedir(d);}
static int cmp(const void*a,const void*b){const File*x=a,*y=b;
  if(sortmode==1)return (y->mtime>x->mtime)-(y->mtime<x->mtime); if(sortmode==2)return (y->size>x->size)-(y->size<x->size);
  return strcasecmp(x->name,y->name);}
static void load_all(int filt){for(int i=0;i<nf;i++)if(files[i].thumb)SDL_DestroyTexture(files[i].thumb);
  nf=0; detect_usb(); char p[32]; for(int i=0;i<nusb;i++){snprintf(p,32,"/dev_usb%03d",usbs[i]);scan(p,filt,0);} qsort(files,nf,sizeof(File),cmp);}
static void fmtsize(long long s,char*o){if(s>1<<30)sprintf(o,"%.2f GB",s/1073741824.0);else if(s>1<<20)sprintf(o,"%.1f MB",s/1048576.0);else sprintf(o,"%lld KB",s/1024);}

/* ---------- input ---------- */
static int btn=-1;
static int poll(void){SDL_Event e;btn=-1;while(SDL_PollEvent(&e)){if(e.type==SDL_QUIT)return 0;
  if(e.type==SDL_JOYBUTTONDOWN)btn=e.jbutton.button;
  if(e.type==SDL_KEYDOWN){switch(e.key.keysym.sym){case SDLK_UP:btn=B_UP;break;case SDLK_DOWN:btn=B_DOWN;break;case SDLK_LEFT:btn=B_LEFT;break;case SDLK_RIGHT:btn=B_RIGHT;break;case SDLK_RETURN:btn=B_CRO;break;case SDLK_ESCAPE:btn=B_CIR;break;}}}
  return 1;}

/* ---------- background ---------- */
static void bg(Uint32 t){for(int y=0;y<H;y+=6){int v=18+(int)(14*sin((y*0.01)+t*0.0008));SDL_SetRenderDrawColor(ren,6,v/2+8,v+22,255);SDL_Rect r={0,y,W,6};SDL_RenderFillRect(ren,&r);}
  for(int i=0;i<6;i++){int x=(int)((t/20+i*260)%(W+200))-100;int y=300+(int)(80*sin(t*0.0006+i));SDL_SetRenderDrawColor(ren,60,120,200,30);SDL_Rect r={x,y,160,3};SDL_RenderFillRect(ren,&r);}}
static void thumb(File*f){ if(f->thumb||f->type!=1)return; SDL_Surface*s=IMG_Load(f->path); if(!s)return;
  SDL_Surface*sm=SDL_CreateRGBSurface(0,200,112,32,0xFF,0xFF00,0xFF0000,0xFF000000); SDL_BlitScaled(s,NULL,sm,NULL);
  f->thumb=SDL_CreateTextureFromSurface(ren,sm); SDL_FreeSurface(s); SDL_FreeSurface(sm);}

/* ---------- image viewer ---------- */
static void view_image(int *idx,int filt_n){
  float zoom=1; int px=0,py=0; SDL_Texture*tx=NULL; int tw=0,th=0,cur=-1;
  for(;;){ if(!poll())return; if(cur!=*idx){ if(tx)SDL_DestroyTexture(tx); SDL_Surface*s=IMG_Load(files[*idx].path);
      tx=s?SDL_CreateTextureFromSurface(ren,s):NULL; if(s){tw=s->w;th=s->h;SDL_FreeSurface(s);} cur=*idx;zoom=1;px=py=0;}
    if(btn==B_CIR)break; if(btn==B_RIGHT&&*idx<nf-1)(*idx)++; if(btn==B_LEFT&&*idx>0)(*idx)--;
    if(btn==B_R1)zoom*=1.25f; if(btn==B_L1){zoom/=1.25f;if(zoom<0.2f)zoom=0.2f;}
    if(btn==B_UP)py+=60; if(btn==B_DOWN)py-=60; if(btn==B_R2)px-=60; if(btn==B_L2)px+=60; if(btn==B_CRO){zoom=1;px=py=0;}
    SDL_SetRenderDrawColor(ren,0,0,0,255);SDL_RenderClear(ren);
    if(tx){float fit=(float)W/tw<(float)H/th?(float)W/tw:(float)H/th;int dw=tw*fit*zoom,dh=th*fit*zoom;SDL_Rect r={(W-dw)/2+px,(H-dh)/2+py,dw,dh};SDL_RenderCopy(ren,tx,NULL,&r);}
    char b[300];snprintf(b,300,"%d/%d  %s",*idx+1,nf,files[*idx].name);SDL_Color c={255,255,255,255};text(fs,b,20,H-36,c,0);
    text(fs,"L/R: prev/next   L1/R1: zoom   X: reset   O: back",W/2,10,c,1);
    SDL_RenderPresent(ren);SDL_Delay(16);} if(tx)SDL_DestroyTexture(tx);}

/* ---------- video player ---------- */
static void fmt_time(double s,char*o){int t=(int)s;sprintf(o,"%02d:%02d:%02d",t/3600,(t/60)%60,t%60);}
#ifdef HAVE_FFMPEG
static void play_video(const char*path,const char*name){
  AVFormatContext*fc=NULL; if(avformat_open_input(&fc,path,NULL,NULL)<0)return; avformat_find_stream_info(fc,NULL);
  int vs=-1,as=-1; for(unsigned i=0;i<fc->nb_streams;i++){int t=fc->streams[i]->codecpar->codec_type;if(t==AVMEDIA_TYPE_VIDEO&&vs<0)vs=i;if(t==AVMEDIA_TYPE_AUDIO&&as<0)as=i;}
  if(vs<0){avformat_close_input(&fc);return;}
  AVCodecContext*vc=avcodec_alloc_context3(avcodec_find_decoder(fc->streams[vs]->codecpar->codec_id));
  avcodec_parameters_to_context(vc,fc->streams[vs]->codecpar); vc->thread_count=2; if(avcodec_open2(vc,NULL,NULL)<0)goto out;
  AVCodecContext*ac=NULL; SwrContext*swr=NULL; SDL_AudioDeviceID adev=0;
  if(as>=0){const AVCodec*ad=avcodec_find_decoder(fc->streams[as]->codecpar->codec_id);if(ad){ac=avcodec_alloc_context3(ad);avcodec_parameters_to_context(ac,fc->streams[as]->codecpar);
    if(avcodec_open2(ac,NULL,NULL)==0){SDL_AudioSpec w={0},g;w.freq=48000;w.format=AUDIO_S16SYS;w.channels=2;w.samples=2048;adev=SDL_OpenAudioDevice(NULL,0,&w,&g,0);
      swr=swr_alloc();av_opt_set_int(swr,"in_channel_layout",ac->channel_layout?ac->channel_layout:AV_CH_LAYOUT_STEREO,0);av_opt_set_int(swr,"in_sample_rate",ac->sample_rate,0);
      av_opt_set_sample_fmt(swr,"in_sample_fmt",ac->sample_fmt,0);av_opt_set_int(swr,"out_channel_layout",AV_CH_LAYOUT_STEREO,0);av_opt_set_int(swr,"out_sample_rate",48000,0);
      av_opt_set_sample_fmt(swr,"out_sample_fmt",AV_SAMPLE_FMT_S16,0);swr_init(swr);if(adev)SDL_PauseAudioDevice(adev,0);}}}
  int vw=vc->width,vh=vc->height; SDL_Texture*tex=SDL_CreateTexture(ren,SDL_PIXELFORMAT_IYUV,SDL_TEXTUREACCESS_STREAMING,vw,vh);
  AVFrame*fr=av_frame_alloc(),*af=av_frame_alloc(); AVPacket*pk=av_packet_alloc();
  double dur=fc->duration>0?fc->duration/(double)AV_TIME_BASE:0, cur=0, tb=av_q2d(fc->streams[vs]->time_base);
  int paused=0,ui=1; Uint32 uit=SDL_GetTicks(),base=SDL_GetTicks(); double base_pts=0; int have=0;
  for(;;){ if(!poll())break; if(btn==B_CIR)break;
    if(btn==B_CRO){paused=!paused;if(adev)SDL_PauseAudioDevice(adev,paused);base=SDL_GetTicks();base_pts=cur;}
    if(btn==B_RIGHT||btn==B_LEFT){double t=cur+(btn==B_RIGHT?10:-10);if(t<0)t=0;av_seek_frame(fc,-1,(int64_t)(t*AV_TIME_BASE),AVSEEK_FLAG_BACKWARD);
      avcodec_flush_buffers(vc);if(ac)avcodec_flush_buffers(ac);if(adev)SDL_ClearQueuedAudio(adev);cur=t;base=SDL_GetTicks();base_pts=t;have=0;}
    if(btn!=-1){ui=1;uit=SDL_GetTicks();} if(SDL_GetTicks()-uit>3000)ui=0;
    if(!paused){ int got=0; while(!got){ if(av_read_frame(fc,pk)<0){paused=1;break;}
        if(pk->stream_index==vs){avcodec_send_packet(vc,pk); if(avcodec_receive_frame(vc,fr)==0){got=1;
            cur=fr->best_effort_timestamp*tb; if(!have){base=SDL_GetTicks();base_pts=cur;have=1;}
            SDL_UpdateYUVTexture(tex,NULL,fr->data[0],fr->linesize[0],fr->data[1],fr->linesize[1],fr->data[2],fr->linesize[2]);}}
        else if(pk->stream_index==as&&ac&&adev){avcodec_send_packet(ac,pk);while(avcodec_receive_frame(ac,af)==0){
            int n=af->nb_samples*2+4096;uint8_t*buf=malloc(n*4);uint8_t*o[1]={buf};int c=swr_convert(swr,o,n,(const uint8_t**)af->extended_data,af->nb_samples);
            if(c>0)SDL_QueueAudio(adev,buf,c*4);free(buf);}}
        av_packet_unref(pk);}
      if(got){double wait=(cur-base_pts)*1000.0-(SDL_GetTicks()-base); if(wait>0&&wait<500)SDL_Delay((Uint32)wait);} }
    SDL_SetRenderDrawColor(ren,0,0,0,255);SDL_RenderClear(ren);
    if(tex){float s=(float)W/vw<(float)H/vh?(float)W/vw:(float)H/vh;int dw=vw*s,dh=vh*s;SDL_Rect r={(W-dw)/2,(H-dh)/2,dw,dh};SDL_RenderCopy(ren,tex,NULL,&r);}
    if(ui){SDL_SetRenderDrawBlendMode(ren,SDL_BLENDMODE_BLEND);SDL_SetRenderDrawColor(ren,0,0,0,170);SDL_Rect bar={0,H-110,W,110};SDL_RenderFillRect(ren,&bar);
      SDL_Color c={255,255,255,255};text(fs,name,24,H-100,c,0);char a[16],b[16],l[64];fmt_time(cur,a);fmt_time(dur,b);snprintf(l,64,"%s / %s  %s",a,b,paused?"[Paused]":"");text(fs,l,24,H-64,c,0);
      SDL_SetRenderDrawColor(ren,90,90,90,255);SDL_Rect pb={24,H-20,W-48,6};SDL_RenderFillRect(ren,&pb);SDL_SetRenderDrawColor(ren,60,160,255,255);pb.w=dur>0?(int)((W-48)*(cur/dur)):0;SDL_RenderFillRect(ren,&pb);
      text(fs,"X: pause   L/R: -/+10s   O: back",W-24-420,H-64,c,0);}
    SDL_RenderPresent(ren);}
  if(adev)SDL_CloseAudioDevice(adev); if(tex)SDL_DestroyTexture(tex); av_frame_free(&fr);av_frame_free(&af);av_packet_free(&pk);
  if(swr)swr_free(&swr); if(ac)avcodec_free_context(&ac);
out: avcodec_free_context(&vc); avformat_close_input(&fc);}
#else
static void play_video(const char*path,const char*name){
  (void)path; Uint32 t0=SDL_GetTicks();
  while(SDL_GetTicks()-t0<2500){ if(!poll())return; if(btn==B_CIR)return;
    SDL_SetRenderDrawColor(ren,0,0,0,255);SDL_RenderClear(ren);SDL_Color c={255,220,120,255};
    text(fb,"Video playback is not included in this build",W/2,H/2-40,c,1);text(fs,name,W/2,H/2+10,c,1);
    SDL_RenderPresent(ren);SDL_Delay(16);} }
#endif

/* ---------- list / gallery screen ---------- */
static void browser(int filt,const char*title){
  load_all(filt); int sel=0,top=0,grid=(filt==1); int cols=5,rows=3;
  for(;;){ if(!poll())return; if(btn==B_CIR)return;
    if(btn==B_SQU){sortmode=(sortmode+1)%3;load_all(filt);sel=top=0;}
    if(btn==B_TRI){load_all(filt);sel=top=0;}
    if(btn==B_R1){char c=toupper(files[sel].name[0]);for(int i=sel+1;i<nf;i++)if(toupper(files[i].name[0])!=c){sel=i;break;}}
    if(btn==B_L1){char c=toupper(files[sel].name[0]);for(int i=sel-1;i>=0;i--)if(toupper(files[i].name[0])!=c){sel=i;break;}}
    int step=grid?cols:1; if(btn==B_DOWN&&sel+step<nf)sel+=step; if(btn==B_UP&&sel-step>=0)sel-=step;
    if(grid){if(btn==B_RIGHT&&sel<nf-1)sel++;if(btn==B_LEFT&&sel>0)sel--;}
    if(btn==B_CRO&&nf){ if(files[sel].type==1)view_image(&sel,nf); else if(files[sel].type==2)play_video(files[sel].path,files[sel].name); }
    bg(SDL_GetTicks()); SDL_Color w={235,235,235,255},g={120,170,230,255},y={255,220,120,255};
    text(fb,title,40,24,w,0); char info[128];snprintf(info,128,"Sort: %s   |   %d files   |   USB: %d",SORTN[sortmode],nf,nusb);text(fs,info,40,70,g,0);
    if(!nusb){text(fb,"No USB drive detected - plug one in and press Triangle",W/2,H/2-20,y,1);}
    else if(!nf)text(fb,"No matching files",W/2,H/2-20,y,1);
    if(grid){int per=cols*rows; if(sel<top)top=(sel/cols)*cols; if(sel>=top+per)top=(sel/cols-rows+1)*cols;
      for(int i=0;i<per&&top+i<nf;i++){File*f=&files[top+i];thumb(f);int cx=40+(i%cols)*240,cy=120+(i/cols)*190;SDL_Rect r={cx,cy,200,112};
        if(f->thumb)SDL_RenderCopy(ren,f->thumb,NULL,&r);else{SDL_SetRenderDrawColor(ren,40,50,70,255);SDL_RenderFillRect(ren,&r);}
        if(top+i==sel){SDL_SetRenderDrawColor(ren,80,170,255,255);SDL_Rect o={cx-4,cy-4,208,120};SDL_RenderDrawRect(ren,&o);}
        char n[24];snprintf(n,24,"%.22s",f->name);text(fs,n,cx,cy+116,w,0);}
    } else { int per=14; if(sel<top)top=sel; if(sel>=top+per)top=sel-per+1;
      for(int i=0;i<per&&top+i<nf;i++){File*f=&files[top+i];int y0=110+i*38; if(top+i==sel){SDL_SetRenderDrawColor(ren,40,100,180,160);SDL_SetRenderDrawBlendMode(ren,SDL_BLENDMODE_BLEND);SDL_Rect r={30,y0-4,W-60,36};SDL_RenderFillRect(ren,&r);}
        char sz[24];fmtsize(f->size,sz);const char*tag=f->type==1?"[IMG]":f->type==2?"[VID]":"     ";char n[200];snprintf(n,200,"%s %s",tag,f->name);text(fs,n,44,y0,w,0);text(fs,sz,W-190,y0,g,0);}}
    text(fs,"X: open   O: back   []: sort   /\\: refresh   L1/R1: jump letter",W/2,H-34,g,1);
    SDL_RenderPresent(ren);SDL_Delay(16);}}

/* ---------- XMB home ---------- */
static void draw_icon(int k,int cx,int cy,int big,SDL_Color c){ int s=big?96:64; SDL_SetRenderDrawColor(ren,c.r,c.g,c.b,255);
  SDL_Rect r={cx-s/2,cy-s/2,s,s}; SDL_RenderDrawRect(ren,&r);
  if(k==0){SDL_Rect m={cx-s/4,cy-s/6,s/2,s/3};SDL_RenderDrawRect(ren,&m);}              /* photo */
  if(k==1){for(int i=0;i<s/3;i++)SDL_RenderDrawLine(ren,cx-s/8+i/2,cy-s/6+i,cx+s/8+i/2,cy);} /* play */
  if(k==2){SDL_Rect m={cx-s/3,cy-s/4,s*2/3,s/2};SDL_RenderDrawRect(ren,&m);}            /* folder */
  if(k==3){SDL_RenderDrawLine(ren,cx-s/3,cy,cx+s/3,cy);SDL_RenderDrawLine(ren,cx,cy-s/3,cx,cy+s/3);} }
static void settings(void){for(;;){if(!poll())return;if(btn==B_CIR)return;if(btn==B_CRO)sortmode=(sortmode+1)%3;if(btn==B_SQU)lang=!lang;
  bg(SDL_GetTicks());SDL_Color w={235,235,235,255};text(fb,"Settings",40,24,w,0);char b[96];snprintf(b,96,"Default sort: %s   (X to change)",SORTN[sortmode]);text(fb,b,60,150,w,0);
  snprintf(b,96,"Language: %s   ([] to change - Arabic UI needs shaping support, see README)",lang?"Arabic":"English");text(fs,b,60,220,w,0);
  text(fs,"USB Media Player - PS3  v0.1",60,300,w,0);SDL_RenderPresent(ren);SDL_Delay(16);}}

int main(int argc,char**argv){
  SDL_Init(SDL_INIT_VIDEO|SDL_INIT_JOYSTICK|SDL_INIT_AUDIO); IMG_Init(IMG_INIT_JPG|IMG_INIT_PNG); TTF_Init();
  win=SDL_CreateWindow("USBMP",0,0,W,H,0); ren=SDL_CreateRenderer(win,-1,SDL_RENDERER_ACCELERATED);
  for(int i=0;i<SDL_NumJoysticks();i++)SDL_JoystickOpen(i);
  const char*fp[]={"/dev_flash/data/font/SCE-PS3-SR-R-LATIN2.TTF","/dev_flash/data/font/SCE-PS3-RD-R-LATIN.TTF",NULL};
  for(int i=0;fp[i]&&!fb;i++){fb=TTF_OpenFont(fp[i],30);fs=TTF_OpenFont(fp[i],22);} if(!fb){return 1;}
#ifdef HAVE_FFMPEG
  av_register_all();
#endif
  int sel=0;
  for(;;){ if(!poll())break; if(btn==B_RIGHT&&sel<3)sel++; if(btn==B_LEFT&&sel>0)sel--;
    if(btn==B_CRO){ if(sel==0)browser(1,"Photos"); else if(sel==1)browser(2,"Videos"); else if(sel==2)browser(0,"All Files"); else settings(); }
    bg(SDL_GetTicks()); SDL_Color w={255,255,255,255},d={120,140,170,255}; text(fb,"USB Media Player",40,30,w,0);
    detect_usb(); char u[48];snprintf(u,48,nusb?"USB drives: %d":"No USB drive connected",nusb);text(fs,u,40,76,d,0);
    for(int i=0;i<4;i++){int cx=W/2+(i-sel)*220;draw_icon(i,cx,H/2-20,i==sel,i==sel?w:d);text(i==sel?fb:fs,lang?SECAR[i]:SEC[i],cx,H/2+60,i==sel?w:d,1);}
    SDL_RenderPresent(ren);SDL_Delay(16);}
  return 0;}
