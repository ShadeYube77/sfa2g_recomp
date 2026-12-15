#include <string.h>
#include <stdio.h>
/* SFA2 Gold recomp - main program. Double-click sfa2g.exe (finds the disc image itself, see find_iso).
   Keys: P pause (front end), R soft reset, F1 aspect (square pixels / 4:3), F2 integer scaling, F3 V-sync, F11 fullscreen,
         F4 arcade / PS2 sound, F5/F6 frame delay, F9 test tone (audio check), Esc quit. Starts fullscreen with integer scaling and V-sync on.
   Player 1 keyboard: arrows move, A/S/D = Square/Triangle/R1, Z/X/C = Cross/Circle/R2, Q/W = L1/L2, Enter = Start, 5 = coin.
   Controllers (first = player 1, second = player 2), PlayStation-style layout:
     Square/X, Triangle/Y, Cross/A, Circle/B, L1/LB, R1/RB, L2/LT, R2/RT = the PS2 buttons (actions are set in the
     game's Controller Settings),
     Start = Start / pause menu, Select/Back = taunt, D-pad or left stick = move, Start + Select = soft reset, R3 (right stick click) = controller 1 controls player 2 (toggle). */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include "game.h"
#include "video.h"
#include "qsound.h"
#include "audio.h"
static const char *osd_msg; static Uint64 osd_until; static int osd_msg_hide;
#include "overlay.h"
#include "osdwin.h"

#ifdef _WIN32
#define COBJMACROS
#include <d3d11.h>
#include <dxgi.h>
/* Direct3D normally lets the CPU queue up to 3 finished frames ahead of the screen; each queued frame is a
   frame of input lag. Allow only 1. (Applies to the Direct3D 11 renderer, the default.) */
static int set_low_latency(SDL_Renderer *ren){
    ID3D11Device *dev=(ID3D11Device*)SDL_GetPointerProperty(SDL_GetRendererProperties(ren),SDL_PROP_RENDERER_D3D11_DEVICE_POINTER,NULL);
    if(!dev) return 0;
    static const GUID iid_dxgi_device1={0x77db970f,0x6276,0x48ba,{0xba,0x28,0x07,0x01,0x43,0xb4,0x39,0x2c}};
    IDXGIDevice1 *dx=NULL; int ok=0;
    if(SUCCEEDED(ID3D11Device_QueryInterface(dev,&iid_dxgi_device1,(void**)&dx)) && dx){
        ok=SUCCEEDED(IDXGIDevice1_SetMaximumFrameLatency(dx,1)); IDXGIDevice1_Release(dx); }
    return ok;
}
/* Refresh wait (F7, "vblank_sync" in display.txt): after presenting, wait for the display's refresh ourselves
   (IDXGIOutput::WaitForVBlank). The finished frame has then just gone on screen and the queue is empty, so the
   next frame, presented before the following refresh, is shown at that refresh: one frame less lag than letting
   Direct3D's queue do the waiting. It needs the whole frame (game, drawing and any ReShade shaders on the GPU)
   to fit between two refreshes after the frame delay; if it does not, frames are missed (stutter), and F5
   (shorter frame delay) gives it more room. */
static IDXGIOutput *vbl_out;
static int vbl_init(SDL_Renderer *ren){
    if(vbl_out){ IDXGIOutput_Release(vbl_out); vbl_out=NULL; }
    IDXGISwapChain *sc=(IDXGISwapChain*)SDL_GetPointerProperty(SDL_GetRendererProperties(ren),SDL_PROP_RENDERER_D3D11_SWAPCHAIN_POINTER,NULL);
    if(!sc) return 0;
    if(FAILED(IDXGISwapChain_GetContainingOutput(sc,&vbl_out))) vbl_out=NULL;
    return vbl_out!=NULL;
}
static void vbl_wait(void){ if(vbl_out) IDXGIOutput_WaitForVBlank(vbl_out); }
#else
static int set_low_latency(SDL_Renderer *ren){ (void)ren; return 0; }
static int vbl_init(SDL_Renderer *ren){ (void)ren; return 0; }
static void vbl_wait(void){}
#endif

