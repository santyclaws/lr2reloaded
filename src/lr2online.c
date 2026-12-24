/*
 * LR2 Reloaded - dinput8.dll proxy mod for LEGO Racers 2 (PC, 2001, EU retail EXE
 * timestamp 0x3B77D45C / 1,400,832 bytes).
 * SPDX-License-Identifier: MIT
 * Unofficial fan project, not affiliated with or endorsed by the LEGO Group or the game's makers.
 *
 * What it does
 *  - Re-enables the game's own (hidden, never-initialised) DirectPlay 8 network
 *    mode: unhides the "2 Player -> Network" menu, initialises the transport,
 *    selects TCP/IP and lets you join a host directly by IP address.
 *  - Portable: answers the game's registry lookups itself (no installer / admin),
 *    finds the mounted LEGO Racers 2 disc, keeps saves inside the game folder.
 *  - Local 2-player split screen: optional Player 2 keys on the letter keys
 *    (no numpad needed).
 *  - Modern Windows: borderless window, widescreen + speed FOV, frame cap, movies,
 *    best graphics by default, shadows that follow each track's sun.
 *  - Extras: heroes, all cars, bots online, loose-file mods and extra tracks (mods\).
 *
 * All addresses below were found by reverse engineering the retail EXE; the mod
 * verifies the EXE bytes before patching and does nothing if they differ.
 */
#define WIN32_LEAN_AND_MEAN
#define CINTERFACE
#define COBJMACROS
#define STRSAFE_NO_DEPRECATE
#include <windows.h>
#include <objbase.h>
#include <dshow.h>
#include <shlobj.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>

#define LR2_VERSION "1.0.0"

/* ------------------------------------------------------------------ config */
static char g_dir[MAX_PATH];        /* game folder, with trailing backslash  */
static char g_ini[MAX_PATH];
static char g_log[MAX_PATH];
static char g_cdpath[MAX_PATH];
static char g_userdata[MAX_PATH];

static int  cfg_network = 0;
static int  cfg_unlock = 1;
static int  cfg_extras_mixed;   /* [Game] ExtrasMixedRacers: EXTRAS opponents = the regular crew in cars from all worlds */
volatile LONG g_texguard_hits __attribute__((used));   /* texture lookup guard hits (see stub_texlookup) */
static volatile int g_offline_speed_pm = 1000;   /* single player car speed: lr2online.ini [Game] CarSpeed, or typed in the pause menu */
static int speed_parse(const char *t);
#define TYPED_N 20
static char g_typed[TYPED_N];                   /* single player: letters typed in the pause menu (newest last) */
#define EXTRAS_PAGES 2    /* pages of 4 tracks in the EXTRAS menu */
static int g_active;     /* 1 once install() has recognised the EXE; until then nothing may touch the game */
static char g_flash[96]; static DWORD g_flash_until;   /* short confirmation shown on screen */
static int  cfg_force_finish = 0;   /* [Debug] ForceFinishAfter: seconds; 0 = off */
static int  cfg_force_who = -1;     /* [Debug] ForceFinishPlayer: network player id, -1 = all */
static int  cfg_port = 2302;
static char cfg_joinip[128] = "";
static char cfg_name[16] = "Racer";
static int  cfg_p2remap = 1;
static int  cfg_multi = 0;
static int  cfg_verbose = 0;        /* [Debug] VerboseLog: also log positions and racer memory (always on with the test harness) */
static int  cfg_portable_saves = 1;
static int  cfg_map_pick = 1;       /* [Network] HostPicksNextTrack: after a race the host picks the next track, session stays open */
static int  cfg_gfx_max = 1;        /* [Game] MaxGraphics: start with the best image quality, detail, texture compression and sound quality */
static int  cfg_volume_pct = 60;   /* [Game] StartVolume: music + effects volume at start, % of the game's own default */
static int  cfg_localport = -1;     /* -1 = automatic */
static char cfg_display[16] = "borderless";   /* borderless | windowed | fullscreen */
static int  cfg_width = 0, cfg_height = 0;    /* 0 = desktop size */
static int  cfg_fovfix = 1;
static int  cfg_fov_extra = 0;      /* [Display] FOVExtra: degrees added to the normal view width */
static int  cfg_speed_fov = 25;    /* [Display] SpeedFOV: degrees the view widens at top speed (0 = fixed FOV) */
static float g_fov_base = 90.0f, g_fov_range = 25.0f;   /* read by the game's speed-FOV code (0x44a0d1) */
static int  cfg_wx = -1, cfg_wy = -1;
static char cfg_harness[64] = "";
static char cfg_quick[64] = ""; static int cfg_qlaps, cfg_qbots, cfg_autopilot, cfg_maxrun;   /* [Debug] QuickRace / Laps / Bots */
static char g_hcmd[MAX_PATH], g_hdir[MAX_PATH];
static HWND g_gamewnd;
static void (*g_state_dump)(void);
static BYTE *g_fe; static int g_lastmenu = -999, g_until_polls;
static int net_bootstrap(void);
static int g_dbg_on, cfg_overlay_key;   /* debug overlay on / [Debug] Overlay present in the ini */
static volatile int g_shot_pending, g_launch_pending, g_lobby_return, g_lobby_goto, g_race_restart, g_rm_menu_flag; static DWORD g_lobby_goto_t; static volatile int g_netquit; static int g_saved_role = -1; static volatile LONG g_frames; static char g_shot_label[64];
static int  cfg_movies = 0;

