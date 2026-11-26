#include <ccdui.h>
#include <ccduicomp.h>
#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "arena.h"
#include "render.h"

typedef void (*ActionFn)(AutoTree,AutoTree);
typedef enum { LOADING, SETUP, PLAY, PAUSE, RESULT, VIDEO_ERROR } Screen;
enum { START_W=414,START_H=620,MARGIN=13,STICK=94,FIRE=70 };
static const char *const difficulty_names[]={"练习","标准","挑战"};
static Arena arena;
static Pilot stick;
static Screen screen;
static int next_count=TEAM_MAX, width=START_W,height=START_H,drawW,drawH,fail_streak;
static Difficulty next_mode=STANDARD;
static Uint64 last,frame_time,hud_time,resize_time,pressed_until;
static float accumulator,start_yaw,start_pitch;
static int looking,firing,first_press,reported_aim,key[SDL_SCANCODE_COUNT];

static AutoTree rect(double x,double y,double w,double h,const char *color) {
    return @{type:"drawRect",x:x,y:y,width:w,height:h,fill:color};
}
static AutoTree ellipse(double x,double y,double w,double h,const char *color) {
    return @{type:"drawEllipse",x:x,y:y,width:w,height:h,fill:color};
}
static AutoTree canvas(const char *id,AutoTree items,int w,int h) {
    return @{type:"canvas",id:id,width:w,height:h,sub:items};
}
static AutoTree drag(double min,ActionFn fn) {
    return @{type:"dragGesture",minimumDistance:min,continuous:1,action:fn};
}
static AutoTree anchored(const char *id,const char *align,AutoTree node) {
    AutoTree sub=tree_newarr();tree_array_append(sub,node);
    return @{type:"modifiedContent",id:id,align:align,sub:sub};
}
static AutoTree words(const char *s,double size,const char *color) {
    return @{type:"label",text:s,fontSize:size,color:color};
}
static AutoTree action(const char *id,const char *title,int w,const char *bg,const char *text_color,ActionFn fn) {
    return @{type:"button",id:id,text:title,color:text_color,colorbg:bg,width:w,height:38,fontSize:15,action:fn};
}
static int phase_is(AutoTree sender,const char *s) {
    const char *p=(const char *)sender.phase;return p && !strcmp(p,s);
}
static int gesture_done(AutoTree sender) {
    return phase_is(sender,"ended") || phase_is(sender,"cancelled") || phase_is(sender,"canceled");
}
static void release_controls(void) {
    stick.side=stick.ahead=0.f;looking=firing=first_press=0;pressed_until=0;
    memset(key,0,sizeof key);
}
static void move_pad(AutoTree root,AutoTree sender) {
    if (screen!=PLAY) return;
    float x=0.f,y=0.f;
    if (!gesture_done(sender)) {
        double dx=(double)sender.dx,dy=(double)sender.dy;
        if (isfinite(dx) && isfinite(dy)) {
            x=(float)(dx/34.);y=(float)(dy/34.);
            float d=hypotf(x,y); if (d>1.f) { x/=d;y/=d; }
        }
    }
    stick.side=x;stick.ahead=-y;
    AutoTree knob=ccd_ui_id(root,"relayKnob");
    knob.x=33+x*25;knob.y=33+y*25;
}
static void look_pad(AutoTree root,AutoTree sender) {
    (void)root;
    if (screen!=PLAY || arena.units[0].hp<=0) { looking=0;return; }
    if (gesture_done(sender)) { looking=0;return; }
    double dx=(double)sender.dx,dy=(double)sender.dy;
    if (!isfinite(dx) || !isfinite(dy)) return;
    if (!looking) {
        if (!((double)sender.startX>=width*.42)) return;
        looking=1;start_yaw=stick.yaw;start_pitch=stick.pitch;
    }
    stick.yaw=remainderf(start_yaw+(float)dx*.0091f,2.f*PI_F);
    stick.pitch=relay_clamp(-1.3f,start_pitch-(float)dy*.0091f,1.3f);
    if (!reported_aim && fabsf((float)dx)>20.f) {
        reported_aim=1;
        printf("RELAY touch aim yaw=%.3f\n",stick.yaw);fflush(stdout);
    }
}
static void fire_tap(AutoTree root,AutoTree sender) {
    (void)root;(void)sender;
    if (screen==PLAY && arena.units[0].hp>0) {
        first_press=1;pressed_until=SDL_GetTicks()+280;
    }
}
static void fire_hold(AutoTree root,AutoTree sender) {
    if (screen!=PLAY || arena.units[0].hp<=0) return;
    if ((double)sender.releaseTracking!=0.) {
        firing=phase_is(sender,"began");
        if (!firing) return;
    } else firing=0;
    fire_tap(root,sender);
}
static AutoTree move_control(void) {
    AutoTree shapes=tree_newarr();
    AutoTree base=ellipse(2,2,90,90,"#172D45");base.opacity=.81;base.stroke="#B5CEDC";base.lineWidth=1.5;
    AutoTree thumb=ellipse(33,33,28,28,"#B5EEEB");thumb.id="relayKnob";
    tree_array_append(shapes,base);tree_array_append(shapes,thumb);
    AutoTree node=canvas("relayMove",shapes,STICK,STICK);
    node.accessibilityLabel="移动摇杆";
    AutoTree g=tree_newarr();tree_array_append(g,drag(1,&move_pad));node.gestures=g;
    return node;
}
static AutoTree fire_control(void) {
    AutoTree s=tree_newarr(),g=tree_newarr();
    AutoTree disk=ellipse(2,2,66,66,"#583D35");
    disk.opacity=.93;disk.stroke="#FFD0A1";disk.lineWidth=2.0;disk.id="relayFireDisk";
    tree_array_append(s,disk);
    tree_array_append(s,@{type:"drawPath",fill:"#FFE9D1",sub:json_tree(
        "[{\"type\":\"move\",\"x\":34,\"y\":17},{\"type\":\"lineTo\",\"x\":23,\"y\":37},{\"type\":\"lineTo\",\"x\":34,\"y\":37},{\"type\":\"lineTo\",\"x\":30,\"y\":53},{\"type\":\"lineTo\",\"x\":47,\"y\":31},{\"type\":\"lineTo\",\"x\":36,\"y\":31},{\"type\":\"close\"}]")});
    tree_array_append(g,@{type:"tapGesture",count:1,action:&fire_tap});
    tree_array_append(g,@{type:"longPressGesture",duration:.19,recognitionDelay:.04,
        reportsRelease:1,maximumDistance:22,action:&fire_hold});
    AutoTree node=canvas("relayFire",s,FIRE,FIRE);
    node.accessibilityLabel="开火";node.gestures=g;
    return node;
}
static void show_page(AutoTree root);
static void enter_play(AutoTree root,AutoTree sender) {
    (void)sender;
    arena_begin(&arena,next_count,next_mode,(uint32_t)SDL_GetTicksNS());
    release_controls();stick.yaw=0;stick.pitch=-.033f;reported_aim=0;
    accumulator=0;screen=PLAY;last=0;hud_time=0;
    printf("RELAY match %dv%d difficulty=%s bots=%d\n",arena.per_team,arena.per_team,difficulty_names[arena.mode],
        arena.per_team*2-1);fflush(stdout);
    show_page(root);
}
static void pause_play(AutoTree root,AutoTree sender) {
    (void)sender;
    if (screen!=PLAY) return;
    release_controls();screen=PAUSE;accumulator=0;show_page(root);
}
static void resume_play(AutoTree root,AutoTree sender) {
    (void)sender;
    if (screen!=PAUSE) return;
    release_controls();screen=PLAY;last=0;hud_time=0;show_page(root);
}
static void back_to_setup(AutoTree root,AutoTree sender) {
    (void)sender;
    release_controls();screen=SETUP;show_page(root);
}
static void setup_values(AutoTree root) {
    char caption[100];
    snprintf(caption,sizeof caption,"%d 对 %d   ·   %d 名人机",next_count,next_count,2*next_count-1);
    ccd_ui_id(root,"relaySizeReadout").text=caption;
    static char ids[][12]={"relayEasy","relayNormal","relayHard"};
    for (int i=0;i<MODE_COUNT;++i) {
        AutoTree item=ccd_ui_id(root,ids[i]);
        item.colorbg=i==(int)next_mode ? "#91F0DB" : "#294256";
        item.color=i==(int)next_mode ? "#10283B" : "#DBEDF5";
    }
}
static void minus_count(AutoTree root,AutoTree sender) { (void)sender;if (next_count>1) --next_count;setup_values(root); }
static void plus_count(AutoTree root,AutoTree sender) { (void)sender;if (next_count<TEAM_MAX) ++next_count;setup_values(root); }
static void easy(AutoTree root,AutoTree sender) { (void)sender;next_mode=TRAINING;setup_values(root); }
static void normal(AutoTree root,AutoTree sender) { (void)sender;next_mode=STANDARD;setup_values(root); }
static void hard(AutoTree root,AutoTree sender) { (void)sender;next_mode=VETERAN;setup_values(root); }