/* Frame delay (V-sync on): after a refresh, wait this long before reading the controller and running the
   frame, so the input is as fresh as possible when the picture goes out. -1 = automatic (leaves room for
   the frame's own work plus a safety margin for the GPU / ReShade). Saved in display.txt; F5/F6 adjust. */
static int frame_delay=-1;
static int vsync_pref=1;   /* V-sync on/off, F3 in game; saved in display.txt */
static int vblank_sync=0;  /* refresh wait (lowest lag), F7 in game; saved in display.txt */
static char disp_path[1024];
static void display_load(void){
    FILE *f=fopen(disp_path,"r"); if(!f) return; char line[128];
    while(fgets(line,sizeof line,f)){ int v;
        if(sscanf(line," frame_delay = %d",&v)==1){ if(v<-1) v=-1; if(v>14) v=14; frame_delay=v; }
        if(sscanf(line," vsync = %d",&v)==1) vsync_pref = v!=0;
        if(sscanf(line," vblank_sync = %d",&v)==1) vblank_sync = v!=0; }
    fclose(f);
}
static void display_save(void){
    FILE *f=fopen(disp_path,"w"); if(!f) return;
    fprintf(f,"# frame_delay: milliseconds to wait after each refresh before reading input (lower lag, 0-14),\n"
              "# or -1 for automatic. F5 / F6 change it in game (it is saved here). If the picture stutters,\n"
              "# lower it (heavy ReShade shaders need more room).\nframe_delay=%d\n"
              "# vsync: 1 = on (smooth, one game frame per refresh), 0 = off (may tear). F3 toggles it in game.\nvsync=%d\n"
              "# vblank_sync: 1 = wait for each refresh directly (one frame less lag; needs the frame to fit in one\n"
              "# refresh with the frame delay, so with heavy ReShade shaders use a short delay), 0 = normal. F7 in game.\n"
              "vblank_sync=%d\n",frame_delay,vsync_pref,vblank_sync);
    fclose(f);
}
static SDL_Gamepad *pads[2];
static void open_pads(void){
    int n=0; SDL_JoystickID *ids=SDL_GetGamepads(&n);
    for(int i=0;i<2;i++){ if(pads[i]){ SDL_CloseGamepad(pads[i]); pads[i]=NULL; } }
    for(int i=0;i<n&&i<2;i++) pads[i]=SDL_OpenGamepad(ids[i]);
    SDL_free(ids);
}
static uint16_t read_pad(SDL_Gamepad *g){
    if(!g) return 0; uint16_t p=0;
    int lx=SDL_GetGamepadAxis(g,SDL_GAMEPAD_AXIS_LEFTX), ly=SDL_GetGamepadAxis(g,SDL_GAMEPAD_AXIS_LEFTY);
    if(SDL_GetGamepadButton(g,SDL_GAMEPAD_BUTTON_DPAD_UP)||ly<-16000) p|=PAD_UP;
    if(SDL_GetGamepadButton(g,SDL_GAMEPAD_BUTTON_DPAD_DOWN)||ly>16000) p|=PAD_DOWN;
    if(SDL_GetGamepadButton(g,SDL_GAMEPAD_BUTTON_DPAD_LEFT)||lx<-16000) p|=PAD_LEFT;
    if(SDL_GetGamepadButton(g,SDL_GAMEPAD_BUTTON_DPAD_RIGHT)||lx>16000) p|=PAD_RIGHT;
    /* the eight PS2 buttons by physical position (Xbox: X/Y/A/B, LB/RB, LT/RT); which attack each one does is
       set in the game's own Controller Settings */
    if(SDL_GetGamepadButton(g,SDL_GAMEPAD_BUTTON_WEST)) p|=PAD_SQUARE;
    if(SDL_GetGamepadButton(g,SDL_GAMEPAD_BUTTON_NORTH)) p|=PAD_TRIANGLE;
    if(SDL_GetGamepadButton(g,SDL_GAMEPAD_BUTTON_SOUTH)) p|=PAD_CROSS;
    if(SDL_GetGamepadButton(g,SDL_GAMEPAD_BUTTON_EAST)) p|=PAD_CIRCLE;
    if(SDL_GetGamepadButton(g,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER)) p|=PAD_L1;
    if(SDL_GetGamepadButton(g,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) p|=PAD_R1;
    if(SDL_GetGamepadAxis(g,SDL_GAMEPAD_AXIS_LEFT_TRIGGER)>16000) p|=PAD_L2;
    if(SDL_GetGamepadAxis(g,SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)>16000) p|=PAD_R2;
    if(SDL_GetGamepadButton(g,SDL_GAMEPAD_BUTTON_START)) p|=PAD_START;
    if(SDL_GetGamepadButton(g,SDL_GAMEPAD_BUTTON_BACK)) p|=PAD_COIN;      /* Select: taunt in game */
    return p;
}
static uint16_t read_keys(void){
    const bool *k=SDL_GetKeyboardState(NULL); uint16_t p=0;
    if(k[SDL_SCANCODE_UP]) p|=PAD_UP; if(k[SDL_SCANCODE_DOWN]) p|=PAD_DOWN;
    if(k[SDL_SCANCODE_LEFT]) p|=PAD_LEFT; if(k[SDL_SCANCODE_RIGHT]) p|=PAD_RIGHT;
    if(k[SDL_SCANCODE_A]) p|=PAD_LP; if(k[SDL_SCANCODE_S]) p|=PAD_MP; if(k[SDL_SCANCODE_D]) p|=PAD_HP;
    if(k[SDL_SCANCODE_Q]) p|=PAD_L1; if(k[SDL_SCANCODE_W]) p|=PAD_L2; if(k[SDL_SCANCODE_Z]) p|=PAD_LK; if(k[SDL_SCANCODE_X]) p|=PAD_MK; if(k[SDL_SCANCODE_C]) p|=PAD_HK;
    if(k[SDL_SCANCODE_RETURN]) p|=PAD_START; if(k[SDL_SCANCODE_5]) p|=PAD_COIN;
    return p;
}
static void fail(const char *m){ SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"SFA2 Gold",m,NULL); SDL_Log("%s",m); }