static void logf_(const char *fmt, ...)
{
    FILE *f = fopen(g_log, "a");
    if (!f) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(f, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fputc('\n', f);
    fclose(f);
}
#define LOG(...) logf_(__VA_ARGS__)

static void load_config(void)
{
    const char *env = getenv("LR2ONLINE_INI");
    if (env && *env) {
        if (strchr(env, '\\') || strchr(env, '/')) lstrcpynA(g_ini, env, MAX_PATH);
        else snprintf(g_ini, sizeof g_ini, "%s%s", g_dir, env);
    } else {
        lstrcpyA(g_ini, g_dir); lstrcatA(g_ini, "lr2online.ini");
    }
    cfg_network        = GetPrivateProfileIntA("Network", "Enabled", 0, g_ini);
    cfg_port           = GetPrivateProfileIntA("Network", "Port", 2302, g_ini);
    cfg_map_pick       = GetPrivateProfileIntA("Network", "HostPicksNextTrack", 1, g_ini);
    cfg_localport      = GetPrivateProfileIntA("Network", "LocalPort", -1, g_ini);
    GetPrivateProfileStringA("Network", "JoinIP", "", cfg_joinip, sizeof cfg_joinip, g_ini);
    GetPrivateProfileStringA("Network", "PlayerName", "Racer", cfg_name, sizeof cfg_name, g_ini);
    cfg_p2remap        = GetPrivateProfileIntA("Keys", "Player2LetterKeys", 1, g_ini);
    cfg_multi          = GetPrivateProfileIntA("Debug", "AllowMultipleInstances", 0, g_ini);
    cfg_portable_saves = GetPrivateProfileIntA("Game", "PortableSaves", 1, g_ini);
    cfg_gfx_max = GetPrivateProfileIntA("Game", "MaxGraphics", 1, g_ini);
    cfg_volume_pct = GetPrivateProfileIntA("Game", "StartVolume", 60, g_ini);
    if (cfg_volume_pct < 0) cfg_volume_pct = 0;
    if (cfg_volume_pct > 100) cfg_volume_pct = 100;
    GetPrivateProfileStringA("Display", "Mode", "borderless", cfg_display, sizeof cfg_display, g_ini);
    cfg_width  = GetPrivateProfileIntA("Display", "Width", 0, g_ini);
    cfg_height = GetPrivateProfileIntA("Display", "Height", 0, g_ini);
    cfg_fovfix = GetPrivateProfileIntA("Display", "WidescreenFOV", 1, g_ini);
    cfg_speed_fov = GetPrivateProfileIntA("Display", "SpeedFOV", 25, g_ini);
    cfg_fov_extra = GetPrivateProfileIntA("Display", "FOVExtra", 0, g_ini);
    if (cfg_fov_extra < -20) cfg_fov_extra = -20;
    if (cfg_fov_extra > 40) cfg_fov_extra = 40;
    if (cfg_speed_fov < 0) cfg_speed_fov = 0;
    if (cfg_speed_fov > 60) cfg_speed_fov = 60;
    cfg_wx = GetPrivateProfileIntA("Display", "WindowX", -1, g_ini);
    GetPrivateProfileStringA("Debug", "TestHarness", "", cfg_harness, sizeof cfg_harness, g_ini);
    GetPrivateProfileStringA("Debug", "QuickRace", "", cfg_quick, sizeof cfg_quick, g_ini);
    cfg_qlaps = GetPrivateProfileIntA("Debug", "Laps", 0, g_ini);
    cfg_qbots = GetPrivateProfileIntA("Debug", "Bots", -1, g_ini);
    cfg_autopilot = GetPrivateProfileIntA("Debug", "Autopilot", 0, g_ini);
    cfg_maxrun = GetPrivateProfileIntA("Debug", "MaxRunSeconds", 0, g_ini);
    cfg_verbose = GetPrivateProfileIntA("Debug", "VerboseLog", 0, g_ini) || cfg_harness[0];
    if (cfg_quick[0] && !cfg_harness[0]) lstrcpyA(cfg_harness, "quick");   /* QuickRace runs on the harness queue */
    g_dbg_on = GetPrivateProfileIntA("Debug", "Overlay", -1, g_ini); cfg_overlay_key = g_dbg_on >= 0; if (g_dbg_on < 0) g_dbg_on = 0;
    cfg_unlock = GetPrivateProfileIntA("Game", "UnlockAll", 1, g_ini);
    cfg_extras_mixed = GetPrivateProfileIntA("Game", "ExtrasMixedRacers", 1, g_ini);
    { char b[32]; GetPrivateProfileStringA("Game", "CarSpeed", "1", b, sizeof b, g_ini); g_offline_speed_pm = speed_parse(b); }
    cfg_force_finish = GetPrivateProfileIntA("Debug", "ForceFinishAfter", 0, g_ini);
    cfg_force_who = GetPrivateProfileIntA("Debug", "ForceFinishPlayer", -1, g_ini);
    cfg_wy = GetPrivateProfileIntA("Display", "WindowY", -1, g_ini);
    cfg_movies = GetPrivateProfileIntA("Game", "PlayMovies", 0, g_ini);
    if (cfg_quick[0]) cfg_movies = 0;
    /* trim spaces from IP */
    char *p = cfg_joinip; while (*p == ' ') p++;
    memmove(cfg_joinip, p, strlen(p) + 1);
    for (int i = (int)strlen(cfg_joinip) - 1; i >= 0 && cfg_joinip[i] == ' '; i--) cfg_joinip[i] = 0;
}

/* ------------------------------------------------------------- utilities */
static int write_mem(void *addr, const void *data, size_t n)
{
    DWORD old;
    if (!VirtualProtect(addr, n, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(addr, data, n);
    VirtualProtect(addr, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), addr, n);
    return 1;
}

static int bytes_are(DWORD addr, const char *hex)
{
    const unsigned char *p = (const unsigned char *)addr;
    for (size_t i = 0; hex[i * 2]; i++) {
        unsigned v; sscanf(hex + i * 2, "%2x", &v);
        if (p[i] != (unsigned char)v) return 0;
    }
    return 1;
}

static void patch_iat(DWORD slot, void *fn, void **orig)
{
    if (orig) *orig = *(void **)slot;
    write_mem((void *)slot, &fn, 4);
}

static int patch_call(DWORD at, void *target)
{
    unsigned char b[5]; b[0] = 0xE8;
    DWORD rel = (DWORD)target - (at + 5);
    memcpy(b + 1, &rel, 4);
    return write_mem((void *)at, b, 5);
}

/* ------------------------------------------------- disc / registry (portable) */
static int find_disc(void)
{
    char root[4] = "A:\\", probe[MAX_PATH];
    DWORD drives = GetLogicalDrives();
    for (int i = 2; i < 26; i++) {
        if (!(drives & (1u << i))) continue;
        root[0] = (char)('A' + i);
        if (GetDriveTypeA(root) != DRIVE_CDROM) continue;
        wsprintfA(probe, "%slanguage\\export.Swe", root);
        if (GetFileAttributesA(probe) != INVALID_FILE_ATTRIBUTES) {
            lstrcpyA(g_cdpath, root);
            return 1;
        }
    }
    return 0;
}

#define FAKE_HKEY ((HKEY)(ULONG_PTR)0x4C523201)
static const char *LR2_KEY = "SOFTWARE\\LEGO media\\games\\LEGO Racers 2";

typedef LONG (WINAPI *RegCreateKeyExA_t)(HKEY, LPCSTR, DWORD, LPSTR, DWORD, REGSAM, LPSECURITY_ATTRIBUTES, PHKEY, LPDWORD);
typedef LONG (WINAPI *RegQueryValueExA_t)(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
typedef LONG (WINAPI *RegSetValueExA_t)(HKEY, LPCSTR, DWORD, DWORD, const BYTE *, DWORD);
typedef LONG (WINAPI *RegCloseKey_t)(HKEY);
static RegCreateKeyExA_t o_RegCreateKeyExA;
static RegQueryValueExA_t o_RegQueryValueExA;
static RegSetValueExA_t o_RegSetValueExA;
static RegCloseKey_t o_RegCloseKey;

static LONG WINAPI h_RegCreateKeyExA(HKEY k, LPCSTR sub, DWORD r, LPSTR c, DWORD o, REGSAM s,
                                     LPSECURITY_ATTRIBUTES sa, PHKEY out, LPDWORD disp)
{
    if (sub && lstrcmpiA(sub, LR2_KEY) == 0) {
        *out = FAKE_HKEY;
        if (disp) *disp = REG_OPENED_EXISTING_KEY;
        return ERROR_SUCCESS;
    }
    return o_RegCreateKeyExA(k, sub, r, c, o, s, sa, out, disp);
}

static LONG put_str(const char *v, LPDWORD type, LPBYTE data, LPDWORD cb)
{
    DWORD need = (DWORD)strlen(v) + 1;
    if (type) *type = REG_SZ;
    if (!data) { if (cb) *cb = need; return ERROR_SUCCESS; }
    if (!cb || *cb < need) { if (cb) *cb = need; return ERROR_MORE_DATA; }
    memcpy(data, v, need); *cb = need;
    return ERROR_SUCCESS;
}

static LONG WINAPI h_RegQueryValueExA(HKEY k, LPCSTR name, LPDWORD r, LPDWORD type, LPBYTE data, LPDWORD cb)
{
    if (k == FAKE_HKEY) {
        if (name && lstrcmpiA(name, "CDpath") == 0) {
            while (!find_disc()) {
                int a = MessageBoxA(NULL,
                    "The LEGO Racers 2 disc was not found.\n\n"
                    "Mount the disc image (double-click Lego_Racers_2.iso, or use Play.bat)\n"
                    "and then press Retry.", "LR2 Reloaded", MB_RETRYCANCEL | MB_ICONINFORMATION);
                if (a != IDRETRY) return ERROR_FILE_NOT_FOUND;
            }
            LOG("CDpath -> %s", g_cdpath);
            return put_str(g_cdpath, type, data, cb);
        }
        if (name && lstrcmpiA(name, "Language") == 0) {   /* answered = the game skips its language screen (0x427ac4) */
            int lang = GetPrivateProfileIntA("Game", "Language", 2, g_ini);   /* 2 = English (text 574, the only entry of the US table 0x5302f0) */
            if (lang < 0 || lang > 8) return ERROR_FILE_NOT_FOUND;
            if (type) *type = REG_DWORD;
            if (!data) { if (cb) *cb = 4; return ERROR_SUCCESS; }
            if (!cb || *cb < 4) { if (cb) *cb = 4; return ERROR_MORE_DATA; }
            *(DWORD *)data = (DWORD)lang; *cb = 4;
            return ERROR_SUCCESS;
        }
        if (name && lstrcmpiA(name, "moviespath") == 0) {
                        return put_str(g_dir, type, data, cb);
        }
        return ERROR_FILE_NOT_FOUND;
    }
    return o_RegQueryValueExA(k, name, r, type, data, cb);
}

static LONG WINAPI h_RegSetValueExA(HKEY k, LPCSTR n, DWORD r, DWORD t, const BYTE *d, DWORD cb)
{
    if (k == FAKE_HKEY) {
        if (n && d && cb >= 4 && lstrcmpiA(n, "Language") == 0) {   /* language picked in the options: remember it */
            char v[16]; wsprintfA(v, "%d", *(const int *)d); WritePrivateProfileStringA("Game", "Language", v, g_ini);
        }
        return ERROR_SUCCESS;
    }
    return o_RegSetValueExA(k, n, r, t, d, cb);
}

static LONG WINAPI h_RegCloseKey(HKEY k)
{
    if (k == FAKE_HKEY) return ERROR_SUCCESS;
    return o_RegCloseKey(k);
}

/* Saves & screenshots into <game>\UserData instead of Documents */
typedef HRESULT (WINAPI *SHGetFolderPathA_t)(HWND, int, HANDLE, DWORD, LPSTR);
static SHGetFolderPathA_t o_SHGetFolderPathA;
static HRESULT WINAPI h_SHGetFolderPathA(HWND w, int csidl, HANDLE tok, DWORD fl, LPSTR out)
{
    if ((csidl & 0xff) == CSIDL_PERSONAL) {
        CreateDirectoryA(g_userdata, NULL);
        lstrcpyA(out, g_userdata);
        return S_OK;
    }
    return o_SHGetFolderPathA(w, csidl, tok, fl, out);
}

/* Optional: allow two copies on one PC (for testing host+join locally) */
typedef HANDLE (WINAPI *CreateMutexA_t)(LPSECURITY_ATTRIBUTES, BOOL, LPCSTR);
static CreateMutexA_t o_CreateMutexA;
static HANDLE WINAPI h_CreateMutexA(LPSECURITY_ATTRIBUTES sa, BOOL own, LPCSTR name)
{
    if (name && lstrcmpA(name, "Saracen II") == 0) {
        char buf[64]; wsprintfA(buf, "Saracen II #%lu", GetCurrentProcessId());
        return o_CreateMutexA(sa, own, buf);
    }
    return o_CreateMutexA(sa, own, name);
}

/* ------------------------------------------------------- network revival */
/* Game addresses (EU retail EXE) */
#define A_TRANSPORT        0x00654768u  /* global DirectPlay transport object      */
#define A_NET_INIT         0x004B1550u  /* thiscall Init(cfg*, flag)  ret 8        */
#define A_NET_SELECTSP     0x004B1FA0u  /* thiscall SelectSP(idx, n, char**) ret c */
#define A_NETLAYER_PTR     0x005544B0u  /* -> "Network App Layer" object           */
#define A_GOTO_MENU        0x0041DBF0u  /* thiscall GotoMenu(id, a, b) ret c        */
#define A_MAINMENU_2P_PUSH 0x00420DE7u  /* imm8 of "push 0x13" (2P menu)           */
#define A_MAINMENU_2P_CALL 0x00420DEAu  /* call GotoMenu                           */
#define IAT_EXITPROCESS 0x0052F184u
#define IAT_D3DCREATE8  0x0052F28Cu
#define MOVIE_PROLOGUE  "81ec4c030000"
#define IAT_MESSAGEBOXA 0x0052F1B8u
#define A_TESTNAME         0x005491B8u  /* "TESTNAME" player name string (12 bytes) */

typedef int (__fastcall *NetInit_t)(void *self, void *edx, int *cfg, int flag);
typedef int (__fastcall *SelectSP_t)(void *self, void *edx, int idx, int n, char **vals);
typedef void (__fastcall *GotoMenu_t)(void *self, void *edx, int id, int a, int b);

static const GUID CLSID_DP8SP_TCPIP_ = {0xEBFE7BA0, 0x628D, 0x11D2, {0xAE,0x0F,0x00,0x60,0x97,0xB0,0x14,0x11}};
#define DPNA_DATATYPE_STRING 1
#define DPNA_DATATYPE_DWORD  2

/* IDirectPlay8Address::AddComponent is vtable slot 18 */
typedef HRESULT (WINAPI *AddComponent_t)(void *self, const WCHAR *key, const void *data, DWORD cb, DWORD type);
static HRESULT addr_add(void *addr, const WCHAR *key, const void *data, DWORD cb, DWORD type)
{
    if (!addr) return E_POINTER;
    void **vt = *(void ***)addr;
    return ((AddComponent_t)vt[18])(addr, key, data, cb, type);
}


/* IDirectPlay8Peer::Host (vtable 9): force DPNSESSION_NODPNSVR so no dpnsvr.exe
   enumeration service is started/listening; we connect by explicit IP:port anyway. */
typedef HRESULT (WINAPI *DPHost_t)(void *self, DWORD *appdesc, void **devs, DWORD ndev, void *sec, void *spcred, void *ctx, DWORD flags);
static DPHost_t o_DPHost;
static HRESULT WINAPI h_DPHost(void *self, DWORD *appdesc, void **devs, DWORD ndev, void *sec, void *spcred, void *ctx, DWORD flags)
{
    if (appdesc) appdesc[1] |= 0x40;   /* DPN_APPLICATION_DESC.dwFlags |= DPNSESSION_NODPNSVR */
    HRESULT hr = o_DPHost(self, appdesc, devs, ndev, sec, spcred, ctx, flags);
    LOG("net: Host -> %08lx", hr);
    return hr;
}


/* ---------------------------------------------- rebuilt lobby receiver */
/* The game's receive handler for lobby messages was removed from the retail EXE.
 * This reimplements it from the surviving senders/state machines. Every message is
 * validated (exact type+size, known sender) before touching game state. */
#define NA        (*(BYTE **)0x005544B0)
#define RACE      ((BYTE *)0x0055C4E4)          /* *PTR_DAT_0053e3c0 */
#define I32(p, o) (*(int *)((BYTE *)(p) + (o)))
static int g_extras;            /* EXTRAS virtual world picked (world 4 + extras.wrl) */
static int g_extras_page_sel;   /* EXTRAS menu page the race was picked from (sent to clients with the hero table) */
typedef void (__fastcall *SendTo_t)(void *self, void *edx, int target);
static unsigned g_drop_count;

static BYTE *slot_of(int id)
{
    BYTE *na = NA; if (!na || id < 0) return NULL;
    for (int i = 0; i < 8; i++) if (I32(na, 0xe50 + i * 0x334) == id) return na + 0xe50 + i * 0x334;
    return NULL;
}
static int local_id(void)
{
    BYTE *T = (BYTE *)A_TRANSPORT; void **vt = *(void ***)T;
    return ((int (__fastcall *)(void *, void *))vt[0x60 / 4])(T, 0);
}
/* transport Send (vtable +0x48). target 0 = everyone; flags 0x0b = guaranteed + ordered, 0x4b = same, but not back to us */
static int net_send(const int *msg, int size, int flags)
{
    BYTE *T = (BYTE *)A_TRANSPORT; void **vt = *(void ***)T; DWORD h = 0;
    return ((int (__fastcall *)(void *, void *, const int *, int, int, int, void *))vt[0x48 / 4])(T, 0, msg, size, flags, 0, &h);
}
/* a lobby chat line to everyone, incl. us (max 23 characters). The host's own lines start with "SRV:" */
static void chat_say(const char *text)
{
    int msg[13]; memset(msg, 0, sizeof msg); msg[0] = 0x01;
    WORD *o = (WORD *)&msg[1]; for (int i = 0; text[i] && i < 23; i++) o[i] = (WORD)(BYTE)text[i];
    net_send(msg, 0x34, 0x0b);
    LOG("chat: %s", text);
}
static int expected_size(int type)
{
    switch (type) {
    case 0x01: return 0x34;  case 0x02: return 0x2fc; case 0x03: return 0x18; case 0x04: return 0x1c;
    case 0x0c: case 0x0e: case 0x15: case 0x17: case 0x1b: case 0x1c: case 0x1e: case 0x29: return 8;
    case 0x16: return 0xbc;  case 0x19: return 0x0c;
    case 0x40: return 8;
    case 0x41: return 68;
    case 0x42: return 12;    /* mod: race fingerprint [type, tick, hash] every 3 s (drift detector) */
    case 0x43: return 12;    /* mod: reset racer [type, tick, network id] (Home / End key); only accepted for the sender's own car */
    case 0x44: return 8;     /* mod: [type, paused] - a player opened / closed the pause menu (repeated every second while paused) */
    case 0x45: return 8;     /* mod: [type, 0] - a non-host player quit the race from the pause menu; the host ends it for everyone */
    }
    return -1;
}



/* Racer creation in the race loader: in a network race give camera/HUD 0 to THIS PC's racer */
/* ---- heroes: play as the Berg, the Mars mech, Rocket Racer, Sam Sanister, ... ----
   picked on the character screen (online also by typing the hero's name in the lobby chat).
   A hero is either a special racer class (Berg = 4, Mars mech = 2) or a driver from the game's
   own driver table at 0x543730 (stride 0x14: +4 minifig name, +8 car index into the .ccd list). */
enum { HERO_NONE = 0, HERO_BERG = 1, HERO_MECH = 2, HERO_DRIVER = 100 /* + driver table index */ };
#define DRIVERS 0x3d
static const struct { const char *key; int hero; const char *label; } g_heroes[] = {
    { "rocket racer", HERO_DRIVER + 0x35, "ROCKET RACER" }, { "rocketracer", HERO_DRIVER + 0x35, "ROCKET RACER" }, { "rocket", HERO_DRIVER + 0x35, "ROCKET RACER" },
    { "berg", HERO_BERG, "THE BERG" },
    { "riegel driver", HERO_DRIVER + 0x2e, "RIEGEL" }, { "pippin", HERO_DRIVER + 2, "PIPPIN" },
    { "riegel", HERO_MECH, "RIEGEL MECH" }, { "reigel", HERO_MECH, "RIEGEL MECH" }, { "rigel", HERO_MECH, "RIEGEL MECH" },
    { "martian", HERO_MECH, "MARS MECH" }, { "mech", HERO_MECH, "MARS MECH" },
    { "sam sanister", HERO_DRIVER + 0x1f, "SAM SANISTER" }, { "sam sinister", HERO_DRIVER + 0x1f, "SAM SANISTER" },
    { "sanister", HERO_DRIVER + 0x1f, "SAM SANISTER" }, { "sinister", HERO_DRIVER + 0x1f, "SAM SANISTER" },
    { "alexis", HERO_DRIVER + 0x24, "ALEXIS SANISTER" },
    { "lightor", HERO_DRIVER + 0x36, "LIGHTOR" }, { "warrior", HERO_DRIVER + 0x37, "WARRIOR" },
    { "ghost", HERO_DRIVER + 0x38, "GHOST" }, { "chill", HERO_DRIVER + 0x39, "CHILL" },
    { "duster", HERO_DRIVER + 0x3a, "DUSTER" }, { "freeze", HERO_DRIVER + 0x3b, "FREEZE" }, { "snake", HERO_DRIVER + 0x3c, "SNAKE" },
    { "altair", HERO_DRIVER + 0x32, "ALTAIR" }, { "antares", HERO_DRIVER + 0x34, "ANTARES" }, { "vega", HERO_DRIVER + 0x31, "VEGA" },
    { "scientist", HERO_DRIVER + 0x33, "SCIENTIST" },
    { "johnny thunder", HERO_DRIVER + 4, "JOHNNY THUNDER" }, { "johnny", HERO_DRIVER + 4, "JOHNNY THUNDER" },
    { "baron", HERO_DRIVER + 3, "BARON ROSSO" }, { "frankie", HERO_DRIVER + 7, "FRANKIE SOLIDO" },
    { "slyboots", HERO_DRIVER + 0x20, "SLYBOOTS" }, { "scooter", HERO_DRIVER + 0x2c, "SCOOTER" },
    { "arctic doc", HERO_DRIVER + 0x2d, "ARCTIC DOC" }, { "crystal", HERO_DRIVER + 0x2a, "CRYSTAL" }, { "cosmo", HERO_DRIVER + 0x2b, "COSMO" },
};
static volatile int g_hero[8];          /* per network player id (host's table is authoritative) */
static volatile int g_offline_hero;
static volatile int g_bots, g_race_seed;   /* online: number of AI racers, shared random seed (from the host) */
static volatile int g_hero_say = -1;
/* ---- car speed: a multiplier on every car's engine drive force (host sets it online: "speed:2") ---- */
static volatile int g_speed_pm = 1000;           /* online, per mille, from the host's 0x41 table */
static volatile int g_speed_say;
static volatile int g_engine_pm = -1, g_grip_pm = -1;   /* online upgrades for every racer (per mille of a full adventure upgrade), -1 = game default */
static volatile int g_all_hero;                       /* online: host typed "berg"/"mech" -> every racer, bots included */
static volatile int g_upg_say;
static int upg_parse(const char *t)   /* "1", "0.5", "2" -> per mille 0..3000, -1 = no number */
{
    while (*t == ' ' || *t == ':' || *t == '=' || *t == 'x') t++;
    if (!((*t >= '0' && *t <= '9') || *t == '.')) return -1;
    int whole = 0, frac = 0, scale = 1000;
    while (*t >= '0' && *t <= '9') { whole = whole * 10 + (*t - '0'); if (whole > 10) whole = 10; t++; }
    if (*t == '.') { t++; while (*t >= '0' && *t <= '9') { if (scale > 1) { scale /= 10; frac += (*t - '0') * scale; } t++; } }
    int pm = whole * 1000 + frac; return pm > 3000 ? 3000 : pm;
}
static volatile int g_catchup;              /* online: the host's "catch-up" (rubber band) setting, RACE+0x24 */                 /* host: announce the speed in the chat */
static int speed_parse(const char *t)            /* "2", "0.5", "1.25" -> per mille, clamped to 0.05 .. 10; 0 = not a number */
{
    while (*t == ' ' || *t == ':' || *t == '=' || *t == 'x') t++;
    if (!((*t >= '0' && *t <= '9') || *t == '.')) return 0;
    int whole = 0, frac = 0, scale = 1000;
    while (*t >= '0' && *t <= '9') { whole = whole * 10 + (*t - '0'); if (whole > 100) whole = 100; t++; }
    if (*t == '.') { t++; while (*t >= '0' && *t <= '9') { if (scale > 1) { scale /= 10; frac += (*t - '0') * scale; } t++; } }
    int pm = whole * 1000 + frac;
    if (pm < 50) pm = 50;
    if (pm > 10000) pm = 10000;
    return pm;
}
static void speed_text(int pm, char *out) { wsprintfA(out, "%d.%02d", pm / 1000, (pm % 1000) / 10); }
static void __fastcall h_CarForce(BYTE *car)   /* replaces call 0x443cd0 in the car control update (0x442dd0) */
{
    if (*(int *)0x00554450 == 4) {
        int pm = (I32(RACE, 0) == 2) ? g_speed_pm : g_offline_speed_pm;
        if (pm != 1000) *(float *)(car + 0x18c) *= (float)pm / 1000.0f;
    }
    ((void (__fastcall *)(BYTE *))0x00443CD0)(car);
}    /* host: announce this player's hero in the chat (main thread) */
static int hero_valid(int h) { return h == HERO_NONE || h == HERO_BERG || h == HERO_MECH || (h >= HERO_DRIVER && h < HERO_DRIVER + DRIVERS); }
static const char *hero_label(int h)
{
    if (h == HERO_NONE) return "NORMAL";
    for (size_t i = 0; i < sizeof g_heroes / sizeof g_heroes[0]; i++) if (g_heroes[i].hero == h) return g_heroes[i].label;
    if (h >= HERO_DRIVER && h < HERO_DRIVER + DRIVERS) {   /* any other character: its name from the driver table, upper case */
        static char buf[8][32]; static int r; char *o = buf[r++ & 7];
        const char *nm = *(const char **)(0x00543734 + (h - HERO_DRIVER) * 0x14); int k = 0;
        for (; nm && nm[k] && k < 31; k++) o[k] = (nm[k] >= 'a' && nm[k] <= 'z') ? nm[k] - 32 : nm[k];
        o[k] = 0; return o;
    }
    return "A HERO";
}
static int hero_match(const char *t)   /* lower-case text -> hero, -1 = "normal", 0 = nothing */
{
    if (strstr(t, "nohero") || strstr(t, "normal")) return -1;
    { const char *p = strstr(t, "hero #"); if (p) { int d = atoi(p + 6); if (d >= 0 && d < DRIVERS) return HERO_DRIVER + d; } }
    for (size_t i = 0; i < sizeof g_heroes / sizeof g_heroes[0]; i++) if (strstr(t, g_heroes[i].key)) return g_heroes[i].hero;
    return 0;
}
static int hero_from_text(const WORD *w, int n)
{
    char t[64]; int k = 0;
    for (int i = 0; i < n && w[i] && k < 63; i++) { int c = w[i]; if (c >= 'A' && c <= 'Z') c += 32; t[k++] = (c < 128) ? (char)c : '?'; }
    t[k] = 0;
    if (strstr(t, "srv:")) return 0;   /* the host's own announcements */
    char *body = strstr(t, ": "); body = body ? body + 2 : t;   /* chat lines are "NAME: text" */
    return hero_match(body);
}
static void hero_chat(int player, const WORD *w, int n)
{
    int h = hero_from_text(w, n);
    if (player < 0 || player > 7 || !h) return;
    g_hero[player] = h < 0 ? HERO_NONE : h;
    g_hero_say = player;
    LOG("hero: player %d -> %s", player, hero_label(g_hero[player]));
}
static int hero_of_racer(int i)
{
    BYTE *cfg = RACE + 0x4c + i * 0x344;
    int ctl = I32(cfg, 0xc), hero = HERO_NONE;
    if (I32(RACE, 0) == 2 && NA && g_all_hero) return g_all_hero;   /* host typed "berg": everyone, bots too */
    if (I32(RACE, 0) == 2 && NA && (ctl == 1 || ctl == 3)) { int id = I32(cfg, 4); if (id >= 0 && id < 8) hero = g_hero[id]; }
    else if (I32(RACE, 0) != 2 && ctl == 1) hero = g_offline_hero;
    return hero_valid(hero) ? hero : HERO_NONE;
}
/* race loader, before the world/minifig textures load: give hero drivers their car and minifig */
static DWORD g_orig_car[8][0xbd], g_orig_fig[8][4]; static int g_orig_ok[8];   /* each racer's own car + minifig, from the race load */
static void apply_hero_car(int i)
{
    int h = hero_of_racer(i);
    if (h < HERO_DRIVER) {   /* back to their own car and driver */
        if (g_orig_ok[i]) { memcpy(RACE + 0x6c + i * 0x344, g_orig_car[i], sizeof g_orig_car[i]); memcpy(RACE + 0x370 + i * 0x344, g_orig_fig[i], sizeof g_orig_fig[i]); }
        return;
    }
    {
        int d = h - HERO_DRIVER;
        const char *fig = *(const char **)(0x00543734 + d * 0x14);
        void *figdb = *(void **)0x00554494;   /* minifig database (thiscall object) */
        if (fig && figdb) ((void (__fastcall *)(void *, void *, const char *, void *))0x0044DF70)(figdb, 0, fig, RACE + 0x370 + i * 0x344);
        LOG("hero: racer %d is %s", i, hero_label(h));   /* the car is whatever the player picked on the car screen */
    }
}
static unsigned g_poslog, g_posevery, g_poslast; static int g_autopilot, g_posall;
static float g_mview[16], g_mproj[16]; static volatile int g_have_mats;
static void apply_hero_cars(void)
{
    int n = I32(RACE, 0x18); if (n > 8) n = 8;
    for (int i = 0; i < 8; i++) g_orig_ok[i] = 0;
    for (int i = 0; i < n; i++) {
        memcpy(g_orig_car[i], RACE + 0x6c + i * 0x344, sizeof g_orig_car[i]); memcpy(g_orig_fig[i], RACE + 0x370 + i * 0x344, sizeof g_orig_fig[i]); g_orig_ok[i] = 1;
        apply_hero_car(i);
    }
}
/* the frontend's three lobby chat boxes (frontend+0x2a4..0x2ac, class vtable 0x530460) live for the whole game. After
   backing out of a lobby that the mod reopened, one could keep its text objects, and the lobby chat then showed over
   the next race. When a race starts loading, release any that still hold text (0x425d70, the class's own release). */
static void clear_lobby_chat_boxes(void)
{
    BYTE *fe = *(BYTE **)0x005544A8; int n = 0;
    if (!fe || IsBadReadPtr(fe + 0x2a4, 12)) return;
    for (int k = 0; k < 3; k++) {
        BYTE *p = *(BYTE **)(fe + 0x2a4 + k * 4);
        if (!p || IsBadReadPtr(p, 0x88) || *(DWORD *)p != 0x00530460) continue;
        int live = *(DWORD *)(p + 0x84) != 0;
        for (int i = 0; i < 12; i++) if (*(DWORD *)(p + 0x54 + i * 4)) live = 1;
        if (live) { ((void (__fastcall *)(void *))0x00425D70)(p); n++; }
    }
    if (n) LOG("race load: cleared %d leftover lobby chat box(es)", n);
}
static void __fastcall h_LoadWorld(void *self, void *edx, DWORD a, DWORD b)   /* replaces call 0x408bf0 at 0x4087be */
{
    if (I32(RACE, 0) == 2) I32(RACE, 0x24) = g_catchup;   /* every PC must run the same catch-up (it boosts engines) */
    if (I32(RACE, 0) == 2) {   /* host's engine / grip upgrades, for every racer (cfg+0x340 engine, cfg+0x338 tyre grip) */
        int n = I32(RACE, 0x18); if (n > 8) n = 8;
        for (int i = 0; i < n; i++) {
            BYTE *cfg = RACE + 0x4c + i * 0x344;
            if (g_engine_pm >= 0) *(float *)(cfg + 0x340) = g_engine_pm / 1000.0f;
            if (g_grip_pm >= 0) *(float *)(cfg + 0x338) = g_grip_pm / 1000.0f;
        }
        if (g_engine_pm >= 0 || g_grip_pm >= 0 || g_all_hero) LOG("race: engine %d grip %d (per mille), everyone %s", g_engine_pm, g_grip_pm, g_all_hero ? hero_label(g_all_hero) : "-");
    }
    clear_lobby_chat_boxes();
    LOG("race load: type %d mode %d world %d track %d racers %d (offline hero %d) catch-up %d diff %08x", I32(RACE, 0), I32(RACE, 8), I32(RACE, 0xc), I32(RACE, 0x10), I32(RACE, 0x18), g_offline_hero, I32(RACE, 0x24), I32(RACE, 0x20));
    apply_hero_cars();
    ((void (__fastcall *)(void *, void *, DWORD, DWORD))0x00408BF0)(self, edx, a, b);
}

/* ---- EXTRAS: mixed opponents ----
   Race setup 0x428c50 calls 0x428e40(figs[8][16 bytes], cars[8]) to pick each AI racer's minifig and car
   index. World 4 (Xalax, which EXTRAS uses) gives the Xalax aliens (driver list 0x53eef4); the other worlds
   give the regular crew (driver list 0x53eed4, driver table 0x543730) in cars from that world's range
   (first car 0x53ee48[w], count 0x53ee34[w]). Here, for EXTRAS only, each AI racer gets the regular crew
   driver and a car from a world 0-3 chosen from the race seed (online: the host's g_race_seed). 0x428c50 then
   copies car data from setup+0x180+car*4 exactly as for any other world. */
static int __fastcall h_PickOpponents(BYTE *self, void *edx, BYTE *figs, int *cars)
{
    int r = ((int (__fastcall *)(BYTE *, void *, BYTE *, int *))0x00428E40)(self, edx, figs, cars);
    if (!cfg_extras_mixed || !g_extras || I32(RACE, 0xc) != 4 || I32(RACE, 8) == 6) return r;   /* EXTRAS only, never boss races */
    void *figdb = *(void **)0x00554494; if (!figdb || !self) return r;
    static DWORD local_seed;
    DWORD seed = (I32(RACE, 0) == 2) ? (DWORD)g_race_seed : (local_seed = local_seed ? local_seed * 1103515245u + 12345u : GetTickCount() | 1);
    int n = I32(RACE, 0x18); if (n > 8) n = 8;
    char msg[400]; int o = wsprintfA(msg, "extras: mixed opponents (seed %08lx):", seed);
    int wsel = (int)((seed >> 8) % 4);
    for (int i = 0; i < n; i++) {
        if (I32(RACE, 0x58 + i * 0x344) != 2) continue;                 /* AI racers only */
        int d = *(int *)(0x0053EED4 + i * 4); if (d < 0 || d >= DRIVERS) continue;
        const char *nm = *(const char **)(0x00543734 + d * 0x14); if (!nm) continue;
        int w = (wsel + i) % 4;                                          /* spread the racers over the 4 regular worlds */
        int cnt = *(int *)(0x0053EE34 + w * 4), base = *(int *)(0x0053EE48 + w * 4);
        if (cnt <= 0) continue;
        int car = base + (int)(((seed >> 3) + i * 5u) % (unsigned)cnt);
        void *cd = (car >= 0 && car <= 44) ? *(void **)(self + 0x180 + car * 4) : NULL;
        if (!cd || IsBadReadPtr(cd, 0xbd * 4)) { o += wsprintfA(msg + o, " [%d: car %d missing, kept]", i, car); continue; }
        BYTE fig[16]; memset(fig, 0, sizeof fig);
        ((void (__fastcall *)(void *, void *, const char *, void *))0x0044DF70)(figdb, 0, nm, fig);
        memcpy(figs + i * 16, fig, 16); cars[i] = car;
        if (o < 340) o += wsprintfA(msg + o, " %d=%s/w%d car %d", i, nm, w, car);
    }
    LOG("%s", msg);
    return r;
}
static int __cdecl h_CreateRacer(int i)
{
    if (i >= 0 && i < 8) {
        BYTE *cfg = RACE + 0x4c + i * 0x344; int h = hero_of_racer(i);
        if (g_autopilot && i == 0 && I32(cfg, 0xc) == 1) { I32(cfg, 0xc) = 2; LOG("harness: racer 0 driven by the AI (autopilot)"); }
        LOG("racer create %d: race type %d mode %d world %d track %d, class %d control %d, hero %d", i, I32(RACE, 0), I32(RACE, 8), I32(RACE, 0xc), I32(RACE, 0x10), I32(cfg, 8), I32(cfg, 0xc), h);
        if ((I32(cfg, 8) == 4 || I32(cfg, 8) == 2) && h != HERO_BERG && h != HERO_MECH && (I32(cfg, 0xc) == 1 || I32(cfg, 0xc) == 3)) I32(cfg, 8) = 1;   /* back to a car */
        if (h == HERO_BERG) { I32(cfg, 8) = 4; LOG("hero: racer %d is the Berg", i); }
        if (h == HERO_MECH) { I32(cfg, 8) = 2; LOG("hero: racer %d is the Mars mech", i); }
        if (h == HERO_NONE && (I32(cfg, 0xc) == 1 || I32(cfg, 0xc) == 3) && (g_offline_hero || I32(RACE, 0) == 2))
            LOG("hero: racer %d stays normal (race type %d, control %d, net id %d, offline hero %d)", i, I32(RACE, 0), I32(cfg, 0xc), I32(cfg, 4), g_offline_hero);
    }
    return ((int (__cdecl *)(int))0x004487B0)(i);
}

/* ---- character selector: the game's 10 characters, then every hero driver, then the Berg and the Mars mech ----
   the widget only has room for 10 entries (+0x4c, count +0xec, selection +0xf0), so its add / browse /
   show / get functions (0x42c670 / 0x42c6d0 / 0x42c810 / 0x42ca10) are redirected to a bigger list here */
#define FIGMAX 96
typedef struct { BYTE *w; int n; DWORD e[FIGMAX][4]; int hero[FIGMAX]; const char *label[FIGMAX]; } FIGLIST;
static FIGLIST g_figs[4]; static int g_fig_rr;
static BYTE *g_fig_w; static int g_fig_first_hero = 99;   /* the character-select widget we extended */
static volatile int g_pick_hero, g_pick_sent = -1;      /* hero picked on the character screen (Berg/mech only) */
static FIGLIST *fig_list(BYTE *w)
{
    for (int i = 0; i < 4; i++) if (g_figs[i].w == w) return &g_figs[i];
    FIGLIST *L = &g_figs[g_fig_rr++ & 3]; memset(L, 0, sizeof *L); L->w = w; return L;
}
static void fig_add(BYTE *w, const DWORD *src, int hero, const char *label)
{
    FIGLIST *L = fig_list(w);
    if (I32(w, 0xec) == 0) L->n = 0;   /* the game resets the count when it (re)builds the list */
    if (L->n < FIGMAX) {
        memcpy(L->e[L->n], src, 16); L->hero[L->n] = hero; L->label[L->n] = label;
        if (L->n < 10) memcpy(w + 0x4c + L->n * 16, src, 16);
        L->n++;
    }
    I32(w, 0xec) = L->n;
}
static void __fastcall h_FigAdd(BYTE *w, void *edx, const DWORD *src) { fig_add(w, src, 0, NULL); }
static void __fastcall h_FigShow(BYTE *w, void *edx, int idx)
{
    FIGLIST *L = fig_list(w); if (idx < 0 || idx >= L->n) idx = 0;
    DWORD e[4]; memcpy(e, L->e[idx], 16); void *obj = *(void **)(w + 0xfc);
    /* special minifigs (aliens, Rocket Racer...) use -1/-2 for the head model; the preview can only show normal heads */
    if ((int)e[1] < 0) e[1] = e[0];
    if ((int)e[2] < 0) e[2] = 0;
    if ((int)e[3] < 0) e[3] = 0;
    ((void (__fastcall *)(void *, void *, DWORD))0x0044F570)(obj, 0, e[0]);
    ((void (__fastcall *)(void *, void *, DWORD))0x0044F690)(obj, 0, e[1]);
    ((void (__fastcall *)(void *, void *, DWORD))0x0044F650)(obj, 0, 0);
    ((void (__fastcall *)(void *, void *, DWORD, DWORD))0x0044F5D0)(obj, 0, e[2], 0);
    ((void (__fastcall *)(void *, void *, DWORD))0x0044F610)(obj, 0, e[3]);
}
static int __fastcall h_FigNav(BYTE *w, void *edx, int *out, int input)
{
    *out = -1;
    if (I32(w, 0x48) != 0) return 0;
    int step = ((int (__fastcall *)(BYTE *, void *, int, int))0x00419940)(w, 0, input, 1);
    if (!step) return 0;
    FIGLIST *L = fig_list(w); int n = L->n > 0 ? L->n : I32(w, 0xec); if (n <= 0) return 0;
    int start = I32(w, 0xf0), cur = start, wrap = I32(w, 0x14) != 0;
    for (int tries = 0; tries < n; tries++) {
        cur += step;
        if (cur < 0) cur = wrap ? n - 1 : 0;
        else if (cur > n - 1) cur = wrap ? 0 : n - 1;
        const int *e = (const int *)L->e[cur];
        if ((e[0] >= 0 && e[1] >= 0 && e[2] >= 0 && e[3] >= 0) || cur == start) break;   /* skip empty slots, exactly like the game */
    }
    I32(w, 0xf0) = cur;
    LOG("chars: browse %+d  %d -> %d of %d", step, start, cur, n);
    if (cur != start) { h_FigShow(w, 0, cur); *out = 3; }
    LOG("chars: shown %d", cur);
    return 0;
}
static int __fastcall h_FigGet(BYTE *w, void *edx, DWORD *out)
{
    FIGLIST *L = fig_list(w); int i = I32(w, 0xf0);
    if (i < 0 || i >= L->n) i = 0;
    memcpy(out, L->e[i], 16);
    if (w == g_fig_w) {   /* the character screen: remember a Berg / mech pick */
        int h = L->hero[i];
        g_pick_hero = hero_valid(h) ? h : HERO_NONE;
        if (I32(RACE, 0) != 2 && !(NA && I32(NA, 0x5c) != 3)) g_offline_hero = g_pick_hero;
        LOG("character screen: entry %d (%s)", i, L->label[i] ? L->label[i] : "normal character");
    }
    return i;
}
static void __fastcall h_FigSelect(BYTE *w, void *edx, int idx)   /* replaces the call 0x42c6b0 at 0x41fae1: add the heroes first */
{
    /* every named character in the game's driver table (0x543730), story heroes first, then the Berg and the mech */
    static const struct { int d; const char *label; } H[] = {
        { 0x35, "ROCKET RACER" }, { 0x1f, "SAM SANISTER" }, { 0x24, "ALEXIS SANISTER" },
        { 0x36, "LIGHTOR" }, { 0x37, "WARRIOR" }, { 0x38, "GHOST" }, { 0x39, "CHILL" }, { 0x3a, "DUSTER" }, { 0x3b, "FREEZE" }, { 0x3c, "SNAKE" },
        { 0x2e, "RIEGEL" }, { 0x32, "ALTAIR" }, { 0x34, "ANTARES" }, { 0x31, "VEGA" }, { 0x33, "SCIENTIST" }, { 0x05, "CASSIOPEIA" },
        { 0x04, "JOHNNY THUNDER" }, { 0x02, "PIPPIN" }, { 0x03, "BARON ROSSO" }, { 0x07, "FRANKIE SOLIDO" }, { 0x0e, "PROFESSOR" },
        { 0x20, "SLYBOOTS" }, { 0x21, "ACHU" }, { 0x22, "TRIBESMAN 1" }, { 0x23, "TRIBESMAN 2" }, { 0x25, "MIKE" },
        { 0x2c, "SCOOTER" }, { 0x2a, "CRYSTAL" }, { 0x2b, "COSMO" }, { 0x2d, "ARCTIC DOC" }, { 0x29, "ROSS" },
        { 0x27, "ESKIMO 1" }, { 0x28, "ESKIMO 2" }, { 0x2f, "BB" }, { 0x30, "DOC" },
        { 0x00, "SPARKY" }, { 0x01, "MR CUNNINGHAM" }, { 0x06, "MAC" }, { 0x0b, "POLICEMAN" }, { 0x0a, "FIREMAN" }, { 0x09, "POSTMAN" },
        { 0x0c, "WORKMAN 1" }, { 0x08, "WORKMAN 2" }, { 0x0d, "WORKMAN 3" }, { 0x0f, "FOREMAN" }, { 0x10, "DOCTOR" }, { 0x11, "NURSE" },
        { 0x12, "LIGHTHOUSE KEEPER" }, { 0x1d, "COASTGUARD" }, { 0x1e, "FISHERMAN" }, { 0x13, "JAN" }, { 0x14, "GILLIAN" }, { 0x15, "SUZIE" }, { 0x16, "STEVE" },
        { -1, "THE BERG" }, { -2, "RIEGEL'S MARS MECH" },
    };
    void *figdb = *(void **)0x00554494;
    FIGLIST *L = fig_list(w);
    if (figdb && L->n >= 1 && L->n <= 10) {
        g_fig_w = w; g_fig_first_hero = L->n;
        /* story characters are "named" minifigs the menus can't draw: every hero entry shows (and hands to the
           menus / lobby) the first normal character; the hero's own minifig is put on at race load */
        DWORD standin[4]; memcpy(standin, L->e[0], 16);
        for (size_t k = 0; k < sizeof H / sizeof H[0]; k++) {
            int hero = H[k].d == -1 ? HERO_BERG : H[k].d == -2 ? HERO_MECH : HERO_DRIVER + H[k].d;
            if (H[k].d >= 0) { const char *nm = *(const char **)(0x00543734 + H[k].d * 0x14); if (!nm || !*nm) continue; }
            fig_add(w, standin, hero, H[k].label);
        }
        LOG("character screen: %d characters (heroes from %d)", L->n, g_fig_first_hero);
    }
    if (idx < 0 || idx >= L->n) idx = 0;
    ((void (__fastcall *)(BYTE *, void *, int))0x0042C6B0)(w, 0, idx);
}
static void jmp_to(DWORD at, void *fn) { BYTE j[5] = { 0xE9 }; DWORD rel = (DWORD)fn - (at + 5); memcpy(j + 1, &rel, 4); write_mem((void *)at, j, 5); }

/* ---- car selector: also offer every built-in car (CarCraze racers, Bugatti, Rocket Racer, bonus car) ----
   the selector widget holds up to 80 car pointers at +0x4c, count at +0x18c */
static void sel_add(BYTE *w, void *car) { ((void (__fastcall *)(void *, void *, void *))0x0042B900)(w, 0, car); }
static int sel_has(BYTE *w, void *car) { int n = I32(w, 0x18c); for (int i = 0; i < n && i < 80; i++) if (*(void **)(w + 0x4c + i * 4) == car) return 1; return 0; }
static void __fastcall h_SelAddSaved(BYTE *w, void *edx, int *car)     /* the player's own built cars: skip empty slots */
{
    if (car && *car && I32(w, 0x18c) < 70) sel_add(w, car);
}
static void __fastcall h_SelAddSpecial(BYTE *w, void *edx, void *car)
{
    if (car && I32(w, 0x18c) < 80 && !sel_has(w, car)) sel_add(w, car);
}
static void __fastcall h_SelPick(BYTE *w, void *edx, int idx)
{
    BYTE *g70 = *(BYTE **)0x00554470;
    if (g70 && !(I32(RACE, 8) == 4 && I32(RACE, 0xc) == 0)) {
        static const int extra[] = { 0x25, 0x0f, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d };
        for (size_t k = 0; k < sizeof extra / sizeof extra[0]; k++) {
            void *c = *(void **)(g70 + 0x180 + extra[k] * 4);
            if (c && I32(w, 0x18c) < 80 && !sel_has(w, c)) sel_add(w, c);
        }
    }
    if (idx < 0 || idx >= I32(w, 0x18c)) idx = 0;
    ((void (__fastcall *)(void *, void *, int))0x0042B920)(w, 0, idx);
}


/* ---- network race views: use the 2-player layout, local view fullscreen ---- */
static int g_netlayout, g_saved_pref;
static void net_layout(int on)
{
    static const unsigned char jne[2] = { 0x75, 0x13 }, nop2[2] = { 0x90, 0x90 };
    DWORD a75 = 0x0052F498, a375 = 0x00530718;
    if (on && !g_netlayout) {
        g_saved_pref = *(int *)(0x00554528 + 0x94);
        *(int *)(0x00554528 + 0x94) = 1;                           /* horizontal split */
        if (bytes_are(0x004289B9, "7513")) write_mem((void *)0x004289B9, nop2, 2);   /* network uses 2P layout path */
        if (bytes_are(0x0042D56F, "18075300")) write_mem((void *)0x0042D56F, &a75, 4); /* fullscreen aspect */
        g_netlayout = 1; LOG("net: 2-player view layout on");
    } else if (!on && g_netlayout) {
        *(int *)(0x00554528 + 0x94) = g_saved_pref;
        write_mem((void *)0x004289B9, jne, 2);
        g_netlayout = 2;   /* aspect patch stays while the race runs; restored when views are rebuilt offline */
        LOG("net: layout path restored");
    }
    if (!on && g_netlayout == 2 && I32(RACE, 0) != 2) { write_mem((void *)0x0042D56F, &a375, 4); g_netlayout = 0; }
}
static int local_selector(void)
{
    int me = local_id();
    for (int i = 0; i < I32(RACE, 0x18) && i < 8; i++) {
        BYTE *cfg = RACE + 0x4c + i * 0x344;
        if (I32(cfg, 4) == me && I32(cfg, 0x10) >= 0) return I32(cfg, 0x10) + 1;
    }
    return 1;
}
static void adjust_rect(int sel, int *r)
{
    if (!g_netlayout || I32(RACE, 0) != 2 || (sel != 1 && sel != 2)) return;
    int *scr = *(int **)0x0065307C;
    if (sel == local_selector()) { r[0] = 0; r[1] = 0; r[2] = scr[0]; r[3] = scr[1]; }
    else { r[0] = 0; r[1] = 0; r[2] = 1; r[3] = 1; }
}
static void __fastcall h_CreateView(void *self, void *edx, int idx, int *rect, int sel, int flag)
{
    int r[4] = { rect[0], rect[1], rect[2], rect[3] };
    adjust_rect(sel, r);
    ((void (__fastcall *)(void *, void *, int, int *, int, int))0x00408A10)(self, edx, idx, r, sel, flag);
}
static void __fastcall h_SetViewRect(void *view, void *edx, int x, int y, int w, int h)
{
    int r[4] = { x, y, w, h };
    if (view) adjust_rect(I32(view, 0x1c8), r);
    ((void (__fastcall *)(void *, void *, int, int, int, int))0x004BA810)(view, edx, r[0], r[1], r[2], r[3]);
}

/* the HUD is always attached to racer 0; in a network race attach it to our own car */
static void __fastcall h_HudAttach(void *hud, void *edx, BYTE *racer)
{
    if (I32(RACE, 0) == 2 && NA && racer) {
        BYTE *mine = 0; int remote = 0;
        for (int i = 0; i < I32(RACE, 0x18) && i < 8; i++) {
            BYTE *rc = *(BYTE **)(RACE + 0x28 + i * 4), *cfg = RACE + 0x4c + i * 0x344;
            if (I32(cfg, 0xc) != 1) continue;
            if (I32(cfg, 4) == local_id()) mine = rc; else if (rc == racer) remote = 1;
        }
        if (remote && mine) { static int n; if (n++ < 3) LOG("net: HUD moved to our own car"); racer = mine; }
    }
    ((void (__fastcall *)(void *, void *, BYTE *))0x0042F490)(hud, edx, racer);
}

/* Race setup gives player-1 controls to the first human car and player-2 controls
   (numpad) to the second. Online, each PC only drives its own car, so always use
   player 1's controls (the normal keys / first controller). */
static void __fastcall h_BindControls(BYTE *ctl, void *edx, void *device)
{
    if (I32(RACE, 0) == 2 && NA) {
        BYTE *base = *(BYTE **)0x0053E3BC;
        if (ctl != base + 0xb4) {
            for (int i = 0; i < 8; i++) if (*(void **)(0x005544E8 + i * 4) == device) I32(RACE, 0x4c + i * 0x344 + 0x1c) = I32(base, 0xa8);
            ctl = base + 0xb4;
            LOG("net: second car uses player 1 controls on this PC");
        }
    }
    ((void (__fastcall *)(BYTE *, void *, void *))0x0040AD60)(ctl, edx, device);
}

#define TICKS (*(volatile int *)0x006FF530)      /* physics tick; restarts from 0 with every race, in step on every PC */
static void start_race_manager(void);
/* True lockstep: the game reads the other PC's input for a tick without checking
   that it has arrived (missing = "no keys"), which makes the two PCs drift apart.
   We remember which frames arrived and wait for the needed one before reading. */
static int anyone_paused(void);
static volatile int g_rcv[8][0x4000], g_rcv_first[8], g_rcv_last[8]; static volatile DWORD g_rcv_time[8];
static void rcv_reset(void) { for (int i = 0; i < 8; i++) { g_rcv_first[i] = g_rcv_last[i] = -1; for (int k = 0; k < 0x4000; k++) g_rcv[i][k] = -1; } }
static void lockstep_wait(BYTE *mgr, BYTE *racer)
{
    if (I32(RACE, 0) != 2 || !NA || !mgr) return;
    int netid = -1;
    for (int i = 0; i < I32(RACE, 0x18) && i < 8; i++) if (*(BYTE **)(RACE + 0x28 + i * 4) == racer) netid = I32(RACE, 0x4c + i * 0x344 + 4);
    if (netid < 0 || netid > 7 || netid == local_id()) return;
    DWORD per = *(DWORD *)(mgr + 0xc); if (!per) return;
    int now_frame = (int)(*(DWORD *)(mgr + 0x18) / per);
    int frame = now_frame - *(int *)(mgr + 0x1c);       /* inputs are applied 'delay' frames late */
    if (frame < 0) return;
    /* only once the other PC's inputs are streaming (not while the race loads / before the sync start) */
    if (g_rcv_first[netid] < 0 || frame < g_rcv_first[netid] || frame > g_rcv_last[netid] + 30) return;
    if (GetTickCount() - g_rcv_time[netid] > 2000) return;
    DWORD t0 = GetTickCount(); int waited = 0;
    /* 1) our own input for this frame must be recorded first (the game returns "no keys" otherwise) */
    while ((*(int *)(mgr + 4) == -1 || *(int *)(mgr + 4) < now_frame) && GetTickCount() - t0 < 1000) {
        ((int (__fastcall *)(void *, void *, int))0x004B85A0)(mgr, 0, 0);
        if (*(int *)(mgr + 4) == -1 || *(int *)(mgr + 4) < now_frame) { Sleep(0); waited = 1; }
    }
    /* 2) the other PC's input for this frame must have arrived */
    while (g_rcv[netid][frame & 0x3fff] != frame && GetTickCount() - t0 < 2000) { Sleep(1); waited = 1; }
    if (waited) {
        DWORD ms = GetTickCount() - t0; static int n;
        if ((ms > 40 || g_rcv[netid][frame & 0x3fff] != frame) && n++ < 100)
            LOG("lockstep: waited %lu ms for frame %d from player %d%s", ms, frame, netid, g_rcv[netid][frame & 0x3fff] == frame ? "" : " (gave up)");
    }
}

/* Main-loop "is a physics tick due?" check. If the other players' inputs for the next
   tick haven't arrived yet, report "not due" so the game draws a frame and checks again,
   instead of blocking inside the tick (which starves rendering). */
static int inputs_ready_for_next_tick(void)
{
    BYTE *mgr = *(BYTE **)0x0054A330;
    if (!mgr || I32(RACE, 0) != 2 || !NA || *(int *)0x00554450 != 4) return 1;
    DWORD per = *(DWORD *)(mgr + 0xc); if (!per) return 1;
    int frame = (int)((DWORD)TICKS / per) - *(int *)(mgr + 0x1c);
    if (frame < 0) return 1;
    int me = local_id();
    for (int i = 0; i < I32(RACE, 0x18) && i < 8; i++) {
        int netid = I32(RACE, 0x4c + i * 0x344 + 4);
        if (I32(RACE, 0x4c + i * 0x344 + 0xc) != 3 || netid == me || netid < 0 || netid > 7) continue;
        if (g_rcv_first[netid] < 0 || frame < g_rcv_first[netid] || frame > g_rcv_last[netid] + 30) continue;
        if (GetTickCount() - g_rcv_time[netid] > 2000 && !anyone_paused()) continue;   /* their stream stopped (race over / left) */
        if (g_rcv[netid][frame & 0x3fff] != frame) return 0;
    }
    return 1;
}
static int __fastcall h_TickDue(void *clk, void *edx, float *interp)
{
    static DWORD blocked_since;
    if (!inputs_ready_for_next_tick()) {
        DWORD now = GetTickCount();
        if (!blocked_since) blocked_since = now;
        {   /* the game only reads its message queue inside a tick (0x493a6e): keep reading while we hold, or a
               waiting PC never hears "resume" / "quit" */
            BYTE *na = NA, *T = *(BYTE **)0x00549FBC;
            if (na && T && I32(na, 0x58) == 7 && (I32(na, 0x5c) == 1 || I32(na, 0x5c) == 2))
                ((void (__fastcall *)(void *))(*(void ***)T)[0x54 / 4])(T);
        }
        if (now - blocked_since < 3000 || anyone_paused()) { if (interp) *interp = 0.0f; return 0; }
        static int n; if (n++ < 20) LOG("lockstep: no input from another player for 3 s - continuing without it");
    }
    if (blocked_since) {
        DWORD ms = GetTickCount() - blocked_since; static int n;
        if (ms >= 150 && n++ < 200) LOG("lockstep: game held %lu ms waiting for the other player's input%s", ms, anyone_paused() ? " (paused)" : "");
    }
    blocked_since = 0;
    return ((int (__fastcall *)(void *, void *, float *))0x004A3840)(clk, edx, interp);
}

static void __fastcall h_FetchInput(void *mgr, void *edx, BYTE *racer, DWORD *out, int p4, int p5)
{
    lockstep_wait((BYTE *)mgr, racer);
    ((void (__fastcall *)(void *, void *, BYTE *, DWORD *, int, int))0x004B8250)(mgr, edx, racer, out, p4, p5);
    if (cfg_harness[0] && I32(RACE, 0) == 2 && out) {
        static DWORD last[2]; static int n;
        for (int i = 0; i < 2; i++) if (*(BYTE **)(RACE + 0x28 + i * 4) == racer) {
            DWORD v = *out & 0x00ffffff;
            if (v != last[i] && n < 400) { n++; last[i] = v; LOG("inp t%d r%d %06lx (p%d%d)", TICKS, i, v, p4, p5); }
        }
    }
}
/* ---- drift detector: every 90 ticks each PC fingerprints all cars; the host compares ---- */
#define DRIFT_EVERY 90
static volatile int g_fp_tick[16]; static volatile DWORD g_fp_hash[16];
static volatile int g_drift_tick = -1, g_drift_player = -1;
/* remote fingerprints that arrived before the host reached that tick itself */
static volatile int g_rfp_tick[16][8]; static volatile DWORD g_rfp_hash[16][8];
static DWORD race_fingerprint(void)
{
    DWORD h = 2166136261u; int n = I32(RACE, 0x18); if (n > 8) n = 8;
    for (int i = 0; i < n; i++) {
        BYTE *rc = *(BYTE **)(RACE + 0x28 + i * 4); if (!rc) continue;
        for (int k = 0x14c; k < 0x168; k += 4)   /* position + rotation only (0x168.. holds the LOCAL camera, different on each PC) */ { h ^= *(DWORD *)(rc + k); h *= 16777619u; }
    }
    return h;
}
static void drift_tick(int tick)
{
    BYTE *rm = *(BYTE **)0x00554474, *na = NA;
    if (!na || I32(RACE, 0) != 2 || *(int *)0x00554450 != 4 || !rm || I32(rm, 0x58) != 2) return;
    if (tick <= 0 || tick % DRIFT_EVERY) return;
    DWORD h = race_fingerprint(); int slot = (tick / DRIFT_EVERY) & 15;
    g_fp_tick[slot] = tick; g_fp_hash[slot] = h;
    for (int p = 0; p < 8; p++)   /* compare fingerprints that got here early */
        if (g_rfp_tick[slot][p] == tick) { g_rfp_tick[slot][p] = 0; if (g_rfp_hash[slot][p] != h) { g_drift_tick = tick; g_drift_player = p + 1; } }
    int msg[3] = { 0x42, tick, (int)h };
    net_send(msg, 12, 0x4b);   /* to everyone else */
}
static void drift_check(int sender, int tick, DWORD h)   /* host, from the network thread */
{
    int slot = (tick / DRIFT_EVERY) & 15;
    if (g_fp_tick[slot] == tick) { if (g_fp_hash[slot] != h) { g_drift_tick = tick; g_drift_player = sender; } }
    else if (sender >= 1 && sender <= 8) { g_rfp_hash[slot][sender - 1] = h; g_rfp_tick[slot][sender - 1] = tick; }
}
static void drift_report(void)   /* host, main thread: tell everyone in the chat */
{
    static DWORD last; int t = g_drift_tick;
    if (t < 0 || !NA || I32(NA, 0x5c) != 1) return;
    g_drift_tick = -1;
    if (last && GetTickCount() - last < 15000) return;
    last = GetTickCount();
    int rate = *(int *)0x00579140; if (rate <= 0) rate = 30;
    /* shown on the host's screen only (a chat message during a race made the game draw a chat box mid-race) */
    wsprintfA(g_flash, "DRIFT AT %dS - P%d'S RACE DIFFERS", t / rate, g_drift_player); g_flash_until = GetTickCount() + 5000;
    LOG("drift: at %ds, player %d's race differs", t / rate, g_drift_player);
}


/* ---- creatures in step with the race ----
   Stomper mechs (cLegoStomperMech, vtable 0x53423C) and their spline drivers (cSplineSkeleton, 0x536A54)
   are updated in the fixed physics tick (0x4A36C0 -> vtable+0x18, constant dt), so they are deterministic
   once they start together. Before the race starts the PCs have run different numbers of ticks (loading,
   fly-over), so creatures only advance while the race manager is in its racing state; until then they get
   dt = 0 (pose/collision still refreshed, nothing moves). Same start tick on every PC -> same creature
   positions on every PC. */
typedef int (__fastcall *Upd_t)(void *self, void *edx, float dt);
static int mobs_live(void)
{
    BYTE *rm = *(BYTE **)0x00554474;
    return *(int *)0x00554450 == 4 && rm && I32(rm, 0x58) == 2;
}
static int __fastcall h_MechUpdate(void *self, void *edx, float dt)   { return ((Upd_t)0x00493260)(self, edx, mobs_live() ? dt : 0.0f); }
static int __fastcall h_MechPathUpdate(void *self, void *edx, float dt) { return ((Upd_t)0x004D65D0)(self, edx, mobs_live() ? dt : 0.0f); }
static void install_mob_sync(void)
{
    DWORD a = 0x0053423C + 0x18, b = 0x00536A54 + 0x18, fa = (DWORD)h_MechUpdate, fb = (DWORD)h_MechPathUpdate;
    if (*(DWORD *)a == 0x00493260 && *(DWORD *)b == 0x004D65D0) { write_mem((void *)a, &fa, 4); write_mem((void *)b, &fb, 4); LOG("mobs: creatures move only while racing (in step on every PC)"); }
    else LOG("mobs: vtables differ - creature sync not installed");
}

/* ---- reset key (Home = player 1, End = split-screen player 2): put the racer back at its last checkpoint ----
   Same thing a kill box does: the racer's AI follower (AI supervisor racer+0x88, 0x4B61F0(car)) -> vfunc +0x60.
   Online it is scheduled for a tick a little ahead and sent to everyone, so every PC resets that car on the same tick. */
static volatile int g_reset_at[8] = { -1, -1, -1, -1, -1, -1, -1, -1 };   /* this PC's own pending request (one at a time) */
static volatile int g_reset_q[8][8]; static volatile int g_reset_qn[8];   /* every scheduled reset, so two quick ones are both done */
static void reset_schedule(int i, int at) { if (i >= 0 && i < 8 && g_reset_qn[i] < 8) g_reset_q[i][g_reset_qn[i]++] = at; }
static void reset_racer(int i)
{
    if (i < 0 || i >= I32(RACE, 0x18) || i > 7) return;
    BYTE *rc = *(BYTE **)(RACE + 0x28 + i * 4); if (!rc) return;
    BYTE *sup = *(BYTE **)(rc + 0x88), *car = *(BYTE **)(rc + 0x1e8); if (!sup || !car) return;
    BYTE *fol = ((BYTE *(__fastcall *)(void *, void *, void *))0x004B61F0)(sup, 0, car); if (!fol) return;
    void **vt = *(void ***)fol; ((void (__fastcall *)(void *, void *))vt[0x60 / 4])(fol, 0);
    LOG("reset: racer %d back to its last checkpoint (tick %d)", i, TICKS);
}
static void resets_due(int tick)
{
    for (int i = 0; i < 8; i++) {
        if (g_reset_at[i] >= 0 && tick >= g_reset_at[i]) g_reset_at[i] = -1;
        for (int k = 0; k < g_reset_qn[i]; ) {
            if (tick >= g_reset_q[i][k]) { reset_racer(i); g_reset_q[i][k] = g_reset_q[i][--g_reset_qn[i]]; } else k++;
        }
    }
}
static int racing_now(void)
{
    BYTE *rm = *(BYTE **)0x00554474;
    return *(int *)0x00554450 == 4 && rm && I32(rm, 0x58) == 2 && !*(int *)0x00679FE0;
}
static void reset_keys(void)   /* per frame */
{
    static int was[2];
    if (!cfg_p2remap && *(int *)0x0055C4E4 == 1) return;   /* split screen with player 2 on the numpad cluster: Home and End are his boost and target keys */
    for (int p = 0; p < 2; p++) {
        int down = (GetAsyncKeyState(p ? VK_END : VK_HOME) & 0x8000) != 0;
        int edge = down && !was[p]; was[p] = down;
        if (!edge || !racing_now() || (g_gamewnd && GetForegroundWindow() != g_gamewnd)) continue;
        int n = I32(RACE, 0x18), want = -1, k = 0;
        for (int i = 0; i < n && i < 8; i++) if (I32(RACE, 0x58 + i * 0x344) == 1) { if (k++ == p) { want = i; break; } }
        if (want < 0 || g_reset_at[want] >= 0) continue;
        int rate = *(int *)0x00579140; if (rate <= 0) rate = 30;
        if (I32(RACE, 0) == 2 && NA) {
            int at = TICKS + rate / 2 + 6, msg[3] = { 0x43, at, I32(RACE, 0x4c + want * 0x344 + 4) };   /* racer order differs per PC: send the network id */
            net_send(msg, 12, 0x0b);
            g_reset_at[want] = at; reset_schedule(want, at);
        } else { g_reset_at[want] = TICKS + 1; reset_schedule(want, TICKS + 1); }
        LOG("reset: requested for racer %d at tick %d", want, g_reset_at[want]);
    }
}
/* ---- pause in network races: the game refuses to pause when race type == 2 (0x40B4F1). We let it pause, tell the
   others, and while anyone is paused the lockstep waits for them instead of giving up after a few seconds. ---- */
static volatile int g_remote_paused[8]; static volatile DWORD g_remote_paused_t[8];
static int anyone_paused(void) { DWORD now = GetTickCount(); for (int i = 0; i < 8; i++) if (g_remote_paused[i] && now - g_remote_paused_t[i] < 3000) return 1; return 0; }
static void pause_watch(void)   /* per frame */
{
    static int last = -1; int now = *(int *)0x00679FE0 != 0;
    if (I32(RACE, 0) != 2 || !NA || *(int *)0x00554450 != 4) { last = -1; for (int i = 0; i < 8; i++) g_remote_paused[i] = 0; return; }
    if (last < 0) { last = now; return; }
    static DWORD sent;
    if (now != last || (now && GetTickCount() - sent > 1000)) {   /* repeat while paused: the others stop waiting if it goes quiet */
        int changed = now != last; last = now; sent = GetTickCount(); int msg[2] = { 0x44, now };
        net_send(msg, 8, 0x0b);
        if (changed) LOG("pause: %s (told the other players)", now ? "paused" : "resumed");
    }
    if (anyone_paused() && !now) { lstrcpyA(g_flash, "WAITING - ANOTHER PLAYER PAUSED"); g_flash_until = GetTickCount() + 500; }
}
static void post_race_actions(void);
static const char *extras_track_name(int i);
static volatile int g_map_pick, g_map_pick_depth; static DWORD g_map_pick_t;
static void __stdcall h_TickSet(int *tick)
{
    post_race_actions();
    if (I32(RACE, 0) == 2 && NA) I32(RACE, 0x24) = g_catchup;   /* same catch-up on every PC, whatever the game re-sets */
    if (tick) { resets_due(*tick); drift_tick(*tick); }
    drift_report();
    ((void (__stdcall *)(int *))0x004E7AE0)(tick);
    if (cfg_verbose && tick && I32(RACE, 0) == 2 && *(int *)0x00554450 == 4 && (*tick == 300 || *tick == 600 || *tick == 1200 || *tick == 1800)) {
        for (int i = 0; i < I32(RACE, 0x18) && i < 2; i++) {
            BYTE *rc = *(BYTE **)(RACE + 0x28 + i * 4); if (!rc) continue;
            char buf[3000]; int n = 0; buf[0] = 0;
            for (int k = 0; k < 0x600 && n < 2900; k += 4) {
                float f = *(float *)(rc + k); DWORD u = *(DWORD *)(rc + k);
                if (u && f == f && (f > 0.001f || f < -0.001f) && f < 1e6f && f > -1e6f) n += wsprintfA(buf + n, "%x:%08lx ", k, u);
            }
            LOG("snap t%d racer%d %s", *tick, i, buf);
        }
    }
    if (cfg_force_finish && tick) {   /* debug: every racer crosses the finish line N s after the race starts */
        static int t0 = -1, done; BYTE *rm = *(BYTE **)0x00554474;
        int racing = rm && I32(rm, 0x58) == 2 && *(int *)0x00554450 == 4;
        if (!racing) { t0 = -1; done = 0; }
        else if (t0 < 0 || *tick < t0) { t0 = *tick; done = 0; }
        else if (!done && *tick - t0 >= cfg_force_finish * 30) {
            BYTE *cp = *(BYTE **)(rm + 0x64);
            if (cp) {
                int laps = I32(cp, 0x60), n = I32(cp, 0x138);
                for (int i = 0; i < n && i < 16; i++) {
                    BYTE *e = cp + 0x140 + i * 0x44;
                    if (!I32(e, 0) || !I32(e, 0x40)) continue;
                    if (cfg_force_who >= 0) {
                        int id = i < I32(RACE, 0x18) ? I32(RACE, 0x4c + i * 0x344 + 4) : -2;   /* entries follow racer order */
                        if (id != cfg_force_who) continue;
                    }
                    I32(e, 0x2c) = laps;
                    ((void (__fastcall *)(void *, void *, int, int))0x004BCBA0)(e, 0, laps, 0);
                }
                LOG("debug: forced finish for %d racers at tick %d (laps %d)", n, *tick, laps);
            }
            done = 1;
        }
    }
    { static long lf; static int n; if (g_frames == lf) { if (++n == 15) LOG("ticks: catch-up burst at tick %d", tick ? *tick : -1); } else { lf = g_frames; n = 0; } }
}

static void start_race_manager(void)
{
    BYTE *rm = *(BYTE **)0x00554474;   /* Race Manager */
    net_layout(0);
    if (rm && I32(rm, 0x58) == 10) { I32(rm, 0x58) = 0; LOG("net: race manager started"); }
    else LOG("net: race manager not idle (state %d)", rm ? I32(rm, 0x58) : -1);
}

static void apply_race_info(const int *m)
{
    BYTE *na = NA;
    int host = I32(na, 0x5c) == 1, me = local_id();
    if (!((host && I32(na, 0x60) == 4) || (!host && I32(na, 0x64) == 6))) { LOG("rx 0x16 ignored in state %d/%d", I32(na, 0x60), I32(na, 0x64)); return; }
    int mode = m[1], n = m[5];
    if (n < 1 || n > 8 || (mode == 2 && (m[14] < 0 || m[14] > 10))) { LOG("rx 0x16 rejected (n=%d list=%d)", n, m[14]); return; }
    /* these come from the host and index the game's own tables: refuse values outside them */
    if (m[2] < -1 || m[2] > 4 || (mode != 2 && m[2] < 0) || m[3] < 0 || m[3] > 9 || m[4] < 0 || m[4] > 99 || m[45] < 0 || m[45] > 600) {
        lstrcpyA(g_flash, "RACE NOT STARTED - BAD SETTINGS FROM THE HOST"); g_flash_until = GetTickCount() + 10000;
        LOG("rx 0x16 rejected (world %d track %d laps %d delay %d)", m[2], m[3], m[4], m[45]); return;
    }
    if (!*(BYTE **)0x0054A330) { LOG("rx 0x16 rejected (no input manager)"); return; }
    for (int i = 0; i < n; i++) if (!slot_of(m[6 + i])) { LOG("rx 0x16 rejected (unknown player %d)", m[6 + i]); return; }

    I32(na, 0x27f0) = m[1]; I32(na, 0x27f4) = m[2]; I32(na, 0x27f8) = m[3]; I32(na, 0x27fc) = m[4];
    I32(RACE, 0) = 2; I32(RACE, 4) = 0;   /* network race (the frontend resets this after a race) */
    I32(RACE, 8) = m[1]; I32(RACE, 0xc) = m[2]; I32(RACE, 0x10) = m[3]; I32(RACE, 0x14) = m[4];
    if (mode == 2) {
        I32(na, 0x2a8c) = m[14];
        memcpy(na + 0x2a90, &m[15], 40); memcpy(na + 0x2ab8, &m[25], 40); memcpy(na + 0x2ae0, &m[35], 40);
        I32(RACE, 0x1a6c) = m[14]; I32(RACE, 0x1a70) = 0;
        memcpy(RACE + 0x1a78, &m[15], 40); memcpy(RACE + 0x1aa0, &m[25], 40); memcpy(RACE + 0x1ac8, &m[35], 40);
    }
    I32(RACE, 0x18) = n;
    for (int i = 0; i < n; i++) {
        BYTE *cfg = RACE + i * 0x344, *sl = slot_of(m[6 + i]);
        /* control type: 1 = driven on this PC, 3 = remote player (inputs arrive over the network).
           Only type-1 racers get a camera/HUD/keyboard controls, so each PC drives and views its own car. */
        I32(cfg, 0x4c) = i; I32(cfg, 0x50) = m[6 + i]; I32(cfg, 0x54) = 1; I32(cfg, 0x58) = (m[6 + i] == me) ? 1 : 3; I32(cfg, 0x64) = 0;
        memcpy(cfg + 0x6c, sl + 0x40, 0xbd * 4);       /* car/character */
        memcpy(cfg + 0x370, sl + 0x30, 16);           /* setup */
    }
    {   /* AI racers after the players (same on every PC) */
        int nb = g_bots; if (nb < 0) nb = 0; if (n + nb > 8) nb = 8 - n;
        BYTE *src = slot_of(m[6]);
        for (int k = 0; k < nb; k++) {
            int i = n + k; BYTE *cfg = RACE + i * 0x344;
            I32(cfg, 0x4c) = i; I32(cfg, 0x50) = -1 - k; I32(cfg, 0x54) = 1; I32(cfg, 0x58) = 2; I32(cfg, 0x64) = 0;
            if (src) { memcpy(cfg + 0x6c, src + 0x40, 0xbd * 4); memcpy(cfg + 0x370, src + 0x30, 16); }
        }
        I32(RACE, 0x18) = n + nb;
        if (nb) LOG("race: %d players + %d bots", n, nb);
    }
    I32(na, 0x2b08) = m[46];
    I32(*(BYTE **)0x0054A330, 0x1c) = m[45];         /* input delay (frames) */
    for (int i = 0; i < 8; i++) I32(na, 0xe6c + i * 0x334) = 0;
    if (host) {
        I32(na, 0x60) = 5;
        BYTE *T = (BYTE *)A_TRANSPORT; void **vt = *(void ***)T;
        ((void (__fastcall *)(void *, void *, int))vt[0x3c / 4])(T, 0, 0);   /* stop accepting players */
    } else I32(na, 0x64) = 7;
    rcv_reset(); for (int q_ = 0; q_ < 8; q_++) { g_reset_qn[q_] = 0; g_reset_at[q_] = -1; }
    g_launch_pending = 1;   /* switch to the race at the end of this frame (see h_Present) */
    LOG("rx 0x16: race mode=%d world=%d track=%d laps=%d players=%d delay=%d -> launching", m[1], m[2], m[3], m[4], n, m[45]);
}

static void __cdecl net_receive(const int *m, int size, int sender)
{
    BYTE *na = NA;
    if (!na || !m || size < 4) return;
    int type = m[0];
    if (expected_size(type) != size) {
        if (g_drop_count++ < 50) LOG("rx dropped: type %d size %d from %d (invalid)", type, size, sender);
        if (type >= 0x40 && type <= 0x4f) {   /* our own messages with the wrong size: the other PC runs a different mod build */
            lstrcpyA(g_flash, "OTHER PC HAS A DIFFERENT MOD VERSION - UPDATE BOTH"); g_flash_until = GetTickCount() + 15000;
        }
        return;
    }
    BYTE *sl = slot_of(sender);
    if (!sl) { if (g_drop_count++ < 50) LOG("rx dropped: type 0x%x from unknown player %d", type, sender); return; }
    int me = local_id(), host = I32(na, 0x5c) == 1;
    {   /* race-control messages are only valid from the session host */
        BYTE *T = (BYTE *)A_TRANSPORT; void **vt = *(void ***)T;
        int hostid = ((int (__fastcall *)(void *, void *))vt[0x64 / 4])(T, 0);
        if ((type == 0x15 || type == 0x16 || type == 0x17 || type == 0x19 || type == 0x40 || type == 0x41 || type == 0x1b || type == 0x1c || type == 0x1e) && sender != hostid) {
            if (g_drop_count++ < 50) LOG("rx dropped: type 0x%x from non-host %d (host %d)", type, sender, hostid);
            return;
        }
    }
    switch (type) {
    case 0x04: case 0x02: case 0x03: {
        int bit = type == 4 ? 1 : type == 2 ? 2 : 4;
        if (type == 4) memcpy(sl + 0x04, &m[1], 20);
        if (type == 2) memcpy(sl + 0x40, &m[1], 0xbd * 4);
        if (type == 3) memcpy(sl + 0x30, &m[1], 16);
        I32(sl, 0x20) |= bit;
        int replyflag = m[size / 4 - 1];
        if (!replyflag && sender != me) {   /* tell a new peer about us too */
            DWORD fn = type == 4 ? 0x004940C0 : type == 2 ? 0x00494170 : 0x00494220;
            ((SendTo_t)fn)(na, 0, sender);
        }
        LOG("rx 0x%x from %d (data bits now %d)", type, sender, I32(sl, 0x20));
        break; }
    case 0x29:
        if (m[1] & 1) ((SendTo_t)0x004940C0)(na, 0, sender);
        if (m[1] & 2) ((SendTo_t)0x00494170)(na, 0, sender);
        if (m[1] & 4) ((SendTo_t)0x00494220)(na, 0, sender);
        break;
    case 0x15:
        if (host && I32(na, 0x60) == 2) { I32(na, 0x60) = 3; *(float *)(na + 0xe4c) = 0; }
        else if (!host && I32(na, 0x64) == 4) { I32(na, 0x64) = 5; *(float *)(na + 0xe4c) = 0; }
        LOG("rx 0x15 start-sync -> states %d/%d", I32(na, 0x60), I32(na, 0x64));
        break;
    case 0x0c:
        if (host) { I32(sl, 0x1c) = 1; if (I32(na, 0x60) == 4) I32(sl, 0x28) = 0; }
        LOG("rx 0x0c ready from %d", sender);
        break;
    case 0x0e:
        if (host) I32(sl, 0x1c) = 1;
        break;
    case 0x16:
        apply_race_info(m);
        break;
    case 0x17:
        if (!host && I32(na, 0x64) == 8) { I32(na, 0x64) = 9; start_race_manager(); }
        LOG("rx 0x17 go -> client state %d", I32(na, 0x64));
        break;
    case 0x19: {
        BYTE *d = slot_of(m[1]);
        if (d && (I32(d, 0x2c) == -1 || (unsigned)m[2] < (unsigned)I32(d, 0x2c))) I32(d, 0x2c) = m[2];
        break; }
    case 0x01: {
        BYTE *chat = na + 0xb74;
        ((void (__fastcall *)(void *))0x004950C0)(chat);
        int idx = I32(chat, 0x23c);
        if (idx >= 0 && idx < 10) {
            WORD *line = (WORD *)(chat + (idx + 1) * 0x34);
            memcpy(line, &m[1], 0x30); line[23] = 0;
            hero_chat(sender, line, 24);
            I32(chat, 0x244) = 1;
        }
        break; }
    case 0x40:
        if (!host) { g_lobby_return = 1; LOG("rx 0x40: back to the lobby"); }
        break;
    case 0x43:
        if (m[2] != sender) { if (g_drop_count++ < 50) LOG("rx dropped: player %d asked to reset player %d", sender, m[2]); break; }   /* only your own car */
        if (sender != me) for (int i = 0; i < I32(RACE, 0x18) && i < 8; i++) if (I32(RACE, 0x4c + i * 0x344 + 4) == m[2]) {
            reset_schedule(i, m[1]);
            if (m[1] < TICKS) LOG("reset: request for racer %d (player %d) arrived late (tick %d, now %d)", i, m[2], m[1], TICKS);
            break;
        }
        break;
    case 0x44: {
        if (sender == me) break;
        int k = sender & 7; if (g_remote_paused[k] != (m[1] ? 1 : 0)) LOG("rx pause %d from %d", m[1], sender);
        g_remote_paused[k] = m[1] ? 1 : 0; g_remote_paused_t[k] = GetTickCount();
        break; }
    case 0x45:   /* another player quit from the pause menu: end the race for everyone */
        if (host && sender != me && *(int *)0x00554450 == 4 && !g_lobby_return) {
            ((void (__fastcall *)(void *))0x00494DE0)(na); g_lobby_return = 1; LOG("rx 0x45: player %d quit the race -> everyone back to the lobby", sender);
        }
        break;
    case 0x42:
        if (host) drift_check((int)((sl - (NA + 0xe50)) / 0x334) + 1, m[1], (DWORD)m[2]);
        break;
    case 0x41:
        if (!host) {
            for (int k = 0; k < 8; k++) g_hero[k] = hero_valid(m[1 + k]) ? m[1 + k] : HERO_NONE;
            g_bots = (m[9] >= 0 && m[9] <= 6) ? m[9] : 0; g_race_seed = m[10];
            g_speed_pm = (m[11] >= 50 && m[11] <= 10000) ? m[11] : 1000;
            g_catchup = m[12] ? 1 : 0;
            g_engine_pm = (m[13] >= 0 && m[13] <= 3000) ? m[13] : -1;
            g_grip_pm = (m[14] >= 0 && m[14] <= 3000) ? m[14] : -1;
            g_all_hero = (m[15] == HERO_BERG || m[15] == HERO_MECH) ? m[15] : HERO_NONE;
            g_extras = (m[16] & 0xff) == 1; g_extras_page_sel = (m[16] >> 8) & 0xff; if (g_extras_page_sel >= EXTRAS_PAGES) g_extras_page_sel = 0;
            LOG("rx 0x41: hero table, %d bots, seed %08x, extras %d page %d", g_bots, g_race_seed, g_extras, g_extras_page_sel);
        }
        break;
    case 0x1b: case 0x1c:   /* end-of-race menu: quit (or "next race") -> back to the lobby */
        if (!host) g_lobby_return = 1;
        LOG("rx 0x%x: end of race -> lobby", type);
        break;
    case 0x1e:              /* end-of-race menu: play again */
        g_race_restart = 1; LOG("rx 0x1e: play again");
        break;
    default:
        LOG("rx 0x%x from %d (ignored)", type, sender);
    }
}

/* wrap transport Send (vtable+0x48) to log and to advance the host after "go" */
typedef int (__fastcall *NetSend_t)(void *self, void *edx, const int *data, int size, int flags, int target, void *h);
static NetSend_t o_NetSend;
static volatile long g_txs, g_rxs, g_txf, g_rxf;
static int __fastcall h_NetSend(void *self, void *edx, const int *data, int size, int flags, int target, void *h)
{
    if (data && size == 0xbc && data[0] == 0x16 && NA && I32(NA, 0x5c) == 1) {   /* host: hero table first (same ordered channel) */
        int ht[17] = { 0x41 }; DWORD hh = 0;
        for (int k = 0; k < 8; k++) ht[1 + k] = g_hero[k];
        g_race_seed = (int)(GetTickCount() * 2654435761u) | 1;
        ht[9] = g_bots; ht[10] = g_race_seed;
        ht[11] = g_speed_pm; ht[12] = g_catchup = I32(RACE, 0x24); ht[13] = g_engine_pm; ht[14] = g_grip_pm; ht[15] = g_all_hero; ht[16] = g_extras ? (1 | (g_extras_page_sel << 8)) : 0;
        o_NetSend(self, edx, ht, 68, flags, target, &hh);
    }
    if (data && size == 0x34 && data[0] == 0x01) {   /* our own chat */
        hero_chat(local_id(), (const WORD *)&data[1], 24);
        if (NA && I32(NA, 0x5c) == 1) {   /* host: "bots N" */
            char t[32]; int k = 0; const WORD *w = (const WORD *)&data[1];
            for (int i = 0; i < 24 && w[i] && k < 31; i++) { int c = w[i]; if (c >= 'A' && c <= 'Z') c += 32; t[k++] = (char)(c < 128 ? c : '?'); }
            t[k] = 0;
            int srv = !strncmp(t, "srv", 3);   /* our own server lines ("SRV:ENGINE 1.00 GRIP 1.00") must not re-trigger themselves */
            char *body = strstr(t, ": "); body = body ? body + 2 : t;   /* chat lines are "NAME: text": a racer called BOTS is not a command */
            char *ep = srv ? NULL : strstr(body, "engine"), *gp = srv ? NULL : strstr(body, "grip");
            if (ep) { int v = upg_parse(ep + 6); if (v >= 0) { g_engine_pm = v; g_upg_say = 1; } }
            if (gp) { int v = upg_parse(gp + 4); if (v >= 0) { g_grip_pm = v; g_upg_say = 1; } }
            if (!srv) {   /* host "berg" / "mech" / "normal": everyone */
              int h = hero_match(body);
              if (h == HERO_BERG || h == HERO_MECH) { g_all_hero = h; g_upg_say = 2; }
              else if (h < 0) { if (g_all_hero) g_upg_say = 2; g_all_hero = HERO_NONE; } }
            char *sp = srv ? NULL : strstr(body, "speed");
            if (sp) {
                int pm = speed_parse(sp + 5);
                if (pm) { g_speed_pm = pm; g_speed_say = 1; LOG("host: car speed %d/1000", pm); }
            }
            char *b = srv ? NULL : strstr(body, "bots"); if (!b && !srv) b = strstr(body, "bot ");
            if (b) {
                char *d = b; while (*d && (*d < '0' || *d > '9')) d++;
                int nb = *d ? atoi(d) : 0, np = I32(NA, 0x2800);
                if (nb < 0) nb = 0; if (np + nb > 8) nb = 8 - np; if (nb > 6) nb = 6;
                g_bots = nb;
                int msg[13]; memset(msg, 0, sizeof msg); msg[0] = 0x01;
                char line[48]; wsprintfA(line, "SRV: %d PLAYER%s + %d BOT%s", np, np == 1 ? "" : "S", nb, nb == 1 ? "" : "S");
                WORD *o = (WORD *)&msg[1]; for (int i = 0; line[i] && i < 23; i++) o[i] = (WORD)line[i];
                LOG("host: %s", line);
                int r0 = o_NetSend(self, edx, data, size, flags, target, h);   /* the host's own line first */
                DWORD hh = 0; o_NetSend(self, edx, msg, 0x34, 0x0b, 0, &hh);    /* then the server reply to everyone (incl. us) */
                return r0;
            }
        }
    }
    int r = o_NetSend(self, edx, data, size, flags, target, h);
    if (data && size == 16 && data[0] == -100 && data[1] >= 0 && data[1] < 8) {
        /* input frames [-100, player, keys, frame] go out without guaranteed delivery (flags 0x4a), so a lost packet
           was never resent and the lockstep stalled ~2 s on it. Send the previous two frames again with every new one:
           a single lost packet is then covered 33 ms later. The receiver just stores keys by frame (0x4b7f20), so the
           repeats are harmless. Lost/old copies cost 32 bytes per tick. */
        static int hist[8][2][4]; static int hn[8];
        int id = data[1];
        for (int k = 0; k < hn[id]; k++) if (hist[id][k][3] < data[3] && data[3] - hist[id][k][3] <= 4) { DWORD hh = 0; o_NetSend(self, edx, hist[id][k], 16, flags, target, &hh); }
        if (hn[id] == 2) memcpy(hist[id][1], hist[id][0], 16); else hn[id]++;
        memcpy(hist[id][0], data, 16);
        if (hn[id] == 2 && hist[id][1][3] > hist[id][0][3]) hn[id] = 1;   /* frame counter restarted (new race) */
    }
    static int ntx;
    if (data && size >= 4 && data[0] < 0) { g_txs++; if (size >= 16) g_txf = data[3]; }
    if (data && size >= 4 && data[0] < 0 && ntx++ < 60) LOG("tx sync type %d size %d flags %x to %d [%d %d %d] -> %d", data[0], size, flags, target, size > 4 ? data[1] : 0, size > 8 ? data[2] : 0, size > 12 ? data[3] : 0, r);
    if (data && size >= 4 && data[0] >= 0) {
        LOG("tx 0x%x size %d flags %x to %d -> %d", data[0], size, flags, target, r);
        BYTE *na = NA;
        if (data[0] == 0x17 && na && I32(na, 0x5c) == 1 && I32(na, 0x60) == 6) { I32(na, 0x60) = 7; start_race_manager(); }
    }
    return r;
}


static void state_dump(void)
{
    BYTE *na = NA, *T = (BYTE *)A_TRANSPORT;
    if (!na || I32(na, 0x5c) == 3 || I32(na, 0x5c) == 0) {
        BYTE *g70 = *(BYTE **)0x00554470, *g74 = *(BYTE **)0x00554474;
        LOG("state2: main=%d g70.58=%d g74.58=%d frames=%ld race.type=%d race.n=%d race.4=%d (offline)", *(int *)0x00554450,
            g70 ? I32(g70, 0x58) : -9, g74 ? I32(g74, 0x58) : -9, g_frames, I32(RACE, 0), I32(RACE, 0x18), I32(RACE, 4));
        return;
    }
    char ids[200] = ""; int o = 0;
    for (int i = 0; i < 8; i++) o += wsprintfA(ids + o, "%d/%x ", I32(na, 0xe50 + i * 0x334), I32(na, 0xe70 + i * 0x334));
    LOG("state: na58=%d role=%d host=%d client=%d players=%d dbs=%d | T: conn=%d accept=%d nplay=%d | slots %s",
        I32(na, 0x58), I32(na, 0x5c), I32(na, 0x60), I32(na, 0x64), I32(na, 0x2800), I32(na, 0xdb4),
        I32(T, 0x20), I32(T, 0xd8), I32(T, 0x14), ids);
    BYTE *g70 = *(BYTE **)0x00554470, *g74 = *(BYTE **)0x00554474;
    LOG("state2: main=%d g70.58=%d g74.58=%d frames=%ld race.type=%d race.n=%d race.4=%d | sync tx %ld (f%ld) rx %ld (f%ld) tick %d last[%d %d %d %d]", *(int *)0x00554450,
        g70 ? I32(g70, 0x58) : -9, g74 ? I32(g74, 0x58) : -9, g_frames, I32(RACE, 0), I32(RACE, 0x18), I32(RACE, 4), g_txs, g_txf, g_rxs, g_rxf, TICKS, g_rcv_last[0], g_rcv_last[1], g_rcv_last[2], g_rcv_last[3]);

}
/* log DirectPlay system messages going into the game's handler */
typedef HRESULT (WINAPI *DPHandler_t)(void *ctx, DWORD type, void *msg);
static HRESULT WINAPI h_DPHandler(void *ctx, DWORD type, void *msg)
{
    HRESULT r = ((HRESULT (WINAPI *)(void *, DWORD, void *))0x004F2FD0)(ctx, type, msg);
    if (type == 0xFFFF0011 && msg) {
        DWORD *m = (DWORD *)msg; BYTE *d = (BYTE *)m[3];
        if (d && m[4] >= 24 && *(int *)(d + 8) == -100) {
            int id = *(int *)(d + 12), fr = *(int *)(d + 20);
            if (id >= 0 && id < 8 && fr >= 0) {
                g_rcv[id][fr & 0x3fff] = fr; g_rcv_time[id] = GetTickCount();
                if (g_rcv_last[id] < 0 || fr < g_rcv_last[id] - 1000) g_rcv_first[id] = fr;   /* stream (re)started */
                if (fr > g_rcv_last[id] || fr < g_rcv_last[id] - 1000) g_rcv_last[id] = fr;
            }
        }
    }
    static int rxn;
    if (type == 0xFFFF0011 && msg) { DWORD *m = (DWORD *)msg; BYTE *d = (BYTE *)m[3]; if (d && m[4] >= 24 && *(int *)(d + 8) < 0) { g_rxs++; g_rxf = *(int *)(d + 20); } }
    if (type == 0xFFFF0011 && msg && rxn < 60) {
        DWORD *m = (DWORD *)msg; BYTE *d = (BYTE *)m[3]; DWORD n = m[4];
        if (d && n >= 12) { rxn++; LOG("dp rx from %08lx size %lu type %d [%d %d %d]", m[1], n, *(int *)(d + 8), n >= 16 ? *(int *)(d + 12) : 0, n >= 20 ? *(int *)(d + 16) : 0, n >= 24 ? *(int *)(d + 20) : 0); }
    }
    if (type != 0xFFFF0011 && type != 0xFFFF0014)   /* not RECEIVE / SEND_COMPLETE */
        LOG("dp msg %08lx -> %08lx%s", type, r, type == 0xFFFF0005 ? " (CONNECT_COMPLETE)" : "");
    if (type == 0xFFFF0005 && msg) LOG("  connect result hr=%08lx", ((DWORD *)msg)[3]);
    return r;
}

static int g_net_state = 0;   /* 0 = not tried, 1 = ok, -1 = failed */

static int dpnet_installed(void)
{
    HKEY k;
    if (RegOpenKeyExA(HKEY_CLASSES_ROOT, "CLSID\\{286F484D-375E-4458-A272-B138E2F80A6A}", 0, KEY_READ, &k) == ERROR_SUCCESS) {
        RegCloseKey(k); return 1;
    }
    return 0;
}

/* online name: the lobby list and chat use the profile's racer name (UTF-16, default "1UP") */
static void set_profile_name(void)
{
    BYTE *pr = *(BYTE **)0x0053E3BC;
    if (!pr || !cfg_name[0]) return;
    WORD *w = (WORD *)(pr + 4); int n = 0;
    for (const char *c = cfg_name; *c && n < 8; c++) {
        char ch = *c; if (ch >= 'a' && ch <= 'z') ch -= 32;
        if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == ' ' || ch == '-' || ch == '.' || ch == '!') w[n++] = (WORD)ch;
    }
    if (!n) return;
    w[n] = 0;
    LOG("net: racer name set to %s (max 8 letters/digits)", cfg_name);
}

static int net_bootstrap(void)
{
    set_profile_name();
    if (g_net_state) return g_net_state > 0;
    g_net_state = -1;

    unsigned char *T = (unsigned char *)A_TRANSPORT;
    if (*(DWORD *)T != 0x00535BE8u) { LOG("net: transport vtable unexpected (%08lx)", *(DWORD *)T); return 0; }
    if (!dpnet_installed())
        LOG("net: DirectPlay COM class not registered - enable Windows feature 'DirectPlay'");

    CoInitialize(NULL);

    /* cfg: players, sessions, devices, SPs, pktCount, queue, largePkt, smallPkt, -, recvBuf */
    static int cfg[10] = { 8, 16, 16, 8, 256, 256, 4096, 512, 0, 65536 };
    g_state_dump = state_dump;
    if (bytes_are(0x004B1684, "68d02f4f00")) { DWORD hp = (DWORD)h_DPHandler; write_mem((void *)0x004B1685, &hp, 4); }
    int ok = ((NetInit_t)A_NET_INIT)(T, 0, cfg, (int)net_receive);
    { void **tv = *(void ***)T; if (tv[0x48/4] != (void *)h_NetSend) { o_NetSend = (NetSend_t)tv[0x48/4]; void *pp = (void *)h_NetSend; write_mem(&tv[0x48/4], &pp, 4); } }
    LOG("net: transport Init -> %d", ok);
    if (!ok) {
        MessageBoxA(NULL,
            "DirectPlay could not be started, so the Network menu is unavailable.\n\n"
            "Run Play.bat once and let it enable the Windows 'DirectPlay' feature\n"
            "(Control Panel > Turn Windows features on or off > Legacy Components > DirectPlay).",
            "LR2 Reloaded", MB_OK | MB_ICONWARNING);
        return 0;
    }

    int nsp = *(int *)(T + 0x38);
    unsigned char *sps = *(unsigned char **)(T + 0x30);
    int tcp = -1;
    for (int i = 0; i < nsp; i++) {
        if (memcmp(sps + i * 0x9c, &CLSID_DP8SP_TCPIP_, 16) == 0) { tcp = i; break; }
    }
    LOG("net: %d service providers, TCP/IP index %d", nsp, tcp);
    if (tcp < 0) return 0;

    int nparams = *(int *)(sps + tcp * 0x9c + 0x98);
    char portstr[16]; wsprintfA(portstr, "%d", cfg_port);
    char *vals[4] = { portstr, portstr, portstr, portstr };
    ok = ((SelectSP_t)A_NET_SELECTSP)(T, 0, tcp, nparams, vals);
    LOG("net: SelectSP(%d, %d) -> %d", tcp, nparams, ok);
    if (!ok) return 0;

    void *hostAddr = *(void **)(T + 0x40);   /* where EnumHosts looks        */
    void *devAddr  = *(void **)(T + 0x44);   /* our local listening address  */
    DWORD port = (DWORD)cfg_port;
    HRESULT hr;
    if (cfg_joinip[0]) {
        WCHAR wip[128];
        MultiByteToWideChar(CP_ACP, 0, cfg_joinip, -1, wip, 128);
        hr = addr_add(hostAddr, L"hostname", wip, (DWORD)((lstrlenW(wip) + 1) * sizeof(WCHAR)), DPNA_DATATYPE_STRING);
        LOG("net: join target set from the ini (hr=%08lx)", hr);   /* logs get shared: keep addresses out */
        hr = addr_add(hostAddr, L"port", &port, 4, DPNA_DATATYPE_DWORD);
        LOG("net: join target port=%lu (hr=%08lx)", port, hr);
        if (cfg_localport >= 0) {
            DWORD lp = (DWORD)cfg_localport;
            hr = addr_add(devAddr, L"port", &lp, 4, DPNA_DATATYPE_DWORD);
            LOG("net: local port=%lu (hr=%08lx)", lp, hr);
        }
    } else {
        DWORD lp = cfg_localport >= 0 ? (DWORD)cfg_localport : port;
        hr = addr_add(devAddr, L"port", &lp, 4, DPNA_DATATYPE_DWORD);
        LOG("net: hosting on UDP port %lu (hr=%08lx)", lp, hr);
        hr = addr_add(hostAddr, L"port", &port, 4, DPNA_DATATYPE_DWORD);
    }

    /* never let DirectPlay open router ports by itself (UPnP) */
    DWORD trav = 0;  /* DPNA_TRAVERSALMODE_NONE */
    hr = addr_add(devAddr, L"traversalmode", &trav, 4, DPNA_DATATYPE_DWORD);
    LOG("net: UPnP/NAT traversal disabled (hr=%08lx)", hr);
    void *peer = *(void **)(T + 4);
    if (peer) {
        void **vt = *(void ***)peer;
        if (vt[9] != (void *)h_DPHost) { o_DPHost = (DPHost_t)vt[9]; void *pp = (void *)h_DPHost; write_mem(&vt[9], &pp, 4); }
    }

    /* Mark the network app layer as available (enables the menu item) */
    unsigned char *NL = *(unsigned char **)A_NETLAYER_PTR;
    if (NL) {
        ((void (__fastcall *)(void *))0x004936D0)(NL);   /* reset lobby player slots to empty (-1) */
        LOG("net: network layer state was %d -> 7", *(int *)(NL + 0x58));
        *(int *)(NL + 0x58) = 7;
    }
    g_net_state = 1;
    return 1;
}

/* Main menu "2 Player" now goes to menu 3 (2 Player / Network); we start the
 * network layer right before that menu is built. */
static void __fastcall h_GotoMenu_2P(void *self, void *edx, int id, int a, int b)
{
    (void)edx;
    if (cfg_network) net_bootstrap();
    ((GotoMenu_t)A_GOTO_MENU)(self, 0, id, a, b);
}

/* --------------------------------------------------------- DirectInput */
typedef HRESULT (WINAPI *DirectInput8Create_t)(HINSTANCE, DWORD, REFIID, LPVOID *, LPUNKNOWN);
static DirectInput8Create_t o_DirectInput8Create;
static HMODULE g_real_dinput;

typedef HRESULT (WINAPI *CreateDevice_t)(void *self, REFGUID g, void **dev, void *outer);
typedef HRESULT (WINAPI *GetDeviceState_t)(void *self, DWORD cb, void *data);
static CreateDevice_t o_CreateDevice;
static GetDeviceState_t o_GetDeviceState;
static void *g_keyboard;

static const GUID GUID_SysKeyboard_ = {0x6F1D2B61, 0xD5A0, 0x11CF, {0xBF,0xC7,0x44,0x45,0x53,0x54,0x00,0x00}};

/* Player 2 on letter keys (local split screen). Game's P2 defaults are the
 * numpad + Ins/Home/PgUp/Del/End/PgDn; we press those virtually. */
static const unsigned char p2map[][2] = {
    {0x1E, 0x4B}, /* A      -> Num4  steer left   */
    {0x20, 0x4D}, /* D      -> Num6  steer right  */
    {0x11, 0x48}, /* W      -> Num8  accelerate   */
    {0x1F, 0x50}, /* S      -> Num2  reverse      */
    {0x2A, 0x4C}, /* LShift -> Num5  brake        */
    {0x10, 0xD2}, /* Q      -> Ins   use power-up */
    {0x12, 0xC7}, /* E      -> Home  brick boost  */
    {0x13, 0xC9}, /* R      -> PgUp  talk         */
    {0x2C, 0xD3}, /* Z      -> Del   look behind  */
    {0x2D, 0xCF}, /* X      -> End   next target  */
    {0x2E, 0xD1}, /* C      -> PgDn  prev target  */
};


/* ---------------------------------------------------------- test harness */
/* Only when [Debug] TestHarness=<name> is set (test profiles). Reads
 * ..\_work\runner\game-<name>.txt : lines "KEY <dik hex> <polls>", "WAIT <polls>",
 * "SHOT <label>", "MEM <hexaddr> <len>". Output: ..\_work\runner\<name>-*.bmp, log. */

static DWORD g_hold[256]; static unsigned char g_holdn[256];  /* keys stay down for the time AND at least this many polls */               /* tick until which each key is held (harness times are 1/60 s) */
static int g_cp_last, g_cp_lap; static float g_cp_prev[3]; static int g_cp_have;
static DWORD g_racestart_t, g_launch_t; static int g_green_logged;
#define FE_DEPTH(fe)   I32(fe, 0x198)
#define FE_SCREEN(fe)  I32(fe, 0x44 + FE_DEPTH(fe) * 0x14)
#define FE_CURSOR(fe)  I32(fe, 0x50 + FE_DEPTH(fe) * 0x14)
static int extras_track(void);
static int g_script_lines;   /* lines read from game-<name>.txt */
static DWORD g_settle = 1500;   /* wait after every menu change (QuickRace: shorter) */
static char g_queue[400][96]; static int g_qn, g_qi; static DWORD g_wait;  /* tick until which the harness waits */ static DWORD g_until_t0;
static DWORD g_lastpoll;

static DWORD WINAPI quit_guard(LPVOID u) { (void)u; Sleep(4000); TerminateProcess(GetCurrentProcess(), 0); return 0; }
static void harness_quit(void)     /* clean ExitProcess; a guard thread hard-kills if shutdown hangs */
{
    LOG("harness: exiting (pid %lu)", GetCurrentProcessId());
    CreateThread(NULL, 0, quit_guard, NULL, 0, NULL);
    ExitProcess(0);
}

/* QuickRace: drive the frontend at full speed to a race. Menu path (ids from
 * fe+0x19c): 1 title/main -> 2 one-player (down = ARCADE) -> 1b world select
 * -> 1c track select -> 1d laps -> 1f -> 20 racer -> 21 -> 22 confirm -> race.
 * "extras:N" = world row 5, EXTRAS page (N-1)/4 (via MORE, row 4), slot (N-1)%4.
 * "world:W track:T" = world row W (0 = first), track row T-1 on page 0. */
static int g_quick_on, g_quick_rounds; static int g_prev_state = -1;
static void qpush(const char *fmt, int a)
{
    if (g_qn < 400) wsprintfA(g_queue[g_qn++], fmt, a);
}
static void quick_queue(int from_title)
{
    int wrow = 5, page = 0, slot = 0, n = 0, w = 0, t = 0;
    if (sscanf(cfg_quick, "extras:%d", &n) == 1 && n >= 1) { page = (n - 1) / 4; slot = (n - 1) % 4; }
    else if (sscanf(cfg_quick, "world:%d track:%d", &w, &t) == 2 && t >= 1) { wrow = w; slot = t - 1; }
    else { LOG("quickrace: bad QuickRace=%s (use extras:N or world:W track:T)", cfg_quick); return; }
    g_qn = g_qi = 0; g_settle = 450; g_quick_on = 1;
    if (from_title) { qpush("PRESS 1c %x", 1); qpush("PRESS 1c %x", 2); }
    else qpush("GOTO %x", 2);
    qpush("KEY d0 %u", 2); qpush("WAIT %u", 12);
    qpush("PRESS 1c %x", 0x1b);
    qpush("CURSOR %u", wrow); qpush("WAIT %u", 10);      /* set the highlighted row directly (the list can open on a remembered row) */
    qpush("PRESS 1c %x", 0x1c);
    qpush(wrow == 5 && n ? "EXTRASCHECK 1" : "EXTRASCHECK 0", 0);   /* a dropped key lands on the wrong world: start over */
    for (int p = 0; p < page; p++) {
        qpush("CURSOR %u", 4); qpush("WAIT %u", 10);    /* MORE */
        qpush("KEY 1c %u", 2); qpush("WAIT %u", 30);
    }
    qpush("CURSOR %u", slot); qpush("WAIT %u", 10);
    qpush("PRESS 1c %x", 0x1d);
    if (wrow == 5 && n) qpush("TRACKCHECK %u", n);   /* the track list can open on a remembered entry: verify the pick */
    if (cfg_qlaps > 0) qpush("SETLAPS %u", cfg_qlaps);
    qpush("PRESS 1c %x", 0x1f); qpush("PRESS 1c %x", 0x20); qpush("PRESS 1c %x", 0x21); qpush("PRESS 1c %x", 0x22);
    if (cfg_qlaps > 0) qpush("SETLAPS %u", cfg_qlaps);
    if (cfg_qbots >= 0) qpush("SETRACERS %u", cfg_qbots + 1);
    qpush("PRESSRACE %x", 0x1c);   /* confirm, repeated until the race loads (a single press is sometimes dropped) */
    qpush("QUICKDONE", 0);
    LOG("quickrace: %s (world row %d, page %d, slot %d, laps %d, bots %d), %d steps", cfg_quick, wrow, page, slot, cfg_qlaps, cfg_qbots, g_qn);
}

static void harness_poll(unsigned char *keys)
{
    if (!cfg_harness[0]) return;
    DWORD now = GetTickCount();
    if (g_posevery && now - g_poslast >= g_posevery) { g_poslast = now; if (!g_poslog) g_poslog = 1; }
    if (g_poslog) {
        BYTE *rc = *(BYTE **)(RACE + 0x28); float *p = rc ? ((float *(__fastcall *)(BYTE *))(*(void ***)rc)[0x54 / 4])(rc) : NULL;
        if (p) LOG("harness: pos %.2f %.2f %.2f", p[0], p[1], p[2]);
        if (g_posall) {   /* every racer: racer pointers at RACE+0x28 + 4*i (as in 0x438be0) */
            char b[2048]; int o = wsprintfA(b, "harness: posall");
            int n = I32(RACE, 0x18); if (n > 8) n = 8;
            for (int i = 0; i < n; i++) {
                BYTE *r = *(BYTE **)(RACE + 0x28 + i * 4); float *q = (r && !IsBadReadPtr(r, 0x160)) ? (float *)(r + 0x14c) : NULL;
                if (q) o += snprintf(b + o, 200, " %d:%.1f,%.1f,%.1f", i, q[0], q[1], q[2]);
            }
            if (g_have_mats) { const float *m = g_mview;   /* camera position from the last VIEW matrix */
                o += snprintf(b + o, 200, " cam:%.1f,%.1f,%.1f", -(m[12] * m[0] + m[13] * m[1] + m[14] * m[2]), -(m[12] * m[4] + m[13] * m[5] + m[14] * m[6]), -(m[12] * m[8] + m[13] * m[9] + m[14] * m[10])); }
            LOG("%s", b);
        }
        g_poslog--;
    }
    {   /* game state: 4 = in race. QuickRace timing and reload after a race */
        int st = *(int *)0x00554450;
        static int started;
        if (!started) { started = 1; if (cfg_autopilot) g_autopilot = 1; if (cfg_quick[0]) quick_queue(1); }
        if (st != g_prev_state) {
            LOG("harness: game state %d -> %d (%lu ms since launch)", g_prev_state, st, now - g_launch_t);
            if (st == 4 && g_quick_on) { g_quick_rounds++; g_green_logged = 0; g_racestart_t = now; }
            if (g_prev_state == 4 && st != 4 && g_quick_on) { g_cp_last = 0; g_cp_lap = 0; g_cp_have = 0; }
            g_prev_state = st;
        }
        if (g_quick_on && st == 4 && !g_green_logged) {   /* first real movement of the player car = green light */
            BYTE *rc = *(BYTE **)(RACE + 0x28); float *p = rc ? ((float *(__fastcall *)(BYTE *))(*(void ***)rc)[0x54 / 4])(rc) : NULL;
            static float p0[3]; static int have;
            if (p) {
                if (!have || now - g_racestart_t < 50) { memcpy(p0, p, 12); have = 1; }
                else if (fabsf(p[0] - p0[0]) + fabsf(p[2] - p0[2]) > 0.5f) {
                    g_green_logged = 1; have = 0;
                    LOG("quickrace: car moving (green) at %lu ms since launch, %lu ms after race load", now - g_launch_t, now - g_racestart_t);
                }
            }
        }
        if (g_quick_on && g_fe && g_quick_rounds && g_prev_state != 4 && g_qi >= g_qn && *(int *)(g_fe + 0x19c) == 1) {
            LOG("quickrace: back at the main menu - reloading the race"); quick_queue(0);
        }
    }
    if (now - g_lastpoll > 250) {           /* pick up new commands */
        g_lastpoll = now;
        HANDLE f = CreateFileA(g_hcmd, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            char buf[4096]; DWORD n = 0; ReadFile(f, buf, sizeof buf - 1, &n, NULL); buf[n] = 0; CloseHandle(f);
            DeleteFileA(g_hcmd);
            char *line = strtok(buf, "\r\n");
            while (line && g_qn < 400) { lstrcpynA(g_queue[g_qn++], line, 96); line = strtok(NULL, "\r\n"); g_script_lines++; }
        }
    }
    for (int i = 0; i < 256; i++) if (g_hold[i] && ((int)(g_hold[i] - now) > 0 || g_holdn[i])) { keys[i] = 0x80; if (g_holdn[i]) g_holdn[i]--; } else g_hold[i] = 0;
    if (g_fe && *(int *)(g_fe + 0x19c) != g_lastmenu) { g_lastmenu = *(int *)(g_fe + 0x19c); LOG("harness: menu %x", g_lastmenu); memset(g_hold, 0, sizeof g_hold); memset(g_holdn, 0, sizeof g_holdn); memset(keys, 0, 256); if ((int)(g_wait - (now + g_settle)) < 0) g_wait = now + g_settle; return; }
    if ((int)(g_wait - now) > 0) return;
    if (g_quick_on && g_script_lines && g_qi >= g_qn) {   /* QuickRace + script: exit when the script is done */
        static DWORD done_t; if (!done_t) done_t = now;
        if (now - done_t > 1000) { LOG("quickrace: harness script finished - game exits"); harness_quit(); }
    }
    while (g_qi < g_qn) {
        char *c = g_queue[g_qi++]; unsigned a = 0, b = 0; char lab[64];
        if (sscanf(c, "KEY %x %u", &a, &b) == 2 && a < 256) { g_hold[a] = now + (b ? b : 2) * 1000 / 60; g_holdn[a] = 6; keys[a] = 0x80; LOG("harness: key %02x x%u", a, b); return; }
        if (sscanf(c, "WAIT %u", &b) == 1) { g_wait = now + b * 1000 / 60; return; }
        if (sscanf(c, "SHOT %63s", lab) == 1) { lstrcpyA(g_shot_label, lab); g_shot_pending = 1; continue; }
        if (sscanf(c, "PRESS %x %x", &a, &b) == 2 && a < 256) {   /* press key a every 1.5 s until menu b */
            static DWORD next;
            int cur = g_fe ? *(int *)(g_fe + 0x19c) : -1;
            unsigned a2 = 0, b2 = 0;   /* the game already skipped ahead to the NEXT step's menu (language screen skipped): this step is done */
            if (cur != (int)b && g_qi < g_qn && sscanf(g_queue[g_qi], "PRESS %x %x", &a2, &b2) == 2 && cur == (int)b2) { LOG("harness: menu %x already reached - skipping PRESS for %x", cur, b); g_until_polls = 0; continue; }
            if (!g_until_polls) { g_until_polls = 1; g_until_t0 = now; next = now; }
            if (cur != (int)b && now - g_until_t0 < 60000) {
                if ((int)(now - next) >= 0) { g_hold[a] = now + 100; g_holdn[a] = 6; keys[a] = 0x80; next = now + 1500; LOG("harness: press %02x (waiting for menu %x, now %x)", a, b, cur); }
                g_qi--; return;
            }
            if (cur != (int)b) LOG("harness: PRESS %02x %x timed out (menu %x)", a, b, cur);
            g_until_polls = 0; g_wait = now + (g_quick_on && g_settle < 700 ? g_settle : 700); return;
        }
        if (sscanf(c, "PRESSRACE %x", &a) == 1 && a < 256) {   /* press key a every 1.5 s until the game state is "race" (4) */
            static DWORD next2;
            if (!g_until_polls) { g_until_polls = 1; g_until_t0 = now; next2 = now; }
            if (*(int *)0x00554450 != 4 && now - g_until_t0 < 30000) {
                int cur = g_fe ? *(int *)(g_fe + 0x19c) : -1;
                if ((int)(now - next2) >= 0 && cur == 0x22) { g_hold[a] = now + 100; g_holdn[a] = 6; keys[a] = 0x80; next2 = now + 1500; LOG("harness: press %02x (waiting for the race)", a); }
                g_qi--; return;
            }
            g_until_polls = 0; return;
        }
        if (sscanf(c, "UNTIL %x", &a) == 1) {
            int cur = g_fe ? *(int *)(g_fe + 0x19c) : -1;
            if (!g_until_polls) { g_until_polls = 1; g_until_t0 = now; }
            if (cur != (int)a && now - g_until_t0 < 60000) { g_qi--; return; }
            if (cur != (int)a) LOG("harness: UNTIL %x timed out (menu %x)", a, cur);
            g_until_polls = 0; g_wait = now + 1500; return;
        }
        if (sscanf(c, "UNTILPLAYERS %u", &b) == 1) {
            BYTE *na = *(BYTE **)0x005544B0;
            if (!g_until_polls) { g_until_polls = 1; g_until_t0 = now; }
            if ((!na || *(int *)(na + 0x2800) < (int)b) && now - g_until_t0 < 300000) { g_qi--; return; }
            g_until_polls = 0; g_wait = now + 1000; LOG("harness: players ready"); return;
        }
        if (sscanf(c, "GOTO %x", &a) == 1 && !g_fe) { g_qi--; return; }   /* menus not up yet */
        if (sscanf(c, "GOTO %x", &a) == 1 && g_fe) {
            if (a >= 3) net_bootstrap();
            ((void (__fastcall *)(void *, void *, int, int, int))0x0041DBF0)(g_fe, 0, a, -1, 0);
            LOG("harness: goto menu %x", a); g_wait = now + 1000; return;
        }
        if (!strncmp(c, "TYPE ", 5) && g_gamewnd) {   /* typed text (chat box): WM_CHAR, '|' = Enter */
            for (const char *t = c + 5; *t; t++) {
                if (*t == '|') { PostMessageA(g_gamewnd, WM_KEYDOWN, VK_RETURN, 0x001C0001); PostMessageA(g_gamewnd, WM_CHAR, '\r', 0x001C0001); PostMessageA(g_gamewnd, WM_KEYUP, VK_RETURN, 0xC01C0001); }
                else PostMessageA(g_gamewnd, WM_CHAR, (unsigned char)*t, 1);
            }
            LOG("harness: typed '%s'", c + 5); g_wait = now + 500; return;
        }
        if (!strcmp(c, "PROFILE")) { BYTE *pr = *(BYTE **)0x0053E3BC; if (pr) { char hx[100]; int o = 0; for (int k = 0; k < 24; k++) o += wsprintfA(hx + o, "%02x", pr[4 + k]); LOG("harness: profile name bytes %s", hx); } continue; }
        if (sscanf(c, "BOTS %u", &b) == 1) { g_bots = (int)b; LOG("harness: bots %u", b); continue; }
        if (!strcmp(c, "NETQUIT")) {   /* host: same as picking Quit on the end-of-race menu */
            g_netquit = 1; LOG("harness: netquit requested");
            g_wait = now + 500; return;
        }
        if (!strcmp(c, "STATE")) { if (g_state_dump) g_state_dump(); continue; }
        {   float tx, ty, tz; unsigned fr;          /* TP x y z: put the player's car at a world point (collision tests) */
            if (sscanf(c, "TP %f %f %f", &tx, &ty, &tz) == 3) {
                BYTE *rc = *(BYTE **)(RACE + 0x28); float *p = rc ? ((float *(__fastcall *)(BYTE *))(*(void ***)rc)[0x54 / 4])(rc) : NULL;
                if (p) { LOG("harness: TP from %.1f %.1f %.1f to %.1f %.1f %.1f", p[0], p[1], p[2], tx, ty, tz); p[0] = tx; p[1] = ty; p[2] = tz; }
                else LOG("harness: TP - no player car");
                continue;
            }
            if (sscanf(c, "POSLOG %u", &fr) == 1) { g_poslog = fr; continue; }
            if (sscanf(c, "POSEVERY %u", &fr) == 1) { g_posevery = fr; continue; }      /* log the car position every n ms (0 = off) */
            if (sscanf(c, "SETLAPS %u", &fr) == 1 && fr >= 1 && fr <= 20) { I32(RACE, 0x14) = fr; LOG("harness: laps %u", fr); continue; }
            if (sscanf(c, "SETRACERS %u", &fr) == 1 && fr >= 1 && fr <= 8) { I32(RACE, 0x18) = fr; LOG("harness: racers %u", fr); continue; }
            if (!strcmp(c, "RESTART")) {                 /* the game's own "restart race" (single player) */
                BYTE *rm = *(BYTE **)0x00554474;
                if (rm && *(int *)0x00554450 == 4) { ((void (__fastcall *)(void *, void *, int))0x0040E830)(rm, 0, 0); LOG("harness: race restarted"); g_cp_last = 0; g_cp_lap = 0; g_cp_have = 0; }
                else LOG("harness: RESTART - not in a race");
                continue;
            }
            if (!strcmp(c, "QUIT")) { LOG("harness: QUIT - game exits"); harness_quit(); }
            if (!strcmp(c, "EXIT")) { LOG("harness: EXIT - closing this game instance only"); TerminateProcess(GetCurrentProcess(), 0); }
            if (sscanf(c, "CURSOR %u", &fr) == 1 && g_fe && FE_DEPTH(g_fe) > 0) {   /* move the menu highlight to row fr */
                int old = FE_CURSOR(g_fe);
                if (old != (int)fr) {
                    ((void (__fastcall *)(void *, void *, int, int))0x004235A0)(g_fe, 0, old, 0);
                    ((void (__fastcall *)(void *, void *, int, int))0x004235A0)(g_fe, 0, fr, 1);
                    FE_CURSOR(g_fe) = fr;
                }
                LOG("harness: menu %x cursor %d -> %u", FE_SCREEN(g_fe), old, fr); g_wait = now + 200; return;
            }
            if (sscanf(c, "TRACKCHECK %u", &fr) == 1) {
                static int tretries; int got = extras_track();
                if (g_extras && got != (int)fr && tretries < 1) { tretries++; LOG("quickrace: picked EXTRAS track %d, wanted %u", got, fr); continue; }
                LOG("quickrace: EXTRAS track %d confirmed", got); continue;
            }
            if (sscanf(c, "EXTRASCHECK %u", &fr) == 1) {
                static int retries;
                if (fr && !g_extras && retries < 1) { retries++; LOG("quickrace: wrong world picked (not EXTRAS)"); }
                continue;
            }
            if (!strcmp(c, "QUICKDONE")) { g_settle = 1500; LOG("quickrace: menus done at %lu ms since launch", now - g_launch_t); continue; }
            if (!strcmp(c, "RELOAD") && cfg_quick[0]) { quick_queue(0); return; }
            if (sscanf(c, "OVERLAY %u", &fr) == 1) { g_dbg_on = fr != 0; LOG("harness: overlay %u", fr); continue; }
            if (sscanf(c, "POSALL %u", &fr) == 1) { g_posall = fr; continue; }
            if (!strcmp(c, "AUTOPILOT")) { g_autopilot = 1; LOG("harness: autopilot for racer 0 in the next race"); continue; }   /* log the car position every frame for n frames */
        }
        if (sscanf(c, "MEM %x %u", &a, &b) == 2 && b <= 256 && !IsBadReadPtr((void *)a, b)) {
            char hex[800]; int o = 0; for (unsigned k = 0; k < b; k++) o += wsprintfA(hex + o, "%02x", ((unsigned char *)a)[k]);
            LOG("harness: mem %08x: %s", a, hex); continue;
        }
        LOG("harness: bad command '%s'", c);
    }
    if (g_qi >= g_qn) g_qi = g_qn = 0;
}

static HRESULT WINAPI h_GetDeviceState(void *self, DWORD cb, void *data)
{
    HRESULT hr = o_GetDeviceState(self, cb, data);
    if (cfg_harness[0] && self == g_keyboard && cb == 256) {
        if (hr != S_OK) { memset(data, 0, 256); hr = S_OK; }   /* background test window */
        harness_poll((unsigned char *)data);
    }
    if (hr == S_OK && self == g_keyboard && cb == 256) {   /* single player: type speed2x while paused */
        static unsigned char prev[256]; char *typed = g_typed;
        BYTE *fe = *(BYTE **)0x005544A8; unsigned char *k = (unsigned char *)data;
        static const unsigned char dik[26] = { 0x1E,0x30,0x2E,0x20,0x12,0x21,0x22,0x23,0x17,0x24,0x25,0x26,0x32,0x31,0x18,0x19,0x10,0x13,0x1F,0x14,0x16,0x2F,0x11,0x2D,0x15,0x2C };
        if (fe && I32(fe, 0x19c) == 0x23 && *(int *)0x00679FE0 && I32(RACE, 0) != 2) {
            static const unsigned char dikn[11] = { 0x0B,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A,0x34 };   /* 0-9 and '.' */
            if ((k[0x0E] & 0x80) && !(prev[0x0E] & 0x80)) {   /* Backspace */
                memmove(typed + 1, typed, TYPED_N - 2); typed[0] = 0;
            }
            for (int c = 0; c < 11; c++) if ((k[dikn[c]] & 0x80) && !(prev[dikn[c]] & 0x80)) {
                memmove(typed, typed + 1, TYPED_N - 2); typed[TYPED_N - 2] = (char)(c < 10 ? '0' + c : '.');
            }
            for (int c = 0; c < 26; c++) if ((k[dik[c]] & 0x80) && !(prev[dik[c]] & 0x80)) {
                memmove(typed, typed + 1, TYPED_N - 2); typed[TYPED_N - 2] = (char)('a' + c);
                if (c == 'x' - 'a') {   /* "speed2x", "speed0.5x": car speed, applies straight away */
                    char t[TYPED_N + 1]; int z = 0; for (size_t q = 0; q < TYPED_N; q++) if (typed[q]) t[z++] = typed[q]; t[z] = 0;
                    char *sp = strstr(t, "speed"); int pm = sp ? speed_parse(sp + 5) : 0;
                    if (pm) { g_offline_speed_pm = pm; memset(typed, 0, TYPED_N); LOG("single player: car speed %d/1000", pm); MessageBeep(MB_OK);
                        char v[16]; speed_text(pm, v); wsprintfA(g_flash, "CAR SPEED X%s", v); g_flash_until = GetTickCount() + 5000; continue; }
                }
            }
        }
        memcpy(prev, k, 256);
    }
    if (hr == S_OK && self == g_keyboard && cb == 256 && cfg_p2remap) {
        /* only while a local 2-player game is set up (game type == 1) */
        if (*(int *)0x0055C4E4 == 1) {
            unsigned char *k = (unsigned char *)data;
            for (size_t i = 0; i < sizeof p2map / sizeof p2map[0]; i++)
                if (k[p2map[i][0]] & 0x80) k[p2map[i][1]] = 0x80;
        }
    }
    return hr;
}

/* test copies run in background windows: the keyboard can't be acquired there,
   so report success and let the harness supply the keys */
typedef HRESULT (WINAPI *Acquire_t)(void *self);
static Acquire_t o_Acquire;
static HRESULT WINAPI h_Acquire(void *self)
{
    HRESULT hr = o_Acquire(self);
    if (cfg_harness[0] && self == g_keyboard && FAILED(hr)) hr = S_OK;
    return hr;
}

static HRESULT WINAPI h_CreateDevice(void *self, REFGUID g, void **dev, void *outer)
{
    HRESULT hr = o_CreateDevice(self, g, dev, outer);
    if (SUCCEEDED(hr) && dev && *dev && IsEqualGUID(g, &GUID_SysKeyboard_)) {
        g_keyboard = *dev;
        void **vt = *(void ***)*dev;
        if (vt[9] != (void *)h_GetDeviceState) {
            o_GetDeviceState = (GetDeviceState_t)vt[9];
            void *p = (void *)h_GetDeviceState;
            write_mem(&vt[9], &p, 4);
        }
        if (cfg_harness[0] && vt[7] != (void *)h_Acquire) {
            o_Acquire = (Acquire_t)vt[7];
            void *p = (void *)h_Acquire;
            write_mem(&vt[7], &p, 4);
        }
    }
    return hr;
}

__declspec(dllexport) HRESULT WINAPI DirectInput8Create(HINSTANCE inst, DWORD ver, REFIID iid, LPVOID *out, LPUNKNOWN outer)
{
    if (!o_DirectInput8Create) return E_FAIL;
    HRESULT hr = o_DirectInput8Create(inst, ver, iid, out, outer);
    if (g_active && SUCCEEDED(hr) && out && *out) {
        void **vt = *(void ***)*out;
        if (vt[3] != (void *)h_CreateDevice) {
            o_CreateDevice = (CreateDevice_t)vt[3];
            void *p = (void *)h_CreateDevice;
            write_mem(&vt[3], &p, 4);
        }
    }
    return hr;
}

__declspec(dllexport) HRESULT WINAPI DllCanUnloadNow(void) { return S_FALSE; }


/* ------------------------------------------------------------ diagnostics */
static volatile LONG g_exc_count;
static void describe_addr(void *a, char *out, int n)
{
    HMODULE m = NULL; char path[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)a, &m) && m) {
        GetModuleFileNameA(m, path, MAX_PATH);
        char *b = strrchr(path, '\\');
        wsprintfA(out, "%s+0x%lx", b ? b + 1 : path, (unsigned long)((char *)a - (char *)m));
    } else wsprintfA(out, "%p", a);
    (void)n;
}
static LONG CALLBACK veh(EXCEPTION_POINTERS *ep)
{
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (code == 0x406D1388 || code == 0x40010006 || code == 0x4001000A || code == DBG_CONTROL_C) return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedIncrement(&g_exc_count) > 25) return EXCEPTION_CONTINUE_SEARCH;
    char where[300]; describe_addr(ep->ExceptionRecord->ExceptionAddress, where, sizeof where);
    CONTEXT *c = ep->ContextRecord;
    { MEMORYSTATUSEX ms; ms.dwLength = sizeof ms; if (GlobalMemoryStatusEx(&ms))
          LOG("memory: virtual free %lu MB of %lu MB", (DWORD)(ms.ullAvailVirtual >> 20), (DWORD)(ms.ullTotalVirtual >> 20)); }
    LOG("exception %08lx at %s (eip=%08lx) info=[%08lx %08lx] eax=%08lx ebx=%08lx ecx=%08lx edx=%08lx esi=%08lx edi=%08lx esp=%08lx",
        code, where, c->Eip,
        ep->ExceptionRecord->NumberParameters > 0 ? (DWORD)ep->ExceptionRecord->ExceptionInformation[0] : 0,
        ep->ExceptionRecord->NumberParameters > 1 ? (DWORD)ep->ExceptionRecord->ExceptionInformation[1] : 0,
        c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Esp);
    LOG("  ebp=%08lx", c->Ebp);
    BYTE *base = (BYTE *)(c->Esp - 0x200);
    if (!IsBadReadPtr(base, 0x400)) {
        for (int row = 0; row < 0x400; row += 32) {
            char hex[120], txt[40]; int o = 0;
            for (int i = 0; i < 32; i += 4) o += wsprintfA(hex + o, "%08lx ", *(DWORD *)(base + row + i));
            for (int i = 0; i < 32; i++) { BYTE b = base[row + i]; txt[i] = (b >= 32 && b < 127) ? (char)b : '.'; }
            txt[32] = 0;
            LOG("  %08lx: %s %s", (DWORD)(base + row), hex, txt);
        }
    }
    {   /* scan 8 KB of stack for values that look like return addresses into the game */
        char list[1200]; int o = 0, n = 0; list[0] = 0;
        for (DWORD *p = (DWORD *)c->Esp; n < 60 && (BYTE *)p < (BYTE *)c->Esp + 0x2000 && !IsBadReadPtr(p, 4); p++) {
            DWORD v = *p;
            if (v > 0x00401000 && v < 0x0052E000) { BYTE *q = (BYTE *)v; if (!IsBadReadPtr(q - 5, 5) && (q[-5] == 0xE8 || q[-6] == 0xFF || q[-2] == 0xFF || q[-3] == 0xFF)) { o += wsprintfA(list + o, "%lx ", v); n++; } }
        }
        LOG("  stack calls: %s", list);
    }
    /* frame-pointer walk */
    DWORD *fp = (DWORD *)c->Ebp;
    for (int i = 0; i < 12 && fp && !IsBadReadPtr(fp, 8); i++) {
        char where[300]; describe_addr((void *)fp[1], where, sizeof where);
        LOG("  frame %d: ret %s", i, where);
        if ((DWORD *)fp[0] <= fp) break;
        fp = (DWORD *)fp[0];
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

typedef void (WINAPI *ExitProcess_t)(UINT);
static ExitProcess_t o_ExitProcess;
static void WINAPI h_ExitProcess(UINT code)
{
    void *ra = __builtin_return_address(0);
    char where[300]; describe_addr(ra, where, sizeof where);
    LOG("ExitProcess(%u) called from %s", code, where);
    o_ExitProcess(code);
}

typedef int (WINAPI *MessageBoxA_t)(HWND, LPCSTR, LPCSTR, UINT);
static MessageBoxA_t o_MessageBoxA;
static int WINAPI h_MessageBoxA(HWND w, LPCSTR t, LPCSTR c, UINT f)
{
    LOG("game MessageBox: [%s] %s", c ? c : "", t ? t : "");
    return o_MessageBoxA(w, t, c, f);
}


/* D3D8 diagnostics: log device creation parameters/result */
typedef struct { UINT W, H; DWORD Fmt; UINT BackCount; DWORD Ms; DWORD Swap; HWND hwnd; BOOL Windowed; BOOL AutoDepth; DWORD DepthFmt; DWORD Flags; UINT Refresh; UINT Interval; } PP8;
typedef void *(WINAPI *Direct3DCreate8_t)(UINT);
typedef HRESULT (WINAPI *D3DCreateDevice_t)(void *self, UINT adapter, DWORD type, HWND w, DWORD flags, PP8 *pp, void **dev);
static Direct3DCreate8_t o_Direct3DCreate8;
static D3DCreateDevice_t o_D3DCreateDevice;

/* screenshot from the D3D8 back buffer (harness only) */
typedef struct { DWORD Format, Type, Usage, Pool; UINT Size; DWORD MultiSampleType; UINT Width, Height; } SURFDESC8;
typedef struct { INT Pitch; void *pBits; } LOCKED_RECT8;
typedef HRESULT (WINAPI *Present_t)(void *dev, const RECT *, const RECT *, HWND, const void *);
static Present_t o_Present;
static void d3d_shot(void *dev)
{
    void **vt = *(void ***)dev, *bb = NULL, *img = NULL;
    /* GetBackBuffer(16), CreateImageSurface(27), CopyRects(28) */
    if (((HRESULT (WINAPI *)(void *, UINT, DWORD, void **))vt[16])(dev, 0, 0, &bb) != 0 || !bb) { LOG("shot: no backbuffer"); return; }
    void **svt = *(void ***)bb; SURFDESC8 sd;
    ((HRESULT (WINAPI *)(void *, SURFDESC8 *))svt[8])(bb, &sd);          /* GetDesc */
    if (((HRESULT (WINAPI *)(void *, UINT, UINT, DWORD, void **))vt[27])(dev, sd.Width, sd.Height, sd.Format, &img) == 0 && img) {
        if (((HRESULT (WINAPI *)(void *, void *, const RECT *, UINT, void *, const POINT *))vt[28])(dev, bb, NULL, 0, img, NULL) == 0) {
            void **ivt = *(void ***)img; LOCKED_RECT8 lr;
            if (((HRESULT (WINAPI *)(void *, LOCKED_RECT8 *, const RECT *, DWORD))ivt[9])(img, &lr, NULL, 0x10) == 0) {   /* LockRect, READONLY */
                int w = sd.Width / 2, h = sd.Height / 2;     /* half size keeps files small */
                int stride = (w * 3 + 3) & ~3; DWORD sz = stride * h;
                BYTE *out = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sz);
                for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
                    DWORD px;
                    if (sd.Format == 22 || sd.Format == 21) px = *(DWORD *)((BYTE *)lr.pBits + (y * 2) * lr.Pitch + (x * 2) * 4);
                    else { WORD v = *(WORD *)((BYTE *)lr.pBits + (y * 2) * lr.Pitch + (x * 2) * 2);
                           px = ((v >> 11) & 31) << 19 | ((v >> 5) & 63) << 10 | (v & 31) << 3; }
                    BYTE *o = out + (h - 1 - y) * stride + x * 3; o[0] = px & 255; o[1] = (px >> 8) & 255; o[2] = (px >> 16) & 255;
                }
                ((HRESULT (WINAPI *)(void *))ivt[10])(img);                 /* UnlockRect */
                BITMAPINFOHEADER bi = { .biSize = sizeof bi, .biWidth = w, .biHeight = h, .biPlanes = 1, .biBitCount = 24, .biCompression = BI_RGB };
                char fn[MAX_PATH]; snprintf(fn, sizeof fn, "%s%s-%s.bmp", g_hdir, cfg_harness, g_shot_label);
                HANDLE f = CreateFileA(fn, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
                if (f != INVALID_HANDLE_VALUE) {
                    BITMAPFILEHEADER fh = { 0x4D42, sizeof fh + sizeof bi + sz, 0, 0, sizeof fh + sizeof bi }; DWORD wr;
                    WriteFile(f, &fh, sizeof fh, &wr, NULL); WriteFile(f, &bi, sizeof bi, &wr, NULL); WriteFile(f, out, sz, &wr, NULL); CloseHandle(f);
                    LOG("harness: shot %s (fmt %lu)", fn, sd.Format);
                }
                HeapFree(GetProcessHeap(), 0, out);
            } else LOG("shot: lock failed");
        } else LOG("shot: CopyRects failed");
        ((ULONG (WINAPI *)(void *))(*(void ***)img)[2])(img);
    } else LOG("shot: CreateImageSurface failed");
    ((ULONG (WINAPI *)(void *))svt[2])(bb);
}
/* The game's clock divides CPU cycles by the measured CPU frequency; a timer thread
   can run before the frequency is measured (divisor 0) and crash the game at start. */