static AutoTree match_hud(void) {
    AutoTree header=tree_newarr(),footer=tree_newarr(),contents=tree_newarr(),text_plate=tree_newarr();
    AutoTree score=words("",18,"#EAF9FF");score.id="relayScore";score.colorbg="#152B41";
    AutoTree meta=words("",12,"#BDE8F1");meta.id="relayStatus";meta.colorbg="#152B41";
    tree_array_append(text_plate,score);tree_array_append(text_plate,meta);
    AutoTree scores=vstack(text_plate);scores.spacing=2;
    tree_array_append(header,scores);tree_array_append(header,spacer());
    tree_array_append(header,action("relayPause","暂停",58,"#15283D","#CDE4EB",&pause_play));
    AutoTree head=hstack(header);head.height=54;head.id="relayHead";
    tree_array_append(footer,move_control());tree_array_append(footer,spacer());tree_array_append(footer,fire_control());
    AutoTree foot=hstack(footer);
    foot.height=STICK;foot.id="relayFoot";
    tree_array_append(contents,anchored("relayTopAnchor","top",head));
    tree_array_append(contents,anchored("relayBottomAnchor","bottom",foot));
    return contents;
}
static void fit(AutoTree root) {
    AutoTree layers=ccd_ui_id(root,"relayViewport");layers.width=width;layers.height=height;
    AutoTree draw=ccd_ui_id(root,"relaySDL");draw.width=width;draw.height=height;
    AutoTree pad=ccd_ui_id(root,"relayAim");pad.width=width;pad.height=height;
    for (int i=0;i<4;++i) {
        static char ids[][16]={"relayMarkLeft","relayMarkRight","relayMarkUp","relayMarkDown"};
        static const int dx[]={-10,4,-1,-1},dy[]={-1,-1,-10,4};
        AutoTree s=ccd_ui_id(root,ids[i]);s.x=width*.5+dx[i];s.y=height*.5+dy[i];
    }
    int hud_w=width>2*MARGIN ? width-2*MARGIN : 1,hud_h=height>2*MARGIN ? height-2*MARGIN : 1;
    AutoTree hud=ccd_ui_id(root,"relayHUD");hud.width=hud_w;hud.height=hud_h;
    if (screen==PLAY) {
        AutoTree top=ccd_ui_id(root,"relayTopAnchor");top.width=hud_w;top.height=hud_h;
        AutoTree bot=ccd_ui_id(root,"relayBottomAnchor");bot.width=hud_w;bot.height=hud_h;
        ccd_ui_id(root,"relayHead").width=hud_w;ccd_ui_id(root,"relayFoot").width=hud_w;
    }
    AutoTree overlay=ccd_ui_id(root,"relayOverlay");overlay.width=width;overlay.height=height;
    if (screen!=PLAY) {
        AutoTree shade=ccd_ui_id(root,"relayShade");shade.width=width;shade.height=height;
        if (screen==SETUP) ccd_ui_id(root,"relayMenuCard").width=width>352 ? 332 : width-18;
    }
}
static void show_page(AutoTree root) {
    AutoTree overlay=ccd_ui_id(root,"relayOverlay"),hud=ccd_ui_id(root,"relayHUD"),page=tree_newarr();
    AutoTree aim=ccd_ui_id(root,"relayAim");
    AutoTree gs=tree_newarr();
    if (screen==PLAY) tree_array_append(gs,drag(1,&look_pad));
    aim.gestures=gs;
    aim.opacity=screen==PLAY ? 1 : 0;
    if (screen==PLAY) {
        hud.sub=match_hud();overlay.sub=page;fit(root);return;
    }
    hud.sub=tree_newarr();
    AutoTree shade=@{type:"color",id:"relayShade",value:"#112337",opacity:.78,width:width,height:height};
    tree_array_append(page,shade);
    AutoTree body=tree_newarr();
    tree_array_append(body,words("T I D E   /   0 7",15,"#A3F4E1"));
    tree_array_append(body,words("潮汐中继",34,"#F6FBFF"));
    if (screen==SETUP) {
        tree_array_append(body,words("双队脉冲竞技场   ·   离线人机",14,"#C5D8E6"));
        AutoTree readout=words("",17,"#EDF8FC");readout.id="relaySizeReadout";
        AutoTree sizes=tree_newarr();
        tree_array_append(sizes,action("relayMinus","−",42,"#294256","#E5F3F7",&minus_count));
        tree_array_append(sizes,readout);
        tree_array_append(sizes,action("relayPlus","＋",42,"#294256","#E5F3F7",&plus_count));
        AutoTree size_row=hstack(sizes);size_row.spacing=9;
        tree_array_append(body,size_row);
        AutoTree modes=tree_newarr();
        tree_array_append(modes,action("relayEasy","练习",66,"#294256","#DBEDF5",&easy));
        tree_array_append(modes,action("relayNormal","标准",66,"#294256","#DBEDF5",&normal));
        tree_array_append(modes,action("relayHard","挑战",66,"#294256","#DBEDF5",&hard));
        AutoTree options=hstack(modes);options.spacing=10;
        tree_array_append(body,options);
        tree_array_append(body,action("relayStart","开始对战",220,"#91F0DB","#132C41",&enter_play));
        tree_array_append(body,words("左摇杆移动 · 右侧滑动瞄准 · 右下开火",12,"#B5D4E2"));
        tree_array_append(body,words("率先 35 分，或四分钟结束时领先",12,"#B5D4E2"));
    } else if (screen==PAUSE) {
        tree_array_append(body,words("对战暂停",21,"#ECFAFF"));
        tree_array_append(body,action("relayResume","继续对战",218,"#91F0DB","#132C41",&resume_play));
        tree_array_append(body,action("relayBack","返回设置",218,"#294256","#E7F4FA",&back_to_setup));
    } else if (screen==RESULT) {
        char result[90],stats[120];
        snprintf(result,sizeof result,"%s   %02d : %02d",arena.winner<0 ? "平局" : arena.winner==0 ? "青队胜利" : "珊队胜利",arena.teams[0],arena.teams[1]);
        snprintf(stats,sizeof stats,"得分 %u  ·  命中 %u / %u",arena.player_points,arena.player_hits,arena.player_shots);
        tree_array_append(body,words(result,24,"#E8FAF9"));
        tree_array_append(body,words(stats,15,"#C3DCE8"));
        tree_array_append(body,action("relayAgain","再来一局",218,"#91F0DB","#132C41",&enter_play));
        tree_array_append(body,action("relayBack","返回设置",218,"#294256","#E7F4FA",&back_to_setup));
    } else if (screen==VIDEO_ERROR) {
        tree_array_append(body,words("无法启动 SDL3 / Metal 画面",17,"#FFD8AF"));
        tree_array_append(body,words("需要支持 SDL3 自定义着色器的 CCD。",13,"#E3F1F8"));
        const char *detail=relay_video_error();
        tree_array_append(body,words(*detail ? detail : SDL_GetError(),12,"#FFD8AF"));
        tree_array_append(body,words("详情见 CCD 运行终端。",13,"#E3F1F8"));
    } else {
        tree_array_append(body,words("正在接入中继站…",16,"#BEE6EC"));
    }
    AutoTree card=vstack(body);card.spacing=screen==SETUP ? 10 : 13;
    card.id="relayMenuCard";card.width=332;
    tree_array_append(page,card);
    overlay.sub=page;fit(root);
    if (screen==SETUP) setup_values(root);
}
static void layout(AutoTree root,AutoTree sender) {
    double w=(double)sender.measuredWidth,h=(double)sender.measuredHeight;
    if (!(w>=100. && h>=100. && w<=4096. && h<=4096.)) return;
    if ((int)w==width && (int)h==height) return;
    width=(int)w;height=(int)h;
    resize_time=SDL_GetTicks();fit(root);
}
static void refresh_hud(AutoTree root) {
    char score[80],detail[100];
    int seconds=(int)ceilf(arena.left);
    snprintf(score,sizeof score," 青 %02d   /   %02d 珊   ·   %d:%02d ",arena.teams[0],arena.teams[1],seconds/60,seconds%60);
    Unit *u=&arena.units[0];
    if (u->hp<=0) snprintf(detail,sizeof detail," %.1f 秒后重新接入   ·   %dv%d ",u->spawn,arena.per_team,arena.per_team);
    else {
        const char *note=arena.feedback>0 && arena.last_hit ? "   命中" : u->shield>0 ? "   保护" : "";
        snprintf(detail,sizeof detail," 完整度 %d   ·   脉冲 %d%%   ·   %dv%d%s ",
            (int)ceilf(u->hp),(int)u->energy,arena.per_team,arena.per_team,note);
    }
    ccd_ui_id(root,"relayScore").text=score;
    ccd_ui_id(root,"relayStatus").text=detail;
    ccd_ui_id(root,"relayFireDisk").fill=arena.feedback>0 ? "#A5654B" : "#583D35";
}
static void consume_events(AutoTree root) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type==SDL_EVENT_WINDOW_FOCUS_LOST) release_controls();
        if (e.type==SDL_EVENT_KEY_DOWN || e.type==SDL_EVENT_KEY_UP) {
            unsigned code=e.key.scancode;
            if (code<SDL_SCANCODE_COUNT) key[code]=e.type==SDL_EVENT_KEY_DOWN;
            if (code==SDL_SCANCODE_ESCAPE && e.type==SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                if (screen==PLAY) pause_play(root,tree_newmap());
                else if (screen==PAUSE) resume_play(root,tree_newmap());
            }
        }
    }
}
static void clock_tick(AutoTree root,AutoTree sender) {
    (void)sender;
    if (screen==VIDEO_ERROR) return;
    Uint64 now=SDL_GetTicks();
    if (screen==LOADING) {
        screen=relay_video_open(START_W,START_H) ? SETUP : VIDEO_ERROR;
        show_page(root);
        if (screen==VIDEO_ERROR) return;
    }
    consume_events(root);
    if (!last || now<last || now-last>200) { last=now;accumulator=0;release_controls(); }
    float elapsed=(float)(now-last)*.001f;last=now;
    if (screen==PLAY) {
        accumulator=fminf(.10f,accumulator+elapsed);
        int serial=arena.units[0].serial;
        if (first_press && now>pressed_until) first_press=0;
        for (int n=0;n<6 && accumulator>=1.f/60.f;++n) {
            Pilot input=stick;
            input.side+=(float)(key[SDL_SCANCODE_D]-key[SDL_SCANCODE_A]);
            input.ahead+=(float)(key[SDL_SCANCODE_W]-key[SDL_SCANCODE_S]);
            if (key[SDL_SCANCODE_LEFT] || key[SDL_SCANCODE_RIGHT])
                stick.yaw=remainderf(stick.yaw+.031f*(key[SDL_SCANCODE_RIGHT]-key[SDL_SCANCODE_LEFT]),2.f*PI_F);
            input.yaw=stick.yaw;
            input.fire=first_press || firing || key[SDL_SCANCODE_SPACE];
            unsigned fired=arena.player_shots;
            arena_tick(&arena,input,1.f/60.f);
            if (arena.player_shots!=fired) {
                first_press=0;
                if (arena.player_shots==1) { puts("RELAY first player pulse");fflush(stdout); }
            }
            accumulator-=1.f/60.f;
        }
        if (arena.units[0].serial!=serial) {
            release_controls();stick.yaw=0;stick.pitch=-.033f;
            AutoTree knob=ccd_ui_id(root,"relayKnob");knob.x=33;knob.y=33;
        }
        if (arena.finished) {
            printf("RELAY result %02d:%02d pulses=%u player-hit=%u bot-hit=%u\n",
                arena.teams[0],arena.teams[1],arena.player_shots,arena.player_hits,arena.bot_hits);
            fflush(stdout);release_controls();screen=RESULT;show_page(root);
        }
        if (screen==PLAY && now-hud_time>=85) { hud_time=now;refresh_hud(root); }
    }
    if ((width!=drawW || height!=drawH) && now-resize_time>=72) {
        float scale=fminf(1.5f,sqrtf(950000.f/((float)width*height)));
        int w=(int)ceilf(width*scale),h=(int)ceilf(height*scale);
        if (relay_video_resize(w,h)) { drawW=width;drawH=height; }
        resize_time=now;
    }
    if (screen==PLAY || now-frame_time>=126) {
        frame_time=now;
        if (relay_video_frame(&arena,stick.yaw,stick.pitch,screen!=SETUP)) fail_streak=0;
        else if (++fail_streak==30) {
            fprintf(stderr,"Relay video frame failed: %s\n",SDL_GetError());fflush(stderr);
            release_controls();screen=VIDEO_ERROR;show_page(root);
        }
    }
}
static AutoTree root_nodes(void) {
    AutoTree layers=tree_newarr();
    tree_array_append(layers,@{type:"sdl",id:"relaySDL",width:START_W,height:START_H});
    AutoTree marks=tree_newarr();
    AutoTree left=rect(0,0,6,2,"#E9FFF9");left.id="relayMarkLeft";
    AutoTree right=rect(0,0,6,2,"#E9FFF9");right.id="relayMarkRight";
    AutoTree up=rect(0,0,2,6,"#E9FFF9");up.id="relayMarkUp";
    AutoTree down=rect(0,0,2,6,"#E9FFF9");down.id="relayMarkDown";
    tree_array_append(marks,left);tree_array_append(marks,right);tree_array_append(marks,up);tree_array_append(marks,down);
    /* Keep crosshair and drag on the same receiving canvas so the overlay
       cannot intercept aim. Starting on the left still never rotates. */
    AutoTree aim=canvas("relayAim",marks,START_W,START_H);
    aim.accessibilityLabel="右侧滑动瞄准";
    tree_array_append(layers,aim);
    AutoTree hud=zstack(tree_newarr());hud.id="relayHUD";
    AutoTree overlay=zstack(tree_newarr());overlay.id="relayOverlay";
    tree_array_append(layers,hud);tree_array_append(layers,overlay);
    AutoTree view=zstack(layers);view.id="relayViewport";view.width=START_W;view.height=START_H;
    AutoTree slots=tree_newarr();tree_array_append(slots,view);
    AutoTree reader=@{type:"geometryReader",sub:slots,action:&layout};
    AutoTree safe=tree_newarr();tree_array_append(safe,reader);
    AutoTree base=tree_newarr();tree_array_append(base,@{type:"safeArea",sub:safe});
    tree_array_append(base,@{type:"timer",interval:1.0/60.0,repeats:1,action:&clock_tick});
    return component(base);
}
int main(void) {
    screen=LOADING;
    UIContainer w=ccd_ui_create();
    if (w<0) { fputs("Relay: CCDUI initialization failed\n",stderr);relay_video_close();return 1; }
    AutoTree root=root_nodes();
    show_page(root);
    ccd_ui_attach(w,root);
    ccd_ui_show(w,UIShowTypeEditorTab);
    int status=ccd_ui_start();
    relay_video_close();
    return status;
}
