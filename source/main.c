#include <3ds.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <math.h>
#include <citro2d.h>
// forward declarations (functions defined later in this file are called
// earlier; without these the ARM compiler reports implicit declarations)
static float mapFloorY(void)
;
static float mapEyeY(void)
;
static float elevatorTopY(void)
;
static int   elevatorDocked(void);
static int   elevatorParkAt(float t);
static int   elevRoomIndex(void);
static void loadCustom(void)
;
static void saveCustom(void)
;
static void drawTheaterFaces(void);
static void drawBirthdayFaces(void);
static void drawRecCenterFaces(void);
static void drawElevatorFaces(void)
;
static void drawWorldOverlay(void)
;
static void drawText(const char* s, float x, float y, float scale, u32 color, bool center)
;
static void addPaintballArena(void);
static void addDodgeballGym(void);
static void markFirstRunSeen(void);
#include "player_model.h"
#include "face_images.h"
#include "hand_model.h"
#include "pen_model.h"
#include "room_model.h"
#include "colliders.h"
#include "backrooms_model.h"
#include "backrooms_colliders.h"
#include "backrooms_nav.h"
#include "goblin_model.h"
#include "sword_model.h"
#include "pbgun_model.h"
#include "center_model.h"
// ---------------- music (csnd, looped PCM8 embedded via bin2o) ----------------
// data/menu.bin + data/game.bin become menu_bin/menu_bin_size etc. (bin2o),
// so the tracks are part of the .elf/.cia and always playable.
#include "menu_bin.h"
#include "game_bin.h"
#include "menu_top_bin.h"
#include "menu_bottom_bin.h"
#include "menu_start_bin.h"
#include "menu_accounts_bin.h"
#include "menu_hud_bin.h"
#include "join_bin.h"
static u8* musicMenuData = NULL;   // linear-allocated PCM16 samples
static u8* musicGameData = NULL;
static u32 musicMenuSize = 0;
static u32 musicGameSize = 0;
static bool musicInited = false;
static u32 musicMenuCh = 0;
static u32 musicGameCh = 1;
static u32 musicSfxCh = 2;
      // extra free channel for short SFX (join sound)
static u8* joinSfxData = NULL;
  // linear-allocated PCM16 join-room sample
static u32 joinSfxSize = 0;
// play the Rec Room "join room" sound once (embedded join.bin via bin2o)
static void playJoinSound(void)
{
    if(!musicInited) return;
    if(!joinSfxData || joinSfxSize == 0) return;
    CSND_SetPlayState(musicSfxCh, 0);
    csndPlaySound(musicSfxCh, SOUND_FORMAT_16BIT | SOUND_ONE_SHOT | SOUND_ENABLE,
                  22050, 0.9f, 0.5f,
                  joinSfxData, joinSfxData, joinSfxSize);
}// pick the lowest free CSND channels (bypasses channels the system took)
static void musicPickChannels(void){
    u32 taken = 0;
    if(musicGameData) taken |= (1 << musicGameCh);
    u32 ch = 0;
    for(ch = 0; ch < 16; ch++){
        if((csndChannels & (1 << ch)) && !(taken & (1 << ch))){
            musicMenuCh = ch;
            break;
        }
    }
    for(ch = musicMenuCh + 1; ch < 16; ch++){
        if((csndChannels & (1 << ch))){
            musicGameCh = ch;
            break;
        }
    }
}
static void musicInit(void){
    if(musicInited) return;
    if(csndInit() != 0) return;
    // csndChannels is set by csndInit(); channels 0/1 are ours unless blocked
    u32 msz = (u32)(menu_bin_end - menu_bin);
    u32 gsz = (u32)(game_bin_end - game_bin);
    bool loadedAny = false;
    if(msz > 0 && msz <= 0x400000){
        void* buf = linearAlloc(msz + 4);
        if(buf){
            memcpy(buf, menu_bin, msz);
            musicMenuData = (u8*)buf;
            musicMenuSize = msz;
            loadedAny = true;
        }
    }
    if(gsz > 0 && gsz <= 0x400000){
        void* buf = linearAlloc(gsz + 4);
        if(buf){
            memcpy(buf, game_bin, gsz);
            musicGameData = (u8*)buf;
            musicGameSize = gsz;
            loadedAny = true;
        }
    }
    u32 jsz = (u32)(join_bin_end - join_bin);
    if(jsz > 0 && jsz <= 0x200000){
        void* buf = linearAlloc(jsz + 4);
        if(buf){
            memcpy(buf, join_bin, jsz);
            joinSfxData = (u8*)buf;
            joinSfxSize = jsz;
        }
    }
    if(loadedAny){
        // CSND reads the buffers via DMA: flush the CPU cache so the DMA
        // sees the samples we just wrote (otherwise stale/garbage audio)
        if(musicMenuData && musicMenuSize > 0)
            CSND_FlushDataCache(musicMenuData, musicMenuSize);
        if(musicGameData && musicGameSize > 0)
            CSND_FlushDataCache(musicGameData, musicGameSize);
        if(joinSfxData && joinSfxSize > 0)
            CSND_FlushDataCache(joinSfxData, joinSfxSize);
        musicPickChannels();
    }
    musicInited = true;
}
static void musicPlayMenu(void){
    if(!musicInited || !musicMenuData) return;
    CSND_SetPlayState(musicMenuCh, 0);
    csndPlaySound(musicMenuCh, SOUND_FORMAT_16BIT | SOUND_REPEAT | SOUND_ENABLE,
                  22050, 0.9f, 0.5f,
                  musicMenuData, musicMenuData, musicMenuSize);
}
static void musicPlayGame(void){
    if(!musicInited) return;
    CSND_SetPlayState(musicMenuCh, 0); // stop menu track
    if(!musicGameData) return;
    CSND_SetPlayState(musicGameCh, 0);
    csndPlaySound(musicGameCh, SOUND_FORMAT_16BIT | SOUND_REPEAT | SOUND_ENABLE,
                  22050, 0.9f, 0.5f,
                  musicGameData, musicGameData, musicGameSize);
}
static void musicStopAll(void){
    if(!musicInited) return;
    CSND_SetPlayState(musicMenuCh, 0);
    CSND_SetPlayState(musicGameCh, 0);
}
// ---------------- end music ----------------
// ---------------- menu images (swizzled "RGBA8" 512x256 via bin2o) ----------------
// The menu art is stored as 512x256 GPU_RGBA8 data: 8x8 tiles in block order
// (row-major pixels inside a tile), PICA200 channel order A,B,G,R per pixel.
// Top logo occupies 400x240, all bottom-screen arts 320x240.
#define MENU_TEX_W 512
#define MENU_TEX_H 256
extern const u8 menu_top_bin[];
extern const u8 menu_top_bin_end[];
extern const u8 menu_bottom_bin[];
extern const u8 menu_bottom_bin_end[];
extern const u8 menu_start_bin[];
extern const u8 menu_start_bin_end[];
extern const u8 menu_accounts_bin[];
extern const u8 menu_accounts_bin_end[];
extern const u8 menu_hud_bin[];
extern const u8 menu_hud_bin_end[];
#define MIMG_TOP      0   
// REC ROOM logo art (top screen)
#define MIMG_MAIN     1   
// old bottom menu: two strips PLAY / LOGIN ACCOUNT
#define MIMG_START    2   
// first screen: avatar silhouette + two buttons
#define MIMG_ACCOUNTS 3   
// account picker: one big white panel
#define MIMG_HUD      4   
// in-game HUD background (Rec Room orange logo wallpaper)
#define MENU_IMG_COUNT 5
static C3D_Tex menuTex[MENU_IMG_COUNT];
static bool menuTexReady = false;
// sub-texture for the used part of the 512x256 canvas (full UV = whole canvas)
static Tex3DS_SubTexture menuSub[MENU_IMG_COUNT];
static C2D_Image menuImg[MENU_IMG_COUNT];
static void menuImagesInit(void)
{
    if(menuTexReady) return;
    const u8* files[MENU_IMG_COUNT]  = {
 menu_top_bin, menu_bottom_bin,
                                         menu_start_bin, menu_accounts_bin, menu_hud_bin }
;
    const u8* filesEnd[MENU_IMG_COUNT] = {
 menu_top_bin_end, menu_bottom_bin_end,
                                           menu_start_bin_end, menu_accounts_bin_end, menu_hud_bin_end }
;
    // visible art size in the canvas (UV-scaled to the screen later)
    int artW[MENU_IMG_COUNT] = {
 400, 320, 320, 320, 320 }
;
    int artH[MENU_IMG_COUNT] = {
 240, 240, 240, 240, 240 }
;
    int i;
    for(i = 0;
 i < MENU_IMG_COUNT;
 i++){
        size_t sz = (size_t)(filesEnd[i] - files[i]);
        if(sz < MENU_TEX_W * MENU_TEX_H * 4) continue;
        C3D_TexInit(&menuTex[i], MENU_TEX_W, MENU_TEX_H, GPU_RGBA8);
        if(!menuTex[i].data) continue;
        C3D_TexUpload(&menuTex[i], files[i]);
   // raw copy, data already swizzled
        C3D_TexFlush(&menuTex[i]);
        C3D_TexSetFilter(&menuTex[i], GPU_LINEAR, GPU_LINEAR);
        C3D_TexSetWrap(&menuTex[i], GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
        // field order: width, height, left, top, right, bottom
        // top >= bottom => not rotated; v=1.0 (texel row 0) is the top of the
        // art, matching tex3ds: top=1.0, bottom=1-artH/H
        menuSub[i] = (Tex3DS_SubTexture){
            (u16)artW[i], (u16)artH[i],
            0.0f, 1.0f,
            (float)artW[i] / MENU_TEX_W, 1.0f - (float)artH[i] / MENU_TEX_H
        }
;
        menuImg[i].tex = &menuTex[i];
        menuImg[i].subtex = &menuSub[i];
    }
    menuTexReady = true;
}
// draw the art stretched over the whole target (see MIMG_* for the indices)
static void drawMenuImage(int which, int targetW, int targetH)
{
    if(!menuTexReady) return;
    C2D_DrawImageAt(menuImg[which], 0.0f, 0.0f, 0.0f, NULL,
                    (float)targetW / menuSub[which].width,
                    (float)targetH / menuSub[which].height);
}
// ---------------- end menu images ----------------
#define NAME_MAX 16
#define NAME_FILE "sdmc:/recroom3ds_name.txt"
// account picker (first screen -> pick account -> old main menu)
#define ACCOUNTS_FILE "sdmc:/recroom3ds_accounts.txt"
#define MAX_ACCOUNTS 4
static char accounts[MAX_ACCOUNTS][NAME_MAX + 1];
static int  accountCount = 0;
static int  accountSel = 0;   // 0..accountCount-1 = account, accountCount = NEW ACCOUNT row
// first-run marker: deleting it means "brand new account" -> the game starts
// the player at the dorm door with a guide bot explaining how to play.
#define FIRST_FILE "sdmc:/recroom3ds_first.txt"
static bool firstRunPending = false;
  // true until the first-load tour has played
// the guide bot's tutorial: one phrase at a time, mouth animates while talking
static int   guideStep = -1;
          // -1 = not started
static float guideTimer = 0.0f;
       // time left before the next guide phrase
static bool  guideSpeaking = false;
   // true while the guide has the floor
static float gameTime = 0.0f;
         // seconds since the game started (mouth anim)
// spawn-in effect: at the exact spot where the player (or the guide) is about
// to appear, a burst of little orange cubes pops in, quickly pulls together
// into a person-shaped clump, then fades - and only THEN the character shows.
#define SPAWN_EFFECT_TIME 0.9f
#define SPAWN_CUBES 44
typedef struct {
    float t;
               // time left (<=0 = not active)
    float x, y, z;
         // effect centre (feet position of the spawn)
    float sx[SPAWN_CUBES], sy[SPAWN_CUBES], sz[SPAWN_CUBES];
 // cube targets (person-shape)
    int   rng[SPAWN_CUBES];
 // per-cube randomness (speed/direction)
    bool  hidePlayer;
      // while active, hide the player's model
    bool  hideBot;
         // while active, hide the guide bot's model
}
 SpawnFx;
static SpawnFx spawnFx;
static void spawnFxStart(float x, float y, float z, bool hidePlayer, bool hideBot)
;
// init a new spawn-in burst at (x,y,z). Each of the little cubes starts
// scattered high/wide around the spot and has a target point arranged in a
// rough person silhouette (head + torso), so when they converge they look
// like the character is being assembled from cubes.
static void spawnFxStart(float x, float y, float z, bool hidePlayer, bool hideBot)
{
    spawnFx.t = SPAWN_EFFECT_TIME;
    spawnFx.x = x;
 spawnFx.y = y;
 spawnFx.z = z;
    spawnFx.hidePlayer = hidePlayer;
    spawnFx.hideBot = hideBot;
    int i;
    for(i = 0;
 i < SPAWN_CUBES;
 i++){
        // scatter: up to ~2.2m out, up to ~2.4m up around the spawn point
        int a = (i * 37 + 11) % 360;
        float radius = 0.4f + (float)((i * 13) % 90) / 50.0f;
   // 0.4..2.2
        spawnFx.sx[i] = x + cosf(a * 0.017453f) * radius;
        spawnFx.sz[i] = z + sinf(a * 0.017453f) * radius;
        spawnFx.sy[i] = y + 0.2f + (float)((i * 29) % 110) / 50.0f;
 // 0.2..2.4
        spawnFx.rng[i] = (i * 7 + i * i * 3) & 15;
    }
}
#define SCREEN_W 400
#define SCREEN_H 240
#define FOCAL 220.0f
static char playerName[NAME_MAX + 1] = "";
static C2D_TextBuf g_textBuf = NULL;
static u32 clrOrange;
static u32 clrOrangeD;
static u32 clrWhite;
static u32 clrGrey;
static void initColors(void)
{
    clrOrange  = C2D_Color32(0xFF, 0x6B, 0x0F, 0xFF);
    clrOrangeD = C2D_Color32(0xE8, 0x5A, 0x00, 0xFF);
    clrWhite   = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    clrGrey    = C2D_Color32(0x80, 0x80, 0x80, 0xFF);
}
#define MENU_ENTRIES 2
static int menuSel = 0;
// menu screens: 0 = start screen (avatar + PLAY / LOGIN ACCOUNT),
//               1 = account picker (big white panel),
//               2 = main menu from v40 (logo + two strips)
static int menuStage = 0;
// ---------------- 3D world ----------------
typedef struct {
 float x, y, z;
 }
 Vec3;
typedef struct {
    Vec3 pos;
    Vec3 size;
      // half extents
    u32  color;
    bool grabbed;
    int  grabHand;
  // -1 = free
}
 Box;
typedef struct {
    Vec3 world;
    float roll;
     // rotation around view axis: idle hands rest sideways
}
 Hand;
typedef struct {
    Vec3 pos;
    float yaw, pitch;
    float vy;
       // vertical velocity (jump physics)
    bool grounded;
  // standing on the floor
}
 Camera;
static Camera cam;
   // player camera (declared here: used by isNearMirror below)
// third-person view: cam stays the player's position (collision / feet /
// floor logic); camView is the render camera placed behind the player
static bool thirdPerson = false;
static Vec3 camView;
static float camViewDist = 0.0f;
   // render camera (== cam.pos in first person) and how far it is pulled back
static void updateThirdPersonView(Vec3* out);
static void drawPlayerAvatar(void);
// ---- maker pen + air drawing (strokes stay in the world) ----
#define MAX_STROKE 600
typedef struct {
    Vec3 pts[MAX_STROKE];
    int  count;
     // points accumulated (0..MAX_STROKE)
    int  write;
     // ring buffer write cursor
    Vec3 last;
      // last tip position (distance test)
    bool hasLast;
}
 Stroke;
static Stroke stroke;
static bool  penHeld = false;
   // pen in hand
static float penLift = 0.0f;
    // pickup animation 0..1 (1 = fully raised)
// Maker Pen ink colours: the Lift Shop (CRAZY ELEVATOR lobby) sells these;
// penInk is the colour the stroke is drawn in. The last ink is rainbow.
#define PEN_INKS 5
static const u32 PEN_INK_COL[PEN_INKS] = {
 0xFF8C1AFF, 0xE84A4AFF, 0x2E7DE8FF, 0xF2C14AFF, 0xFFFFFFFF }
;
static int  penInk = 0;
         // 0 orange, 1 red, 2 blue, 3 gold, 4 rainbow
// colour of ink i: the rainbow ink cycles through six hues with the clock
static u32 penInkHex(int i)
{
    if(i == PEN_INKS - 1){
        static const u32 RB[6] = {
 0xE84A4AFF, 0xF2A23AFF, 0xF2E44AFF, 0x53D769FF, 0x4CA8E8FF, 0x9B5CE8FF }
;
        int k = (int)(gameTime * 7.0f) % 6;
        if(k < 0) k += 6;
        return RB[k];
    }
    return PEN_INK_COL[i];
}
static u32 penInkColor(int i)
{
    u32 c = penInkHex(i);
    return C2D_Color32((u8)(c >> 24), (u8)(c >> 16), (u8)(c >> 8), 0xFF);
}
static float swordSwing = 0.0f;
 // theater: sword swing animation (radians)
static bool  pbActive = false;
  // paintball game is running
static bool  dbActive = false;
  // dodgeball game is running
// dodgeball: balls that fly through the gym (thrown by the player or a bot)
#define DB_MAX_BALLS 16
typedef struct {
    Vec3 pos;
    Vec3 dir;
    float life;
    bool isPlayer;
   // true = thrown by the player (red), false = bot ball (blue)
}
 DBBall;
static DBBall dbBalls[DB_MAX_BALLS];
static int  dbBallCount = 0;
static float dbThrowCd = 0.0f;
  // throw cooldown
static float dbHitFlash = 0.0f;
 // red flash when the player is hit
static int  dbPlayerScore = 0;
  // player hits on bots
static int  dbBotScore = 0;
     // bot hits on the player
// create mode: cubes and balls the player places in the sandbox room
#define SAND_MAX 60
typedef struct {
    Vec3 pos;
    float size;
   // half-extent (cube) / radius (ball)    
int  type;
    // 0 cube, 1 ball    
u32  col;
     // RGBA
}
 SandObj;
static SandObj sandObjs[SAND_MAX];
static int  sandCount = 0;
static int  sandType = 0;
        // currently placed: 0 cube, 1 ball
static int  sandCol  = 0;
        // palette index
#define SAND_COLORS_COUNT 12
static const u32 SAND_COLORS[SAND_COLORS_COUNT] = {
    0xFF8C1AFF, 0x2E7DE8FF, 0x4E9E3EFF,
    0xE8D84CFF, 0xE02020FF, 0xA85CE8FF,
    0xF2F2F2FF, 0x1A1A1AFF, 0x8B5A2BFF,
    0xFF9BC0FF, 0x56CCF2FF, 0x7A6A4AFF,
}
;
// create mode: Maker AI - pressets that build structures out of cubes
#define AI_PRESETS 5
static const char* const AI_NAMES[AI_PRESETS] = {
    "HOUSE", "TOWER", "MAZE", "BRIDGE", "CIRCLE"}
;
static int  sandPreset = 0;
     // selected preset in the Maker AI panel
static bool sandAiOpen = false;
 // Maker AI panel visible
static bool sandPlaceNow = false;
 // touch PLACE was pressed; place this frame
static void sandAdd(float x, float y, float z, float size, u32 col){
    if(sandCount >= SAND_MAX) return;
    SandObj* o = &sandObjs[sandCount++];
    o->pos.x = x;
 o->pos.y = y;
 o->pos.z = z;
    o->size = size;
 o->type = 0;
 o->col = col;
}
// rebuild the sandbox with one of the AI-created structures
static void buildSandPreset(int preset){
    sandCount = 0;
    int i, k;
    switch(preset){
    case 0: // HOUSE: 4 walls (3 levels), a door gap and a small flat roof
        for(k = 0;
 k < 3;
 k++){
            float y = 0.5f + (float)k;
            int xi;
            for(xi = 0;
 xi < 4;
 xi++){
                float x = -1.5f + (float)xi;
                // front wall (z=+1.5): leave a door at the middle of level 0
                if(!(k == 0 && xi == 2))                    sandAdd(x, y,  1.5f, 0.5f, SAND_COLORS[4]);
                sandAdd(x, y, -1.5f, 0.5f, SAND_COLORS[4]);
            }
            for(xi = 0;
 xi < 2;
 xi++){
                float z = -0.5f + (float)xi;
                sandAdd(-1.5f, y, z, 0.5f, SAND_COLORS[4]);
                sandAdd( 1.5f, y, z, 0.5f, SAND_COLORS[4]);
            }
        }
        // roof        
sandAdd(-0.5f, 3.5f, -0.5f, 0.5f, SAND_COLORS[3]);
        sandAdd( 0.5f, 3.5f, -0.5f, 0.5f, SAND_COLORS[3]);
        sandAdd(-0.5f, 3.5f,  0.5f, 0.5f, SAND_COLORS[3]);
        sandAdd( 0.5f, 3.5f,  0.5f, 0.5f, SAND_COLORS[3]);
        break;
    case 1: // TOWER: 4 corner columns, 6 levels high, top platform        
for(k = 0;
 k < 6;
 k++){
            float y = 0.5f + (float)k;
            sandAdd(-0.5f, y, -0.5f, 0.5f, SAND_COLORS[1]);
            sandAdd( 0.5f, y, -0.5f, 0.5f, SAND_COLORS[1]);
            sandAdd(-0.5f, y,  0.5f, 0.5f, SAND_COLORS[1]);
            sandAdd( 0.5f, y,  0.5f, 0.5f, SAND_COLORS[1]);
        }
        // top slab        
sandAdd(-0.5f, 6.5f, -0.5f, 0.5f, SAND_COLORS[3]);
        sandAdd( 0.5f, 6.5f, -0.5f, 0.5f, SAND_COLORS[3]);
        sandAdd(-0.5f, 6.5f,  0.5f, 0.5f, SAND_COLORS[3]);
        sandAdd( 0.5f, 6.5f,  0.5f, 0.5f, SAND_COLORS[3]);
        break;
    case 2: // MAZE: three horizontal + three vertical walls with gaps        
for(i = 0;
 i < 3;
 i++){
            float z = -2.0f + (float)i * 2.0f;
            for(k = 0;
 k < 8;
 k++){
                float x = -3.5f + (float)k;
                if(k == 4) continue;
              // gap                
if(k == 2 && i == 1) continue;
    // second gap                
sandAdd(x, 0.75f, z, 0.75f, SAND_COLORS[2]);
            }
        }
        for(i = 0;
 i < 3;
 i++){
            float x = -2.0f + (float)i * 2.0f;
            for(k = 0;
 k < 8;
 k++){
                float z = -3.5f + (float)k;
                if(k == 4) continue;
                if(k == 2 && i == 1) continue;
                sandAdd(x, 0.75f, z, 0.75f, SAND_COLORS[2]);
            }
        }
        break;
    case 3: // BRIDGE: two piers and a deck between them        
for(k = 0;
 k < 3;
 k++){
            float y = 0.5f + (float)k;
            sandAdd(-2.0f, y, 0.0f, 0.5f, SAND_COLORS[0]);
            sandAdd( 2.0f, y, 0.0f, 0.5f, SAND_COLORS[0]);
        }
        for(k = 0;
 k < 8;
 k++)            sandAdd(-3.5f + (float)k * 1.0f, 2.0f, 0.0f, 0.5f, SAND_COLORS[3]);
        break;
    case 4: // CIRCLE: 12 cubes on a ring        
for(i = 0;
 i < 12;
 i++){
            float a = (float)i * 3.14159f * 2.0f / 12.0f;
            sandAdd(cosf(a) * 3.0f, 0.6f, sinf(a) * 3.0f, 0.6f, SAND_COLORS[5]);
        }
        break;
    }
}
// paintball: shots are stored as world-space paint splats (short-lived)
#define PB_MAX_SPLATS 40
static Vec3 pbSplats[PB_MAX_SPLATS];
static u32  pbSplatsCol[PB_MAX_SPLATS];
static int  pbSplatCount = 0;
static float pbFireCd = 0.0f;
   // fire cooldown
// paintball: red team bullets flying toward the player (drawn as small quads)
#define PB_MAX_BULLETS 24
typedef struct {
    Vec3 pos;
       // current position of the bullet
    Vec3 dir;
       // normalized travel direction
    float life;
     // time left in seconds
    bool isPlayer;
  // blue (player) vs red (bot) bullet
}
 PBBullet;
static PBBullet pbBullets[PB_MAX_BULLETS];
static int pbBulletCount = 0;
static float pbHitFlash = 0.0f;
   // red flash timer when the player is hit
static int pbPlayerHits = 0;
      // red team score
static int pbBotHits = 0;
         // blue team score
// a walkable, talkable Rec Room character built from cubes
typedef struct {
    Vec3 pos;
       // feet position
    Vec3 spawn;
     // where the bot respawns after being hit (paintball)
    Vec3 target;
    // patrol target    
float speed;
    float pause;
    // rest timer before next target    
float bound;
    // wander radius around the map center    
char name[16];
    int  map;
       // which place this bot lives in    
const char* lines[3];
 // things it says when talked to    
int  li;
        // line cursor    
float fireCd;
   // paintball: time until this bot can shoot again
    float talkT;
    // seconds left while this bot is saying a line (talking face)
    bool guide;
     // true: the dorm guide bot (talking face while speaking)
    bool useCustom;
 // true: wear the player's customize colours (mirror twin)
    bool hideHands;
 // rec royale: the floating hands are replaced by the gloves on the gun
}
 Bot;
#define MAX_BOTS 19
static Bot bots[MAX_BOTS];
// backrooms tag ("догонялки") state; the game loop lives near the bottom
#define TAG_BOTS 4
static bool tagActive = false;
static int  tagIt = 4;
          // who is IT: 0..3 = bot index, 4 = the player
// places: 0 dorm, 1 chill zone, 2 dudes zone, 3 play room,
// 4 memorial, 5 theater (goblin play), 6 cool obby, 7 crazy elevator,
// 8 happy birthday (map id BDAY_MAP = 13);
// PB/DB/CRE/BR are dedicated game maps (ids above 7)
static int currentMap = 0;
#define PLACE_COUNT 10
static const char* const PLACE_NAMES[PLACE_COUNT] = {
    "DORM ROOM", "CHILL ZONE", "DUDES ZONE", "PLAY ROOM",
    "REC ROOM MEMORIAL", "THEATER", "COOL OBBY", "CRAZY ELEVATOR",
    "HAPPY BIRTHDAY!", "REC CENTER"
}
;
static bool customizeOpen = false;
 // avatar customize menu (mirror in the dorm)
static bool watchOpen = false;
     // games menu: "watch" shown on D-Pad up
static int  watchPage = 1;
         // 1 = main grid, 2 = Continue Playing list
static bool shopOpen = false;
      // Lift Shop menu (bottom screen, lobby counter)
static int  shopSel = 0;
           // highlighted shop item
static bool elevPanelOpen = false;
 // CRAZY ELEVATOR floor picker (LIFT button)
static int  elevPanelCursor = 0;
   // highlighted floor in the floor picker
// Lift Shop goods. 0..PEN_INKS-1 are the Maker Pen inks (tapping a bought one
// selects it), the rest are one-time items. Prices are in TOKENS, which the
// player earns on the elevator floors (trampoline bounces, disco dancing).
#define SHOP_ITEMS 8
#define SHOP_GOLD_PEN     5
#define SHOP_SPRING_SHOES 6
#define SHOP_SPEED_SHOES  7
static const char* const SHOP_NAMES[SHOP_ITEMS] = {
    "ORANGE INK", "RED INK", "BLUE INK", "GOLD INK", "RAINBOW INK",
    "GOLD PEN", "SPRING SHOES", "SPEED SHOES"
}
;
static const int SHOP_PRICE[SHOP_ITEMS] = {
 0, 10, 10, 25, 40, 50, 30, 30 }
;
static bool shopOwned[SHOP_ITEMS] = {
 true, false, false, false, false, false, false, false }
;
static int  tokens = 0;
            // Lift Shop currency
// Rec Room style loading overlay: after picking a place, the world renders
// behind a brief "GOING TO ..." screen (progress bar) while input is frozen.
static float loadT = 0.0f;
         // >0 while loading; counts down to 0
static int   loadPlace = 0;
        // place we are travelling to
#define WATCH_PLACES PLACE_COUNT   
// rooms you can jump to from the menu
#define WATCH_GAMES 3              
// dodgeball + paintball + backrooms tag (special cards first)
#define WATCH_ENTRIES (PLACE_COUNT + WATCH_GAMES + 1)   
// cards in the list
static int watchSel = 0;
           // highlighted game / room
#define PEOPLE_COUNT 7             
// player + a few "friends" (bots)
static int peopleSel = 0;
          // highlighted account in the PEOPLE list
static int creSel = 0;
             // highlighted CREATE sandbox type
// friend accounts shown in the PEOPLE list (after the player)
static const char* const PEOPLE_FRIENDS[PEOPLE_COUNT] = {
    "", "Emperor", "Runner", "Builder", "Blu", "Red", "PenFan"}
;
static const char* peopleName(int i){
    if(i <= 0 || i >= PEOPLE_COUNT) return "guest";
    return PEOPLE_FRIENDS[i];
}
#define ROY_MAP 12                 
// rec royale battle royale map id
#define PB_MAP 8                   
// paintball arena map id
#define DB_MAP 9                   
// dodgeball gym map id
#define CRE_MAP 10                 
// create/sandbox room map id
#define BR_MAP 11                  
// backrooms maze (tag / догонялки) map id
#define OBBY_MAP 6                 
// cool obby: floating platforms over lava
#define OBBY_START_X 0.0f          
// start pad centre (spawn point)
#define OBBY_START_Z -18.0f
#define OBBY_START_Y 0.5f          
// top surface of the start pad
#define ELEV_MAP 7                 
// crazy elevator: lobby + lift riding between event floors
// HAPPY BIRTHDAY! party room: place index 8 in the Continue Playing list
#define BDAY_MAP 13
// REC CENTER hub: place index 9 in the Continue Playing list
#define RC_MAP 14
static int placeToMap(int place){ return (place == 8) ? BDAY_MAP : (place == 9) ? RC_MAP : place; }
#define ELEV_X 0.0f                
// cabin centre
#define ELEV_Z 0.0f
#define ELEV_HALF 1.5f             
// cabin half-size (3 m square)
#define ELEV_FLOORS 16             
// event floors above the ground floor (the lobby)
#define ELEV_PLAT_X 4.0f           
// floor platform half-width
#define ELEV_PLAT_Z0 (-11.0f)      
// floor platform z range (towards -Z from the shaft)
#define ELEV_PLAT_Z1 (-1.5f)
#define ELEV_SHAFT_TOP 21.8f       
// (unused) old shaft posts height
#define ELEV_LOBBY_Z0 8.0f         
// lobby room: x[-5..5], z[8..22], door at z=8.2
#define ELEV_LOBBY_Z1 22.0f
// towers of floors, 4.4 m storey each; the event type alternates
// (even floors: disco, odd floors: trampoline)
static const float ELEV_FLOOR_Y[ELEV_FLOORS] = {
    4.6f, 9.0f, 13.4f, 17.8f, 22.2f, 26.6f, 31.0f, 35.4f,    39.8f, 44.2f, 48.6f, 53.0f, 57.4f, 61.8f, 66.2f, 70.6f}
;
static const char* const ELEV_EVENT_NAMES[2] = {
    "DISCO", "TRAMPOLINE"}
;
// closed lift: the cabin is a box of walls with a doorway on the -Z side
// (towards the event floors); the door panel is shut while the lift travels
#define ELEV_CAB_H     2.9f        
// cabin wall height above the deck
#define ELEV_CAB_T     0.12f       
// cabin wall thickness
#define ELEV_DOOR_HALF 0.90f       
// doorway half-width (cabin and floor rooms)
#define ELEV_DOOR_H    2.20f       
// doorway height
#define ELEV_ROOM_H    3.0f        
// closed event-floor rooms: wall height
#define ELEV_ROOM_HB   4.6f        
// trampoline floor: taller room for the bounce
#define ELEV_ROOM_T    0.20f       
// room wall thickness
#define ELEV_ROOM_FZ  (-1.62f)     
// room front wall centre z (door faces the shaft)
// event type of floor fi: 0 disco (even floors), 1 trampoline (odd floors)
#define ELEV_EVENT(fi) ((fi) & 1)
// inner height of the room of floor fi (trampoline floors need headroom)
#define ELEV_ROOM_HI(fi) (ELEV_EVENT(fi) ? ELEV_ROOM_HB : ELEV_ROOM_H)
#define ELEV_STOP_T 3.0f           
// ride: seconds parked at each floor
#define ELEV_STEP_T 1.2f           
// ride: travel time between two neighbouring floors
static float elevT = 0.0f;
         // ride clock inside the 16-floor cycle (never pauses)
static float elevLastZ = -100.0f;
  // previous-frame z: direction check for the lobby door
static float discoT = 0.0f;
        // disco floors: seconds danced so far (1 s = 1 token)
// create mode: which sandbox the last CREATE choice opened (affects the floor)
static int creStyle = 0;
           // 0 empty, 1 grass, 2 wood
// create mode: placed blocks and circle tablets (built in the sandbox room)
#define CRE_OBJ_MAX 64
#define CRE_TYPES 2                
// 0 block, 1 circle
typedef struct {
    float x, y, z;
    // centre of the object (feet at floor)    
float size;
       // block: half-extent; circle: radius    
u32  col;
    int  type;
        // 0 block, 1 circle
}
 CreObj;
static CreObj creObjs[CRE_OBJ_MAX];
static int creObjCount = 0;
static int creType = 0;
            // currently selected: block or circle
static int creColorIdx = 0;
        // currently selected paint color
// forward: paintball is defined later in this file
static void startPaintball(C3D_RenderTarget* top, C3D_RenderTarget* bottom);
static void startDodgeball(C3D_RenderTarget* top, C3D_RenderTarget* bottom);
static void startBackroomsTag(C3D_RenderTarget* top, C3D_RenderTarget* bottom);
static void createSandbox(C3D_RenderTarget* top, C3D_RenderTarget* bottom);
static void startRoyale(C3D_RenderTarget* top, C3D_RenderTarget* bottom);
static float custAnim = 0.0f;
   // rotating angle of the avatar in the customize menu
// mirror in the dorm room wall (room_model.h part 31, blue panel):
// x[-0.26..1.97], y[0.21..2.55], z~2.65 -> centre x=0.85. The customize
// view spot sits right in front of it.
static bool isNearMirror(void)
{
    return (currentMap == 0 && cam.pos.z > 1.8f &&
            cam.pos.x > -2.6f && cam.pos.x < 1.3f);
}
// CRAZY ELEVATOR: true while the player stands at the Lift Shop counter in
// the lobby (stall x 1.0..4.3 against the back wall; counter front z=19.70)
static int nearLiftShop(void)
{
    return (currentMap == ELEV_MAP && cam.pos.y < 3.1f &&
            cam.pos.x > 0.40f && cam.pos.x < 4.90f &&
            cam.pos.z > 16.80f && cam.pos.z < 19.80f);
}
// ---------------- avatar customization ----------------
// avatar parts: 0=hair, 1=shirt, 2=face decal, 3=skin (see player_model.h)
#define CUST_SLOTS 6
#define CUST_COLORS 16      
// many colours: drawn as 2 rows of 8 swatches
#define CUST_ROWS 3         
// slots shown per tab: 3 clothes, 3 accessories
static int custSel = 0;
                       // slot being edited: 0 skin, 1 shirt, 2 hair,
                                              // 3 hat, 4 scarf, 5 gloves
static int custTab = 0;
                       // 0 = CLOTHES (skin/shirt/hair), 1 = ACCESSORIES
static int custIdx[CUST_SLOTS] = {
0, 0, 0, 7, 7, 7}
;
 // skin,shirt,hair + orange hat/scarf/gloves
static int hatStyle = 1;
   // hat shape: 0 = none, 1 = beanie, 2 = golden cap (Lift Shop)
static int scarfStyle = 1;
 // scarf shape: 0 = none, 1 = slim ring + tail, 2 = wrapped band
// palettes for the avatar customize menu. Direct 0xRRGGBBAA values:
// C2D_Color32() is a macro, not a compile-time constant, so static arrays
// cannot use it.
static const u32 SKIN_COLORS[CUST_COLORS] = {
    0xFFF3E0FF, 0xFFE8D1FF, 0xF7DCBFFF, 0xF1C27DFF,    0xE2B77DFF, 0xD9A066FF, 0xC68642FF, 0xAE7B36FF,    0x9E6B2EFF, 0x8A5A26FF, 0x7A4F22FF, 0x6E4321FF,    0x5D3A1EFF, 0x4E2E18FF, 0xFF9B7AFF, 0xBF8C5EFF,}
;
static const u32 SHIRT_COLORS[CUST_COLORS] = {
    0xFFFFFFFF, 0xEAEAEAFF, 0xD0D0D0FF, 0x9A9A9AFF,
    0x555555FF, 0x202020FF, 0xE02020FF, 0xF07A1AFF,
    0xF2C14AFF, 0x4E9E3EFF, 0x1EA8A8FF, 0x2E7DE8FF,
    0x1E3E8AFF, 0xA85CE8FF, 0xE8D5B5FF, 0x8B5E3CFF,
}
;
static const u32 HAIR_COLORS[CUST_COLORS] = {
    0x14100BFF, 0x1F1208FF, 0x2A1A0EFF, 0x3A2413FF,    0x4E321BFF, 0x5C3A1EFF, 0x6E4626FF, 0x8A5A30FF,    0x9E6B38FF, 0xB97F45FF, 0xCE9455FF, 0xE0B184FF,    0xFF6B4AFF, 0x8C2B2BFF, 0x2E7DE8FF, 0xE8E8E8FF,}
;
// palettes are stored as 0xRRGGBBAA (easy to read); citro2d's 3D drawing wants
// 0xAABBGGRR, so convert before feeding a palette colour to triangle drawing.
static u32 custColor32(int slot, int idx)
{
    u32 c;
    if(slot == 0)      c = SKIN_COLORS[idx];
    else if(slot == 1) c = SHIRT_COLORS[idx];
    else if(slot == 2) c = HAIR_COLORS[idx];
    else               c = SHIRT_COLORS[idx];
 // accessories reuse the outfit palette
    u8 r = (u8)((c >> 24) & 0xFF), g = (u8)((c >> 16) & 0xFF);
    u8 b = (u8)((c >>  8) & 0xFF), a = (u8)(c & 0xFF);
    return C2D_Color32(r, g, b, a);
}
// C2D_Color32-packed value -> 0xRRGGBBAA (what addFace/addPlaceProp expect)
static u32 hexFromC2D(u32 c)
{
    return ((c & 0xFFu) << 24) | (((c >> 8) & 0xFFu) << 16) |
           (((c >> 16) & 0xFFu) << 8) | ((c >> 24) & 0xFFu);
}
// customize menu layout on the bottom screen (shared by drawing and touch handling)
#define CUST_TAB_Y 66.0f
#define CUST_TAB_H 20.0f
#define CUST_ROW_Y 90.0f
#define CUST_ROW_H 24.0f
static int custSlotOf(int row) {
 return custTab * CUST_ROWS + row;
 }
#define CUSTOM_FILE "sdmc:/recroom3ds_custom.txt"
// build-mode palette: bright colours for the blocks and circles
#define CRE_COLORS 6
static const u32 CRE_PALETTE[CRE_COLORS] = {
    0xF24A4AFF, 0xF2C14AFF, 0x4E9E3EFF, 0x2E7DE8FF, 0xA85CE8FF, 0xF2F2F2FF,
}
;
// prop = one solid/decor element on a procedural place
typedef struct {
    float x, z;
      // center
    float w, d, h;
   // full extents
    float y;
         // base height above floor
    u32  col;
    bool solid;
      // blocks the player (collider)
}
 Prop;
#define MAX_PLACE_PROPS 48
#define P_COL(r,g,b) C2D_Color32(r,g,b,0xFF)
// forest props (chill zone) then plaza props (dudes) etc; tables split by map
static const Prop CHILL_PROPS[] = {
    // trunk (solid), foliage (not), placed around a campfire clearing
    {
 5.0f,  4.0f, 0.5f, 0.5f, 3.0f, 0.0f, 0x6B4A2BFF, true  }
,
    {
 5.0f,  4.0f, 2.6f, 2.6f, 2.4f, 2.2f, 0x2E7D32FF, false }
,
    {
-6.0f,  5.0f, 0.5f, 0.5f, 3.2f, 0.0f, 0x6B4A2BFF, true  }
,
    {
-6.0f,  5.0f, 2.8f, 2.8f, 2.6f, 2.4f, 0x1F6B27FF, false }
,    {
 7.0f, -3.0f, 0.5f, 0.5f, 3.0f, 0.0f, 0x6B4A2BFF, true  }
,    {
 7.0f, -3.0f, 2.5f, 2.5f, 2.3f, 2.1f, 0x2E7D32FF, false }
,    {
-4.0f, -6.0f, 0.5f, 0.5f, 3.2f, 0.0f, 0x6B4A2BFF, true  }
,    {
-4.0f, -6.0f, 2.8f, 2.8f, 2.6f, 2.4f, 0x1F6B27FF, false }
,    {
 9.0f,  6.0f, 0.5f, 0.5f, 3.0f, 0.0f, 0x6B4A2BFF, true  }
,    {
 9.0f,  6.0f, 2.5f, 2.5f, 2.3f, 2.1f, 0x2E7D32FF, false }
,    {
-8.0f, -2.0f, 0.5f, 0.5f, 3.2f, 0.0f, 0x6B4A2BFF, true  }
,    {
-8.0f, -2.0f, 2.8f, 2.8f, 2.6f, 2.4f, 0x1F6B27FF, false }
,    {
 2.0f, -8.0f, 0.5f, 0.5f, 3.0f, 0.0f, 0x6B4A2BFF, true  }
,    {
 2.0f, -8.0f, 2.5f, 2.5f, 2.3f, 2.1f, 0x2E7D32FF, false }
,    // campfire: stone ring (solid) + logs
    {
 0.0f,  0.0f, 1.4f, 1.4f, 0.25f, 0.0f, 0x7A7A7AFF, true }
,
    {
 0.0f,  0.0f, 0.6f, 0.6f, 0.2f, 0.1f, 0x5A3A18FF,  true }
,
}
;
static const int CHILL_COUNT = sizeof(CHILL_PROPS)/sizeof(CHILL_PROPS[0]);
static const Prop DUDES_PROPS[] = {
    // fountain in the middle (solid basin) + benches around
    {
 0.0f,  0.0f, 2.6f, 2.6f, 0.5f, 0.0f, 0xC9CCD3FF, true }
,
    {
 0.0f,  0.0f, 1.4f, 1.4f, 2.6f, 0.5f, 0x8AD9FFFF, false }
,
    {
 6.0f,  3.0f, 1.6f, 0.6f, 0.6f, 0.0f, 0x8B5A2BFF, true }
,
    {
-6.0f,  3.0f, 1.6f, 0.6f, 0.6f, 0.0f, 0x8B5A2BFF, true }
,
    {
 6.0f, -3.0f, 1.6f, 0.6f, 0.6f, 0.0f, 0x8B5A2BFF, true }
,
    {
-6.0f, -3.0f, 1.6f, 0.6f, 0.6f, 0.0f, 0x8B5A2BFF, true }
,
    // a couple of crates to jump on
    {
 3.0f, 5.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0xC89A4CFF, true }
,
    {
-3.0f, 5.0f, 0.8f, 0.8f, 0.8f, 0.0f, 0xC89A4CFF, true }
,
}
;
static const int DUDES_COUNT = sizeof(DUDES_PROPS)/sizeof(DUDES_PROPS[0]);
static const Prop PLAY_PROPS[] = {
    // slide: ladder + chute (boxy)
    {
 5.0f, 0.0f, 1.0f, 1.0f, 2.6f, 0.0f, 0xE84C8CFF, true  }
,
    {
 5.0f, 0.0f, 0.9f, 3.6f, 0.25f, 0.8f, 0x4C8BE8FF, false }
,
    // big colorful blocks
    {
 -4.0f, 2.0f, 1.2f, 1.2f, 1.2f, 0.0f, 0x5CD85CFF, true }
,
    {
 -6.0f, 2.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0xE8D84CFF, true }
,
    {
 -5.0f, -2.0f, 1.4f, 1.4f, 0.7f, 0.0f, 0xE88C4CFF, true }
,
    // ball pit (low box, blue)
    {
 -2.0f, -4.0f, 3.2f, 3.2f, 0.5f, 0.0f, 0x639BFFFF, true  }
,
    // spinning top platform
    {
 3.0f, -4.0f, 1.0f, 1.0f, 1.2f, 0.0f, 0xA85CE8FF, true }
,
}
;
static const int PLAY_COUNT = sizeof(PLAY_PROPS)/sizeof(PLAY_PROPS[0]);
static const Prop MEMORIAL_PROPS[] = {
    // central obelisk + flowers + candles
    {
 0.0f, 0.0f, 1.2f, 1.2f, 3.4f, 0.0f, 0xC9CCD3FF, true }
,
    {
 0.0f, 0.0f, 0.7f, 0.7f, 0.5f, 3.2f, 0xFF6B0FFF, true }
,
    {
 2.2f, 1.4f, 0.5f, 0.5f, 0.4f, 0.0f, 0xE84C4CFF, true }
,
    {
-2.2f, 1.4f, 0.5f, 0.5f, 0.4f, 0.0f, 0xE8E84CFF, true }
,
    {
 2.2f,-1.4f, 0.5f, 0.5f, 0.4f, 0.0f, 0xE84CE8FF, true }
,
    {
-2.2f,-1.4f, 0.5f, 0.5f, 0.4f, 0.0f, 0x4CE8D8FF, true }
,
    {
 1.4f, 0.0f, 0.3f, 0.3f, 0.8f, 0.0f, 0xF2F2F2FF, true }
,
    {
-1.4f, 0.0f, 0.3f, 0.3f, 0.8f, 0.0f, 0xF2F2F2FF, true }
,}
;
static const int MEMORIAL_COUNT = sizeof(MEMORIAL_PROPS)/sizeof(MEMORIAL_PROPS[0]);
// HAPPY BIRTHDAY! party room (map BDAY_MAP): pink room walls, white
// baseboards, a table with a three-tier cake and ribboned gift boxes.
// The animated decor (flames, balloons, bunting, confetti) is drawn by
// drawBirthdayFaces().
static const Prop BDAY_PROPS[] = {
    // room walls: 24.6 m square, 3.6 m high, 0.6 m thick (inner half 11.7)
    {   0.0f, -12.0f, 24.6f, 0.6f, 3.6f, 0.0f, 0xE86AA0FF, true },
    {   0.0f,  12.0f, 24.6f, 0.6f, 3.6f, 0.0f, 0xE86AA0FF, true },
    { -12.0f,   0.0f, 0.6f, 24.6f, 3.6f, 0.0f, 0xE86AA0FF, true },
    {  12.0f,   0.0f, 0.6f, 24.6f, 3.6f, 0.0f, 0xE86AA0FF, true },
    // white baseboards along the inside of the walls
    {   0.0f, -11.64f, 23.4f, 0.12f, 0.40f, 0.0f, 0xFFF4F0FF, false },
    {   0.0f,  11.64f, 23.4f, 0.12f, 0.40f, 0.0f, 0xFFF4F0FF, false },
    { -11.64f,  0.0f, 0.12f, 23.4f, 0.40f, 0.0f, 0xFFF4F0FF, false },
    {  11.64f,  0.0f, 0.12f, 23.4f, 0.40f, 0.0f, 0xFFF4F0FF, false },
    // party table (white cloth) with a pink runner
    {   0.0f,   2.0f, 4.6f, 2.4f, 0.85f, 0.0f, 0xFFF6FAFF, true },
    {   0.0f,   2.0f, 4.62f, 0.70f, 0.03f, 0.85f, 0xF27AA8FF, false },
    // three-tier birthday cake (top at y=2.16; candles are drawn above it)
    {   0.0f,   2.0f, 1.90f, 1.90f, 0.50f, 0.88f, 0xF08CB0FF, true },
    {   0.0f,   2.0f, 1.35f, 1.35f, 0.42f, 1.38f, 0xFFF1D6FF, true },
    {   0.0f,   2.0f, 0.85f, 0.85f, 0.36f, 1.80f, 0xF8B8D0FF, true },
    // gift boxes + ribbons + bows
    {  -4.2f,   1.2f, 1.30f, 1.30f, 1.10f, 0.0f, 0xE84C4CFF, true },
    {  -4.2f,   1.2f, 0.26f, 1.34f, 1.14f, -0.02f, 0xF2D24AFF, false },
    {  -4.2f,   1.2f, 1.34f, 0.26f, 1.14f, -0.02f, 0xF2D24AFF, false },
    {  -4.2f,   1.2f, 0.55f, 0.45f, 0.14f, 1.10f, 0xF2D24AFF, false },
    {   4.3f,   1.0f, 1.10f, 1.10f, 0.95f, 0.0f, 0x4C8BE8FF, true },
    {   4.3f,   1.0f, 0.22f, 1.14f, 0.99f, -0.02f, 0xF5F5F5FF, false },
    {   4.3f,   1.0f, 1.14f, 0.22f, 0.99f, -0.02f, 0xF5F5F5FF, false },
    {   4.3f,   1.0f, 0.48f, 0.40f, 0.13f, 0.95f, 0xF5F5F5FF, false },
    {  -5.6f,  -1.8f, 1.60f, 1.50f, 1.50f, 0.0f, 0x5CD85CFF, true },
    {  -5.6f,  -1.8f, 0.32f, 1.54f, 1.54f, -0.02f, 0xF2E04AFF, false },
    {  -5.6f,  -1.8f, 1.64f, 0.32f, 1.54f, -0.02f, 0xF2E04AFF, false },
    {  -5.6f,  -1.8f, 0.62f, 0.52f, 0.14f, 1.50f, 0xF2E04AFF, false },
    {   5.8f,  -2.4f, 1.40f, 1.30f, 1.20f, 0.0f, 0xA85CE8FF, true },
    {   5.8f,  -2.4f, 0.28f, 1.34f, 1.24f, -0.02f, 0xF28CC8FF, false },
    {   5.8f,  -2.4f, 1.44f, 0.28f, 1.24f, -0.02f, 0xF28CC8FF, false },
    {   5.8f,  -2.4f, 0.56f, 0.46f, 0.14f, 1.20f, 0xF28CC8FF, false },
    {  -2.8f,  -5.2f, 1.00f, 1.00f, 0.90f, 0.0f, 0xF08A2AFF, true },
    {  -2.8f,  -5.2f, 0.20f, 1.04f, 0.94f, -0.02f, 0x4CE0E8FF, false },
    {  -2.8f,  -5.2f, 1.04f, 0.20f, 0.94f, -0.02f, 0x4CE0E8FF, false },
    {  -2.8f,  -5.2f, 0.44f, 0.38f, 0.13f, 0.90f, 0x4CE0E8FF, false },
    {   2.9f,  -4.8f, 1.50f, 1.20f, 1.30f, 0.0f, 0xF27AA8FF, true },
    {   2.9f,  -4.8f, 0.30f, 1.24f, 1.34f, -0.02f, 0xFFF5F0FF, false },
    {   2.9f,  -4.8f, 1.54f, 0.30f, 1.34f, -0.02f, 0xFFF5F0FF, false },
    {   2.9f,  -4.8f, 0.60f, 0.50f, 0.14f, 1.30f, 0xFFF5F0FF, false },
};
static const int BDAY_COUNT = sizeof(BDAY_PROPS)/sizeof(BDAY_PROPS[0]);
// COOL OBBY: floating platforms winding forward (+Z) over lava, every hop
// climbs 0.3..0.6 m; gaps 0.9..2.3 m (jump reaches ~3.4 m). Top of a platform
// is y+h (also its standing floor). Last two rows are the finish flag.
static const Prop OBBY_PROPS[] = {
    {
  0.0f, -18.0f, 5.0f, 5.0f, 0.5f, 0.0f, 0x53D769FF, true  }
, // 0 start pad    top 0.5
    {
  0.0f, -12.8f, 2.6f, 2.6f, 0.5f, 0.5f, 0x4CA8E8FF, true  }
, // 1 top 1.0    
{
  2.2f,  -8.8f, 2.4f, 2.4f, 0.5f, 1.0f, 0xF2C14AFF, true  }
, // 2 top 1.5    
{
 -2.0f,  -5.0f, 2.4f, 2.4f, 0.5f, 1.6f, 0xE85C9AFF, true  }
, // 3 top 2.1    
{
 -4.0f,  -0.8f, 2.0f, 2.0f, 0.5f, 2.1f, 0x9B5CE8FF, true  }
, // 4 top 2.6    
{
 -0.6f,   2.0f, 2.2f, 2.2f, 0.5f, 2.6f, 0x53D769FF, true  }
, // 5 top 3.1    
{
  3.0f,   4.4f, 2.2f, 2.2f, 0.5f, 3.1f, 0x4CA8E8FF, true  }
, // 6 top 3.6    
{
  6.2f,   7.8f, 2.0f, 2.0f, 0.5f, 3.6f, 0xF2C14AFF, true  }
, // 7 top 4.1    
{
  3.0f,  10.8f, 2.2f, 2.2f, 0.5f, 4.1f, 0xE85C9AFF, true  }
, // 8 top 4.6    
{
 -0.4f,  13.8f, 2.4f, 2.4f, 0.5f, 4.6f, 0x9B5CE8FF, true  }
, // 9 top 5.1    
{
 -3.2f,  17.0f, 2.0f, 2.0f, 0.5f, 4.9f, 0x53D769FF, true  }
, // 10 top 5.4    
{
  0.4f,  20.8f, 4.2f, 4.2f, 0.5f, 5.3f, 0x53D769FF, true  }
, // 11 finish pad  top 5.8    
{
 -1.3f,  22.3f, 0.14f, 0.14f, 2.6f, 5.8f, 0xF2C14AFF, false }
, // finish flag pole    
{
 -0.6f,  22.3f, 1.50f, 0.10f, 0.55f, 7.5f, 0xE84A4AFF, false }
, // finish flag
}
;
static const int OBBY_COUNT = sizeof(OBBY_PROPS)/sizeof(OBBY_PROPS[0]);
// CRAZY ELEVATOR lobby: walls of the waiting room (x -5..5, z 8..22) with a
// door gap x -1.05..1.05 in the front wall (z=8.2). These are the same boxes
// that block the player (placeProps -> collidePlayer) and that get drawn.
static const Prop ELEV_WALLS[] = {
    {
  0.0f, 22.30f, 10.80f, 0.30f, 3.20f, 0.0f, 0x8A94A6FF, true }
,  // back wall    
{
 -5.20f, 15.10f, 0.30f, 14.60f, 3.20f, 0.0f, 0x8A94A6FF, true }
,  // left wall    
{
  5.20f, 15.10f, 0.30f, 14.60f, 3.20f, 0.0f, 0x8A94A6FF, true }
,  // right wall    
{
 -3.20f,  8.20f, 4.30f, 0.30f, 3.20f, 0.0f, 0x8A94A6FF, true }
,  // front wall, left of the door    
{
  3.20f,  8.20f, 4.30f, 0.30f, 3.20f, 0.0f, 0x8A94A6FF, true }
,  // front wall, right of the door    
{
  0.0f,  8.20f, 2.10f, 0.30f, 0.90f, 2.40f, 0x8A94A6FF, true }
,  // lintel above the door    
{
  0.0f, 15.10f, 10.80f, 14.60f, 0.20f, 3.22f, 0x6E7686FF, false }
, // roof over the waiting room (1 cm above the wall tops)
}
;
static const int ELEV_WALL_COUNT = sizeof(ELEV_WALLS)/sizeof(ELEV_WALLS[0]);
// CRAZY ELEVATOR lobby shop stall (right-back corner, x 1.0..4.3): counter,
// shelf unit behind the Shopkeeper and boxes of goods on the counter top and
// on two shelf boards. The Shopkeeper bot stands in the gap between the
// counter (back edge z=20.48) and the shelf boards (front edge z=21.71).
// counter/shelf bases sit on the lobby floor (mapFloorY 0.02 = checker tiles)
static const Prop ELEV_SHOP[] = {
    // counter body (solid) + lighter counter top (top face at y=1.15)
    {
  2.65f, 20.05f, 3.30f, 0.70f, 1.05f, 0.02f, 0x8A5A33FF, true  }
,
    {
  2.65f, 20.05f, 3.46f, 0.86f, 0.08f, 1.07f, 0xC9A66BFF, false }
,
    // goods on the counter top
    {
  1.35f, 20.05f, 0.38f, 0.38f, 0.24f, 1.15f, 0xE84A4AFF, false }
,
    {
  2.05f, 20.05f, 0.32f, 0.32f, 0.44f, 1.15f, 0x53D769FF, false }
,
    {
  3.15f, 20.05f, 0.34f, 0.34f, 0.34f, 1.15f, 0x4CA8E8FF, false }
,
    {
  3.85f, 20.05f, 0.30f, 0.30f, 0.32f, 1.15f, 0xF2C14AFF, false }
,
    // shelf unit against the back wall (solid) + two shelf boards
    {
  2.65f, 22.02f, 3.30f, 0.26f, 2.30f, 0.02f, 0x5E4026FF, true  }
,
    {
  2.65f, 21.80f, 3.10f, 0.18f, 0.06f, 1.52f, 0xC9A66BFF, false }
,
    {
  2.65f, 21.80f, 3.10f, 0.18f, 0.06f, 2.04f, 0xC9A66BFF, false }
,
    // goods on the lower shelf (top at 1.58) and the upper shelf (top at 2.10)
    {
  1.45f, 21.80f, 0.34f, 0.14f, 0.34f, 1.58f, 0xF2F2F2FF, false }
,
    {
  2.30f, 21.80f, 0.34f, 0.14f, 0.30f, 1.58f, 0xF2A23AFF, false }
,
    {
  3.20f, 21.80f, 0.34f, 0.14f, 0.36f, 1.58f, 0x9B5CE8FF, false }
,
    {
  3.75f, 21.80f, 0.30f, 0.14f, 0.28f, 1.58f, 0xE85C9AFF, false }
,
    {
  1.60f, 21.80f, 0.30f, 0.14f, 0.30f, 2.10f, 0x9B5CE8FF, false }
,
    {
  2.80f, 21.80f, 0.30f, 0.14f, 0.30f, 2.10f, 0xE84A4AFF, false }
,
    {
  3.60f, 21.80f, 0.30f, 0.14f, 0.30f, 2.10f, 0x4CA8E8FF, false }
,
}
;
static const int ELEV_SHOP_COUNT = sizeof(ELEV_SHOP)/sizeof(ELEV_SHOP[0]);
// wall colour of each event-floor room (also used by the tiled room drawing):
// 8-colour palette cycling with the floor index
#define ELEV_PAL_N 8
static const u32 ELEV_ROOM_COL[ELEV_PAL_N] = {
    0x7A4E9EFF, 0xB0507AFF, 0x3F6A8EFF, 0x8E6A3FFF,
    0x3F8E5CFF, 0x9E3F3FFF, 0x3F8E8EFF, 0x8E3F7AFF
}
;
// CRAZY ELEVATOR colliders: lobby walls (ELEV_WALLS) + the shop stall + the
// closed rooms around the four event floors. Each room: side walls, back
// wall, a ceiling, and a front wall with a doorway (|x| < ELEV_DOOR_HALF)
// lined up with the cabin door. Built once; placeProps() hands the list to
// collidePlayer. (The 3D look is drawn separately as tiled flat quads - see
// drawElevatorFaces - these boxes are only for blocking the player.)
static Prop elevMapProps[sizeof(ELEV_WALLS)/sizeof(ELEV_WALLS[0]) + sizeof(ELEV_SHOP)/sizeof(ELEV_SHOP[0]) + ELEV_FLOORS * 7];
static int  elevMapPropCount = 0;
static void elevMapPropsBuild(void)
{
    float zc = (ELEV_PLAT_Z0 + ELEV_PLAT_Z1) * 0.5f;
    float d  = ELEV_PLAT_Z1 - ELEV_PLAT_Z0;
    float fw = ELEV_PLAT_X + 0.1f;
                  // side wall centre 4.1 (inner face 4.0)    
float pw = ELEV_PLAT_X - ELEV_DOOR_HALF;
        // front piece width 3.1    
float pc = ELEV_DOOR_HALF + pw * 0.5f;
          // front piece centre 2.45    
int i, k = 0;
    for(i = 0;
 i < ELEV_WALL_COUNT;
 i++) elevMapProps[k++] = ELEV_WALLS[i];
    for(i = 0;
 i < ELEV_SHOP_COUNT;
 i++) elevMapProps[k++] = ELEV_SHOP[i];
    for(i = 0;
 i < ELEV_FLOORS;
 i++){
        float y = ELEV_FLOOR_Y[i];
        float h = ELEV_ROOM_HI(i);
        u32 c = ELEV_ROOM_COL[i % ELEV_PAL_N];
        Prop wl = {
 -fw, zc, ELEV_ROOM_T, d + 0.2f, h, y, c, true }
;
        Prop wr = {
  fw, zc, ELEV_ROOM_T, d + 0.2f, h, y, c, true }
;
        Prop wb = {
 0.0f, ELEV_PLAT_Z0 - 0.1f, ELEV_PLAT_X * 2.0f, ELEV_ROOM_T, h, y, c, true }
;
        Prop cl = {
 0.0f, zc - 0.1f, ELEV_PLAT_X * 2.0f + 0.4f, d + 0.2f, ELEV_ROOM_T, y + h - 0.02f, c, false }
;
        Prop fl = {
 -pc, ELEV_ROOM_FZ, pw, ELEV_ROOM_T, h, y, c, true }
;
        Prop fr = {
  pc, ELEV_ROOM_FZ, pw, ELEV_ROOM_T, h, y, c, true }
;
        Prop lt = {
 0.0f, ELEV_ROOM_FZ, ELEV_DOOR_HALF * 2.0f, ELEV_ROOM_T, h - 0.02f - ELEV_DOOR_H, y + ELEV_DOOR_H, c, false }
;
        elevMapProps[k++] = wl;
 elevMapProps[k++] = wr;
 elevMapProps[k++] = wb;
 elevMapProps[k++] = cl;
        elevMapProps[k++] = fl;
 elevMapProps[k++] = fr;
 elevMapProps[k++] = lt;
    }
    elevMapPropCount = k;
}
static Prop royProps[256];
static int  royPropCount = 0;
// ---------------- REC CENTER (map RC_MAP): the real Rec Center model -------------
// Geometry: center_model.h (rec_center.glb, Sketchfab "Rec Center" by GPTV01,
// CC-BY-SA-4.0), drawn by drawRecCenterFaces() over a procedural tiled floor.
// Collision: invisible boxes generated from the mesh on a 0.5 m grid at player
// height + a wall ring around the hall (no props are drawn for RC_MAP).
// Rec Center model colliders: solid boxes generated from rec_center.glb
// geometry (0.5 m grid, player-height band) + a wall ring around the hall.
static const Prop RC_COLLIDERS[] = {
    { -4.5f, -27.8f, 16.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -12.8f, -21.5f, 0.5f, 12.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 4.2f, -27.0f, 1.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 1.5f, -26.8f, 4.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 5.8f, -26.5f, 1.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 7.0f, -26.0f, 1.0f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 8.0f, -25.5f, 1.0f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 8.8f, -24.8f, 0.5f, 1.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 9.2f, -24.5f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 10.0f, -24.0f, 1.0f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 10.5f, -23.0f, 1.0f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 11.2f, -19.2f, 0.5f, 7.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 10.8f, -22.2f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 11.8f, -20.8f, 0.5f, 1.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 24.0f, -19.8f, 18.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 15.2f, -15.2f, 0.5f, 8.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 20.2f, -14.2f, 0.5f, 10.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 32.8f, -11.8f, 0.5f, 15.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 33.2f, -14.8f, 0.5f, 8.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 16.2f, -17.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 17.8f, -17.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 19.2f, -17.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 16.2f, -16.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 17.8f, -16.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 19.2f, -16.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -8.0f, -15.8f, 1.0f, 1.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 0.0f, -15.8f, 1.0f, 1.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 11.8f, -15.8f, 0.5f, 1.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -14.5f, -15.8f, 3.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -16.2f, -15.2f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -0.8f, -15.0f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 16.8f, -15.2f, 2.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -16.8f, -14.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -1.2f, -14.5f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 12.2f, -14.5f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 17.2f, -14.8f, 1.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -17.2f, -14.2f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -1.8f, -14.0f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 12.8f, -14.0f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 17.2f, -13.2f, 0.5f, 2.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -17.8f, -13.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 13.2f, -13.2f, 0.5f, 1.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -18.2f, -13.2f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -2.5f, -13.2f, 1.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -18.8f, -12.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -2.8f, -12.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 13.8f, -12.5f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -19.2f, -12.2f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -3.2f, -12.2f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 14.2f, -12.0f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 16.2f, -12.2f, 1.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 17.8f, -11.0f, 0.5f, 3.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -19.8f, -11.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -7.5f, -11.5f, 2.0f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -5.0f, -11.5f, 1.0f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -3.8f, -11.5f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 14.8f, -11.5f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -20.2f, -4.2f, 0.5f, 14.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -6.0f, -11.2f, 1.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -4.2f, -11.2f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 16.5f, -11.2f, 2.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -8.2f, -8.0f, 0.5f, 6.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -5.2f, -8.5f, 0.5f, 5.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 19.0f, -10.8f, 2.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -5.8f, -8.0f, 0.5f, 4.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 19.0f, -9.8f, 2.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -7.0f, -9.2f, 2.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 33.2f, -6.8f, 0.5f, 3.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -7.0f, -7.8f, 2.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 10.0f, -7.5f, 1.0f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 33.8f, -7.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -7.0f, -6.8f, 2.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -13.2f, -5.2f, 9.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -17.8f, -2.5f, 0.5f, 5.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 5.0f, -4.5f, 1.0f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 9.5f, -4.5f, 1.0f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 5.8f, -4.2f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 8.0f, -4.2f, 2.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 28.8f, -4.2f, 7.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 5.2f, -3.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 8.0f, -3.8f, 1.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 9.8f, -1.8f, 0.5f, 4.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 25.2f, -1.8f, 0.5f, 4.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 8.2f, -2.8f, 0.5f, 1.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 10.5f, -3.2f, 1.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 12.2f, -3.2f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 10.2f, -2.2f, 0.5f, 1.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 25.8f, -2.5f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 5.2f, -2.0f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 7.8f, -1.0f, 0.5f, 3.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 11.5f, -1.8f, 2.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 24.8f, 0.5f, 0.5f, 4.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 5.2f, -0.2f, 0.5f, 1.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 10.8f, -0.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 12.2f, -0.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -13.0f, -0.2f, 9.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 4.8f, 0.0f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 6.0f, 0.0f, 1.0f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 7.2f, 0.0f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -8.5f, 0.2f, 1.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 8.8f, 0.2f, 1.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -8.2f, 3.2f, 0.5f, 5.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 24.2f, 1.8f, 0.5f, 1.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 23.8f, 3.0f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -19.8f, 3.2f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -19.2f, 3.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 23.2f, 4.2f, 0.5f, 1.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -18.5f, 4.2f, 1.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -17.8f, 4.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 22.8f, 5.0f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -17.2f, 5.2f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 22.2f, 5.5f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -16.8f, 5.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -7.8f, 6.0f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 21.8f, 6.2f, 0.5f, 1.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -13.8f, 6.2f, 5.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -7.2f, 6.5f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 21.2f, 6.5f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -10.8f, 6.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -6.8f, 7.0f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 20.8f, 7.0f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -10.2f, 7.2f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -6.2f, 7.2f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 20.2f, 7.8f, 0.5f, 1.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -9.8f, 7.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -5.5f, 7.8f, 1.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 19.8f, 8.0f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -9.2f, 8.2f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -5.0f, 8.2f, 1.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 19.0f, 8.5f, 1.0f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -8.8f, 8.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -3.5f, 8.8f, 3.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 7.0f, 8.8f, 2.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 13.0f, 8.8f, 2.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 18.2f, 9.0f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -8.2f, 9.2f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -4.0f, 9.2f, 1.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -2.2f, 9.5f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 6.2f, 9.5f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 7.8f, 9.5f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 12.2f, 9.5f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 13.8f, 9.5f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 17.0f, 9.2f, 2.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -7.8f, 9.8f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -3.5f, 9.8f, 1.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 7.0f, 9.8f, 1.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 10.0f, 9.8f, 4.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 13.0f, 9.8f, 1.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 15.2f, 9.8f, 2.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 17.5f, 9.8f, 1.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -7.2f, 10.5f, 0.5f, 1.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 16.8f, 10.2f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 13.2f, 10.8f, 6.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -6.8f, 11.2f, 0.5f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 10.2f, 16.0f, 0.5f, 10.0f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { -6.2f, 16.2f, 0.5f, 9.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
    { 2.0f, 21.2f, 16.0f, 0.5f, 2.6f, 0.0f, 0x7A6A5AFF, true },
};
#define RC_COLLIDER_COUNT ((int)(sizeof(RC_COLLIDERS)/sizeof(RC_COLLIDERS[0])))

static const Prop* placeProps(int map, int* outCount)
{
    if(map == ROY_MAP){ *outCount = royPropCount; return royProps; }

    switch(map){
        case 1: *outCount = CHILL_COUNT;
    return CHILL_PROPS;
        case 2: *outCount = DUDES_COUNT;
    return DUDES_PROPS;
        case 3: *outCount = PLAY_COUNT;
     return PLAY_PROPS;
        case 4: *outCount = MEMORIAL_COUNT;
 return MEMORIAL_PROPS;
        case BDAY_MAP: *outCount = BDAY_COUNT;
 return BDAY_PROPS;
        case RC_MAP: *outCount = RC_COLLIDER_COUNT;
 return RC_COLLIDERS;
        case OBBY_MAP: *outCount = OBBY_COUNT;
 return OBBY_PROPS;
        case ELEV_MAP:
        
    if(elevMapPropCount == 0) elevMapPropsBuild();
            *outCount = elevMapPropCount;
 return elevMapProps;
        default: *outCount = 0;
 return NULL;
    }
}
static Hand handL, handR;
// last spoken bot line shown on the bottom screen
static char botMsg[96] = "";
static float botMsgTimer = 0.0f;
typedef struct {
    float depth;
    float x0,y0,x1,y1,x2,y2,x3,y3;
    u32 color;
    bool tri;
 // true: only 3 verts (x0..x2), no 4th vertex
}
 Face;
#define MAX_FACES 12000
static Face faces[MAX_FACES];
static int faceCount = 0;
static void buildBotFaces(void)
;
 // forward decl: called from buildWorldFaces
static void drawSpawnFX(void)
;
   // forward decl: spawn-in cube burst
static int cmpFaces(const void* a, const void* b)
{
    float d = ((const Face*)b)->depth - ((const Face*)a)->depth;
    return d > 0.0f ? 1 : (d < 0.0f ? -1 : 0);
}
// camera-space projection
static float gRYaw, gSYaw, gRPitch, gSPitch;
 // cached camera trig (set per frame)
static void updateCameraBasis(void)
{
    gRYaw = cosf(cam.yaw);
   gSYaw = sinf(cam.yaw);
    gRPitch = cosf(cam.pitch);
  gSPitch = sinf(cam.pitch);
    camView = cam.pos;
    camViewDist = 0.0f;
    // third person: render from behind the player (not while the customize
    // mirror view is open - that view is framed for the first-person eye)
    if(thirdPerson && !customizeOpen) updateThirdPersonView(&camView);
}
// near clip plane and side clip margins (camera space: |x| <= KX*z, |y| <= KY*z).
// Polygons touching the camera used to vanish as a whole because a single
// vertex behind the near plane rejected the face (the "blocks disappear when
// you walk into them" bug); now every polygon is clipped instead.
#define NEAR_Z  0.2f
#define CLIP_KX 1.20f   
// side margins a bit wider than the 400x240 screen
#define CLIP_KY 0.85f
// world -> camera space (same basis as the old project())
static void toCam(float x, float y, float z, float* ox, float* oy, float* oz)
{
    float rx = x - camView.x, ry = y - camView.y, rz = z - camView.z;
    float cY = gRYaw, sY = gSYaw, cP = gRPitch, sP = gSPitch;
    *ox = rx*cY - rz*sY;
    *oy = rx*sY*sP - ry*cP + rz*cY*sP;
    *oz = rx*sY*cP + ry*sP + rz*cY*cP;
}
// Sutherland-Hodgman clip of a camera-space polygon against the half-space
// a*x + b*y + c*z + d >= 0. Keeps the cyclic order; returns the new count.
// The caller's buffers must hold 12 vertices (a clipped quad grows to 9).
static int clipPoly(float* px, float* py, float* pz, int n,
                    float a, float b, float c, float d)
{
    float qx[12], qy[12], qz[12];
    int m = 0, i;
    for(i = 0;
 i < n;
 i++){
        int j = (i + 1 == n) ? 0 : i + 1;
        float da = a*px[i] + b*py[i] + c*pz[i] + d;
        float db = a*px[j] + b*py[j] + c*pz[j] + d;
        if(da >= 0.0f){
 qx[m] = px[i];
 qy[m] = py[i];
 qz[m] = pz[i];
 m++;
 }
        if((da >= 0.0f) != (db >= 0.0f)){
            float t = da / (da - db);
            qx[m] = px[i] + (px[j] - px[i]) * t;
            qy[m] = py[i] + (py[j] - py[i]) * t;
            qz[m] = pz[i] + (pz[j] - pz[i]) * t;
            m++;
        }
    }
    if(m > 12) m = 12;
    for(i = 0;
 i < m;
 i++){
 px[i] = qx[i];
 py[i] = qy[i];
 pz[i] = qz[i];
 }
    return m;
}
// clip a camera-space polygon to the view frustum, project it and emit it as
// a fan of triangles in the depth-sorted face list. Works for 3+ vertices.
static void addPolyCam(float* cx, float* cy, float* cz, int n, u32 color)
{
    int i, allIn = 1;
    for(i = 0;
 i < n;
 i++){
        if(cz[i] < NEAR_Z || cx[i] > CLIP_KX*cz[i] || cx[i] < -CLIP_KX*cz[i] ||
           cy[i] > CLIP_KY*cz[i] || cy[i] < -CLIP_KY*cz[i]){
 allIn = 0;
 break;
 }
    }
    if(!allIn){
        n = clipPoly(cx, cy, cz, n, 0.0f, 0.0f, 1.0f, -NEAR_Z);
        if(n < 3) return;
        n = clipPoly(cx, cy, cz, n, -1.0f, 0.0f, CLIP_KX, 0.0f);
        if(n < 3) return;
        n = clipPoly(cx, cy, cz, n, 1.0f, 0.0f, CLIP_KX, 0.0f);
        if(n < 3) return;
        n = clipPoly(cx, cy, cz, n, 0.0f, -1.0f, CLIP_KY, 0.0f);
        if(n < 3) return;
        n = clipPoly(cx, cy, cz, n, 0.0f, 1.0f, CLIP_KY, 0.0f);
        if(n < 3) return;
    }
    float sx[12], sy[12];
    for(i = 0;
 i < n;
 i++){
        float inv = FOCAL / cz[i];
        sx[i] = SCREEN_W/2.0f + cx[i]*inv;
        sy[i] = SCREEN_H/2.0f + cy[i]*inv;
    }
    for(i = 1;
 i + 1 < n;
 i++){
    
    if(faceCount >= MAX_FACES) return;
    
    Face* f = &faces[faceCount++];
        f->depth = (cz[0] + cz[i] + cz[i+1]) / 3.0f;
        f->x0 = sx[0];
 f->y0 = sy[0];
        f->x1 = sx[i];
 f->y1 = sy[i];
        f->x2 = sx[i+1];
 f->y2 = sy[i+1];
        f->x3 = f->x2;
 f->y3 = f->y2;
        f->color = color;
        f->tri = true;
    }
}
static void addFace(const Vec3* v, u32 color, float brightness)
{
    if(faceCount >= MAX_FACES) return;
    float cx[12], cy[12], cz[12];
    int i, n = 4;
    if(v[3].x == v[2].x && v[3].y == v[2].y && v[3].z == v[2].z) n = 3;
    for(i = 0;
 i < n;
 i++) toCam(v[i].x, v[i].y, v[i].z, &cx[i], &cy[i], &cz[i]);
    // colour is written 0xRRGGBBAA (same as the Prop tables and palettes)
    u32 col = C2D_Color32(
        (u8)((color >> 24) & 0xFF) * brightness,
        (u8)((color >> 16) & 0xFF) * brightness,
        (u8)((color >>  8) & 0xFF) * brightness,
        0xFF);
    addPolyCam(cx, cy, cz, n, col);
}
// soft blob shadow: same as addFace but keeps the alpha channel so the shadow
// blends over the floor (addFace bakes alpha to 0xFF)
static void addShadowQuad(const Vec3* v, u32 color)
{
    if(faceCount >= MAX_FACES) return;
    float cx[12], cy[12], cz[12];
    int i;
    for(i = 0;
 i < 4;
 i++) toCam(v[i].x, v[i].y, v[i].z, &cx[i], &cy[i], &cz[i]);
    addPolyCam(cx, cy, cz, 4, color);
}
// add a single triangle (used by glb models).
// cull: skips triangles whose normal points away from the camera (view-space).
static void addTriFaceCull(const Vec3* v, u32 color, bool cull, bool flipWinding)
{
    if(faceCount >= MAX_FACES) return;
    // backface cull in world space: normal vs view vector to tri center
    if(cull){
        float ax=v[0].x, ay=v[0].y, az=v[0].z;
        float bx=v[1].x, by=v[1].y, bz=v[1].z;
        float qx=v[2].x, qy=v[2].y, qz=v[2].z;
        float ux=bx-ax, uy=by-ay, uz=bz-az;
        float vx=qx-ax, vy=qy-ay, vz=qz-az;
        float nx = uy*vz - uz*vy;
        float ny = uz*vx - ux*vz;
        float nz = ux*vy - uy*vx;
        float mx = (ax+bx+qx)/3.0f - camView.x;
        float my = (ay+by+qy)/3.0f - camView.y;
        float mz = (az+bz+qz)/3.0f - camView.z;
        float dot = nx*mx + ny*my + nz*mz;
        if(flipWinding) dot = -dot;
        if(dot >= 0.0f) return;
 // facing away (or edge-on)
    }
    float cx[12], cy[12], cz[12];
    int k;
    for(k = 0;
 k < 3;
 k++) toCam(v[k].x, v[k].y, v[k].z, &cx[k], &cy[k], &cz[k]);
    addPolyCam(cx, cy, cz, 3, color);
}
static void drawFaceQuad(const Face* f)
{
    // every face is a baked triangle now; the quad branch stays for safety
    if(f->tri){
    
    C2D_DrawTriangle(f->x0,f->y0,f->color,
                         f->x1,f->y1,f->color,
                         f->x2,f->y2,f->color, 0.5f);
        return;
    }
    C2D_DrawTriangle(f->x0,f->y0,f->color,
                     f->x1,f->y1,f->color,
                     f->x2,f->y2,f->color, 0.5f);
    C2D_DrawTriangle(f->x0,f->y0,f->color,
                     f->x2,f->y2,f->color,
                     f->x3,f->y3,f->color, 0.5f);
}
static void addPlaceProp(const Prop* p)
{
    float hx = p->w*0.5f, hy = p->h*0.5f, hz = p->d*0.5f;
    float cy = p->y + hy;
    Vec3 c[8] = {
        {
 p->x-hx, cy-hy, p->z-hz }
, {
 p->x+hx, cy-hy, p->z-hz }
,
        {
 p->x+hx, cy-hy, p->z+hz }
, {
 p->x-hx, cy-hy, p->z+hz }
,
        {
 p->x-hx, cy+hy, p->z-hz }
, {
 p->x+hx, cy+hy, p->z-hz }
,
        {
 p->x+hx, cy+hy, p->z+hz }
, {
 p->x-hx, cy+hy, p->z+hz }
    }
;
    Vec3 tmp[4];
    tmp[0]=c[0];
 tmp[1]=c[1];
 tmp[2]=c[2];
 tmp[3]=c[3];
    addFace(tmp, p->col, 0.55f);
    tmp[0]=c[4];
 tmp[1]=c[6];
 tmp[2]=c[5];
 tmp[3]=c[7];
    addFace(tmp, p->col, 1.0f);
    tmp[0]=c[0];
 tmp[1]=c[4];
 tmp[2]=c[5];
 tmp[3]=c[1];
    addFace(tmp, p->col, 0.75f);
    tmp[0]=c[3];
 tmp[1]=c[2];
 tmp[2]=c[6];
 tmp[3]=c[7];
    addFace(tmp, p->col, 0.85f);
    tmp[0]=c[0];
 tmp[1]=c[3];
 tmp[2]=c[7];
 tmp[3]=c[4];
    addFace(tmp, p->col, 0.65f);
    tmp[0]=c[1];
 tmp[1]=c[5];
 tmp[2]=c[6];
 tmp[3]=c[2];
    addFace(tmp, p->col, 0.7f);
}
static Prop treeColliders[24];
   // solid trunks generated by addFoliage
#define MAX_TREE_COLLIDERS 24
static int  treeCollCount = 0;
// cheap deterministic landscape: grass tufts, bushes, low trees, flowers and
// rocks scattered around a procedural place. Uses only flat quads (grass) and
// simple boxes (everything else) so it stays within the face budget.
static void addRoyaleFaces(void);
static void addRoyGunFaces(const Box* h);
static void royBotAI(int index, Bot* b, float dt);
static void royOpenChest(int ci);
static u32 hash2(int a, int b)
{
    u32 h = (u32)(a * 374761393 + b * 668265263);
    h = (h ^ (h >> 13)) * 1274126177;
    return h ^ (h >> 16);
}
static void addGrassTuft(float x, float z, float r, u32 col)
{
    // two crossed flat blades, 0.15 m tall: reads as a tuft from any angle
    Vec3 a[4] = {
        {
 x-r, 0.15f, z }
,  {
 x+r, 0.15f, z }
,
        {
 x+r, 0.0f,  z }
,  {
 x-r, 0.0f,  z }
    }
;
    Vec3 b[4] = {
        {
 x, 0.15f, z-r }
,  {
 x, 0.15f, z+r }
,
        {
 x, 0.0f,  z+r }
,  {
 x, 0.0f,  z-r }
    }
;
    addFace(a, col, 1.0f);
    addFace(b, col, 0.85f);
}
static void addBoxProp(float x, float z, float w, float h, float d, u32 col)
{
    Prop p = {
 x, z, w, d, h, 0.0f, col, false }
;
    addPlaceProp(&p);
}
static void addFoliage(int map)
{
    // per-place palettes and counts
    u32 grassCol = (map == 1) ? 0x3E8E3EFF : (map == 2) ? 0x8FB08FFF : 0x57A057FF;
    u32 trunkCol  = 0x6B4A2BFF;
    u32 leafL     = 0x2E7D32FF;
 // light leaf
    u32 leafD     = 0x1F6B27FF;
 // dark leaf
    u32 bushCol   = 0x3D7A3DFF;
    u32 flowerCol[4] = {
 0xE84C6CFF, 0xF2C14AFF, 0x9B5CE8FF, 0xF2F2F2FF }
;
    // chill zone (1) is a forest clearing; dudes zone (2) a sparse park plaza;
    // play room (3) keeps a few garden trees at the edges
    int nTrees = (map == 1) ? 7 : 4;
    int nBush  = (map == 1) ? 8 : 5;
    int nRock  = (map == 1) ? 5 : 0;
    int nFlower= (map == 1) ? 10 : 6;
    int nGrass = (map == 1) ? 120 : 40;
    float treeRing = (map == 1) ? 9.0f : 14.0f;
    int i;
    for(i = 0;
 i < nTrees;
 i++){
        // ring of trees around the centre, clear of player props
        float a = hash2(11 + i*7, map) % 6283 / 1000.0f;
        float rr = treeRing + (hash2(31 + i*13, map) % 500) / 100.0f;
        float x = cosf(a) * rr, z = sinf(a) * rr;
        float h  = 2.2f + (hash2(29 + i*17, map) % 14) / 10.0f;
 // 2.2..3.6
        float w  = 1.6f + (hash2(43 + i*19, map) % 10) / 10.0f;
        // trunk: solid so you can't walk through
        Prop trunk = {
 x, z, 0.45f, 0.45f, h, 0.0f, trunkCol, true }
;
        addPlaceProp(&trunk);
        // remember the trunk as a collider too
        if(treeCollCount < MAX_TREE_COLLIDERS)
            treeColliders[treeCollCount++] = trunk;
        // two leaf layers: dark low, lighter high (both non-solid)
        addBoxProp(x, z, w, w*0.85f, w, leafD);
        addBoxProp(x, z, w*0.72f, w*0.6f, w*0.72f, leafL);
    }
    for(i = 0;
 i < nBush;
 i++){
        float a = hash2(71 + i*5, map) % 6283 / 1000.0f;
        float rr = 4.0f + (hash2(83 + i*11, map) % 600) / 100.0f;
        float x = cosf(a) * rr, z = sinf(a) * rr;
        float s = 0.5f + (hash2(97 + i*7, map) % 8) / 10.0f;
        addBoxProp(x, z, s, s*0.7f, s, bushCol);
    }
    for(i = 0;
 i < nRock;
 i++){
        float a = hash2(131 + i*9, map) % 6283 / 1000.0f;
        float rr = 5.8f + (hash2(139 + i*13, map) % 500) / 100.0f;
        float x = cosf(a) * rr, z = sinf(a) * rr;
        float s = 0.35f + (hash2(149 + i*17, map) % 4) / 10.0f;
        addBoxProp(x, z, s, s*0.55f, s, 0x9A9A9AFF);
    }
    for(i = 0;
 i < nFlower;
 i++){
        float a = hash2(173 + i*3, map) % 6283 / 1000.0f;
        float rr = 2.5f + (hash2(181 + i*7, map) % 700) / 100.0f;
        float x = cosf(a) * rr, z = sinf(a) * rr;
        u32 col = flowerCol[(hash2(191 + i*11, map) + 0xA5) % 4];
        addBoxProp(x, z, 0.14f, 0.3f, 0.14f, col);
    }
    // grass tufts across the whole field
    for(i = 0;
 i < nGrass;
 i++){
        float x = -30.0f + (hash2(211 + i*5, map) % 4000) / 100.0f;
 // -30..10
        float z = -30.0f + (hash2(223 + i*9, map) % 4000) / 100.0f;
        float r = 0.10f + (hash2(233 + i*13, map) % 8) / 100.0f;
        addGrassTuft(x, z, r, grassCol);
    }
    (void)trunkCol;
 (void)leafL;
 (void)leafD;
}
// draw the real dorm room from DormRoom v1.glb (room_model.h)
static void addRoomModelFaces(void)
{
    int pn;
    for(pn = 0;
 pn < RM_PART_COUNT;
 pn++){
        const RM_Part* part = &RM_PARTS[pn];
    
    u32 col = C2D_Color32((u8)(part->r*255.0f), (u8)(part->g*255.0f), (u8)(part->b*255.0f), 0xFF);
        int i;
    
    for(i = 0;
 i < part->faceCount * 9;
 i += 9){
            Vec3 v[3];
            int vi;
            for(vi = 0;
 vi < 3;
 vi++){
                v[vi].x = part->data[i + vi*3 + 0];
                v[vi].y = part->data[i + vi*3 + 1];
                v[vi].z = part->data[i + vi*3 + 2];
            }
            addTriFaceCull(v, col, part->cull, false);
        }
    }
}
// draw the simplified backrooms maze (backrooms_model.h, from Backroom.fbx):
// floor + walls, plus one flat ceiling quad added here (the model's ceiling
// pieces were dropped during simplification).
static void addBackroomsFaces(void){
    int pn;
    for(pn = 0;
 pn < BR_PART_COUNT;
 pn++){
        const BR_Part* part = &BR_PARTS[pn];
        u32 col = C2D_Color32((u8)(part->r*255.0f), (u8)(part->g*255.0f), (u8)(part->b*255.0f), 0xFF);
        int i;
        for(i = 0;
 i < part->faceCount * 9;
 i += 9){
            Vec3 v[3];
            int vi;
            for(vi = 0;
 vi < 3;
 vi++){
                v[vi].x = part->data[i + vi*3 + 0];
                v[vi].y = part->data[i + vi*3 + 1];
                v[vi].z = part->data[i + vi*3 + 2];
            }
            addTriFaceCull(v, col, part->cull, false);
        }
    }
    // flat yellow ceiling over the whole maze (walls reach ~2.61 m, ceiling at 2.60)    
Vec3 c[4] = {
        {
 BR_MIN_X, BR_CEIL_Y, BR_MIN_Z }
, {
 BR_MAX_X, BR_CEIL_Y, BR_MIN_Z }
,        {
 BR_MAX_X, BR_CEIL_Y, BR_MAX_Z }
, {
 BR_MIN_X, BR_CEIL_Y, BR_MAX_Z }
    }
;
    addFace(c, 0xBB9A5AFF, 0.9f);
}
// add a real Rec Room glove model (hand_model.h) at hand position/orientation.
// handPart: 0 = right glove (as authored), 1 = left glove (mirrored on X).
// roll: rotation around the view axis (idle hands lie sideways, palm in).
// squeeze: 0..1 fist-closing fraction (the hand curls around the pen).
static void addHandFaces(const Box* h, int handPart, float roll, float squeeze, float scale)
{
    const HM_Part* part = &HM_PARTS[handPart];
    const float S = 0.45f * scale;
    u32 col = custColor32(5, custIdx[5]);
 // gloves take the chosen glove colour
    float cY = gRYaw, sY = gSYaw;
    float cP = cosf(cam.pitch), sP = sinf(cam.pitch);
    float R[3] = {
 cY, 0.0f, -sY }
;
    float U[3] = {
 sY*sP, -cP, cY*sP }
;
    float F[3] = {
 sY*cP, sP, cY*cP }
;
    float cr = cosf(roll), sr = sinf(roll);
    float Rr[3] = {
 R[0]*cr + U[0]*sr, R[1]*cr + U[1]*sr, R[2]*cr + U[2]*sr }
;
    float Ur[3] = {
 -R[0]*sr + U[0]*cr, -R[1]*sr + U[1]*cr, -R[2]*sr + U[2]*cr }
;
    // fingers live near local y = +0.64; bend them forward over the fist    
const float curl = 1.4f * squeeze;
    const float hingeY = 0.30f;
    const float palmPush = 0.08f * squeeze;
    float cc = cosf(curl), sc = sinf(curl);
    int i;
    for(i = 0;
 i < part->faceCount * 9;
 i += 9){
        Vec3 v[3];
        int vi;
        for(vi = 0;
 vi < 3;
 vi++){
            float lx = part->data[i + vi*3 + 0] * S;
            float ly = part->data[i + vi*3 + 1] * S;
            float lz = part->data[i + vi*3 + 2] * S;
            if(ly > hingeY*S){
                float dy = ly - hingeY*S;
                float ny = hingeY*S + dy*cc - lz*sc;
                float nz = dy*sc + lz*cc;
                ly = ny;
                lz = nz - palmPush*S;
            }
            v[vi].x = lx*Rr[0] + ly*Ur[0] + lz*F[0] + h->pos.x;
            v[vi].y = lx*Rr[1] + ly*Ur[1] + lz*F[1] + h->pos.y;
            v[vi].z = lx*Rr[2] + ly*Ur[2] + lz*F[2] + h->pos.z;
        }
        // left hand (part 1) is mirrored on X, which flips the winding
        addTriFaceCull(v, col, true, handPart == 1);
    }
}
// draw the Maker Pen (bigger gun, no glove) at hand position.
// Local model: barrel along Z with the white tip at NEGATIVE Z, top at +Y,
// grip at -Y. The pen is turned 180 degrees (x->-R, z->+F) so the barrel
// points forward along the view axis: the top, trigger and white tip face the
// player instead of the muzzle looking back at the camera.
static void addPenFaces(const Box* h)
{
    const float S = 0.65f;
 // pen gun: bigger, no glove around it    
int pn;
    for(pn = 0;
 pn < PEN_PART_COUNT;
 pn++){
        const PEN_Part* part = &PEN_PARTS[pn];
        u32 col = C2D_Color32((u8)(part->r*255.0f), (u8)(part->g*255.0f), (u8)(part->b*255.0f), 0xFF);
        if(currentMap == ELEV_MAP && shopOwned[SHOP_GOLD_PEN]){
            // Lift Shop "GOLD PEN" (only works on CRAZY ELEVATOR): the whole
            // pen turns gold, keeping the
            // model's own light/dark shading from the part brightness
            float br = (part->r + part->g + part->b) / 3.0f;
            if(br > 1.0f) br = 1.0f;
            col = C2D_Color32((u8)(255.0f * br), (u8)(198.0f * br), (u8)(40.0f * br), 0xFF);
        }
        float cY = gRYaw, sY = gSYaw;
        float cP = cosf(cam.pitch), sP = sinf(cam.pitch);
        float R[3] = {
 cY, 0.0f, -sY }
;
        float U[3] = {
 sY*sP, -cP, cY*sP }
;
        float F[3] = {
 sY*cP, sP, cY*cP }
;
        int i;
        for(i = 0;
 i < part->faceCount * 9;
 i += 9){
            Vec3 v[3];
            int vi;
            for(vi = 0;
 vi < 3;
 vi++){
                float lx = part->data[i + vi*3 + 0] * S;
                float ly = part->data[i + vi*3 + 1] * S;
                float lz = part->data[i + vi*3 + 2] * S;
                v[vi].x = -lx*R[0] - ly*U[0] + lz*F[0] + h->pos.x;
                v[vi].y = -lx*R[1] - ly*U[1] + lz*F[1] + h->pos.y;
                v[vi].z = -lx*R[2] - ly*U[2] + lz*F[2] + h->pos.z;
            }
            addTriFaceCull(v, col, false, false);
 // pen is small, draw both sides
        }
    }
}
// medieval sword held in the right hand while in the theater. Sword's long
// axis is local Z (tip at +Z); map +Z -> -F so the blade points away from
// the camera, and swing tilts it with a roll around the view axis.
static void addSwordFaces(const Box* h, float swing){
    const float S = 0.85f;
    float cY = gRYaw, sY = gSYaw;
    float cP = cosf(cam.pitch), sP = sinf(cam.pitch);
    float R[3] = {
 cY, 0.0f, -sY }
;
    float U[3] = {
 sY*sP, -cP, cY*sP }
;
    float F[3] = {
 sY*cP, sP, cY*cP }
;
    float cr = cosf(swing), sr = sinf(swing);
    float Rr[3] = {
 R[0]*cr + U[0]*sr, R[1]*cr + U[1]*sr, R[2]*cr + U[2]*sr }
;
    float Ur[3] = {
 -R[0]*sr + U[0]*cr, -R[1]*sr + U[1]*cr, -R[2]*sr + U[2]*cr }
;
    int pn;
    for(pn = 0;
 pn < SW_PART_COUNT;
 pn++){
        const SW_Part* part = &SW_PARTS[pn];
        u32 col = C2D_Color32((u8)(part->r*255.0f), (u8)(part->g*255.0f), (u8)(part->b*255.0f), 0xFF);
        int i;
        for(i = 0;
 i < part->faceCount * 9;
 i += 9){
            Vec3 v[3];
            int vi;
            for(vi = 0;
 vi < 3;
 vi++){
                float lx = part->data[i + vi*3 + 0] * S;
                float ly = part->data[i + vi*3 + 1] * S;
                float lz = part->data[i + vi*3 + 2] * S;
                // blade tip is at +lz; map +Z -> +F so the blade points at/over
                // the camera and the handle stays in the fist
                v[vi].x = lx*Rr[0] - ly*Ur[0] + lz*F[0] + h->pos.x;
                v[vi].y = lx*Rr[1] - ly*Ur[1] + lz*F[1] + h->pos.y;
                v[vi].z = lx*Rr[2] - ly*Ur[2] + lz*F[2] + h->pos.z;
            }
            addTriFaceCull(v, col, true, false);
        }
    }
}
// paintball gun held in the hand: muzzle points away from the camera (-F).
// Local model: long axis is Z (muzzle at -Z by our scale); map -Z -> -F.
static void addPaintGunFaces(const Box* h)
{
    const float S = 1.5f;
    float cY = gRYaw, sY = gSYaw;
    float cP = cosf(cam.pitch), sP = sinf(cam.pitch);
    float R[3] = {
 cY, 0.0f, -sY }
;
    float U[3] = {
 sY*sP, -cP, cY*sP }
;
    float F[3] = {
 sY*cP, sP, cY*cP }
;
    int pn;
    for(pn = 0;
 pn < PB_PART_COUNT;
 pn++){
        const PB_Part* part = &PB_PARTS[pn];
        u32 col = C2D_Color32((u8)(part->r*255.0f), (u8)(part->g*255.0f), (u8)(part->b*255.0f), 0xFF);
        int i;
        for(i = 0;
 i < part->faceCount * 9;
 i += 9){
            Vec3 v[3];
            int vi;
            for(vi = 0;
 vi < 3;
 vi++){
                float lx = part->data[i + vi*3 + 0] * S;
                float ly = part->data[i + vi*3 + 1] * S;
                float lz = part->data[i + vi*3 + 2] * S;
                // same hand mapping as the sword: muzzle (+Z) points away from
                // the camera (into the world), grip hangs down (-ly*U)
                v[vi].x = lx*R[0] - ly*U[0] + lz*F[0] + h->pos.x;
                v[vi].y = lx*R[1] - ly*U[1] + lz*F[1] + h->pos.y;
                v[vi].z = lx*R[2] - ly*U[2] + lz*F[2] + h->pos.z;
            }
            addTriFaceCull(v, col, true, false);
        }
    }
}
// orange air-drawing stroke: a polyline of short camera-facing quads
static void addStrokeFaces(void)
{
    if(stroke.count < 2) return;
    int i;
    for(i = 0;
 i < stroke.count - 1;
 i++){
        Vec3 a = stroke.pts[i];
        Vec3 b = stroke.pts[i+1];
        Vec3 d = {
 b.x-a.x, b.y-a.y, b.z-a.z }
;
        float len = sqrtf(d.x*d.x + d.y*d.y + d.z*d.z);
        if(len < 0.001f) continue;
        int ink = (currentMap == ELEV_MAP) ? penInk : 0;
        u32 col = penInkHex(ink);
   // maker pen ink (shop colours only on CRAZY ELEVATOR; orange elsewhere, rainbow cycles)
        Vec3 halfR = {
 gRYaw*0.012f, 0.0f, -gSYaw*0.012f }
;
        Vec3 halfU = {
 gSYaw*gSPitch*0.012f, -gRPitch*0.012f, gRYaw*gSPitch*0.012f }
;
        Vec3 q[4] = {
            {
 a.x - halfR.x - halfU.x, a.y - halfR.y - halfU.y, a.z - halfR.z - halfU.z }
,            {
 a.x + halfR.x - halfU.x, a.y + halfR.y - halfU.y, a.z + halfR.z - halfU.z }
,            {
 b.x + halfR.x + halfU.x, b.y + halfR.y + halfU.y, b.z + halfR.z + halfU.z }
,            {
 b.x - halfR.x + halfU.x, b.y - halfR.y + halfU.y, b.z - halfR.z + halfU.z }
        }
;
    
    addFace(q, col, 1.0f);
    }
}
// ---------------- REC ROYALE (battle royale) ----------------
// A shrinking outdoor circle: the storm closes in, a rifle or pistol is in
// hand, three bots drop in, weapons and ammo lie on the ground to pick up.
#define ROY_R0 46.0f
#define ROY_R1 5.0f
#define ROY_T 150.0f
#define ROY_PERIOD 14.0f
#define ROY_ITEMS 4
#define ROY_NO_ITEM 4
#define ROY_GUN_SEMI 0
#define ROY_GUN_AK   1
#define ROY_GUN_SHOT 2
#define ROY_AMMO_CAP 120
static const char* const ROY_NAMES[ROY_ITEMS] = { "PISTOL", "RIFLE", "SHOTGUN", "AMMO" };
static const int   ROY_DMG[ROY_ITEMS]    = { 25, 18, 14, 0 };
static const float ROY_RATE[ROY_ITEMS]   = { 0.28f, 0.12f, 0.7f, 0.0f };
static const int   ROY_SHOT[ROY_ITEMS]   = { 1, 1, 5, 0 };
static const int   ROY_MAG[ROY_ITEMS]    = { 12, 30, 6, 0 };
static bool  royActive = false;
static float royT = 0.0f;
static float royCx = -6.0f, royCz = -6.0f;
static float royBoltCd = 0.0f;
static float royHitFlash = 0.0f;
static float royStormTick = 0.0f;
static float royPickCd = 0.0f;
static float royRecoil = 0.0f;
static float royFlashT = 0.0f;
static float royHitMarkT = 0.0f;
static float royTrailT = 0.0f;
static Vec3  royTrailA, royTrailB;
static int   royPlayerHp = 100;
static int   royKills = 0;
static int   royBotsAlive = 0;
static int   royGun = ROY_NO_ITEM;
static int   royAmmo = 0;
static bool  royDead = false;
static float royDeadT = 0.0f;
static bool  royWon = false;
static char  royMsg[48];
static float royMsgT = 0.0f;
typedef struct { bool alive; int hp; int gun; int ammo; float tp; float cd; } RoyBot;
static RoyBot royBot[MAX_BOTS];
typedef struct {
    float x, y, z;
    int   item;
    float ammo;
    int   mag;
    bool  taken;
    bool  dropped;
}
 RoyLoot;
#define ROY_MAX_LOOT 48
static RoyLoot royLoot[ROY_MAX_LOOT];
static int royLootCount = 0;
static const float ROY_START_X[4] = { -22.0f, 22.0f, -22.0f, 22.0f };
static const float ROY_START_Z[4] = { -26.0f, -26.0f, 16.0f, 16.0f };
static const float ROY_SELFT_X[4] = { -4.0f, 4.0f, -4.0f, 4.0f };
static const float ROY_SELFT_Z[4] = { 1.0f, 1.0f, 7.0f, 7.0f };
static float royFloorY(void){ return 0.0f; }
static float royRadius(void){
    if(royT >= ROY_T) return ROY_R1;
    return ROY_R0 + (ROY_R1 - ROY_R0) * (royT / ROY_T);
}
static u32 royItemColor(int item){
    if(item == ROY_GUN_SEMI) return 0x2E7DE8FF;
    if(item == ROY_GUN_AK)   return 0xF2A02AFF;
    if(item == ROY_GUN_SHOT) return 0xE05A2AFF;
    return 0xF2E04AFF;
}
static void roySetMsg(const char* m){
    strncpy(royMsg, m, sizeof(royMsg) - 1);
    royMsg[sizeof(royMsg) - 1] = 0;
    royMsgT = 2.2f;
}
static int royAddLoot(float x, float z, int item, float ammo, int mag, bool dropped){
    if(royLootCount >= ROY_MAX_LOOT) return -1;
    RoyLoot* lt = &royLoot[royLootCount];
    lt->x = x; lt->z = z; lt->y = royFloorY();
    lt->item = item; lt->ammo = ammo; lt->mag = mag;
    lt->taken = false; lt->dropped = dropped;
    return royLootCount++;
}
static void roySpawnLoot(void){
    int i;
    royLootCount = 0;
    royAddLoot(-30.0f, -22.0f, ROY_GUN_AK, 30.0f, 30, false);
    royAddLoot(-26.0f, -22.0f, ROY_ITEMS - 1, 30.0f, 0, false);
    royAddLoot( 30.0f,  -8.0f, ROY_GUN_SEMI, 24.0f, 12, false);
    royAddLoot( 34.0f,  -8.0f, ROY_ITEMS - 1, 24.0f, 0, false);
    royAddLoot(  4.0f,  20.0f, ROY_GUN_SHOT, 18.0f, 6, false);
    royAddLoot(  8.0f,  20.0f, ROY_ITEMS - 1, 18.0f, 0, false);
    royAddLoot(-16.0f,   4.0f, ROY_GUN_AK, 30.0f, 30, false);
    royAddLoot(-20.0f,   4.0f, ROY_ITEMS - 1, 30.0f, 0, false);
    for(i = 0; i < 16; i++){
        float a = (float)(hash2(911 + i * 7, ROY_MAP) % 6283) / 1000.0f;
        float rr = 8.0f + (float)(hash2(919 + i * 11, ROY_MAP) % 3000) / 100.0f;
        if(rr > 40.0f) rr = 8.0f + (rr - 8.0f) * 0.8f;
        int it = (int)(hash2(929 + i * 13, ROY_MAP) % 4);
        if(it == ROY_ITEMS - 1) royAddLoot(cosf(a) * rr, sinf(a) * rr, it, 12.0f, 0, false);
        else royAddLoot(cosf(a) * rr, sinf(a) * rr, it, (float)ROY_MAG[it], ROY_MAG[it], false);
    }
}
// ---- houses you can walk into, each with a chest that hands out a skin ----
// centre (x,z), half-width hw, half-depth hd, wall height wh;
// doorDir: 0 = -Z wall, 1 = +Z wall, 2 = -X wall, 3 = +X wall, gap 2*hg wide
typedef struct { float x, z, hw, hd, wh; int doorDir; float hg; } RoyHouse;
#define ROY_HOUSES 9
static const RoyHouse ROY_HOUSE[ROY_HOUSES] = {
    { -10.0f,  -5.0f, 3.0f, 3.2f, 3.0f, 3, 0.70f },   // the barn, door in its +X wall
    { -30.0f,  18.0f, 3.0f, 2.6f, 2.7f, 1, 0.70f },
    {  26.0f,  20.0f, 3.2f, 2.8f, 2.8f, 1, 0.70f },
    { -16.0f, -18.0f, 3.0f, 2.6f, 2.6f, 0, 0.70f },
    {  16.0f, -18.0f, 3.0f, 2.6f, 2.6f, 0, 0.70f },
    {  33.0f, -10.0f, 2.8f, 2.6f, 2.6f, 2, 0.70f },
    {   6.0f,  30.0f, 3.0f, 2.6f, 2.6f, 1, 0.70f },
    { -36.0f,   4.0f, 2.6f, 2.4f, 2.5f, 3, 0.70f },
    { -10.0f, -34.0f, 2.8f, 2.5f, 2.5f, 0, 0.70f },
};
static const u32 ROY_HOUSE_COL[ROY_HOUSES] = {
    0xB08968FF, 0x9C8672FF, 0xA9896BFF, 0x9C8672FF, 0xB0906EFF,
    0xA9896BFF, 0x9C8672FF, 0xB0906EFF, 0xA9896BFF,
};
// chests: one in every house (opposite its door) + one out in the open
typedef struct { float x, z; bool broken; } RoyChest;
#define ROY_CHESTS 10
static RoyChest royChest[ROY_CHESTS] = {
    { -12.3f,  -5.0f, false }, { -30.0f,  15.9f, false },
    {  26.0f,  17.7f, false }, { -16.0f, -15.9f, false },
    {  16.0f, -15.9f, false }, {  35.1f, -10.0f, false },
    {   6.0f,  27.9f, false }, { -37.95f,  4.0f, false },
    { -10.0f, -32.0f, false }, {   0.0f, -30.0f, false },
};
static int royChestHits = 0;     // shots landed on the chest we are aiming at
static int royChestIdx = -1;     // which chest that is
// the look a chest hands out: colours + hat/scarf style + name for the HUD
typedef struct { int skin, shirt, hair, hat, hatStyle, scarf, scarfStyle; const char* name; } RoyLook;
static const RoyLook ROY_LOOKS[ROY_CHESTS] = {
    { 3,  6,  2,  7, 1,  7, 1, "RED SHIRT + BROWN HAIR" },
    { 5, 12, 0, 11, 1, 11, 2, "BLUE SHIRT + WRAP SCARF" },
    { 7,  7,  4,  6, 1,  8, 2, "ORANGE SHIRT + ORANGE WRAP" },
    { 1,  9, 11,  9, 1,  9, 1, "GREEN SHIRT + BLONDE HAIR" },
    { 9, 13,  1, 13, 1, 12, 1, "PURPLE SHIRT + PURPLE BEANIE" },
    { 4,  0,  8,  4, 1,  4, 2, "WHITE SHIRT + BLACK WRAP" },
    { 2, 10,  5, 10, 1,  0, 2, "TEAL SHIRT + TEAL WRAP" },
    { 6, 14,  9, 14, 1, 14, 1, "TAN SHIRT + TAN BEANIE" },
    { 8,  4,  3, 15, 1,  6, 1, "DARK SHIRT + RED SCARF" },
    { 0,  8, 10,  8, 1, 15, 1, "YELLOW SHIRT + SILVER HAIR" },
};
static void royAddBoxAt(float x, float z, float w, float h, float d, float y, u32 col, bool solid){
    if(royPropCount >= 256) return;
    Prop* p = &royProps[royPropCount++];
    p->x = x; p->z = z; p->w = w; p->d = d; p->h = h; p->y = y; p->col = col; p->solid = solid;
}
static void royAddBox(float x, float z, float w, float h, float d, u32 col, bool solid){
    royAddBoxAt(x, z, w, h, d, 0.0f, col, solid);
}
// build the arena once: open field, fence ring, barn, crates and trees
static void royBuildMap(void){
    int i;
    royPropCount = 0;
    // perimeter fence: 20 posts around the outer ring (decoration; the
    // player is kept inside by the radial clamp in royUpdate)
    for(i = 0; i < 20; i++){
        float a = i * (6.2832f / 20.0f);
        royAddBox(cosf(a) * 49.0f, sinf(a) * 49.0f, 0.8f, 2.6f, 0.8f, 0x8A6A3AFF, false);
    }
    // houses: four solid walls with one door gap each + a flat roof slab
    for(i = 0; i < ROY_HOUSES; i++){
        const RoyHouse* h = &ROY_HOUSE[i];
        float x0 = h->x - h->hw, x1 = h->x + h->hw;
        float z0 = h->z - h->hd, z1 = h->z + h->hd;
        float t = 0.30f, w = h->wh;
        u32 c = ROY_HOUSE_COL[i];
        float lx = h->hw - h->hg;
        float lz = h->hd - h->hg;
        if(h->doorDir == 0){
            royAddBox(h->x - (h->hg + lx * 0.5f), z0, lx, w, t, c, true);
            royAddBox(h->x + (h->hg + lx * 0.5f), z0, lx, w, t, c, true);
            royAddBox(h->x, z1, h->hw * 2.0f, w, t, c, true);
        }
        else if(h->doorDir == 1){
            royAddBox(h->x, z0, h->hw * 2.0f, w, t, c, true);
            royAddBox(h->x - (h->hg + lx * 0.5f), z1, lx, w, t, c, true);
            royAddBox(h->x + (h->hg + lx * 0.5f), z1, lx, w, t, c, true);
        }
        else {
            royAddBox(h->x, z0, h->hw * 2.0f, w, t, c, true);
            royAddBox(h->x, z1, h->hw * 2.0f, w, t, c, true);
        }
        if(h->doorDir == 2){
            royAddBox(x0, h->z - (h->hg + lz * 0.5f), t, w, lz, c, true);
            royAddBox(x0, h->z + (h->hg + lz * 0.5f), t, w, lz, c, true);
            royAddBox(x1, h->z, t, w, h->hd * 2.0f, c, true);
        }
        else if(h->doorDir == 3){
            royAddBox(x0, h->z, t, w, h->hd * 2.0f, c, true);
            royAddBox(x1, h->z - (h->hg + lz * 0.5f), t, w, lz, c, true);
            royAddBox(x1, h->z + (h->hg + lz * 0.5f), t, w, lz, c, true);
        }
        else {
            royAddBox(x0, h->z, t, w, h->hd * 2.0f, c, true);
            royAddBox(x1, h->z, t, w, h->hd * 2.0f, c, true);
        }
        royAddBoxAt(h->x, h->z, h->hw * 2.0f + 0.7f, 0.22f, h->hd * 2.0f + 0.7f, w, 0x4A3428FF, false);
        royAddBoxAt(h->x, h->z, h->hw * 1.3f, 0.35f, h->hd * 1.3f, w + 0.22f, 0x5A4030FF, false);
    }
    // chests: wooden box with a gold band (solid, so you walk up to them)
    for(i = 0; i < ROY_CHESTS; i++){
        royAddBox(royChest[i].x, royChest[i].z, 0.95f, 0.62f, 0.62f, 0x7A4A1EFF, true);
        royAddBoxAt(royChest[i].x, royChest[i].z, 0.99f, 0.12f, 0.66f, 0.40f, 0xD8B13AFF, false);
    }
    // crates scattered around
    for(i = 0; i < 12; i++){
        float a = (float)(hash2(31 + i * 5, ROY_MAP) % 6283) / 1000.0f;
        float rr = 10.0f + (float)(hash2(43 + i * 7, ROY_MAP) % 2600) / 100.0f;
        royAddBox(cosf(a) * rr, sinf(a) * rr, 1.2f, 1.1f, 1.2f, 0xA8793AFF, true);
    }
    // trees: trunk solid, two leaf layers decorative
    for(i = 0; i < 14; i++){
        float a = (float)(hash2(71 + i * 9, ROY_MAP) % 6283) / 1000.0f;
        float rr = 20.0f + (float)(hash2(83 + i * 11, ROY_MAP) % 2600) / 100.0f;
        float x = cosf(a) * rr, z = sinf(a) * rr;
        float h = 2.6f + (float)(hash2(29 + i * 17, ROY_MAP) % 16) / 10.0f;
        float w = 2.0f + (float)(hash2(43 + i * 19, ROY_MAP) % 10) / 10.0f;
        royAddBox(x, z, 0.5f, h, 0.5f, 0x6B4A2BFF, true);
        royAddBoxAt(x, z, w, w * 0.8f, w, h - w * 0.62f, 0x2E7D32FF, false);
        royAddBoxAt(x, z, w * 0.7f, w * 0.55f, w * 0.7f, h - w * 0.20f, 0x4E9E3EFF, false);
    }
}
// draw the arena: grass ground, props, the storm ring and the item cards
static void addRoyaleFaces(void){
    int i;
    Vec3 g[4] = { { -56.0f, 0.0f, -56.0f }, { 56.0f, 0.0f, -56.0f },
                  { 56.0f, 0.0f, 56.0f }, { -56.0f, 0.0f, 56.0f } };
    addFace(g, 0x4E8A3AFF, 1.0f);
    // grass tufts for texture
    for(i = 0; i < 70; i++){
        float x = -48.0f + (float)(hash2(211 + i * 5, ROY_MAP) % 9600) / 100.0f;
        float z = -48.0f + (float)(hash2(223 + i * 9, ROY_MAP) % 9600) / 100.0f;
        float r = 0.12f + (float)(hash2(233 + i * 13, ROY_MAP) % 9) / 100.0f;
        addGrassTuft(x, z, r, 0x3E8E3EFF);
    }
    for(i = 0; i < royPropCount; i++) addPlaceProp(&royProps[i]);
    // broken chests glow gold on top
    for(i = 0; i < ROY_CHESTS; i++){
        if(!royChest[i].broken) continue;
        float cx = royChest[i].x, cz = royChest[i].z;
        Vec3 q[4] = { { cx - 0.48f, 0.66f, cz - 0.31f }, { cx + 0.48f, 0.66f, cz - 0.31f },
                      { cx + 0.48f, 0.66f, cz + 0.31f }, { cx - 0.48f, 0.66f, cz + 0.31f } };
        addFace(q, 0xF2D24AFF, 1.0f);
    }
    // storm ring: 32 translucent red wall quads on a circle
    float rad = royRadius();
    for(i = 0; i < 32; i++){
        float a0 = i * (6.2832f / 32.0f), a1 = (i + 1) * (6.2832f / 32.0f);
        Vec3 q[4] = {
            { royCx + cosf(a0) * rad, 0.0f,  royCz + sinf(a0) * rad },
            { royCx + cosf(a1) * rad, 0.0f,  royCz + sinf(a1) * rad },
            { royCx + cosf(a1) * rad, 7.0f,  royCz + sinf(a1) * rad },
            { royCx + cosf(a0) * rad, 7.0f,  royCz + sinf(a0) * rad }
        };
        addShadowQuad(q, C2D_Color32(0xC0, 0x2A, 0xFF, 0x66));
    }
    // item cards: a coloured quad floating over each item on the ground
    for(i = 0; i < royLootCount; i++){
        const RoyLoot* lt = &royLoot[i];
        if(lt->taken) continue;
        float hz = lt->y + 0.55f + 0.06f * sinf(gameTime * 3.0f + (float)i);
        Vec3 q[4] = {
            { lt->x - 0.22f, hz - 0.22f, lt->z }, { lt->x + 0.22f, hz - 0.22f, lt->z },
            { lt->x + 0.22f, hz + 0.22f, lt->z }, { lt->x - 0.22f, hz + 0.22f, lt->z }
        };
        addFace(q, royItemColor(lt->item), 1.0f);
    }
}
// ---- Rec Royale guns: detailed multi-part weapon models ----
// What a held gun looks like: first person = the right hand (h),
// third person = in front of the avatar's chest (it faces the look dir).
static void royGunAnchor(Vec3* o, float R[3], float U[3], float F[3], const Box* h)
{
    float cY = gRYaw, sY = gSYaw, cP = gRPitch, sP = gSPitch;
    R[0] = cY;    R[1] = 0.0f; R[2] = -sY;
    U[0] = sY*sP; U[1] = -cP;  U[2] = cY*sP;
    F[0] = sY*cP; F[1] = sP;   F[2] = cY*cP;
    if(thirdPerson){
        o->x = cam.pos.x + R[0]*0.22f + U[0]*0.35f + F[0]*0.42f;
        o->y = cam.pos.y + R[1]*0.22f + U[1]*0.35f + F[1]*0.42f;
        o->z = cam.pos.z + R[2]*0.22f + U[2]*0.35f + F[2]*0.42f;
    } else if(h){
        o->x = h->pos.x; o->y = h->pos.y; o->z = h->pos.z;
    } else {
        o->x = cam.pos.x; o->y = cam.pos.y; o->z = cam.pos.z;
    }
}
// one shaded box part of a gun: centre (cx,cy,cz) and size (sx,sy,sz) in the
// gun's local axes (x right, y up, z muzzle), scaled by S, faces shaded by br.
static void royGunBox(const Vec3* o, const float R[3], const float U[3], const float F[3],
                      float S, float cx, float cy, float cz, float sx, float sy, float sz, u32 col, float br)
{
    Vec3 c[8];
    int k;
    for(k = 0; k < 8; k++){
        float lx = (cx + ((k & 1) ? 0.5f : -0.5f) * sx) * S;
        float ly = (cy + ((k & 2) ? 0.5f : -0.5f) * sy) * S;
        float lz = (cz + ((k & 4) ? 0.5f : -0.5f) * sz) * S;
        c[k].x = lx*R[0] + ly*U[0] + lz*F[0] + o->x;
        c[k].y = lx*R[1] + ly*U[1] + lz*F[1] + o->y;
        c[k].z = lx*R[2] + ly*U[2] + lz*F[2] + o->z;
    }
    Vec3 q[4];
    q[0]=c[4]; q[1]=c[6]; q[2]=c[7]; q[3]=c[5]; addFace(q, col, br*0.90f); // front (+z)
    q[0]=c[0]; q[1]=c[1]; q[2]=c[3]; q[3]=c[2]; addFace(q, col, br*0.70f); // back (-z)
    q[0]=c[2]; q[1]=c[3]; q[2]=c[7]; q[3]=c[6]; addFace(q, col, br*1.00f); // top (+y)
    q[0]=c[0]; q[1]=c[1]; q[2]=c[5]; q[3]=c[4]; addFace(q, col, br*0.50f); // bottom (-y)
    q[0]=c[1]; q[1]=c[3]; q[2]=c[7]; q[3]=c[5]; addFace(q, col, br*0.80f); // right (+x)
    q[0]=c[0]; q[1]=c[2]; q[2]=c[6]; q[3]=c[4]; addFace(q, col, br*0.80f); // left (-x)
}
// the held gun + recoil kick, muzzle flash and bullet tracer.
// Works in first person (h = right hand) and third person.
static void addRoyGunFaces(const Box* h)
{
    if(royGun == ROY_NO_ITEM) return;
    Vec3 o;
    float R[3], U[3], F[3];
    royGunAnchor(&o, R, U, F, h);
    // the camera U axis points down; flip it so gun-local +y is up
    U[0] = -U[0]; U[1] = -U[1]; U[2] = -U[2];
    // per-gun size so it reads big in the corner of the screen like a real FPS
    float S = (royGun == ROY_GUN_SHOT) ? 1.6f : (royGun == ROY_GUN_AK) ? 1.2f : 2.0f;
    // recoil kick: the gun jerks back toward the shooter for a few frames
    float back = royRecoil * 0.05f * S;
    o.x -= F[0]*back; o.y -= F[1]*back; o.z -= F[2]*back;
    if(royGun == ROY_GUN_AK){
        // assault rifle: wooden stock and handguard, stamped receiver, gas
        // tube, stepped magazine, sights, charging handle and muzzle brake
        royGunBox(&o,R,U,F,S, 0.0f,-0.020f,-0.270f, 0.050f,0.075f,0.240f, 0x7A4A22FF, 0.90f);
        royGunBox(&o,R,U,F,S, 0.0f,-0.020f,-0.400f, 0.056f,0.090f,0.022f, 0x2A2A2EFF, 0.85f);
        royGunBox(&o,R,U,F,S, 0.0f, 0.000f, 0.000f, 0.058f,0.088f,0.340f, 0x3C3F45FF, 0.95f);
        royGunBox(&o,R,U,F,S, 0.0f, 0.048f, 0.020f, 0.050f,0.020f,0.300f, 0x2C2E33FF, 0.90f);
        royGunBox(&o,R,U,F,S, 0.0f, 0.000f, 0.260f, 0.060f,0.066f,0.220f, 0x8A5426FF, 0.95f);
        royGunBox(&o,R,U,F,S, 0.0f, 0.048f, 0.270f, 0.032f,0.028f,0.200f, 0x2E3036FF, 0.90f);
        royGunBox(&o,R,U,F,S, 0.0f, 0.000f, 0.460f, 0.024f,0.024f,0.260f, 0x23252AFF, 0.90f);
        royGunBox(&o,R,U,F,S, 0.0f, 0.000f, 0.610f, 0.036f,0.036f,0.055f, 0x1A1B1EFF, 0.85f);
        royGunBox(&o,R,U,F,S, 0.0f, 0.038f, 0.500f, 0.014f,0.055f,0.020f, 0x1A1B1EFF, 0.85f);
        royGunBox(&o,R,U,F,S, 0.0f, 0.062f, 0.100f, 0.030f,0.018f,0.030f, 0x1A1B1EFF, 0.85f);
        royGunBox(&o,R,U,F,S, 0.0f,-0.095f, 0.100f, 0.040f,0.110f,0.070f, 0x4A4D52FF, 0.90f);
        royGunBox(&o,R,U,F,S, 0.0f,-0.175f, 0.145f, 0.040f,0.090f,0.062f, 0x4A4D52FF, 0.85f);
        royGunBox(&o,R,U,F,S, 0.0f,-0.095f,-0.110f, 0.040f,0.120f,0.055f, 0x6A3E1EFF, 0.90f);
        royGunBox(&o,R,U,F,S, 0.0f,-0.062f,-0.040f, 0.018f,0.014f,0.060f, 0x2A2A2EFF, 0.85f);
        royGunBox(&o,R,U,F,S, 0.034f,0.020f,0.040f, 0.014f,0.018f,0.050f, 0x50535AFF, 0.90f);
    } else if(royGun == ROY_GUN_SHOT){
        // pump shotgun: wooden stock and pump, twin tubes, bead sight
        royGunBox(&o,R,U,F,S, 0.0f,-0.030f,-0.280f, 0.055f,0.085f,0.260f, 0x7A4A22FF, 0.90f);
        royGunBox(&o,R,U,F,S, 0.0f,-0.030f,-0.420f, 0.060f,0.095f,0.022f, 0x2A2A2EFF, 0.85f);
        royGunBox(&o,R,U,F,S, 0.0f, 0.000f, 0.000f, 0.062f,0.082f,0.240f, 0x3C3F45FF, 0.95f);
        royGunBox(&o,R,U,F,S, 0.0f, 0.022f, 0.360f, 0.030f,0.030f,0.500f, 0x23252AFF, 0.90f);
        royGunBox(&o,R,U,F,S, 0.0f,-0.024f, 0.340f, 0.028f,0.028f,0.460f, 0x2A2C30FF, 0.85f);
        royGunBox(&o,R,U,F,S, 0.0f,-0.020f, 0.260f, 0.062f,0.058f,0.180f, 0x8A5426FF, 0.95f);
        royGunBox(&o,R,U,F,S, 0.0f, 0.022f, 0.615f, 0.036f,0.036f,0.028f, 0x1A1B1EFF, 0.85f);
        royGunBox(&o,R,U,F,S, 0.0f, 0.046f, 0.590f, 0.014f,0.014f,0.014f, 0xE8E8E8FF, 1.00f);
        royGunBox(&o,R,U,F,S, 0.0f,-0.100f,-0.100f, 0.040f,0.110f,0.050f, 0x6A3E1EFF, 0.90f);
    } else {
        // semi-auto pistol: slide, frame, barrel, grip, sights, hammer
        royGunBox(&o,R,U,F,S, 0.0f, 0.000f, 0.020f, 0.048f,0.045f,0.220f, 0x3C3F45FF, 0.95f);
        royGunBox(&o,R,U,F,S, 0.0f,-0.032f, 0.020f, 0.044f,0.028f,0.190f, 0x2A2C30FF, 0.90f);
        royGunBox(&o,R,U,F,S, 0.0f, 0.002f, 0.135f, 0.030f,0.030f,0.030f, 0x151518FF, 0.90f);
        royGunBox(&o,R,U,F,S, 0.0f,-0.085f,-0.070f, 0.046f,0.110f,0.060f, 0x4A3A2EFF, 0.90f);
        royGunBox(&o,R,U,F,S, 0.0f,-0.055f, 0.000f, 0.016f,0.012f,0.050f, 0x222226FF, 0.85f);
        royGunBox(&o,R,U,F,S, 0.0f, 0.030f, 0.110f, 0.010f,0.012f,0.015f, 0x1A1B1EFF, 0.85f);
        royGunBox(&o,R,U,F,S, 0.0f, 0.030f,-0.070f, 0.028f,0.012f,0.015f, 0x1A1B1EFF, 0.85f);
        royGunBox(&o,R,U,F,S, 0.0f, 0.025f,-0.085f, 0.018f,0.020f,0.020f, 0x2A2C30FF, 0.85f);
    }
    // the hands hold the gun: right glove around the grip, left glove under
    // the fore-end (rifle handguard / shotgun pump) or cupping the pistol grip
    {
        float rgy, rgz, lgy, lgz, lgx;
        // rifle/shotgun: no left glove on screen (looked wrong); the pistol keeps both hands
        if(royGun == ROY_GUN_AK){ rgy = -0.279f; rgz = -0.11f; lgy = 0.0f; lgz = 0.17f; lgx = 0.0f; }
        else if(royGun == ROY_GUN_SHOT){ rgy = -0.248f; rgz = -0.10f; lgy = 0.0f; lgz = 0.19f; lgx = 0.0f; }
        else { rgy = -0.085f; rgz = -0.07f; lgy = -0.12f; lgz = -0.075f; lgx = -0.03f; }
        Box hb;
        memset(&hb, 0, sizeof(hb));
        hb.pos.x = o.x + U[0]*rgy*S + F[0]*rgz*S;
        hb.pos.y = o.y + U[1]*rgy*S + F[1]*rgz*S;
        hb.pos.z = o.z + U[2]*rgy*S + F[2]*rgz*S;
        addHandFaces(&hb, 0, 0.0f, 0.85f, 0.5f);
        hb.pos.x = o.x + R[0]*lgx*S + U[0]*lgy*S + F[0]*lgz*S;
        hb.pos.y = o.y + R[1]*lgx*S + U[1]*lgy*S + F[1]*lgz*S;
        hb.pos.z = o.z + R[2]*lgx*S + U[2]*lgy*S + F[2]*lgz*S;
        if(royGun != ROY_GUN_AK && royGun != ROY_GUN_SHOT)
            addHandFaces(&hb, 1, 0.0f, 0.85f, 0.5f);
    }
    // muzzle flash: two crossed billboards at the muzzle while royFlashT runs
    if(royFlashT > 0.0f){
        float mz = ((royGun == ROY_GUN_SHOT) ? 0.640f : (royGun == ROY_GUN_AK) ? 0.650f : 0.160f) * S;
        float my = (royGun == ROY_GUN_SHOT) ? 0.022f * S : 0.0f;
        Vec3 p;
        p.x = o.x + U[0]*my + F[0]*mz; p.y = o.y + U[1]*my + F[1]*mz; p.z = o.z + U[2]*my + F[2]*mz;
        float fs = (0.09f * (royFlashT / 0.07f) + 0.04f) * S;
        u32 fc = (royFlashT > 0.04f) ? 0xFFF2A8FF : 0xFFB23AFF;
        Vec3 q1[4] = {
            { p.x - R[0]*fs, p.y - R[1]*fs, p.z - R[2]*fs },
            { p.x + U[0]*fs, p.y + U[1]*fs, p.z + U[2]*fs },
            { p.x + R[0]*fs, p.y + R[1]*fs, p.z + R[2]*fs },
            { p.x - U[0]*fs, p.y - U[1]*fs, p.z - U[2]*fs }
        };
        addFace(q1, fc, 1.0f);
        Vec3 q2[4] = {
            { p.x - F[0]*fs*0.8f - U[0]*fs*0.5f, p.y - F[1]*fs*0.8f - U[1]*fs*0.5f, p.z - F[2]*fs*0.8f - U[2]*fs*0.5f },
            { p.x - F[0]*fs*0.8f + U[0]*fs*0.5f, p.y - F[1]*fs*0.8f + U[1]*fs*0.5f, p.z - F[2]*fs*0.8f + U[2]*fs*0.5f },
            { p.x + F[0]*fs*1.7f + U[0]*fs*0.35f, p.y + F[1]*fs*1.7f + U[1]*fs*0.35f, p.z + F[2]*fs*1.7f + U[2]*fs*0.35f },
            { p.x + F[0]*fs*1.7f - U[0]*fs*0.35f, p.y + F[1]*fs*1.7f - U[1]*fs*0.35f, p.z + F[2]*fs*1.7f - U[2]*fs*0.35f }
        };
        addFace(q2, 0xFFE07AFF, 1.0f);
    }
    // bullet tracer: a thin glowing ribbon from the muzzle to the hit point
    if(royTrailT > 0.0f){
        Vec3 a = royTrailA, b = royTrailB;
        float w = 0.020f;
        Vec3 q[4] = {
            { a.x - R[0]*w, a.y - R[1]*w, a.z - R[2]*w },
            { a.x + R[0]*w, a.y + R[1]*w, a.z + R[2]*w },
            { b.x + R[0]*w, b.y + R[1]*w, b.z + R[2]*w },
            { b.x - R[0]*w, b.y - R[1]*w, b.z - R[2]*w }
        };
        addFace(q, 0xFFE9A0FF, 0.60f);
    }
}
static void buildWorldFaces(void)
{
    faceCount = 0;
    treeCollCount = 0;
   // trunks are regenerated every frame like the faces
    if(currentMap == 0){
        // real dorm room shell + furniture from DormRoom v1.glb (room_model.h)
        addRoomModelFaces();
    }
 else if(currentMap == ELEV_MAP){
        // crazy elevator: shaft, moving cabin and floor
        drawElevatorFaces();
    }
 else if(currentMap == PB_MAP){
        // paintball arena (dedicated map)
        addPaintballArena();
    }
 else if(currentMap == DB_MAP){
        // dodgeball gym (dedicated map)
        addDodgeballGym();
    }
 else if(currentMap == BR_MAP){
        // backrooms maze (dedicated map)
        addBackroomsFaces();
    }
    else if(currentMap == ROY_MAP){
        addRoyaleFaces();
    }
 else {
        // procedural places: chill zone / dudes zone / play room / memorial / theater
        u32 ground = 0x2E4A2EFF;
 // grass green default
        if(currentMap == 2)      ground = 0x8F8F96FF;
 // stone plaza
        else if(currentMap == 3) ground = 0xD8B47EFF;
 // wood deck
        else if(currentMap == 4) ground = 0x6B6B72FF;
 // slate
        else if(currentMap == 5) ground = 0x5A2D0CFF;
 // theater: dark wood stage
        else if(currentMap == OBBY_MAP) ground = 0xE8401CFF;
 // lava under the obby
        else if(currentMap == BDAY_MAP) ground = 0xF2B8D0FF;
 // happy birthday: party pink
        else if(currentMap == CRE_MAP){
            // create room: floor depends on the chosen sandbox style
            ground = (creStyle == 1) ? 0x4E8A3AFF : (creStyle == 2) ? 0xC08A44FF : 0xDFE3E9FF;
        }
        Vec3 v[4] = {
            {
 -35.0f, 0.0f, -35.0f }
, {
 35.0f, 0.0f, -35.0f }
,
            {
 35.0f, 0.0f, 35.0f }
,   {
 -35.0f, 0.0f, 35.0f }
        }
;
        if(currentMap != RC_MAP) addFace(v, ground, 1.0f);
        // grass tufts, trees, bushes, flowers and rocks for forest/plaza maps
        if(currentMap == 1 || currentMap == 2 || currentMap == 3) addFoliage(currentMap);
        if(currentMap == 5) drawTheaterFaces();
   // theater stage + goblins
        if(currentMap == BDAY_MAP) drawBirthdayFaces();
        if(currentMap == RC_MAP) drawRecCenterFaces();
   // birthday cake candles, balloons, confetti
        int n = 0;
        const Prop* props = placeProps(currentMap, &n);
        int i;
        if(currentMap != RC_MAP)   // RC: invisible colliders, the model is the visuals
        for(i = 0;
 i < n;
 i++)
            addPlaceProp(&props[i]);
    }
    // rec royale: a coloured card floating where an item lies on the ground
    if(royActive){
        int li;
        for(li = 0; li < royLootCount; li++){
            const RoyLoot* lt = &royLoot[li];
            if(lt->taken) continue;
            float hz = lt->y + 0.55f + 0.06f * sinf(gameTime * 3.0f + (float)li);
            Vec3 q[4] = {
                { lt->x - 0.22f, hz - 0.22f, lt->z }, { lt->x + 0.22f, hz - 0.22f, lt->z },
                { lt->x + 0.22f, hz + 0.22f, lt->z }, { lt->x - 0.22f, hz + 0.22f, lt->z }
            };
            addFace(q, royItemColor(lt->item), 1.0f);
        }
    }
    // paintball: draw the splats as flat quads lying on the floor
    if(pbActive){
        int si;
        for(si = 0;
 si < pbSplatCount;
 si++){
            Vec3 s = pbSplats[si];
            float r = 0.22f;
            Vec3 q[4] = {
                {
 s.x-r, s.y+0.02f, s.z-r }
, {
 s.x+r, s.y+0.02f, s.z-r }
,
                {
 s.x+r, s.y+0.02f, s.z+r }
, {
 s.x-r, s.y+0.02f, s.z+r }
            }
;
            addFace(q, pbSplatsCol[si], 1.0f);
        }
        // paintball bullets: blue (player) / red (bot) balls flying through the arena
        int bl;
        for(bl = 0;
 bl < pbBulletCount;
 bl++){
            Vec3 p = pbBullets[bl].pos;
            float r = 0.09f;
            Vec3 q[4] = {
                {
 p.x-r, p.y-r, p.z }
, {
 p.x+r, p.y-r, p.z }
,
                {
 p.x+r, p.y+r, p.z }
, {
 p.x-r, p.y+r, p.z }
            }
;
            addFace(q, pbBullets[bl].isPlayer ? 0x2E7DE8FF : 0xF24A4AFF, 1.0f);
        }
    }
    // dodgeball: flying balls (red = player, blue = bot)
    if(dbActive){
        int db;
        for(db = 0;
 db < dbBallCount;
 db++){
            Vec3 p = dbBalls[db].pos;
            float r = 0.13f;
            Vec3 q[4] = {
                {
 p.x-r, p.y-r, p.z }
, {
 p.x+r, p.y-r, p.z }
,
                {
 p.x+r, p.y+r, p.z }
, {
 p.x-r, p.y+r, p.z }
            }
;
            addFace(q, dbBalls[db].isPlayer ? 0xE02020FF : 0x2E7DE8FF, 1.0f);
        }
    }
    // create mode: placed cubes and balls, standing on the floor
    if(currentMap == CRE_MAP && sandCount > 0){
        int so;
        for(so = 0;
 so < sandCount;
 so++){
            SandObj* o = &sandObjs[so];
            if(o->type == 0){
                // cube: 6 faces
                float s = o->size;
                float x = o->pos.x, y = o->pos.y, z = o->pos.z;
                Vec3 f[6][4] = {
                    {
 {
x-s,y-s,z-s}
,{
x+s,y-s,z-s}
,{
x+s,y-s,z+s}
,{
x-s,y-s,z+s}
 }
, // bottom
                    {
 {
x-s,y+s,z-s}
,{
x-s,y+s,z+s}
,{
x+s,y+s,z+s}
,{
x+s,y+s,z-s}
 }
, // top
                    {
 {
x-s,y-s,z-s}
,{
x-s,y+s,z-s}
,{
x-s,y+s,z+s}
,{
x-s,y-s,z+s}
 }
, // left
                    {
 {
x+s,y-s,z-s}
,{
x+s,y-s,z+s}
,{
x+s,y+s,z+s}
,{
x+s,y+s,z-s}
 }
, // right
                    {
 {
x-s,y-s,z-s}
,{
x-s,y-s,z+s}
,{
x+s,y-s,z+s}
,{
x+s,y-s,z-s}
 }
, // back
                    {
 {
x-s,y-s,z+s}
,{
x+s,y-s,z+s}
,{
x+s,y+s,z+s}
,{
x-s,y+s,z+s}
 }
, // front
                }
;
                int fi;
                for(fi = 0;
 fi < 6;
 fi++)
                    addFace(f[fi], o->col, 0.9f);
            }
 else {
                // ball: billboard circle quad facing the camera
                float r = o->size;
                Vec3 p = o->pos;
                Vec3 halfR = {
 gRYaw*r*0.85f, 0.0f, -gSYaw*r*0.85f }
;
                Vec3 halfU = {
 gSYaw*gSPitch*r*0.85f, -gRPitch*r*0.85f, gRYaw*gSPitch*r*0.85f }
;
                Vec3 q[4] = {
                    {
 p.x-halfR.x-halfU.x, p.y-halfR.y-halfU.y, p.z-halfR.z-halfU.z }
,
                    {
 p.x+halfR.x-halfU.x, p.y+halfR.y-halfU.y, p.z+halfR.z-halfU.z }
,
                    {
 p.x+halfR.x+halfU.x, p.y+halfR.y+halfU.y, p.z+halfR.z+halfU.z }
,
                    {
 p.x-halfR.x+halfU.x, p.y-halfR.y+halfU.y, p.z-halfR.z+halfU.z }
                }
;
                addFace(q, o->col, 0.9f);
            }
        }
    }
    // hands (hidden while the customize mirror view is open: the player is
    // frozen and watching the twin, their own gloves would stick out of frame).
    // In third person the first-person hands are replaced by the player avatar.
    if(!spawnFx.hidePlayer && !customizeOpen){
    if(thirdPerson){
        drawPlayerAvatar();
    }
 else {
        Box h;
        h.color = C2D_Color32(0xFF,0xFF,0xFF,0xFF);
        h.size.x=0.12f;
 h.size.y=0.12f;
 h.size.z=0.12f;
        h.pos = handL.world;
        if(!(royActive && royGun != ROY_NO_ITEM))
            addHandFaces(&h, 1, handL.roll, 0.0f, 1.0f);
 // left hand mirrored part
        h.pos = handR.world;
        if(pbActive){
            // paintball: the right hand holds the paint gun
            addPaintGunFaces(&h);
        }
        else if(royActive && royGun != ROY_NO_ITEM){
            // rec royale: drawn below, with the third-person anchor too
        }
 else if(currentMap == 5){
            // in the theater the right hand swings the sword
            addSwordFaces(&h, swordSwing);
        }
 else if(penHeld){
            // pen gun in hand: draw only the gun (bigger), no glove around it
            addPenFaces(&h);
        }
 else {
            addHandFaces(&h, 0, handR.roll, 0.0f, 1.0f);
 // right hand as-is
        }
    }
    // rec royale: the gun is drawn in the right hand, or in front of the
    // avatar's chest in third person (addRoyGunFaces picks the anchor)
    if(royActive && royGun != ROY_NO_ITEM){
        Box gb;
        memset(&gb, 0, sizeof(gb));
        gb.pos = handR.world;
        addRoyGunFaces(&gb);
    }
    // soft blob shadow under the player (blends over the floor)
    float sy = mapFloorY() + 0.02f;
   // just above the floor, under the feet
    Vec3 sh[4] = {
        {
 cam.pos.x-0.35f, sy, cam.pos.z-0.35f }
,
        {
 cam.pos.x+0.35f, sy, cam.pos.z-0.35f }
,
        {
 cam.pos.x+0.35f, sy, cam.pos.z+0.35f }
,
        {
 cam.pos.x-0.35f, sy, cam.pos.z+0.35f }
    }
;
    addShadowQuad(sh, C2D_Color32(0x00,0x00,0x00,0x55));
    }
   // !spawnFx.hidePlayer
    else {
        // player hidden while assembling; still draw the pen stroke if active
    }
    // air-drawn stroke lives in the world; draw it every frame
    addStrokeFaces();
    // backrooms tag: a red "IT" marker floats above the seeker bot's head    
if(tagActive && tagIt >= 0 && tagIt < TAG_BOTS){
        float mx = bots[tagIt].pos.x, mz = bots[tagIt].pos.z;
        float my = 1.95f + 0.08f * sinf(gameTime * 4.0f);
        Vec3 q[4] = {
            {
 mx-0.12f, my-0.12f, mz }
, {
 mx+0.12f, my-0.12f, mz }
,            {
 mx+0.12f, my+0.12f, mz }
, {
 mx-0.12f, my+0.12f, mz }
        }
;
        addFace(q, 0xF22A2AFF, 1.0f);
    }
    // bots render in the Dudes Zone, the crazy elevator lobby, the paintball
    // arena, the dodgeball gym, and the dorm (test bot for the height check)
    if(currentMap == 0 || currentMap == 2 || currentMap == ELEV_MAP || currentMap == PB_MAP || currentMap == DB_MAP || currentMap == BR_MAP || currentMap == ROY_MAP || currentMap == BDAY_MAP || currentMap == RC_MAP)
        buildBotFaces();
 // avatar triangles join the depth-sorted queue
    // spawn-in effect: draw the little orange cubes assembling the character    
if(spawnFx.t > 0.0f)        drawSpawnFX();
    qsort(faces, faceCount, sizeof(Face), cmpFaces);
}
// draw the spawn-in cube burst and advance its timer. The cubes start wide
// around the spawn point and pull together into a person silhouette.
static void drawSpawnFX(void)
{
    spawnFx.t -= 1.0f/60.0f;
    if(spawnFx.t <= 0.0f){
        spawnFx.t = 0.0f;
        spawnFx.hidePlayer = false;
   // both characters are fully formed now
        spawnFx.hideBot = false;
        return;
    }
    float k = 1.0f - spawnFx.t / SPAWN_EFFECT_TIME;
   // 0 -> 1 over the effect    
// ease-in: they bunch up fast at first, then slow as they near the body    
float e = k * k * (3.0f - 2.0f * k);
    int i;
    for(i = 0;
 i < SPAWN_CUBES;
 i++){
        // target: person silhouette around spawn point (feet at spawnFx.x/z)        
float tx, ty, tz;
        if(i < 16){
            // head: tall, centred            
tx = spawnFx.x;
            ty = spawnFx.y + 1.30f + (float)((i*11)%10)/40.0f;
            tz = spawnFx.z;
        }
 else if(i < 32){
            // torso: wide, mid height            
tx = spawnFx.x + (float)(((i*7)%13)-6)/28.0f;
            ty = spawnFx.y + 0.70f + (float)((i*13)%12)/40.0f;
            tz = spawnFx.z;
        }
 else {
            // legs: two columns below            
float side = (i % 2 == 0) ? -0.16f : 0.16f;
            tx = spawnFx.x + side;
            ty = spawnFx.y + 0.10f + (float)((i*17)%26)/40.0f;
            tz = spawnFx.z;
        }
        // start scattered (wide/high) and move toward the target        
float s = 1.0f - e;
        float a = spawnFx.sx[i], b = spawnFx.sy[i], c = spawnFx.sz[i];
        float px = a + (tx - a) * e;
        float py = b + (ty - b) * e;
        float pz = c + (tz - c) * e;
        // when they arrive, fade them out so the character "solidifies"        
float sz = 0.11f;
        if(spawnFx.t < 0.25f) sz = 0.11f * (spawnFx.t / 0.25f);
  // shrink at the end        
Vec3 q[4] = {
            {
 px-sz, py-sz, pz-sz }
, {
 px+sz, py-sz, pz-sz }
,            {
 px+sz, py+sz, pz-sz }
, {
 px-sz, py+sz, pz-sz }
        }
;
        u32 col = 0xFF6B0FFF;
   // Rec Room orange
        addFace(q, col, 1.0f);
    }
}
static void moveHandTo(Hand* h, float tx, float ty, float tz)
{
    h->world.x += (tx - h->world.x) * 0.3f;
    h->world.y += (ty - h->world.y) * 0.3f;
    h->world.z += (tz - h->world.z) * 0.3f;
}
// ---------------- bots: patrol + talk ----------------
static void initBots(void)
{
    memset(bots, 0, sizeof(bots));
    // Dudes Zone (map 2): a crowd of NPCs, each with its own lines    
{
        static const struct {
 const char* n;
 float x, z;
 const char* l0, *l1, *l2;
 }
 dudes[] = {
            {
 "Chill Dude",  -4.0f,  3.0f, "Hey, man. Take it easy.", "The fire is warm tonight.", "Rec Room forever, bro." }
,            {
 "DJ Dude",      4.0f,  2.5f, "Wanna hear a beat?", "This plaza has great acoustics.", "Turn it up!" }
,            {
 "Builder Dude",-5.0f, -2.5f, "I'm building a castle.", "Blocks > drama.", "Check out my blueprints." }
,            {
 "Artist Dude",  5.0f, -3.0f, "The pen gun is my brush.", "Doodle in the air!", "Colors tell stories." }
,            {
 "Gamer Dude",  -3.0f, -5.0f, "Pong is life.", "GG, that was close.", "One more round!" }
,            {
 "Ski Dude",     3.0f, -6.0f, "I miss the slopes.", "Ride fast, fall hard.", "Powder days forever." }
,            {
 "Partier Dude", 0.0f,  6.0f, "Let's celebrate!", "Balloons everywhere!", "You are invited." }
,            {
 "Scuba Dude",  -6.0f,  5.0f, "The deep is peaceful.", "I found a coral reef once.", "Don't hold your breath." }
,            {
 "Boss Dude",   -2.0f,  2.0f, "The zone needs a leader.", "Stay sharp, dude.", "Respect the fountain." }
,            {
 "New Dude",     2.0f, -3.0f, "I just started playing.", "How do I draw again?", "Cool place, right?" }
,        }
;
        int k;
        for(k = 0;
 k < 10;
 k++){
            Bot* b = &bots[k];
            strncpy(b->name, dudes[k].n, 15);
            b->map = 2;
            b->speed = 0.4f;
           // mostly standing, small shuffles            
b->pos.x = dudes[k].x;
 b->pos.z = dudes[k].z;
            b->target.x = dudes[k].x + 0.8f;
 b->target.z = dudes[k].z + 0.5f;
            b->bound = 2.0f;
            b->lines[0] = dudes[k].l0;
            b->lines[1] = dudes[k].l1;
            b->lines[2] = dudes[k].l2;
        }
    }
    // CRAZY ELEVATOR lobby NPCs (slot 10 was the unused test bot slot; the    
// Guide = bots[11] and the twin = bots[12] indexes stay stable). They    
// stand still in the waiting room and face the player spawn.    
{
        Bot* b = &bots[10];
        strncpy(b->name, "Bellhop", 15);
        b->map = ELEV_MAP;
        b->speed = 0.0f;
        b->pos.x = 2.7f;
 b->pos.z = 14.5f;
        b->target.x = 0.0f;
 b->target.z = 18.0f;
   // face the spawn point
        b->bound = 1.0f;
        b->lines[0] = "Welcome to the Crazy Elevator!";
        b->lines[1] = "Step into the glowing door to summon the lift.";
        b->lines[2] = "Hurry out - the lift won't wait! Bounce and dance for tokens.";
    }
    // GUIDE bot (index 11): the dorm room guide. Stands right in front of the
    // first-run player (who spawns at the door z=2.2), facing the player, and    
// explains the controls one phrase at a time.    
{
        Bot* b = &bots[11];
        strncpy(b->name, "Coach", 15);
        b->map = 0;
        b->speed = 0.0f;
               // stays put for the tutorial        
b->pos.x = 0.0f;
 b->pos.z = 1.0f;
    // just in front of the door spawn        
b->target.x = 0.0f;
 b->target.z = 1.8f;
   // face +Z: towards the player        
b->bound = 1.0f;
        b->lines[0] = "Hi! Welcome to Rec Room!";
        b->lines[1] = "Move with the stick, look around with X/Y/A/B.";
        b->lines[2] = "Walk to the door to explore the world!";
        b->guide = true;
        // the guide is only visible while the first-run tour is pending;        
// after it plays (or for returning players) the bot disappears.
        b->map = firstRunPending ? 0 : -1;
    }
    // MIRROR TWIN bot (index 12): stands facing the dorm mirror. It is only
    // rendered while the customize menu is open and wears the player's    
// current skin/shirt/hair colours, so changing a swatch recolours the    
// avatar body right in front of you.    
{
        Bot* b = &bots[12];
        strncpy(b->name, "You", 15);
        b->map = -1;
                    // shown manually while customizeOpen
        b->speed = 0.0f;
                // never moves        
b->pos.x = 0.85f;
 b->pos.z = 2.15f;
   // in front of the mirror panel (z~2.65)
        b->target.x = 0.85f;
 b->target.z = 1.9f;
  // face -Z: towards the player        
b->bound = 1.0f;
        b->lines[0] = "";
 b->lines[1] = "";
 b->lines[2] = "";
        b->guide = false;
        b->useCustom = true;
    }
    // second lobby NPC (index 13, free slot)    
{
        Bot* b = &bots[13];
        strncpy(b->name, "Lobby Fan", 15);
        b->map = ELEV_MAP;
        b->speed = 0.0f;
        b->pos.x = -3.0f;
 b->pos.z = 16.5f;
        b->target.x = 0.0f;
 b->target.z = 18.0f;
   // face the spawn point        
b->bound = 1.0f;
        b->lines[0] = "I ride this lift ten times a day!";
        b->lines[1] = "The disco floors are my favourite - dance for tokens!";
        b->lines[2] = "My record is floor 16. The trampoline floors are wild!";
    }
    // shopkeeper behind the counter of the lobby shop stall (index 14,
    // free slot). The stall is ELEV_SHOP (x 0.8..4.4, z 19.3..22): the bot
    // stands in the gap between the counter and the back shelf.    
{
        Bot* b = &bots[14];
        strncpy(b->name, "Shopkeeper", 15);
        b->map = ELEV_MAP;
        b->speed = 0.0f;
        b->pos.x = 2.65f;
 b->pos.z = 21.10f;
        b->target.x = 2.65f;
 b->target.z = 18.0f;
   // face the counter / player
        b->bound = 1.0f;
        b->lines[0] = "Welcome to the Lift Shop!";
        b->lines[1] = "Bounce on trampoline floors and dance on disco floors to earn tokens!";
        b->lines[2] = "Spend tokens on inks, a gold pen, spring and speed shoes!";
    }
    // HAPPY BIRTHDAY! party NPCs (slots 15 and 16)
    {
        Bot* b = &bots[15];
        strncpy(b->name, "Buddy", 15);
        b->map = BDAY_MAP;
        b->speed = 0.0f;
        b->pos.x = -3.4f; b->pos.z = 2.2f;
        b->target.x = -3.4f; b->target.z = 8.5f;
        b->bound = 1.0f;
        b->lines[0] = "HAPPY BIRTHDAY! Make a wish!";
        b->lines[1] = "Blow out the candles on the cake!";
        b->lines[2] = "Look at all the presents around the room!";
    }
    {
        Bot* b = &bots[16];
        strncpy(b->name, "Cake Chef", 15);
        b->map = BDAY_MAP;
        b->speed = 0.0f;
        b->pos.x = 3.4f; b->pos.z = 2.2f;
        b->target.x = 3.4f; b->target.z = 8.5f;
        b->bound = 1.0f;
        b->lines[0] = "I baked this cake myself!";
        b->lines[1] = "Three tiers, pink frosting, five candles!";
        b->lines[2] = "Grab a balloon and let's party!";
    }
    // REC CENTER NPCs (slots 17 and 18; MAX_BOTS is 19): standing in the model hall
    {
        Bot* b = &bots[17];
        strncpy(b->name, "Desk Host", 15);
        b->map = RC_MAP;
        b->speed = 0.0f;
        b->pos.x = 11.0f; b->pos.z = 3.0f;
        b->target.x = 18.0f; b->target.z = 0.0f;
        b->bound = 1.0f;
        b->lines[0] = "Welcome to the Rec Center!";
        b->lines[1] = "This is the real Rec Room hall - look around!";
        b->lines[2] = "Press GAMES on the touch screen to go anywhere.";
    }
    {
        Bot* b = &bots[18];
        strncpy(b->name, "Hub Guide", 15);
        b->map = RC_MAP;
        b->speed = 0.0f;
        b->pos.x = 14.0f; b->pos.z = -4.0f;
        b->target.x = 18.0f; b->target.z = 0.0f;
        b->bound = 1.0f;
        b->lines[0] = "Ten places to visit - pick one in GAMES!";
        b->lines[1] = "North: Paintball, Dodgeball and Rec Royale.";
        b->lines[2] = "East: Elevator and Obby. West: Theater and a party!";
    }
}
static void setBotMsg(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    vsnprintf(botMsg, sizeof(botMsg), fmt, args);
    va_end(args);
    botMsgTimer = 6.0f;
}
// Lift Shop: tap a row. Not owned yet -> buy it with TOKENS (when affordable);
// owned ink -> draw with it; owned item -> nothing more to do.
static void shopTap(int idx)
{
    if(idx < 0 || idx >= SHOP_ITEMS) return;
    if(shopOwned[idx]){
        if(idx < PEN_INKS){
            penInk = idx;
            setBotMsg("Shopkeeper: Drawing with %s.", SHOP_NAMES[idx]);
        }
        return;
    }
    if(tokens < SHOP_PRICE[idx]){
        setBotMsg("Shopkeeper: %s costs %d tokens, you have %d. Bounce and dance to earn!",
                  SHOP_NAMES[idx], SHOP_PRICE[idx], tokens);
        return;
    }
    tokens -= SHOP_PRICE[idx];
    shopOwned[idx] = true;
    if(idx < PEN_INKS) penInk = idx;
    saveCustom();
    if(idx == SHOP_GOLD_PEN) setBotMsg("Shopkeeper: %s is yours! The pen looks amazing.", SHOP_NAMES[idx]);
    else if(idx == SHOP_SPRING_SHOES) setBotMsg("Shopkeeper: %s! You jump twice as high now.", SHOP_NAMES[idx]);
    else if(idx == SHOP_SPEED_SHOES) setBotMsg("Shopkeeper: %s! You run faster now.", SHOP_NAMES[idx]);
    else setBotMsg("Shopkeeper: You bought %s! Enjoy!", SHOP_NAMES[idx]);
}
// talk: closest bot on THIS map within 3.5 units says one of its own lines
static void tryTalk(void)
{
    int best = -1;
    float bestDist = 3.5f * 3.5f;
    int i;
    for(i = 0;
 i < MAX_BOTS;
 i++)
{
        if(bots[i].map != currentMap) continue;
        float dx = bots[i].pos.x - cam.pos.x;
        float dz = bots[i].pos.z - cam.pos.z;
        float d = dx*dx + dz*dz;
        if(d < bestDist){
 bestDist = d;
 best = i;
 }
    }
    if(best < 0){
        setBotMsg("Walk closer to a bot to talk!");
        return;
    }
    Bot* b = &bots[best];
    setBotMsg("%s: %s", b->name, b->lines[b->li]);
    b->talkT = 6.0f;
           // talking face while the line is up
    b->li = (b->li + 1) % 3;
   // next line next time
}
// guide bot tutorial: plays a short scripted intro when a brand-new account
// enters the dorm for the first time. The guide stands in front of the spawn
// door and its mouth animates while it "talks" (guideSpeaking drives the anim).
static void updateGuide(float dt)
{
    if(!firstRunPending) return;
          // only for new accounts
    static const char* const script[] = {
        "Hi! I'm Coach. Welcome to Rec Room!",
        "Move with the Circle Pad.",
        "Look around with A/B/X/Y.",
        "Tap GAMES to play. Walk to the door to explore.",
        "Have fun!"
    }
;
    static const float hold[] = {
 4.0f, 3.2f, 3.2f, 3.6f, 3.0f }
;
    if(guideStep < 0){
        guideStep = 0;
        guideTimer = hold[0];
        guideSpeaking = true;
        // the guide materializes from cubes right where it stands
        spawnFxStart(bots[11].pos.x, 0.0f, bots[11].pos.z, false, true);
        setBotMsg("Coach: %s", script[0]);
        guideSpeaking = true;
    }
 else if(guideTimer > 0.0f){
        guideTimer -= dt;
}
 else {
            guideStep++;
            if(guideStep >= (int)(sizeof(script)/sizeof(script[0]))){
                guideStep = -1;
                guideSpeaking = false;
                markFirstRunSeen();
           // tutorial done -> normal spawn next time
            
    firstRunPending = false;
    
    
    
    botMsg[0] = 0;
                if(bots[11].map == 0) bots[11].map = -1;
   // guide leaves the room
            }
 else {
            guideTimer = hold[guideStep];
            setBotMsg("Coach: %s", script[guideStep]);
            guideSpeaking = true;
        }
    }
}
static void updateBots(float dt)
{
    int i;
    for(i = 0;
 i < MAX_BOTS;
 i++){
        Bot* b = &bots[i];
        if(b->talkT > 0.0f) b->talkT -= dt;
        // the dorm guid and mirror twin stay put (would push into walls)
        if(b->map == 0 || b->map == -1) continue;
        if(b->pause > 0.0f){
            b->pause -= dt;
            continue;
        }
        float dx = b->target.x - b->pos.x;
        float dz = b->target.z - b->pos.z;
        float dist = sqrtf(dx*dx + dz*dz);
        if(dist < 0.15f){
            // arrived: pick a new target and pause (wandering the current place)
            b->pause = 1.2f + (float)(i * 0.4f);
            b->target.x = ((float)(rand() % 320) - 160.0f) / 10.0f;
            b->target.z = ((float)(rand() % 320) - 160.0f) / 10.0f;
            if(b->target.x >  24.0f) b->target.x =  24.0f;
            if(b->target.z >  24.0f) b->target.z =  24.0f;
            if(b->target.x < -24.0f) b->target.x = -24.0f;
            if(b->target.z < -24.0f) b->target.z = -24.0f;
            // dodgeball: keep the bots on the far half of the court
            if(b->map == DB_MAP){
                if(b->target.x >  18.0f) b->target.x =  18.0f;
                if(b->target.x < -18.0f) b->target.x = -18.0f;
                if(b->target.z <  6.0f)  b->target.z =  6.0f;
   // always "up the field"
                if(b->target.z >  19.0f) b->target.z =  19.0f;
            }
        }
 else {
            float inv = b->speed * dt / dist;
            b->pos.x += dx * inv;
            b->pos.z += dz * inv;
        }
        // keep bot on the floor
        b->pos.y = 0.0f;
        if(royActive && b->map == ROY_MAP){
            if(b->fireCd > 0.0f) b->fireCd -= dt;
            royBotAI(i, b, dt);
            continue;
        }
        // paintball: red team fires at the player when in range
        if(pbActive && b->map == PB_MAP){
            if(b->fireCd > 0.0f) b->fireCd -= dt;
            float bx = cam.pos.x - b->pos.x;
            float bz = cam.pos.z - b->pos.z;
            float bd = sqrtf(bx*bx + bz*bz);
            if(b->fireCd <= 0.0f && bd < 26.0f){
                b->fireCd = 1.6f + (float)(i * 0.3f);
   // staggered shots
                // muzzle: top of the gun the bot holds (chest height of the 1.4 m body)
                float mz2 = 0.271f * 1.5f * 0.8f;
       // scaled muzzle offset
                Vec3 mv = {
 b->pos.x, b->pos.y + 0.9f, b->pos.z + mz2 }
;
                Vec3 d2 = {
 cam.pos.x - mv.x, (cam.pos.y - 0.6f) - mv.y, cam.pos.z - mv.z }
;
                float dl = sqrtf(d2.x*d2.x + d2.y*d2.y + d2.z*d2.z);
                if(dl > 0.01f){
                    d2.x /= dl;
 d2.y /= dl;
 d2.z /= dl;
                    if(pbBulletCount < PB_MAX_BULLETS){
                        pbBullets[pbBulletCount].pos = mv;
                        pbBullets[pbBulletCount].dir = d2;
                        pbBullets[pbBulletCount].life = dl / 14.0f + 0.2f;
                        pbBullets[pbBulletCount].isPlayer = false;
 // red
                        pbBulletCount++;
                    }
                }
            }
        }
    }
    if(botMsgTimer > 0.0f) botMsgTimer -= dt;
}
// hand-drawn face pictures (face_images.h): ink rectangles on the face plane
// replacing the old procedural eyes/mouth. FACE_TOP_Y/FACE_H give the picture
// rectangle in bot-local metres (same space as the old addFaceFeature), the
// width follows the picture's aspect ratio.
#define FACE_TOP_Y 1.318f
#define FACE_H     0.090f
#define FACE_Z     0.160f
#define FACE_INK   C2D_Color32(0x05, 0x04, 0x22, 0xFF)
// 3D: one flat quad per ink rectangle on the bot's face plane, rotated with
// the bot heading like the rest of the avatar.
static void addFacePicture(const FaceRect* rects, int count, float aspect,                           const Bot* b, float ca, float sa){
    float halfW = FACE_H * 0.5f * aspect;
    int r;
    for(r = 0;
 r < count;
 r++){
        const FaceRect* rc = &rects[r];
        float lx0 = -halfW + 2.0f*halfW * (float)rc->c0 / FACE_GRID;
        float lx1 = -halfW + 2.0f*halfW * (float)rc->c1 / FACE_GRID;
        float ly1 = FACE_TOP_Y - FACE_H * (float)rc->r0 / FACE_GRID;
        float ly0 = FACE_TOP_Y - FACE_H * (float)rc->r1 / FACE_GRID;
        Vec3 q[4];
        q[0].x = lx0*ca - FACE_Z*sa + b->pos.x;
 q[0].y = ly0 + b->pos.y;
 q[0].z = lx0*sa + FACE_Z*ca + b->pos.z;
        q[1].x = lx1*ca - FACE_Z*sa + b->pos.x;
 q[1].y = ly0 + b->pos.y;
 q[1].z = lx1*sa + FACE_Z*ca + b->pos.z;
        q[2].x = lx1*ca - FACE_Z*sa + b->pos.x;
 q[2].y = ly1 + b->pos.y;
 q[2].z = lx1*sa + FACE_Z*ca + b->pos.z;
        q[3].x = lx0*ca - FACE_Z*sa + b->pos.x;
 q[3].y = ly1 + b->pos.y;
 q[3].z = lx0*sa + FACE_Z*ca + b->pos.z;
        addFace(q, 0x050422FF, 1.0f);
 // FACE_INK as 0xRRGGBBAA for the world faces
    }
}
// 2D: the same picture on the flat avatar in the menus (drawAvatarParts) -
// model-space coords, same projection as the body parts there.
static void addFacePicture2D(float cx, float cy, float sc, float ca, float sa,                             const FaceRect* rects, int count, float aspect){
    const float top = (FACE_TOP_Y - 0.466f) / 1.1f + 0.762f;
    const float H   = FACE_H / 1.1f;
    const float fz  = FACE_Z / 1.1f;
    float halfW = H * 0.5f * aspect;
    int r;
    for(r = 0;
 r < count;
 r++){
        const FaceRect* rc = &rects[r];
        float lx0 = -halfW + 2.0f*halfW * (float)rc->c0 / FACE_GRID;
        float lx1 = -halfW + 2.0f*halfW * (float)rc->c1 / FACE_GRID;
        float ly1 = top - H * (float)rc->r0 / FACE_GRID;
        float ly0 = top - H * (float)rc->r1 / FACE_GRID;
        float sx0 = cx + (lx0*ca - fz*sa)*sc, sx1 = cx + (lx1*ca - fz*sa)*sc;
        float sy0 = cy - ly0*sc*0.84f, sy1 = cy - ly1*sc*0.84f;
        float xa = fminf(sx0, sx1), xb = fmaxf(sx0, sx1);
        float ya = fminf(sy0, sy1), yb = fmaxf(sy0, sy1);
        C2D_DrawRectSolid(xa, ya, 0.5f, xb - xa, yb - ya, FACE_INK);
    }
}
// accessory block: hat + scarf rounded from simple quads, drawn over the
// avatar body in the bot's local space (same ca/sa rotation as drawBot).
// Only the player's mirror twin wears them (b->useCustom), coloured from
// the HAT / SCARF customize slots.
static void addBotGear(const Bot* b, float ca, float sa){
    u32 hatCol   = hexFromC2D(custColor32(3, custIdx[3]));
    u32 scarfCol = hexFromC2D(custColor32(4, custIdx[4]));
    float px = b->pos.x, py = b->pos.y, pz = b->pos.z;
#define GEAR_PT(lx, ly, lz) { (lx)*1.1f*ca - (lz)*1.1f*sa + px, \
                                  ((ly)-0.762f)*1.1f + py + 0.466f, \
                                  (lx)*1.1f*sa + (lz)*1.1f*ca + pz }
    // Head (hair part) is model y 1.501..1.687 and reaches radius 0.137.
    // Every ring below is a FULL 360-degree loop (8 quads) and sits outside
    // the hair/neck, so the back of the hat/scarf is visible in third person.
    float hy = 1.55f;
    if(hatStyle == 1){
        // beanie: side ring + top, wrapped around the hair (radius 0.155)
        float hh = 0.15f, hr = 0.155f;
        int k;
        for(k = 0; k < 8; k++){
            float a0 = k * 0.7854f, a1 = (k+1) * 0.7854f;
            Vec3 q[4];
            q[0] = (Vec3)GEAR_PT(cosf(a0)*hr, hy, sinf(a0)*hr);
            q[1] = (Vec3)GEAR_PT(cosf(a1)*hr, hy, sinf(a1)*hr);
            q[2] = (Vec3)GEAR_PT(cosf(a1)*hr, hy+hh, sinf(a1)*hr);
            q[3] = (Vec3)GEAR_PT(cosf(a0)*hr, hy+hh, sinf(a0)*hr);
            addFace(q, hatCol, 1.0f);
        }
        float tr = 0.11f;
        Vec3 q[4];
        q[0] = (Vec3)GEAR_PT(-tr, hy+hh, -tr);
        q[1] = (Vec3)GEAR_PT( tr, hy+hh, -tr);
        q[2] = (Vec3)GEAR_PT( tr, hy+hh,  tr);
        q[3] = (Vec3)GEAR_PT(-tr, hy+hh,  tr);
        addFace(q, hatCol, 1.0f);
    }
    else if(hatStyle == 2){
        // golden cap (Lift Shop): always gold, whatever colour slot 3 holds
        u32 gc = 0xF2C14AFF;
        float cw = 0.155f, ch = 0.14f;
        int k;
        for(k = 0; k < 4; k++){
            float a0 = k * 1.5708f, a1 = (k+1) * 1.5708f;
            Vec3 q[4];
            q[0] = (Vec3)GEAR_PT(cosf(a0)*cw, hy, sinf(a0)*cw);
            q[1] = (Vec3)GEAR_PT(cosf(a1)*cw, hy, sinf(a1)*cw);
            q[2] = (Vec3)GEAR_PT(cosf(a1)*cw/1.35f, hy+ch, sinf(a1)*cw/1.35f);
            q[3] = (Vec3)GEAR_PT(cosf(a0)*cw/1.35f, hy+ch, sinf(a0)*cw/1.35f);
            addFace(q, gc, 1.0f);
        }
        // brim: flat quad protruding forward (local +z), at the dome base
        Vec3 b2[4];
        b2[0] = (Vec3)GEAR_PT(-0.17f, hy-0.02f, 0.10f);
        b2[1] = (Vec3)GEAR_PT( 0.17f, hy-0.02f, 0.10f);
        b2[2] = (Vec3)GEAR_PT( 0.17f, hy-0.02f, 0.34f);
        b2[3] = (Vec3)GEAR_PT(-0.17f, hy-0.02f, 0.34f);
        addFace(b2, gc, 1.0f);
    }
    // SCARF: snug around the neck (neck/head radius ~0.07..0.10 there);
    // the tail hangs just in front of the chest (+z).
    if(scarfStyle == 1){
        float sy = 1.40f, sr = 0.105f, sw = 0.09f;
        int k;
        for(k = 0; k < 8; k++){
            float a0 = k * 0.7854f, a1 = (k+1) * 0.7854f;
            Vec3 q[4];
            q[0] = (Vec3)GEAR_PT(cosf(a0)*sr, sy, sinf(a0)*sr);
            q[1] = (Vec3)GEAR_PT(cosf(a1)*sr, sy, sinf(a1)*sr);
            q[2] = (Vec3)GEAR_PT(cosf(a1)*sr, sy+sw, sinf(a1)*sr);
            q[3] = (Vec3)GEAR_PT(cosf(a0)*sr, sy+sw, sinf(a0)*sr);
            addFace(q, scarfCol, 1.0f);
        }
        Vec3 t[4];
        t[0] = (Vec3)GEAR_PT(-0.07f, sy, sr);
        t[1] = (Vec3)GEAR_PT( 0.07f, sy, sr);
        t[2] = (Vec3)GEAR_PT( 0.07f, sy-0.28f, sr+0.015f);
        t[3] = (Vec3)GEAR_PT(-0.07f, sy-0.28f, sr+0.015f);
        addFace(t, scarfCol, 1.0f);
    }
    else if(scarfStyle == 2){
        float sy = 1.40f, sr = 0.115f, sw = 0.12f;
        int k;
        for(k = 0; k < 8; k++){
            float a0 = k * 0.7854f, a1 = (k+1) * 0.7854f;
            Vec3 q[4];
            q[0] = (Vec3)GEAR_PT(cosf(a0)*sr, sy, sinf(a0)*sr);
            q[1] = (Vec3)GEAR_PT(cosf(a1)*sr, sy, sinf(a1)*sr);
            q[2] = (Vec3)GEAR_PT(cosf(a1)*sr, sy+sw, sinf(a1)*sr);
            q[3] = (Vec3)GEAR_PT(cosf(a0)*sr, sy+sw, sinf(a0)*sr);
            addFace(q, scarfCol, 1.0f);
        }
        Vec3 t[4];
        t[0] = (Vec3)GEAR_PT(-0.10f, sy, sr);
        t[1] = (Vec3)GEAR_PT( 0.10f, sy, sr);
        t[2] = (Vec3)GEAR_PT( 0.10f, sy-0.34f, sr+0.015f);
        t[3] = (Vec3)GEAR_PT(-0.10f, sy-0.34f, sr+0.015f);
        addFace(t, scarfCol, 1.0f);
    }
    #undef GEAR_PT
}
// render the real Rec Room avatar (from player_model.h) at feet position p
static void drawBot(const Bot* b)
{
    // model fills roughly xz=±0.5, y 0..1.7; place feet at b->pos
    float dx = b->target.x - b->pos.x;
    float dz = b->target.z - b->pos.z;
    float ang = atan2f(dx, dz);
 // heading to face movement direction
    // mirror twin idles: a slow side-to-side sway while you pick colours
    if(b->useCustom && customizeOpen)
        ang += 0.10f * sinf(gameTime * 1.3f);
    float ca = cosf(ang), sa = sinf(ang);
    // draw order: skin, shirt, hair. The old dark face decal (part 2) is
    // skipped: the hand-drawn face picture below replaces it.
    // (PM_PART_COUNT is a static const, not a compile-time constant in C, so
    // the array size is hard-coded like drawAvatarParts does.)
    int pOrder[3] = {
 3, 1, 0 }
;
    // scale so the bot floats at the player's head level: the model is
    // y 0.762..1.687; lift it so the feet hang a bit off the floor and the
    // eyes (model y 1.52 -> local 0.758 -> *S = 0.834) land right at the
    // player's eye line (camera at floor+1.3): LIFT = 1.3 - 0.834 = 0.466.
    const float S = 1.1f;
    const float LIFT = 0.466f;
    // hover: feet 0.47 above the floor
    int pi;
    for(pi = 0;
 pi < 3;
 pi++){
        int pn = pOrder[pi];
        const PM_Part* part = &PM_PARTS[pn];
        // the mirror twin wears the player's customize colours; other bots
        // always wear the model's own outfit
        u32 col;
        if(b->useCustom){
            if(pn == 0)      col = custColor32(2, custIdx[2]);
            else if(pn == 1) col = custColor32(1, custIdx[1]);
            else if(pn == 3) col = custColor32(0, custIdx[0]);
            else             col = C2D_Color32((u8)(part->r*255.0f), (u8)(part->g*255.0f), (u8)(part->b*255.0f), 0xFF);
        }
 else {
            col = C2D_Color32((u8)(part->r*255.0f), (u8)(part->g*255.0f), (u8)(part->b*255.0f), 0xFF);
        }
        int i;
        for(i = 0;
 i < part->faceCount * 9;
 i += 9){
            // royale: the floating hands are replaced by the gloves on the gun
            if(pn == 3 && b->hideHands && fabsf(part->data[i]) > 0.2f) continue;
            Vec3 v[3];
            int vi;
            for(vi = 0;
 vi < 3;
 vi++){
                // the avatar mesh is drawn exactly as authored (like the
                // customize menu): no per-part stretching, one uniform scale
                // only, so the proportions and textures stay intact. The
                // model's lowest vertex is y=0.762 (hem of the outfit);
                // subtract it so the model's origin is at its feet.
                float lx = part->data[i + vi*3 + 0];
                float ly = part->data[i + vi*3 + 1] - 0.762f;
                float lz = part->data[i + vi*3 + 2];
                // skin (part 3) sits directly under the jacket (part 1); their
                // front faces are almost coplanar, so depth sorting randomly
                // drew skin patches over the jacket ("texture mess"). Only the
                // skin TORSO (narrow |x|) is squeezed deeper along Z so the
                // jacket always wins. The squeeze fades out above the chest:
                // the clavicle band (ly 0.6..0.70) gets a gentler push, and
                // the neck/face (ly >= 0.70) is left untouched.
                if(pn == 3 && fabsf(lx) <= 0.2f && ly < 0.70f)
                    lz *= (ly < 0.60f) ? 0.85f : (0.85f + (ly-0.60f)*1.2f);
                // the hands are detached floating hands in the model (part 3,
                // |x| > 0.2): pull them in to ~0.21 from the centre (Rec Room
                // keeps them just outside the torso, not spread at ±0.6)
                if(pn == 3 && fabsf(lx) > 0.2f)
                    lx = (lx > 0 ? 0.21f : -0.21f) + (fabsf(lx) - 0.50f) * 0.35f;
                lx *= S;
                ly *= S;
                lz *= S;
                v[vi].x = lx*ca - lz*sa + b->pos.x;
                v[vi].y = ly + b->pos.y + LIFT;
                v[vi].z = lx*sa + lz*ca + b->pos.z;
            }
            // the model's winding faces outward (verified on the glb data),
            // so backface cull keeps only the visible shell. Culling also
            // keeps the body from drawing its far side over the near side.
            addTriFaceCull(v, col, true, false);
        }
    }
    // hand-drawn face picture: the talking one while this bot is speaking
    // (guide script, or the line it says when the player presses SELECT),
    // the idle one otherwise.
    {
        bool talking = (b->guide && guideSpeaking) || b->talkT > 0.0f;
        if(talking) addFacePicture(FACE_TALK, FACE_TALK_COUNT, FACE_TALK_ASPECT, b, ca, sa);
        else        addFacePicture(FACE_IDLE, FACE_IDLE_COUNT, FACE_IDLE_ASPECT, b, ca, sa);
    }
    // mirror twin wears the player's hat and scarf (only in customize)
    if(b->useCustom) addBotGear(b, ca, sa);
    // paintball bots carry the paint gun, held out in front of the body
    if(b->map == PB_MAP){
        const float GS = 1.5f;
        const float gx = 0.28f, gy = 0.9f;
   // right-hand hold (chest height)
        int pi;
        for(pi = 0;
 pi < PB_PART_COUNT;
 pi++){
            const PB_Part* pp = &PB_PARTS[pi];
            u32 pcol = C2D_Color32((u8)(pp->r*255.0f), (u8)(pp->g*255.0f), (u8)(pp->b*255.0f), 0xFF);
            int q;
            for(q = 0;
 q < pp->faceCount * 9;
 q += 9){
                Vec3 v[3];
                int vi;
                for(vi = 0;
 vi < 3;
 vi++){
                    float lx = pp->data[q + vi*3 + 0] * GS;
                    float ly = pp->data[q + vi*3 + 1] * GS;
                    float lz = pp->data[q + vi*3 + 2] * GS;
                    // gun local +Z = muzzle; same forward mapping as the body                    
v[vi].x = lx*ca - lz*sa + b->pos.x + gx*ca;
                    v[vi].y = ly + b->pos.y + gy;
                    v[vi].z = lx*sa + lz*ca + b->pos.z + gx*sa;
                }
                addTriFaceCull(v, pcol, true, false);
            }
        }
    }
}
// third-person player avatar: the same Rec Room model / customized colours /
// hat & scarf as the mirror twin, stood at the player's feet facing the look
// direction. Skipped when the camera is squeezed right up behind the head.
static void drawPlayerAvatar(void)
{
    if(camViewDist < 0.25f) return;
    // only hide the avatar if the camera is practically inside the model
    // (never for a normal pulled-in view: the player must stay visible)
    float vx = cam.pos.x - camView.x, vy = (cam.pos.y - 0.1f) - camView.y, vz = cam.pos.z - camView.z;
    if(vx*vx + vy*vy + vz*vz < 0.30f*0.30f) return;
    Bot b;
    memset(&b, 0, sizeof(b));
    b.pos.x = cam.pos.x;
    b.pos.z = cam.pos.z;
    // Rec Room avatars have no legs and hover above the floor: drawBot adds
    // LIFT=0.466 to the body, and the face decal / hat / scarf are authored
    // for that same baseline (b->pos.y = floor). Using feet-0.466 here dropped
    // the face decal onto the chest and broke the accessories alignment.
    b.pos.y = cam.pos.y - 1.3f;
    // face along the camera look direction: drawBot's rotation maps local +Z
    // to (-sin ang, cos ang), so the target sits at yaw = -cam.yaw
    b.target.x = cam.pos.x - sinf(cam.yaw);
    b.target.z = cam.pos.z + cosf(cam.yaw);
    b.useCustom = true;
    b.map = -1;
    b.hideHands = royActive && royGun != ROY_NO_ITEM;
    drawBot(&b);
}
// goblin actor on the theater stage: stands at (x,baseY,z), faces +Z
static void drawGoblin(float x, float baseY, float z, u32 colOverride)
{
    const float S = 1.4f;
   // model is ~1.5 m; make the goblin imposing
    int pn;
    for(pn = 0;
 pn < GB_PART_COUNT;
 pn++){
        const GB_Part* part = &GB_PARTS[pn];
        u32 col = colOverride ? colOverride : C2D_Color32(
            (u8)(part->r*255.0f), (u8)(part->g*255.0f), (u8)(part->b*255.0f), 0xFF);
        int i;
        for(i = 0;
 i < part->faceCount * 9;
 i += 9){
            Vec3 v[3];
            int vi;
            for(vi = 0;
 vi < 3;
 vi++){
                v[vi].x = part->data[i + vi*3 + 0] * S + x;
                v[vi].y = part->data[i + vi*3 + 1] * S + baseY;
                v[vi].z = part->data[i + vi*3 + 2] * S + z;
            }
            // goblin is a closed mesh - cull backfaces for speed
            addTriFaceCull(v, col, true, false);
        }
    }
}
// draw the theater stage set: wooden platform, backdrop, and two goblins
static void addSolidProp(float x, float z, float w, float h, float d, u32 col)
{
    Prop p = {
 x, z, w, d, h, 0.0f, col, true }
;
    addPlaceProp(&p);
}
static void drawTheaterFaces(void)
{
    // stage platform: wide wooden block, top at y=1, players can step on it
    addSolidProp(0.0f, 12.0f, 22.0f, 1.0f, 8.0f, 0x6B4A2BFF);
    // backdrop wall behind the stage (top of platform + wall height)
    addSolidProp(0.0f, 16.0f, 22.0f, 6.0f, 0.8f, 0x4A2C1AFF);
    // red curtain columns at the stage edges
    addSolidProp(-11.5f, 15.0f, 1.2f, 7.0f, 1.2f, 0x8C2B2BFF);
    addSolidProp( 11.5f, 15.0f, 1.2f, 7.0f, 1.2f, 0x8C2B2BFF);
    // stage lights: warm squares high above the actors
    addBoxProp(-4.0f, 18.0f, 4.0f, 0.4f, 3.0f, 0xF2C14AFF);
    addBoxProp( 4.0f, 18.0f, 4.0f, 0.4f, 3.0f, 0xF2C14AFF);
    // audience rows: low solid benches facing the stage (stage is +z)
    addSolidProp(0.0f, -8.0f, 20.0f, 0.6f, 2.0f, 0x7A5A35FF);
    addSolidProp(0.0f, -13.0f, 20.0f, 0.6f, 2.0f, 0x7A5A35FF);
    // goblin actors on stage, facing the audience (platform top at y=1)
    drawGoblin(-4.0f, 1.0f, 12.0f, 0);
    drawGoblin( 4.0f, 1.0f, 12.0f, 0);
}
// world-anchored 2D label on the top screen (drawn after the faces, so it
// stays on top of everything): returns 0 when the point is behind the camera.
static int worldToScreen(float x, float y, float z, float* sx, float* sy)
{
    float cx, cy, cz;
    toCam(x, y, z, &cx, &cy, &cz);
    if(cz < NEAR_Z) return 0;
    *sx = SCREEN_W*0.5f + cx * (FOCAL / cz);
    *sy = SCREEN_H*0.5f + cy * (FOCAL / cz);
    return 1;
}
// CRAZY ELEVATOR 2D labels drawn on the TOP screen over the face list:
//  - the LIFT sign tile above the glowing lobby door and the SHOP sign tile
//    on the lobby back wall (coloured wall tiles; the words are text on top)
//  - the floor number over the doorway of the event-floor room you stand in
//  - a small floor badge at the top of the screen while riding the cabin
static void drawWorldOverlay(void)
{
    float sx = 0.0f, sy = 0.0f;
    if(loadT > 0.0f) return;
    if(currentMap == BDAY_MAP){
        // "HAPPY BIRTHDAY!" floating above the cake
        if(worldToScreen(0.0f, 3.05f, 2.0f, &sx, &sy) &&
           sx > -160.0f && sx < 560.0f && sy > -40.0f && sy < 280.0f){
            drawText("HAPPY BIRTHDAY!", sx + 1.5f, sy - 6.5f, 1.15f, C2D_Color32(0x7A, 0x1E, 0x4A, 0xFF), true);
            drawText("HAPPY BIRTHDAY!", sx, sy - 8.0f, 1.15f, C2D_Color32(0xFF, 0xF2, 0x6A, 0xFF), true);
        }
        return;
    }
    if(currentMap != ELEV_MAP) return;
    // floor number floating over the doorway of the room the player is in
    int ri = elevRoomIndex();
    if(ri >= 0){
        if(worldToScreen(0.0f, ELEV_FLOOR_Y[ri] + ELEV_DOOR_H + 0.30f, -1.5f, &sx, &sy) &&
           sx > -80.0f && sx < 480.0f && sy > -40.0f && sy < 280.0f){
            char fb[40];
            snprintf(fb, sizeof(fb), "FLOOR %d / %d", ri + 1, ELEV_FLOORS);
            drawText(fb, sx, sy - 8.0f, 0.9f, clrWhite, true);
        }
        return;
    }
    if(cam.pos.y < 3.1f && cam.pos.z > 8.35f){
        // inside the lobby: labels of the two sign tiles
        if(worldToScreen(0.0f, 2.80f, 8.35f, &sx, &sy) &&
           sx > -60.0f && sx < 460.0f && sy > -30.0f && sy < 270.0f)
    
        drawText("LIFT", sx, sy - 8.0f, 0.9f, clrWhite, true);
        if(worldToScreen(2.70f, 2.675f, 22.15f, &sx, &sy) &&
           sx > -60.0f && sx < 460.0f && sy > -30.0f && sy < 270.0f)
    
        drawText("SHOP", sx, sy - 8.0f, 0.9f, clrWhite, true);
        return;
    }
    // inside the cabin: floor badge (which floor is parked / just riding)
    {
        char fb[48];
        int pk = elevatorParkAt(elevT);
        if(pk >= 0)
            snprintf(fb, sizeof(fb), "FLOOR %d / %d  %s", pk + 1, ELEV_FLOORS,
                     ELEV_EVENT_NAMES[ELEV_EVENT(pk)]);
        else
            snprintf(fb, sizeof(fb), "LIFT  %d FLOORS", ELEV_FLOORS);
        C2D_DrawRectSolid(80.0f, 3.0f, 0.55f, 240.0f, 15.0f, C2D_Color32(0x00, 0x00, 0x00, 0xA0));
        drawText(fb, 200.0f, 5.0f, 0.55f, clrWhite, true);
    }
}
// horizontal rectangle at height y (floors, disco tiles, cabin deck): depth
// is forced to a huge value so it sorts before EVERY other face. The old
// corner-based sort averaged a big floor quad's depth over the whole room
// and could draw floor patches over props resting on it (the black wedges
// and diagonal slices).
static void addFloorQuad(float x0, float z0, float x1, float z1, float y, u32 col)
{
    int before = faceCount, i;
    Vec3 q[4] = {
        {
 x0, y, z0 }
, {
 x1, y, z0 }
, {
 x1, y, z1 }
, {
 x0, y, z1 }
    }
;
    addFace(q, col, 1.0f);
    for(i = before;
 i < faceCount;
 i++) faces[i].depth = 1.0e9f;
}
// non-solid box at a given height (candles, bunting strings, cake decor)
static void addBoxY(float x, float z, float y, float w, float h, float d, u32 col){
    Prop p;
    p.x = x; p.z = z; p.w = w; p.d = d; p.h = h; p.y = y; p.col = col; p.solid = false;
    addPlaceProp(&p);
}
// HAPPY BIRTHDAY! animated party decor: checker floor, candle flames,
// bunting, floating balloons and falling confetti.
static void drawBirthdayFaces(void){
    static const u32 BDAY_COLS[8] = {
        0xE84C4CFF, 0xF2D24AFF, 0x4C8BE8FF, 0x5CD85CFF,
        0xF27AA8FF, 0xA85CE8FF, 0x4CE0E8FF, 0xF08A2AFF
    };
    int i, ix, iz, k;
    // checkerboard party floor inside the room (y=0.02, drawn first)
    for(iz = 0; iz < 8; iz++){
        for(ix = 0; ix < 8; ix++){
            float x0 = -11.7f + (float)ix * 2.925f;
            float z0 = -11.7f + (float)iz * 2.925f;
            addFloorQuad(x0, z0, x0 + 2.925f, z0 + 2.925f, 0.02f,
                         ((ix + iz) & 1) ? 0xF8C8DCFF : 0xFFF5F0FF);
        }
    }
    // candles on the top cake tier with flickering flames
    for(i = 0; i < 5; i++){
        float cx = -0.28f + 0.14f * (float)i;
        float fl = 0.055f + 0.012f * sinf(gameTime * 11.0f + (float)i * 1.7f);
        float fy = 2.46f;
        Vec3 a[4] = { {cx - fl, fy, 2.0f}, {cx + fl, fy, 2.0f},
                      {cx + fl * 0.35f, fy + fl * 2.4f, 2.0f}, {cx - fl * 0.35f, fy + fl * 2.4f, 2.0f} };
        Vec3 b[4] = { {cx, fy, 2.0f - fl}, {cx, fy, 2.0f + fl},
                      {cx, fy + fl * 2.4f, 2.0f + fl * 0.35f}, {cx, fy + fl * 2.4f, 2.0f - fl * 0.35f} };
        Vec3 c2[4] = { {cx - fl * 0.45f, fy + fl * 0.3f, 2.0f}, {cx + fl * 0.45f, fy + fl * 0.3f, 2.0f},
                       {cx + fl * 0.2f, fy + fl * 1.6f, 2.0f}, {cx - fl * 0.2f, fy + fl * 1.6f, 2.0f} };
        addBoxY(cx, 2.0f, 2.16f, 0.06f, 0.30f, 0.06f, BDAY_COLS[(i * 2 + 2) & 7]);
        addFace(a, 0xFFB23AFF, 1.0f);
        addFace(b, 0xFFB23AFF, 1.0f);
        addFace(c2, 0xFFF2A8FF, 1.0f);
    }
    // bunting flags strung across the room and on the back wall
    {
        static const float FLAG_Z[3] = { -11.55f, -4.0f, 6.0f };
        int r;
        for(r = 0; r < 3; r++){
            float z = FLAG_Z[r];
            addBoxY(0.0f, z, 3.42f, 23.4f, 0.06f, 0.06f, 0xF5F5F5FF);
            for(i = 0; i < 14; i++){
                float x = -10.85f + (float)i * 1.55f;
                Vec3 t[4] = { {x, 3.40f, z}, {x + 1.40f, 3.40f, z},
                              {x + 0.70f, 2.80f, z}, {x + 0.70f, 2.80f, z} };
                addFace(t, BDAY_COLS[(i + r * 2) & 7], 1.0f);
            }
        }
    }
    // floating balloons (octahedra) on strings with a gentle bob and sway
    {
        static const float BX[12] = { -7.5f, -4.0f, 4.2f, 7.6f, -8.4f, 8.6f, -6.0f, 6.2f, -9.2f, 9.0f, -3.0f, 3.4f };
        static const float BZ[12] = { -5.0f, -2.5f, -3.0f, -5.6f, 2.0f, 1.4f, 5.6f, 5.2f, -8.8f, -8.4f, -8.0f, -8.6f };
        static const float BY[12] = { 3.3f, 3.6f, 3.4f, 3.5f, 3.1f, 3.2f, 3.7f, 3.3f, 3.6f, 3.0f, 3.4f, 3.8f };
        for(i = 0; i < 12; i++){
            float r = 0.42f;
            float bx = BX[i] + sinf(gameTime * 0.9f + (float)i * 0.7f) * 0.10f;
            float by = BY[i] + sinf(gameTime * 1.4f + (float)i * 1.1f) * 0.12f;
            float bz = BZ[i];
            float y0 = by - r * 1.3f, y1 = 0.15f;
            Vec3 s1[4] = { {bx - 0.015f, y0, bz}, {bx + 0.015f, y0, bz}, {bx + 0.015f, y1, bz}, {bx - 0.015f, y1, bz} };
            Vec3 s2[4] = { {bx, y0, bz - 0.015f}, {bx, y0, bz + 0.015f}, {bx, y1, bz + 0.015f}, {bx, y1, bz - 0.015f} };
            Vec3 top = { bx, by + r * 1.3f, bz }, bot = { bx, by - r * 1.3f, bz };
            Vec3 e[4] = { {bx + r, by, bz}, {bx, by, bz + r}, {bx - r, by, bz}, {bx, by, bz - r} };
            addFace(s1, 0xF0E8E0FF, 1.0f);
            addFace(s2, 0xF0E8E0FF, 1.0f);
            for(k = 0; k < 4; k++){
                Vec3 q1[4] = { top, e[k], e[(k + 1) & 3], e[(k + 1) & 3] };
                Vec3 q2[4] = { bot, e[(k + 1) & 3], e[k], e[k] };
                addFace(q1, BDAY_COLS[i & 7], 1.0f);
                addFace(q2, BDAY_COLS[i & 7], 0.85f);
            }
        }
    }
    // falling confetti pieces
    for(i = 0; i < 36; i++){
        float px = -10.0f + (float)(hash2(301 + i * 7, 77) % 2000) / 100.0f;
        float pz = -10.0f + (float)(hash2(307 + i * 11, 77) % 2000) / 100.0f;
        float sp = 0.55f + (float)(hash2(311 + i * 13, 77) % 70) / 100.0f;
        float off = (float)(hash2(313 + i, 77) % 700) / 100.0f;
        float y = 6.6f - fmodf(gameTime * sp + off, 6.6f);
        float x = px + sinf(gameTime * 1.7f + (float)i) * 0.35f;
        float z = pz + cosf(gameTime * 1.3f + (float)i * 0.5f) * 0.35f;
        float s = 0.07f;
        Vec3 c1[4] = { {x - s, y - s, z}, {x + s, y - s, z}, {x + s, y + s, z}, {x - s, y + s, z} };
        Vec3 c3[4] = { {x, y - s, z - s}, {x, y - s, z + s}, {x, y + s, z + s}, {x, y + s, z - s} };
        addFace(c1, BDAY_COLS[i & 7], 1.0f);
        addFace(c3, BDAY_COLS[i & 7], 0.9f);
    }
}
// REC CENTER: the real Rec Center hall from rec_center.glb (center_model.h).
// The model has no ground floor, so a checker-tiled floor is laid under it
// first (addFloorQuad forces depth 1e9, so everything else draws on top).
// Walls / columns come from the model; collision boxes are RC_COLLIDERS
// (invisible, not drawn).
static void drawRecCenterFaces(void)
{
    int ix, iz, pn, i;
    for(iz = 0; iz < 14; iz++){
        for(ix = 0; ix < 15; ix++){
            float x0 = -22.0f + (float)ix * 4.0f;
            float z0 = -30.0f + (float)iz * 4.0f;
            u32 cf = ((ix + iz) & 1) ? 0xC6AE8BFF : 0xBCA480FF;
            addFloorQuad(x0, z0, x0 + 4.0f, z0 + 4.0f, 0.0f, cf);
        }
    }
    for(pn = 0; pn < CM_PART_COUNT; pn++){
        const CM_Part* part = &CM_PARTS[pn];
        u32 col = C2D_Color32((u8)(part->r * 255.0f), (u8)(part->g * 255.0f), (u8)(part->b * 255.0f), 0xFF);
        for(i = 0; i < part->faceCount * 9; i += 9){
            Vec3 v[3];
            int vi;
            for(vi = 0; vi < 3; vi++){
                v[vi].x = part->data[i + vi * 3 + 0];
                v[vi].y = part->data[i + vi * 3 + 1];
                v[vi].z = part->data[i + vi * 3 + 2];
            }
            addTriFaceCull(v, col, part->cull, false);
        }
    }
}
// vertical wall tiles in the plane z = const (xs: nx+1 column edges, ys:
// ny+1 row edges). Cells of column holeCol in rows < holeRows are either
// skipped (holeCol2 == 0: open doorway) or drawn in holeCol2 (door panel).
static void addWallZ(float z, const float* xs, int nx, const float* ys, int ny,                     u32 col, int holeCol, int holeRows, u32 holeCol2){
    int i, j;
    for(j = 0;
 j < ny;
 j++){
        for(i = 0;
 i < nx;
 i++){
            u32 c = col;
            if(i == holeCol && j < holeRows){
                if(holeCol2 == 0) continue;
                c = holeCol2;
            }
            Vec3 q[4] = {
                {
 xs[i], ys[j], z }
, {
 xs[i+1], ys[j], z }
,                {
 xs[i+1], ys[j+1], z }
, {
 xs[i], ys[j+1], z }
            }
;
            addFace(q, c, 1.0f);
        }
    }
}
// vertical wall tiles in the plane x = const (zs: nz+1 column edges along z)
static void addWallX(float x, const float* zs, int nz, const float* ys, int ny, u32 col){
    int i, j;
    for(j = 0;
 j < ny;
 j++)        for(i = 0;
 i < nz;
 i++){
            Vec3 q[4] = {
                {
 x, ys[j], zs[i] }
, {
 x, ys[j], zs[i+1] }
,                {
 x, ys[j+1], zs[i+1] }
, {
 x, ys[j+1], zs[i] }
            }
;
            addFace(q, col, 1.0f);
        }
}
// one event-floor room's floor/dressing. shell=1: floor tiles (disco: 4x4
// colours cycling every beat; trampoline floors: 4x5 plain tiles) + the
// doorway threshold - all stacked first (addFloorQuad). shell=0: the dressing
// that creeps on top (the trampoline pad).
static void drawElevatorFloor(int fi, int shell)
{
    static const u32 DISCO[5] = {
 0xE84A4AFF, 0x4CA8E8FF, 0xF2C14AFF, 0x53D769FF, 0x9B5CE8FF }
;
    static const u32 BASE[2]  = {
 0x262B36FF, 0x443A5EFF }
;
    float w  = ELEV_PLAT_X * 2.0f;
                       // 8.0
    float z0 = ELEV_PLAT_Z0;
                              // -11.0 (back wall face)
    float z1 = ELEV_ROOM_FZ - ELEV_ROOM_T * 0.5f;
         // -1.72 (front wall face)
    float d  = z1 - z0;
                                   // 9.28
    float y  = ELEV_FLOOR_Y[fi];
    int ev = ELEV_EVENT(fi);
                              // 0 disco, 1 trampoline
    int tx, tz;
    if(shell){
        int nz = (ev == 0) ? 4 : 5;
        for(tz = 0;
 tz < nz;
 tz++){
            for(tx = 0;
 tx < 4;
 tx++){
                float x0 = -ELEV_PLAT_X + (float)tx * (w / 4.0f);
                float zz = z0 + (float)tz * (d / (float)nz);
                u32 col;
                if(ev == 0){
                    int ci = (tx + tz * 2 + (int)(gameTime * 3.0f)) % 5;
                    if(ci < 0) ci += 5;
                    col = DISCO[ci];
                }
 else col = BASE[ev];
                addFloorQuad(x0, zz, x0 + w / 4.0f, zz + d / (float)nz, y, col);
            }
        }
        // doorway threshold between the room floor and the cabin deck
        addFloorQuad(-ELEV_DOOR_HALF, z1, ELEV_DOOR_HALF, ELEV_PLAT_Z1, y, BASE[ev]);
        return;
    }
    if(ev == 1){
        // TRAMPOLINE: pink bounce pad (updatePlayer launches you on it)
        Prop pad = {
 0.0f, -6.0f, 2.4f, 3.0f, 0.22f, y + 0.01f, 0xE85C9AFF, false }
;
        addPlaceProp(&pad);
        Prop pt  = {
 0.0f, -6.0f, 1.7f, 2.3f, 0.05f, y + 0.24f, 0xF2A23AFF, false }
;
        addPlaceProp(&pt);
    }
}
// CRAZY ELEVATOR. The lobby, the closed event-floor room and the moving
// cabin are drawn from tiled flat quads in the plane of each wall (door
// glow, sign plates and lamps are tiles of that same grid), so no decal
// ever fights a wall face behind it. Only the room the player stands in is
// drawn - the other floors' rooms are not - so nothing from another level
// can bleed through a ceiling. Floors are stacked first (addFloorQuad),
// everything else is depth-sorted per tile / per prop.
static void drawElevatorFaces(void)
{
    float top = elevatorTopY();
    int i, fi, ix, iz;
    int inLobby = (cam.pos.y < 3.1f && cam.pos.z > 8.35f);
    // which event-floor room is in view: the room the player stands in (or
    // its doorway), else the room the cabin is docked at while riding it
    int room = elevRoomIndex();
    int inCabin = (!inLobby && room < 0);
    if(inCabin && elevatorDocked()){
    
    for(fi = 0;
 fi < ELEV_FLOORS;
 fi++)
            if(fabsf(top - ELEV_FLOOR_Y[fi]) < 0.08f) room = fi;
    }
    int dockedHere = (room >= 0 && elevatorDocked() && fabsf(top - ELEV_FLOOR_Y[room]) < 0.08f);
    int cabVisible = inCabin || dockedHere;
    // ---- floors first (huge depth) -----------------------------------------    
// lobby: warm checker tiles right up to the walls
    if(inLobby){
        for(iz = 0;
 iz < 7;
 iz++){
            for(ix = 0;
 ix < 5;
 ix++){
                float x0 = -5.05f + (float)ix * (10.10f / 5.0f);
                float z0 =  8.35f + (float)iz * (13.80f / 7.0f);
                u32 c = ((ix + iz) & 1) ? 0xC9B48CFF : 0xB39A6CFF;
                addFloorQuad(x0, z0, x0 + 10.10f / 5.0f, z0 + 13.80f / 7.0f, 0.02f, c);
            }
        }
    }
    if(room >= 0) drawElevatorFloor(room, 1);
    // cabin deck + yellow rim (only when the cabin can be in view)    
if(cabVisible){
        addFloorQuad(-ELEV_HALF, -ELEV_HALF, ELEV_HALF, ELEV_HALF, top, 0x3B6FD6FF);
        addFloorQuad(-1.57f, -1.57f,  1.57f, -1.50f, top, 0xF2C14AFF);
        addFloorQuad(-1.57f,  1.50f,  1.57f,  1.57f, top, 0xF2C14AFF);
        addFloorQuad(-1.57f, -1.50f, -1.50f,  1.50f, top, 0xF2C14AFF);
        addFloorQuad( 1.50f, -1.50f,  1.57f,  1.50f, top, 0xF2C14AFF);
    }
    // ---- lobby shell (tiled) + shop stall ----------------------------------    
if(inLobby){
        static const float LY[4] = {
 0.00f, 1.07f, 2.13f, 3.20f }
;
        static const float LZ[6] = {
 8.35f, 11.11f, 13.87f, 16.63f, 19.39f, 22.15f }
;
        // side walls x = -5.05 / +5.05        
addWallX(-5.05f, LZ, 5, LY, 3, 0x8A94A6FF);
        addWallX( 5.05f, LZ, 5, LY, 3, 0x8A94A6FF);
        // back wall z = 22.15; cell (col 2, row 3) = golden SHOP sign plate        
{
            static const float BX[5] = {
 -5.05f, -1.50f, 1.20f, 4.20f, 5.05f }
;
            static const float BY[6] = {
 0.00f, 1.50f, 1.90f, 2.45f, 2.90f, 3.20f }
;
            int bx, by;
            for(by = 0;
 by < 5;
 by++)                for(bx = 0;
 bx < 4;
 bx++){
                    Vec3 q[4] = {
                        {
 BX[bx], BY[by], 22.15f }
, {
 BX[bx+1], BY[by], 22.15f }
,                        {
 BX[bx+1], BY[by+1], 22.15f }
, {
 BX[bx], BY[by+1], 22.15f }
                    }
;
                    addFace(q, (bx == 2 && by == 3) ? 0xF2C14AFF : 0x8A94A6FF, 1.0f);
                }
        }
        // front wall (inner face z = 8.35): door column (|x|<1.05, y<2.40)
        // glows orange, the cell above the door is the blue LIFT sign plate
        {
            static const float FY[4] = {
 0.00f, 1.20f, 2.40f, 3.20f }
;
            static const float FX[6] = {
 -5.05f, -3.05f, -1.05f, 1.05f, 3.05f, 5.05f }
;
            int fx, fy;
            for(fy = 0;
 fy < 3;
 fy++)
                for(fx = 0;
 fx < 5;
 fx++){
                    u32 c = 0x8A94A6FF;
                    if(fx == 2 && fy < 2) c = 0xF2A23AFF;
                    else if(fx == 2 && fy == 2) c = 0x4CA8E8FF;
                    Vec3 q[4] = {
                        {
 FX[fx], FY[fy], 8.35f }
, {
 FX[fx+1], FY[fy], 8.35f }
,
                        {
 FX[fx+1], FY[fy+1], 8.35f }
, {
 FX[fx], FY[fy+1], 8.35f }
                    }
;
                    addFace(q, c, 1.0f);
                }
        }
        // ceiling y = 3.20 with four pale lamps as part of the grid
        {
            static const float CX[6] = {
 -5.05f, -3.30f, -1.50f, 1.50f, 3.30f, 5.05f }
;
            static const float CZ[6] = {
 8.35f, 11.30f, 11.80f, 17.70f, 18.20f, 22.15f }
;
            int cx2, cz2;
            for(cz2 = 0;
 cz2 < 5;
 cz2++)                for(cx2 = 0;
 cx2 < 4;
 cx2++){
                    int lamp = ((cx2 == 1 || cx2 == 3) && (cz2 == 1 || cz2 == 3));
                    Vec3 q[4] = {
                        {
 CX[cx2], 3.20f, CZ[cz2] }
, {
 CX[cx2+1], 3.20f, CZ[cz2] }
,                        {
 CX[cx2+1], 3.20f, CZ[cz2+1] }
, {
 CX[cx2], 3.20f, CZ[cz2+1] }
                    }
;
                    addFace(q, lamp ? 0xFFF3B0FF : 0x6B7383FF, 1.0f);
                }
        }
        for(i = 0;
 i < ELEV_SHOP_COUNT;
 i++) addPlaceProp(&ELEV_SHOP[i]);
    }
    // ---- event-floor room in view (tiled shell) ----------------------------    
if(room >= 0){
        float y  = ELEV_FLOOR_Y[room];
        float h  = ELEV_ROOM_HI(room);
        u32 rc   = ELEV_ROOM_COL[room % ELEV_PAL_N];
        float zB = ELEV_PLAT_Z0;
                          // -11.0 back wall face
        float zF = ELEV_ROOM_FZ - ELEV_ROOM_T * 0.5f;
     // -1.72 front wall face
        float xsB[5] = {
 -4.0f, -2.0f, 0.0f, 2.0f, 4.0f }
;
        float zsS[5] = {
 zB, zB + 2.32f, zB + 4.64f, zB + 6.96f, zF }
;
        float ys[6];
        int ny = 3;
        ys[0] = y;
 ys[1] = y + 1.1f;
 ys[2] = y + 2.2f;
        if(h > 3.4f){
 ys[3] = y + 3.4f;
 ys[4] = y + h;
 ny = 4;
 }
        else        {
 ys[3] = y + h;
 ny = 3;
 }
        // back wall + side walls        
addWallZ(zB, xsB, 4, ys, ny, rc, -1, 0, 0);
        addWallX(-4.0f, zsS, 4, ys, ny, rc);
        addWallX( 4.0f, zsS, 4, ys, ny, rc);
        // front wall z = -1.72 with the doorway column |x|<0.9: open while the        
// cabin is docked at this floor, a dark-red gate panel otherwise        
{
            float xsF[6] = {
 -4.0f, -2.45f, -ELEV_DOOR_HALF, ELEV_DOOR_HALF, 2.45f, 4.0f }
;
            addWallZ(zF, xsF, 5, ys, ny, rc, 2, 2, dockedHere ? 0 : 0x8C2B2BFF);
            // doorway tunnel (jambs + soffit) through the 0.2 m wall
            Vec3 jl[4] = {
 {
 -ELEV_DOOR_HALF, y, zF }
, {
 -ELEV_DOOR_HALF, y, ELEV_ROOM_FZ + ELEV_ROOM_T*0.5f }
,
                           {
 -ELEV_DOOR_HALF, y + ELEV_DOOR_H, ELEV_ROOM_FZ + ELEV_ROOM_T*0.5f }
, {
 -ELEV_DOOR_HALF, y + ELEV_DOOR_H, zF }
 }
;
            Vec3 jr[4] = {
 {
  ELEV_DOOR_HALF, y, zF }
, {
  ELEV_DOOR_HALF, y, ELEV_ROOM_FZ + ELEV_ROOM_T*0.5f }
,
                           {
  ELEV_DOOR_HALF, y + ELEV_DOOR_H, ELEV_ROOM_FZ + ELEV_ROOM_T*0.5f }
, {
  ELEV_DOOR_HALF, y + ELEV_DOOR_H, zF }
 }
;
            Vec3 so[4] = {
 {
 -ELEV_DOOR_HALF, y + ELEV_DOOR_H, zF }
, {
 ELEV_DOOR_HALF, y + ELEV_DOOR_H, zF }
,
                           {
  ELEV_DOOR_HALF, y + ELEV_DOOR_H, ELEV_ROOM_FZ + ELEV_ROOM_T*0.5f }
, {
 -ELEV_DOOR_HALF, y + ELEV_DOOR_H, ELEV_ROOM_FZ + ELEV_ROOM_T*0.5f }
 }
;
            addFace(jl, rc, 0.75f);
 addFace(jr, rc, 0.75f);
 addFace(so, rc, 0.65f);
        }
        // ceiling y + h: 4 x 4 tiles        
{
            int cx2, cz2;
            for(cz2 = 0;
 cz2 < 4;
 cz2++)                for(cx2 = 0;
 cx2 < 4;
 cx2++){
                    Vec3 q[4] = {
                        {
 xsB[cx2], y + h, zsS[cz2] }
, {
 xsB[cx2+1], y + h, zsS[cz2] }
,                        {
 xsB[cx2+1], y + h, zsS[cz2+1] }
, {
 xsB[cx2], y + h, zsS[cz2+1] }
                    }
;
                    addFace(q, rc, 0.9f);
                }
        }
    }
    // ---- moving cabin: skirt, wall boxes, roof ------------------------------
    if(cabVisible){
        // skirt below the deck: flat sides only (no top face - the deck quad
        // covers it; a box's top face would overpaint the deck in the sort)
        float s = ELEV_HALF, sk = top - 0.32f;
        Vec3 s0[4] = {
 {
 -s, sk, -s }
, {
  s, sk, -s }
, {
  s, top, -s }
, {
 -s, top, -s }
 }
;
        Vec3 s1[4] = {
 {
  s, sk,  s }
, {
 -s, sk,  s }
, {
 -s, top,  s }
, {
  s, top,  s }
 }
;
        Vec3 s2[4] = {
 {
 -s, sk,  s }
, {
 -s, sk, -s }
, {
 -s, top, -s }
, {
 -s, top,  s }
 }
;
        Vec3 s3[4] = {
 {
  s, sk, -s }
, {
  s, sk,  s }
, {
  s, top,  s }
, {
  s, top, -s }
 }
;
        addFace(s0, 0x2F63C4FF, 0.65f);
        addFace(s1, 0x2F63C4FF, 0.70f);
        addFace(s2, 0x2F63C4FF, 0.75f);
        addFace(s3, 0x2F63C4FF, 0.85f);
        float hw = ELEV_HALF, t = ELEV_CAB_T, wh = ELEV_CAB_H;
        float wx = hw - t * 0.5f;
                       // side wall centre 1.44
        float pw = hw - t - ELEV_DOOR_HALF;
             // front piece 0.48
        float pc = ELEV_DOOR_HALF + pw * 0.5f;
          // 1.14
        float fz = ELEV_Z - hw + t * 0.5f;
              // front wall centre -1.44
        float yb = top + 0.02f;
                         // walls start just above the deck
        Prop wl = {
 ELEV_X - wx, ELEV_Z, t, hw*2.0f, wh, yb, 0xC6CFDEFF, false }
;
        Prop wr = {
 ELEV_X + wx, ELEV_Z, t, hw*2.0f, wh, yb, 0xC6CFDEFF, false }
;
        Prop wb = {
 ELEV_X, ELEV_Z + wx, hw*2.0f - t*2.0f, t, wh, yb, 0xC6CFDEFF, false }
;
        Prop rf = {
 ELEV_X, ELEV_Z, hw*2.0f, hw*2.0f, t, top + wh, 0x8E98ABFF, false }
;
        Prop fl = {
 ELEV_X - pc, fz, pw, t, wh, yb, 0xC6CFDEFF, false }
;
        Prop fr = {
 ELEV_X + pc, fz, pw, t, wh, yb, 0xC6CFDEFF, false }
;
        Prop lt = {
 ELEV_X, fz, ELEV_DOOR_HALF*2.0f, t, wh - ELEV_DOOR_H, yb + ELEV_DOOR_H, 0xC6CFDEFF, false }
;
        addPlaceProp(&wl);
 addPlaceProp(&wr);
 addPlaceProp(&wb);
 addPlaceProp(&rf);
        addPlaceProp(&fl);
 addPlaceProp(&fr);
 addPlaceProp(&lt);
        // door panel: fills the doorway of the cabin while it travels
        if(inCabin && !dockedHere){
            Vec3 dp[4] = {
                {
 -ELEV_DOOR_HALF, yb, fz }
, {
 ELEV_DOOR_HALF, yb, fz }
,
                {
  ELEV_DOOR_HALF, yb + ELEV_DOOR_H, fz }
, {
 -ELEV_DOOR_HALF, yb + ELEV_DOOR_H, fz }
            }
;
            addFace(dp, 0xF2A23AFF, 1.0f);
        }
    }
    // ---- room dressing (on top of the floor tiles) --------------------------
    if(room >= 0) drawElevatorFloor(room, 0);
}
// live avatar shown in the customize menu: fixed 2D pose in the centre of the
// top screen, slowly rotating, with the player's chosen colors. Parts are drawn
// back-to-front (skin -> shirt -> face -> hair) so overlap stays correct.
// draw the avatar billboard at screen position (cx,cy), scaled by sc (px per
// model unit on X), rotated by angle. skin/shirt/hair are colour indices for
// the current player; used by the customize menu and the account profile page.
static void drawAvatarParts(float cx, float cy, float sc,
                            int skin, int shirt, int hair, float angle)
{
    float ca = cosf(angle), sa = sinf(angle);
    // draw order: skin(3), shirt(1), face(2), hair(0)
    int order[4] = {
 3, 1, 2, 0 }
;
    int oi;
    for(oi = 0;
 oi < 4;
 oi++){
        int pn = order[oi];
        if(pn == 2){
            // the hand-drawn face picture replaces the model's dark face decal
            addFacePicture2D(cx, cy, sc, ca, sa, FACE_IDLE, FACE_IDLE_COUNT, FACE_IDLE_ASPECT);
            continue;
        }
        const PM_Part* part = &PM_PARTS[pn];
        u32 col;
        if(pn == 0)      col = custColor32(2, hair);
        else if(pn == 1) col = custColor32(1, shirt);
        else             col = custColor32(0, skin);
   // pn == 3
        int i;
        for(i = 0;
 i < part->faceCount * 9;
 i += 9){
            float tx[3], ty[3];
            int vi;
            for(vi = 0;
 vi < 3;
 vi++){
                float lx = part->data[i + vi*3 + 0];
                float ly = part->data[i + vi*3 + 1];
                float lz = part->data[i + vi*3 + 2];
                float rx = lx*ca - lz*sa;
                float rz = lx*sa + lz*ca;
                tx[vi] = cx + rx*sc;
                ty[vi] = cy - ly*sc*0.84f;
   // keep the model's x/y aspect
                (void)rz;
            }
            C2D_DrawTriangle(tx[0], ty[0], col, tx[1], ty[1], col, tx[2], ty[2], col, 0.5f);
        }
    }
}
static void drawCustomAvatar(float angle)
{
    drawAvatarParts(200.0f, 212.0f, 125.0f, custIdx[0], custIdx[1], custIdx[2], angle);
}
static void buildBotFaces(void)
{
    int i;
    for(i = 0;
 i < MAX_BOTS;
 i++)
        // only bots of the current place; plus the mirror twin while the
        // customize menu is open (it lives in the dorm but is hidden else)
        if((bots[i].map == currentMap) ||
           (i == 12 && customizeOpen && currentMap == 0)){
            // CRAZY ELEVATOR: the lobby NPCs stand on the ground floor (y=0).
            // Hide them while the player is up in the cabin or an event-floor
            // room - otherwise the floor tiles (drawn first, depth 1e9) let
            // them bleed through the floor of the room above.
            if(currentMap == ELEV_MAP && !(cam.pos.y < 3.1f && cam.pos.z > 8.35f)) continue;
            // the guide hides until its cube-burst has finished assembling it
            if(bots[i].guide &&
               (spawnFx.hideBot || (firstRunPending && guideStep < 0))) continue;
            // blob shadow on the floor under the bot (feet at b->pos.y); the
            // elevator lobby NPCs stand on the checker floor (y=0.02)
            float sy = (currentMap == ELEV_MAP) ? 0.04f : mapFloorY() + 0.02f;
            Vec3 sh[4] = {
                {
 bots[i].pos.x-0.30f, sy, bots[i].pos.z-0.30f }
,
                {
 bots[i].pos.x+0.30f, sy, bots[i].pos.z-0.30f }
,
                {
 bots[i].pos.x+0.30f, sy, bots[i].pos.z+0.30f }
,
                {
 bots[i].pos.x-0.30f, sy, bots[i].pos.z+0.30f }
            }
;
            addShadowQuad(sh, C2D_Color32(0x00,0x00,0x00,0x40));
            // mirror twin "breathes": gentle bobbing while the menu is open
            if(i == 12 && customizeOpen)
                bots[i].pos.y = 0.015f * sinf(gameTime * 2.1f);
            drawBot(&bots[i]);
        }
}
static void updateHands(void)
{
    u32 held = hidKeysHeld();
    circlePosition pad;
    hidCircleRead(&pad);
    float dx = pad.dx / 156.0f, dy = pad.dy / 156.0f;
    if(dx > 1.0f) dx = 1.0f;
    if(dx < -1.0f) dx = -1.0f;
    if(dy > 1.0f) dy = 1.0f;
    if(dy < -1.0f) dy = -1.0f;
    if(fabsf(dx) < 0.15f) dx = 0.0f;
    if(fabsf(dy) < 0.15f) dy = 0.0f;
    float cY = gRYaw, sY = gSYaw;
    float cP = gRPitch, sP = gSPitch;
    float R[3] = {
 cY, 0.0f, -sY }
;
    float U[3] = {
 sY*sP, -cP, cY*sP }
;
    float F[3] = {
 sY*cP, sP, cY*cP }
;
    float px = cam.pos.x, py = cam.pos.y, pz = cam.pos.z;
    // with the pen in hand, the right hand is raised forward-up to aim
    float penRaise = penHeld ? (0.55f + 0.45f * penLift) : 0.0f;
 // 0.55 idle -> 1.0 raised
    float txL, tyL, tzL, txR, tyR, tzR;
    float rollL, rollR;
    if(held & KEY_L){
        // left hand follows stick (reaches forward, palm away from camera)
        txL = px + R[0]*(dx*1.0f) + F[0]*1.4f + U[0]*(-dy*0.7f);
        tyL = py + R[1]*(dx*1.0f) + F[1]*1.4f + U[1]*(-dy*0.7f);
        tzL = pz + R[2]*(dx*1.0f) + F[2]*1.4f + U[2]*(-dy*0.7f);
        rollL = 0.0f;
    }
 else {
        // idle: hang low-left, turned sideways (palm in); visible when you look down
        txL = px + R[0]*(-0.38f) + F[0]*0.55f + U[0]*1.05f;
        tyL = py + R[1]*(-0.38f) + F[1]*0.55f + U[1]*1.05f;
        tzL = pz + R[2]*(-0.38f) + F[2]*0.55f + U[2]*1.05f;
        rollL = 1.5708f;
 // turn sideways, palm facing in    
}
    if(penHeld && penLift < 0.99f){
        // pickup animation: smoothly raise the hand to aim. The fist closes
        // in buildWorldFaces via the squeeze term. Stick control waits for the
        // full raise, so grabbing the pen is always visibly animated.        
txR = px + R[0]*0.18f + F[0]*penRaise*1.2f + U[0]*penRaise*0.55f;
        tyR = py + R[1]*0.18f + F[1]*penRaise*1.2f + U[1]*penRaise*0.55f;
        tzR = pz + R[2]*0.18f + F[2]*penRaise*1.2f + U[2]*penRaise*0.55f;
        rollR = 0.35f;
   // slight rotation for a natural "holding a pen" pose    
}
 else if(penHeld && (held & KEY_R)){
        // drawing: the stick moves the pen tip in front of the camera        
txR = px + R[0]*(dx*1.0f) + F[0]*1.4f + U[0]*(-dy*0.7f);
        tyR = py + R[1]*(dx*1.0f) + F[1]*1.4f + U[1]*(-dy*0.7f);
        tzR = pz + R[2]*(dx*1.0f) + F[2]*1.4f + U[2]*(-dy*0.7f);
        rollR = 0.0f;
    }
 else if(penHeld){
        // pen held like a pistol: bottom-right of the screen, barrel
        // pointing straight forward at the crosshair
        txR = px + R[0]*0.32f + F[0]*0.58f + U[0]*0.16f;
        tyR = py + R[1]*0.32f + F[1]*0.58f + U[1]*0.16f;
        tzR = pz + R[2]*0.32f + F[2]*0.58f + U[2]*0.16f;
        rollR = 0.0f;
    }
 else if(held & KEY_R){
        // fully raised: the stick aims the hand        
txR = px + R[0]*(dx*1.0f) + F[0]*1.4f + U[0]*(-dy*0.7f);
        tyR = py + R[1]*(dx*1.0f) + F[1]*1.4f + U[1]*(-dy*0.7f);
        tzR = pz + R[2]*(dx*1.0f) + F[2]*1.4f + U[2]*(-dy*0.7f);
        rollR = 0.0f;
    }
 else {
        // idle: hang low-right, turned sideways        
txR = px + R[0]*(0.38f) + F[0]*0.55f + U[0]*1.05f;
        tyR = py + R[1]*(0.38f) + F[1]*0.55f + U[1]*1.05f;
        tzR = pz + R[2]*(0.38f) + F[2]*0.55f + U[2]*1.05f;
        rollR = -1.5708f;
 // turn sideways, palm facing in    
}
    if(royActive){
        float bob = sinf(gameTime * 2.4f) * 0.007f;
        float sway = sinf(gameTime * 1.3f) * 0.005f;
        txR = px + R[0]*(0.30f + sway) + F[0]*0.55f + U[0]*(0.16f + bob);
        tyR = py + R[1]*(0.30f + sway) + F[1]*0.55f + U[1]*(0.16f + bob);
        tzR = pz + R[2]*(0.30f + sway) + F[2]*0.55f + U[2]*(0.16f + bob);
        rollR = 0.0f;
    }
    else
    // paintball: the right hand raises the gun and aims with the stick
    if(pbActive){
        txR = px + R[0]*(dx*1.0f) + F[0]*1.3f + U[0]*0.4f;
        tyR = py + R[1]*(dx*1.0f) + F[1]*1.3f + U[1]*0.4f;
        tzR = pz + R[2]*(dx*1.0f) + F[2]*1.3f + U[2]*0.4f;
        rollR = 0.0f;
    }
 else
    // dodgeball: the right hand is raised forward to throw
    if(dbActive){
        txR = px + R[0]*(dx*0.8f) + F[0]*1.2f + U[0]*0.2f;
        tyR = py + R[1]*(dx*0.8f) + F[1]*1.2f + U[1]*0.2f;
        tzR = pz + R[2]*(dx*0.8f) + F[2]*1.2f + U[2]*0.2f;
        rollR = 0.0f;
    }
 else
    // theater: the right hand holds the sword raised; R swings it (roll anim.)
    if(currentMap == 5){
        txR = px + R[0]*0.2f + F[0]*1.1f + U[0]*0.35f;
        tyR = py + R[1]*0.2f + F[1]*1.1f + U[1]*0.35f;
        tzR = pz + R[2]*0.2f + F[2]*1.1f + U[2]*0.35f;
        rollR = 0.0f;
        if(held & KEY_R){
            // swing: sweep the blade down and back up (one fast arc per press)            
if(swordSwing >= 0.0f) swordSwing = -2.4f;
        }
    }
    // ease the swing back to rest (positive = neutral)    
if(swordSwing < 0.0f){
        swordSwing += 0.18f;
        if(swordSwing > 0.0f) swordSwing = 0.0f;
        rollR += swordSwing * 0.6f;
    }
    moveHandTo(&handL, txL, tyL, tzL);
    moveHandTo(&handR, txR, tyR, tzR);
    handL.roll += (rollL - handL.roll) * 0.25f;
    handR.roll += (rollR - handR.roll) * 0.25f;
}
// teleport to a place from any other; keeps the player on the floor
static void teleportToPlace(int place, int fromPlace)
{
    shopOpen = false;
   // the Lift Shop menu belongs to the counter only
    elevPanelOpen = false;
    if(place == 2){
 // dudes zone: face the fountain
        cam.pos.x = 0.0f;
 cam.pos.z = 6.0f;
    
    cam.yaw = 3.14159f;
 cam.pitch = 0.0f;
    }
 else if(place == 1){
 // chill zone: near the campfire
        cam.pos.x = 3.0f;
 cam.pos.z = 4.0f;
        cam.yaw = -1.2f;
 cam.pitch = 0.0f;
    }
 else if(place == 3){
 // play room        
cam.pos.x = 0.0f;
 cam.pos.z = 6.0f;
        cam.yaw = 3.14159f;
 cam.pitch = 0.0f;
    }
 else if(place == 4){
 // memorial        
cam.pos.x = 0.0f;
 cam.pos.z = 6.0f;
        cam.yaw = 3.14159f;
 cam.pitch = 0.0f;
    }
 else if(place == 5){
 // theater: stand in the audience, face the stage
        cam.pos.x = 0.0f;
 cam.pos.z = -6.0f;
    
    cam.yaw = 0.0f;
 cam.pitch = 0.0f;
    }
 else if(place == OBBY_MAP){
 // cool obby: on the start pad, looking down the course        
cam.pos.x = OBBY_START_X;
 cam.pos.z = OBBY_START_Z;
        cam.yaw = 0.0f;
 cam.pitch = 0.0f;
    }
 else if(place == ELEV_MAP){
 // crazy elevator: spawn in the lobby, facing its lift door
        cam.pos.x = 0.0f;
 cam.pos.z = 18.0f;
        cam.yaw = 3.14159f;
 cam.pitch = 0.0f;
        elevT = 0.0f;
               // cabin parked at floor 1
        elevLastZ = cam.pos.z;
    }
 else if(place == DB_MAP){
 // dodgeball gym: wait at your end of the court
    
    cam.pos.x = 0.0f;
 cam.pos.z = -10.0f;
        cam.yaw = 0.0f;
 cam.pitch = 0.0f;
    }
 else if(place == CRE_MAP){
 // create room: start in the centre
    
    cam.pos.x = 0.0f;
 cam.pos.z = 0.0f;
        cam.yaw = 0.0f;
 cam.pitch = 0.0f;
    }
 else if(place == BR_MAP){
 // backrooms: centre of the maze
        cam.pos.x = BR_SPAWN_X;
 cam.pos.z = BR_SPAWN_Z;
        cam.yaw = 0.0f;
 cam.pitch = 0.0f;
    }
 else if(place == BDAY_MAP){
 // happy birthday: stand inside the room, facing the cake table
        cam.pos.x = 0.0f;
 cam.pos.z = 8.5f;
        cam.yaw = 3.14159f;
 cam.pitch = 0.0f;
    }
 else if(place == RC_MAP){
 // rec center: spawn in the model hall, looking at the central columns
        cam.pos.x = 18.0f;
 cam.pos.z = 0.0f;
        cam.yaw = -1.5708f;
 cam.pitch = 0.0f;
    }
 else {
 // dorm
    
    cam.pos.x = 0.0f;
 cam.pos.z = 1.0f;
        cam.yaw = 3.14159f;
 cam.pitch = 0.0f;
    }
    // obby: mapFloorY() reads the old cam.pos.y, so set the standing height directly
    cam.pos.y = (place == OBBY_MAP) ? (OBBY_START_Y + 1.3f) : mapEyeY();
    
cam.vy = 0.0f;
 cam.grounded = true;
    if(place != fromPlace){
        botMsg[0] = 0;
        // Rec Room style loading screen: freeze the world and show the
        // "GOING TO <place>" overlay for 5 seconds while it "prepares".
        loadT = 5.0f;
        loadPlace = place;
    }
}
// floor height per map: dorm room floor y=0 with a raised ladder/platform
// (the mezzanine), procedural places y=0.
// DormRoom v1 geometry (room_model.h):
//  - ladder "part 28": rungs from x~-1.96 (y 0) up to x~-2.6 (y 2.78), z[1.6..2.1]
//  - platform "part 30": top surface y 2.78, x[-4.85..-2.50], z[-3.02..2.48]
static float dormFloorAt(float x, float z)
{
    // the ladder climbs smoothly from the floor at the bottom (x=-1.90)
    // up to the mezzanine (x=-2.55). Walking towards -x rises; back down
    // towards the door (x=-1.90) lowers.
    if(x >= -2.60f && x <= -1.88f && z >= 1.55f && z <= 2.20f){
        float t = (x - (-1.88f)) / ((-2.60f) - (-1.88f));
 // 0 bottom..1 top
        if(t < 0.0f) t = 0.0f;
        if(t > 1.0f) t = 1.0f;
        return 2.78f * t;
    }
    // the mezzanine: flat 2.78 on top, but only once the player has actually
    // climbed up (feet above ~1.9). Walking underneath stays on the floor.
    if(x >= -4.88f && x <= -2.42f && z >= -3.05f && z <= 2.50f){
        float feet = cam.pos.y - 1.3f;
        if(feet > 1.9f) return 2.78f;
    }
    return 0.0f;
}
// cool obby: the floor is the top of the solid platform under the player.
// A platform counts only when its top is at (or just below) the feet, so
// rising past it or walking underneath never lifts the player. 0 = lava.
static float obbyFloorAt(float x, float z){
    float feet = cam.pos.y - 1.3f;
    float best = 0.0f;
    int i;
    for(i = 0;
 i < OBBY_COUNT;
 i++){
        const Prop* p = &OBBY_PROPS[i];
        if(!p->solid) continue;
        float top = p->y + p->h;
        if(top <= best || top > feet + 0.2f) continue;
        if(x < p->x - p->w*0.5f - 0.15f || x > p->x + p->w*0.5f + 0.15f) continue;
        if(z < p->z - p->d*0.5f - 0.15f || z > p->z + p->d*0.5f + 0.15f) continue;
        best = top;
    }
    return best;
}
// CRAZY ELEVATOR: the cabin shuttles through ELEV_FLOORS (16) event floors:
// park ELEV_STOP_T at each one, ELEV_STEP_T to the next, then the express
// drop from the top floor straight down to floor 1. All of it is a function
// of the ride clock elevT, so the drawn cabin and the floor the player stands
// on always agree. elevT advances in updatePlayer ALWAYS, so the cabin keeps
// its schedule even while the player is standing in a floor room: it parks
// for ELEV_STOP_T and then rides on without the player.
static float elevDropT(void)
{
    // keep the old express speed (13.2 m in 1.6 s -> 12.4 m/s peak)
    return (ELEV_FLOOR_Y[ELEV_FLOORS-1] - ELEV_FLOOR_Y[0]) * (1.6f / 13.2f);
}
static float elevCycleT(void)
{
    return ELEV_FLOORS * ELEV_STOP_T + (ELEV_FLOORS - 1) * ELEV_STEP_T + elevDropT();
}
// floor index the cabin is parked at right now, or -1 while it moves
static int elevatorParkAt(float t)
{
    float cycle = elevCycleT();
    t = fmodf(t, cycle);
    if(t < 0.0f) t += cycle;
    int i;
    float cur = 0.0f;
    for(i = 0;
 i < ELEV_FLOORS;
 i++){
        if(t < cur + ELEV_STOP_T) return i;
        cur += ELEV_STOP_T;
        if(i < ELEV_FLOORS - 1){
            if(t < cur + ELEV_STEP_T) return -1;
      // travelling to the next floor
            cur += ELEV_STEP_T;
        }
    }
    return -1;
                                        // express drop
}
static float elevatorTopAt(float t)
{
    float cycle = elevCycleT();
    t = fmodf(t, cycle);
    if(t < 0.0f) t += cycle;
    int i;
    float cur = 0.0f;
    for(i = 0;
 i < ELEV_FLOORS;
 i++){
        if(t < cur + ELEV_STOP_T) return ELEV_FLOOR_Y[i];
      // parked here
        cur += ELEV_STOP_T;
        if(i < ELEV_FLOORS - 1){
            if(t < cur + ELEV_STEP_T){
                float u = (t - cur) / ELEV_STEP_T;
                u = u*u*(3.0f - 2.0f*u);
                        // ease in/out
                return ELEV_FLOOR_Y[i] + (ELEV_FLOOR_Y[i+1] - ELEV_FLOOR_Y[i]) * u;
            }
            cur += ELEV_STEP_T;
        }
    }
    // express drop from the top floor back to floor 1
    float dropT = elevDropT();
    float u = (t - cur) / dropT;
    if(u < 0.0f) u = 0.0f;
    if(u > 1.0f) u = 1.0f;
    u = u*u*(3.0f - 2.0f*u);
    return ELEV_FLOOR_Y[ELEV_FLOORS-1] + (ELEV_FLOOR_Y[0] - ELEV_FLOOR_Y[ELEV_FLOORS-1]) * u;
}
static float elevatorTopY(void)
{
    return elevatorTopAt(elevT);
}
// index of the event-floor room the player is standing in, or -1 (lobby,
// cabin or shaft). Used by the drawing and the floor picker (the ride clock
// no longer pauses for it: the cabin leaves without the player).
static int elevRoomIndex(void)
{
    if(currentMap != ELEV_MAP) return -1;
    if(cam.pos.x < -ELEV_PLAT_X - 0.3f || cam.pos.x > ELEV_PLAT_X + 0.3f) return -1;
    if(cam.pos.z < ELEV_PLAT_Z0 - 0.3f || cam.pos.z > ELEV_PLAT_Z1 + 0.3f) return -1;
    float feet = cam.pos.y - 1.3f;
    int fi;
    for(fi = 0;
 fi < ELEV_FLOORS;
 fi++)
        if(feet >= ELEV_FLOOR_Y[fi] - 0.35f && feet < ELEV_FLOOR_Y[fi] + ELEV_ROOM_HI(fi)) return fi;
    return -1;
}
// floor under the player on the elevator map: the cabin top while standing
// over the cabin, the top of the highest event-floor platform below the
// feet while on a floor, otherwise the ground floor (0)
static float elevatorFloorAt(float x, float z)
{
    float feet = cam.pos.y - 1.3f;
    float best = 0.0f;
    float top = elevatorTopY();
    if(top <= feet + 0.25f &&
       x >= ELEV_X - ELEV_HALF - 0.10f && x <= ELEV_X + ELEV_HALF + 0.10f &&
       z >= ELEV_Z - ELEV_HALF - 0.10f && z <= ELEV_Z + ELEV_HALF + 0.10f)
        best = top;
    if(x >= -ELEV_PLAT_X && x <= ELEV_PLAT_X && z >= ELEV_PLAT_Z0 && z <= ELEV_PLAT_Z1){
        int i;
        for(i = 0;
 i < ELEV_FLOORS;
 i++){
            float fy = ELEV_FLOOR_Y[i];
            if(fy > best && fy <= feet + 0.25f) best = fy;
        }
    }
    return best;
}
// ceiling height of the space the player is in on the CRAZY ELEVATOR map.
// Used as a ceiling collider in updatePlayer: jumping (or the spring shoes)
// must not pass through the event-room ceiling, the cabin roof or the lobby
// roof. Returns a huge value outside any roofed space.
static float elevatorCeilY(void)
{
    float feet = cam.pos.y - 1.3f;
    if(cam.pos.x >= -ELEV_PLAT_X && cam.pos.x <= ELEV_PLAT_X &&
       cam.pos.z >= ELEV_PLAT_Z0 && cam.pos.z <= ELEV_PLAT_Z1){
        float fy = -1.0f;
        int fi, rfi = -1;
        for(fi = 0;
 fi < ELEV_FLOORS;
 fi++){
            float y = ELEV_FLOOR_Y[fi];
            if(y <= feet + 0.25f && y > fy){
 fy = y;
 rfi = fi;
 }
        }
        if(rfi >= 0){
            // the doorway tunnel between room and shaft has a lower soffit
            if(cam.pos.z >= ELEV_ROOM_FZ - ELEV_ROOM_T * 0.5f &&
               fabsf(cam.pos.x) < ELEV_DOOR_HALF)
                return fy + ELEV_DOOR_H;
            return fy + ELEV_ROOM_HI(rfi);
        }
    }
    float top = elevatorTopY();
    if(fabsf(cam.pos.x - ELEV_X) <= ELEV_HALF - ELEV_CAB_T &&
       fabsf(cam.pos.z - ELEV_Z) <= ELEV_HALF - ELEV_CAB_T &&
       feet >= top - 0.30f && feet <= top + ELEV_CAB_H)
        return top + ELEV_CAB_H;
    // lobby front wall doorway: underside of the lintel at 2.40
    if(cam.pos.z >= 8.05f && cam.pos.z <= 8.35f && fabsf(cam.pos.x) < 1.05f)
        return 2.40f;
    // waiting room ceiling (the roof tiles are drawn at y = 3.20)
    if(cam.pos.x > -5.05f && cam.pos.x < 5.05f && cam.pos.z > 8.20f && cam.pos.z < 22.15f)
        return 3.20f;
    return 1000.0f;
}
// the cabin is "docked" while it is parked at a floor: only then the cabin
// door and the floor doorway open (the express drop flies past every floor)
static int elevatorDocked(void)
{
    return elevatorParkAt(elevT) >= 0;
}
// CRAZY ELEVATOR floor picker: the lift takes the player to floor idx
// (0-based). The ride clock jumps to the START of floor idx's park window
// and the player appears INSIDE the cabin there, facing the door: step out
// into the room, or stay in and ride on. The clock never waits - the cabin
// leaves after its normal 3 s stop whether the player got out or not.
static void elevSummonFloor(int idx)
{
    if(idx < 0 || idx >= ELEV_FLOORS) return;
    // floor idx starts at idx*(STOP+STEP); a few ms in so it is not the edge
    elevT = (float)idx * (ELEV_STOP_T + ELEV_STEP_T) + 0.05f;
    cam.pos.x = ELEV_X;
 cam.pos.z = ELEV_Z;
    cam.pos.y = elevatorTopY() + 1.3f;
    cam.yaw = 3.14159f;
 cam.pitch = 0.0f;
    // face the open cabin door (-Z)
    cam.vy = 0.0f;
 cam.grounded = true;
    setBotMsg("Floor %d of %d - %s! Step out or ride on.", idx + 1, ELEV_FLOORS, ELEV_EVENT_NAMES[ELEV_EVENT(idx)]);
}
// solid boxes of the closed cabin at its current height (same boxes that
// drawElevatorFaces draws): the walls plus the door panel while travelling
static int elevatorCabinColliders(Prop* out)
{
    float top = elevatorTopY();
    float hw = ELEV_HALF, t = ELEV_CAB_T, wh = ELEV_CAB_H;
    float ix = hw - t * 0.5f;
    float pw = hw - t - ELEV_DOOR_HALF;
    float pc = ELEV_DOOR_HALF + pw * 0.5f;
    float fz = ELEV_Z - hw + t * 0.5f;
    float yb = top + 0.02f;
    int n = 0;
    Prop wl = {
 ELEV_X - ix, ELEV_Z, t, hw*2.0f, wh, yb, 0, true }
;
    Prop wr = {
 ELEV_X + ix, ELEV_Z, t, hw*2.0f, wh, yb, 0, true }
;
    Prop wb = {
 ELEV_X, ELEV_Z + ix, hw*2.0f - t*2.0f, t, wh, yb, 0, true }
;
    Prop fl = {
 ELEV_X - pc, fz, pw, t, wh, yb, 0, true }
;
    Prop fr = {
 ELEV_X + pc, fz, pw, t, wh, yb, 0, true }
;
    out[n++] = wl;
 out[n++] = wr;
 out[n++] = wb;
 out[n++] = fl;
 out[n++] = fr;
    if(!elevatorDocked()){
        Prop dr = {
 ELEV_X, fz + 0.03f, ELEV_DOOR_HALF*2.0f, 0.08f, ELEV_DOOR_H, top, 0, true }
;
        out[n++] = dr;
    }
    return n;
}
// push the player's capsule out of a solid axis-aligned prop (same response
// as the prop loop in collidePlayer)
static void pushOutBox(const Prop* p, float R){
    float p0y = cam.pos.y - 1.3f + 0.05f;
    float p1y = cam.pos.y + 0.6f;
    if(p->y + p->h < p0y || p->y > p1y - 0.15f) return;
    float minX = p->x - p->w*0.5f, maxX = p->x + p->w*0.5f;
    float minZ = p->z - p->d*0.5f, maxZ = p->z + p->d*0.5f;
    float cx = fminf(fmaxf(cam.pos.x, minX), maxX);
    float cz = fminf(fmaxf(cam.pos.z, minZ), maxZ);
    float dx = cam.pos.x - cx, dz = cam.pos.z - cz;
    float d2 = dx*dx + dz*dz;
    if(d2 >= R*R) return;
    float d = sqrtf(d2);
    if(d > 1e-4f){
        cam.pos.x = cx + dx * (R/d);
        cam.pos.z = cz + dz * (R/d);
    }
 else {
        float px = fminf(cam.pos.x - minX, maxX - cam.pos.x);
        float pz = fminf(cam.pos.z - minZ, maxZ - cam.pos.z);
        if(px < pz){
            if(cam.pos.x - minX < maxX - cam.pos.x) cam.pos.x = minX - R;
            else cam.pos.x = maxX + R;
        }
 else {
            if(cam.pos.z - minZ < maxZ - cam.pos.z) cam.pos.z = minZ - R;
            else cam.pos.z = maxZ + R;
        }
    }
}
// floor height per map: dorm room has the ladder+mezzanine, the obby stands
// on its platforms, the elevator stands on its moving cabin, the other
// procedural places are flat
static float mapFloorY(void)
{
    if(currentMap == 0)
        return dormFloorAt(cam.pos.x, cam.pos.z);
    if(currentMap == OBBY_MAP)
        return obbyFloorAt(cam.pos.x, cam.pos.z);
    if(currentMap == ELEV_MAP)
        return elevatorFloorAt(cam.pos.x, cam.pos.z);
    if(currentMap == ROY_MAP)
        return royFloorY();
    return 0.0f;
}
// third-person camera helpers: is a point inside any solid box of this map?
// (camera collision only; the player capsule keeps using collidePlayer)
static bool camPointBlocked(float x, float y, float z, float m)
{
    int i;
    if(currentMap == 0){
        for(i = 0;
 i < (int)(sizeof(ROOM_COLLIDERS)/sizeof(ROOM_COLLIDERS[0]));
 i++){
            const ColBox* b = &ROOM_COLLIDERS[i];
            if(x > b->minX - m && x < b->maxX + m && y > b->minY - m && y < b->maxY + m &&
               z > b->minZ - m && z < b->maxZ + m) return true;
        }
        return false;
    }
    if(currentMap == BR_MAP){
        for(i = 0;
 i < BR_COLLIDER_COUNT;
 i++){
            const ColBox* b = &BR_COLLIDERS[i];
            if(x > b->minX - m && x < b->maxX + m && y > b->minY - m && y < b->maxY + m &&
               z > b->minZ - m && z < b->maxZ + m) return true;
        }
        return false;
    }
    // paintball arena / dodgeball gym: open field, no camera boxes (the cover
    // walls and stands may be clipped through by the camera)
    if(currentMap == PB_MAP || currentMap == DB_MAP) return false;
    int np = 0;
    const Prop* ps = placeProps(currentMap, &np);
    for(i = 0;
 i < np;
 i++){
        const Prop* p = &ps[i];
        if(!p->solid) continue;
        if(x > p->x - p->w*0.5f - m && x < p->x + p->w*0.5f + m &&
           y > p->y - m && y < p->y + p->h + m &&
           z > p->z - p->d*0.5f - m && z < p->z + p->d*0.5f + m) return true;
    }
    for(i = 0;
 i < treeCollCount;
 i++){
        const Prop* p = &treeColliders[i];
        if(x > p->x - p->w*0.5f - m && x < p->x + p->w*0.5f + m &&
           y > p->y - m && y < p->y + p->h + m &&
           z > p->z - p->d*0.5f - m && z < p->z + p->d*0.5f + m) return true;
    }
    if(currentMap == ELEV_MAP){
        Prop cab[6];
        int cc = elevatorCabinColliders(cab);
        for(i = 0;
 i < cc;
 i++){
            const Prop* p = &cab[i];
            if(x > p->x - p->w*0.5f - m && x < p->x + p->w*0.5f + m &&
               y > p->y - m && y < p->y + p->h + m &&
               z > p->z - p->d*0.5f - m && z < p->z + p->d*0.5f + m) return true;
        }
    }
    return false;
}
// third-person render camera: orbit target = the player's eye+0.1, camera sits
// back along the look direction; pulled in on solid boxes / floor / roof.
static void updateThirdPersonView(Vec3* out)
{
    float cY = gRYaw, sY = gSYaw, cP = gRPitch, sP = gSPitch;
    float fx = sY*cP, fy = sP, fz = cY*cP;
    float tx = cam.pos.x, ty = cam.pos.y + 0.10f, tz = cam.pos.z;
    float floorY = mapFloorY();
    float ceilY = (currentMap == ELEV_MAP) ? elevatorCeilY() : 1000.0f;
    float roomFront = ELEV_ROOM_FZ - ELEV_ROOM_T * 0.5f - 0.06f;
    int roomCam = (currentMap == ELEV_MAP && elevRoomIndex() >= 0 &&
                   cam.pos.z <= roomFront) ? 1 : 0;
    // March OUTWARD from the player's head and stop at the first solid box.
    // (Sampling from the far end could start beyond a thin wall - the old code
    // accepted a point outside the room and hid the avatar behind the wall /
    // furniture; the camera now always stays on the player's side of a wall.)
    float bestDist = 0.0f;
    float bx = tx, by = ty, bz = tz;
    float dist;
    for(dist = 0.30f; dist <= 3.2f + 0.001f; dist += 0.10f){
        float x = tx - fx*dist, y = ty - fy*dist, z = tz - fz*dist;
        if(y < floorY + 0.20f) y = floorY + 0.20f;
        if(y > ceilY - 0.15f) y = ceilY - 0.15f;
        // an event-floor room has a closed gate panel in the doorway when the
        // cabin is away: keep the camera inside the room so it never ends up
        // behind that gate looking at the room through it
        if(roomCam &&
           (x < -3.95f || x > 3.95f || z < ELEV_PLAT_Z0 + 0.05f ||
            z > roomFront)) break;
        if(camPointBlocked(x, y, z, 0.05f)) break;
        bestDist = dist; bx = x; by = y; bz = z;
    }
    if(bestDist < 0.30f){
        // cornered against a wall: stay right behind the head (the avatar is
        // still drawn there instead of vanishing)
        float y = ty;
        if(y < floorY + 0.20f) y = floorY + 0.20f;
        if(y > ceilY - 0.15f) y = ceilY - 0.15f;
        bx = tx - fx*0.30f; by = y; bz = tz - fz*0.30f;
        bestDist = 0.30f;
    }
    out->x = bx;
 out->y = by;
 out->z = bz;
    camViewDist = bestDist;
}
// eye height above the map's floor
static float mapEyeY(void)
{
    return mapFloorY() + 1.3f;
}
// player is a vertical capsule ~0.35m radius; walk into colliders is pushed out.
// colliders.h holds the solid geometry (walls, furniture, columns).
static void collidePlayer(void)
{
    // capsule radius: must keep the eye farther from walls than the 0.2 m
    // near-plane in project(), otherwise a wall you lean against disappears
    float R = 0.45f;
    // backrooms: maze walls from the model (backrooms_colliders.h). The
    // capsule is a bit thinner here so the ~0.9 m doorways stay passable.
    if(currentMap == BR_MAP){
        R = 0.35f;
        int bi;
        for(bi = 0;
 bi < BR_COLLIDER_COUNT;
 bi++){
            const ColBox* b = &BR_COLLIDERS[bi];
            float p0y = cam.pos.y - 1.3f + 0.05f;
            float p1y = cam.pos.y + 0.6f;
            if(b->maxY < p0y || b->minY > p1y - 0.15f) continue;
            float cx = fminf(fmaxf(cam.pos.x, b->minX), b->maxX);
            float cz = fminf(fmaxf(cam.pos.z, b->minZ), b->maxZ);
            float dx = cam.pos.x - cx, dz = cam.pos.z - cz;
            float d2 = dx*dx + dz*dz;
            if(d2 >= R*R) continue;
            float d = sqrtf(d2);
            if(d > 1e-4f){
    
            cam.pos.x = cx + dx * (R/d);
    
            cam.pos.z = cz + dz * (R/d);
            }
 else {
                float px = fminf(cam.pos.x - b->minX, b->maxX - cam.pos.x);
                float pz = fminf(cam.pos.z - b->minZ, b->maxZ - cam.pos.z);
                if(px < pz){
                    if(cam.pos.x - b->minX < b->maxX - cam.pos.x) cam.pos.x = b->minX - R;
                    else cam.pos.x = b->maxX + R;
                }
 else {
                    if(cam.pos.z - b->minZ < b->maxZ - cam.pos.z) cam.pos.z = b->minZ - R;
                    else cam.pos.z = b->maxZ + R;
                }
            }
        }
        return;
   // backrooms has its own colliders only
    }
    // paintball arena: cover walls + perimeter as hard colliders (Prop list)
    if(currentMap == PB_MAP){
        static const Prop PB_COVERS[] = {
            // x, z, w, d, h, y, col, solid
            // perimeter walls (match addSolidProp in addPaintballArena)
            {
 0.0f, -30.4f, 60.4f, 0.8f, 2.2f, 0.0f, 0x8A8A8AFF, true }
,
            {
 0.0f,  30.4f, 60.4f, 0.8f, 2.2f, 0.0f, 0x8A8A8AFF, true }
,
            {
 -30.4f, 0.0f, 0.8f, 60.4f, 2.2f, 0.0f, 0x8A8A8AFF, true }
,
            {
  30.4f, 0.0f, 0.8f, 60.4f, 2.2f, 0.0f, 0x8A8A8AFF, true }
,
            // cover walls
            {
 -8.0f, -6.0f, 6.0f, 0.6f, 1.6f, 0.0f, 0x6B4A2BFF, true }
,
            {
  8.0f, -6.0f, 6.0f, 0.6f, 1.6f, 0.0f, 0x6B4A2BFF, true }
,
            {
  0.0f,  2.0f, 0.6f, 8.0f, 1.6f, 0.0f, 0x6B4A2BFF, true }
,
            {
 -10.0f, 8.0f, 5.0f, 0.6f, 1.6f, 0.0f, 0x6B4A2BFF, true }
,
            {
  10.0f, 8.0f, 5.0f, 0.6f, 1.6f, 0.0f, 0x6B4A2BFF, true }
,
        }
;
        int ci;
        for(ci = 0;
 ci < (int)(sizeof(PB_COVERS)/sizeof(PB_COVERS[0]));
 ci++){
            const Prop* p = &PB_COVERS[ci];
            float minX = p->x - p->w*0.5f, maxX = p->x + p->w*0.5f;
            float minZ = p->z - p->d*0.5f, maxZ = p->z + p->d*0.5f;
            float cx = fminf(fmaxf(cam.pos.x, minX), maxX);
            float cz = fminf(fmaxf(cam.pos.z, minZ), maxZ);
            float dx = cam.pos.x - cx, dz = cam.pos.z - cz;
            float d2 = dx*dx + dz*dz;
            if(d2 >= R*R) continue;
            float d = sqrtf(d2);
            if(d > 1e-4f){
                cam.pos.x = cx + dx * (R/d);
                cam.pos.z = cz + dz * (R/d);
            }
 else {
                // centre inside the prop: push along the shallowest axis
                float px = fminf(cam.pos.x - minX, maxX - cam.pos.x);
                float pz = fminf(cam.pos.z - minZ, maxZ - cam.pos.z);
                if(px < pz){
                    if(cam.pos.x - minX < maxX - cam.pos.x)
                        cam.pos.x = minX - R;
                    else
                        cam.pos.x = maxX + R;
                }
 else {
                    if(cam.pos.z - minZ < maxZ - cam.pos.z)
                        cam.pos.z = minZ - R;
                    else
                        cam.pos.z = maxZ + R;
                }
            }
        }
        return;
   // arena has its own colliders only
    }
    // dodgeball gym: keep the player on the court (outside the stands)
    if(currentMap == DB_MAP){
        // court bounds (match addDodgeballGym: floor w=40, d=24)
        const float wx = 20.0f, wz = 12.0f;
        if(cam.pos.x < -wx + R) cam.pos.x = -wx + R;
        if(cam.pos.x >  wx - R) cam.pos.x =  wx - R;
        if(cam.pos.z < -wz + R) cam.pos.z = -wz + R;
        if(cam.pos.z >  wz - R) cam.pos.z =  wz - R;
        // stands are raised boxes (the player cannot step up onto them)
        static const Prop DB_STANDS[] = {
            // x, z, w, d, h, y, col, solid
            {
 -14.0f, -18.0f, 6.0f, 2.4f, 1.4f, 0.0f, 0x6B6B72FF, true }
,
            {
 -14.0f, -14.0f, 6.0f, 2.4f, 2.6f, 0.0f, 0x8A8A92FF, true }
,
            {
  14.0f, -18.0f, 6.0f, 2.4f, 1.4f, 0.0f, 0x6B6B72FF, true }
,
            {
  14.0f, -14.0f, 6.0f, 2.4f, 2.6f, 0.0f, 0x8A8A92FF, true }
,
        }
;
        int di;
        for(di = 0;
 di < 4;
 di++){
            const Prop* p = &DB_STANDS[di];
            float minX = p->x - p->w*0.5f, maxX = p->x + p->w*0.5f;
            float minZ = p->z - p->d*0.5f, maxZ = p->z + p->d*0.5f;
            float p0y = cam.pos.y - 1.3f + 0.05f, p1y = cam.pos.y + 0.6f;
            float topY = p->y + p->h;
            if(topY < p0y || p->y > p1y - 0.15f) continue;
 // block below/above the capsule
            float cx = fminf(fmaxf(cam.pos.x, minX), maxX);
            float cz = fminf(fmaxf(cam.pos.z, minZ), maxZ);
            float dx = cam.pos.x - cx, dz = cam.pos.z - cz;
            float d2 = dx*dx + dz*dz;
            if(d2 >= R*R) continue;
            float d = sqrtf(d2);
            if(d > 1e-4f){
                cam.pos.x = cx + dx * (R/d);
                cam.pos.z = cz + dz * (R/d);
            }
 else {
                float px = fminf(cam.pos.x - minX, maxX - cam.pos.x);
                float pz = fminf(cam.pos.z - minZ, maxZ - cam.pos.z);
                if(px < pz){
                    if(cam.pos.x - minX < maxX - cam.pos.x)
                        cam.pos.x = minX - R;
                    else
                        cam.pos.x = maxX + R;
                }
 else {
                    if(cam.pos.z - minZ < maxZ - cam.pos.z)
                        cam.pos.z = minZ - R;
                    else
                        cam.pos.z = maxZ + R;
                }
            }
        }
        return;
   // gym has its own colliders only
    }
    // rec royale: the field has its own solid props only (no CENTER_COLLIDERS)
    if(currentMap == ROY_MAP){
        int ri;
        for(ri = 0; ri < royPropCount; ri++){
            const Prop* p = &royProps[ri];
            if(!p->solid) continue;
            float p0y = cam.pos.y - 1.3f + 0.05f;
            float p1y = cam.pos.y + 0.6f;
            if(p->y + p->h < p0y || p->y > p1y - 0.15f) continue;
            float minX = p->x - p->w*0.5f, maxX = p->x + p->w*0.5f;
            float minZ = p->z - p->d*0.5f, maxZ = p->z + p->d*0.5f;
            float cx = fminf(fmaxf(cam.pos.x, minX), maxX);
            float cz = fminf(fmaxf(cam.pos.z, minZ), maxZ);
            float dx = cam.pos.x - cx, dz = cam.pos.z - cz;
            float d2 = dx*dx + dz*dz;
            if(d2 >= R*R) continue;
            float d = sqrtf(d2);
            if(d > 1e-4f){ cam.pos.x = cx + dx * (R/d); cam.pos.z = cz + dz * (R/d); }
            else {
                float px = fminf(cam.pos.x - minX, maxX - cam.pos.x);
                float pz = fminf(cam.pos.z - minZ, maxZ - cam.pos.z);
                if(px < pz) cam.pos.x = (cam.pos.x - minX < maxX - cam.pos.x) ? minX - R : maxX + R;
                else        cam.pos.z = (cam.pos.z - minZ < maxZ - cam.pos.z) ? minZ - R : maxZ + R;
            }
        }
        return;
    }
    const ColBox* list = currentMap == 0 ? ROOM_COLLIDERS : CENTER_COLLIDERS;
    int n = currentMap == 0 ? (int)(sizeof(ROOM_COLLIDERS)/sizeof(ROOM_COLLIDERS[0])) : CENTER_COLLIDER_COUNT;
    int i;
    for(i = 0;
 i < n;
 i++){
        const ColBox* b = &list[i];
        // player's eye (cam.pos) is ~1.3 above feet; test the capsule against the box
        float p0y = cam.pos.y - 1.3f + 0.05f;
   // capsule bottom
        float p1y = cam.pos.y + 0.6f;
           // capsule top (chest)
        if(b->maxY < p0y || b->minY > p1y - 0.15f)
            continue;
        // closest point on the box to the player's XZ
        float cx = fminf(fmaxf(cam.pos.x, b->minX), b->maxX);
        float cz = fminf(fmaxf(cam.pos.z, b->minZ), b->maxZ);
        float dx = cam.pos.x - cx, dz = cam.pos.z - cz;
        float d2 = dx*dx + dz*dz;
        if(d2 >= R*R)
            continue;
        // resolve: push out along the shortest axis (also handle standing
        // exactly on the box edge, where the closest point equals cam.pos)
        float d = sqrtf(d2);
        if(d > 1e-4f){
            cam.pos.x = cx + dx * (R/d);
            cam.pos.z = cz + dz * (R/d);
        }
 else {
            // centre inside the box: push along the shallowest penetration
            float px = fminf(cam.pos.x - b->minX, b->maxX - cam.pos.x);
            float pz = fminf(cam.pos.z - b->minZ, b->maxZ - cam.pos.z);
            if(px < pz){
                if(cam.pos.x - b->minX < b->maxX - cam.pos.x)
                    cam.pos.x = b->minX - R;
                else
                    cam.pos.x = b->maxX + R;
            }
 else {
                if(cam.pos.z - b->minZ < b->maxZ - cam.pos.z)
                    cam.pos.z = b->minZ - R;
                else
                    cam.pos.z = b->maxZ + R;
            }
        }
    }
    // procedural places: solid props block the player
    if(currentMap >= 1){
        int np = 0;
        const Prop* props = placeProps(currentMap, &np);
        // handle table props first, then the generated tree trunks
        for(i = 0;
 i < np;
 i++){
            const Prop* p = &props[i];
            if(!p->solid) continue;
            float p0y = cam.pos.y - 1.3f + 0.05f;
            float p1y = cam.pos.y + 0.6f;
            if(p->y + p->h < p0y || p->y > p1y - 0.15f)
                continue;
            float minX = p->x - p->w*0.5f, maxX = p->x + p->w*0.5f;
            float minZ = p->z - p->d*0.5f, maxZ = p->z + p->d*0.5f;
            float cx = fminf(fmaxf(cam.pos.x, minX), maxX);
            float cz = fminf(fmaxf(cam.pos.z, minZ), maxZ);
            float dx = cam.pos.x - cx, dz = cam.pos.z - cz;
            float d2 = dx*dx + dz*dz;
            if(d2 >= R*R)
                continue;
            float d = sqrtf(d2);
            if(d > 1e-4f){
                cam.pos.x = cx + dx * (R/d);
                cam.pos.z = cz + dz * (R/d);
            }
 else {
                float px = fminf(cam.pos.x - minX, maxX - cam.pos.x);
                float pz = fminf(cam.pos.z - minZ, maxZ - cam.pos.z);
                if(px < pz){
                    if(cam.pos.x - minX < maxX - cam.pos.x)
                        cam.pos.x = minX - R;
                    else
                        cam.pos.x = maxX + R;
                }
 else {
                    if(cam.pos.z - minZ < maxZ - cam.pos.z)
                        cam.pos.z = minZ - R;
                    else
                        cam.pos.z = maxZ + R;
                }
            }
        }
        for(i = 0;
 i < treeCollCount;
 i++){
            const Prop* p = &treeColliders[i];
            if(p->y + p->h < cam.pos.y - 1.3f + 0.05f || p->y > cam.pos.y + 0.6f - 0.15f)
                continue;
            float minX = p->x - p->w*0.5f, maxX = p->x + p->w*0.5f;
            float minZ = p->z - p->d*0.5f, maxZ = p->z + p->d*0.5f;
            float cx = fminf(fmaxf(cam.pos.x, minX), maxX);
            float cz = fminf(fmaxf(cam.pos.z, minZ), maxZ);
            float dx = cam.pos.x - cx, dz = cam.pos.z - cz;
            float d2 = dx*dx + dz*dz;
            if(d2 >= R*R)
                continue;
            float d = sqrtf(d2);
            if(d > 1e-4f){
                cam.pos.x = cx + dx * (R/d);
                cam.pos.z = cz + dz * (R/d);
            }
 else {
                float px = fminf(cam.pos.x - minX, maxX - cam.pos.x);
                float pz = fminf(cam.pos.z - minZ, maxZ - cam.pos.z);
                if(px < pz){
                    if(cam.pos.x - minX < maxX - cam.pos.x)
                        cam.pos.x = minX - R;
                    else
                        cam.pos.x = maxX + R;
                }
 else {
                    if(cam.pos.z - minZ < maxZ - cam.pos.z)
                        cam.pos.z = minZ - R;
                    else
                        cam.pos.z = maxZ + R;
                }
            }
        }
    }
    // CRAZY ELEVATOR: the closed cabin rides with the rider - its walls and
    // the door panel are solid boxes at elevatorTopY(). The floor doorways
    // face the shaft and stay shut unless the cabin is parked at that floor.
    if(currentMap == ELEV_MAP){
        Prop cabCol[6];
        int cc = elevatorCabinColliders(cabCol), ci;
        for(ci = 0;
 ci < cc;
 ci++) pushOutBox(&cabCol[ci], R);
        float ctop = elevatorTopY();
        float feet = cam.pos.y - 1.3f;
        int fi;
        for(fi = 0;
 fi < ELEV_FLOORS;
 fi++){
            float fy = ELEV_FLOOR_Y[fi];
            if(fabsf(feet - fy) > 0.6f) continue;
            if(elevatorDocked() && fabsf(ctop - fy) < 0.08f) continue;
 // cabin is here: doorway open
            if(cam.pos.z >= ELEV_ROOM_FZ + 0.10f) continue;
 // only players on the room side
            if(cam.pos.x > -ELEV_DOOR_HALF && cam.pos.x < ELEV_DOOR_HALF &&
               cam.pos.z > ELEV_ROOM_FZ - 0.10f - R)
                cam.pos.z = ELEV_ROOM_FZ - 0.10f - R;
        }
    }
}
static void updatePlayer(float dt)
{
    u32 held = hidKeysHeld();
    circlePosition pad;
    hidCircleRead(&pad);
    // CRAZY ELEVATOR ride clock: always ticking, so the cabin leaves a floor
    // on its own schedule even while the player is inside that floor's room
    if(currentMap == ELEV_MAP){
        elevT += dt;
        if(elevT >= elevCycleT()) elevT -= elevCycleT();
    }
    // while the customize menu is open the player is frozen in front of the
    // mirror; the bottom-screen menu is fully tap-driven: tabs, slot names
    // (HAT / SCARF names also cycle the style), colour swatches and DONE.
    if(customizeOpen){
        if(hidKeysDown() & KEY_TOUCH){
            touchPosition touch;
            hidTouchRead(&touch);
            float ty = touch.py, tx = touch.px;
            // tab strip under the title: CLOTHES / ACCESSORIES
            if(ty >= CUST_TAB_Y && ty < CUST_TAB_Y + CUST_TAB_H){
                if(tx >= 30.0f && tx < 157.0f){ custTab = 0; custSel = 0; }
                else if(tx >= 163.0f && tx < 290.0f){ custTab = 1; custSel = CUST_ROWS; }
                return;
            }
            // big DONE button under the rows closes the menu
            if(tx >= 60.0f && tx <= 260.0f && ty >= 178.0f && ty <= 214.0f){
                customizeOpen = false;
                return;
            }
            // slot rows: 3 rows of 24 px starting at CUST_ROW_Y
            if(ty >= CUST_ROW_Y && ty < CUST_ROW_Y + CUST_ROWS * CUST_ROW_H){
                int row = (int)((ty - CUST_ROW_Y) / CUST_ROW_H);
                if(row < 0) row = 0;
                if(row >= CUST_ROWS) row = CUST_ROWS - 1;
                int slot = custSlotOf(row);
                custSel = slot;
                // the name on the left: HAT / SCARF cycle their style, other
                // slots just become the selected row
                if(tx < 202.0f){
                    if(slot == 3){
                        int nt = (hatStyle + 1) % 3;
                        if(nt == 2 && !shopOwned[SHOP_GOLD_PEN]) nt = 0;
                        hatStyle = nt;
                        saveCustom();
                    }
                    else if(slot == 4){
                        scarfStyle = (scarfStyle + 1) % 3;
                        saveCustom();
                    }
                    return;
                }
                // 16 colour swatches in 2 rows of 8 (x 204..316)
                if(tx >= 204.0f && tx < 204.0f + 8.0f * 14.0f){
                    float syy = CUST_ROW_Y + row * CUST_ROW_H + 1.0f;
                    int crow = (ty >= syy + 11.0f) ? 1 : 0;
                    int col = (int)((tx - 204.0f) / 14.0f);
                    if(col < 0) col = 0;
                    if(col >= 8) col = 7;
                    int colIdx = crow * 8 + col;
                    if(slot == 3 && hatStyle == 2) return;  // golden cap keeps its gold colour
                    custIdx[slot] = colIdx;
                    saveCustom();
                }
                return;
            }
        }
        return;
    }
    float dx = pad.dx / 156.0f, dy = pad.dy / 156.0f;
    if(dx > 1.0f) dx = 1.0f;
    if(dx < -1.0f) dx = -1.0f;
    if(dy > 1.0f) dy = 1.0f;
    if(dy < -1.0f) dy = -1.0f;
    if(fabsf(dx) < 0.15f) dx = 0.0f;
    if(fabsf(dy) < 0.15f) dy = 0.0f;
    // camera follows the PHYSICAL position of the ABXY buttons on 3DS.
    // pitch+ raises the view (view dir Y = sin(pitch) > 0 when pitching up),
    // so X (top) must increase pitch and B (bottom) must decrease it.
    // Y (left) -> look left, A (right) -> look right.
    if(held & KEY_X) cam.pitch  = fminf(cam.pitch + 2.5f * dt,  1.4f);
    if(held & KEY_B) cam.pitch  = fmaxf(cam.pitch - 2.5f * dt, -1.4f);
    if(held & KEY_Y) cam.yaw   -= 2.5f * dt;
    if(held & KEY_A) cam.yaw   += 2.5f * dt;
    // walking only when hands are not moving (L/R not held)    
if(!(held & (KEY_L | KEY_R))){
        float cY = gRYaw, sY = gSYaw;
        float speed = ((currentMap == ELEV_MAP && shopOwned[SHOP_SPEED_SHOES]) ? 7.0f : 5.0f) * dt;
        cam.pos.x += (cY*dx + sY*dy) * speed;
        cam.pos.z += (-sY*dx + cY*dy) * speed;
    }
    if(currentMap == 0){
        // Rec Center is gone: the dorm has no door anywhere.
        // clamping inside the real room bounds (DormRoom v1: x[-5.1..4.9], z[-3.4..2.8])
        if(cam.pos.x < -4.9f) cam.pos.x = -4.9f;
        if(cam.pos.x >  4.7f) cam.pos.x =  4.7f;
        if(cam.pos.z < -3.2f) cam.pos.z = -3.2f;
        if(cam.pos.z >  2.6f) cam.pos.z =  2.6f;
    }
 else {
        // procedural places: walk off the ground edge to return to the dorm
        if(currentMap != ROY_MAP && currentMap != PB_MAP && currentMap != DB_MAP &&
           (cam.pos.x < -36.0f || cam.pos.x > 36.0f ||
           cam.pos.z < -36.0f || cam.pos.z > 36.0f)){
            int from = currentMap;
        
    currentMap = 0;
            teleportToPlace(currentMap, from);
            botMsg[0] = 0;
        }
    }
    // solid geometry: push the player out of walls/furniture/columns
    collidePlayer();
    // crazy elevator lobby: walking into the lift doorway summons the lift -    
// the cabin jumps to floor 1 (fresh stop) and the player appears    
// inside it, just like the Bellhop promised    
if(currentMap == ELEV_MAP){
        if(cam.pos.z > 7.6f && cam.pos.z < 9.3f &&           cam.pos.x > -1.05f && cam.pos.x < 1.05f &&
           cam.pos.z < elevLastZ){
            elevT = 0.0f;
            cam.pos.x = ELEV_X;
 cam.pos.z = ELEV_Z;
            cam.pos.y = elevatorTopY() + 1.3f;
    
        cam.vy = 0.0f;
 cam.grounded = true;
            setBotMsg("Crazy Elevator! %d floors - step out on any of them (Lift panel: pick a floor).", ELEV_FLOORS);
        }
        elevLastZ = cam.pos.z;
    }
    {
        touchPosition touch;
        hidTouchRead(&touch);
        if(hidKeysDown() & KEY_TOUCH){
            if(watchOpen || shopOpen || elevPanelOpen) return;
 // menu on the bottom screen handles its own taps
            // CUSTOMIZE button: appears near the dorm mirror; takes priority
            // over GAMES/PEN so a tap near the mirror toggles the menu
        
    if(isNearMirror()){
                float cdx = touch.px - 54.0f, cdy = touch.py - 160.0f;
                if(cdx*cdx + cdy*cdy < 36.0f*36.0f){
                    customizeOpen = !customizeOpen;
                    if(!customizeOpen){
 penHeld = false;
 stroke.count = 0;
 }
                    else {
                        // step in front of the mirror: the camera jumps to the
                        // view spot and faces the mirror twin so changing a
                        // colour instantly recolours the body we look at.
                        // yaw=0 points +Z (towards the mirror/twin wall).
                        // The blue mirror panel spans x[-0.26..1.97]; aim its
                        // centre (x=0.85) so the twin lines up in the frame.
                        cam.pos.x = 0.85f;
 cam.pos.z = 1.5f;
                        cam.yaw = 0.0f;
 cam.pitch = 0.0f;
                    
    cam.pos.y = mapEyeY();
 cam.vy = 0.0f;
 cam.grounded = true;
                    }
                    return;
                }
            }
            // VIEW button: toggle first-person / third-person camera (all maps).
            // Rect test matching the 66x34 card so it never steals taps from
            // the SHOP button right below it (their 36px circles would overlap);
            // checked before SHOP/GAMES so their circles don't steal its taps.
            if(fabsf(touch.px - 127.0f) < 34.0f && fabsf(touch.py - 160.0f) < 18.0f){
                thirdPerson = !thirdPerson;
                return;
            }
            // GAMES button: raises the watch menu (bottom screen, left); not in paintball
            if(!pbActive && !dbActive && !royActive && currentMap != CRE_MAP && currentMap != BR_MAP){
                float gdx = touch.px - 54.0f, gdy = touch.py - 196.0f;
                if(gdx*gdx + gdy*gdy < 36.0f*36.0f){
                    watchOpen = !watchOpen;
                
    if(watchOpen){
 watchPage = 1;
 shopOpen = false;
 }
   // always start from the main grid
                    watchSel = 0;
                    return;
                }
            }
            // SHOP button: appears at the Lift Shop counter in the lobby
        
    if(nearLiftShop()){
                float sdx = touch.px - 127.0f, sdy = touch.py - 196.0f;
                if(sdx*sdx + sdy*sdy < 36.0f*36.0f){
                    shopOpen = !shopOpen;
                
    if(shopOpen){
 shopSel = 0;
 watchOpen = false;
 }
                    return;
                }
            }
            // LIFT button: floor picker for CRAZY ELEVATOR (anywhere on that map)
            if(currentMap == ELEV_MAP){
                float ldx = touch.px - 273.0f, ldy = touch.py - 160.0f;
                if(ldx*ldx + ldy*ldy < 36.0f*36.0f){
                    elevPanelOpen = !elevPanelOpen;
                    if(elevPanelOpen){
                        elevPanelCursor = elevRoomIndex();
                        if(elevPanelCursor < 0){
                            int pk = elevatorParkAt(elevT);
                            elevPanelCursor = (pk >= 0) ? pk : 0;
                        }
    
                    watchOpen = false;
 shopOpen = false;
                    }
                    return;
                }
            }
            // PEN button: toggle the Maker Pen (bottom screen, center-right)
            float tdx = touch.px - 200.0f, tdy = touch.py - 196.0f;
            if(!royActive && tdx*tdx + tdy*tdy < 36.0f*36.0f){
                penHeld = !penHeld;
                if(!penHeld) stroke.count = 0;
 // put the pen away: clear the line
                return;
            }
        }
        // jump: touch the JUMP button (SPRING SHOES from the Lift Shop make
        // the jump ~2.8 m high - the same launch the trampoline floors give)
        if((hidKeysDown() & KEY_TOUCH) && cam.grounded){
            float jdx = touch.px - 273.0f, jdy = touch.py - 196.0f;
            if(jdx*jdx + jdy*jdy < 36.0f*36.0f){
                cam.vy = (currentMap == ELEV_MAP && shopOwned[SHOP_SPRING_SHOES]) ? 10.0f : 7.0f;
    
            cam.grounded = false;
            }
        }
    }
    // paintball: fire visible blue bullets with R    
if(pbActive){
        pbFireCd -= dt;
        if(pbFireCd < 0.0f) pbFireCd = 0.0f;
        if((held & KEY_R) && pbFireCd <= 0.0f){
            pbFireCd = 0.35f;
   // ~3 shots/sec            
// bullet starts at the gun muzzle and flies along the view
            float cY = gRYaw, sY = gSYaw;
    
        float cP = gRPitch, sP = gSPitch;
            Vec3 F = {
 sY*cP, sP, cY*cP }
;
            if(pbBulletCount < PB_MAX_BULLETS){
                PBBullet* bl = &pbBullets[pbBulletCount];
                bl->pos = handR.world;
                bl->dir = F;
                bl->life = 2.5f;
       // despawn after ~30 m                
bl->isPlayer = true;
   // blue                
pbBulletCount++;
            }
        }
        // red team bullets: move, then check a hit on the player        
if(pbBulletCount > 0){
            pbHitFlash -= dt;
            if(pbHitFlash < 0.0f) pbHitFlash = 0.0f;
            int bi = 0;
            while(bi < pbBulletCount){
                PBBullet* bl = &pbBullets[bi];
                bl->life -= dt;
                bl->pos.x += bl->dir.x * 14.0f * dt;
                bl->pos.y += bl->dir.y * 14.0f * dt;
                bl->pos.z += bl->dir.z * 14.0f * dt;
                bool dead = bl->life <= 0.0f;
                if(bl->pos.y <= mapFloorY() + 0.02f){
 dead = true;
 }
                // player bullet: hit a red bot (same hitbox as the player's ray)
                if(!dead && bl->isPlayer){
                    int bi2;
                    for(bi2 = 0;
 bi2 < MAX_BOTS;
 bi2++){
                        Bot* b = &bots[bi2];
                        if(b->map != currentMap) continue;
                        if(fabsf(bl->pos.x - b->pos.x) < 0.5f &&
                           fabsf(bl->pos.z - b->pos.z) < 0.5f &&
                           bl->pos.y > b->pos.y && bl->pos.y < b->pos.y + 1.7f){
                            dead = true;
                            pbBotHits++;
                            if(pbSplatCount < PB_MAX_SPLATS){
                                Vec3 fpos = {
 bl->pos.x, 0.22f, bl->pos.z }
;
 // on the grass (floor top is y=0.2)
                                pbSplats[pbSplatCount] = fpos;
                                pbSplatsCol[pbSplatCount] = 0x2E7DE8FF;
 // blue team paint
                                pbSplatCount++;
                            }
                            // respawn the bot at its spawn point (brief pause)
                            b->pos = b->spawn;
                            b->pause = 1.0f;
                            b->fireCd = 1.5f;
                            break;
                        }
                    }
                }
                // red bullet: hit the player capsule (eye ~1.3 above feet, r 0.45)                
if(!dead && !bl->isPlayer){
                    float hx = cam.pos.x - bl->pos.x;
                    float hy = cam.pos.y - 1.3f + 0.65f - bl->pos.y;
                    float hz = cam.pos.z - bl->pos.z;
                    if(hx*hx + hy*hy + hz*hz < 0.45f*0.45f){
                        dead = true;
                        pbHitFlash = 0.4f;
                        pbPlayerHits++;
                        if(pbSplatCount < PB_MAX_SPLATS){
                            Vec3 fpos = {
 cam.pos.x, 0.22f, cam.pos.z }
;
 // on the grass (floor top is y=0.2)                            
pbSplats[pbSplatCount] = fpos;
                            pbSplatsCol[pbSplatCount] = 0xF24A4AFF;
 // red team paint                            
pbSplatCount++;
                        }
                        // respawn the player at the arena start (green point)
                    
    cam.pos.x = 0.0f;
 cam.pos.z = -14.0f;
                        cam.yaw = 0.0f;
 cam.pitch = 0.0f;
                        cam.pos.y = mapEyeY();
 cam.vy = 0.0f;
 cam.grounded = true;
                    }
                }
                // a bullet that reached the floor leaves a paint splat
                if(dead && !bl->isPlayer){
                    // (red bullets already score; player floor hits leave blue)
                }
                // player bullet hitting the ground: blue paint splat
                if(dead && bl->isPlayer && bl->pos.y <= mapFloorY() + 0.05f){
                    if(pbSplatCount < PB_MAX_SPLATS){
                        Vec3 fpos = {
 bl->pos.x, 0.22f, bl->pos.z }
;
 // on the grass (floor top is y=0.2)                        
pbSplats[pbSplatCount] = fpos;
                        pbSplatsCol[pbSplatCount] = 0x2E7DE8FF;
 // blue paint                        
pbSplatCount++;
                    }
                }
                if(dead){
                    pbBullets[bi] = pbBullets[pbBulletCount-1];
                    pbBulletCount--;
                }
 else {
                    bi++;
                }
            }
        }
    }
    // dodgeball: player throws red balls with R, enemy bots throw blue ones.    
if(dbActive){
        dbThrowCd -= dt;
        if(dbThrowCd < 0.0f) dbThrowCd = 0.0f;
        // player throw from the hand, along the view        
if((held & KEY_R) && dbThrowCd <= 0.0f){
            dbThrowCd = 0.5f;
            float cY = gRYaw, sY = gSYaw;
            float cP = gRPitch, sP = gSPitch;
            Vec3 F = {
 sY*cP, sP, cY*cP }
;
            if(dbBallCount < DB_MAX_BALLS){
                DBBall* bl = &dbBalls[dbBallCount];
                bl->pos = handR.world;
                bl->dir = F;
                bl->life = 2.5f;
                bl->isPlayer = true;
   // red
                dbBallCount++;
            }
        }
        // enemy bots on this map throw blue balls at the player
        {
            int bi;
            for(bi = 0;
 bi < MAX_BOTS;
 bi++){
                Bot* b = &bots[bi];
                if(b->map != currentMap) continue;
                if(b->fireCd > 0.0f) b->fireCd -= dt;
                float bx = cam.pos.x - b->pos.x;
                float bz = cam.pos.z - b->pos.z;
                float bd = sqrtf(bx*bx + bz*bz);
                if(b->fireCd <= 0.0f && bd < 24.0f){
                    b->fireCd = 1.5f + (float)(bi * 0.2f);
                    Vec3 mv = {
 b->pos.x, b->pos.y + 0.9f, b->pos.z }
;
                    Vec3 d2 = {
 cam.pos.x - mv.x, (cam.pos.y - 0.8f) - mv.y, cam.pos.z - mv.z }
;
                    float dl = sqrtf(d2.x*d2.x + d2.y*d2.y + d2.z*d2.z);
                    if(dl > 0.01f){
                        d2.x /= dl;
 d2.y /= dl;
 d2.z /= dl;
                        if(dbBallCount < DB_MAX_BALLS){
                            DBBall* nb = &dbBalls[dbBallCount];
                            nb->pos = mv;
                            nb->dir = d2;
                            nb->life = dl / 13.0f + 0.2f;
                            nb->isPlayer = false;
   // blue
                            dbBallCount++;
                        }
                    }
                }
            }
        }
        // move balls, score hits, despawn
        if(dbBallCount > 0){
            dbHitFlash -= dt;
            if(dbHitFlash < 0.0f) dbHitFlash = 0.0f;
            int k = 0;
            while(k < dbBallCount){
                DBBall* bl = &dbBalls[k];
                bl->life -= dt;
                bl->pos.x += bl->dir.x * 14.0f * dt;
                bl->pos.y += bl->dir.y * 14.0f * dt;
                bl->pos.z += bl->dir.z * 14.0f * dt;
                bool dead = bl->life <= 0.0f;
                if(bl->pos.y <= mapFloorY() + 0.02f) dead = true;
                // player ball: hits an enemy bot (same box as the player ray)
                if(!dead && bl->isPlayer){
                    int k2;
                    for(k2 = 0;
 k2 < MAX_BOTS;
 k2++){
                        Bot* b = &bots[k2];
                        if(b->map != currentMap) continue;
                        if(fabsf(bl->pos.x - b->pos.x) < 0.5f &&
                           fabsf(bl->pos.z - b->pos.z) < 0.5f &&
                           bl->pos.y > b->pos.y && bl->pos.y < b->pos.y + 1.7f){
                            dead = true;
                            dbPlayerScore++;
                            // respawn the bot on the far half of the court
                            b->pos.x = (float)((rand() % 20) - 10) * 0.5f;
                            b->pos.z = 8.0f + (float)(rand() % 20) * 0.5f;
 // 8..18
                            b->fireCd = 1.5f;
                            break;
                        }
                    }
                }
                // enemy ball: hits the player capsule
                if(!dead && !bl->isPlayer){
                    float hx = cam.pos.x - bl->pos.x;
                    float hy = (cam.pos.y - 1.3f + 0.65f) - bl->pos.y;
                    float hz = cam.pos.z - bl->pos.z;
                    if(hx*hx + hy*hy + hz*hz < 0.45f*0.45f){
                        dead = true;
                        dbHitFlash = 0.4f;
                        dbBotScore++;
                        // respawn the player on the near half
                        cam.pos.x = 0.0f;
 cam.pos.z = -10.0f;
                        cam.yaw = 0.0f;
 cam.pitch = 0.0f;
                        cam.pos.y = mapEyeY();
 cam.vy = 0.0f;
 cam.grounded = true;
                    }
                }
                if(dead){
                    dbBalls[k] = dbBalls[dbBallCount-1];
                    dbBallCount--;
                }
 else {
                    k++;
                }
            }
        }
    }
    // pickup/lower animation: penLift eases 0..1 over ~0.5s (visible raise)
    if(penHeld){
        penLift += 2.2f * dt;
        if(penLift > 1.0f) penLift = 1.0f;
    }
 else {
        penLift -= 2.2f * dt;
        if(penLift < 0.0f) penLift = 0.0f;
    }
    // air drawing: while the pen is in hand, raised, AND the right trigger (R)
    // is held, drop ink points from the pen tip as the stick moves the hand.
    // Points closer than 4cm are skipped.
    u32 heldNow = hidKeysHeld();
    if(penHeld && penLift > 0.85f && (heldNow & KEY_R)){
        Vec3 tip;
        float cY = gRYaw, sY = gSYaw;
        float cP = gRPitch, sP = gSPitch;
        Vec3 F = {
 sY*cP, sP, cY*cP }
;
        // pen tip: the white nose sits ~0.10m forward of the hand origin
        tip.x = handR.world.x + F.x*0.10f;
        tip.y = handR.world.y + F.y*0.10f;
        tip.z = handR.world.z + F.z*0.10f;
        if(!stroke.hasLast){
            stroke.pts[0] = tip;
            stroke.count = 1;
            stroke.write = 1;
            stroke.last = tip;
            stroke.hasLast = true;
        }
 else {
            float dx = tip.x - stroke.last.x;
            float dy = tip.y - stroke.last.y;
            float dz = tip.z - stroke.last.z;
            if(dx*dx + dy*dy + dz*dz > 0.04f*0.04f){
                if(stroke.count < MAX_STROKE)
                    stroke.pts[stroke.count++] = tip;
                else
                    stroke.pts[stroke.write] = tip, stroke.write = (stroke.write+1) % MAX_STROKE;
                stroke.last = tip;
            }
        }
    }
 else {
    
    stroke.hasLast = false;
    }
    // simple vertical physics: eye height ~1.3 above the map's floor level
    float floorY = mapFloorY();
    cam.vy -= 18.0f * dt;
    cam.pos.y += cam.vy * dt;
    // ceiling colliders on the CRAZY ELEVATOR map: stop rising when the
    // player's head (eye + 0.6, same capsule top as collidePlayer) hits the
    // ceiling of the event room / doorway / cabin / lobby
    if(currentMap == ELEV_MAP && cam.vy > 0.0f){
        float ceilY = elevatorCeilY();
        if(cam.pos.y + 0.6f > ceilY){
            cam.pos.y = ceilY - 0.6f;
            cam.vy = 0.0f;
        }
    }
    if(cam.pos.y <= floorY + 1.3f){
        cam.pos.y = floorY + 1.3f;
        cam.vy = 0.0f;
        cam.grounded = true;
        if(currentMap == OBBY_MAP && floorY <= 0.0f){
            // fell into the lava: back to the start pad
            cam.pos.x = OBBY_START_X;
 cam.pos.z = OBBY_START_Z;
            cam.pos.y = OBBY_START_Y + 1.3f;
            setBotMsg("Ouch! Fell into the lava - back to the start!");
        }
    }
 else if(cam.grounded && currentMap == ELEV_MAP && cam.pos.y - 1.3f - floorY < 0.60f){
        // riding the cabin: the express drop moves the deck down faster than
        // gravity accelerates the player, so stay glued while the deck is
        // still right under the feet (a jump clears this: grounded is false)
        cam.pos.y = floorY + 1.3f;
        cam.vy = 0.0f;
    }
 else if(cam.vy < 0.0f){
        cam.grounded = false;
   // walked off an edge: no mid-air jump
    }
    // crazy elevator floor events and TOKENS (Lift Shop currency):
    // odd floors = trampoline (each bounce = +1 token),
    // even floors = disco (dancing on the floor = +1 token per second)
    if(currentMap == ELEV_MAP){
        float efeet = cam.pos.y - 1.3f;
        int fi, onDisco = 0;
        for(fi = 0;
 fi < ELEV_FLOORS;
 fi++){
            float fy = ELEV_FLOOR_Y[fi];
            if(efeet < fy - 0.2f || efeet > fy + 0.3f) continue;
            if(cam.grounded && ELEV_EVENT(fi) == 1 &&
               cam.pos.x > -1.2f && cam.pos.x < 1.2f &&
               cam.pos.z > -7.5f && cam.pos.z < -4.5f){
                // trampoline floor: bounce ~2.8 m, stays under the tall room roof
    
            cam.vy = 10.0f;
                cam.grounded = false;
                tokens += 1;
                saveCustom();
            }
 else if(cam.grounded && ELEV_EVENT(fi) == 0 &&
                      cam.pos.x > -ELEV_PLAT_X && cam.pos.x < ELEV_PLAT_X &&
                      cam.pos.z > ELEV_PLAT_Z0 && cam.pos.z < ELEV_PLAT_Z1){
                onDisco = 1;
            }
            break;
        }
        if(onDisco){
            discoT += dt;
            if(discoT >= 1.0f){
 discoT -= 1.0f;
 tokens += 1;
 saveCustom();
 }
        }
 else discoT = 0.0f;
    }
}
static void initWorld(void)
{
    handL.world.x = -0.35f;
 handL.world.y = 1.0f;
  handL.world.z = 1.1f;
    handR.world.x =  0.35f;
 handR.world.y = 1.0f;
  handR.world.z = 1.1f;
    handL.roll = 1.5708f;
   // start idle: sideways, low
    handR.roll = -1.5708f;
    currentMap = 0;
    if(firstRunPending){
        // brand-new account: spawn right at the dorm door (north wall z=2.6)
        // on a clear spot, facing the room; the guide stands in front of us.
        cam.pos.x = 0.0f;
 cam.pos.y = mapEyeY();
 cam.pos.z = 2.2f;
        cam.yaw = 3.14159f;
 cam.pitch = 0.0f;
     // look into the room
    }
 else {
    
    cam.pos.x = 0.0f;
 cam.pos.y = mapEyeY();
 cam.pos.z = 0.0f;
        cam.yaw = 3.14159f;
 cam.pitch = 0.0f;
    }
cam.vy = 0.0f;
 cam.grounded = true;
    // the guide spawns from orange cubes when the tutorial starts; the burst
    // (spawnFxStart in updateGuide) hides it while the cubes assemble.
    spawnFx.t = 0.0f;
    spawnFx.hidePlayer = false;
    spawnFx.hideBot = false;
    initBots();
    botMsg[0] = 0;
    botMsgTimer = 0.0f;
    // guide tutorial state starts fresh on every entry into the game
    guideStep = -1;
    guideTimer = 0.0f;
    guideSpeaking = false;
    gameTime = 0.0f;
    // pen starts put away; default ink; elevator ride clock fresh
    penHeld = false;
    penLift = 0.0f;
    stroke.count = 0;
    stroke.write = 0;
    stroke.hasLast = false;
    penInk = 0;
    discoT = 0.0f;
    elevT = 0.0f;
}
// ---------------- menu (citro2d) ----------------
// avatar skin/shirt/hair colors: persisted so they survive a reboot
static void loadCustom(void){
    FILE* f = fopen(CUSTOM_FILE, "r");
    if(f){
        int v[CUST_SLOTS + 2 + 1 + SHOP_ITEMS];
        int i, n = 0;
        for(i = 0;
 i < CUST_SLOTS + 2 + 1 + SHOP_ITEMS;
 i++){
            if(fscanf(f, "%d", &v[i]) != 1) break;
            n++;
        }
        for(i = 0;
 i < CUST_SLOTS && i < n;
 i++)
            if(v[i] >= 0 && v[i] < CUST_COLORS) custIdx[i] = v[i];
        if(n >= CUST_SLOTS + 1 && v[CUST_SLOTS] >= 0 && v[CUST_SLOTS] <= 2)
            hatStyle = v[CUST_SLOTS];
        if(n >= CUST_SLOTS + 2 && v[CUST_SLOTS+1] >= 0 && v[CUST_SLOTS+1] <= 2)
            scarfStyle = v[CUST_SLOTS+1];
        // Lift Shop: token wallet + bought items (older files simply don't have them)
        if(n >= CUST_SLOTS + 3 && v[CUST_SLOTS+2] >= 0) tokens = v[CUST_SLOTS+2];
        for(i = 0;
 i < SHOP_ITEMS;
 i++){
            int k = CUST_SLOTS + 3 + i;
            if(k < n && v[k] >= 0 && v[k] <= 1) shopOwned[i] = (v[k] != 0);
        }
        // the golden cap is a shop item: without it, fall back to the beanie
        if(hatStyle == 2 && !shopOwned[SHOP_GOLD_PEN]) hatStyle = 1;
        fclose(f);
    }
}
static void saveCustom(void)
{
    FILE* f = fopen(CUSTOM_FILE, "w");
    if(f){
        int i;
        for(i = 0;
 i < CUST_SLOTS;
 i++)
            fprintf(f, i ? " %d" : "%d", custIdx[i]);
        fprintf(f, " %d %d %d", hatStyle, scarfStyle, tokens);
        for(i = 0;
 i < SHOP_ITEMS;
 i++)            fprintf(f, " %d", shopOwned[i] ? 1 : 0);
        fclose(f);
    }
}
static void loadName(void)
{
    FILE* f = fopen(NAME_FILE, "r");
    if(f){
        if(fgets(playerName, NAME_MAX + 1, f)){
            int len = (int)strlen(playerName);
            while(len > 0 && (playerName[len-1]=='\n' || playerName[len-1]=='\r'))
                playerName[--len] = 0;
        }
        fclose(f);
    }
}
static void saveName(void)
{
    FILE* f = fopen(NAME_FILE, "w");
    if(f){
        fputs(playerName, f);
        fclose(f);
    }
}
static void saveAccounts(void)
{
    FILE* f = fopen(ACCOUNTS_FILE, "w");
    if(f){
        int i;
        for(i = 0;
 i < accountCount;
 i++) fprintf(f, "%s\n", accounts[i]);
        fclose(f);
    }
}
static void loadAccounts(void)
{
    accountCount = 0;
    FILE* f = fopen(ACCOUNTS_FILE, "r");
    if(f){
        char line[NAME_MAX + 4];
        while(accountCount < MAX_ACCOUNTS && fgets(line, sizeof(line), f)){
            int len = (int)strlen(line), dup = 0, i;
            while(len > 0 && (line[len-1] == '\n' || line[len-1] == '\r')) line[--len] = 0;
            for(i = 0;
 i < accountCount;
 i++)
                if(strcmp(accounts[i], line) == 0) dup = 1;
            if(line[0] && !dup){
                strncpy(accounts[accountCount], line, NAME_MAX);
                accounts[accountCount][NAME_MAX] = 0;
                accountCount++;
            }
        }
        fclose(f);
    }
    // update from an older build: the single saved name becomes the first account
    if(accountCount == 0 && playerName[0]){
        strncpy(accounts[0], playerName, NAME_MAX);
        accounts[0][NAME_MAX] = 0;
        accountCount = 1;
        saveAccounts();
    }
}
static int accountIndexOf(const char* nm)
{
    int i;
    for(i = 0;
 i < accountCount;
 i++)
        if(strcmp(accounts[i], nm) == 0) return i;
    return -1;
}
// first-run: the FIRST_FILE exists once the account has started the game once.
// Deleting it marks the account as new; we clear it after the dorm guide tour.
static void markFirstRunSeen(void){
    FILE* f = fopen(FIRST_FILE, "w");
    if(f) fclose(f);
    firstRunPending = false;
}
static bool isFirstRun(void){
    FILE* f = fopen(FIRST_FILE, "r");
    if(f){
 fclose(f);
 return false;
 }
    return true;
}
static void sanitizeName(char* s){
    if(!s) return;
    size_t i, w = 0;
    for(i = 0;
 s[i];
 i++){
        char c = s[i];
        if((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||           (c >= '0' && c <= '9') || c == '_' || c == '-' || c == ' '){
            s[w++] = c;
        }
    }
    s[w] = 0;
}
// 3DS keyboard login: enter an account name. Adds it to the account list
// (or selects the existing entry) and returns true when a name was accepted.
static bool registerScreen(void)
{
    char prev[NAME_MAX + 1];
    strncpy(prev, playerName, sizeof(prev) - 1);
    prev[NAME_MAX] = 0;
    memset(playerName, 0, sizeof(playerName));
    SwkbdState swkbd;
    swkbdInit(&swkbd, SWKBD_TYPE_NORMAL, 2, NAME_MAX);
    swkbdSetValidation(&swkbd, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
    swkbdSetButton(&swkbd, SWKBD_BUTTON_LEFT, "Cancel", false);
    swkbdSetButton(&swkbd, SWKBD_BUTTON_RIGHT, "OK", true);
    swkbdSetHintText(&swkbd, "Enter your name");
    char out[NAME_MAX + 1];
    SwkbdButton ret = swkbdInputText(&swkbd, out, sizeof(out));
    if(ret == SWKBD_BUTTON_RIGHT){
        sanitizeName(out);
        if(out[0]){
            int found = -1, i;
            strncpy(playerName, out, NAME_MAX);
            playerName[NAME_MAX] = 0;
            saveName();
            for(i = 0;
 i < accountCount;
 i++)
                if(strcmp(accounts[i], playerName) == 0) found = i;
            if(found < 0 && accountCount < MAX_ACCOUNTS){
                strncpy(accounts[accountCount], playerName, NAME_MAX);
                accounts[accountCount][NAME_MAX] = 0;
                found = accountCount++;
            }
            if(found >= 0) accountSel = found;
            if(found >= 0) saveAccounts();
            // fresh account: next time the player enters the game, show the
            // guide bot at the dorm door explaining how to play. Delete the
            // old first-run marker so isFirstRun() sees a brand-new account.
            remove(FIRST_FILE);
            firstRunPending = true;
            return true;
        }
    }
    // cancelled: keep the previous account name
    strncpy(playerName, prev, NAME_MAX);
    playerName[NAME_MAX] = 0;
    return false;
}
static void drawText(const char* s, float x, float y, float scale, u32 color, bool center)
{
    C2D_Text text;
    C2D_TextBufClear(g_textBuf);
    C2D_TextParse(&text, g_textBuf, s);
    C2D_TextOptimize(&text);
    if(center){
        float w, h;
        C2D_TextGetDimensions(&text, scale, scale, &w, &h);
        x -= w / 2.0f;
    }
    C2D_DrawText(&text, C2D_WithColor, x, y, 0.5f, scale, scale, color);
    C2D_TextBufClear(g_textBuf);
}
// stage 0: first screen (avatar silhouette + PLAY / LOGIN ACCOUNT buttons)
// stage 1: account picker (list inside the white panel)
// stage 2: the old v40 menu (two white strips: PLAY / LOGIN ACCOUNT)
static void drawMenu(C3D_RenderTarget* top, C3D_RenderTarget* bottom)
{
    // top screen: the REC ROOM logo art fills the whole screen
    C2D_SceneBegin(top);
    C2D_TargetClear(top, clrOrange);
    drawMenuImage(MIMG_TOP, SCREEN_W, SCREEN_H);
    C2D_SceneBegin(bottom);
    C2D_TargetClear(bottom, clrOrange);
    if(menuStage == 0){
        // first screen: white buttons sit at x 170..298, y 70..103 (PLAY)
        // and y 155..188 (LOGIN ACCOUNT) on the 320x240 art
        drawMenuImage(MIMG_START, 320.0f, 240.0f);
        if(menuSel == 0)
            C2D_DrawRectSolid(171.0f, 70.0f, 0.4f, 126.0f, 32.0f, C2D_Color32(0xFF, 0x6B, 0x0F, 0x30));
        else
            C2D_DrawRectSolid(171.0f, 155.0f, 0.4f, 126.0f, 32.0f, C2D_Color32(0xFF, 0x6B, 0x0F, 0x30));
        drawText("PLAY", 234.0f, 73.0f, 1.0f, clrOrange, true);
        drawText("LOGIN ACCOUNT", 234.0f, 163.0f, 0.7f, clrOrange, true);
        drawText("Use D-Pad + A", 234.0f, 210.0f, 0.7f, clrWhite, true);
        return;
    }
    if(menuStage == 1){
        // account picker: white panel at x 56..258, y 76..159
        // heading + rows (accounts) + LOGIN ACCOUNT row to type a new name
        drawMenuImage(MIMG_ACCOUNTS, 320.0f, 240.0f);
        drawText("SELECT ACCOUNT", 157.0f, 79.0f, 0.65f, clrOrange, true);
        int rows = accountCount + 1;
        int i;
        for(i = 0;
 i < rows;
 i++){
            float ry = 95.0f + i * 12.0f;
            const char* nm = (i < accountCount) ? accounts[i] : "LOGIN ACCOUNT";
            if(i == accountSel){
                C2D_DrawRectSolid(62.0f, ry, 0.5f, 190.0f, 11.0f, clrOrange);
                drawText(nm, 157.0f, ry - 3.0f, 0.65f, clrWhite, true);
            }
 else {
                drawText(nm, 157.0f, ry - 3.0f, 0.65f, C2D_Color32(0x30, 0x30, 0x30, 0xFF), true);
            }
        }
        drawText("A: choose   B: back", 157.0f, 178.0f, 0.65f, clrWhite, true);
        return;
    }
    // old v40 main menu: art with two white strips (y 62..104 and 152..194)
    drawMenuImage(MIMG_MAIN, 320.0f, 240.0f);
    float stripY[2] = {
 62.0f, 152.0f }
;
    float stripH[2] = {
 42.0f, 42.0f }
;
    int i;
    for(i = 0;
 i < MENU_ENTRIES;
 i++){
        if(menuSel == i){
            // subtle orange overlay to show which button is selected
            C2D_DrawRectSolid(20.0f, stripY[i] + 4.0f, 0.4f, 280.0f, stripH[i] - 8.0f,
                              C2D_Color32(0xFF, 0x6B, 0x0F, 0x40));
        }
    }
    drawText("PLAY", 160.0f, 80.0f, 1.2f, clrOrange, true);
    drawText("LOGIN ACCOUNT", 160.0f, 170.0f, 0.9f, clrOrange, true);
    drawText("Use D-Pad + A", 160.0f, 225.0f, 0.7f, clrWhite, true);
}
// "sticky note" button: a paper card taped to the touch screen. A pale
// yellow tape strip on top, then the label. Active state flips to orange.
static void drawStickyButton(float cx, float cy, const char* label, bool active)
{
    float w = 66.0f, h = 34.0f;
    float x = cx - w*0.5f, y = cy - h*0.5f;
    // shadow under the note
    C2D_DrawRectSolid(x-2.0f, y+3.0f, 0.4f, w, h, C2D_Color32(0x00,0x00,0x00,0x40));
    // the paper card
    C2D_DrawRectSolid(x, y, 0.5f, w, h, active ? clrOrange : clrWhite);
    // tape strip along the top edge
    C2D_DrawRectSolid(x+8.0f, y-2.0f, 0.55f, w-16.0f, 6.0f, C2D_Color32(0xFF,0xE9,0x8A,0xC0));
    drawText(label, cx, cy - 8.0f, 0.62f, active ? clrWhite : clrOrange, true);
}
static void drawGameHud(C3D_RenderTarget* bottom)
{
    C2D_SceneBegin(bottom);
    C2D_TargetClear(bottom, clrOrange);
    // HUD backdrop: Rec Room orange wallpaper (menu_hud.bin, 320x240) instead
    // of the old flat orange fill; fall back to the fill if the texture failed
    if(menuTexReady) drawMenuImage(MIMG_HUD, 320.0f, 240.0f);
    else C2D_DrawRectSolid(0.0f, 0.0f, 0.0f, 320.0f, 240.0f, clrOrangeD);
    // hide the whole HUD while a menu (customize / games / shop / lift panel) is open    
if(!customizeOpen && !watchOpen && !shopOpen && !elevPanelOpen){
    drawText("@", 10.0f, 4.0f, 1.0f, clrWhite, false);
    // player's name glows in their chosen shirt colour
    drawText(playerName[0] ? playerName : "guest", 26.0f, 4.0f, 1.0f,
             custColor32(1, custIdx[1]), false);
    {
        char tb[24];
        snprintf(tb, sizeof(tb), "TOKENS %d", tokens);
        drawText(tb, 258.0f, 5.0f, 0.75f, clrWhite, true);
    }
    // control help: one block in the upper half, stickers in a row at the    
// bottom (the old layout overlapped the GAMES card and the version line)
    drawText("STICK: walk", 160.0f, 18.0f, 1.0f, clrWhite, true);
    drawText("L/R + STICK: hands", 160.0f, 36.0f, 0.9f, clrWhite, true);
    drawText("X: look up   B: look down", 160.0f, 54.0f, 0.8f, clrWhite, true);
    drawText("Y: look left A: look right", 160.0f, 70.0f, 0.8f, clrWhite, true);
    drawText("L+R: grab   SELECT: talk", 160.0f, 88.0f, 0.95f, clrWhite, true);
    if(penHeld){
        char pbuf[40];
        int hudInk = (currentMap == ELEV_MAP) ? penInk : 0;
        snprintf(pbuf, sizeof(pbuf), "R + STICK: draw (%s)", SHOP_NAMES[hudInk]);
        drawText(pbuf, 160.0f, 106.0f, 0.75f, clrWhite, true);
    }
 else {
        drawText("PEN: draw in air", 160.0f, 106.0f, 0.75f, clrWhite, true);
    }
    {
        char dbg[64];
        // dedicated game maps have no PLACE_NAMES entry; show their own label
        const char* pn = (currentMap == PB_MAP) ? "PAINTBALL" :
                         (currentMap == DB_MAP) ? "DODGEBALL" :
                         (currentMap == CRE_MAP) ? "CREATE" :                         (currentMap == BR_MAP) ? "BACKROOMS" :
                         (currentMap == ROY_MAP) ? "REC ROYALE" :
                         (currentMap == BDAY_MAP) ? "HAPPY BIRTHDAY!" :
                         (currentMap == RC_MAP) ? "REC CENTER" : PLACE_NAMES[currentMap];
        snprintf(dbg, sizeof(dbg), "v70 %s  yaw:%d pitch:%d", pn,
                 (int)(cam.yaw*57.2958f), (int)(cam.pitch*57.2958f));
        drawText(dbg, 160.0f, 124.0f, 0.55f, clrWhite, true);
    }
    // bottom row of sticky-note buttons: GAMES (54) | SHOP (127) | PEN (200)    
// | JUMP (273); the SHOP note only shows at the Lift Shop counter    
if(!pbActive && !dbActive && !royActive && currentMap != CRE_MAP && currentMap != BR_MAP){
        drawStickyButton(54.0f, 196.0f, "GAMES", watchOpen);
    }
    if(nearLiftShop()){
        drawStickyButton(127.0f, 196.0f, "SHOP", shopOpen);
    }
    if(!royActive) drawStickyButton(200.0f, 196.0f, penHeld ? "PEN: ON" : "PEN", penHeld);
    // JUMP button (bottom screen, where the right thumb naturally rests)    
drawStickyButton(273.0f, 196.0f, "JUMP", false);
    // CUSTOMIZE button: only near the dorm mirror (left, above GAMES)    
if(isNearMirror()){
        drawStickyButton(54.0f, 160.0f, "CUSTOMIZE", customizeOpen);
    }
    // LIFT button: floor picker, only on the CRAZY ELEVATOR map (right, above JUMP)    
if(currentMap == ELEV_MAP){
        drawStickyButton(273.0f, 160.0f, "LIFT", elevPanelOpen);
    }
    // VIEW button: toggle first-person / third-person camera (all maps)
    drawStickyButton(127.0f, 160.0f, thirdPerson ? "VIEW: 3RD" : "VIEW: 1ST", thirdPerson);
    // guide subtitles live on the TOP screen (see gameLoop); don't duplicate    
// the message here in the bottom HUD
    drawText("START: back to menu", 160.0f, 216.0f, 0.8f, clrWhite, true);
    }
 // no overlay menu open    
// Lift panel (CRAZY ELEVATOR): 16 floors in 2 columns x 8 rows; tap a    
// floor to ride there at once. Shows where the cabin is parked right now.    
if(elevPanelOpen){
        C2D_DrawRectSolid(0.0f, 0.0f, 0.5f, 320.0f, 240.0f, C2D_Color32(0xF2, 0xF4, 0xF8, 0xFF));
        C2D_DrawRectSolid(0.0f, 0.0f, 0.5f, 320.0f, 34.0f, clrOrange);
        drawText("LIFT  -  PICK A FLOOR", 8.0f, 6.0f, 0.62f, clrWhite, false);
        C2D_DrawCircleSolid(308.0f, 17.0f, 0.5f, 12.0f, C2D_Color32(0xC4, 0x28, 0x28, 0xFF));
        drawText("x", 308.0f, 8.0f, 1.0f, clrWhite, true);
        int pk = elevatorParkAt(elevT);
        int fi;
        for(fi = 0;
 fi < ELEV_FLOORS;
 fi++){
            int col2 = fi & 1, row2 = fi >> 1;
            float x = 8.0f + col2 * 152.0f;
            float y = 42.0f + row2 * 22.0f;
            u32 bg = (fi == elevPanelCursor) ? C2D_Color32(0xFF, 0xD9, 0xA8, 0xFF)                   : (fi == pk)             ? C2D_Color32(0xC8, 0xE8, 0xC8, 0xFF)                                            : C2D_Color32(0xE4, 0xE8, 0xF0, 0xFF);
            u32 c  = ELEV_ROOM_COL[fi % ELEV_PAL_N];
            u32 sw = C2D_Color32((u8)(c >> 24), (u8)(c >> 16), (u8)(c >> 8), 0xFF);
            char l1[32];
            C2D_DrawRectSolid(x, y, 0.5f, 148.0f, 19.0f, bg);
            C2D_DrawRectSolid(x + 3.0f, y + 3.0f, 0.55f, 13.0f, 13.0f, sw);
            snprintf(l1, sizeof(l1), "F%d %s", fi + 1, ELEV_EVENT_NAMES[ELEV_EVENT(fi)]);
            drawText(l1, x + 20.0f, y + 4.0f, 0.5f, C2D_Color32(0x20, 0x20, 0x20, 0xFF), false);
            if(fi == pk) C2D_DrawCircleSolid(x + 141.0f, y + 9.5f, 0.55f, 4.0f, C2D_Color32(0x20, 0x90, 0x30, 0xFF));
        }
        drawText("Tap a floor: take the lift there. Be quick to step out! | START: close", 160.0f, 228.0f, 0.45f,
                 C2D_Color32(0x55, 0x55, 0x55, 0xFF), true);
    }
    // Lift Shop menu on the bottom screen (CRAZY ELEVATOR lobby counter):
    // inks + items bought with TOKENS. Tap a bought ink to draw with it; tap
    // an item to buy it (when affordable) and it works straight away.
    if(shopOpen){
        C2D_DrawRectSolid(0.0f, 0.0f, 0.5f, 320.0f, 240.0f, C2D_Color32(0xF2, 0xF4, 0xF8, 0xFF));
        C2D_DrawRectSolid(0.0f, 0.0f, 0.5f, 320.0f, 34.0f, clrOrange);
        drawText("LIFT SHOP", 8.0f, 4.0f, 0.9f, clrWhite, false);
        {
            char tb[24];
            snprintf(tb, sizeof(tb), "TOKENS: %d", tokens);
            drawText(tb, 236.0f, 10.0f, 0.55f, clrWhite, true);
        }
        C2D_DrawCircleSolid(308.0f, 17.0f, 0.5f, 12.0f, C2D_Color32(0xC4, 0x28, 0x28, 0xFF));
        drawText("x", 308.0f, 8.0f, 1.0f, clrWhite, true);
        int si;
        for(si = 0;
 si < SHOP_ITEMS;
 si++){
            float y = 40.0f + si * 23.0f;
            u32 rowc = (si == shopSel) ? C2D_Color32(0xFF, 0xD9, 0xA8, 0xFF)
                                       : C2D_Color32(0xF8, 0xF9, 0xFB, 0xFF);
            C2D_DrawRectSolid(12.0f, y, 0.5f, 296.0f, 20.0f, rowc);
            // swatch of the item (ink colour / item hint colour)
            u32 swc = (si < PEN_INKS) ? penInkColor(si)
                    : (si == SHOP_GOLD_PEN) ? C2D_Color32(0xF2, 0xC1, 0x4A, 0xFF)
                    : (si == SHOP_SPRING_SHOES) ? C2D_Color32(0xE8, 0x5C, 0x9A, 0xFF)
                    : C2D_Color32(0x4C, 0xFF, 0xB0, 0xFF);
            C2D_DrawRectSolid(20.0f, y + 3.0f, 0.55f, 14.0f, 14.0f, swc);
            drawText(SHOP_NAMES[si], 42.0f, y + 5.0f, 0.6f, C2D_Color32(0x20, 0x20, 0x20, 0xFF), false);
            char st[24];
            if(si < PEN_INKS && si == penInk) snprintf(st, sizeof(st), "USING");
            else if(shopOwned[si])           snprintf(st, sizeof(st), "OWNED");
            else if(tokens >= SHOP_PRICE[si]) snprintf(st, sizeof(st), "BUY %d", SHOP_PRICE[si]);
            else                              snprintf(st, sizeof(st), "%d T", SHOP_PRICE[si]);
            u32 stc = (si < PEN_INKS && si == penInk) ? C2D_Color32(0x2E, 0x7A, 0xD8, 0xFF)
                    : shopOwned[si]                   ? C2D_Color32(0x30, 0x70, 0x30, 0xFF)
                    : (tokens >= SHOP_PRICE[si])      ? C2D_Color32(0xB0, 0x30, 0x30, 0xFF)
                                                      : C2D_Color32(0x90, 0x90, 0x90, 0xFF);
            drawText(st, 262.0f, y + 6.0f, 0.55f, stc, true);
        }
        drawText("Tap: buy / use  |  START: close", 160.0f, 228.0f, 0.5f,
                 C2D_Color32(0x55, 0x55, 0x55, 0xFF), true);
    }
    // games menu on the bottom screen (two levels, Rec Room home style)    
if(watchOpen){
        // base: white background        
C2D_DrawRectSolid(0.0f, 0.0f, 0.5f, 320.0f, 240.0f, C2D_Color32(0xF2, 0xF4, 0xF8, 0xFF));
        // top orange bar with the logo and wallet
        C2D_DrawRectSolid(0.0f, 0.0f, 0.5f, 320.0f, 34.0f, clrOrange);
        drawText("REC ROOM", 8.0f, 4.0f, 0.9f, clrWhite, false);
        // close (X) at the top bar corner        
C2D_DrawCircleSolid(310.0f, 17.0f, 0.5f, 12.0f, C2D_Color32(0xC4, 0x28, 0x28, 0xFF));
        drawText("x", 310.0f, 8.0f, 1.0f, clrWhite, true);
        if(watchPage == 1){
            // ---- main grid: 3 rows x 4 buttons as in the Rec Room home menu            
static const char* const BTN[12] = {
                "PLAY", "EVENTS", "CREATE", "THIS ROOM",
                "PEOPLE", "MESSAGES", "CHALLENGES", "BACKPACK",                "CLUBS", "STORE", "EVICT ALL", "HOME"            }
;
            // 0xAABBGGRR (same layout as the palettes above)
            static const u32 BCOL[12] = {
                0xFF2E3AE0, 0xFF9E4F7B, 0xFF4E9E3E, 0xFF9E9E2E,
                0xFF9E6AE0, 0xFFCE6E3E, 0xFF1EA8D8, 0xFF2E7AD8,
                0xFFCE6E9E, 0xFFDEAE3E, 0xFF2E5A8A, 0xFF2828C4,
            }
;
            int r, c;
            for(r = 0;
 r < 3;
 r++){
                for(c = 0;
 c < 4;
 c++){
                    int idx = r*4 + c;
                    float x = 8.0f + c * 78.0f;
                    float y = 44.0f + r * 52.0f;
                    C2D_DrawRectSolid(x, y, 0.5f, 74.0f, 48.0f, BCOL[idx]);
                    drawText(BTN[idx], x + 37.0f, y + 14.0f, 0.55f, clrWhite, true);
                }
            }
            drawText("Tap a tile  |  X closes", 160.0f, 208.0f, 0.5f, C2D_Color32(0x55, 0x55, 0x55, 0xFF), true);
        }
 else if(watchPage == 2){
            // ---- Continue Playing: room card + big PLAY button
            drawText("Continue Playing", 12.0f, 40.0f, 0.55f, C2D_Color32(0x3A, 0x3A, 0x3A, 0xFF), false);
            // room card            
if(watchSel == 0){
                C2D_DrawRectSolid(8.0f, 54.0f, 0.5f, 304.0f, 66.0f, C2D_Color32(0xE0, 0x6A, 0x2E, 0xFF));
                drawText("DODGEBALL", 160.0f, 70.0f, 1.1f, clrWhite, true);
                drawText("Gym Court - Hit the Blue Team!", 160.0f, 96.0f, 0.55f, clrWhite, true);
            }
 else if(watchSel == 1){
                C2D_DrawRectSolid(8.0f, 54.0f, 0.5f, 304.0f, 66.0f, clrOrange);
                drawText("PAINTBALL", 160.0f, 70.0f, 1.1f, clrWhite, true);
                drawText("Shoot the Red Team!", 160.0f, 96.0f, 0.6f, clrWhite, true);
            }
 else if(watchSel == 2){
                C2D_DrawRectSolid(8.0f, 54.0f, 0.5f, 304.0f, 66.0f, C2D_Color32(0xB8, 0x9B, 0x4A, 0xFF));
                drawText("BACKROOMS TAG", 160.0f, 70.0f, 1.0f, clrWhite, true);
                drawText("Tag in the yellow maze! Don't get caught.", 160.0f, 96.0f, 0.5f, clrWhite, true);
            }
            else if(watchSel == 3){
                C2D_DrawRectSolid(8.0f, 54.0f, 0.5f, 304.0f, 66.0f, C2D_Color32(0x2E, 0x7A, 0x3E, 0xFF));
                drawText("REC ROYALE", 160.0f, 70.0f, 1.1f, clrWhite, true);
                drawText("Battle royale! Loot a gun, outlast the storm.", 160.0f, 96.0f, 0.45f, clrWhite, true);
            }
 else {
                int place = watchSel - WATCH_GAMES - 1;
                C2D_DrawRectSolid(8.0f, 54.0f, 0.5f, 304.0f, 66.0f, C2D_Color32(0xDF, 0xE3, 0xE9, 0xFF));
                drawText(PLACE_NAMES[place], 160.0f, 70.0f, 0.95f, C2D_Color32(0x20, 0x20, 0x20, 0xFF), true);
                drawText("Tap to go", 160.0f, 96.0f, 0.55f, C2D_Color32(0x55, 0x55, 0x55, 0xFF), true);
            }
            // left/right arrows on the card
            drawText("<", 20.0f, 76.0f, 1.2f, clrWhite, true);
            drawText(">", 300.0f, 76.0f, 1.2f, clrWhite, true);
            // big PLAY button (orange)
            C2D_DrawRectSolid(80.0f, 150.0f, 0.5f, 160.0f, 50.0f, clrOrange);
            drawText("PLAY", 160.0f, 164.0f, 1.2f, clrWhite, true);
            // bottom nav tabs
            C2D_DrawRectSolid(0.0f, 218.0f, 0.5f, 320.0f, 22.0f, clrOrangeD);
            drawText("HOME", 32.0f, 222.0f, 0.6f, clrWhite, true);
            drawText("PEOPLE", 96.0f, 222.0f, 0.6f, clrWhite, true);
            drawText("THIS ROOM", 162.0f, 222.0f, 0.6f, clrWhite, true);
            drawText("CHAT", 238.0f, 222.0f, 0.6f, clrWhite, true);
            drawText("SETTINGS", 290.0f, 222.0f, 0.55f, clrWhite, true);
        }
 else if(watchPage == 3){
            // ---- PEOPLE list: account rows (player first, then friends)
            drawText("PEOPLE", 12.0f, 40.0f, 0.6f, C2D_Color32(0x3A, 0x3A, 0x3A, 0xFF), false);
            int i;
            for(i = 0;
 i < PEOPLE_COUNT;
 i++){
                float y = 50.0f + i * 26.0f;
                const char* nm = (i == 0) ? (playerName[0] ? playerName : "guest") : peopleName(i);
                // row highlight (drawn under the name)
                C2D_DrawRectSolid(8.0f, y, 0.5f, 304.0f, 24.0f,
                                  i == peopleSel ? C2D_Color32(0xFF, 0xD9, 0xA8, 0xFF)
                                                 : C2D_Color32(0xF8, 0xF9, 0xFB, 0xFF));
                // avatar thumbnail: player uses the real customization colours,
                // friends get fixed palette colours
                int skin, shirt, hair;
                if(i == 0){
 skin = custIdx[0];
 shirt = custIdx[1];
 hair = custIdx[2];
 }
                else {
 skin = (i*2+1) % CUST_COLORS;
 shirt = (i*3+2) % CUST_COLORS;
 hair = (i+1) % CUST_COLORS;
 }
                drawAvatarParts(30.0f, y + 12.0f, 18.0f, skin, shirt, hair, 0.0f);
                drawText(nm, 52.0f, y + 5.0f, 0.7f, C2D_Color32(0x20, 0x20, 0x20, 0xFF), false);
                drawText(i == 0 ? "YOU" : "FRIEND", 300.0f, y + 5.0f, 0.55f,
                         i == 0 ? C2D_Color32(0x2E, 0x7A, 0xD8, 0xFF)
                                : C2D_Color32(0x88, 0x88, 0x88, 0xFF), false);
            }
        }
 else if(watchPage == 4){
            // ---- account profile page
            const char* nm = (peopleSel == 0) ? (playerName[0] ? playerName : "guest")
                                              : peopleName(peopleSel);
            // header
            drawText(nm, 160.0f, 40.0f, 0.9f, C2D_Color32(0x20, 0x20, 0x20, 0xFF), true);
            drawText(peopleSel == 0 ? "This is you!" : "FRIEND", 160.0f, 56.0f, 0.6f,
                     peopleSel == 0 ? C2D_Color32(0x2E, 0x7A, 0xD8, 0xFF)
                                    : C2D_Color32(0x88, 0x88, 0x88, 0xFF), true);
            // big avatar (rotates slowly); player uses the real customization colours
            int skin, shirt, hair;
            if(peopleSel == 0){
 skin = custIdx[0];
 shirt = custIdx[1];
 hair = custIdx[2];
 }
            else {
 skin = (peopleSel*2+1) % CUST_COLORS;
 shirt = (peopleSel*3+2) % CUST_COLORS;
 hair = (peopleSel+1) % CUST_COLORS;
 }
            // keep the top of the head below the header and feet above the button
            drawAvatarParts(160.0f, 118.0f, 55.0f, skin, shirt, hair, 0.4f);
            // CUSTOMIZE button for the player's own profile
            if(peopleSel == 0){
                C2D_DrawRectSolid(60.0f, 168.0f, 0.5f, 200.0f, 32.0f, clrOrange);
                drawText("CUSTOMIZE", 160.0f, 174.0f, 0.8f, clrWhite, true);
            }
 else {
                C2D_DrawRectSolid(60.0f, 168.0f, 0.5f, 200.0f, 32.0f, C2D_Color32(0xDF, 0xE3, 0xE9, 0xFF));
                drawText("VIEW ONLY", 160.0f, 174.0f, 0.7f, C2D_Color32(0x55, 0x55, 0x55, 0xFF), true);
            }
            drawText("BACK - list   X - close", 160.0f, 216.0f, 0.5f, C2D_Color32(0x55, 0x55, 0x55, 0xFF), true);
        }
 else if(watchPage == 5){
            // ---- CREATE: pick a sandbox room, then draw with the Maker Pen
            drawText("CREATE", 12.0f, 40.0f, 0.6f, C2D_Color32(0x3A, 0x3A, 0x3A, 0xFF), false);
            drawText("Pick a room to build in", 12.0f, 56.0f, 0.5f, C2D_Color32(0x66, 0x66, 0x66, 0xFF), false);
            static const char* const CRE_BTN[3] = {
 "EMPTY ROOM", "GRASS FIELD", "WOOD DECK" }
;
            static const u32 CRE_COL[3] = {
 0xFFDFE3E9, 0xFF4E9E3E, 0xFFC08A44 }
;
            static const char* const CRE_DSC[3] = {
                "A blank room. Draw anything!",
                "Open field. Draw with a view!",
                "Wooden deck. Draw everywhere!"
            }
;
            int k;
            for(k = 0;
 k < 3;
 k++){
                float y = 78.0f + k * 44.0f;
                C2D_DrawRectSolid(12.0f, y, 0.5f, 296.0f, 38.0f,
                                  k == creSel ? clrOrange : CRE_COL[k]);
                drawText(CRE_BTN[k], 160.0f, y + 5.0f, 0.75f, k == creSel ? clrWhite : C2D_Color32(0x20,0x20,0x20,0xFF), true);
                drawText(CRE_DSC[k], 160.0f, y + 24.0f, 0.5f, k == creSel ? clrWhite : C2D_Color32(0x55,0x55,0x55,0xFF), true);
            }
            drawText("B: back  X: close", 160.0f, 220.0f, 0.5f, C2D_Color32(0x55, 0x55, 0x55, 0xFF), true);
        }
    }
    // customize menu overlay (mirror in the dorm room)
    if(customizeOpen){
        C2D_DrawRectSolid(20.0f, 34.0f, 0.5f, 280.0f, 30.0f, clrWhite);
        drawText("CUSTOMIZE", 160.0f, 38.0f, 1.0f, clrOrange, true);
        // two tabs: CLOTHES (skin/shirt/hair) and ACCESSORIES (hat/scarf/gloves)
        int t;
        for(t = 0;
 t < 2;
 t++){
            float tx = t == 0 ? 30.0f : 163.0f;
            bool on = (custTab == t);
            C2D_DrawRectSolid(tx, CUST_TAB_Y, 0.5f, 127.0f, CUST_TAB_H,                              on ? clrWhite : C2D_Color32(0xB0, 0x42, 0x00, 0xFF));
            drawText(t == 0 ? "CLOTHES" : "ACCESSORIES", tx + 63.5f, CUST_TAB_Y + 4.0f,
                     0.8f, on ? clrOrange : clrWhite, true);
        }
        static const char* slotNames[CUST_SLOTS] = {
            "SKIN", "SHIRT", "HAIR", "HAT", "SCARF", "GLOVES"        }
;
        // the HAT / SCARF names show their current style; tapping the NAME        
// (left of the swatches) cycles the style instead of picking a colour
        const char* hatName = hatStyle == 0 ? "HAT:OFF" :
                              (hatStyle == 1 ? "HAT:BEANIE" : "HAT:GOLD CAP");
        const char* scarfName = scarfStyle == 0 ? "SCARF:OFF" :
                                (scarfStyle == 1 ? "SCARF:SLIM" : "SCARF:WRAP");
        int row;
        for(row = 0;
 row < CUST_ROWS;
 row++){
            int s = custSlotOf(row);
            float y = CUST_ROW_Y + row * CUST_ROW_H;
            const char* nm = s == 3 ? hatName : (s == 4 ? scarfName : slotNames[s]);
            if(s == custSel)
                C2D_DrawRectSolid(30.0f, y, 0.5f, 172.0f, 22.0f, clrOrange);
            drawText(nm, 116.0f, y + 5.0f, 0.75f, clrWhite, false);
            // color swatches for this slot: 16 colours in 2 rows of 8,            // each swatch 12x10 (two rows fit a 24px-tall slot row)            
int c;
            for(c = 0;
 c < CUST_COLORS;
 c++){
                // the golden cap is always gold: its row has no colour swatches
                u32 cc = (s == 3 && hatStyle == 2) ? C2D_Color32(0xF2, 0xC1, 0x4A, 0xFF) : custColor32(s, c);
                float sx = 204.0f + (c % 8) * 14.0f;
                float syy = y + 1.0f + (c / 8) * 11.0f;
                C2D_DrawRectSolid(sx, syy, 0.5f, 12.0f, 10.0f, cc);
                if(custIdx[s] == c)
                    C2D_DrawRectSolid(sx - 1.0f, syy - 1.0f, 0.5f, 14.0f, 12.0f, clrWhite);
            }
        }
        // big tappable DONE button under the rows
        C2D_DrawRectSolid(60.0f, 178.0f, 0.5f, 200.0f, 36.0f, clrWhite);
        drawText("DONE", 160.0f, 188.0f, 1.0f, clrOrange, true);
        drawText("TAP a colour / style  |  DONE: close", 160.0f, 228.0f, 0.6f, clrWhite, true);
    }
}
// Rec Room style loading overlay, drawn on the TOP screen over the frozen
// world: right-aligned "GOING TO <place>" card with a progress bar and
// "PREPARING", plus a bottom banner with the place name and description.
static void drawLoadingOverlay(void)
{
    // name + one-line description of the place we're travelling to
    const char* name = "DORM ROOM";
    const char* desc = "Your personal space. Decorate it, relax and jump into games.";
    if(loadPlace == 1){
 name = "CHILL ZONE";
 desc = "A cozy forest with a warm campfire and tall trees.";
 }
    else if(loadPlace == 2){
 name = "DUDES ZONE";
 desc = "Hang out with the dudes and hear what they have to say.";
 }
    else if(loadPlace == 3){
 name = "PLAY ROOM";
 desc = "A bright open room made for toys, fun and messing around.";
 }
    else if(loadPlace == 4){
 name = "REC ROOM MEMORIAL";
 desc = "A quiet hall remembering Rec Room and its players.";
 }
    else if(loadPlace == 5){
 name = "THEATER";
 desc = "Take a seat and watch the show on the big stage.";
 }
    else if(loadPlace == OBBY_MAP){
 name = "COOL OBBY";
 desc = "Jump the floating platforms over lava and reach the flag!";
 }
    else if(loadPlace == ELEV_MAP){
 name = "CRAZY ELEVATOR";
 desc = "Ride the lift through 16 event floors. The lift won't wait - hurry!";
 }
    else if(loadPlace == PB_MAP){
 name = "PAINTBALL";
 desc = "Blue vs red! Paint the other team and win the match.";
 }
    else if(loadPlace == DB_MAP){
 name = "DODGEBALL";
 desc = "Throw dodgeballs to knock out your friends in this gym classic!";
 }
    else if(loadPlace == CRE_MAP){
 name = "CREATE";
 desc = "Build whatever you imagine, block by block.";
 }
    else if(loadPlace == BR_MAP){
 name = "BACKROOMS";
 desc = "Tag (догонялки)! Run from the seeker in the yellow maze.";
 }
    else if(loadPlace == BDAY_MAP){
 name = "HAPPY BIRTHDAY!";
 desc = "A party room with a cake, balloons and presents. Enjoy!";
 }
    else if(loadPlace == RC_MAP){
 name = "REC CENTER";
 desc = "The real Rec Center - walk around and explore the hall!";
 }
    // progress 0..1: 5s total, so % goes 0 -> 100 over the wait
    float prog = 1.0f - loadT / 5.0f;
    if(prog < 0.0f) prog = 0.0f;
    if(prog > 1.0f) prog = 1.0f;
    int pct = (int)(prog * 100.0f);
    // solid orange backdrop: fully covers the world (no transparency)
    C2D_DrawRectSolid(0.0f, 0.0f, 0.1f, 400.0f, 240.0f, C2D_Color32(0xE8, 0x5A, 0x00, 0xFF));
    // top-right status card: white-ish, opaque
    C2D_DrawRectSolid(252.0f, 10.0f, 0.2f, 140.0f, 64.0f, C2D_Color32(0xF5, 0x6B, 0x0F, 0xFF));
    drawText("GOING TO", 322.0f, 14.0f, 0.55f, clrWhite, true);
    drawText(name, 322.0f, 30.0f, 0.75f, clrWhite, true);
    // progress bar: thin track + filled part + %
    C2D_DrawRectSolid(258.0f, 52.0f, 0.5f, 128.0f, 6.0f, C2D_Color32(0x00, 0x00, 0x00, 0xFF));
    if(pct > 0)
        C2D_DrawRectSolid(258.0f, 52.0f, 0.5f, 128.0f * prog, 6.0f, clrWhite);
    {
        char pbuf[8];
        snprintf(pbuf, sizeof(pbuf), "%d %%", pct);
        drawText(pbuf, 322.0f, 62.0f, 0.55f, clrWhite, true);
    }
    // bottom banner: name + description across the full width (opaque)
    C2D_DrawRectSolid(0.0f, 178.0f, 0.2f, 400.0f, 62.0f, C2D_Color32(0xE0, 0x5A, 0x1E, 0xFF));
    drawText(name, 8.0f, 182.0f, 0.8f, clrWhite, false);
    drawText(desc, 8.0f, 206.0f, 0.55f, clrWhite, false);
}
static void gameLoop(C3D_RenderTarget* top, C3D_RenderTarget* bottom)
{
    // start each fresh entry into the game from the persisted first-run flag:
    // a brand-new account (no FIRST_FILE yet) spawns at the door and gets the
    // guide tour; after the tour the file exists and spawning is normal.
    firstRunPending = isFirstRun();
    initWorld();
    musicPlayGame();
 // switch from menu track to the in-game track
    // entering the game from the main menu: show the dorm's loading screen
    // too, so the transition is not instant. Placed AFTER initWorld() so the
    // heavy world build (which can take longer than the load timer) does not
    // eat the countdown - the overlay is visible for the full 5 seconds.
    if(loadT <= 0.0f){
        loadT = 5.0f;
        loadPlace = currentMap;
    }
    while(aptMainLoop()){
        hidScanInput();
        u32 kDown = hidKeysDown();
        gameTime += 1.0f/60.0f;
        // while the loading overlay is up the whole world is frozen: the
        // player, hands and bots do not move, so the spawn point (and the
        // guide standing in front of the door) stays exactly in view.
        if(loadT <= 0.0f){
            updateGuide(1.0f/60.0f);
    
        updatePlayer(1.0f/60.0f);
            updateHands();
            updateBots(1.0f/60.0f);
        }
        updateCameraBasis();
        buildWorldFaces();
        // loading overlay: world is drawn behind it, input is frozen
        if(loadT > 0.0f){
            loadT -= 1.0f/60.0f;
            if(loadT < 0.0f) loadT = 0.0f;
        }
 else {
        // customize menu input: slot switching (A/B), color (L/R), close (START)
        if(customizeOpen){
            int base = custTab * CUST_ROWS;
            int rel = custSel - base;
            if(rel < 0 || rel >= CUST_ROWS) rel = 0;
            if(kDown & KEY_A)      {
 rel = (rel + 1) % CUST_ROWS;
 custSel = base + rel;
 }
            if(kDown & KEY_B)      {
 rel = (rel + CUST_ROWS - 1) % CUST_ROWS;
 custSel = base + rel;
 }
            if((kDown & (KEY_L | KEY_R)) && !(custSel == 3 && hatStyle == 2)){
                if(kDown & KEY_L) custIdx[custSel] = (custIdx[custSel] + CUST_COLORS - 1) % CUST_COLORS;
                if(kDown & KEY_R) custIdx[custSel] = (custIdx[custSel] + 1) % CUST_COLORS;
                saveCustom();
            }
            if(kDown & KEY_START){
 customizeOpen = false;
 }
        }
 else if(watchOpen){
            // two-level games menu on the bottom screen:
            //   watchPage 1: main grid (Play / Events / Create / … / RecCenter)
            //   watchPage 2: Continue Playing list (rooms + Paintball)
            //   watchPage 3: PEOPLE list (account profiles)
            //   watchPage 4: one account profile page
            if(watchPage == 1){
                // grid buttons. RecCenter teleports immediately; Play (index 0)
                // opens the Continue Playing list; X closes the menu.
                if(kDown & KEY_START){
 watchOpen = false;
 }
                if(hidKeysDown() & KEY_TOUCH){
                    touchPosition t;
                    hidTouchRead(&t);
                    int col = (int)((t.px - 8.0f) / 78.0f);
                    int row = (int)((t.py - 44.0f) / 52.0f);
                    if(col < 0) col = 0;
 if(col > 3) col = 3;
                    if(row < 0) row = 0;
 if(row > 2) row = 2;
                    if(t.px >= 8.0f && t.px <= 320.0f && t.py >= 44.0f && t.py <= 200.0f){
                        int idx = row * 4 + col;
                        if(idx == 0){
            // Play -> Continue Playing list
                            watchPage = 2;
                            watchSel = 0;
                        }
 else if(idx == 2){
     // Create -> sandbox picker
                            watchPage = 5;
                            creSel = 0;
                        }
 else if(idx == 11){
    // HOME -> back to the dorm
                            watchOpen = false;
    
                        int from = currentMap;
 currentMap = 0;
 teleportToPlace(currentMap, from);
 initBots();
                        }
                        // other tiles (incl. PEOPLE) are placeholders for now
                    }
                    // X button (top bar, right)
                    if(t.px >= 288.0f && t.px <= 312.0f && t.py >= 6.0f && t.py <= 30.0f){
                        watchOpen = false;
                    }
                }
            }
 else if(watchPage == 2){
                // Continue Playing list (games then rooms)                
if(kDown & KEY_RIGHT) watchSel = (watchSel + 1) % WATCH_ENTRIES;
                if(kDown & KEY_LEFT)  watchSel = (watchSel + WATCH_ENTRIES - 1) % WATCH_ENTRIES;
                if(kDown & KEY_A){
                    watchOpen = false;
                    if(watchSel == 0) startDodgeball(top, bottom);
                    else if(watchSel == 1) startPaintball(top, bottom);
                    else if(watchSel == 2) startBackroomsTag(top, bottom);
                    else if(watchSel == 3) startRoyale(top, bottom);
                    else {
 int from = currentMap;
 currentMap = placeToMap(watchSel - WATCH_GAMES - 1);
 teleportToPlace(currentMap, from);
 initBots();
 }
                }
                if(kDown & KEY_START){
 watchOpen = false;
 }
                if(kDown & KEY_L) watchSel = (watchSel + WATCH_ENTRIES - 1) % WATCH_ENTRIES;
                if(kDown & KEY_R) watchSel = (watchSel + 1) % WATCH_ENTRIES;
                // touch                
if(hidKeysDown() & KEY_TOUCH){
                    touchPosition t;
                    hidTouchRead(&t);
                    // room card tap: start the game or teleport to that place
                    if(t.px >= 8.0f && t.px <= 312.0f && t.py >= 52.0f && t.py <= 118.0f){
                        watchOpen = false;
                        if(watchSel == 0) startDodgeball(top, bottom);
                        else if(watchSel == 1) startPaintball(top, bottom);
                        else if(watchSel == 2) startBackroomsTag(top, bottom);
                        else if(watchSel == 3) startRoyale(top, bottom);
                        else {
 int from = currentMap;
 currentMap = placeToMap(watchSel - WATCH_GAMES - 1);
 teleportToPlace(currentMap, from);
 initBots();
 }
                    }
                    // left / right arrow (card sides)
                    else if(t.px >= 8.0f && t.px <= 44.0f && t.py >= 52.0f && t.py <= 118.0f){
                        watchSel = (watchSel + WATCH_ENTRIES - 1) % WATCH_ENTRIES;
                    }
                    else if(t.px >= 276.0f && t.px <= 312.0f && t.py >= 52.0f && t.py <= 118.0f){
                        watchSel = (watchSel + 1) % WATCH_ENTRIES;
                    }
                    // the big PLAY button (starts the selected game/room)
                    else if(t.px >= 80.0f && t.px <= 240.0f && t.py >= 150.0f && t.py <= 200.0f){
                        watchOpen = false;
                        if(watchSel == 0) startDodgeball(top, bottom);
                        else if(watchSel == 1) startPaintball(top, bottom);
                        else if(watchSel == 2) startBackroomsTag(top, bottom);
                        else if(watchSel == 3) startRoyale(top, bottom);
                        else {
 int from = currentMap;
 currentMap = placeToMap(watchSel - WATCH_GAMES - 1);
 teleportToPlace(currentMap, from);
 initBots();
 }
                    }
                    // Close (X) in the top bar                    
else if(t.px >= 288.0f && t.px <= 312.0f && t.py >= 6.0f && t.py <= 30.0f){
                        watchOpen = false;
                    }
                }
            }
 else if(watchPage == 3){
                // PEOPLE list: tap a row to open that profile, X/START closes
                if(kDown & KEY_START){
 watchOpen = false;
 }
                if(hidKeysDown() & KEY_TOUCH){
                    touchPosition t;
                    hidTouchRead(&t);
                    if(t.px >= 8.0f && t.px <= 312.0f && t.py >= 50.0f && t.py <= 232.0f){
                        int n = PEOPLE_COUNT;
                        int idx = (int)((t.py - 50.0f) / 26.0f);
                        if(idx < 0) idx = 0;
 if(idx >= n) idx = n - 1;
                        peopleSel = idx;
                        watchPage = 4;
           // open the profile page
                    }
                    else if(t.px >= 288.0f && t.px <= 312.0f && t.py >= 6.0f && t.py <= 30.0f){
                        watchOpen = false;
                    }
                }
            }
 else if(watchPage == 4){
                // one account profile: tap CUSTOMIZE (own account) or BACK
                if(kDown & KEY_START){
 watchOpen = false;
 }
                if(kDown & KEY_B){
 watchPage = 3;
 }
                if(hidKeysDown() & KEY_TOUCH){
                    touchPosition t;
                    hidTouchRead(&t);
                    // CUSTOMIZE button (own account) -> open the customize editor
                    if(peopleSel == 0 && t.px >= 60.0f && t.px <= 260.0f &&
                       t.py >= 168.0f && t.py <= 200.0f){
                        watchOpen = false;
                        customizeOpen = true;
                    }
                    // BACK to the list
                    else if(t.px >= 8.0f && t.px <= 120.0f && t.py >= 6.0f && t.py <= 30.0f){
                        watchPage = 3;
                    }
                    // X closes the whole menu
                    else if(t.px >= 288.0f && t.px <= 312.0f && t.py >= 6.0f && t.py <= 30.0f){
                        watchOpen = false;
                    }
                }
            }
 else if(watchPage == 5){
                // CREATE: pick a sandbox room, then start drawing
                if(kDown & KEY_START){
 watchOpen = false;
 }
                if(kDown & KEY_B){
 watchPage = 1;
 }
      // back to the grid
                if(kDown & KEY_UP)   creSel = (creSel + 2) % 3;
                if(kDown & KEY_DOWN) creSel = (creSel + 1) % 3;
                if(kDown & KEY_A){
                    watchOpen = false;
                    creStyle = creSel;
                    createSandbox(top, bottom);
                }
                if(hidKeysDown() & KEY_TOUCH){
                    touchPosition t;
                    hidTouchRead(&t);
                    // the three sandbox rows
                    if(t.px >= 12.0f && t.px <= 308.0f && t.py >= 78.0f && t.py <= 210.0f){
                        int idx = (int)((t.py - 78.0f) / 44.0f);
                        if(idx < 0) idx = 0;
 if(idx > 2) idx = 2;
                        creSel = idx;
                        watchOpen = false;
                        creStyle = idx;
                        createSandbox(top, bottom);
                    }
                    // X closes
                    else if(t.px >= 288.0f && t.px <= 312.0f && t.py >= 6.0f && t.py <= 30.0f){
                        watchOpen = false;
                    }
                }
            }
        }
 else if(elevPanelOpen){
            // CRAZY ELEVATOR floor panel: tap a floor to summon the cabin there
            if(currentMap != ELEV_MAP){
 elevPanelOpen = false;
 }
            if(kDown & KEY_START){
 elevPanelOpen = false;
 }
            if(kDown & KEY_B){
 elevPanelOpen = false;
 }
            if(kDown & KEY_A){
                int t = elevPanelCursor;
                elevPanelOpen = false;
                elevSummonFloor(t);
            }
            if(kDown & KEY_UP)   elevPanelCursor = (elevPanelCursor + ELEV_FLOORS - 1) % ELEV_FLOORS;
            if(kDown & KEY_DOWN) elevPanelCursor = (elevPanelCursor + 1) % ELEV_FLOORS;
            if(hidKeysDown() & KEY_TOUCH){
                touchPosition t;
                hidTouchRead(&t);
                if(t.px >= 284.0f && t.px <= 320.0f && t.py >= 2.0f && t.py <= 32.0f){
                    elevPanelOpen = false;
                 // red X
                }
 else {
                    int idx = -1;
                    if(t.px >= 8.0f && t.px <= 312.0f && t.py >= 42.0f && t.py <= 218.0f){
                        int col2 = (t.px < 160.0f) ? 0 : 1;
                        int row2 = (int)((t.py - 42.0f) / 22.0f);
                        if(row2 >= 0 && row2 < 8) idx = row2 * 2 + col2;
                    }
                    if(idx >= 0 && idx < ELEV_FLOORS){
                        elevPanelOpen = false;
                        elevSummonFloor(idx);
                    }
 else if(t.px >= 20.0f && t.px <= 300.0f && t.py >= 224.0f && t.py <= 246.0f){
                        elevPanelOpen = false;
             // bottom bar
                    }
                }
            }
        }
 else if(shopOpen){
            // Lift Shop menu: tap a row to buy the item / pick a bought ink
            if(!nearLiftShop()){
 shopOpen = false;
 }
   // walked away from the counter
            if(kDown & KEY_START){
 shopOpen = false;
 }
            if(kDown & KEY_UP)   shopSel = (shopSel + SHOP_ITEMS - 1) % SHOP_ITEMS;
            if(kDown & KEY_DOWN) shopSel = (shopSel + 1) % SHOP_ITEMS;
            if(kDown & KEY_A)    shopTap(shopSel);
            if(hidKeysDown() & KEY_TOUCH){
                touchPosition t;
                hidTouchRead(&t);
                if(t.px >= 284.0f && t.px <= 320.0f && t.py >= 2.0f && t.py <= 32.0f){
                    shopOpen = false;
                }
 else if(t.px >= 12.0f && t.px <= 308.0f && t.py >= 40.0f && t.py <= 40.0f + SHOP_ITEMS * 23.0f){
                    int idx = (int)((t.py - 40.0f) / 23.0f);
                    if(idx >= 0 && idx < SHOP_ITEMS){
                        shopSel = idx;
                        shopTap(idx);
                    }
                }
            }
        }
 else {
            if(kDown & KEY_START) break;
            if(kDown & KEY_SELECT) tryTalk();
        }
        }
 // end loading freeze (input)        
C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C2D_SceneBegin(top);
        C2D_TargetClear(top, (currentMap == BDAY_MAP) ? C2D_Color32(0x9E, 0xD2, 0xF2, 0xFF)
                                                      : C2D_Color32(0x20, 0x20, 0x20, 0xFF));
        int i;
        for(i = 0;
 i < faceCount;
 i++)
            drawFaceQuad(&faces[i]);
        if(loadT <= 0.0f && !watchOpen && !shopOpen) drawWorldOverlay();
        if(loadT > 0.0f){
            drawLoadingOverlay();
   // "GOING TO ..." over the frozen world
        }
 else if(watchOpen){
            // the games menu now lives on the bottom screen; the world on top
            // is just slightly dimmed so it stays visible
            C2D_DrawRectSolid(0.0f, 0.0f, 0.4f, 400.0f, 240.0f, C2D_Color32(0x08,0x08,0x08,0x60));
        }
        // guide subtitles: while the tutorial bot is speaking (or the obby
        // lava toast), show the line as a caption at the bottom of the top screen
        if(loadT <= 0.0f && botMsg[0] &&
           ((firstRunPending && guideSpeaking) ||
            ((currentMap == OBBY_MAP || currentMap == ELEV_MAP || currentMap == BDAY_MAP || currentMap == RC_MAP) && botMsgTimer > 0.0f))){
            C2D_DrawRectSolid(0.0f, 192.0f, 0.4f, 400.0f, 40.0f, C2D_Color32(0x00, 0x00, 0x00, 0xC0));
            drawText(botMsg, 200.0f, 200.0f, 0.7f, clrWhite, true);
        }
        drawGameHud(bottom);
        C3D_FrameEnd(0);
    }
    musicStopAll();
     // stop the in-game track when returning to the menu
    musicPlayMenu();
    // menu music keeps playing on the menu screen
}
// paintball arena: a dedicated open map with cover walls. The player spawns
// at the green point (bottom of the plan), bots at the red point (top).
static void addPaintballArena(void)
{
    // grass floor: a big open field (60x60 so the sky and trees are visible)
    addSolidProp(0.0f, 0.0f, 60.0f, 0.2f, 60.0f, 0x4E8A3AFF);
    // perimeter walls (keep the player inside; low so you can see the sky)
    addSolidProp(0.0f, -30.4f, 60.4f, 2.2f, 0.8f, 0x8A8A8AFF);
    addSolidProp(0.0f,  30.4f, 60.4f, 2.2f, 0.8f, 0x8A8A8AFF);
    addSolidProp(-30.4f, 0.0f, 0.8f, 2.2f, 60.4f, 0x8A8A8AFF);
    addSolidProp( 30.4f, 0.0f, 0.8f, 2.2f, 60.4f, 0x8A8A8AFF);
    // cover walls criss-crossing the arena (like the black shapes on the plan)
    addSolidProp(-8.0f, -6.0f, 6.0f, 1.6f, 0.6f, 0x6B4A2BFF);
    addSolidProp( 8.0f, -6.0f, 6.0f, 1.6f, 0.6f, 0x6B4A2BFF);
    addSolidProp( 0.0f,  2.0f, 0.6f, 1.6f, 8.0f, 0x6B4A2BFF);
    addSolidProp(-10.0f, 8.0f, 5.0f, 1.6f, 0.6f, 0x6B4A2BFF);
    addSolidProp( 10.0f, 8.0f, 5.0f, 1.6f, 0.6f, 0x6B4A2BFF);
    // a little nature to make it pretty: grass tufts + a few trees/bushes
    // around the field edge (they do not block the player, just decor)
    int i;
    for(i = 0;
 i < 60;
 i++){
        float x = -28.0f + (float)((hash2(211 + i*5, PB_MAP) % 4600) / 100.0f);
        float z = -28.0f + (float)((hash2(223 + i*9, PB_MAP) % 4600) / 100.0f);
        float r = 0.10f + (float)((hash2(233 + i*13, PB_MAP) % 8) / 100.0f);
        addGrassTuft(x, z, r, 0x3E8E3EFF);
    }
    for(i = 0;
 i < 10;
 i++){
        // trees along the outer ring (ring radius ~26-29)
        float a = (float)(hash2(11 + i*7, PB_MAP) % 6283) / 1000.0f;
        float rr = 26.0f + (float)(hash2(31 + i*13, PB_MAP) % 400) / 100.0f;
        float x = cosf(a)*rr, z = sinf(a)*rr;
        float h = 2.0f + (float)(hash2(29 + i*17, PB_MAP) % 12) / 10.0f;
        float w = 1.5f + (float)(hash2(43 + i*19, PB_MAP) % 10) / 10.0f;
        addBoxProp(x, z, w, w*0.8f, w, 0x2E7D32FF);
   // dark leaf
        addBoxProp(x, z, w*0.7f, w*0.55f, w*0.7f, 0x4E9E3EFF);
 // light leaf
    }
    for(i = 0;
 i < 12;
 i++){
        float a = (float)(hash2(71 + i*5, PB_MAP) % 6283) / 1000.0f;
        float rr = 24.0f + (float)(hash2(83 + i*11, PB_MAP) % 500) / 100.0f;
        float x = cosf(a)*rr, z = sinf(a)*rr;
        float s = 0.5f + (float)(hash2(97 + i*7, PB_MAP) % 8) / 10.0f;
        addBoxProp(x, z, s, s*0.7f, s, 0x3D7A3DFF);
    // bushes
    }
}
// dodgeball gym: a large indoor court with wooden floor, perimeter walls
// and raised spectator stands on both long sides. The layout mirrors the
// collider boxes in collidePlayer (DB_WALLS/DB_STANDS).
static void addDodgeballGym(void){
    // court floor: polished wood, reaching the perimeter walls (no gaps)
    addSolidProp(0.0f, 0.0f, 40.4f, 0.2f, 40.4f, 0xC08A44FF);
    // ceiling: a flat panel on top of the perimeter walls (h=4)
    Prop ceil = {
 0.0f, 0.0f, 40.4f, 40.4f, 0.2f, 4.0f, 0xDADAE0FF, false }
;
    addPlaceProp(&ceil);
    // court markings: centre line + the two boundary lines (flat strips)
    addSolidProp(0.0f, 0.0f, 0.12f, 0.06f, 40.0f, 0xE8E4DCFF);
    addSolidProp(0.0f, -12.0f, 36.0f, 0.08f, 0.3f, 0xFFFFFFC8);
    addSolidProp(0.0f,  12.0f, 36.0f, 0.08f, 0.3f, 0xFFFFFFC8);
    // perimeter walls around the whole gym
    addSolidProp(0.0f, -20.4f, 40.4f, 4.0f, 0.8f, 0x9A9AA2FF);
    addSolidProp(0.0f,  20.4f, 40.4f, 4.0f, 0.8f, 0x9A9AA2FF);
    addSolidProp(-20.4f, 0.0f, 0.8f, 4.0f, 40.4f, 0x9A9AA2FF);
    addSolidProp( 20.4f, 0.0f, 0.8f, 4.0f, 40.4f, 0x9A9AA2FF);
    // spectator stands: stepped bleachers in the two far corners (decorative,    
// the player stays on the court thanks to the colliders)    
static const struct {
 float x, z, w, h, d;
 u32 col;
 }
 stands[] = {
        {
 -14.0f, -14.5f, 6.0f, 1.4f, 3.0f, 0x6B6B72FF }
, // left corner, two tiers        
{
 -14.0f, -17.5f, 6.0f, 2.6f, 3.0f, 0x8A8A92FF }
,        {
  14.0f, -14.5f, 6.0f, 1.4f, 3.0f, 0x6B6B72FF }
, // right corner, two tiers        
{
  14.0f, -17.5f, 6.0f, 2.6f, 3.0f, 0x8A8A92FF }
,    }
;
    int si;
    for(si = 0;
 si < 4;
 si++)
        addSolidProp(stands[si].x, stands[si].z, stands[si].w, stands[si].h, stands[si].d, stands[si].col);
}
// paintball game: enter from the watch menu. Dedicated arena with green
// (player) and red (bots) spawn points, cover walls, paint splats on hit.
static void startPaintball(C3D_RenderTarget* top, C3D_RenderTarget* bottom)
{
    (void)top;
 (void)bottom;
    pbActive = true;
    pbSplatCount = 0;
    pbBulletCount = 0;
    pbHitFlash = 0.0f;
    pbFireCd = 0.0f;
    pbPlayerHits = 0;
    pbBotHits = 0;
    penHeld = false;
    // no pen while paintballing
    currentMap = PB_MAP;
    // player spawn (green point on the plan)
    cam.pos.x = 0.0f;
 cam.pos.z = -14.0f;
    cam.yaw = 0.0f;
 cam.pitch = 0.0f;
    cam.pos.y = mapEyeY();
 cam.vy = 0.0f;
 cam.grounded = true;
    // red team bots spawn at the red point (top of the plan)    
initBots();
    {
        int i;
        for(i = 0;
 i < MAX_BOTS;
 i++) bots[i].map = 0;
   // hide old bots
        int n = 0;
        if(n < MAX_BOTS){
 bots[n].map = PB_MAP;
 strncpy(bots[n].name, "RED TEAM", 15);
            bots[n].pos.x = -3.0f;
 bots[n].pos.z = 14.0f;
 bots[n].speed = 1.0f;
            bots[n].target.x = -0.0f;
 bots[n].target.z = 6.0f;
 bots[n].bound = 8.0f;
 n++;
 }
        if(n < MAX_BOTS){
 bots[n].map = PB_MAP;
 strncpy(bots[n].name, "RED TM2", 15);
            bots[n].pos.x = 3.0f;
 bots[n].pos.z = 13.0f;
 bots[n].speed = 0.9f;
            bots[n].target.x = 2.0f;
 bots[n].target.z = 5.0f;
 bots[n].bound = 8.0f;
 n++;
 }
        // remember each bot's birth point so a hit teleports it back
        for(i = 0;
 i < MAX_BOTS;
 i++){
            if(bots[i].map == PB_MAP){
                bots[i].spawn = bots[i].pos;
                bots[i].fireCd = 1.2f;
            }
        }
        (void)n;
    }
    // join sound: play the embedded recroomjoinroom sample once on the game channel    
playJoinSound();
// run the paintball loop until the player leaves (START or SELECT)    
while(aptMainLoop()){
        hidScanInput();
        u32 kDown = hidKeysDown();
        if(kDown & KEY_START) break;
          // back to the watch menu        
if(kDown & KEY_SELECT) break;
        updatePlayer(1.0f/60.0f);
        updateHands();
        updateBots(1.0f/60.0f);
        updateCameraBasis();
        buildWorldFaces();
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C2D_SceneBegin(top);
        // open-air arena: clear the screen to sky blue
        C2D_TargetClear(top, C2D_Color32(0x7E, 0xC8, 0xE8, 0xFF));
        int i;
        for(i = 0;
 i < faceCount;
 i++)
            drawFaceQuad(&faces[i]);
        // paintball HUD: ammo feel + instructions (top screen corners)
        C2D_DrawRectSolid(0.0f, 0.0f, 0.5f, 400.0f, 20.0f, C2D_Color32(0x00,0x00,0x00,0x80));
        drawText("PAINTBALL  [R] FIRE  [START] EXIT", 200.0f, 4.0f, 0.6f, clrWhite, true);
        {
            char sc[32];
            snprintf(sc, sizeof(sc), "BLUE %d - %d RED", pbBotHits, pbPlayerHits);
            drawText(sc, 200.0f, 226.0f, 0.8f, clrWhite, true);
        }
        if(pbHitFlash > 0.0f)
            C2D_DrawRectSolid(0.0f, 0.0f, 0.6f, 400.0f, 240.0f, C2D_Color32(0xF2,0x4A,0x4A,0x30));
        drawGameHud(bottom);
        C3D_FrameEnd(0);
    }
    pbActive = false;
    penHeld = false;
    // back to the dorm room
    currentMap = 0;
    cam.pos.x = 0.0f;
 cam.pos.z = 1.0f;
    cam.yaw = 3.14159f;
 cam.pitch = 0.0f;
    cam.pos.y = mapEyeY();
 cam.vy = 0.0f;
 cam.grounded = true;
}
// ---------------- backrooms tag ("догонялки") ----------------
// Player + 4 bots in the backrooms maze. One of them is IT (the seeker):
// touching another participant passes IT on. Bots walk the maze on the
// BR_NAV grid: a breadth-first distance field is rebuilt a few times a second;
// runners step to the neighbour with the LARGER distance (flee) and the
// seeker to the neighbour with the SMALLER distance (chase).
static float tagCool = 0.0f;
        // seconds left before another tag is allowed
static float tagNavT = 0.0f;
        // countdown to the next distance-field rebuild
static char  tagMsg[32];
            // flash message ("YOU ARE IT!" etc.)
static float tagMsgT = 0.0f;
        // how long the flash message is shown
#define TAG_PATH 16
static unsigned short tagPath[TAG_BOTS][TAG_PATH];
  // cell waypoints per bot
static unsigned char  tagPathLen[TAG_BOTS];
static int            tagPathPos[TAG_BOTS];
#define BR_NAV_N (BR_NAV_W * BR_NAV_H)
static unsigned short brDist[BR_NAV_N];
   // BFS distance field; 0xFFFF = no path
static unsigned short brQueue[BR_NAV_N];
static int brCellAt(float x, float z){
    int c = (int)floorf((x - BR_NAV_X0) / BR_NAV_CELL);
    int r = (int)floorf((z - BR_NAV_Z0) / BR_NAV_CELL);
    if(c < 0) c = 0;
    if(c >= BR_NAV_W) c = BR_NAV_W - 1;
    if(r < 0) r = 0;
    if(r >= BR_NAV_H) r = BR_NAV_H - 1;
    return r * BR_NAV_W + c;
}
static void brBfsFrom(int start){
    int i;
    for(i = 0;
 i < BR_NAV_N;
 i++) brDist[i] = 0xFFFF;
    if(start < 0 || start >= BR_NAV_N || !BR_NAV[start / BR_NAV_W][start % BR_NAV_W]) return;
    int head = 0, tail = 0;
    brDist[start] = 0;
    brQueue[tail++] = (unsigned short)start;
    while(head < tail){
        int cur = brQueue[head++];
        int r = cur / BR_NAV_W, c = cur % BR_NAV_W;
        unsigned short nd = (unsigned short)(brDist[cur] + 1);
        if(r > 0){
 int n = cur - BR_NAV_W;
 if(BR_NAV[r-1][c] && brDist[n] == 0xFFFF){
 brDist[n] = nd;
 brQueue[tail++] = (unsigned short)n;
 }
 }
        if(r < BR_NAV_H - 1){
 int n = cur + BR_NAV_W;
 if(BR_NAV[r+1][c] && brDist[n] == 0xFFFF){
 brDist[n] = nd;
 brQueue[tail++] = (unsigned short)n;
 }
 }
        if(c > 0){
 int n = cur - 1;
 if(BR_NAV[r][c-1] && brDist[n] == 0xFFFF){
 brDist[n] = nd;
 brQueue[tail++] = (unsigned short)n;
 }
 }
        if(c < BR_NAV_W - 1){
 int n = cur + 1;
 if(BR_NAV[r][c+1] && brDist[n] == 0xFFFF){
 brDist[n] = nd;
 brQueue[tail++] = (unsigned short)n;
 }
 }
    }
}
// build a cell path from startCell following the current brDist field:
//   seek=true  -> always step to the strictly closer neighbour (chase)
//   seek=false -> always step to the strictly farther neighbour (flee)
// Stops when no such neighbour exists (dead end / target reached) or at maxN.
static int brBuildPath(int startCell, bool seek, unsigned short* out, int maxN)
{
    int n = 0, prev = -1, cur = startCell;
    while(n < maxN){
        int r = cur / BR_NAV_W, c = cur % BR_NAV_W;
        int nb[4], m = 0, k;
        if(r > 0) nb[m++] = cur - BR_NAV_W;
        if(r < BR_NAV_H - 1) nb[m++] = cur + BR_NAV_W;
        if(c > 0) nb[m++] = cur - 1;
        if(c < BR_NAV_W - 1) nb[m++] = cur + 1;
        int best = -1;
        for(k = 0;
 k < m;
 k++){
            int q = nb[k];
            if(q == prev) continue;
            if(!BR_NAV[q / BR_NAV_W][q % BR_NAV_W]) continue;
            if(brDist[q] == 0xFFFF) continue;
            if(best < 0) best = q;
            else if(seek ? (brDist[q] < brDist[best]) : (brDist[q] > brDist[best])) best = q;
        }
        if(best < 0) break;
        if(seek ? (brDist[best] >= brDist[cur]) : (brDist[best] <= brDist[cur])) break;
        out[n++] = (unsigned short)best;
        prev = cur;
        cur = best;
    }
    return n;
}
// rebuild the walking paths: runners flee from the seeker, the seeker bot
// chases its nearest runner (the player or another bot).
static void tagRefreshNav(void)
{
    int i;
    float sx, sz;
    if(tagIt == 4){
 sx = cam.pos.x;
 sz = cam.pos.z;
 }
    else {
 sx = bots[tagIt].pos.x;
 sz = bots[tagIt].pos.z;
 }
    // field from the seeker: every runner runs away from it
    brBfsFrom(brCellAt(sx, sz));
    for(i = 0;
 i < TAG_BOTS;
 i++){
        if(i == tagIt) continue;
        int cell = brCellAt(bots[i].pos.x, bots[i].pos.z);
        tagPathLen[i] = (unsigned char)brBuildPath(cell, false, tagPath[i], TAG_PATH);
        tagPathPos[i] = 0;
    }
    // seeker bot: find the nearest runner, then path towards it
    if(tagIt >= 0 && tagIt < TAG_BOTS){
        int best = 4;
        float bd = (cam.pos.x - sx)*(cam.pos.x - sx) + (cam.pos.z - sz)*(cam.pos.z - sz);
        for(i = 0;
 i < TAG_BOTS;
 i++){
            if(i == tagIt) continue;
            float ex = bots[i].pos.x - sx, ez = bots[i].pos.z - sz;
            float e2 = ex*ex + ez*ez;
            if(e2 < bd){
 bd = e2;
 best = i;
 }
        }
        float tx = (best == 4) ? cam.pos.x : bots[best].pos.x;
        float tz = (best == 4) ? cam.pos.z : bots[best].pos.z;
        brBfsFrom(brCellAt(tx, tz));
        tagPathLen[tagIt] = (unsigned char)brBuildPath(brCellAt(sx, sz), true, tagPath[tagIt], TAG_PATH);
        tagPathPos[tagIt] = 0;
    }
}
// one tag frame: walk the bots along their cell paths (waypoint centres are
// walkable, so no wall clipping), face the walking direction, transfer IT.
static void tagUpdate(float dt)
{
    int i;
    if(tagCool > 0.0f) tagCool -= dt;
    if(tagMsgT > 0.0f) tagMsgT -= dt;
    tagNavT -= dt;
    if(tagNavT <= 0.0f){
 tagNavT = 0.25f;
 tagRefreshNav();
 }
    for(i = 0;
 i < TAG_BOTS;
 i++){
        Bot* b = &bots[i];
        if(tagPathPos[i] >= tagPathLen[i]) continue;
        int cell = tagPath[i][tagPathPos[i]];
        float tx = BR_NAV_X0 + ((cell % BR_NAV_W) + 0.5f) * BR_NAV_CELL;
        float tz = BR_NAV_Z0 + ((cell / BR_NAV_W) + 0.5f) * BR_NAV_CELL;
        float dx2 = tx - b->pos.x, dz2 = tz - b->pos.z;
        float dd = sqrtf(dx2*dx2 + dz2*dz2);
        float sp = (i == tagIt) ? 5.2f : 4.2f;
        float step = sp * dt;
        if(dd <= step + 0.02f){
            b->pos.x = tx;
 b->pos.z = tz;
            tagPathPos[i]++;
        }
 else {
            b->pos.x += dx2 / dd * step;
            b->pos.z += dz2 / dd * step;
        }
        b->pos.y = 0.0f;
        // drawBot faces (target - pos): look where we walk
        b->target.x = b->pos.x + dx2;
        b->target.z = b->pos.z + dz2;
    }
    // IT transfer: the seeker touching a runner makes the runner IT
    if(tagCool <= 0.0f){
        if(tagIt == 4){
            for(i = 0;
 i < TAG_BOTS;
 i++){
                float ddx = bots[i].pos.x - cam.pos.x, ddz = bots[i].pos.z - cam.pos.z;
                if(ddx*ddx + ddz*ddz < 0.85f*0.85f){
                    tagIt = i;
                    tagCool = 1.6f;
                    snprintf(tagMsg, sizeof(tagMsg), "%s IS IT!", bots[i].name);
                    tagMsgT = 1.8f;
                    break;
                }
            }
        }
 else {
            Bot* s = &bots[tagIt];
            float ddx = cam.pos.x - s->pos.x, ddz = cam.pos.z - s->pos.z;
            if(ddx*ddx + ddz*ddz < 0.85f*0.85f){
                tagIt = 4;
                tagCool = 1.6f;
                snprintf(tagMsg, sizeof(tagMsg), "YOU ARE IT!");
                tagMsgT = 1.8f;
            }
 else {
                for(i = 0;
 i < TAG_BOTS;
 i++){
                    if(i == tagIt) continue;
                    float ex = bots[i].pos.x - s->pos.x, ez = bots[i].pos.z - s->pos.z;
                    if(ex*ex + ez*ez < 0.8f*0.8f){
                        tagIt = i;
                        tagCool = 1.6f;
                        snprintf(tagMsg, sizeof(tagMsg), "%s IS IT!", bots[i].name);
                        tagMsgT = 1.8f;
                        break;
                    }
                }
            }
        }
    }
}
// backrooms tag: enter from the watch menu ("BACKROOMS TAG" card).
static void startBackroomsTag(C3D_RenderTarget* top, C3D_RenderTarget* bottom){
    (void)top;
 (void)bottom;
    tagActive = true;
    penHeld = false;
    currentMap = BR_MAP;
    // player spawns at the maze centre    
cam.pos.x = BR_SPAWN_X;
 cam.pos.z = BR_SPAWN_Z;
    cam.yaw = 0.0f;
 cam.pitch = 0.0f;
    cam.pos.y = mapEyeY();
 cam.vy = 0.0f;
 cam.grounded = true;
    initBots();
    {
        static const char* const nm[TAG_BOTS] = {
 "GREEN", "BLUE", "RED", "PINK" }
;
        int i;
        for(i = 0;
 i < MAX_BOTS;
 i++) bots[i].map = -1;
   // hide all other bots
        for(i = 0;
 i < TAG_BOTS;
 i++){
            Bot* b = &bots[i];
            b->map = BR_MAP;
            strncpy(b->name, nm[i], 15);
            b->pos.x = BR_BOT_SPOT_X[i];
 b->pos.z = BR_BOT_SPOT_Z[i];
 b->pos.y = 0.0f;
            b->target.x = b->pos.x + 1.0f;
 b->target.z = b->pos.z;
            b->speed = 4.1f;
        }
        tagIt = 0;
                 // GREEN starts as the seeker
        tagCool = 1.0f;
        tagMsg[0] = 0;
 tagMsgT = 0.0f;
        tagNavT = 0.0f;
            // force a nav refresh on the first frame
        for(i = 0;
 i < TAG_BOTS;
 i++){
 tagPathLen[i] = 0;
 tagPathPos[i] = 0;
 }
    }
    playJoinSound();
    while(aptMainLoop()){
        hidScanInput();
        u32 kDown = hidKeysDown();
        if(kDown & KEY_START) break;
          // back to the watch menu        
if(kDown & KEY_SELECT) break;
        gameTime += 1.0f/60.0f;
        updatePlayer(1.0f/60.0f);
        updateHands();
        tagUpdate(1.0f/60.0f);
        updateCameraBasis();
        buildWorldFaces();
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C2D_SceneBegin(top);
        C2D_TargetClear(top, C2D_Color32(0x20,0x20,0x20,0xFF));
        int i;
        for(i = 0;
 i < faceCount;
 i++)
            drawFaceQuad(&faces[i]);
        // tag HUD: mode line, who-is-IT line, flash message        
C2D_DrawRectSolid(0.0f, 0.0f, 0.5f, 400.0f, 20.0f, C2D_Color32(0x00,0x00,0x00,0x80));
        drawText("BACKROOMS TAG  [START] EXIT", 200.0f, 4.0f, 0.6f, clrWhite, true);
        {
            char who[40];
            if(tagIt == 4) snprintf(who, sizeof(who), "YOU ARE IT! Tag someone!");
            else snprintf(who, sizeof(who), "%s IS IT! Run!", bots[tagIt].name);
            drawText(who, 200.0f, 226.0f, 0.8f, clrWhite, true);
        }
        if(tagMsgT > 0.0f && tagMsg[0])
            drawText(tagMsg, 200.0f, 110.0f, 1.4f, clrWhite, true);
        drawGameHud(bottom);
        C3D_FrameEnd(0);
    }
    tagActive = false;
    penHeld = false;
    // back to the dorm room    
currentMap = 0;
    cam.pos.x = 0.0f;
 cam.pos.z = 1.0f;
    cam.yaw = 3.14159f;
 cam.pitch = 0.0f;
    cam.pos.y = mapEyeY();
 cam.vy = 0.0f;
 cam.grounded = true;
}
// dodgeball game: enter from the watch menu. A school-style gym with
// spectator stands; the player and three bots throw balls at each other.
static void startDodgeball(C3D_RenderTarget* top, C3D_RenderTarget* bottom){
    (void)top;
 (void)bottom;
    dbActive = true;
    dbBallCount = 0;
    dbThrowCd = 0.0f;
    dbHitFlash = 0.0f;
    dbPlayerScore = 0;
    dbBotScore = 0;
    penHeld = false;
    currentMap = DB_MAP;
    // player spawn on the near half of the court    
cam.pos.x = 0.0f;
 cam.pos.z = -10.0f;
    cam.yaw = 0.0f;
 cam.pitch = 0.0f;
    cam.pos.y = mapEyeY();
 cam.vy = 0.0f;
 cam.grounded = true;
    // enemy bots on the far half of the court    
initBots();
    {
        int i;
        for(i = 0;
 i < MAX_BOTS;
 i++) bots[i].map = 0;
   // hide old bots        
int n = 0;
        if(n < MAX_BOTS){
 bots[n].map = DB_MAP;
 strncpy(bots[n].name, "BLUE BALL", 15);
            bots[n].pos.x = -3.0f;
 bots[n].pos.z = 8.0f;
 bots[n].speed = 0.9f;
            bots[n].target.x = -1.0f;
 bots[n].target.z = 5.0f;
 bots[n].bound = 6.0f;
 n++;
 }
        if(n < MAX_BOTS){
 bots[n].map = DB_MAP;
 strncpy(bots[n].name, "BLUE TM2", 15);
            bots[n].pos.x = 0.0f;
 bots[n].pos.z = 9.0f;
 bots[n].speed = 1.0f;
            bots[n].target.x = 1.0f;
 bots[n].target.z = 6.0f;
 bots[n].bound = 6.0f;
 n++;
 }
        if(n < MAX_BOTS){
 bots[n].map = DB_MAP;
 strncpy(bots[n].name, "BLUE TM3", 15);
            bots[n].pos.x = 3.0f;
 bots[n].pos.z = 8.0f;
 bots[n].speed = 0.8f;
            bots[n].target.x = 2.0f;
 bots[n].target.z = 5.0f;
 bots[n].bound = 6.0f;
 n++;
 }
        for(i = 0;
 i < MAX_BOTS;
 i++){
            if(bots[i].map == DB_MAP) bots[i].fireCd = 1.2f;
   // first throw soon
        }
        (void)n;
    }
    playJoinSound();
// run the dodgeball loop until the player leaves (START or SELECT)    
while(aptMainLoop()){
        hidScanInput();
        u32 kDown = hidKeysDown();
        if(kDown & KEY_START) break;
          // back to the watch menu        
if(kDown & KEY_SELECT) break;
        updatePlayer(1.0f/60.0f);
        updateHands();
        updateBots(1.0f/60.0f);
        updateCameraBasis();
        buildWorldFaces();
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C2D_SceneBegin(top);
        C2D_TargetClear(top, C2D_Color32(0x20,0x20,0x20,0xFF));
        int i;
        for(i = 0;
 i < faceCount;
 i++)
            drawFaceQuad(&faces[i]);
        // dodgeball HUD: instructions + score board (top screen corners)
        C2D_DrawRectSolid(0.0f, 0.0f, 0.5f, 400.0f, 20.0f, C2D_Color32(0x00,0x00,0x00,0x80));
        drawText("DODGEBALL  [R] THROW  [START] EXIT", 200.0f, 4.0f, 0.6f, clrWhite, true);
        {
            char sc[32];
            snprintf(sc, sizeof(sc), "YOU %d - %d BOTS", dbPlayerScore, dbBotScore);
            drawText(sc, 200.0f, 226.0f, 0.8f, clrWhite, true);
        }
        if(dbHitFlash > 0.0f)            C2D_DrawRectSolid(0.0f, 0.0f, 0.6f, 400.0f, 240.0f, C2D_Color32(0xF2,0x4A,0x4A,0x30));
        drawGameHud(bottom);
        C3D_FrameEnd(0);
    }
    dbActive = false;
    penHeld = false;
    // back to the dorm room    
currentMap = 0;
    cam.pos.x = 0.0f;
 cam.pos.z = 1.0f;
    cam.yaw = 3.14159f;
 cam.pitch = 0.0f;
    cam.pos.y = mapEyeY();
 cam.vy = 0.0f;
 cam.grounded = true;
}
// create/sandbox mode: teleport into the chosen blank room with the Maker Pen
// already in hand, so you can draw in the air with the stick + R.
static void createSandbox(C3D_RenderTarget* top, C3D_RenderTarget* bottom)
{
    (void)top;
 (void)bottom;
    currentMap = CRE_MAP;
    cam.pos.x = 0.0f;
 cam.pos.z = 0.0f;
    cam.yaw = 0.0f;
 cam.pitch = 0.0f;
    cam.pos.y = mapEyeY();
 cam.vy = 0.0f;
 cam.grounded = true;
    penHeld = true;
        // pen is already in hand
    stroke.count = 0;
      // start clean
    playJoinSound();
    // run the sandbox loop until the player leaves (START or SELECT)    
while(aptMainLoop()){
        hidScanInput();
        u32 kDown = hidKeysDown();
        if(kDown & KEY_START) break;
          // back to the watch menu        
if(kDown & KEY_SELECT) break;
        // ---- touch input for the sandbox (buttons at the bottom screen):
        // PLACE  TYPE  CLEAR  AI  + a 12-colour strip (tap a colour to pick).
        if(hidKeysDown() & KEY_TOUCH){
            touchPosition t;
            hidTouchRead(&t);
            float px = t.px, py = t.py;
            // colour strip: 12 cells 16px wide starting at x=8, y=224-12
            if(py >= 212.0f && py <= 232.0f){
                int c = (int)((px - 8.0f) / 16.0f);
                if(c < 0) c = 0;
 if(c >= SAND_COLORS_COUNT) c = SAND_COLORS_COUNT - 1;
                sandCol = c;
            }
 else if(py >= 4.0f && py <= 40.0f){
                // top tool row: 4 fat touch buttons
                if(px >= 8.0f   && px <  80.0f)  sandPlaceNow = true;
   // place
                else if(px >= 84.0f && px < 156.0f) sandType = (sandType + 1) % 2;
 // cube/ball
                else if(px >= 160.0f && px < 232.0f){
 // clear
                    sandCount = 0;
                    stroke.count = 0;
                }
 else if(px >= 236.0f && px < 312.0f){
 // maker ai                    
sandAiOpen = !sandAiOpen;
                }
            }
 else if(sandAiOpen && px >= 10.0f && px <= 310.0f && py >= 90.0f && py <= 150.0f){
                // Maker AI panel (bottom screen, middle): tap left/right to pick, centre to build                
if(px >= 10.0f && px < 100.0f)                    sandPreset = (sandPreset + AI_PRESETS - 1) % AI_PRESETS;
                else if(px > 220.0f && px <= 310.0f)                    sandPreset = (sandPreset + 1) % AI_PRESETS;
                else {
                    buildSandPreset(sandPreset);
                    sandAiOpen = false;
                }
            }
        }
        // place was requested by touching the PLACE button: put a block/ball
        // where the player is looking, ~5 m ahead
        if(sandPlaceNow){
            sandPlaceNow = false;
            float cP = cosf(cam.pitch), sP = sinf(cam.pitch);
            float cY = cosf(cam.yaw),   sY = sinf(cam.yaw);
            Vec3 F = {
 sY*cP, sP, cY*cP }
;
            if(sandCount < SAND_MAX){
                SandObj* o = &sandObjs[sandCount];
                o->pos.x = cam.pos.x + F.x * 5.0f;
                o->pos.y = cam.pos.y - 1.3f + 0.3f;
 // just above the floor
                o->pos.z = cam.pos.z + F.z * 5.0f;
                o->size  = (sandType == 0) ? 0.45f : 0.35f;
                o->type  = sandType;
                o->col   = SAND_COLORS[sandCol];
                sandCount++;
                if(sandCount >= SAND_MAX) sandCount = SAND_MAX;
            }
        }
        updatePlayer(1.0f/60.0f);
        updateHands();
        updateBots(1.0f/60.0f);
        updateCameraBasis();
        buildWorldFaces();
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C2D_SceneBegin(top);
        C2D_TargetClear(top, C2D_Color32(0x20,0x20,0x20,0xFF));
        int i;
        for(i = 0;
 i < faceCount;
 i++)
            drawFaceQuad(&faces[i]);
        // top screen: just a thin instruction bar
        C2D_DrawRectSolid(0.0f, 0.0f, 0.5f, 400.0f, 20.0f, C2D_Color32(0x00,0x00,0x00,0x80));
        drawText("CREATE  tools on touch screen  R+STICK: draw", 200.0f, 4.0f, 0.5f, clrWhite, true);
        // bottom screen: the whole sandbox UI (tools + colour strip + Maker AI)
        C2D_SceneBegin(bottom);
        C2D_TargetClear(bottom, clrOrangeD);
        // top tool row (touch): PLACE / TYPE / CLEAR / AI
        C2D_DrawRectSolid(8.0f,   6.0f, 0.5f, 68.0f, 30.0f, clrOrange);
        drawText("PLACE", 42.0f, 12.0f, 0.55f, clrWhite, true);
        C2D_DrawRectSolid(84.0f,  6.0f, 0.5f, 68.0f, 30.0f, clrWhite);
        drawText(sandType == 0 ? "CUBE" : "BALL", 118.0f, 12.0f, 0.55f, clrOrange, true);
        C2D_DrawRectSolid(160.0f, 6.0f, 0.5f, 68.0f, 30.0f, C2D_Color32(0xD0,0x30,0x30,0xFF));
        drawText("CLEAR", 194.0f, 12.0f, 0.55f, clrWhite, true);
        C2D_DrawRectSolid(236.0f, 6.0f, 0.5f, 76.0f, 30.0f, sandAiOpen ? clrOrange : C2D_Color32(0x3A,0x3A,0x3A,0xFF));
        drawText("AI", 272.0f, 12.0f, 0.6f, clrWhite, true);
        if(sandAiOpen){
            // Maker AI panel (middle of the touch screen)
            C2D_DrawRectSolid(10.0f, 90.0f, 0.5f, 300.0f, 60.0f, C2D_Color32(0x2A,0x2A,0x2A,0xE0));
            drawText("MAKER AI", 160.0f, 96.0f, 0.8f, clrOrange, true);
            drawText(AI_NAMES[sandPreset], 160.0f, 116.0f, 1.2f, clrWhite, true);
            drawText("tap < or >: pick   tap centre: build", 160.0f, 136.0f, 0.5f, clrWhite, true);
        }
        // colour strip (12 swatches, 16px each)
        {
            int c;
            for(c = 0;
 c < SAND_COLORS_COUNT;
 c++){
                u32 sc = SAND_COLORS[c];
 // 0xRRGGBBAA -> citro2d colour for the swatch
                u32 cc = C2D_Color32((u8)(sc >> 24), (u8)(sc >> 16), (u8)(sc >> 8), 0xFF);
                float bx = 8.0f + c * 16.0f;
                C2D_DrawRectSolid(bx, 224.0f, 0.5f, 14.0f, 12.0f, cc);
                if(c == sandCol){
                    C2D_DrawRectSolid(bx - 1.0f, 222.0f, 0.5f, 16.0f, 16.0f, clrWhite);
                }
            }
        }
        drawText("START: back", 160.0f, 204.0f, 0.6f, clrWhite, true);
        C3D_FrameEnd(0);
    }
    penHeld = false;
    stroke.count = 0;
    // back to the dorm room    
currentMap = 0;
    cam.pos.x = 0.0f;
 cam.pos.z = 1.0f;
    cam.yaw = 3.14159f;
 cam.pitch = 0.0f;
    cam.pos.y = mapEyeY();
 cam.vy = 0.0f;
 cam.grounded = true;
}
// ================= REC ROYALE: round logic =================
static void royHurtPlayer(int dmg){
    if(royDead || royWon) return;
    royPlayerHp -= dmg;
    royHitFlash = 0.35f;
    if(royPlayerHp <= 0){
        royPlayerHp = 0;
        royDead = true;
        royDeadT = 0.0f;
        roySetMsg("YOU WERE ELIMINATED");
    }
}
static void royBotDie(int i){
    if(!royBot[i].alive) return;
    royBot[i].alive = false;
    royBotsAlive--;
    bots[i].map = -1;
    // drop its gun where it fell
    if(royBot[i].gun != ROY_NO_ITEM){
        royAddLoot(bots[i].pos.x, bots[i].pos.z, royBot[i].gun, 0.0f, 0, true);
        royBot[i].gun = ROY_NO_ITEM;
    }
    royKills++;
    if(royBotsAlive <= 0){
        royWon = true;
        roySetMsg("VICTORY! You won Rec Royale!");
    }
}
// one bot frame: run from the storm, hunt loot, shoot at the player
static void royBotAI(int index, Bot* b, float dt){
    RoyBot* rb = &royBot[index];
    if(!rb->alive) return;
    // storm: outside the circle the bot runs to the centre and loses health
    float cdx = royCx - b->pos.x, cdz = royCz - b->pos.z;
    float cd = sqrtf(cdx*cdx + cdz*cdz);
    float rad = royRadius();
    if(cd > rad - 0.5f){
        if(cd > 0.01f){
            float step = 5.2f * dt;
            b->pos.x += cdx / cd * step;
            b->pos.z += cdz / cd * step;
            b->target.x = royCx;
            b->target.z = royCz;
        }
        rb->tp -= dt;
        if(rb->tp <= 0.0f){
            rb->tp = 0.5f;
            rb->hp -= 3;
            if(rb->hp <= 0){ royBotDie(index); return; }
        }
    }
    if(rb->tp > -100.0f && cd <= rad - 0.5f) rb->tp = 0.0f;
    // loot: unarmed bots run to the nearest card and pick it up
    if(rb->gun == ROY_NO_ITEM || rb->ammo <= 0){
        int li, best = -1;
        float bd = 22.0f * 22.0f;
        for(li = 0; li < royLootCount; li++){
            RoyLoot* lt = &royLoot[li];
            if(lt->taken || lt->item == ROY_ITEMS - 1) continue;
            float dx = lt->x - b->pos.x, dz = lt->z - b->pos.z;
            float d2 = dx*dx + dz*dz;
            if(d2 < bd){ bd = d2; best = li; }
        }
        if(best >= 0){
            RoyLoot* lt = &royLoot[best];
            if(bd < 1.4f * 1.4f){
                lt->taken = true;
                rb->gun = lt->item;
                rb->ammo = ROY_MAG[lt->item] * 3;
                b->pause = 0.0f;
            }
            else {
                b->target.x = lt->x;
                b->target.z = lt->z;
                b->pause = 0.0f;
            }
        }
    }
    else if(rb->ammo <= 0 && rb->gun != ROY_NO_ITEM){
        // empty gun: try to grab ammo cards
        int li;
        for(li = 0; li < royLootCount; li++){
            RoyLoot* lt = &royLoot[li];
            if(lt->taken || lt->item != ROY_ITEMS - 1) continue;
            float dx = lt->x - b->pos.x, dz = lt->z - b->pos.z;
            if(dx*dx + dz*dz < 1.4f * 1.4f){
                lt->taken = true;
                rb->ammo += (int)lt->ammo;
                if(rb->ammo > ROY_AMMO_CAP) rb->ammo = ROY_AMMO_CAP;
            }
        }
    }
    // shooting the player from range
    if(rb->gun != ROY_NO_ITEM && rb->ammo > 0 && !royDead && !royWon){
        rb->cd -= dt;
        float px = cam.pos.x - b->pos.x, pz = cam.pos.z - b->pos.z;
        float pd2 = px*px + pz*pz;
        if(rb->cd <= 0.0f && pd2 < 20.0f * 20.0f){
            rb->cd = 1.7f + (float)(index & 3) * 0.5f + (float)(hash2((int)(gameTime * 13.0f) + index, 3) % 500) / 1000.0f;
            rb->ammo--;
            float dist = sqrtf(pd2);
            float chance = 0.35f - dist * 0.010f;
            if(chance < 0.10f) chance = 0.10f;
            float roll = (float)(hash2((int)(gameTime * 1000.0f) + index * 7, 5 + index) % 1000) / 1000.0f;
            int bdmg = ROY_DMG[rb->gun] / 2;
            if(bdmg < 5) bdmg = 5;
            if(roll < chance) royHurtPlayer(bdmg);
        }
    }
}
// hand the player the look stored in a chest and remember it
static void royOpenChest(int ci){
    if(ci < 0 || ci >= ROY_CHESTS) return;
    const RoyLook* L = &ROY_LOOKS[ci];
    custIdx[0] = L->skin; custIdx[1] = L->shirt; custIdx[2] = L->hair;
    custIdx[3] = L->hat; custIdx[4] = L->scarf; custIdx[5] = L->scarf;
    hatStyle = L->hatStyle; scarfStyle = L->scarfStyle;
    saveCustom();
    royChest[ci].broken = true;
    roySetMsg(L->name);
}
// player frame: storm shrink + damage, item pickup, firing
static void royUpdate(float dt){
    int i;
    u32 held = hidKeysHeld();
    if(royDead){
        royDeadT += dt;
        return;
    }
    if(royWon) return;
    if(royHitFlash > 0.0f){ royHitFlash -= dt; if(royHitFlash < 0.0f) royHitFlash = 0.0f; }
    if(royBoltCd > 0.0f) royBoltCd -= dt;
    if(royPickCd > 0.0f) royPickCd -= dt;
    if(royMsgT > 0.0f) royMsgT -= dt;
    if(royRecoil > 0.0f){ royRecoil -= dt * 7.0f; if(royRecoil < 0.0f) royRecoil = 0.0f; }
    if(royFlashT > 0.0f) royFlashT -= dt;
    if(royTrailT > 0.0f) royTrailT -= dt;
    if(royHitMarkT > 0.0f) royHitMarkT -= dt;
    royT += dt;
    float rad = royRadius();
    // storm damage outside the safe circle
    float dx = cam.pos.x - royCx, dz = cam.pos.z - royCz;
    if(dx*dx + dz*dz > rad * rad){
        royStormTick += dt;
        if(royStormTick >= 0.5f){ royStormTick -= 0.5f; royHurtPlayer(3); }
    }
    else royStormTick = 0.0f;
    // keep the player inside the fenced field
    float r = sqrtf(cam.pos.x * cam.pos.x + cam.pos.z * cam.pos.z);
    if(r > 46.5f){ cam.pos.x *= 46.5f / r; cam.pos.z *= 46.5f / r; }
    // pickup: nearest untaken card within reach
    int best = -1;
    float bd = 1.5f * 1.5f;
    if(royPickCd > 0.0f) bd = -1.0f;
    for(i = 0; i < royLootCount; i++){
        RoyLoot* lt = &royLoot[i];
        if(lt->taken) continue;
        float ex = lt->x - cam.pos.x, ez = lt->z - cam.pos.z;
        float d2 = ex*ex + ez*ez;
        if(d2 < bd){ bd = d2; best = i; }
    }
    if(best >= 0){
        RoyLoot* lt = &royLoot[best];
        lt->taken = true;
        if(lt->item == ROY_ITEMS - 1){
            royAmmo += (int)lt->ammo;
            if(royAmmo > ROY_AMMO_CAP) royAmmo = ROY_AMMO_CAP;
            roySetMsg("+AMMO");
        }
        else {
            if(royGun != ROY_NO_ITEM && royGun != lt->item)
                royAddLoot(cam.pos.x, cam.pos.z + 1.0f, royGun, 0.0f, 0, true);
            royGun = lt->item;
            royAmmo += lt->mag;
            if(royAmmo > ROY_AMMO_CAP) royAmmo = ROY_AMMO_CAP;
            roySetMsg(ROY_NAMES[royGun]);
        }
        royPickCd = 0.8f;
    }
    // fire: R (same key as paintball / pen)
    if((held & KEY_R) && royGun != ROY_NO_ITEM && royAmmo > 0 && royBoltCd <= 0.0f){
        royBoltCd = ROY_RATE[royGun];
        royAmmo--;
        royRecoil = 1.0f;
        royFlashT = 0.07f;
        // recoil kick: the view jumps up a little with every shot
        cam.pitch = fminf(cam.pitch + (royGun == ROY_GUN_SHOT ? 0.030f : (royGun == ROY_GUN_AK ? 0.010f : 0.016f)), 1.4f);
        float cY = gRYaw, sY = gSYaw, cP = gRPitch, sP = gSPitch;
        float fx = sY*cP, fy = sP, fz = cY*cP;
        int shots = ROY_SHOT[royGun];
        int s;
        for(s = 0; s < shots; s++){
            float dxf = fx, dyf = fy, dzf = fz;
            if(shots > 1){
                float sa = (float)(hash2(977 + s * 13, (int)(gameTime * 37.0f)) % 2001) / 1000.0f - 1.0f;
                float sb = (float)(hash2(983 + s * 17, (int)(gameTime * 41.0f)) % 2001) / 1000.0f - 1.0f;
                dxf += sa * 0.22f; dyf += sb * 0.22f;
                float dl = sqrtf(dxf*dxf + dyf*dyf + dzf*dzf);
                if(dl > 0.001f){ dxf /= dl; dyf /= dl; dzf /= dl; }
            }
            float bestT = 55.0f;
            int hit = -1;
            int bi;
            for(bi = 0; bi < MAX_BOTS; bi++){
                if(!royBot[bi].alive || bots[bi].map != ROY_MAP) continue;
                float ex = bots[bi].pos.x - cam.pos.x;
                float ey = bots[bi].pos.y + 0.95f - cam.pos.y;
                float ez = bots[bi].pos.z - cam.pos.z;
                float t = ex*dxf + ey*dyf + ez*dzf;
                if(t < 1.0f || t > bestT) continue;
                float px = cam.pos.x + dxf * t, pz = cam.pos.z + dzf * t, py = cam.pos.y + dyf * t;
                float qx = px - bots[bi].pos.x, qz = pz - bots[bi].pos.z;
                float qy = py - (bots[bi].pos.y + 0.95f);
                if(qx*qx + qz*qz < 0.55f * 0.55f && fabsf(qy) < 0.95f){ bestT = t; hit = bi; }
            }
            // tracer ribbon from just ahead of the muzzle to the hit point
            royTrailA.x = cam.pos.x + fx * 0.9f;
            royTrailA.y = cam.pos.y + fy * 0.9f - 0.06f;
            royTrailA.z = cam.pos.z + fz * 0.9f;
            if(hit >= 0){
                royTrailB.x = cam.pos.x + dxf * bestT;
                royTrailB.y = cam.pos.y + dyf * bestT;
                royTrailB.z = cam.pos.z + dzf * bestT;
            } else {
                royTrailB.x = cam.pos.x + dxf * 35.0f;
                royTrailB.y = cam.pos.y + dyf * 35.0f;
                royTrailB.z = cam.pos.z + dzf * 35.0f;
            }
            royTrailT = 0.06f;
            if(hit >= 0 && royBot[hit].alive){
                royBot[hit].hp -= ROY_DMG[royGun];
                royHitFlash = 0.12f;   // brief hit marker flash
                royHitMarkT = 0.16f;
                if(royBot[hit].hp <= 0) royBotDie(hit);
            }
            else {
                // no bot in the way: does this shot hit a closed chest?
                float hl = dxf*dxf + dzf*dzf;
                int ci;
                for(ci = 0; hl > 0.0001f && ci < ROY_CHESTS; ci++){
                    if(royChest[ci].broken) continue;
                    float qx = royChest[ci].x - cam.pos.x, qz = royChest[ci].z - cam.pos.z;
                    float t = (qx*dxf + qz*dzf) / hl;
                    if(t < 0.6f || t > 55.0f) continue;
                    float ex = cam.pos.x + dxf*t - royChest[ci].x;
                    float ez = cam.pos.z + dzf*t - royChest[ci].z;
                    if(ex*ex + ez*ez < 0.60f * 0.60f){
                        royChestHits = (royChestIdx == ci) ? royChestHits + 1 : 1;
                        royChestIdx = ci;
                        royHitMarkT = 0.16f;
                        if(royChestHits >= 2) royOpenChest(ci);
                        break;
                    }
                }
            }
        }
    }
    if(royBotsAlive <= 0 && !royWon){
        royWon = true;
        roySetMsg("VICTORY! You won Rec Royale!");
    }
}
// start / restart a round: reset the player, bots, loot and the storm clock
static void royStartRound(void){
    int i;
    royT = 0.0f;
    royCx = 0.0f;
    royCz = 0.0f;
    royBoltCd = 0.0f;
    royHitFlash = 0.0f;
    royStormTick = 0.0f;
    royPickCd = 0.0f;
    royRecoil = 0.0f;
    royFlashT = 0.0f;
    royHitMarkT = 0.0f;
    royTrailT = 0.0f;
    royPlayerHp = 100;
    royKills = 0;
    royDead = false;
    royDeadT = 0.0f;
    royWon = false;
    royMsg[0] = 0;
    royMsgT = 0.0f;
    royGun = ROY_GUN_SEMI;
    royAmmo = 24;
    royChestHits = 0;
    royChestIdx = -1;
    for(i = 0; i < ROY_CHESTS; i++) royChest[i].broken = false;
    initBots();
    for(i = 0; i < MAX_BOTS; i++){
        bots[i].map = -1;
        royBot[i].alive = false;
    }
    for(i = 0; i < 3; i++){
        Bot* b = &bots[i];
        static const char* const nm[3] = { "RED", "BLUE", "GREEN" };
        memset(b, 0, sizeof(Bot));
        b->map = ROY_MAP;
        strncpy(b->name, nm[i], 15);
        b->pos.x = ROY_START_X[i + 1];
        b->pos.z = ROY_START_Z[i + 1];
        b->pos.y = 0.0f;
        b->spawn = b->pos;
        b->target.x = ROY_SELFT_X[i];
        b->target.z = ROY_SELFT_Z[i];
        b->speed = 3.0f + (float)i * 0.25f;
        b->bound = 10.0f;
        b->pause = 0.4f + (float)i * 0.3f;
        b->fireCd = 1.0f;
        royBot[i].alive = true;
        royBot[i].hp = 100;
        royBot[i].gun = ROY_NO_ITEM;
        royBot[i].ammo = 0;
        royBot[i].tp = 0.0f;
        royBot[i].cd = 1.2f + (float)i * 0.4f;
    }
    royBotsAlive = 3;
    roySpawnLoot();
    cam.pos.x = ROY_START_X[0];
    cam.pos.z = ROY_START_Z[0];
    cam.yaw = 0.784f;
    cam.pitch = 0.0f;
    cam.pos.y = mapEyeY();
    cam.vy = 0.0f;
    cam.grounded = true;
}
// rec royale game loop: enter from the watch menu ("REC ROYALE" card).
static void startRoyale(C3D_RenderTarget* top, C3D_RenderTarget* bottom){
    (void)top;
    (void)bottom;
    royActive = true;
    penHeld = false;
    currentMap = ROY_MAP;
    royBuildMap();
    royStartRound();
    playJoinSound();
    while(aptMainLoop()){
        hidScanInput();
        u32 kDown = hidKeysDown();
        if(kDown & KEY_START) break;
        if(kDown & KEY_SELECT) break;
        gameTime += 1.0f / 60.0f;
        if((royDead && royDeadT > 3.0f) || (royWon && (kDown & KEY_A))) royStartRound();
        royUpdate(1.0f / 60.0f);
        updatePlayer(1.0f / 60.0f);
        updateHands();
        updateBots(1.0f / 60.0f);
        updateCameraBasis();
        buildWorldFaces();
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C2D_SceneBegin(top);
        C2D_TargetClear(top, C2D_Color32(0x7E, 0xC8, 0xE8, 0xFF));
        int i;
        for(i = 0; i < faceCount; i++) drawFaceQuad(&faces[i]);
        // --- top HUD ---
        C2D_DrawRectSolid(0.0f, 0.0f, 0.5f, 400.0f, 20.0f, C2D_Color32(0x00, 0x00, 0x00, 0x80));
        drawText("REC ROYALE  [R] SHOOT  [START] EXIT", 200.0f, 4.0f, 0.55f, clrWhite, true);
        {
            char hb[48];
            // health bar
            C2D_DrawRectSolid(12.0f, 26.0f, 0.5f, 120.0f, 10.0f, C2D_Color32(0x00, 0x00, 0x00, 0x90));
            float hw = 120.0f * (float)royPlayerHp / 100.0f;
            if(hw < 0.0f) hw = 0.0f;
            C2D_DrawRectSolid(12.0f, 26.0f, 0.55f, hw, 10.0f, royPlayerHp > 35 ? C2D_Color32(0x40, 0xD0, 0x50, 0xFF) : C2D_Color32(0xE8, 0x40, 0x40, 0xFF));
            drawText("HP", 138.0f, 26.0f, 0.55f, clrWhite, true);
            // gun + ammo
            if(royGun == ROY_NO_ITEM) snprintf(hb, sizeof(hb), "NO GUN - grab a card (stand on it)");
            else snprintf(hb, sizeof(hb), "%s  %d AMMO", ROY_NAMES[royGun], royAmmo);
            drawText(hb, 300.0f, 24.0f, 0.6f, clrWhite, true);
            if(royGun != ROY_NO_ITEM){
                snprintf(hb, sizeof(hb), "%d", royAmmo);
                drawText(hb, 366.0f, 204.0f, 1.25f, clrWhite, true);
            }
            // storm timer + kills/alive
            int tl = (int)(ROY_T - royT); if(tl < 0) tl = 0;
            snprintf(hb, sizeof(hb), "STORM %d:%02d  BOTS %d  KILLS %d", tl / 60, tl % 60, royBotsAlive, royKills);
            drawText(hb, 200.0f, 226.0f, 0.65f, clrWhite, true);
        }
        if(royHitFlash > 0.0f && royHitFlash > 0.2f)
            C2D_DrawRectSolid(0.0f, 0.0f, 0.6f, 400.0f, 240.0f, C2D_Color32(0xF2, 0x4A, 0x4A, 0x38));
        if(royHitMarkT > 0.0f)
            drawText("X", 200.0f, 108.0f, 1.1f, clrWhite, true);
        if(royMsgT > 0.0f && royMsg[0])
            drawText(royMsg, 200.0f, 100.0f, 1.1f, clrWhite, true);
        if(royDead){
            C2D_DrawRectSolid(0.0f, 0.0f, 0.65f, 400.0f, 240.0f, C2D_Color32(0x10, 0x00, 0x00, 0xB0));
            drawText("YOU DIED", 200.0f, 96.0f, 1.8f, C2D_Color32(0xF2, 0x4A, 0x4A, 0xFF), true);
            drawText("Redeploying...", 200.0f, 132.0f, 0.8f, clrWhite, true);
        }
        if(royWon){
            C2D_DrawRectSolid(0.0f, 0.0f, 0.65f, 400.0f, 240.0f, C2D_Color32(0x00, 0x10, 0x00, 0xA8));
            drawText("VICTORY!", 200.0f, 88.0f, 2.0f, C2D_Color32(0xF2, 0xC1, 0x4A, 0xFF), true);
            drawText("You won Rec Royale!  [A] PLAY AGAIN", 200.0f, 130.0f, 0.7f, clrWhite, true);
        }
        drawGameHud(bottom);
        C3D_FrameEnd(0);
    }
    royActive = false;
    penHeld = false;
    // back to the dorm room
    currentMap = 0;
    cam.pos.x = 0.0f;
    cam.pos.z = 1.0f;
    cam.yaw = 3.14159f;
    cam.pitch = 0.0f;
    cam.pos.y = mapEyeY();
    cam.vy = 0.0f;
    cam.grounded = true;
}
int main(void)
{
    gfxInitDefault();
    initColors();
    C3D_Init(0x800000);
 // 8 MB command buffer: ~5500 faces/frame (real room)
    C2D_Init(34000);
    // vertex buffer: up to 5500 faces * 6 verts + HUD text
    C2D_Prepare();
    C3D_RenderTarget* top    = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    C3D_RenderTarget* bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    g_textBuf = C2D_TextBufNew(256);
    loadName();
    loadAccounts();
    loadCustom();
    menuImagesInit();
    musicInit();
    musicPlayMenu();
    while(aptMainLoop()){
        hidScanInput();
        u32 kDown = hidKeysDown();
        if(kDown & KEY_START) break;
        if(menuStage == 1){
            // account picker: rows = accounts + LOGIN ACCOUNT
            int rows = accountCount + 1;
            if(kDown & KEY_DOWN) accountSel = (accountSel + 1) % rows;
            if(kDown & KEY_UP)   accountSel = (accountSel + rows - 1) % rows;
            if(kDown & KEY_B){
 menuStage = 0;
 menuSel = 0;
 }
            if(kDown & KEY_A){
                if(accountSel < accountCount){
                    strncpy(playerName, accounts[accountSel], NAME_MAX);
                    playerName[NAME_MAX] = 0;
                    saveName();
                    menuStage = 2;
                    menuSel = 0;
                }
 else if(registerScreen()){
                    int idx = accountIndexOf(playerName);
                    accountSel = (idx >= 0) ? idx : 0;
                }
            }
        }
 else {
            // stage 0 (avatar first screen) and stage 2 (old v40 menu):
            // the same two buttons PLAY (0) / LOGIN ACCOUNT (1)
            if(kDown & KEY_DOWN) menuSel = (menuSel + 1) % MENU_ENTRIES;
            if(kDown & KEY_UP)   menuSel = (menuSel + MENU_ENTRIES - 1) % MENU_ENTRIES;
            if(kDown & KEY_A){
                if(menuStage == 0){
        
            if(menuSel == 0){
                        // PLAY: account picker comes next
                        menuStage = 1;
                        int idx = accountIndexOf(playerName);
                        accountSel = (idx >= 0) ? idx : 0;
                    }
 else if(registerScreen()){
                        // LOGIN ACCOUNT: type a name, then see it in the picker
                        menuStage = 1;
                        int idx = accountIndexOf(playerName);
                        accountSel = (idx >= 0) ? idx : 0;
                    }
                }
 else {
                    if(menuSel == 0){
        
                gameLoop(top, bottom);
                    }
 else {
        
                registerScreen();
                    }
                }
            }
        }
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        drawMenu(top, bottom);
        C3D_FrameEnd(0);
    }
    C2D_TextBufDelete(g_textBuf);
    musicStopAll();
                 // stop CSND before exiting, or audio keeps
    CSND_SetPlayState(musicMenuCh, 0);
  // playing after the app closes
    CSND_SetPlayState(musicGameCh, 0);
    csndExit();
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    return 0;
}