static long long __stdcall safe_alldiv(long long a, long long b) { return b ? a / b : 0; }

/* debug: for a few seconds after leaving a race, log who still queues 2D items */
static volatile DWORD g_trace_until;
__attribute__((used)) void __cdecl trace_alloc(int kind, DWORD ret)
{
    static DWORD seen[64]; static int ns;
    if (GetTickCount() > g_trace_until) return;
    for (int i = 0; i < ns; i++) if (seen[i] == ret) return;
    if (ns < 64) seen[ns++] = ret;
    LOG("trace: %s queued from %08lx", kind ? "text" : "sprite", ret);
}
__attribute__((naked)) static void stub_sprite(void)
{
    __asm__ volatile ("pushal\n pushfl\n pushl 36(%esp)\n pushl $0\n call _trace_alloc\n addl $8, %esp\n popfl\n popal\n"
                      "pushl %esi\n movl 0x70d8(%ecx), %esi\n pushl $0x004B33B7\n ret\n");
}
__attribute__((naked)) static void stub_text(void)
{
    __asm__ volatile ("pushal\n pushfl\n pushl 36(%esp)\n pushl $1\n call _trace_alloc\n addl $8, %esp\n popfl\n popal\n"
                      "pushl %esi\n movl 0x248fc(%ecx), %esi\n pushl $0x004B3477\n ret\n");
}
static void install_trace(void)
{
    static int done; if (done || !cfg_harness[0]) return; done = 1;
    unsigned char j[7];
    j[0] = 0xE9; *(int *)(j + 1) = (int)((DWORD)stub_sprite - (0x004B33B0 + 5)); j[5] = 0x90; j[6] = 0x90;
    if (bytes_are(0x004B33B0, "568bb1d8700000")) write_mem((void *)0x004B33B0, j, 7);
    *(int *)(j + 1) = (int)((DWORD)stub_text - (0x004B3470 + 5));
    if (bytes_are(0x004B3470, "568bb1fc480200")) write_mem((void *)0x004B3470, j, 7);
}