/* ---- finding the disc image, so sfa2g.exe can simply be double-clicked ----
   1. a path given on the command line (run.bat still works)
   2. iso.txt next to the exe (written after the first successful start)
   3. an .iso in the exe's folder or the folder above it (Anthology-named first)
   4. ask with a file dialog */
static char exe_dir[1024];
static int file_exists(const char *p){ SDL_PathInfo pi; return p&&*p&&SDL_GetPathInfo(p,&pi)&&pi.type==SDL_PATHTYPE_FILE; }
static int iso_from_txt(char *out,size_t n){
    char p[1100]; SDL_snprintf(p,sizeof p,"%siso.txt",exe_dir);
    FILE *f=fopen(p,"r"); if(!f) return 0;
    char line[1024]={0}; int ok=0;
    if(fgets(line,sizeof line,f)){ size_t l=strlen(line); while(l&&(line[l-1]=='\n'||line[l-1]=='\r'||line[l-1]==' ')) line[--l]=0;
        if(file_exists(line)){ SDL_strlcpy(out,line,n); ok=1; } }
    fclose(f); return ok;
}
static void iso_to_txt(const char *iso){
    char p[1100]; SDL_snprintf(p,sizeof p,"%siso.txt",exe_dir);
    FILE *f=fopen(p,"w"); if(f){ fprintf(f,"%s\n",iso); fclose(f); }
}
static int iso_search_dir(const char *dir,char *out,size_t n){
    int cnt=0; char **list=SDL_GlobDirectory(dir,"*.iso",SDL_GLOB_CASEINSENSITIVE,&cnt);
    if(!list) return 0;
    int best=-1;
    for(int i=0;i<cnt;i++){ if(best<0) best=i; if(SDL_strcasestr(list[i],"Alpha Anthology")){ best=i; break; } }
    if(best>=0) SDL_snprintf(out,n,"%s%s",dir,list[best]);
    SDL_free(list);
    return best>=0;
}
static volatile int dlg_done; static char dlg_path[1024];
static void SDLCALL dlg_cb(void *ud,const char * const *files,int filter){ (void)ud; (void)filter;
    dlg_path[0]=0; if(files&&files[0]) SDL_strlcpy(dlg_path,files[0],sizeof dlg_path); dlg_done=1; }
