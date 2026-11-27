#include <ccdui.h>
#include <ccduicomp.h>
#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "arena.h"
#include "render.h"

typedef void (*ActionFn)(AutoTree,AutoTree);
typedef enum { LOADING, SETUP, STARTING, PLAY, PAUSE, RESULT, VIDEO_ERROR } Screen;
enum { START_W=414,START_H=620,MARGIN=13,STICK=94,FIRE=70,FIRE_LEFT_SIZE=90,HEALTH_W=206 };
enum { FIRE_RIGHT=1,FIRE_LEFT=2 };
static const char *const difficulty_names[]={"练习","标准","挑战"};
static Arena arena;
static Unit previous[UNIT_MAX];
static Pilot stick;
static Screen screen;
static int next_count=10, next_goal=SCORE_DEFAULT, width=START_W,height=START_H,drawW,drawH,fail_streak;
static Difficulty next_mode=STANDARD;
static Uint64 last,frame_time,hud_time,resize_time,pressed_until,start_ns,last_present;
static unsigned frame_ms[64],work_ms[64],frames,submitted,missed;
static int last_total;
static int opened,requested_start,layout_seen;
static Uint64 begin_loading;
static int prior_cyan=-1,prior_coral=-1,prior_seconds=-1;
static char prior_status[100];
static int prior_fire=-1,prior_marker=-1,prior_health=-1,prior_trail=-1,looked_up;
static float accumulator,start_yaw,start_pitch;
static int looking,firing,first_press,reported_aim,reported_controls,key[SDL_SCANCODE_COUNT];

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
static AutoTree chip(const char *id,const char *title,int w,int h,double size,const char *bg,const char *fg) {
    AutoTree label=words(title,size,fg);
    label.id=id;label.width=w;label.height=h;label.colorbg=bg;label.cornerRadius=6;
    return label;
}
static AutoTree action(const char *id,const char *title,int w,const char *bg,const char *text_color,ActionFn fn) {
    /* CCDUI's ordinary button applies its large frame outside the tap target.
       buttonArea wraps the filled label; the full visible 44pt is hittable. */
    char label_id[48];
    snprintf(label_id,sizeof label_id,"%sLabel",id);
    int span=w<44 ? 44:w;
    AutoTree label=words(title,15,text_color);
    label.id=label_id;label.width=span;label.height=44;label.colorbg=bg;label.cornerRadius=8;
    AutoTree contents=tree_newarr();tree_array_append(contents,label);
    return @{type:"buttonArea",id:id,width:span,height:44,cornerRadius:8,sub:contents,action:fn};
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
    if (!looked_up && stick.pitch>.64f) {
        looked_up=1;printf("RELAY touch look upward pitch=%.3f\n",stick.pitch);fflush(stdout);
    }
    if (!reported_aim && fabsf((float)dx)>20.f) {
        reported_aim=1;
        printf("RELAY touch aim yaw=%.3f\n",stick.yaw);fflush(stdout);
    }
}
static void fire_tap_from(int source) {
    if (screen==PLAY && arena.units[0].hp>0) {
        first_press|=source;pressed_until=SDL_GetTicks()+280;
    }
}
static void fire_hold_from(int source,AutoTree sender) {
    if (screen!=PLAY || arena.units[0].hp<=0) { firing&=~source;return; }
    if ((double)sender.releaseTracking!=0.) {
        if (!phase_is(sender,"began")) { firing&=~source;return; }
        firing|=source;
    } else firing&=~source;
    fire_tap_from(source);
}
static void fire_tap_right(AutoTree root,AutoTree sender) { (void)root;(void)sender;fire_tap_from(FIRE_RIGHT); }
static void fire_tap_left(AutoTree root,AutoTree sender) { (void)root;(void)sender;fire_tap_from(FIRE_LEFT); }
static void fire_hold_right(AutoTree root,AutoTree sender) { (void)root;fire_hold_from(FIRE_RIGHT,sender); }
static void fire_hold_left(AutoTree root,AutoTree sender) { (void)root;fire_hold_from(FIRE_LEFT,sender); }
static AutoTree move_control(void) {
    AutoTree shapes=tree_newarr();
    AutoTree base=ellipse(2,2,90,90,"#14212A");base.opacity=.78;base.stroke="#B8D2D6";base.lineWidth=1.2;
    AutoTree inset=ellipse(13,13,68,68,"#00000000");inset.stroke="#667A80";inset.lineWidth=.7;inset.opacity=.7;
    AutoTree thumb=ellipse(33,33,28,28,"#B4D9D5");thumb.id="relayKnob";thumb.stroke="#DCECE7";thumb.lineWidth=1;
    tree_array_append(shapes,base);tree_array_append(shapes,inset);tree_array_append(shapes,thumb);
    AutoTree node=canvas("relayMove",shapes,STICK,STICK);
    node.accessibilityLabel="移动摇杆";
    AutoTree g=tree_newarr();tree_array_append(g,drag(1,&move_pad));node.gestures=g;
    return node;
}
static AutoTree fire_control(int left) {
    const int span=left?FIRE_LEFT_SIZE:FIRE;
    const double scale=(double)span/FIRE;
    AutoTree s=tree_newarr(),g=tree_newarr();
    AutoTree disk=ellipse(2*scale,2*scale,66*scale,66*scale,"#583D35");
    disk.opacity=.88;disk.stroke="#F0B886";disk.lineWidth=1.4;disk.id=left ? "relayFireLeftDisk" : "relayFireDisk";
    tree_array_append(s,disk);
    AutoTree rim=ellipse(8*scale,8*scale,54*scale,54*scale,"#00000000");rim.stroke="#B68E69";rim.lineWidth=.6;
    tree_array_append(s,rim);
    AutoTree icon=@{type:"drawPath",fill:"#FFE9D1",sub:json_tree(
        "[{\"type\":\"move\",\"x\":34,\"y\":17},{\"type\":\"lineTo\",\"x\":23,\"y\":37},{\"type\":\"lineTo\",\"x\":34,\"y\":37},{\"type\":\"lineTo\",\"x\":30,\"y\":53},{\"type\":\"lineTo\",\"x\":47,\"y\":31},{\"type\":\"lineTo\",\"x\":36,\"y\":31},{\"type\":\"close\"}]")};
    icon.x=(span-FIRE)*.5;icon.y=(span-FIRE)*.5;
    tree_array_append(s,icon);
    if (left) {
        tree_array_append(g,@{type:"tapGesture",count:1,action:&fire_tap_left});
        tree_array_append(g,@{type:"longPressGesture",duration:.19,recognitionDelay:.04,
            reportsRelease:1,maximumDistance:22,action:&fire_hold_left});
    } else {
        tree_array_append(g,@{type:"tapGesture",count:1,action:&fire_tap_right});
        tree_array_append(g,@{type:"longPressGesture",duration:.19,recognitionDelay:.04,
            reportsRelease:1,maximumDistance:22,action:&fire_hold_right});
    }
    AutoTree node=canvas(left ? "relayFireLeft" : "relayFire",s,span,span);
    node.accessibilityLabel=left ? "左侧开火" : "开火";node.gestures=g;
    return node;
}
static void show_page(AutoTree root);
static void enter_play(AutoTree root,AutoTree sender) {
    (void)sender;
    if (screen!=SETUP && screen!=RESULT) return;
    start_ns=SDL_GetTicksNS();
    screen=STARTING;requested_start=1;
    release_controls();stick.yaw=0;stick.pitch=-.033f;
    show_page(root);
}
static void prepare_match(void) {
    arena_begin(&arena,next_count,next_goal,next_mode,(uint32_t)SDL_GetTicksNS());
    memcpy(previous,arena.units,sizeof previous);
    reported_aim=reported_controls=looked_up=0;last_total=0;
    accumulator=0;last=0;hud_time=0;last_present=0;
    frames=submitted=missed=0;
    memset(frame_ms,0,sizeof frame_ms);memset(work_ms,0,sizeof work_ms);
    printf("RELAY match %dv%d difficulty=%s bots=%d\n",arena.per_team,arena.per_team,difficulty_names[arena.mode],
        arena.per_team*2-1);fflush(stdout);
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
static void retry_video(AutoTree root,AutoTree sender) {
    (void)sender;
    if (screen!=VIDEO_ERROR) return;
    relay_video_close();
    opened=0;fail_streak=0;drawW=0;drawH=0;
    begin_loading=SDL_GetTicks();screen=LOADING;show_page(root);
}
static void setup_values(AutoTree root) {
    char caption[100];
    snprintf(caption,sizeof caption,"%d 对 %d   ·   %d 名人机",next_count,next_count,2*next_count-1);
    ccd_ui_id(root,"relaySizeReadout").text=caption;
    snprintf(caption,sizeof caption,"先到 %d 击杀",next_goal);
    ccd_ui_id(root,"relayGoalReadout").text=caption;
    static char ids[][18]={"relayEasyLabel","relayNormalLabel","relayHardLabel"};
    for (int i=0;i<MODE_COUNT;++i) {
        AutoTree item=ccd_ui_id(root,ids[i]);
        item.colorbg=i==(int)next_mode ? "#91F0DB" : "#294256";
        item.color=i==(int)next_mode ? "#10283B" : "#DBEDF5";
    }
}
static void minus_count(AutoTree root,AutoTree sender) { (void)sender;if (screen==SETUP && next_count>1) { --next_count;setup_values(root); } }
static void plus_count(AutoTree root,AutoTree sender) { (void)sender;if (screen==SETUP && next_count<TEAM_MAX) { ++next_count;setup_values(root); } }
static void goal_changed(AutoTree root,AutoTree sender) {
    if (screen!=SETUP) return;
    const char *text=(const char *)sender.text;
    if (!text || !*text) return;
    int value=0;
    for (const char *p=text;*p;++p) {
        if (*p<'0' || *p>'9') return;
        value=value*10+(*p-'0');
        if (value>999) { value=999;sender.text="999";break; }
    }
    if (value<1) { value=1;sender.text="1"; }
    next_goal=value;setup_values(root);
}
static void easy(AutoTree root,AutoTree sender) { (void)sender;if (screen==SETUP) { next_mode=TRAINING;setup_values(root); } }
static void normal(AutoTree root,AutoTree sender) { (void)sender;if (screen==SETUP) { next_mode=STANDARD;setup_values(root); } }
static void hard(AutoTree root,AutoTree sender) { (void)sender;if (screen==SETUP) { next_mode=VETERAN;setup_values(root); } }

static AutoTree match_hud(void) {
    AutoTree header=tree_newarr(),contents=tree_newarr(),text_plate=tree_newarr();
    AutoTree points=tree_newarr();
    tree_array_append(points,chip("relayCyan","你 · 青队 00",94,26,13,"#173733","#B8F0D9"));
    tree_array_append(points,chip("relayClock","4:00",46,26,14,"#192229","#E6ECE8"));
    tree_array_append(points,chip("relayCoral","00 珊队",64,26,13,"#482D29","#FFD6BA"));
    AutoTree tally=hstack(points);tally.spacing=4;
    AutoTree meta=chip("relayStatus","",HEALTH_W,22,12,"#1A252B","#DCE8E6");
    AutoTree hp=tree_newarr();
    AutoTree base=rect(0,0,HEALTH_W,9,"#1A252B"),trail=rect(2,2,HEALTH_W-4,5,"#F6D18B");
    trail.id="relayHealthTrail";
    AutoTree health=rect(2,2,HEALTH_W-4,5,"#62DDAD");health.id="relayHealth";
    tree_array_append(hp,base);tree_array_append(hp,trail);tree_array_append(hp,health);
    tree_array_append(text_plate,tally);tree_array_append(text_plate,meta);
    tree_array_append(text_plate,canvas("relayHealthBar",hp,HEALTH_W,9));
    AutoTree scores=vstack(text_plate);scores.spacing=4;
    tree_array_append(header,scores);tree_array_append(header,spacer());
    tree_array_append(header,action("relayPause","暂停",58,"#19262D","#D6E4DE",&pause_play));
    AutoTree head=hstack(header);head.height=65;head.id="relayHead";
    AutoTree joystick=anchored("relayMoveInset","topRight",move_control());
    joystick.width=STICK+18;joystick.height=STICK+16;
    tree_array_append(contents,anchored("relayTopAnchor","top",head));
    tree_array_append(contents,anchored("relayMoveAnchor","bottomLeft",joystick));
    tree_array_append(contents,anchored("relayBottomAnchor","bottomRight",fire_control(0)));
    tree_array_append(contents,anchored("relayLeftAnchor","left",fire_control(1)));
    return contents;
}
static char mark_ids[][16]={"relayMarkLeft","relayMarkRight","relayMarkUp","relayMarkDown"};
static void set_marker(AutoTree root,int marker) {
    if (marker==prior_marker) return;
    prior_marker=marker;
    for (int i=0;i<4;++i) ccd_ui_id(root,mark_ids[i]).opacity=marker==0;
    ccd_ui_id(root,"relayHitCross").opacity=marker!=0;
    ccd_ui_id(root,"relayHitCross").fill=marker==2?"#FFB96C":"#FFFFFF";
    AutoTree confirm=ccd_ui_id(root,"relayConfirm");confirm.opacity=marker==2 ? 1 : 0;
    ccd_ui_id(root,"relayConfirmText").opacity=marker==2 ? 1 : 0;
}
static void fit(AutoTree root) {
    AutoTree layers=ccd_ui_id(root,"relayViewport");layers.width=width;layers.height=height;
    AutoTree draw=ccd_ui_id(root,"relaySDL");draw.width=width;draw.height=height;
    AutoTree pad=ccd_ui_id(root,"relayAim");pad.width=width;pad.height=height;
    for (int i=0;i<4;++i) {
        static const int dx[]={-10,4,-1,-1},dy[]={-1,-1,-10,4};
        AutoTree s=ccd_ui_id(root,mark_ids[i]);s.x=width*.5+dx[i];s.y=height*.5+dy[i];
    }
    AutoTree hit=ccd_ui_id(root,"relayHitCross");hit.x=width*.5;hit.y=height*.5;
    AutoTree confirm=ccd_ui_id(root,"relayConfirm");confirm.x=width*.5-44;confirm.y=height*.5+31;
    AutoTree confirmText=ccd_ui_id(root,"relayConfirmText");confirmText.x=width*.5-29;confirmText.y=height*.5+35;
    int hud_w=width>2*MARGIN ? width-2*MARGIN : 1,hud_h=height>2*MARGIN ? height-2*MARGIN : 1;
    AutoTree hud=ccd_ui_id(root,"relayHUD");hud.width=hud_w;hud.height=hud_h;
    if (screen==PLAY) {
        AutoTree top=ccd_ui_id(root,"relayTopAnchor");top.width=hud_w;top.height=hud_h;
        AutoTree bot=ccd_ui_id(root,"relayBottomAnchor");bot.width=hud_w;bot.height=hud_h;
        AutoTree move=ccd_ui_id(root,"relayMoveAnchor");move.width=hud_w;move.height=hud_h;
        AutoTree left=ccd_ui_id(root,"relayLeftAnchor");left.width=hud_w;left.height=hud_h;
        ccd_ui_id(root,"relayHead").width=hud_w;
    }
    AutoTree overlay=ccd_ui_id(root,"relayOverlay");overlay.width=width;overlay.height=height;
    if (screen!=PLAY) {
        AutoTree shade=ccd_ui_id(root,"relayShade");shade.width=width;shade.height=height;
        AutoTree shade_rect=ccd_ui_id(root,"relayShadeRect");shade_rect.width=width;shade_rect.height=height;
        int panel_w=width>352 ? 332 : width-18;
        int target_h=screen==SETUP || screen==STARTING ? 430 : screen==RESULT ? 306 : screen==PAUSE ? 256 : 292;
        AutoTree scroll=ccd_ui_id(root,"relayCardScroll");
        scroll.width=panel_w;scroll.height=height-16<target_h ? height-16 : target_h;
        ccd_ui_id(root,"relayMenuCard").width=panel_w;
    }
}
static void show_page(AutoTree root) {
    AutoTree overlay=ccd_ui_id(root,"relayOverlay"),hud=ccd_ui_id(root,"relayHUD"),page=tree_newarr();
    AutoTree aim=ccd_ui_id(root,"relayAim");
    AutoTree gs=tree_newarr();
    if (screen==PLAY) tree_array_append(gs,drag(1,&look_pad));
    aim.gestures=gs;
    aim.opacity=screen==PLAY ? 1 : 0;
    for (int i=0;i<4;++i) ccd_ui_id(root,mark_ids[i]).opacity=screen==PLAY ? 1 : 0;
    ccd_ui_id(root,"relayConfirm").opacity=0;ccd_ui_id(root,"relayConfirmText").opacity=0;
    ccd_ui_id(root,"relayHitCross").opacity=0;
    if (screen==PLAY) {
        hud.sub=match_hud();overlay.sub=page;fit(root);
        prior_cyan=prior_coral=prior_seconds=-1;prior_status[0]=0;
        prior_fire=prior_marker=prior_health=prior_trail=-1;
        return;
    }
    hud.sub=tree_newarr();
    AutoTree shadeBits=tree_newarr();
    AutoTree shadePaint=rect(0,0,width,height,"#101C20");shadePaint.id="relayShadeRect";
    shadePaint.opacity=screen==LOADING || screen==VIDEO_ERROR ? 1 : .36;
    tree_array_append(shadeBits,shadePaint);
    AutoTree shade=canvas("relayShade",shadeBits,width,height);
    tree_array_append(page,shade);
    AutoTree body=tree_newarr();
    tree_array_append(body,chip("relayVenue","TIDE RELAY   /   STORMDECK",232,25,12,"#26342F","#C9DEC9"));
    tree_array_append(body,words("潮汐中继",37,"#F5F4EB"));
    if (screen==SETUP || screen==STARTING) {
        tree_array_append(body,words("你 · 青队  /  对手 · 珊队",14,"#C2E7D4"));
        AutoTree readout=words("",17,"#EDF8FC");readout.id="relaySizeReadout";
        AutoTree sizes=tree_newarr();
        tree_array_append(sizes,action("relayMinus","−",42,"#294256","#E5F3F7",&minus_count));
        tree_array_append(sizes,readout);
        tree_array_append(sizes,action("relayPlus","＋",42,"#294256","#E5F3F7",&plus_count));
        AutoTree size_row=hstack(sizes);size_row.spacing=9;
        tree_array_append(body,size_row);
        char goal_text[16];snprintf(goal_text,sizeof goal_text,"%d",next_goal);
        AutoTree goal_label=words("击杀目标",14,"#C2E7D4");
        AutoTree goal_entry=input("1–999");goal_entry.id="relayGoalInput";
        goal_entry.text=goal_text;goal_entry.width=100;goal_entry.height=42;
        goal_entry.fontSize=18;goal_entry.color="#EDF8FC";goal_entry.colorbg="#294256";
        goal_entry.cornerRadius=8;goal_entry.action=&goal_changed;
        AutoTree goal_readout=words("",14,"#EDF8FC");goal_readout.id="relayGoalReadout";
        AutoTree goal_row=tree_newarr();tree_array_append(goal_row,goal_label);
        tree_array_append(goal_row,goal_entry);tree_array_append(goal_row,goal_readout);
        AutoTree goal_options=hstack(goal_row);goal_options.spacing=9;
        tree_array_append(body,goal_options);
        AutoTree modes=tree_newarr();
        tree_array_append(modes,action("relayEasy","练习",66,"#294256","#DBEDF5",&easy));
        tree_array_append(modes,action("relayNormal","标准",66,"#294256","#DBEDF5",&normal));
        tree_array_append(modes,action("relayHard","挑战",66,"#294256","#DBEDF5",&hard));
        AutoTree options=hstack(modes);options.spacing=10;
        tree_array_append(body,options);
        if (screen==STARTING) tree_array_append(body,chip("relayDeploying","正在进入对战…",218,44,15,"#28483D","#BEE3D0"));
        else tree_array_append(body,action("relayStart","开始对战",220,"#B8D8BD","#172920",&enter_play));
        tree_array_append(body,words("左摇杆移动   /   右侧拖动瞄准",12,"#C8D3CD"));
        tree_array_append(body,words("左侧或右下开火   /   先到设定击杀数或四分钟决胜",12,"#C8D3CD"));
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
        tree_array_append(body,action("relayRetry","重试",218,"#91F0DB","#132C41",&retry_video));
    } else {
        tree_array_append(body,words("正在接入中继站…",16,"#BEE6EC"));
    }
    AutoTree card=vstack(body);card.spacing=screen==SETUP || screen==STARTING ? 9 : 13;
    card.id="relayMenuCard";card.width=332;card.colorbg="#161F22";card.cornerRadius=17;
    card.paddingTop=16;card.paddingBottom=16;
    AutoTree cards=tree_newarr();tree_array_append(cards,card);
    tree_array_append(page,@{type:"vscroll",id:"relayCardScroll",sub:cards});
    overlay.sub=page;fit(root);
    if (screen==SETUP || screen==STARTING) setup_values(root);
}
static void layout(AutoTree root,AutoTree sender) {
    double w=(double)sender.measuredWidth,h=(double)sender.measuredHeight;
    if (!(w>=100. && h>=100. && w<=4096. && h<=4096.)) return;
    layout_seen=1;
    if ((int)w==width && (int)h==height) return;
    width=(int)w;height=(int)h;
    resize_time=SDL_GetTicks();fit(root);
}
static void refresh_hud(AutoTree root) {
    char digits[32],detail[100];
    int seconds=(int)ceilf(arena.left);
    if (arena.teams[0]!=prior_cyan) {
        prior_cyan=arena.teams[0];snprintf(digits,sizeof digits,"你 · 青队 %02d",prior_cyan);
        ccd_ui_id(root,"relayCyan").text=digits;
    }
    if (arena.teams[1]!=prior_coral) {
        prior_coral=arena.teams[1];snprintf(digits,sizeof digits,"%02d 珊队",prior_coral);
        ccd_ui_id(root,"relayCoral").text=digits;
    }
    if (seconds!=prior_seconds) {
        prior_seconds=seconds;snprintf(digits,sizeof digits,"%d:%02d",seconds/60,seconds%60);
        ccd_ui_id(root,"relayClock").text=digits;
    }
    Unit *u=&arena.units[0];
    if (u->hp<=0) snprintf(detail,sizeof detail," %.1f 秒后重新接入   ·   %dv%d ",u->spawn,arena.per_team,arena.per_team);
    else {
        const char *note=u->hp<=25.f ? " · 危险" : u->shield>0 ? " · 保护" : "";
        snprintf(detail,sizeof detail,"生命 %d · 能量 %d%% · %dv%d%s",
            (int)ceilf(u->hp),(int)u->energy,arena.per_team,arena.per_team,note);
    }
    if (strcmp(detail,prior_status)) { ccd_ui_id(root,"relayStatus").text=detail;strcpy(prior_status,detail); }
    int hp=(int)ceilf(u->hp),trail=(int)ceilf(u->hp>0?u->display_hp:0);
    if (prior_health!=hp) {
        prior_health=hp;AutoTree bar=ccd_ui_id(root,"relayHealth");
        bar.width=(HEALTH_W-4)*hp*.01;bar.fill=hp<=25?"#FF514F":hp<=50?"#F4BD66":"#62DDAD";
    }
    if (prior_trail!=trail) {
        prior_trail=trail;ccd_ui_id(root,"relayHealthTrail").width=(HEALTH_W-4)*trail*.01;
    }
    int active=(firing|first_press);
    if (active!=prior_fire) {
        ccd_ui_id(root,"relayFireDisk").fill=active&FIRE_RIGHT ? "#A5654B" : "#583D35";
        ccd_ui_id(root,"relayFireLeftDisk").fill=active&FIRE_LEFT ? "#A5654B" : "#583D35";
        prior_fire=active;
    }
    set_marker(root,arena.confirmed>0 ? 2 : arena.feedback>0 && arena.last_hit ? 1 : 0);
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
static unsigned bucket(Uint64 ns) {
    Uint64 ms=(ns+500000u)/1000000u;
    return (unsigned)(ms>63u?63u:ms);
}
static unsigned p95(const unsigned *hist,unsigned sample_count) {
    unsigned count=0,cutoff=(sample_count*95u+99u)/100u;
    for (unsigned i=0;i<64;++i) { count+=hist[i];if (count>=cutoff) return i; }
    return 63;
}
static void frame_stats(Uint64 began,Uint64 ended,int result) {
    ++frames;missed+=(result!=RELAY_FRAME_READY);
    if (result==RELAY_FRAME_READY) {
        if (last_present) ++frame_ms[bucket(ended-last_present)];
        ++work_ms[bucket(ended-began)];++submitted;last_present=ended;
    }
    if (frames<180) return;
    printf("RELAY pacing submissions=%u attempts=%u skipped=%u gap-p95-ms=%u frame-cpu-p95-ms=%u\n",
           submitted,frames,missed,p95(frame_ms,submitted>1?submitted-1:1),p95(work_ms,submitted?submitted:1));
    fflush(stdout);
    frames=submitted=missed=0;
    memset(frame_ms,0,sizeof frame_ms);memset(work_ms,0,sizeof work_ms);
}
static void render_size(int *w,int *h) {
    const float scale=fminf(1.75f,sqrtf(1550000.f/((float)width*height)));
    *w=(int)ceilf(width*scale);*h=(int)ceilf(height*scale);
}
static void clock_tick(AutoTree root,AutoTree sender) {
    (void)sender;
    if (screen==VIDEO_ERROR) return;
    Uint64 now=SDL_GetTicks();
    if (!opened && screen==LOADING) {
        if (!layout_seen && now-begin_loading<240) return;
        arena_prepare();
        int w,h;render_size(&w,&h);
        if (!relay_video_open(w,h)) { screen=VIDEO_ERROR;show_page(root);return; }
        opened=1;drawW=width;drawH=height;
    }
    if (screen==STARTING && requested_start) {
        requested_start=0;
        prepare_match();
    }
    consume_events(root);
    if (!last) last=now;
    else if (now<last || now-last>1000) { last=now;accumulator=0;release_controls(); }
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
            memcpy(previous,arena.units,sizeof previous);
            arena_tick(&arena,input,1.f/60.f);
            if (arena.player_shots!=fired) {
                const int source=(firing|first_press)&~reported_controls;
                if (source&FIRE_LEFT) puts("RELAY input left fire confirmed");
                if (source&FIRE_RIGHT) puts("RELAY input right fire confirmed");
                if (source) { reported_controls|=source;fflush(stdout); }
                first_press=0;
                if (arena.player_shots==1) { puts("RELAY first player pulse");fflush(stdout); }
            }
            accumulator-=1.f/60.f;
        }
        if (arena.units[0].serial!=serial) {
            release_controls();stick.yaw=0;stick.pitch=-.033f;
            AutoTree knob=ccd_ui_id(root,"relayKnob");knob.x=33;knob.y=33;
        }
        int total=arena.teams[0]+arena.teams[1];
        if (total!=last_total) {
            if (!last_total || arena.confirmed>0.f)
                printf("RELAY elimination score=%02d:%02d player=%u\n",arena.teams[0],arena.teams[1],arena.player_points);
            last_total=total;
        }
        if (arena.finished && arena.finish_age>=(arena.confirmed>0.f?1.45f:.65f)) {
            printf("RELAY result %02d:%02d pulses=%u player-hit=%u bot-hit=%u\n",
                arena.teams[0],arena.teams[1],arena.player_shots,arena.player_hits,arena.bot_hits);
            fflush(stdout);release_controls();screen=RESULT;show_page(root);
        }
        if (screen==PLAY && now-hud_time>=85) { hud_time=now;refresh_hud(root); }
    }
    if ((width!=drawW || height!=drawH) && now-resize_time>=145) {
        int w,h;render_size(&w,&h);
        if (relay_video_resize(w,h)) { drawW=width;drawH=height; }
        resize_time=now;
    }
    if (screen==PLAY || screen==STARTING || screen==LOADING || now-frame_time>=82) {
        frame_time=now;
        Uint64 frame_begin=SDL_GetTicksNS();
        float alpha=screen==PLAY?relay_clamp(0.f,accumulator*60.f,1.f):1.f;
        int result=relay_video_frame(&arena,previous,alpha,stick.yaw,stick.pitch,
            screen==PLAY || screen==PAUSE || screen==RESULT || screen==STARTING);
        Uint64 frame_end=SDL_GetTicksNS();
        if (screen==PLAY) frame_stats(frame_begin,frame_end,result);
        if (result==RELAY_FRAME_READY) {
            fail_streak=0;
            if (screen==LOADING) { screen=SETUP;show_page(root); }
            else if (screen==STARTING) {
                printf("RELAY start tap-to-first-submitted-frame-ms=%.1f\n",(double)(frame_end-start_ns)/1000000.);
                fflush(stdout);
                screen=PLAY;last=0;show_page(root);refresh_hud(root);
            }
        } else if ((result==RELAY_FRAME_ERROR && ++fail_streak>=12) ||
                   (screen==STARTING && frame_end-start_ns>2000000000u)) {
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
    AutoTree hit=@{type:"drawPath",id:"relayHitCross",fill:"#FFFFFF",opacity:0,sub:json_tree(
        "[{\"type\":\"move\",\"x\":-13,\"y\":-10},{\"type\":\"lineTo\",\"x\":-10,\"y\":-13},{\"type\":\"lineTo\",\"x\":-4,\"y\":-7},{\"type\":\"lineTo\",\"x\":-7,\"y\":-4},{\"type\":\"close\"},"
        "{\"type\":\"move\",\"x\":10,\"y\":-13},{\"type\":\"lineTo\",\"x\":13,\"y\":-10},{\"type\":\"lineTo\",\"x\":7,\"y\":-4},{\"type\":\"lineTo\",\"x\":4,\"y\":-7},{\"type\":\"close\"},"
        "{\"type\":\"move\",\"x\":-10,\"y\":13},{\"type\":\"lineTo\",\"x\":-13,\"y\":10},{\"type\":\"lineTo\",\"x\":-7,\"y\":4},{\"type\":\"lineTo\",\"x\":-4,\"y\":7},{\"type\":\"close\"},"
        "{\"type\":\"move\",\"x\":13,\"y\":10},{\"type\":\"lineTo\",\"x\":10,\"y\":13},{\"type\":\"lineTo\",\"x\":4,\"y\":7},{\"type\":\"lineTo\",\"x\":7,\"y\":4},{\"type\":\"close\"}]")};
    AutoTree badge=@{type:"drawRect",id:"relayConfirm",fill:"#282321",stroke:"#FFB96C",
        lineWidth:1,opacity:0,width:88,height:30,radius:7};
    AutoTree message=@{type:"drawText",id:"relayConfirmText",text:"击败 +1",color:"#FFE1AD",fontSize:15,opacity:0};
    tree_array_append(marks,hit);
    tree_array_append(marks,badge);
    tree_array_append(marks,message);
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
    begin_loading=SDL_GetTicks();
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