/* close the in-race HUD and menus exactly as the game's own "Quit" does */
static void close_race_menus(void)
{
    BYTE *g70 = *(BYTE **)0x00554470;
    if (!g70) return;
    I32(g70, 0x58) = 9;
    ((void (__fastcall *)(void *, void *, int))0x00426BB0)(*(void **)(g70 + 0x80), 0, 0);
    ((void (__fastcall *)(void *, void *, int))0x00419680)(*(void **)(g70 + 0x84), 0, 0);
    ((void (__fastcall *)(void *, void *, int))0x00412F20)(*(void **)(g70 + 0x88), 0, 0);
}
/* leave the race for the lobby; must run in the menu-update context (like the game's own Quit) */
static void exit_race_to_lobby(void)
{
    BYTE *na = NA, *rm = *(BYTE **)0x00554474;
    if (*(int *)0x00554450 != 4 || !rm) return;
    g_lobby_return = 0; g_lobby_goto = 1; g_lobby_goto_t = GetTickCount();
    install_trace(); g_trace_until = GetTickCount() + 6000;
    LOG("net: exit race (race type %d, mode %d, main %d, flow %d)", I32(RACE, 0), I32(RACE, 8), *(int *)0x00554450, *(BYTE **)0x00554470 ? I32(*(BYTE **)0x00554470, 0x58) : -1);
    if (na) { g_saved_role = I32(na, 0x5c); I32(na, 0x5c) = 3; }   /* leave as an offline race would; restored in the lobby */
    ((void (__fastcall *)(void *, void *, int))0x0040E8E0)(rm, 0, 1);
    {   /* drop anything the race left in the 2D draw layers (its textures are gone now) */
        DWORD *layers = (DWORD *)(0x00655228 + 0x1c37 * 4); int n = 0;
        for (int k = 0; k < 16; k++) if (layers[k]) { n++; layers[k] = 0; }
        LOG("net: cleared %d 2D draw layers", n);
    }
    if (na) {
        if (g_saved_role == 1) I32(na, 0x60) = 2; else I32(na, 0x64) = 4;   /* lobby states (as before the first race) */
        for (int i = 0; i < 8; i++) I32(na, 0xe6c + i * 0x334) = 0;
    }
    LOG("net: leaving the race");
}
/* host picked Quit on the end-of-race menu: tell everyone, then leave like an offline Quit */
static void __cdecl h_NetQuitChoice(void)
{
    BYTE *na = NA; if (!na) return;
    ((void (__fastcall *)(void *))0x00494DE0)(na);           /* 0x1b: the host's "quit" (clients ignore it from anyone else) */
    if (I32(na, 0x5c) != 1) {                                 /* not the host: ask the host to end the race for everyone */
        int msg[2] = { 0x45, 0 };
        net_send(msg, 8, 0x0b);
    }
    if (*(int *)0x00554450 == 4) {   /* (the unpause the menu just asked for is applied later, as offline) */
        /* tear the race down right here, inside the menu command, like the offline Quit does (0x42819e). Leaving a
           frame later let the next menu load its pictures into the race's texture pool, which the teardown then freed
           (white squares in the menus). The caller closes the race menus next (0x4281d0). */
        exit_race_to_lobby(); LOG("net: quit from the menu");
    } else g_lobby_return = 1;
}
/* menu-update context (runs while an in-race menu is on screen, e.g. END OF RACE) */
static void extras_track_log(void)       /* EXTRAS: log the player's position twice a second, and any sudden drop */
{
    static DWORD last; static float ly = 1e9f; static int falls;
    if (!g_extras || !cfg_verbose) { ly = 1e9f; return; }
    DWORD now = GetTickCount(); if (now - last < 500) return; last = now;
    BYTE *rc = *(BYTE **)(RACE + 0x28); if (!rc) { ly = 1e9f; return; }
    float *p = ((float *(__fastcall *)(BYTE *))(*(void ***)rc)[0x54 / 4])(rc);
    if (!p) return;
    LOG("extras pos %.1f %.1f %.1f", p[0], p[1], p[2]);
    {   static int n; BYTE *g = *(BYTE **)0x00679E38;              /* collision broadphase node pool: used / capacity */
        if (g && (n++ % 10) == 0) { BYTE *pl = *(BYTE **)(g + 0xc); if (pl) LOG("collision nodes %d / %d", I32(pl, 8), I32(pl, 0xc)); } }
    if (ly < 1e8f && ly - p[1] > 15.0f && falls < 30) { falls++; LOG("extras FALL: %.1f -> %.1f at x=%.1f z=%.1f", ly, p[1], p[0], p[2]); }
    ly = p[1];
}
static void __stdcall h_FrameUpdate(int dt)
{
    ((void (__stdcall *)(int))0x004BB9B0)(dt);
    extras_track_log();
}