static int iso_dialog(char *out,size_t n){
    static const SDL_DialogFileFilter flt[]={{"PS2 disc image (*.iso)","iso"},{"All files","*"}};
    dlg_done=0; SDL_ShowOpenFileDialog(dlg_cb,NULL,NULL,flt,2,exe_dir,false);
    while(!dlg_done){ SDL_Event e; SDL_WaitEventTimeout(&e,50); }
    if(!dlg_path[0]) return 0;
    SDL_strlcpy(out,dlg_path,n); return 1;
}
static int find_iso(int argc,char **argv,char *out,size_t n){
    for(int i=1;i<argc;i++) if(strncmp(argv[i],"--",2)){ SDL_strlcpy(out,argv[i],n); return 1; }
    if(iso_from_txt(out,n)) return 1;
    if(iso_search_dir(exe_dir,out,n)) return 1;
    { char up[1024]; SDL_strlcpy(up,exe_dir,sizeof up); size_t l=strlen(up);
      if(l) up[--l]=0;                                            /* drop the trailing separator */
      while(l && up[l-1]!='\\' && up[l-1]!='/') up[--l]=0;        /* and the last folder name */
      if(l && iso_search_dir(up,out,n)) return 1; }
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION,"SFA2 Gold",
        "Please choose your Street Fighter Alpha Anthology (USA) disc image (.iso).\nIt will be remembered for next time.",NULL);
    return iso_dialog(out,n);
}

/* No console window in the release build, so the log goes to sfa2g.log next to the exe. */
static FILE *log_file;
static void SDLCALL log_to_file(void *ud,int cat,SDL_LogPriority pri,const char *msg){ (void)ud; (void)cat; (void)pri;
    if(log_file){ fprintf(log_file,"%s\n",msg); fflush(log_file); } fprintf(stderr,"%s\n",msg); }
int main(int argc,char **argv){
    if(!SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMEPAD|SDL_INIT_AUDIO)){ SDL_Log("SDL_Init: %s",SDL_GetError()); return 1; }
    SDL_strlcpy(exe_dir,SDL_GetBasePath()?SDL_GetBasePath():"",sizeof exe_dir);
    { char lp[1100]; SDL_snprintf(lp,sizeof lp,"%ssfa2g.log",exe_dir); log_file=fopen(lp,"w"); SDL_SetLogOutputFunction(log_to_file,NULL); }
    char iso[1024];
    if(!find_iso(argc,argv,iso,sizeof iso)) return 0;               /* dialog cancelled */
    char seed[1024]; SDL_snprintf(seed,sizeof seed,"%sseed.bin",SDL_GetBasePath());
    char err[512];
    SDL_Log("Disc image: %s",iso);
    while(!game_load(iso,seed,err,sizeof err)){
        fail(err);
        if(strstr(err,"seed.bin")) return 1;                       /* not a disc problem */
        if(!iso_dialog(iso,sizeof iso)) return 1;                   /* let them pick another image */
    }
    iso_to_txt(iso);
    { char vp[1024]; SDL_snprintf(vp,sizeof vp,"%svolume.txt",SDL_GetBasePath()); audio_load_config(vp); }
    { char sp[1024]; SDL_snprintf(sp,sizeof sp,"%ssettings.sav",SDL_GetBasePath());
      SDL_Log(game_settings_init(sp) ? "Settings loaded from %s" : "No saved settings yet (%s)", sp); }
    { char dp[1024]; SDL_snprintf(dp,sizeof dp,"%sdl-1425.bin",SDL_GetBasePath());
      SDL_Log(qsound_load_dsp(dp) ? "Q-Sound DSP ROM loaded: arcade sound available (F4)" : "No dl-1425.bin next to the exe: PS2 sound only"); }
    video_init(); game_boot(); open_pads();
    SDL_AudioSpec as={SDL_AUDIO_S16,2,AUDIO_RATE};
    SDL_AudioStream *audio=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&as,NULL,NULL);
    if(audio) SDL_ResumeAudioStreamDevice(audio); else SDL_Log("No audio: %s",SDL_GetError());
    static int16_t abuf[2*1024]; int tone=0; double tphase=0; Uint64 last_report=SDL_GetTicks(); long last_writes=0;
    if(audio){ SDL_AudioSpec ds; int fr; SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(audio),&ds,&fr);
        SDL_Log("Audio: device '%s', %d Hz, %d ch (game audio %d Hz)",SDL_GetAudioDeviceName(SDL_GetAudioStreamDevice(audio)),ds.freq,ds.channels,AUDIO_RATE); }
    /* Fixed graphics API so ReShade always hooks the same one. Default Direct3D 11;
       override with --renderer=direct3d12 / opengl / vulkan. */
    const char *rdrv="direct3d11";
    for(int i=1;i<argc;i++) if(!strncmp(argv[i],"--renderer=",11)) rdrv=argv[i]+11;
    SDL_SetHint(SDL_HINT_RENDER_DRIVER,rdrv);
    SDL_Window *win; SDL_Renderer *ren;
    if(!SDL_CreateWindowAndRenderer("SFA2 Gold",SCR_W*4,SCR_H*4*112/112,SDL_WINDOW_RESIZABLE,&win,&ren)){ fail(SDL_GetError()); return 1; }
    int vsync=1; SDL_SetRenderVSync(ren,1);
    SDL_Log(set_low_latency(ren) ? "Low-latency presentation: 1 queued frame" : "Low-latency presentation not available with this renderer");
    SDL_snprintf(disp_path,sizeof disp_path,"%sdisplay.txt",SDL_GetBasePath()); display_load();
    vsync=vsync_pref; SDL_SetRenderVSync(ren,vsync);
    int have_vbl=0, vbl_miss=0; Uint64 vbl_last=0, vbl_report=SDL_GetTicks();
    double work_ms=3.0;   /* smoothed time from reading input to handing the frame to Direct3D (rises fast, falls slowly) */
    SDL_Texture *tex=SDL_CreateTexture(ren,SDL_PIXELFORMAT_XRGB8888,SDL_TEXTUREACCESS_STREAMING,SCR_W,SCR_H);
    SDL_SetTextureScaleMode(tex,SDL_SCALEMODE_NEAREST);
    /* front-end menus (option / pause text) are drawn into a 640x448 overlay over the same area */
    SDL_Texture *otex=SDL_CreateTexture(ren,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_STREAMING,OVERLAY_W,OVERLAY_H);
    SDL_SetTextureBlendMode(otex,SDL_BLENDMODE_BLEND); SDL_SetTextureScaleMode(otex,SDL_SCALEMODE_LINEAR);
    static uint32_t ovbuf[OVERLAY_W*OVERLAY_H];
    static uint32_t fb[SCR_W*SCR_H];
    int aspect43=1, integer=1, running=1, fullscreen=1, paused=0;
    for(int i=1;i<argc;i++){ if(!strcmp(argv[i],"--windowed")) fullscreen=0; if(!strcmp(argv[i],"--no-vsync")){ vsync=0; SDL_SetRenderVSync(ren,0); } }
    SDL_SetWindowFullscreen(win,fullscreen); if(fullscreen) SDL_HideCursor();
    if(vblank_sync){ SDL_SyncWindow(win); have_vbl=vbl_init(ren); SDL_Log(have_vbl ? "Refresh wait on (vblank_sync=1)" : "Refresh wait not available"); }
    int back_prev[2]={0,0}, start_prev[2]={0,0}, combo_hold[2]={0,0}, pad1_to_p2=0, r3_prev=0;
    double meas_fps=59.637; Uint64 last_ns=SDL_GetTicksNS(); double game_acc=0; float refresh=0; int refresh_check=0;
    const double frame_ns=1e9/59.637;
    Uint64 start=SDL_GetTicksNS(); long long frames=0;
    while(running){
        SDL_Event e;
        while(SDL_PollEvent(&e)){
            if(e.type==SDL_EVENT_QUIT) running=0;
            if(e.type==SDL_EVENT_GAMEPAD_ADDED||e.type==SDL_EVENT_GAMEPAD_REMOVED) open_pads();
            if(e.type==SDL_EVENT_KEY_DOWN){
                if(e.key.key==SDLK_ESCAPE) running=0;
                if(e.key.key==SDLK_F1) aspect43=!aspect43;
                if(e.key.key==SDLK_F2) integer=!integer;
                if(e.key.key==SDLK_P && !e.key.repeat) paused=!paused;
                if(e.key.key==SDLK_R && !e.key.repeat){ game_reset(); paused=0; }
                if(e.key.key==SDLK_F3 && !e.key.repeat){ vsync=!vsync; vsync_pref=vsync; SDL_SetRenderVSync(ren,vsync); osd_msg=vsync?"V-SYNC ON":"V-SYNC OFF"; osd_until=SDL_GetTicks()+2000; SDL_Log("V-sync %s",vsync?"on":"off"); display_save(); }
                if(e.key.key==SDLK_F4){ if(qsound_arcade_available()){ qsound_arcade=!qsound_arcade; osd_msg=qsound_arcade?"ARCADE SOUND (Q-SOUND DSP)":"PS2 SOUND"; } else osd_msg="ARCADE SOUND NEEDS dl-1425.bin"; osd_until=SDL_GetTicks()+2000; SDL_Log("%s",osd_msg); }
                if((e.key.key==SDLK_F5||e.key.key==SDLK_F6) && !e.key.repeat){
                    static char m[64];
                    if(e.key.key==SDLK_F5) frame_delay = frame_delay<0 ? -1 : frame_delay-1;
                    else frame_delay = frame_delay<0 ? 0 : (frame_delay<14 ? frame_delay+1 : 14);
                    if(frame_delay<0) SDL_snprintf(m,sizeof m,"FRAME DELAY AUTO"); else SDL_snprintf(m,sizeof m,"FRAME DELAY %d MS",frame_delay);
                    osd_msg=m; osd_until=SDL_GetTicks()+2000; SDL_Log("%s",m); display_save(); }
                if(e.key.key==SDLK_F7 && !e.key.repeat){ vblank_sync=!vblank_sync; if(vblank_sync){ SDL_SyncWindow(win); have_vbl=vbl_init(ren); }
                    osd_msg = !vblank_sync ? "REFRESH WAIT OFF" : have_vbl ? "REFRESH WAIT ON (LOWEST LAG)" : "REFRESH WAIT NOT AVAILABLE";
                    osd_until=SDL_GetTicks()+2000; SDL_Log("%s",osd_msg); vbl_miss=0; vbl_last=0; display_save(); }
                if(e.key.key==SDLK_F9){ tone=!tone; SDL_Log("Test tone %s",tone?"on":"off"); }
                if(e.key.key==SDLK_F11){ fullscreen=!fullscreen; SDL_SetWindowFullscreen(win,fullscreen); if(fullscreen) SDL_HideCursor(); else SDL_ShowCursor(); if(vblank_sync){ SDL_SyncWindow(win); have_vbl=vbl_init(ren); } vbl_last=0; }
            }
        }
        /* controller Start + Select together: soft reset (as on the PS2 version). Start alone opens the game's
           own pause menu; Select alone is the taunt. */
        { int r3=pads[0]&&SDL_GetGamepadButton(pads[0],SDL_GAMEPAD_BUTTON_RIGHT_STICK); if(r3&&!r3_prev) pad1_to_p2=!pad1_to_p2; r3_prev=r3; }
        if(!pads[0]) pad1_to_p2=0;
        for(int i=0;i<2;i++){ if(!pads[i]) continue;
            int bk=SDL_GetGamepadButton(pads[i],SDL_GAMEPAD_BUTTON_BACK), st=SDL_GetGamepadButton(pads[i],SDL_GAMEPAD_BUTTON_START);
            if(bk&&st&&!(back_prev[i]&&start_prev[i])){ game_reset(); paused=0; combo_hold[i]=1; }
            if(!bk&&!st) combo_hold[i]=0;   /* keep Start/Select away from the game until both are released */
            back_prev[i]=bk; start_prev[i]=st; }
        /* frame timing: with V-sync on a ~60 Hz display, one game frame per refresh (0.6% faster than the
           arcade's 59.64 Hz, as most emulators do); otherwise run game frames by the clock */
        if(--refresh_check<=0){ refresh_check=120; const SDL_DisplayMode *dm=SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win)); refresh=dm?dm->refresh_rate:0; }
        Uint64 now_ns=SDL_GetTicksNS(); double dt=(now_ns-last_ns)/1e9; last_ns=now_ns; if(dt>0.1) dt=0.1;
        if(dt>0) meas_fps=meas_fps*0.95+0.05*(1.0/dt);
        int lockstep = vsync && refresh>58.5f && refresh<61.5f;
        int steps=1; if(!lockstep){ game_acc+=dt*59.637; steps=(int)game_acc; game_acc-=steps; if(steps>3) steps=3; }
        if(paused) steps=0;
        Uint64 work_start=SDL_GetTicksNS();
        for(int k=0;k<steps;k++){
            /* input is read right before the game logic runs, to keep latency low */
            /* keyboard = player 1; R3 on controller 1 hands controller 1 to player 2 (e.g. to pick the CPU's
               character in Versus); a second controller is player 2 */
            uint16_t kb=read_keys(), c1=read_pad(pads[0]), c2=read_pad(pads[1]);
            uint16_t p1=(pad1_to_p2?0:c1)|kb, p2=c2|(pad1_to_p2?c1:0);
            if(combo_hold[0]) p1&=(uint16_t)~(PAD_START|PAD_COIN); if(combo_hold[1]) p2&=(uint16_t)~(PAD_START|PAD_COIN);
            game_frame(p1,p2);
            if(game_quit_requested) running=0;     /* Exit Game in the pause / option menu */
            /* sound for this frame (Q-Sound effects + arranged music at 48 kHz); the amount follows real time,
               nudged to keep about 3 frames queued */
            double fps = lockstep ? meas_fps : 59.637;
            if(audio){ int q=SDL_GetAudioStreamQueued(audio)/4, tgt=3*AUDIO_RATE/60; fps*= q>tgt+400 ? 1.01 : q<tgt-400 ? 0.99 : 1.0; }
            int an=audio_frame(abuf,fps);
            if(tone) for(int i=0;i<an;i++){ int16_t t=(int16_t)(6000*SDL_sin(tphase)); tphase+=2*SDL_PI_D*440/AUDIO_RATE; abuf[2*i]+=t; abuf[2*i+1]+=t; }
            if(audio){
                /* ran dry (start-up, fullscreen switch, a stall): put back a 3-frame cushion of silence in one go
                   instead of limping along at the edge, which crackled through the opening Q-Sound jingle */
                if(SDL_GetAudioStreamQueued(audio) < an*2){ static int16_t z[2*3*AUDIO_RATE/60]; SDL_PutAudioStreamData(audio,z,sizeof z); }
                if(SDL_GetAudioStreamQueued(audio) < an*4*8) SDL_PutAudioStreamData(audio,abuf,an*4);
            }
        }
        if(SDL_GetTicks()-last_report>5000){ last_report=SDL_GetTicks();
            SDL_Log("Audio: %ld sound-chip writes in last 5 s, %d bytes queued%s",qsound_write_count-last_writes,audio?SDL_GetAudioStreamQueued(audio):-1,audio?"":" (NO AUDIO DEVICE)");
            last_writes=qsound_write_count; }
        video_render(fb);
        SDL_UpdateTexture(tex,NULL,fb,SCR_W*4);
        int ww,wh; SDL_GetRenderOutputSize(ren,&ww,&wh);
        double ar=aspect43?4.0/3.0:(double)SCR_W/SCR_H;
        double w=ww,h=ww/ar; if(h>wh){ h=wh; w=wh*ar; }
        if(integer){ int s=(int)(h/SCR_H); if(s<1)s=1; h=SCR_H*s; w=aspect43?h*4.0/3.0:SCR_W*s; }
        SDL_FRect dst={(float)((ww-w)/2),(float)((wh-h)/2),(float)w,(float)h};
        SDL_SetRenderDrawColor(ren,0,0,0,255); SDL_RenderClear(ren);
        if(paused) SDL_SetTextureColorMod(tex,90,90,90); else SDL_SetTextureColorMod(tex,255,255,255);
        SDL_RenderTexture(ren,tex,NULL,&dst);
        if(overlay_active()){ overlay_render(ovbuf); SDL_UpdateTexture(otex,NULL,ovbuf,OVERLAY_W*4); SDL_RenderTexture(ren,otex,NULL,&dst); }
        if(paused){ float sc=(float)(h/SCR_H); if(sc<1) sc=1; SDL_SetRenderScale(ren,sc,sc); SDL_SetRenderDrawColor(ren,255,255,255,255);
            SDL_RenderDebugText(ren,(float)(dst.x/sc+SCR_W/2.0*dst.w/SCR_W/sc-24),(float)(dst.y/sc+dst.h/sc/2-4),"PAUSED"); SDL_SetRenderScale(ren,1,1); }
        if(pad1_to_p2){ SDL_SetRenderScale(ren,2,2); SDL_SetRenderDrawColor(ren,255,230,0,255);
            SDL_RenderDebugText(ren,(float)(dst.x/2+6),(float)(dst.y/2+6),"CONTROLLER 1 -> 2P"); SDL_SetRenderScale(ren,1,1); }
        /* Messages go to a separate window over the game (osdwin.c), so ReShade can't scramble them; if that
           is not available they are drawn in the picture as before. */
        { static Uint64 shown_until; static int in_window;
          if(osd_msg && osd_until!=shown_until){ shown_until=osd_until;
              in_window=osdwin_show(SDL_GetPointerProperty(SDL_GetWindowProperties(win),SDL_PROP_WINDOW_WIN32_HWND_POINTER,NULL),osd_msg); }
          if(in_window && SDL_GetTicks()<osd_until) osd_msg_hide=1; else osd_msg_hide=0; }
        if(osd_msg && !osd_msg_hide && SDL_GetTicks()<osd_until){ SDL_SetRenderScale(ren,2,2); SDL_SetRenderDrawColor(ren,255,230,0,255);
            SDL_RenderDebugText(ren,(float)(dst.x/2+6),(float)(dst.y/2+(pad1_to_p2?18:6)),osd_msg); SDL_SetRenderScale(ren,1,1); }
        { double w=(SDL_GetTicksNS()-work_start)/1e6; work_ms = w>work_ms ? w : work_ms*0.995+w*0.005; }
        SDL_RenderPresent(ren);
        if(vblank_sync && have_vbl && vsync && lockstep && !paused){
            vbl_wait();                                   /* the frame just presented is now on screen */
            Uint64 t=SDL_GetTicksNS(); double period_ns=1e9/(refresh>0?refresh:60.0);
            if(vbl_last && t-vbl_last > (Uint64)(period_ns*1.5)) vbl_miss++;   /* a refresh went by without a new frame */
            vbl_last=t;
            if(SDL_GetTicks()-vbl_report>3000){ vbl_report=SDL_GetTicks();
                if(vbl_miss){ static char m[64]; SDL_snprintf(m,sizeof m,"REFRESH WAIT: %d MISSED - TRY F5",vbl_miss);
                    if(vbl_miss>=3){ osd_msg=m; osd_until=SDL_GetTicks()+2000; } SDL_Log("Refresh wait: %d missed refreshes in 3 s",vbl_miss); }
                vbl_miss=0; }
        } else vbl_last=0;
        if(vsync && lockstep && !paused){
            double period=1000.0/(refresh>0?refresh:60.0);
            /* Present returns once the previous frame is on screen (a refresh has just happened): wait so the
               next frame's input is read as late as possible. */
            double d = frame_delay>=0 ? frame_delay : period-work_ms-6.0;      /* auto: 6 ms margin for the GPU */
            if(d>period-work_ms-1.0) d=period-work_ms-1.0;
            if(d>0) SDL_DelayPrecise((Uint64)(d*1e6));
        }
        if(!vsync || !lockstep){ frames++; /* without V-sync lock, pace by the clock */
            Uint64 target=start+(Uint64)(frames*frame_ns), now=SDL_GetTicksNS();
            if(now<target) SDL_DelayPrecise(target-now); else if(now-target>100000000ull){ start=now; frames=0; } }
        else { start=SDL_GetTicksNS(); frames=0; }
    }
    game_settings_flush();
    SDL_Quit(); return 0;
}