static void post_race_actions(void)
{
    BYTE *na = NA, *rm = *(BYTE **)0x00554474;
    if (g_race_restart && *(int *)0x00554450 == 4 && rm) {
        g_race_restart = 0;
        if (na) for (int i = 0; i < 8; i++) I32(na, 0xe6c + i * 0x334) = 0;
        if (na) { if (I32(na, 0x5c) == 1) I32(na, 0x60) = 7; else I32(na, 0x64) = 9; }   /* racing states */
        rcv_reset(); for (int q_ = 0; q_ < 8; q_++) { g_reset_qn[q_] = 0; g_reset_at[q_] = -1; }
        ((void (__fastcall *)(void *, void *, int))0x0040E830)(rm, 0, 0);   /* the game's own "restart race" */
        g_rm_menu_flag = 1;   /* re-arm the host's end-of-race menu once the race is running */
        LOG("net: race restarted");
    } else if (g_race_restart && *(int *)0x00554450 != 4) g_race_restart = 0;
    if (g_rm_menu_flag && rm && I32(rm, 0x58) == 2) { I32(rm, 0x60) = 1; g_rm_menu_flag = 0; }
}

/* frame cap: the game renders as fast as it can (1000+ fps), which wastes a CPU
   core and causes stutter. Cap to [Display] MaxFPS (0 = monitor refresh rate). */
static void frame_cap(void)
{
    static LARGE_INTEGER freq, next; static LONGLONG step; static int init;
    if (!init) {
        init = 1;
        int fps = GetPrivateProfileIntA("Display", "MaxFPS", 0, g_ini);
        if (fps <= 0) { HDC dc = GetDC(NULL); fps = GetDeviceCaps(dc, VREFRESH); ReleaseDC(NULL, dc); if (fps < 30 || fps > 360) fps = 60; }
        QueryPerformanceFrequency(&freq); step = freq.QuadPart / fps;
        timeBeginPeriod(1);
        LOG("frame cap: %d fps", fps);
    }
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    if (next.QuadPart == 0 || now.QuadPart - next.QuadPart > step * 4) { next.QuadPart = now.QuadPart + step; return; }
    for (;;) {
        QueryPerformanceCounter(&now);
        LONGLONG left = next.QuadPart - now.QuadPart;
        if (left <= 0) break;
        if (left * 1000 / freq.QuadPart > 2) Sleep(1); else YieldProcessor();
    }
    next.QuadPart += step;
}

/* ---- tiny on-screen text (5x7 pixel font drawn as quads) for the single-player pause-menu typing ---- */
static const char *glyph(char c)   /* 7 rows of 5 bits, as hex digits */
{
    static const struct { char c; const char *g; } F[] = {
        {'A',"0E11111F111111"},{'B',"1E11111E11111E"},{'C',"0E11101010110E"},{'D',"1E11111111111E"},{'E',"1F10101E10101F"},
        {'F',"1F10101E101010"},{'G',"0E11101713110F"},{'H',"1111111F111111"},{'I',"0E04040404040E"},{'J',"0702020202120C"},
        {'K',"11121418141211"},{'L',"1010101010101F"},{'M',"111B1515111111"},{'N',"11191513111111"},{'O',"0E11111111110E"},
        {'P',"1E11111E101010"},{'Q',"0E11111115120D"},{'R',"1E11111E141211"},{'S',"0F10100E01011E"},{'T',"1F040404040404"},
        {'U',"1111111111110E"},{'V',"11111111110A04"},{'W',"11111115151B11"},{'X',"11110A040A1111"},{'Y',"1111110A040404"},
        {'Z',"1F01020408101F"},{'0',"0E11131519110E"},{'1',"040C040404040E"},{'2',"0E11010204081F"},{'3',"1F02040201110E"},
        {'4',"02060A121F0202"},{'5',"1F101E0101110E"},{'6',"0608101E11110E"},{'7',"1F010204080808"},{'8',"0E11110E11110E"},
        {'9',"0E11110F01020C"},{'.',"0000000000000C"},{':',"000C0C000C0C00"},{'-',"000000001F0000"},{'_',"0000000000001F"},
        {'>',"08040201020408"},{'/',"01010204081010"},{',',"0000000000040C"},{'=',"00001F001F0000"},{'(',"02040808080402"},{')',"08040202020408"},{'\'',"0C040800000000"},{'+',"0004041F040400"},
    };
    if (c >= 'a' && c <= 'z') c -= 32;
    for (size_t i = 0; i < sizeof F / sizeof F[0]; i++) if (F[i].c == c) return F[i].g;
    return NULL;
}
typedef struct { float x, y, z, rhw; DWORD col; } OVV;
static OVV g_ovv[6 * 2400]; static int g_ovn;
static void ov_rect(float x, float y, float w, float h, DWORD col)
{
    if (g_ovn + 6 > (int)(sizeof g_ovv / sizeof g_ovv[0])) return;
    OVV a = { x, y, 0, 1, col }, b = { x + w, y, 0, 1, col }, c = { x, y + h, 0, 1, col }, d = { x + w, y + h, 0, 1, col };
    g_ovv[g_ovn++] = a; g_ovv[g_ovn++] = b; g_ovv[g_ovn++] = c; g_ovv[g_ovn++] = b; g_ovv[g_ovn++] = d; g_ovv[g_ovn++] = c;
}
static void ov_text(float x, float y, float px, const char *t, DWORD col)
{
    for (; *t; t++, x += 6 * px) {
        const char *g = glyph(*t); if (!g) continue;
        for (int r = 0; r < 7; r++) {
            int bits = 0; for (int k = 0; k < 2; k++) { char h = g[r * 2 + k]; bits = bits * 16 + (h <= '9' ? h - '0' : h - 'A' + 10); }
            for (int cx = 0; cx < 5; cx++) if (bits & (16 >> cx)) ov_rect(x + cx * px, y + r * px, px, px, col);
        }
    }
}
static void overlay_draw(void *dev)
{
    BYTE *fe = *(BYTE **)0x005544A8;
    int paused = fe && I32(fe, 0x19c) == 0x23 && *(int *)0x00679FE0 && I32(RACE, 0) != 2 && *(int *)0x00554450 == 4;   /* 0x679fe0: the game's global pause */
    int flash = g_flash[0] && GetTickCount() < g_flash_until;
    const char *figlabel = NULL;
    if (fe && I32(fe, 0x19c) == 0x20 && g_fig_w && *(int *)0x00554450 != 4) {   /* character screen: name the highlighted hero */
        FIGLIST *L = fig_list(g_fig_w); int i = I32(g_fig_w, 0xf0);
        if (i >= 0 && i < L->n) figlabel = L->label[i];
    }
    if (!paused && !flash && !figlabel) return;
    void **vt = *(void ***)dev;
    static DWORD sb; static int have_sb;
    if (!have_sb) { if (((HRESULT (WINAPI *)(void *, DWORD, DWORD *))vt[57])(dev, 1 /* D3DSBT_ALL */, &sb) != 0) return; have_sb = 1; }
    if (((HRESULT (WINAPI *)(void *, DWORD))vt[55])(dev, sb) != 0) { have_sb = 0; return; }   /* capture the game's state */
    void *bb = NULL; SURFDESC8 sd; sd.Width = 640; sd.Height = 480;
    if (((HRESULT (WINAPI *)(void *, UINT, DWORD, void **))vt[16])(dev, 0, 0, &bb) == 0 && bb) {
        ((HRESULT (WINAPI *)(void *, SURFDESC8 *))(*(void ***)bb)[8])(bb, &sd); ((ULONG (WINAPI *)(void *))(*(void ***)bb)[2])(bb);
    }
    float px = (float)(sd.Height / 240); if (px < 2) px = 2;
    g_ovn = 0;
    char l1[64], l2[64], l3[64], v[16];
    float x = 12 * px / 2, y = 12 * px / 2;
    if (paused) {
        speed_text(g_offline_speed_pm, v);
        wsprintfA(l1, "CAR SPEED: X%s", v);
        wsprintfA(l2, "TYPE SPEED2X, SPEED0.5X ... TO CHANGE IT");
        char t[TYPED_N + 1]; int z = 0; for (int q = 0; q < TYPED_N; q++) if (g_typed[q]) t[z++] = g_typed[q]; t[z] = 0;
        wsprintfA(l3, "> %s_", t);
        int n = lstrlenA(l1); if (lstrlenA(l2) > n) n = lstrlenA(l2);
        ov_rect(x - px * 2, y - px * 2, (n * 6 + 3) * px, (flash ? 40 : 30) * px, 0xA0000000);
        ov_text(x, y, px, l1, 0xFFFFFFFF); ov_text(x, y + 10 * px, px, l2, 0xFFC0C0C0); ov_text(x, y + 20 * px, px, l3, 0xFFFFE040);
        if (flash) ov_text(x, y + 30 * px, px, g_flash, 0xFF60FF60);
    } else if (figlabel) {
        float big = px * 2; char t[64]; wsprintfA(t, "%s", figlabel);
        float tx = (sd.Width - lstrlenA(t) * 6 * big) / 2, ty = sd.Height * 0.12f;
        ov_rect(tx - big * 2, ty - big * 2, (lstrlenA(t) * 6 + 3) * big, 11 * big, 0xA0000000);
        ov_text(tx, ty, big, t, 0xFFFFE040);
    } else {
        ov_rect(x - px * 2, y - px * 2, (lstrlenA(g_flash) * 6 + 3) * px, 11 * px, 0xA0000000);
        ov_text(x, y, px, g_flash, 0xFF60FF60);
    }
    if (((HRESULT (WINAPI *)(void *))vt[34])(dev) == 0) {   /* BeginScene */
        DWORD vp[6] = { 0, 0, sd.Width, sd.Height, 0, 0x3f800000 };
        ((HRESULT (WINAPI *)(void *, DWORD *))vt[40])(dev, vp);                     /* SetViewport */
        HRESULT (WINAPI *rs)(void *, DWORD, DWORD) = vt[50];
        rs(dev, 7, 0); rs(dev, 14, 0); rs(dev, 15, 0); rs(dev, 22, 1); rs(dev, 28, 0); rs(dev, 137, 0);
        rs(dev, 27, 1); rs(dev, 19, 5); rs(dev, 20, 6);
        ((HRESULT (WINAPI *)(void *, DWORD, void *))vt[61])(dev, 0, NULL);          /* SetTexture(0, NULL) */
        HRESULT (WINAPI *tss)(void *, DWORD, DWORD, DWORD) = vt[63];
        tss(dev, 0, 1, 2); tss(dev, 0, 2, 0); tss(dev, 0, 4, 2); tss(dev, 0, 5, 0); tss(dev, 1, 1, 1); tss(dev, 1, 4, 1);
        ((HRESULT (WINAPI *)(void *, DWORD))vt[76])(dev, 0x44);                     /* SetVertexShader(XYZRHW | DIFFUSE) */
        if (g_ovn) ((HRESULT (WINAPI *)(void *, DWORD, UINT, const void *, UINT))vt[72])(dev, 4 /* TRIANGLELIST */, g_ovn / 3, g_ovv, sizeof(OVV));
        ((HRESULT (WINAPI *)(void *))vt[35])(dev);                                   /* EndScene */
    }
    ((HRESULT (WINAPI *)(void *, DWORD))vt[54])(dev, sb);                           /* restore the game's state */
}

static int extras_track(void); static int mod_override_path(const char *name, char *out, int cap);
/* ==================== debug overlay ([Debug] Overlay=1, F9 toggles, harness OVERLAY 0/1) ====================
   Draws the AI route (red), checkpoint gates (yellow, next = green) with their trigger rings, the player's heading
   (cyan) and velocity (magenta) arrows through walls, and a text block top-left. Data comes from the world file
   the game loaded (parsed here; only loose files, i.e. mods\ worlds). Nothing is read or written that the game uses. */
static char g_world_file[MAX_PATH];
typedef HRESULT (WINAPI *SetTransform_t)(void *dev, DWORD st, const float *m);
static SetTransform_t o_SetTransform;
static volatile LONG g_view_sets;   /* VIEW sets since the last Present: 0 = the game drew no 3D scene this frame */
static HRESULT WINAPI h_SetTransform(void *dev, DWORD st, const float *m)
{
    if (m) {
        if (st == 2) { memcpy(g_mview, m, 64); g_view_sets++; }
        else if (st == 3 && m[11] > 0.5f && m[15] == 0.0f) { memcpy(g_mproj, m, 64); g_have_mats = 1; }   /* perspective only */
    }
    return o_SetTransform(dev, st, m);
}
typedef struct { float p[8][3]; int id, next; } DSEC;
typedef struct { float c[4][3], ctr[3], r; int num, next[4]; } DCP;
static DSEC *g_dsec; static int g_dnsec; static DCP g_dcp[64]; static int g_dncp, g_dfinish;
static char g_dparsed[MAX_PATH + 16];
static void dbg_parse_world(void)
{
    char key[MAX_PATH + 16]; int track = I32(RACE, 0x10);
    wsprintfA(key, "%s|%d|%d", g_world_file, track, g_extras ? extras_track() : 0);
    if (!lstrcmpA(key, g_dparsed)) return;
    lstrcpyA(g_dparsed, key); g_dnsec = 0; g_dncp = 0; g_dfinish = 1; g_cp_last = 0; g_cp_lap = 0; g_cp_have = 0;
    char p[MAX_PATH + 8];
    if (!g_world_file[0] || !mod_override_path(g_world_file, p, sizeof p)) { LOG("overlay: world '%s' is not a loose file - no route", g_world_file); return; }
    HANDLE f = CreateFileA(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL); if (f == INVALID_HANDLE_VALUE) return;
    DWORD sz = GetFileSize(f, NULL), rd = 0; BYTE *d = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)sz + 16);
    if (!d) { CloseHandle(f); return; }
    ReadFile(f, d, sz, &rd, NULL); CloseHandle(f);
    if (rd != sz || sz < 8 || memcmp(d, "RC2W", 4)) { HeapFree(GetProcessHeap(), 0, d); return; }
    char grp[24], aisup[32], cpsup[32]; wsprintfA(grp, "Track %d", track); wsprintfA(aisup, "AI Supervisor Track %d", track); wsprintfA(cpsup, "CP Supervisor Track %d", track);
    BYTE mask[32]; memset(mask, 0xff, sizeof mask);
    for (int pass = 0; pass < 2; pass++) {
        DWORD o = 8;
        while (o + 0x24 <= sz && !memcmp(d + o, "OBMG", 4)) {
            const char *cls = (const char *)d + o + 4; DWORD bs = *(DWORD *)(d + o + 0x20); BYTE *b = d + o + 0x24;
            if (bs > sz || o + 0x24 + bs > sz) break;
            if (bs < 0x34) { o += 0x24 + bs; continue; }
            int layer = (*(DWORD *)b >> 5) & 0xff; char nm[25], par[25]; lstrcpynA(nm, (char *)b + 4, 25); lstrcpynA(par, (char *)b + 0x1c, 25);
            if (pass == 0 && !strcmp(cls, "cLayerManager") && bs >= 0x438 + 10 * 0x18) {
                for (int g = 0; g < 10; g++) if (!lstrcmpiA((char *)b + 0x438 + g * 0x18, grp)) memcpy(mask, b + 0x2f8 + g * 0x20, 32);
            }
            if (pass == 1 && (mask[layer >> 3] >> (layer & 7) & 1)) {
                if (!strcmp(cls, "cAISection") && bs >= 0x1a0 && !lstrcmpiA(par, aisup)) {
                    if (!g_dsec) g_dsec = HeapAlloc(GetProcessHeap(), 0, 512 * sizeof(DSEC));
                    if (g_dsec && g_dnsec < 512) { DSEC *s = &g_dsec[g_dnsec++]; s->id = *(int *)(b + 0x34); s->next = *(int *)(b + 0x38);
                        for (int k = 0; k < 8; k++) memcpy(s->p[k], b + 0x80 + k * 0x24, 12); }
                } else if (!strcmp(cls, "cCheckPoint") && bs >= 0x19c && !lstrcmpiA(par, cpsup) && g_dncp < 64) {
                    DCP *c = &g_dcp[g_dncp++]; c->num = *(int *)(b + 0xdc); memcpy(c->next, b + 0xe0, 16);
                    memcpy(c->c, b + 0x108, 48); memcpy(c->ctr, b + 0x18c, 12); c->r = *(float *)(b + 0x198);
                } else if (!strcmp(cls, "cCheckPointSupervisor") && !lstrcmpiA(nm, cpsup)) g_dfinish = *(int *)(b + 0x34);
            }
            o += 0x24 + bs;
        }
    }
    HeapFree(GetProcessHeap(), 0, d);
    LOG("overlay: %s track %d: %d AI sections, %d checkpoints (finish %d)", p, track, g_dnsec, g_dncp, g_dfinish);
}
static DCP *dcp_num(int n) { for (int i = 0; i < g_dncp; i++) if (g_dcp[i].num == n) return &g_dcp[i]; return NULL; }
static int dcp_crossed(const DCP *c, const float *a, const float *b)   /* segment a->b through the gate quad */
{
    float e1[3], e2[3], n[3], da, db;
    for (int k = 0; k < 3; k++) { e1[k] = c->c[1][k] - c->c[0][k]; e2[k] = c->c[3][k] - c->c[0][k]; }
    n[0] = e1[1] * e2[2] - e1[2] * e2[1]; n[1] = e1[2] * e2[0] - e1[0] * e2[2]; n[2] = e1[0] * e2[1] - e1[1] * e2[0];
    da = (a[0] - c->c[0][0]) * n[0] + (a[1] - c->c[0][1]) * n[1] + (a[2] - c->c[0][2]) * n[2];
    db = (b[0] - c->c[0][0]) * n[0] + (b[1] - c->c[0][1]) * n[1] + (b[2] - c->c[0][2]) * n[2];
    if ((da > 0) == (db > 0) || da == db) return 0;
    float t = da / (da - db), q[3]; for (int k = 0; k < 3; k++) q[k] = a[k] + (b[k] - a[k]) * t;
    float u = 0, v = 0, l1 = 0, l2 = 0;
    for (int k = 0; k < 3; k++) { u += (q[k] - c->c[0][k]) * e1[k]; v += (q[k] - c->c[0][k]) * e2[k]; l1 += e1[k] * e1[k]; l2 += e2[k] * e2[k]; }
    return u >= 0 && u <= l1 && v >= 0 && v <= l2;
}
static int dcp_next_num(void) { if (!g_cp_last) return g_dfinish; DCP *c = dcp_num(g_cp_last); return c ? c->next[0] : g_dfinish; }
static OVV *g_dv; static int g_dvn; static float g_dW, g_dH;
static int dbg_proj(const float *p, float *o)       /* world -> clip */
{
    float x = p[0], y = p[1], z = p[2], v[4], c[4];
    for (int i = 0; i < 4; i++) v[i] = x * g_mview[i] + y * g_mview[4 + i] + z * g_mview[8 + i] + g_mview[12 + i];
    for (int i = 0; i < 4; i++) c[i] = v[0] * g_mproj[i] + v[1] * g_mproj[4 + i] + v[2] * g_mproj[8 + i] + v[3] * g_mproj[12 + i];
    memcpy(o, c, 16); return 1;
}
static void dbg_quadline(float x0, float y0, float x1, float y1, float w, DWORD col)
{
    if (g_dvn + 6 > 60000) return;
    float dx = x1 - x0, dy = y1 - y0, l = sqrtf(dx * dx + dy * dy); if (l < 0.01f) return;
    float nx = -dy / l * w * 0.5f, ny = dx / l * w * 0.5f;
    OVV a = { x0 + nx, y0 + ny, 0, 1, col }, b = { x1 + nx, y1 + ny, 0, 1, col }, c = { x0 - nx, y0 - ny, 0, 1, col }, e = { x1 - nx, y1 - ny, 0, 1, col };
    g_dv[g_dvn++] = a; g_dv[g_dvn++] = b; g_dv[g_dvn++] = c; g_dv[g_dvn++] = b; g_dv[g_dvn++] = e; g_dv[g_dvn++] = c;
}
static void dbg_line3(const float *a, const float *b, float w, DWORD col)
{
    float ca[4], cb[4]; dbg_proj(a, ca); dbg_proj(b, cb);
    const float nw = 0.05f;
    if (ca[3] < nw && cb[3] < nw) return;
    if (ca[3] < nw || cb[3] < nw) {      /* clip against the near plane (w = nw) */
        float t = (nw - ca[3]) / (cb[3] - ca[3]); float m[4]; for (int k = 0; k < 4; k++) m[k] = ca[k] + (cb[k] - ca[k]) * t;
        if (ca[3] < nw) memcpy(ca, m, 16); else memcpy(cb, m, 16);
    }
    float x0 = (ca[0] / ca[3] * 0.5f + 0.5f) * g_dW, y0 = (0.5f - ca[1] / ca[3] * 0.5f) * g_dH;
    float x1 = (cb[0] / cb[3] * 0.5f + 0.5f) * g_dW, y1 = (0.5f - cb[1] / cb[3] * 0.5f) * g_dH;
    if ((x0 < -g_dW && x1 < -g_dW) || (x0 > 2 * g_dW && x1 > 2 * g_dW) || (y0 < -g_dH && y1 < -g_dH) || (y0 > 2 * g_dH && y1 > 2 * g_dH)) return;
    dbg_quadline(x0, y0, x1, y1, w, col);
}
static void dbg_overlay(void *dev)
{
    static int keyprev;
    if (!cfg_overlay_key && !cfg_harness[0]) return;             /* [Debug] Overlay not in the ini: F9 does nothing */
    if (g_gamewnd && GetForegroundWindow() == g_gamewnd) { int k = (GetAsyncKeyState(VK_F9) & 0x8000) != 0; if (k && !keyprev) { g_dbg_on = !g_dbg_on; LOG("overlay: %s (F9)", g_dbg_on ? "on" : "off"); } keyprev = k; }
    LONG vs = g_view_sets; g_view_sets = 0;
    if (!g_dbg_on || *(int *)0x00554450 != 4) return;           /* in a race only */
    if (!vs) return;                                             /* no 3D scene this frame (window inactive): don't draw onto a stale buffer */
    BYTE *rc = *(BYTE **)(RACE + 0x28); if (!rc) return;
    dbg_parse_world();
    void **vt = *(void ***)dev;
    if (!g_dv) { g_dv = HeapAlloc(GetProcessHeap(), 0, 60000 * sizeof(OVV)); if (!g_dv) return; }
    void *bb = NULL; SURFDESC8 sd; sd.Width = 640; sd.Height = 480;
    if (((HRESULT (WINAPI *)(void *, UINT, DWORD, void **))vt[16])(dev, 0, 0, &bb) == 0 && bb) {
        ((HRESULT (WINAPI *)(void *, SURFDESC8 *))(*(void ***)bb)[8])(bb, &sd); ((ULONG (WINAPI *)(void *))(*(void ***)bb)[2])(bb);
    }
    g_dW = (float)sd.Width; g_dH = (float)sd.Height; g_dvn = 0;
    float lw = g_dH / 360.0f; if (lw < 2) lw = 2;
    float *pos = (float *)(rc + 0x14c), hd[3] = { 0, 0, 1 }; int hd_ok = 0;
    /* player state: velocity from position deltas, our own checkpoint/lap tracker (same crossing rule as the game) */
    static LARGE_INTEGER fq, tprev; static float vel[3], speed; LARGE_INTEGER now; if (!fq.QuadPart) QueryPerformanceFrequency(&fq); QueryPerformanceCounter(&now);
    if (g_cp_have) {
        float dt = (float)(now.QuadPart - tprev.QuadPart) / (float)fq.QuadPart, dd = 0;
        for (int k = 0; k < 3; k++) dd += (pos[k] - g_cp_prev[k]) * (pos[k] - g_cp_prev[k]);
        if (dt > 0.0005f && dd < 400.0f) { for (int k = 0; k < 3; k++) vel[k] = vel[k] * 0.8f + 0.2f * (pos[k] - g_cp_prev[k]) / dt; }
        speed = sqrtf(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]);
        DCP *nc = dcp_num(dcp_next_num());
        if (nc && dd < 400.0f && dcp_crossed(nc, g_cp_prev, pos)) { if (nc->num == g_dfinish) g_cp_lap++; g_cp_last = nc->num; }
    }
    memcpy(g_cp_prev, pos, 12); tprev = now; g_cp_have = 1;
    /* heading: the racer's orientation quaternion (x, y, z, w) at racer+0x158, returned by its vtable slot 22
     * (0x445f20; set to identity in the racer constructor 0x4487b0 next to the position at +0x14c).
     * Which local axis is "forward" (and the quaternion's handedness) is confirmed once against the
     * velocity while the car drives in clearly different directions; until then the arrow is hidden. */
    {
        static int pick = -1, frames, spread_ok; static float score[8];
        float *q = ((float *(__fastcall *)(BYTE *))(*(void ***)rc)[0x58 / 4])(rc);
        float cand[8][3]; int qok = q && !IsBadReadPtr(q, 16);
        if (qok) {
            float ql = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]; qok = ql > 0.9f && ql < 1.1f;
        }
        if (qok) for (int c = 0; c < 8; c++) {
            float v[3] = { 0, 0, 0 }; v[(c & 2) ? 2 : 0] = (c & 1) ? -1.0f : 1.0f;
            float sg = (c & 4) ? -1.0f : 1.0f, x = q[0] * sg, y = q[1] * sg, z = q[2] * sg, w = q[3];
            float t[3] = { 2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0]) };
            cand[c][0] = v[0] + w * t[0] + (y * t[2] - z * t[1]);
            cand[c][1] = v[1] + w * t[1] + (z * t[0] - x * t[2]);
            cand[c][2] = v[2] + w * t[2] + (x * t[1] - y * t[0]);
        }
        if (qok && pick < 0 && speed > 12.0f) {
            float vn[3] = { vel[0] / speed, vel[1] / speed, vel[2] / speed };
            float an = atan2f(vn[0], vn[2]); static float amin = 9, amax = -9; if (an < amin) amin = an; if (an > amax) amax = an; if (amax - amin > 1.5f) spread_ok = 1;
            for (int c = 0; c < 8; c++) score[c] += cand[c][0] * vn[0] + cand[c][1] * vn[1] + cand[c][2] * vn[2];
            if (++frames >= 300 && spread_ok) {
                int bc = 0; for (int c = 1; c < 8; c++) if (score[c] > score[bc]) bc = c;
                if (score[bc] > frames * 0.85f) { pick = bc; LOG("overlay: heading = quaternion racer+0x158, local %s%s%s (mean dot %d/1000)", (bc & 1) ? "-" : "+", (bc & 2) ? "z" : "x", (bc & 4) ? " conjugate" : "", (int)(score[bc] * 1000 / frames)); }
                else { pick = 99; LOG("overlay: quaternion at racer+0x158 does not follow the velocity (best %d, mean dot %d/1000) - heading arrow off", bc, (int)(score[bc] * 1000 / frames)); }
            }
        }
        if (qok && pick >= 0 && pick < 8) { memcpy(hd, cand[pick], 12); hd_ok = 1; }
        else if (speed > 1.0f) { hd[0] = vel[0] / speed; hd[1] = vel[1] / speed; hd[2] = vel[2] / speed; }   /* text only, until confirmed */
    }
    if (g_have_mats) {
        for (int i = 0; i < g_dnsec; i++) {                   /* route */
            DSEC *s = &g_dsec[i]; float a[3], b[3];
            for (int k = 0; k < 7; k++) { memcpy(a, s->p[k], 12); memcpy(b, s->p[k + 1], 12); a[1] += 0.3f; b[1] += 0.3f; dbg_line3(a, b, lw * 1.5f, 0xFFFF2020); }
            for (int j = 0; j < g_dnsec; j++) if (g_dsec[j].id == s->next) { memcpy(a, s->p[7], 12); memcpy(b, g_dsec[j].p[0], 12); a[1] += 0.3f; b[1] += 0.3f; dbg_line3(a, b, lw * 1.5f, 0xFFFF2020); break; }
        }
        int nn = dcp_next_num();
        for (int i = 0; i < g_dncp; i++) {                    /* gates + trigger rings */
            DCP *c = &g_dcp[i]; DWORD col = c->num == nn ? 0xFF20FF20 : 0xFFFFE020;
            for (int k = 0; k < 4; k++) dbg_line3(c->c[k], c->c[(k + 1) & 3], lw * (c->num == nn ? 2.0f : 1.2f), col);
            float u[3], v[3], lu = 0, lv = 0;
            for (int k = 0; k < 3; k++) { u[k] = c->c[3][k] - c->c[0][k]; v[k] = c->c[1][k] - c->c[0][k]; lu += u[k] * u[k]; lv += v[k] * v[k]; }
            lu = sqrtf(lu); lv = sqrtf(lv); if (lu < 1e-3f || lv < 1e-3f) continue;
            float pr[3], pc[3];
            for (int s2 = 0; s2 <= 32; s2++) {
                float an = s2 * 6.2831853f / 32, cs = cosf(an) * c->r, sn = sinf(an) * c->r;
                for (int k = 0; k < 3; k++) pc[k] = c->ctr[k] + u[k] / lu * cs + v[k] / lv * sn;
                if (s2) dbg_line3(pr, pc, lw * 0.8f, (col & 0x00FFFFFF) | 0x90000000);
                memcpy(pr, pc, 12);
            }
        }
        float base[3] = { pos[0], pos[1] + 1.5f, pos[2] }, tip[3], hl = sqrtf(hd[0] * hd[0] + hd[1] * hd[1] + hd[2] * hd[2]);
        if (hd_ok && hl > 0.5f && hl < 1.5f) { for (int k = 0; k < 3; k++) tip[k] = base[k] + hd[k] / hl * 10.0f; dbg_line3(base, tip, lw * 2, 0xFF20E0FF); }
        if (speed > 0.5f) { for (int k = 0; k < 3; k++) tip[k] = base[k] + vel[k] / speed * (4.0f + speed * 0.3f); dbg_line3(base, tip, lw * 2, 0xFFFF40FF); }
    }
    /* text */
    {
        float px = (float)(sd.Height / 240); if (px < 2) px = 2; char t[6][80]; int nl = 0;
        int hdg = (int)(atan2f(hd[0], hd[2]) * 57.29578f); if (hdg < 0) hdg += 360;
        BYTE *g = *(BYTE **)0x00679E38, *pl = g ? *(BYTE **)(g + 0xc) : NULL;
        wsprintfA(t[nl++], "POS %d.%d %d.%d %d.%d", (int)pos[0], abs((int)(pos[0] * 10)) % 10, (int)pos[1], abs((int)(pos[1] * 10)) % 10, (int)pos[2], abs((int)(pos[2] * 10)) % 10);
        wsprintfA(t[nl++], "SPEED %d  HEADING %d", (int)speed, hdg);
        wsprintfA(t[nl++], "CP %d NEXT %d  LAP %d (OF %d CPS)", g_cp_last, dcp_next_num(), g_cp_lap, g_dncp);
        wsprintfA(t[nl++], "COLLISION NODES %d / %d", pl ? I32(pl, 8) : -1, pl ? I32(pl, 0xc) : -1);
        if (!g_dnsec) wsprintfA(t[nl++], "NO ROUTE DATA (WORLD NOT A LOOSE FILE)");
        int wmax = 0; for (int i = 0; i < nl; i++) if (lstrlenA(t[i]) > wmax) wmax = lstrlenA(t[i]);
        float x = 6 * px, y = 6 * px + (sd.Height * 0.10f);
        /* text uses the shared quad builder: render into g_ovv, then append to g_dv */
        g_ovn = 0; ov_rect(x - px * 2, y - px * 2, (wmax * 6 + 3) * px, (nl * 10 + 2) * px, 0xA0000000);
        for (int i = 0; i < nl; i++) ov_text(x, y + i * 10 * px, px, t[i], 0xFFFFFFFF);
        for (int i = 0; i < g_ovn && g_dvn < 60000; i++) g_dv[g_dvn++] = g_ovv[i];
        g_ovn = 0;
    }
    if (!g_dvn) return;
    static DWORD sb; static int have_sb;
    if (!have_sb) { if (((HRESULT (WINAPI *)(void *, DWORD, DWORD *))vt[57])(dev, 1, &sb) != 0) return; have_sb = 1; }
    if (((HRESULT (WINAPI *)(void *, DWORD))vt[55])(dev, sb) != 0) { have_sb = 0; return; }   /* capture the game's state */
    if (((HRESULT (WINAPI *)(void *))vt[34])(dev) == 0) {   /* BeginScene */
        DWORD vp[6] = { 0, 0, sd.Width, sd.Height, 0, 0x3f800000 };
        ((HRESULT (WINAPI *)(void *, DWORD *))vt[40])(dev, vp);
        HRESULT (WINAPI *rs)(void *, DWORD, DWORD) = vt[50];
        rs(dev, 7, 0); rs(dev, 14, 0); rs(dev, 15, 0); rs(dev, 22, 1); rs(dev, 28, 0); rs(dev, 137, 0);
        rs(dev, 27, 1); rs(dev, 19, 5); rs(dev, 20, 6);
        ((HRESULT (WINAPI *)(void *, DWORD, void *))vt[61])(dev, 0, NULL);
        HRESULT (WINAPI *tss)(void *, DWORD, DWORD, DWORD) = vt[63];
        tss(dev, 0, 1, 2); tss(dev, 0, 2, 0); tss(dev, 0, 4, 2); tss(dev, 0, 5, 0); tss(dev, 1, 1, 1); tss(dev, 1, 4, 1);
        ((HRESULT (WINAPI *)(void *, DWORD))vt[76])(dev, 0x44);
        for (int s0 = 0; s0 < g_dvn; s0 += 30000) {
            int n = g_dvn - s0; if (n > 30000) n = 30000;
            ((HRESULT (WINAPI *)(void *, DWORD, UINT, const void *, UINT))vt[72])(dev, 4, n / 3, g_dv + s0, sizeof(OVV));
        }
        ((HRESULT (WINAPI *)(void *))vt[35])(dev);
    }
    ((HRESULT (WINAPI *)(void *, DWORD))vt[54])(dev, sb);   /* restore */
}

/* ---- start-up settings. The game's options live at 0x554528 (pointer at 0x53e3bc): +0x98 music volume and +0x9c
   effects volume (floats, 1.0 = full), +0x20c image quality and +0x210 detail level (1..10), +0x214 texture
   compression (1..5). The Graphics menu applies them with renderer(0x549dfc)->0x4bec30(quality, detail, compression).
   Once, on the first menu frame (after the game set its defaults; a saved game loaded later still wins). ---- */
static void startup_settings(void)
{
    static int done; if (done) return;
    BYTE *st = *(BYTE **)0x0053E3BC, *fe = *(BYTE **)0x005544A8, *rnd = *(BYTE **)0x00549DFC;
    if (!st || !fe || !rnd || *(int *)0x00554450 == 4) return;
    float *mus = (float *)(st + 0x98), *sfx = (float *)(st + 0x9c);
    if (*mus <= 0.0f && *sfx <= 0.0f) return;                 /* defaults not set yet */
    done = 1;
    LOG("settings at start: quality %d detail %d compression %d sound quality %d music %.2f effects %.2f",
        I32(st, 0x20c), I32(st, 0x210), I32(st, 0x214), I32(st, 0xa0), *mus, *sfx);
    if (cfg_volume_pct != 100) { *mus *= cfg_volume_pct / 100.0f; *sfx *= cfg_volume_pct / 100.0f; }
    /* compression: the renderer only takes its high-quality texture path while it is below 4 (0x4dc4d3), so 1 (least
       compression) is best; the game's default is 3 */
    if (cfg_gfx_max && (I32(st, 0x20c) != 10 || I32(st, 0x210) != 10 || I32(st, 0x214) != 1)) {
        I32(st, 0x20c) = 10; I32(st, 0x210) = 10; I32(st, 0x214) = 1;
        ((void (__fastcall *)(void *, void *, int, int, int))0x004BEC30)(rnd, 0, I32(st, 0x20c), I32(st, 0x210), I32(st, 0x214));
    }
    /* sound quality +0xa0: 0 low .. 2 high. The sound system itself is switched by the game's own /highqualitysound
       (added to the command line, see h_GetCommandLineA) - calling its setter here crashed (0x4af6eb: DirectSound not
       up yet). Only store it, so the Sound menu shows High and any later re-apply (0x427970) keeps it. */
    if (cfg_gfx_max) I32(st, 0xa0) = 2;
    LOG("settings now: quality %d detail %d compression %d sound quality %d music %.2f effects %.2f",
        I32(st, 0x20c), I32(st, 0x210), I32(st, 0x214), I32(st, 0xa0), *mus, *sfx);
}
static HRESULT WINAPI h_Present(void *dev, const RECT *a, const RECT *b, HWND w, const void *r)
{
    g_frames++;
    frame_cap();
    reset_keys(); pause_watch();
    if (cfg_unlock) {   /* worlds (bits 0-4) and tracks (bit world*5+4+track) in the profile's unlock mask */
        BYTE *prof = *(BYTE **)0x0053E3BC;
        if (prof && (I32(prof, 0x220) & 0x3FFFFFFF) != 0x3FFFFFFF) { I32(prof, 0x220) |= 0x3FFFFFFF; static int n; if (n++ < 3) LOG("unlock: all worlds and tracks"); }
    }
    dbg_overlay(dev);    /* debug overlay (off unless enabled) */
    overlay_draw(dev);   /* before the test screenshot, so it shows */
    { static LONG seen; if (g_texguard_hits != seen) { seen = g_texguard_hits; static int n; if (n++ < 20) LOG("texture guard: stale texture reference caught (%ld so far)", seen); } }
    if (g_shot_pending) { g_shot_pending = 0; d3d_shot(dev); }
    if (g_hero_say >= 0 && NA && I32(NA, 0x5c) == 1) {   /* host: confirm hero choices in the chat */
        int p = g_hero_say; g_hero_say = -1;
        char line[48]; wsprintfA(line, "SRV:P%d=%s", p + 1, hero_label(g_hero[p & 7]));
        chat_say(line);
    } else if (g_hero_say >= 0 && (!NA || I32(NA, 0x5c) != 1)) g_hero_say = -1;
    if (NA && g_pick_hero != g_pick_sent) {   /* online: tell the host about a Berg / mech pick from the character screen */
        int role = I32(NA, 0x5c), me = local_id();
        if (role == 1 && me >= 0 && me < 8) { g_hero[me] = g_pick_hero; g_hero_say = me; g_pick_sent = g_pick_hero; }
        else if (role == 2 && I32(NA, 0x64) == 4) {
            char line[40];
            if (g_pick_hero == HERO_BERG) lstrcpyA(line, "PICKED THE BERG");
            else if (g_pick_hero == HERO_MECH) lstrcpyA(line, "PICKED THE MECH");
            else if (g_pick_hero >= HERO_DRIVER) wsprintfA(line, "PICKED HERO #%d", g_pick_hero - HERO_DRIVER);
            else lstrcpyA(line, "PICKED NORMAL");
            if (g_pick_hero || g_pick_sent > 0) {
                chat_say(line);
            }
            g_pick_sent = g_pick_hero;
        }
    }
    if (g_upg_say && NA && I32(NA, 0x5c) == 1) {
        char line[48], e[16], g[16];
        if (g_upg_say == 2) wsprintfA(line, "SRV: EVERYONE IS %s", g_all_hero ? hero_label(g_all_hero) : "NORMAL");
        else {
            if (g_engine_pm >= 0) wsprintfA(e, "%d.%02d", g_engine_pm / 1000, (g_engine_pm % 1000) / 10); else lstrcpyA(e, "-");
            if (g_grip_pm >= 0) wsprintfA(g, "%d.%02d", g_grip_pm / 1000, (g_grip_pm % 1000) / 10); else lstrcpyA(g, "-");
            wsprintfA(line, "SRV:ENGINE %s GRIP %s", e, g);
        }
        g_upg_say = 0;
        chat_say(line);
    } else if (g_upg_say && (!NA || I32(NA, 0x5c) != 1)) g_upg_say = 0;
    if (g_speed_say) {
        g_speed_say = 0;
        if (NA && I32(NA, 0x5c) == 1) {
            char v[16], line[48]; speed_text(g_speed_pm, v); wsprintfA(line, "SRV: CAR SPEED X%s", v);
            chat_say(line);
        }
    }
    /* host picking the next track: once world, track and laps are chosen (the game moves on to the name screen 0x1f)
       or the host backs out of the world menu, go back to the lobby - the session never closed */
    if (g_map_pick) {
        BYTE *fe = *(BYTE **)0x005544A8; int scr = fe ? I32(fe, 0x19c) : -1;
        if (!fe || !NA || I32(NA, 0x5c) != 1 || *(int *)0x00554450 == 4) { g_map_pick = 0; }
        else if (GetTickCount() - g_map_pick_t > 300 && scr != -1 &&
                 (scr == 0x1f || scr == 0x20 || scr == 0x21 || scr == 0x22 || FE_DEPTH(fe) < g_map_pick_depth ||
                  (scr != 0x1b && scr != 0x1c && scr != 0x1d && scr != 0x1e))) {
            ((void (__fastcall *)(void *, void *, int, int, int))0x0041DBF0)(fe, 0, 0x17, -1, 0);
            LOG("net: next track picked (menu %x): world %d track %d laps %d extras %d page %d -> lobby", scr,
                I32(RACE, 0xc), I32(RACE, 0x10), I32(RACE, 0x14), g_extras, g_extras_page_sel);
            {   char line[48]; const char *nm = g_extras ? (g_extras_page_sel * 4 + I32(RACE, 0x10) - 1 >= 0 && g_extras_page_sel * 4 + I32(RACE, 0x10) - 1 < 8 ? extras_track_name(g_extras_page_sel * 4 + I32(RACE, 0x10) - 1) : NULL) : NULL;
                if (nm && *nm) wsprintfA(line, "SRV: NEXT TRACK %s", nm); else lstrcpyA(line, "SRV: NEXT TRACK PICKED");
                chat_say(line); }
            g_map_pick = 0;
        }
    }
    /* after the race: once the menus are back, reopen the lobby (or let the host pick the next track first) */
    {
        if (g_lobby_return && *(int *)0x00554450 != 4) g_lobby_return = 0;
        if (g_lobby_goto && *(int *)0x00554450 != 4) {
            BYTE *fe = *(BYTE **)0x005544A8;
            if (GetTickCount() - g_lobby_goto_t < 1000) ;
            else if (fe && I32(fe, 0x19c) != -1 && I32(fe, 0x19c) != 0x17 && I32(fe, 0x19c) != 0x29) {
                if (g_saved_role >= 0 && NA) { I32(NA, 0x5c) = g_saved_role; g_saved_role = -1; }
                if (cfg_map_pick && NA && I32(NA, 0x5c) == 1) {
                    /* host: straight to world -> track -> laps with the session still open, then back to the lobby */
                    ((void (__fastcall *)(void *, void *, int, int, int))0x0041DBF0)(fe, 0, 0x1b, -1, 0);
                    g_map_pick = 1; g_map_pick_depth = FE_DEPTH(fe); g_map_pick_t = GetTickCount();
                    chat_say("SRV: HOST IS PICKING THE NEXT TRACK");
                    LOG("net: host picks the next track (was menu %x, depth %d)", I32(fe, 0x19c), g_map_pick_depth);
                } else {
                    ((void (__fastcall *)(void *, void *, int, int, int))0x0041DBF0)(fe, 0, 0x17, -1, 0);
                    LOG("net: lobby menu reopened (was menu %x)", I32(fe, 0x19c));
                }
                g_lobby_goto = 0;
            } else if (fe && I32(fe, 0x19c) == 0x17) g_lobby_goto = 0;
        }
    }
    if (g_launch_pending) {
        g_launch_pending = 0;
        {   /* same random numbers on every PC (AI racers, pickups...) */
            ((void (__cdecl *)(void))0x004B99B0)();
            DWORD sd = (DWORD)g_race_seed;
            *(DWORD *)(0x00679E48 + 0x10) = sd; *(DWORD *)(0x00679E48 + 0x24) = sd ^ 0x5A5A5A5A;
            *(DWORD *)(0x00679E48 + 0x30) = sd * 3 + 1; *(DWORD *)(0x00679E48 + 0x3C) = sd * 7 + 3;
            BYTE *ptd = ((BYTE *(__cdecl *)(void))0x0051E552)(); if (ptd) *(DWORD *)(ptd + 0x14) = sd;
            LOG("net: random seed %08lx", sd);
        }
        /* same sequence the game's own demo-race launcher (0x406ce0) uses */
        ((void (__fastcall *)(void *, void *, int))0x0042A770)(*(void **)0x00554470, 0, 1);
        ((void (__fastcall *)(void *, void *, int))0x0041DE70)(*(void **)0x005544A8, 0, 1);
        LOG("net: race launch requested (frontend closing)");
    }
    startup_settings();
    {   /* ReShade race gate (reshade-shaders\Shaders\LR2Gate.fx): hold the virtual F24 key while a race is on screen, so
           the race-only effects (ambient shadows, haze, bloom) stay out of the menus. Posted as window messages only - the
           game reads its keys through DirectInput and never sees them. Re-sent every second (focus changes reset keys). */
        static int sent = -1; static DWORD t;
        BYTE *rm = *(BYTE **)0x00554474;
        int on = *(int *)0x00554450 == 4 && rm != NULL;
        DWORD now = GetTickCount();
        if (g_gamewnd && (on != sent || (on && now - t > 1000))) {
            PostMessageA(g_gamewnd, on ? WM_KEYDOWN : WM_KEYUP, VK_F24, on ? 0x00760001 : 0xC0760001);
            if (on != sent) LOG("reshade gate: %s", on ? "race effects on" : "race effects off");
            sent = on; t = now;
        }
    }
    HRESULT hr = o_Present(dev, a, b, w, r);
    if (g_netquit) { g_netquit = 0; if (NA && I32(NA, 0x5c) == 1 && *(int *)0x00554450 == 4) { ((void (__fastcall *)(void *))0x00494DE0)(NA); g_lobby_return = 1; LOG("net: host quit (test)"); } }
    /* leave the race at a frame boundary: first close the menus (as the host's game does
       itself), draw one clean frame, then tear the race down */
    if (g_lobby_return == 1) { if (*(int *)0x00554450 == 4) { close_race_menus(); g_lobby_return = 2; } else g_lobby_return = 0; }
    else if (g_lobby_return == 2) exit_race_to_lobby();
    { static HRESULT lasthr; static int n; if (hr != lasthr && n < 20) { n++; LOG("present: hr=%08lx (foreground=%d)", hr, GetForegroundWindow() == g_gamewnd); lasthr = hr; } }
    return hr;
}

static HRESULT WINAPI h_D3DCreateDevice(void *self, UINT adapter, DWORD type, HWND w, DWORD flags, PP8 *pp, void **dev)
{
    if (pp) LOG("D3D CreateDevice: %ux%u fmt=%lu windowed=%d depth=%d/%lu refresh=%u flags=%08lx",
                pp->W, pp->H, pp->Fmt, pp->Windowed, pp->AutoDepth, pp->DepthFmt, pp->Refresh, flags);
    HRESULT hr = o_D3DCreateDevice(self, adapter, type, w, flags, pp, dev);
    LOG("D3D CreateDevice -> %08lx", hr);
    if (hr == 0 && dev && *dev) {   /* frame cap, start-up settings, reset key, on-screen text, overlay: wanted offline too */
        void **vt = *(void ***)*dev;
        if (vt[15] != (void *)h_Present) { o_Present = (Present_t)vt[15]; void *p = (void *)h_Present; write_mem(&vt[15], &p, 4); }
        if (vt[37] != (void *)h_SetTransform) { o_SetTransform = (SetTransform_t)vt[37]; void *p = (void *)h_SetTransform; write_mem(&vt[37], &p, 4); }
    }
    return hr;
}
static void *WINAPI h_Direct3DCreate8(UINT v)
{
    void *d = o_Direct3DCreate8(v);
    LOG("Direct3DCreate8(%u) -> %p", v, d);
    if (d) {
        void **vt = *(void ***)d;
        if (vt[15] != (void *)h_D3DCreateDevice) {
            o_D3DCreateDevice = (D3DCreateDevice_t)vt[15];
            void *p = (void *)h_D3DCreateDevice; write_mem(&vt[15], &p, 4);
        }
    }
    return d;
}


/* ------------------------------------------------------------- display */
static RECT g_mon;           /* target monitor rect */

static int is_borderless(void) { return lstrcmpiA(cfg_display, "borderless") == 0; }
static int is_windowed(void)   { return lstrcmpiA(cfg_display, "fullscreen") != 0; }

static void pick_monitor(void)
{
    HMONITOR m = MonitorFromPoint((POINT){0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi; mi.cbSize = sizeof mi;
    if (GetMonitorInfoA(m, &mi)) g_mon = mi.rcMonitor;
    else SetRect(&g_mon, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    if (cfg_width <= 0)  cfg_width  = g_mon.right - g_mon.left;
    if (cfg_height <= 0) cfg_height = g_mon.bottom - g_mon.top;
}

typedef LPSTR (WINAPI *GetCommandLineA_t)(void);
static GetCommandLineA_t o_GetCommandLineA;
static char g_cmdline[2048];
static LPSTR WINAPI h_GetCommandLineA(void)
{
    if (!g_cmdline[0]) {
        lstrcpynA(g_cmdline, o_GetCommandLineA(), 1500);
        char extra[256] = "";
        if (is_windowed() && !strstr(g_cmdline, "/windowed")) lstrcatA(extra, " /windowed");
        if (!strstr(g_cmdline, "/width"))  wsprintfA(extra + lstrlenA(extra), " /width %d", cfg_width);
        if (!strstr(g_cmdline, "/height")) wsprintfA(extra + lstrlenA(extra), " /height %d", cfg_height);
        char xa[128] = ""; GetPrivateProfileStringA("Game", "ExtraArgs", "", xa, sizeof xa, g_ini);
        if (xa[0]) { lstrcatA(extra, " "); lstrcatA(extra, xa); }
        if (cfg_gfx_max && !strstr(g_cmdline, "qualitysound") && !strstr(xa, "qualitysound")) lstrcatA(extra, " /highqualitysound");
        lstrcatA(g_cmdline, extra);
        LOG("command line options:%s", extra);
    }
    return g_cmdline;
}

/* Keep running in the background: the game stops its whole main loop while its
   window is inactive, which in an online race would freeze both players. */
static WNDPROC o_GameWndProc;
static LRESULT CALLBACK h_GameWndProc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    /* the game must never see focus changes: losing focus stops its main loop, and regaining
       it makes it rebuild its graphics/textures mid-game (crashes). Windows' default handling
       still runs, so keyboard focus behaves normally. */
    if (m == WM_ACTIVATEAPP || m == WM_ACTIVATE || m == WM_KILLFOCUS || m == WM_SETFOCUS || m == WM_NCACTIVATE) {
        static int n; if (n++ < 5) LOG("window: focus message %x kept from the game", m);
        if (m == WM_ACTIVATEAPP) return 0;
        return DefWindowProcA(w, m, wp, lp);
    }
    return CallWindowProcA(o_GameWndProc, w, m, wp, lp);
}

/* the renderer skips drawing unless the game window is the active window; keep
   drawing in the background (online, the other player's moves must keep showing) */
static HWND (WINAPI *o_GetActiveWindow)(void);
static HWND WINAPI h_GetActiveWindow(void)
{
    HWND w = o_GetActiveWindow();
    return (g_gamewnd && !IsIconic(g_gamewnd)) ? g_gamewnd : w;
}

typedef HWND (WINAPI *CreateWindowExA_t)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
static CreateWindowExA_t o_CreateWindowExA;
static HWND WINAPI h_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w, int h,
                                     HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
    int game = (ULONG_PTR)cls > 0xFFFF && lstrcmpA(cls, "Saracen II") == 0;
    if (game && is_borderless()) {
        ex = 0; style = WS_POPUP;
        x = g_mon.left; y = g_mon.top; w = g_mon.right - g_mon.left; h = g_mon.bottom - g_mon.top;
    } else if (game && is_windowed()) {
        /* centre the normal window on the monitor */
        x = g_mon.left + ((g_mon.right - g_mon.left) - w) / 2;
        y = g_mon.top + ((g_mon.bottom - g_mon.top) - h) / 2;
        if (cfg_wx >= 0) x = g_mon.left + cfg_wx;
        if (cfg_wy >= 0) y = g_mon.top + cfg_wy;
    }
    HWND r = o_CreateWindowExA(ex, cls, title, style, x, y, w, h, parent, menu, inst, param);
    if (game && r && (cfg_network || cfg_harness[0]) && !o_GetActiveWindow && GetPrivateProfileIntA("Debug", "BackgroundRender", 1, g_ini))
        patch_iat(0x0052F1BC, (void *)h_GetActiveWindow, (void **)&o_GetActiveWindow);
    if (game && r && (cfg_network || cfg_harness[0]))
        o_GameWndProc = (WNDPROC)SetWindowLongPtrA(r, GWLP_WNDPROC, (LONG_PTR)h_GameWndProc);
    if (game) { g_gamewnd = r; LOG("game window %p: %dx%d at %d,%d style=%08lx", r, w, h, x, y, style); }
    return r;
}

typedef BOOL (WINAPI *AdjustWindowRectEx_t)(LPRECT, DWORD, BOOL, DWORD);
static AdjustWindowRectEx_t o_AdjustWindowRectEx;
static BOOL WINAPI h_AdjustWindowRectEx(LPRECT r, DWORD st, BOOL menu, DWORD ex)
{
    if (is_borderless()) return TRUE;   /* no frame */
    return o_AdjustWindowRectEx(r, st, menu, ex);
}

typedef BOOL (WINAPI *MoveWindow_t)(HWND, int, int, int, int, BOOL);
static MoveWindow_t o_MoveWindow;
static BOOL WINAPI h_MoveWindow(HWND w, int x, int y, int cx, int cy, BOOL rp)
{
    if (w && w == g_gamewnd && is_borderless())
        return o_MoveWindow(w, g_mon.left, g_mon.top, g_mon.right - g_mon.left, g_mon.bottom - g_mon.top, rp);
    return o_MoveWindow(w, x, y, cx, cy, rp);
}

/* Camera horizontal FOV: 90 degrees at 4:3; widen for wider screens (Hor+) */
static void apply_fov(void)
{
    if (cfg_height <= 0) return;
    double aspect = (double)cfg_width / (double)cfg_height;
    if ((!cfg_fovfix || aspect <= 4.0 / 3.0 + 0.01) && !cfg_fov_extra) return;
    if (!bytes_are(0x0044A0FF, "c783a40100000000b442")) { LOG("FOV: code not recognised, skipped"); return; }
    double half = atan(tan(45.0 * 3.14159265358979 / 180.0) * (cfg_fovfix && aspect > 4.0 / 3.0 ? aspect / (4.0 / 3.0) : 1.0));
    float fov = (float)(2.0 * half * 180.0 / 3.14159265358979) + (float)cfg_fov_extra;   /* [Display] FOVExtra on top */
    write_mem((void *)0x0044A105, &fov, 4);
    g_fov_base = fov;
    LOG("FOV: aspect %.3f -> horizontal FOV %.1f", aspect, fov);
}
/* Speed FOV: the camera (0x44a063) already has a hidden mode that widens the view with speed - FOV = 90 + 50 * min(mph/130, 1),
   smoothed 0.25/0.75 per frame - used only when a camera flag ([g70+0x17c]+0x178 & 0x1000) is set. Always take that path,
   with our widescreen FOV as the base and [Display] SpeedFOV degrees as the range. Camera only: no effect on the race. */
static void apply_speed_fov(void)
{
    if (!cfg_speed_fov) return;
    if (!bytes_are(0x0044A075, "f6c4100f8481000000f6c404757c") || !bytes_are(0x0044A0D1, "d80da00f5300d80538195300")) { LOG("speed FOV: code not recognised, skipped"); return; }
    static const unsigned char nop6[6] = { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
    g_fov_range = (float)cfg_speed_fov;
    float *pr = &g_fov_range, *pb = &g_fov_base;
    write_mem((void *)0x0044A078, nop6, 6);
    write_mem((void *)0x0044A081, nop6, 2);
    write_mem((void *)0x0044A0D3, &pr, 4);
    write_mem((void *)0x0044A0D9, &pb, 4);
    LOG("speed FOV: %.1f -> %.1f degrees at top speed", g_fov_base, g_fov_base + g_fov_range);
}


/* ------------------------------------------------------------- movies */
/* Replacement for the game's movie player (0x499500): plays the MPEG-1 file with
 * Windows' own DirectShow filters inside the game window. Space / Enter / Esc skip. */

static int key_down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

static int __cdecl h_PlayMovie(const char *path, int flag)
{
    (void)flag;
    { const char *f = strrchr(path, '\\'); LOG("movie: %s", f ? f + 1 : path); }   /* not the folder: it can hold the Windows account name */
    WCHAR wpath[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH);
    if (GetFileAttributesW(wpath) == INVALID_FILE_ATTRIBUTES) { LOG("movie: file not found"); return 1; }

    HRESULT hrc = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    IGraphBuilder *gb = NULL; IMediaControl *mc = NULL; IMediaEventEx *me = NULL;
    IVideoWindow *vw = NULL; IBasicVideo *bv = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_FilterGraph, NULL, CLSCTX_INPROC_SERVER, &IID_IGraphBuilder, (void **)&gb);
    if (FAILED(hr)) { LOG("movie: FilterGraph failed %08lx", hr); goto done; }
    hr = IGraphBuilder_RenderFile(gb, wpath, NULL);
    if (FAILED(hr)) { LOG("movie: RenderFile failed %08lx", hr); goto done; }
    IGraphBuilder_QueryInterface(gb, &IID_IMediaControl, (void **)&mc);
    IGraphBuilder_QueryInterface(gb, &IID_IMediaEventEx, (void **)&me);
    IGraphBuilder_QueryInterface(gb, &IID_IVideoWindow, (void **)&vw);
    IGraphBuilder_QueryInterface(gb, &IID_IBasicVideo, (void **)&bv);

    HWND owner = g_gamewnd;
    if (vw && owner) {
        RECT rc; GetClientRect(owner, &rc);
        int cw = rc.right, ch = rc.bottom;
        long vwid = 4, vhei = 3;
        if (bv) IBasicVideo_GetVideoSize(bv, &vwid, &vhei);
        if (vwid <= 0 || vhei <= 0) { vwid = 4; vhei = 3; }
        /* letterbox to keep the movie's aspect ratio */
        int w = cw, h = (int)((long long)cw * vhei / vwid);
        if (h > ch) { h = ch; w = (int)((long long)ch * vwid / vhei); }
        IVideoWindow_put_Owner(vw, (OAHWND)owner);
        IVideoWindow_put_WindowStyle(vw, WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN);
        IVideoWindow_put_MessageDrain(vw, (OAHWND)owner);
        IVideoWindow_SetWindowPosition(vw, (cw - w) / 2, (ch - h) / 2, w, h);
        IVideoWindow_put_Visible(vw, OATRUE);

        /* black background around the letterbox */
        HDC dc = GetDC(owner); FillRect(dc, &rc, (HBRUSH)GetStockObject(BLACK_BRUSH)); ReleaseDC(owner, dc);
    }
    if (!mc) goto done;
    hr = IMediaControl_Run(mc);
    LOG("movie: playing, Run=%08lx", hr);

    /* ignore keys already held when the movie starts */
    int held = key_down(VK_SPACE) || key_down(VK_RETURN) || key_down(VK_ESCAPE);
    DWORD t0 = GetTickCount();
    DWORD limit = 10 * 60 * 1000;
    {
        IMediaPosition *mp = NULL; REFTIME dur = 0;
        if (SUCCEEDED(IGraphBuilder_QueryInterface(gb, &IID_IMediaPosition, (void **)&mp)) && mp) {
            if (SUCCEEDED(IMediaPosition_get_Duration(mp, &dur)) && dur > 0.5) limit = (DWORD)(dur * 1000.0) + 2500;
            IMediaPosition_Release(mp);
        }
        LOG("movie: length %.1fs", dur);
    }
    for (;;) {
        MSG m;
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) { PostQuitMessage((int)m.wParam); goto stop; }
            TranslateMessage(&m); DispatchMessageA(&m);
        }
        long ev; LONG_PTR p1, p2;
        while (me && IMediaEventEx_GetEvent(me, &ev, &p1, &p2, 0) == S_OK) {
            IMediaEventEx_FreeEventParams(me, ev, p1, p2);
            if (ev == EC_COMPLETE || ev == EC_USERABORT || ev == EC_ERRORABORT) { LOG("movie: finished (event %ld)", ev); goto stop; }
        }
        if (cfg_harness[0] && GetTickCount() - t0 > 1000) { LOG("movie: auto-skipped (test profile)"); goto stop; }
        int k = key_down(VK_SPACE) || key_down(VK_RETURN) || key_down(VK_ESCAPE);
        if (!k) held = 0;
        else if (!held && GetForegroundWindow() == owner) { LOG("movie: skipped by player"); goto stop; }
        if (GetTickCount() - t0 > limit) { LOG("movie: reached its length, stopping"); break; }
        Sleep(10);
    }
stop:
    IMediaControl_Stop(mc);
    /* swallow the skip key so the game doesn't also act on it */
    while (key_down(VK_SPACE) || key_down(VK_RETURN) || key_down(VK_ESCAPE)) Sleep(10);
done:
    if (vw) { IVideoWindow_put_Visible(vw, OAFALSE); IVideoWindow_put_Owner(vw, (OAHWND)NULL); IVideoWindow_Release(vw); }
    if (bv) IBasicVideo_Release(bv);
    if (me) IMediaEventEx_Release(me);
    if (mc) IMediaControl_Release(mc);
    if (gb) IGraphBuilder_Release(gb);
    if (SUCCEEDED(hrc)) CoUninitialize();
    if (g_gamewnd) InvalidateRect(g_gamewnd, NULL, TRUE);
    return 1;
}


/* ---- "EXTRAS": a virtual 6th world. The world menu's EXIT slot becomes EXTRAS (Esc/T still go back);
   internally the game sees world 4 (Car Craze) everywhere, only the .wrl file and the menu labels differ ---- */
static int extras_mode_ok(int m) { return m == 0 || m == 5 || m == -1; }   /* arcade single race / time attack; -1 = 2 Player (split screen + network) while in the menus */
typedef void (__fastcall *LineId_t)(void *line, void *edx, int id, int a, int b);
typedef void (__fastcall *LineTxt_t)(void *line, void *edx, const WORD *t, int a, int b);
static void line_text(void *line, const char *s, int a, int b)
{
    static WORD buf[8][40]; static int k; WORD *w = buf[k++ & 7]; int i = 0;
    for (; s[i] && i < 39; i++) w[i] = (BYTE)s[i]; w[i] = 0;
    ((LineTxt_t)0x004B3980)(line, 0, w, a, b);
}
static void __fastcall h_WorldLine(void *line, void *edx, int id, int a, int b)    /* world menu, slot 5 */
{
    if (extras_mode_ok(I32(RACE, 8))) { line_text(line, "EXTRAS", a, b); return; }
    ((LineId_t)0x004B3B10)(line, edx, id, a, b);
}
/* EXTRAS pages: 4 tracks per page + "MORE" in the 5th slot. Page p uses extras.wrl / extras2.wrl ...,
   and track k on page p is EXTRAS track number p*4+k (music extras<n>, minimap EXTRAS<n>, loading screen) */
/* track names come from mods\extras.ini, [Tracks] Track1..Track8 ("-" = hidden slot); default "TRACK n" */
static char g_extras_names[EXTRAS_PAGES * 4][24]; static int g_extras_names_ok;
static const char *extras_track_name(int i)
{
    if (!g_extras_names_ok) {
        char ini[MAX_PATH], key[16], def[16]; wsprintfA(ini, "%smods\\extras.ini", g_dir);
        for (int j = 0; j < EXTRAS_PAGES * 4; j++) {
            wsprintfA(key, "Track%d", j + 1); wsprintfA(def, "TRACK %d", j + 1);
            GetPrivateProfileStringA("Tracks", key, def, g_extras_names[j], sizeof g_extras_names[j], ini);
        }
        g_extras_names_ok = 1;
    }
    return g_extras_names[i];
}
static int g_extras_page;     /* page shown (g_extras_page_sel: page the race was picked from, declared above) */
static const char *extras_slot_name(int k) { return k == 4 ? "MORE ..." : extras_track_name(g_extras_page * 4 + k); }
/* a slot is selectable once its world file exists (unbuilt tracks show greyed) */
static int extras_slot_ready(int k)
{
    if (k == 4) return 1;
    if (!strcmp(extras_slot_name(k), "-")) return 0;
    char f[MAX_PATH]; wsprintfA(f, "mods\\Game Data\\Saved Worlds\\extras_t%d.wrl", g_extras_page * 4 + k + 1);
    return GetFileAttributesA(f) != INVALID_FILE_ATTRIBUTES;
}
static int extras_track(void) { int t = I32(RACE, 0x10); if (t < 1 || t > 4) t = 1; return g_extras_page_sel * 4 + t; }
/* ---- car shadows from the sun: the renderer builds each model's shadow volume (0x4c6980, called at 0x4bd9b3) along the
   world direction stored in its render instance at +0xd8. On EXTRAS tracks set that to the track's sun (mods\extras.ini
   [Sun] Track<n>=x,y,z = the direction sunlight travels, same as the sky and key light) just before each shadow is built.
   The stock worlds use the position of their own sun (the lens-flare object in the world file); [SunFlare] World<n>= overrides it. ---- */
static const float g_stock_sun[4][3] = { { 137.4f, 97.6f, 340.7f }, { 197.0f, 89.7f, -229.6f }, { -458.2f, 40.1f, -143.2f }, { 35.0f, 82.0f, 50.0f } };   /* Sandy, Arctic, Dino, Mars */
static int g_wrl = -1;       /* stock world whose file was opened last, same order as g_stock_sun; -1 = none seen */
static void note_world(const char *name)
{
    static const char *const f[4] = { "SANDY.WRL", "ARCTIC.WRL", "DINO.WRL", "MARS.WRL" };
    if (!name) return;
    const char *b = strrchr(name, '\\'); b = b ? b + 1 : name;
    for (int i = 0; i < 4; i++) if (!lstrcmpiA(b, f[i])) g_wrl = i;
}
static float g_sun[3], g_sunp[3]; static int g_sun_track = -1, g_sun_ok;   /* g_sun_ok: 1 = direction g_sun, 2 = sun point g_sunp */
static int read3(const char *sec, const char *key, float *o)
{
    char ini[MAX_PATH], v[64]; wsprintfA(ini, "%smods\\extras.ini", g_dir);
    GetPrivateProfileStringA(sec, key, "", v, sizeof v, ini);
    return sscanf(v, "%f , %f , %f", &o[0], &o[1], &o[2]) == 3 || sscanf(v, "%f %f %f", &o[0], &o[1], &o[2]) == 3;
}
static void sun_for_track(void)
{
    int world = I32(RACE, 0xc), ex = g_extras && extras_mode_ok(I32(RACE, 8)) && world == 4;
    int stock = world < 0 || world > 3 ? -1 : g_wrl >= 0 ? g_wrl : world;      /* go by the file: it says for certain which world this is */
    int key = ex ? 100 + extras_track() : world + 10 * (stock + 1);
    if (key == g_sun_track) return;
    g_sun_track = key; g_sun_ok = 0;
    char k[16];
    if (ex) wsprintfA(k, "Track%d", extras_track()); else wsprintfA(k, "World%d", world);
    if (read3("SunFlare", k, g_sunp)) g_sun_ok = 2;                         /* the world's sun flare object position */
    else if (read3("Sun", k, g_sun)) {                                       /* or just a direction */
        float n = sqrtf(g_sun[0] * g_sun[0] + g_sun[1] * g_sun[1] + g_sun[2] * g_sun[2]);
        if (n > 1e-3f && g_sun[1] < 0) { g_sun[0] /= n; g_sun[1] /= n; g_sun[2] /= n; g_sun_ok = 1; }
    }
    else if (!ex && stock >= 0 && stock < 4) { memcpy(g_sunp, g_stock_sun[stock], sizeof g_sunp); g_sun_ok = 2; }
    LOG("shadows: %s %s (world file %d) -> %s", ex ? "extras" : "world", k, g_wrl, g_sun_ok == 2 ? "from the sun flare point" : g_sun_ok ? "fixed sun direction" : "game default");
}
static void shadow_dir(BYTE *inst, float *d)
{
    if (g_sun_ok == 1) { d[0] = g_sun[0]; d[1] = g_sun[1]; d[2] = g_sun[2]; return; }
    float *p = (float *)(inst + 0x80), v[3];
    int ok = !IsBadReadPtr(p, 12) && p[0] == p[0] && p[1] == p[1] && p[2] == p[2] && fabsf(p[0]) < 20000 && fabsf(p[1]) < 20000 && fabsf(p[2]) < 20000;
    for (int i = 0; i < 3; i++) v[i] = (ok ? p[i] : 0.0f) - g_sunp[i];      /* from the sun towards the model */
    float n = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (n < 1e-3f) { v[0] = 0; v[1] = -1; v[2] = 0; n = 1; }
    for (int i = 0; i < 3; i++) d[i] = v[i] / n;
    if (d[1] > -0.38f) {   /* a sun near the horizon would stretch shadows across the track: keep it at least ~22 degrees up */
        float h = sqrtf(d[0] * d[0] + d[2] * d[2]), s = h > 1e-3f ? 0.9248f / h : 0;
        d[0] *= s; d[2] *= s; d[1] = -0.38f;
    }
}
static void __fastcall h_ShadowVolume(void *model, void *edx, BYTE *inst)
{
    if (inst && *(int *)0x00554450 == 4) {
        sun_for_track();
        if (g_sun_ok) {
            float *d = (float *)(inst + 0xd8); shadow_dir(inst, d);
            d[0] = -d[0];   /* the shadow builder works with X mirrored against world-file coordinates (seen on Sandy: shadow was on the wrong side) */
        }
    }
    ((void (__fastcall *)(void *, void *, BYTE *))0x004C6980)(model, edx, inst);
}
static void __fastcall h_TrackLine(void *line, void *edx, int id, int a, int b)    /* track menu entries */
{
    if (g_extras && id >= 0xA1 && id <= 0xA5) { line_text(line, extras_slot_name(id - 0xA1), a, b); return; }
    ((LineId_t)0x004B3B10)(line, edx, id, a, b);
}
static void __fastcall h_Build(BYTE *fe, void *edx, int screen, int cursor)          /* screen build */
{
    ((void (__fastcall *)(void *, void *, int, int))0x0041DEC0)(fe, edx, screen, cursor);
    if (!g_extras || !extras_mode_ok(I32(RACE, 8)) || FE_DEPTH(fe) <= 0) return;
    if (screen == 0x1B && FE_CURSOR(fe) != 5) {            /* coming back: keep EXTRAS highlighted, not Xalax */
        ((void (__fastcall *)(void *, void *, int, int))0x004235A0)(fe, 0, FE_CURSOR(fe), 0);
        ((void (__fastcall *)(void *, void *, int, int))0x004235A0)(fe, 0, 5, 1);
        FE_CURSOR(fe) = 5;
    }
    if (screen == 0x1C) {                                     /* only the slots we actually have */
        for (int k = 0; k < 4; k++) I32(fe, 0x1f0 + k * 4) = !extras_slot_ready(k);
        I32(fe, 0x1f0 + 4 * 4) = 0;                           /* MORE */
    }
}
static int __fastcall h_FrontendInput(void *self, void *edx)                          /* menu item activated */
{
    BYTE *fe = (BYTE *)self; g_fe = fe;
    if (FE_DEPTH(fe) > 0 && FE_SCREEN(fe) == 0x1B) {
        int d = FE_DEPTH(fe), sel = FE_CURSOR(fe);
        if (sel == 5 && extras_mode_ok(I32(RACE, 8))) {
            FE_CURSOR(fe) = 4;                                  /* the game handles it as Xalax/Car Craze */
            int r = ((int (__fastcall *)(void *, void *))0x00420D30)(self, edx);
            I32(fe, 0x50 + d * 0x14) = 5;
            if (FE_DEPTH(fe) != d || FE_SCREEN(fe) != 0x1B) { g_extras = 1; LOG("menu: EXTRAS picked"); }
            return r;
        }
        if (sel >= 0 && sel <= 4) g_extras = 0;
    }
    if (g_extras && FE_DEPTH(fe) > 0 && FE_SCREEN(fe) == 0x1C) {   /* ignore greyed extras slots */
        int sel = FE_CURSOR(fe);
        if (sel == 4) {                                   /* MORE: next page (pushed, so Esc goes back a page) */
            g_extras_page = (g_extras_page + 1) % EXTRAS_PAGES;
            ((void (__fastcall *)(void *, void *, int, int, int))0x0041DBF0)(fe, 0, 0x1C, 0, 0);
            return 0;
        }
        if (sel >= 0 && sel < 4 && !extras_slot_ready(sel)) return 0;
        if (sel >= 0 && sel < 4) g_extras_page_sel = g_extras_page;
    }
    return ((int (__fastcall *)(void *, void *))0x00420D30)(self, edx);
}
/* music: EXTRAS track N plays game data\music\extras<N>.x instead of xalax.x */
static int __cdecl h_MusicName(char *out, const char *fmt, const char *pre, const char *name)
{
    static char nm[16];
    if (g_extras && extras_mode_ok(I32(RACE, 8)) && name && !lstrcmpiA(name, "xalax")) {   /* extras<track>.N */
        wsprintfA(nm, "extras%d", extras_track()); name = nm;
    }
    return ((int (__cdecl *)(char *, const char *, ...))0x00519F9F)(out, fmt, pre, name);
}
/* loading screen: EXTRAS track N uses Loading extras<N> 01-04 / Loading bar extras<N> (custom art in mods) */
static const char *extras_name(const char *name)
{
    static char nm[16];
    if (!g_extras || !extras_mode_ok(I32(RACE, 8)) || !name || lstrcmpiA(name, "xalax")) return name;
    wsprintfA(nm, "extras%d", extras_track()); return nm;
}
static int __cdecl h_LoadBgName(char *out, const char *fmt, const char *pc, const char *name)
{   return ((int (__cdecl *)(char *, const char *, ...))0x00519F9F)(out, fmt, pc, extras_name(name)); }
static int __cdecl h_LoadBarName(char *out, const char *fmt, const char *name)
{   return ((int (__cdecl *)(char *, const char *, ...))0x00519F9F)(out, fmt, extras_name(name)); }
/* minimap: EXTRAS uses Game Data\HUD\Maps\extras<track>.tga (-> .MIP in mods) */
static int __cdecl h_MapName(char *out, const char *fmt, const char *name, int track)
{
    if (g_extras && extras_mode_ok(I32(RACE, 8)) && name && !lstrcmpiA(name, "carcraze")) { name = "extras"; track = extras_track(); }
    return ((int (__cdecl *)(char *, const char *, ...))0x00519F9F)(out, fmt, name, track);
}
/* world objects link to their parent by name; a missing parent used to be a null-pointer crash */
static void __fastcall h_LinkParent(BYTE *obj, void *edx, BYTE *parent, int p3)
{
    if (!parent) {
        static int n; if (n++ < 20) LOG("world: '%.24s' has no parent '%.24s' - left unlinked", (char *)obj + 0x10, (char *)obj + 0x28);
        I32(obj, 0x40) = 0;
        if (p3 == 0) ((void (__fastcall *)(void *, void *))(*(void ***)obj)[2])(obj, 0);
        return;
    }
    ((void (__fastcall *)(void *, void *, void *, int))0x004A3040)(obj, edx, parent, p3);
}
static char *__fastcall h_WorldFile(void *self, void *edx, int w)                    /* world id -> .wrl (thiscall, 1 arg) */
{
    char *r = ((char *(__fastcall *)(void *, void *, int))0x00408910)(self, edx, w);
    if (g_extras && w == 4 && extras_mode_ok(I32(RACE, 8))) {
        /* one world file per track: the world object keeps every created object in a fixed 3200-entry array
           (+0xe0, count +0xdc, unchecked) - all EXTRAS tracks in one file overflowed it and corrupted the world */
        wsprintfA((char *)0x0055E060, "Game Data\\Saved Worlds\\extras_t%d.wrl", extras_track());
        LOG("extras: loading %s track %d (game heap %lu MB)", (char *)0x0055E060, I32(RACE, 0x10), (*(DWORD *)0x00578C68) >> 20);
        lstrcpynA(g_world_file, (char *)0x0055E060, MAX_PATH);
        return (char *)0x0055E060;
    }
    if (r) lstrcpynA(g_world_file, r, MAX_PATH);
    return r;
}


/* Front-end idle demo: don't start it in network menus / while in a session */
static void __fastcall h_IdleDemo(void *self, void *edx)
{
    BYTE *fe = *(BYTE **)0x005544A8, *na = *(BYTE **)0x005544B0;
    int m = fe ? *(int *)(fe + 0x19c) : -1;
    if ((m >= 0x14 && m <= 0x17) || (m >= 0x1f && m <= 0x22) || (na && (*(int *)(na + 0x5c) == 1 || *(int *)(na + 0x5c) == 2)) || g_lobby_goto || g_saved_role >= 0)
        return;
    g_extras = 0;
    ((void (__fastcall *)(void *, void *))0x00406CE0)(self, edx);
}


/* watchdog: if rendering stalls, log where the main thread is (test profiles only) */
static DWORD g_main_tid;
static DWORD WINAPI watchdog(LPVOID unused)
{
    (void)unused; LONG last = -1; int still = 0, reported = 0;
    HANDLE th = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, g_main_tid);
    for (;;) {
        Sleep(1000);
        if (cfg_maxrun > 0 && GetTickCount() - g_launch_t > (DWORD)cfg_maxrun * 1000) { LOG("harness: MaxRunSeconds=%d reached - game exits", cfg_maxrun); TerminateProcess(GetCurrentProcess(), 0); }
        LONG f = g_frames;
        if (f == last && f > 0) still++; else { still = 0; reported = 0; }
        last = f;
        if (still >= 5 && reported < 3 && th) {
            reported++;
            SuspendThread(th);
            CONTEXT c; c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
            if (GetThreadContext(th, &c)) {
                char st[600] = ""; int o = 0; DWORD *sp = (DWORD *)c.Esp;
                for (int i = 0; i < 400 && o < 560; i++) {
                    if (IsBadReadPtr(sp + i, 4)) break;
                    if (sp[i] >= 0x401000 && sp[i] < 0x52f000) o += wsprintfA(st + o, " %06lx", sp[i]);
                }
                LOG("watchdog: main thread stalled at eip=%08lx ecx=%08lx; stack:%s", c.Eip, c.Ecx, st);
            }
            ResumeThread(th);
        }
    }
    return 0;
}

/* ---- the game's network receive queue (transport + 0x9c) is shared by the DirectPlay thread (writer, 0x4f3f20)
   and the main thread (reader, 0x4f40d0), but its "lock" is a plain flag (while (*q == 1); *q = 1;) that both
   threads can take at once. Online, with ~30 messages a second, that eventually corrupts the queue and crashes
   (seen at 0x4f4122). Wrap every use in a real lock. ---- */
static CRITICAL_SECTION g_rxcs;
static int __fastcall h_RxRead(int *q, void *edx, int *out)
{ EnterCriticalSection(&g_rxcs); int r = ((int (__fastcall *)(int *, void *, int *))0x004F40D0)(q, edx, out); LeaveCriticalSection(&g_rxcs); return r; }
static int __fastcall h_RxWrite(int *q, void *edx, int *msg)
{ EnterCriticalSection(&g_rxcs); int r = ((int (__fastcall *)(int *, void *, int *))0x004F3F20)(q, edx, msg); LeaveCriticalSection(&g_rxcs); return r; }
static void __fastcall h_RxFree(int *q)
{ EnterCriticalSection(&g_rxcs); ((void (__fastcall *)(int *))0x004F3EB0)(q); LeaveCriticalSection(&g_rxcs); }
static int call_to(DWORD at, DWORD target) { return *(BYTE *)at == 0xE8 && at + 5 + *(int *)(at + 1) == target; }

/* ---- texture lookup guard (the long-standing crash at 0x4e2371) ----
   a 2D image whose texture was freed with the race still asks for it: the lookup table at 0x5ade1c then yields
   garbage and the game indexes its 800-entry texture array with it. Clamp anything out of range to texture 0. */
__attribute__((naked, used)) static void stub_texlookup(void)
{
    __asm__ volatile (
        "movl 0x5ade1c(,%ecx,4), %eax\n"
        "cmpl $800, %eax\n"
        "jb 1f\n"
        "lock incl _g_texguard_hits\n"
        "xorl %eax, %eax\n"
        "1:\n"
        "movl -0xc(%ebp), %ecx\n"
        "pushl $0x004E235D\n"
        "ret\n");
}

/* ---- online results list: bots have no network slot, so their name pointer is NULL and setting the
   text crashed at the finish (0x4c4f44). Show "BOT" instead. Replaces call 0x4b3980 at 0x4308fc. ---- */
static const WORD g_botname[] = { 'B', 'O', 'T', 0 };
static void __fastcall h_ResultName(void *txt, void *edx, const WORD *name, int a, int b)
{
    ((void (__fastcall *)(void *, void *, const WORD *, int, int))0x004B3980)(txt, edx, name ? name : g_botname, a, b);
}

/* ---- online results panel (0x4307a0, thiscall on the HUD): it uses one name text and one time text per racer
   (HUD+0x7c[i], HUD+0x9c[i]), but online the game only created them for the human players. With bots the
   other entries are not real objects and drawing them crashed at the finish (0x4b3d76). Only draw it when
   every row it will touch is a real object. ---- */
static int looks_like_object(void *p)
{
    if (!p || IsBadReadPtr(p, 4)) return 0;
    DWORD vt = *(DWORD *)p;
    return vt >= 0x0052F000 && vt < 0x00553000;   /* vtables live in the EXE's read-only data */
}
static void __fastcall h_ResultsPanel(BYTE *hud)
{
    int n = I32(RACE, 0x18); if (n > 8) n = 8;
    for (int i = 0; i < n; i++)
        if (!looks_like_object(*(void **)(hud + 0x7c + i * 4)) || !looks_like_object(*(void **)(hud + 0x9c + i * 4))) {
            static int said; if (!said++) LOG("results panel skipped: row %d of %d has no text objects (bots online)", i, n);
            return;
        }
    ((void (__fastcall *)(BYTE *))0x004307A0)(hud);
}

/* ------------------------------------------------------------- startup */

/* ---- loose-file overrides: <game>\mods\<archive path> replaces the file inside GAMEDATA.GTC ---- */
static int extras_track(void);
static int mod_override_path(const char *name, char *out, int cap)
{
    if (!name || !name[0] || strlen(name) + 8 >= (size_t)cap) return 0;
    if (name[1] == ':' || name[0] == '\\') return 0;            /* absolute paths: leave alone */
    wsprintfA(out, "mods\\%s", name);
    if (g_extras) {   /* one shared EXTRAS sky record; its files come from a per-track folder: ...\ExtrasSky\ -> ...\ExtrasSky<n>\ */
        char up[300]; lstrcpynA(up, out, sizeof up); CharUpperA(up);
        char *p = strstr(up, "\\EXTRASSKY\\");
        if (p) { int k = (int)(p - up) + 10; char tail[300]; lstrcpynA(tail, out + k, sizeof tail); wsprintfA(out + k, "%d%s", extras_track(), tail); }
    }
    DWORD a = GetFileAttributesA(out);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
static char g_ovr_seen[64][128]; static int g_ovr_n;
static void ovr_note(const char *p)
{
    for (int i = 0; i < g_ovr_n; i++) if (!lstrcmpiA(g_ovr_seen[i], p)) return;
    if (g_ovr_n >= 64) return;                                  /* enough to see that mods\ is in use */
    lstrcpynA(g_ovr_seen[g_ovr_n++], p, 128);
    LOG("mods: using %s", p);
}
typedef int (__fastcall *CatLookup_t)(void *cat, void *edx, const char *name, int *found, void *file);
typedef int (__fastcall *LooseOpen_t)(void *file, void *edx, const char *name);
static int __fastcall h_CatLookup(void *cat, void *edx, const char *name, int *found, void *file)
{
    char p[300];
    note_world(name);
    if (mod_override_path(name, p, sizeof p)) return 0;       /* 0 -> caller opens it as a loose file */
    return ((CatLookup_t)0x004A2A30)(cat, edx, name, found, file);
}
typedef int (__fastcall *CatExists_t)(void *cat, void *edx, const char *name);
static int __fastcall h_CatExists(void *cat, void *edx, const char *name)
{
    char p[300];
    if (mod_override_path(name, p, sizeof p)) return 1;        /* new files that only exist in mods\ */
    return ((CatExists_t)0x004A2C60)(cat, edx, name);
}
static int __fastcall h_LooseOpen(void *file, void *edx, const char *name)
{
    char p[300];
    if (mod_override_path(name, p, sizeof p)) {
        HANDLE h = CreateFileA(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) { *(HANDLE *)file = h; ovr_note(p); return 1; }
    }
    return ((LooseOpen_t)0x004A4570)(file, edx, name);
}

static void install(void)
{
    /* Is this the EXE we know? */
    if (IsBadReadPtr((void *)(A_MAINMENU_2P_PUSH - 1), 16) || IsBadReadPtr((void *)A_TRANSPORT, 4) ||
        !bytes_are(A_MAINMENU_2P_PUSH - 1, "6a138bcde801ceffff") || *(DWORD *)A_TRANSPORT != 0) {
        /* transport vtable is assigned by a static initialiser that runs after us,
           so it must still be 0 here */
        LOG("Unrecognised LEGO Racers 2 executable - mod features disabled (only DirectInput passthrough).");
        return;
    }
    g_active = 1;

    pick_monitor();
    InitializeCriticalSection(&g_rxcs);
    if (call_to(0x004A2216, 0x004A2A30) && call_to(0x004A2222, 0x004A4570)) {   /* mods folder overrides */
        patch_call(0x004A2216, (void *)h_CatLookup); patch_call(0x004A2222, (void *)h_LooseOpen);
        if (call_to(0x004A230C, 0x004A2C60)) patch_call(0x004A230C, (void *)h_CatExists);
        CreateDirectoryA("mods", NULL);
    }
    if (call_to(0x004308FC, 0x004B3980)) patch_call(0x004308FC, (void *)h_ResultName);   /* bots in the online results list */
    if (call_to(0x0042F92A, 0x004307A0)) patch_call(0x0042F92A, (void *)h_ResultsPanel);
    if (call_to(0x004306C7, 0x004307A0)) patch_call(0x004306C7, (void *)h_ResultsPanel);
    if (bytes_are(0x004E2353, "8b048d1cde5a008b4df4")) {   /* texture lookup guard */
        BYTE j[10] = { 0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90, 0x90 }; DWORD rel = (DWORD)stub_texlookup - (0x004E2353 + 5); memcpy(j + 1, &rel, 4);
        write_mem((void *)0x004E2353, j, 10); LOG("texture lookup guard installed");
    }
    if (call_to(0x004B2422, 0x004F40D0) && call_to(0x004B243F, 0x004F40D0) && call_to(0x004F3052, 0x004F3F20) && call_to(0x004B172B, 0x004F3EB0)) {
        patch_call(0x004B2422, (void *)h_RxRead); patch_call(0x004B243F, (void *)h_RxRead);
        patch_call(0x004F3052, (void *)h_RxWrite); patch_call(0x004B172B, (void *)h_RxFree);
        LOG("net: receive queue now properly locked");
    }
    patch_iat(0x0052F164, (void *)h_GetCommandLineA, (void **)&o_GetCommandLineA);
    patch_iat(0x0052F204, (void *)h_CreateWindowExA, (void **)&o_CreateWindowExA);
    if (*(BYTE *)0x00409CEB == 0xE8 && 0x00409CEB + 5 + *(int *)0x00409CEC == 0x004487B0) patch_call(0x00409CEB, (void *)h_CreateRacer);   /* heroes */
    if (cfg_extras_mixed && *(BYTE *)0x00428C86 == 0xE8 && 0x00428C86 + 5 + *(int *)0x00428C87 == 0x00428E40) { patch_call(0x00428C86, (void *)h_PickOpponents); LOG("extras: mixed opponents on"); }
    if (*(BYTE *)0x0040971B == 0xE8 && 0x0040971B + 5 + *(int *)0x0040971C == 0x004487B0) patch_call(0x0040971B, (void *)h_CreateRacer);   /* heroes (adventure mode) */
    if (bytes_are(0x004087BC, "8bcfe8")) patch_call(0x004087BE, (void *)h_LoadWorld);           /* hero cars + minifigs */
    if (bytes_are(0x00442DCE, "8bcee8")) patch_call(0x00442DD0, (void *)h_CarForce);            /* car speed */
    if (bytes_are(0x0042C670, "8b81ec000000") && bytes_are(0x0042C6D0, "558b6c2408") && bytes_are(0x0042C810, "538b5c2408") && bytes_are(0x0042CA10, "8b81f0000000")
        && bytes_are(0x0041FADE, "8bcd52e8")) {   /* character selector with heroes */
        jmp_to(0x0042C670, (void *)h_FigAdd); jmp_to(0x0042C6D0, (void *)h_FigNav);
        jmp_to(0x0042C810, (void *)h_FigShow); jmp_to(0x0042CA10, (void *)h_FigGet);
        patch_call(0x0041FAE1, (void *)h_FigSelect);
    }
    if (bytes_are(0x0041FCBB, "8bcde8")) patch_call(0x0041FCBD, (void *)h_SelAddSaved);         /* car selector */
    if (bytes_are(0x0041FD19, "8bcd52e8")) patch_call(0x0041FD1C, (void *)h_SelAddSpecial);
    if (bytes_are(0x0041FD63, "8bcde8")) patch_call(0x0041FD65, (void *)h_SelPick);
    { DWORD dv[5] = { 0x004B2A68, 0x004B2B14, 0x004B2C66, 0x004B2C8E, 0x004B2CF2 };
      for (int k = 0; k < 5; k++) if (*(BYTE *)dv[k] == 0xE8 && dv[k] + 5 + *(int *)(dv[k] + 1) == 0x0051A870) patch_call(dv[k], (void *)safe_alldiv); }
    patch_iat(0x0052F200, (void *)h_AdjustWindowRectEx, (void **)&o_AdjustWindowRectEx);
    patch_iat(0x0052F1F4, (void *)h_MoveWindow, (void **)&o_MoveWindow);
    apply_fov();
    apply_speed_fov();
    if (*(BYTE *)0x004BD9B3 == 0xE8 && 0x004BD9B3 + 5 + *(int *)0x004BD9B4 == 0x004C6980) { patch_call(0x004BD9B3, (void *)h_ShadowVolume); LOG("shadows: sun direction hook on"); }
    if (bytes_are(0x00499500, MOVIE_PROLOGUE)) {
        if (cfg_movies) {
            unsigned char j[5] = { 0xE9 }; DWORD rel = (DWORD)h_PlayMovie - (0x00499500 + 5);
            memcpy(j + 1, &rel, 4); write_mem((void *)0x00499500, j, 5);
            LOG("movies: using Windows player (Space/Enter/Esc to skip)");
        } else {
            static const unsigned char ret1[6] = { 0xB8, 0x01, 0x00, 0x00, 0x00, 0xC3 };
            write_mem((void *)0x00499500, ret1, 6); LOG("movies: disabled in ini");
        }
    } else LOG("movies: player code not recognised, left alone");
    patch_iat(IAT_D3DCREATE8, (void *)h_Direct3DCreate8, (void **)&o_Direct3DCreate8);
    patch_iat(IAT_EXITPROCESS, (void *)h_ExitProcess, (void **)&o_ExitProcess);
    patch_iat(IAT_MESSAGEBOXA, (void *)h_MessageBoxA, (void **)&o_MessageBoxA);
    patch_iat(0x0052F008, (void *)h_RegCreateKeyExA, (void **)&o_RegCreateKeyExA);
    patch_iat(0x0052F000, (void *)h_RegQueryValueExA, (void **)&o_RegQueryValueExA);
    patch_iat(0x0052F004, (void *)h_RegSetValueExA, (void **)&o_RegSetValueExA);
    patch_iat(0x0052F00C, (void *)h_RegCloseKey, (void **)&o_RegCloseKey);
    if (cfg_portable_saves)
        patch_iat(0x0052F1A0, (void *)h_SHGetFolderPathA, (void **)&o_SHGetFolderPathA);
    if (cfg_multi)
        patch_iat(0x0052F128, (void *)h_CreateMutexA, (void **)&o_CreateMutexA);

    if (cfg_network) {
        unsigned char three = 0x03;
        write_mem((void *)A_MAINMENU_2P_PUSH, &three, 1);      /* 2 Player -> menu 3 */
        patch_call(A_MAINMENU_2P_CALL, (void *)h_GotoMenu_2P);
        if (bytes_are(0x00406B97, "e844010000")) patch_call(0x00406B97, (void *)h_IdleDemo);
        /* network race: the local racer always gets view/HUD/controls slot 0, the remote one slot 1 */
        /* (racer slots keep the game's own numbering: the network input sync relies on it) */
        if (*(BYTE *)0x0043307C == 0xE8) patch_call(0x0043307C, (void *)h_HudAttach);
        if (*(BYTE *)0x00428980 == 0xE8) patch_call(0x00428980, (void *)h_BindControls);
        if (*(BYTE *)0x0040B6A6 == 0xE8) patch_call(0x0040B6A6, (void *)h_FrameUpdate);
        if (*(BYTE *)0x00428180 == 0xE8) patch_call(0x00428180, (void *)h_NetQuitChoice);
        if (*(BYTE *)0x004A3B49 == 0xE8) patch_call(0x004A3B49, (void *)h_TickDue);
        if (*(BYTE *)0x004A3BFF == 0xE8) patch_call(0x004A3BFF, (void *)h_TickDue);
        if (*(BYTE *)0x00449014 == 0xE8) patch_call(0x00449014, (void *)h_FetchInput);
        if (*(BYTE *)0x004490A3 == 0xE8) patch_call(0x004490A3, (void *)h_FetchInput);
        { DWORD cv[3] = { 0x004093A2, 0x004093C4, 0x004093EE }, vr[3] = { 0x004094C5, 0x004094E2, 0x0040950C };
          for (int k = 0; k < 3; k++) { if (*(BYTE *)cv[k] == 0xE8) patch_call(cv[k], (void *)h_CreateView); if (*(BYTE *)vr[k] == 0xE8) patch_call(vr[k], (void *)h_SetViewRect); } }
        /* per-frame update: in a network session run the network update AND the normal
           race/pause update (the shipped EXE returns after the network update) */
        if (bytes_are(0x0040B6BD, "5ec20400")) { static const unsigned char j[4] = { 0xEB, 0x02, 0x90, 0x90 }; write_mem((void *)0x0040B6BD, j, 4); }
        char nm[12] = {0};
        lstrcpynA(nm, cfg_name[0] ? cfg_name : "Racer", 12);
        write_mem((void *)A_TESTNAME, nm, 12);
    }
    if (*(BYTE *)0x004A3B7B == 0xE8) patch_call(0x004A3B7B, (void *)h_TickSet);   /* reset key (offline too), drift check, race flow */
    install_mob_sync();
    if (bytes_are(0x0040B4F1, "3bce750a")) { static const unsigned char j = 0xEB; write_mem((void *)0x0040B4F3, &j, 1); LOG("pause: allowed in network races (Esc)"); }
    if (cfg_harness[0]) g_state_dump = state_dump;
    {   DWORD act[4] = { 0x0041CFBD, 0x0041D06A, 0x00422BED, 0x00422CB9 }; int ok = 1;     /* EXTRAS world */
        for (int k = 0; k < 4; k++) ok &= call_to(act[k], 0x00420D30);
        if (ok && call_to(0x0041F555, 0x004B3B10) && call_to(0x0041F6D3, 0x004B3B10) && call_to(0x0041D162, 0x0041DEC0) && call_to(0x00408801, 0x00408910)) {
            for (int k = 0; k < 4; k++) patch_call(act[k], (void *)h_FrontendInput);
            patch_call(0x0041F555, (void *)h_WorldLine); patch_call(0x0041F6D3, (void *)h_TrackLine);
            patch_call(0x0041D162, (void *)h_Build);     patch_call(0x00408801, (void *)h_WorldFile);
            if (call_to(0x004A2FBC, 0x004A3040)) patch_call(0x004A2FBC, (void *)h_LinkParent);
            if (call_to(0x0040A341, 0x00519F9F)) patch_call(0x0040A341, (void *)h_MusicName);
            if (call_to(0x00434A9E, 0x00519F9F)) patch_call(0x00434A9E, (void *)h_MapName);
            if (call_to(0x004374B6, 0x00519F9F)) patch_call(0x004374B6, (void *)h_LoadBgName);
            if (call_to(0x00437528, 0x00519F9F)) patch_call(0x00437528, (void *)h_LoadBarName);
            if (bytes_are(0x004B9631, "68983a0000") && bytes_are(0x004B963A, "6800403544") && bytes_are(0x004B9640, "6a20")) {
                /* collision broadphase: stock grid is 32x32 cells over +-725 units with 15000 nodes - anything outside has no
                   ground collision. Big custom maps need more: 64x64 cells over +-2048, 60000 nodes */
                DWORD pool = 400000, half = 0x45000000; BYTE cells = 0x40;
                write_mem((void *)0x004B9632, &pool, 4); write_mem((void *)0x004B963B, &half, 4); write_mem((void *)0x004B9641, &cells, 1);
            }
            /* game heap: the engine allocates ONE fixed block at start (25 MB, 28 MB in the other platform class) and every
               model/vertex buffer comes out of it - big custom maps ran it dry (NULL vertex buffer -> crash at 4e99df).
               192 MB; the allocator retries smaller if that much isn't free. Needs the exe to be Large Address Aware. */
            if (bytes_are(0x0049A7E0, "b800009001c3")) { DWORD h = 0x0C000000; write_mem((void *)0x0049A7E1, &h, 4); }
            if (bytes_are(0x0049A6F0, "b80000c001c3")) { DWORD h = 0x0C000000; write_mem((void *)0x0049A6F1, &h, 4); }
            if (bytes_are(0x005367FC, "00008842")) { DWORD f = 0x43480000; write_mem((void *)0x005367FC, &f, 4); }   /* terrain LOD distance base 68 -> 200: distant props no longer look sunk */
            if (bytes_are(0x0049A7C0, "b8dc050000c3")) { DWORD n = 4000; write_mem((void *)0x0049A7C1, &n, 4); }   /* world object limit 1500 -> 4000 */
        } else LOG("extras: menu hooks not installed (unexpected code)");
    }
    LOG("installed: network=%d port=%d join=%s p2keys=%d multi=%d saves=%s",
        cfg_network, cfg_port, cfg_joinip[0] ? "(set)" : "(host)", cfg_p2remap, cfg_multi,
        cfg_portable_saves ? "UserData" : "Documents");
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r)
{
    (void)r;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        GetModuleFileNameA(NULL, g_dir, MAX_PATH);
        char *s = strrchr(g_dir, '\\'); if (s) s[1] = 0;

        char sys[MAX_PATH + 16];
        UINT sl = GetSystemDirectoryA(sys, MAX_PATH);  /* SysWOW64 for a 32-bit process; full path, so nothing else can be picked up */
        if (sl && sl < MAX_PATH) { lstrcatA(sys, "\\dinput8.dll"); g_real_dinput = LoadLibraryA(sys); }
        if (g_real_dinput)
            o_DirectInput8Create = (DirectInput8Create_t)GetProcAddress(g_real_dinput, "DirectInput8Create");
        if (lstrlenA(g_dir) > 160) {   /* the game itself works with 260-character paths and its own files are up to 90 deep */
            MessageBoxA(NULL, "The game folder's path is too long for the mod - move the game to a shorter one, e.g. C:\\Games\\LR2.", "LR2 Reloaded", MB_OK | MB_ICONWARNING);
            return TRUE;               /* plain DirectInput passthrough */
        }
        snprintf(g_log, sizeof g_log, "%slr2online.log", g_dir);
        snprintf(g_userdata, sizeof g_userdata, "%sUserData", g_dir);
        load_config();
        {   /* one session per log: the previous run is kept as <name>.prev.log, older ones are dropped */
            char prev[MAX_PATH]; lstrcpyA(prev, g_log);
            char *dot = strrchr(prev, '.'); if (dot) *dot = 0;
            lstrcatA(prev, ".prev.log");
            MoveFileExA(g_log, prev, MOVEFILE_REPLACE_EXISTING);
        }

        AddVectoredExceptionHandler(1, veh);
        LOG("---- LR2 Reloaded " LR2_VERSION " starting (pid %lu), real dinput8: %s", GetCurrentProcessId(), g_real_dinput ? "ok" : "MISSING");
        g_main_tid = GetCurrentThreadId(); g_launch_t = GetTickCount();
        if (cfg_harness[0]) CreateThread(NULL, 0, watchdog, NULL, 0, NULL);
        if (cfg_harness[0]) {
            wsprintfA(g_log, "%slr2online-%s.log", g_dir, cfg_harness);
            lstrcpyA(g_hdir, g_dir); lstrcatA(g_hdir, "..\\_work\\runner\\");
            wsprintfA(g_hcmd, "%sgame-%s.txt", g_hdir, cfg_harness);
            LOG("harness: active, commands from %s", g_hcmd);
        }
        install();
    } else if (reason == DLL_PROCESS_DETACH) {
        if (g_log[0]) LOG("process exiting");
    }
    return TRUE;
}
