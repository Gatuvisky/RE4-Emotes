// RE4 EMOTES - Fase 7 (MENU + ROLETA dentro do jogo): troca de animacao feita PELO PROPRIO JOGO.
// Destinado SOMENTE ao RE4 UHD bio4.exe x86 versao 1.0.6 do usuario
// (PE timestamp 53510F46, SHA256 9D88AAD7...EAF04, base 0x00400000).
//
// Diferenca da Fase 2: a DLL nao reescreve campos do MOTION_INFO. Ela instala um
// pequeno desvio (detour) na funcao de atualizacao de animacao do jogo
// (VA 0x00662920) e, DENTRO da thread do jogo, quando o jogador esta no Idle,
// chama a funcao SetMotion original do jogo (VA 0x00660F30) com o FCV do emote.
// Assim o jogo zera acumuladores, flags e mistura (blend) do jeito dele.
// As duas funcoes foram localizadas por analise estatica do bio4.exe enviado;
// a DLL confere os bytes das duas antes de instalar e, se nao baterem, fica inerte.
//
// Biblioteca = todos os .fcv de RE4Emotes. Slots 1..9 (RE4Emotes\slots.ini) dizem qual FCV cada tecla toca.
// Teclas: 1..9 = slot N, F8 ou 0 = voltar ao Idle,
// F9 = recarregar a pasta (so arquivos novos). Config em RE4Emotes\emotes.ini:
//   teclas=numpad|linha     estado=idle|qualquer   (padrao: numpad / idle). Sem Ctrl.
// Fase 5: tambem desvia SetMotion (so OBSERVA: registra as animacoes que o proprio jogo poe no Leon).
// XInput proxy mantido da Fase 1.3 (exportacoes em src/xinput1_3.def).

#include <windows.h>
#include <shellapi.h>
#include <Xinput.h>
#include <intrin.h>
#include <d3d9.h>
#include <cmath>
#include <mmsystem.h>
#include <mmreg.h>
#include <xaudio2.h>
#include <wincodec.h>
#include <wrl/client.h>
#define IMGUI_DEFINE_MATH_OPERATORS
#include "imgui.h"
#include "backends/imgui_impl_dx9.h"
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <cwchar>
#include <cstring>
#include <vector>
#include <string>
#include <algorithm>
#include <limits>
#include <new>

namespace {
INIT_ONCE g_xinputOnce = INIT_ONCE_STATIC_INIT;
INIT_ONCE g_logOnce = INIT_ONCE_STATIC_INIT;
HMODULE g_realXInput = nullptr;
HMODULE g_self = nullptr;
wchar_t g_logPath[MAX_PATH] = {};
constexpr DWORD kExeStamp = 0x53510F46;
constexpr uintptr_t kExePreferredBase = 0x00400000;
constexpr uintptr_t kVaPlayerGlobal = 0x00C537D4;   // ponteiro do jogador (Leon)
constexpr uintptr_t kVaSetMotion    = 0x00660F30;   // cdecl, 8 argumentos
constexpr uintptr_t kVaMotionUpdate = 0x00662920;   // cdecl, (modelo, int), uma vez por quadro por modelo
constexpr uintptr_t kMotionOffset = 0x1D8;          // MOTION_INFO dentro do jogador
constexpr uint16_t kIdleFrames = 90;
constexpr uint8_t kIdleTracks = 26;
constexpr uint32_t kIdleHeader = 0x011A005A;        // 90 quadros, 26 trilhas, flag 1
constexpr int kBlendFrames = 6;                     // igual ao valor nativo visto na captura
constexpr unsigned kFirstUnpackedFrame = 1024; // Packed frame has 10 integer bits.
constexpr int kModeFloatFrame = 0x8000; // Sample the native float frame accumulator.
constexpr int kModeLoop = 5;                        // igual ao Idle nativo ao iniciar (vira 4)
constexpr DWORD kCooldownMs = 300;
const BYTE kSigSetMotion[] = {0x55,0x8B,0xEC,0x83,0xEC,0x5C,0xA1,0xA0,0x25,0xC3,0x00,0x33,0xC5};
const BYTE kSigMotionUpdate[] = {0x55,0x8B,0xEC,0x81,0xEC,0x38,0x01,0x00,0x00,0xA1,0xA0,0x25,0xC3,0x00,0x33,0xC5};

uint16_t U16(const BYTE* p, size_t at) { uint16_t v{}; memcpy(&v,p+at,2); return v; }
uint32_t U32(const BYTE* p, size_t at) { uint32_t v{}; memcpy(&v,p+at,4); return v; }
void S32(BYTE* p, size_t at, uint32_t v) { memcpy(p+at,&v,4); }

BOOL CALLBACK ConfigureLog(PINIT_ONCE, PVOID, PVOID*) {
    wchar_t local[MAX_PATH] = {};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    if(n && n < MAX_PATH) {
        wchar_t dir[MAX_PATH] = {};
        if(swprintf_s(dir, MAX_PATH, L"%ls\\RE4Emotes", local) > 0 &&
           (CreateDirectoryW(dir, nullptr) || GetLastError()==ERROR_ALREADY_EXISTS)) {
            swprintf_s(g_logPath,MAX_PATH,L"%ls\\re4-emotes-probe.log",dir);
        }
    }
    if(!g_logPath[0]) {
        wchar_t temp[MAX_PATH] = {};
        const DWORD m = GetTempPathW(MAX_PATH,temp);
        if(m && m < MAX_PATH) swprintf_s(g_logPath,MAX_PATH,L"%lsre4-emotes-probe.log",temp);
    }
    return TRUE;
}
void Log(const char* fmt, ...) {
    InitOnceExecuteOnce(&g_logOnce,ConfigureLog,nullptr,nullptr);
    char content[680] = {};
    va_list ap; va_start(ap,fmt);
    vsnprintf_s(content,sizeof(content),_TRUNCATE,fmt,ap);
    va_end(ap);
    SYSTEMTIME st{}; GetLocalTime(&st);
    char line[900] = {};
    sprintf_s(line,"[%02u:%02u:%02u.%03u PID=%lu] %s\r\n",
        st.wHour,st.wMinute,st.wSecond,st.wMilliseconds,GetCurrentProcessId(),content);
    OutputDebugStringA(line);
    if(!g_logPath[0]) return;
    HANDLE h = CreateFileW(g_logPath,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,
                            nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(h!=INVALID_HANDLE_VALUE) {
        DWORD written{};
        WriteFile(h,line,static_cast<DWORD>(strlen(line)),&written,nullptr);
        CloseHandle(h);
    }
}
bool ReadMemory(uintptr_t address,void* dst,size_t length) {
    SIZE_T read{};
    return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<LPCVOID>(address),dst,length,&read) && read==length;
}
bool WriteMemory(uintptr_t address,const void* src,size_t length) {
    SIZE_T written{};
    return WriteProcessMemory(GetCurrentProcess(),reinterpret_cast<LPVOID>(address),src,length,&written) && written==length;
}
bool IsBio4() {
    wchar_t full[MAX_PATH] = {};
    if(!GetModuleFileNameW(nullptr,full,MAX_PATH)) return false;
    const wchar_t* filename=wcsrchr(full,L'\\');
    return _wcsicmp(filename?filename+1:full,L"bio4.exe")==0;
}
uint32_t Timestamp(HMODULE exe) {
    if(!exe) return 0;
    const auto* p = reinterpret_cast<const BYTE*>(exe);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(p);
    if(dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew<0 || dos->e_lfanew>4096) return 0;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(p+dos->e_lfanew);
    return nt->Signature==IMAGE_NT_SIGNATURE?nt->FileHeader.TimeDateStamp:0;
}
bool Focused() {
    DWORD foregroundPID{};
    HWND wnd = GetForegroundWindow();
    if(wnd) GetWindowThreadProcessId(wnd,&foregroundPID);
    return foregroundPID == GetCurrentProcessId();
}
bool Pressed(int vk) { return (GetAsyncKeyState(vk)&0x8000)!=0; }

struct Emote {
    std::wstring name;
    BYTE* bytes=nullptr;  // nunca liberado: o jogo pode guardar o ponteiro
    uint32_t base=0;
    uint16_t frames=0;
    uint8_t tracks=0;
    volatile LONG ready=0;   // publicado por ultimo; a thread do jogo so le entradas com ready=1
    volatile LONG mobile=0;
    volatile LONG repeat=1;
    bool bad=false;          // falhou ao carregar
    std::string utf8;        // nome para a interface
};
constexpr int kMaxLib = 512;   // biblioteca (todos os .fcv da pasta)
constexpr int kSlots = 9;      // teclas 1..9

constexpr size_t kMaxFcvBytes = 16u << 20;
constexpr unsigned kMaxLastFrame = 9999;
constexpr unsigned kMaxTracks = 120;
// FCVs remain resident because the engine may retain their addresses.
// Keep the old theoretical process-wide ceiling (512 slots of 1 MiB).
constexpr size_t kResidentBudget = 512u << 20;
size_t residentFcvBytes = 0; // accessed only while holding g_libLock

bool ReadFileBytes(const wchar_t* path,std::vector<BYTE>& data) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if(h == INVALID_HANDLE_VALUE) {
        Log("[FCV] %ls CreateFileW failed error=%lu",path,GetLastError());
        return false;
    }
    struct FileGuard { HANDLE file; ~FileGuard(){ CloseHandle(file); } } guard{h};
    LARGE_INTEGER length{};
    if(!GetFileSizeEx(h,&length)) {
        Log("[FCV] %ls GetFileSizeEx failed error=%lu",path,GetLastError());
        return false;
    }
    Log("[FCV] %ls file_bytes=%lld",path,length.QuadPart);
    if(length.QuadPart < 32 || length.QuadPart > static_cast<long long>(kMaxFcvBytes)) {
        Log("[FCV] %ls rejected file_bytes=%lld allowed=32..%zu",path,length.QuadPart,kMaxFcvBytes);
        return false;
    }
    try { data.resize(static_cast<size_t>(length.QuadPart)); }
    catch(const std::bad_alloc&) {
        Log("[FCV] %ls read buffer allocation failed bytes=%lld",path,length.QuadPart);
        return false;
    }
    DWORD got=0;
    if(!ReadFile(h,data.data(),static_cast<DWORD>(data.size()),&got,nullptr)) {
        Log("[FCV] %ls ReadFile failed error=%lu bytes_read=%lu",path,GetLastError(),got);
        return false;
    }
    if(got != data.size()) {
        Log("[FCV] %ls short read got=%lu expected=%zu",path,got,data.size());
        return false;
    }
    return true;
}

bool EmoteDir(std::wstring& dir) {
    wchar_t dllFile[MAX_PATH] = {};
    if(!GetModuleFileNameW(g_self,dllFile,MAX_PATH)) return false;
    wchar_t* slash=wcsrchr(dllFile,L'\\');
    if(!slash) return false;
    *(slash+1)=0;
    dir=std::wstring(dllFile)+L"RE4Emotes\\";
    return true;
}

// Valida um FCV qualquer (qualquer numero de trilhas) e o copia para memoria nossa,
// ja com os ponteiros das trilhas somados a base. O jogo reconhece ponteiros ja absolutos.
bool LoadFcv(const std::wstring& path,Emote& e) {
    std::vector<BYTE> bytes;
    if(!ReadFileBytes(path.c_str(),bytes)) return false;
    const size_t n=bytes.size();
    const uint16_t end=U16(bytes.data(),0);
    const uint8_t cnt=bytes[2];
    if(end==0 || end>kMaxLastFrame || cnt==0 || cnt>kMaxTracks) {Log("[EMOTE] %ls rejeitado: cabecalho (ultimo=%u permitido=1..9999 trilhas=%u permitido=1..120)",e.name.c_str(),end,cnt); return false;}
    const size_t so=(3+3*static_cast<size_t>(cnt)+3)&~static_cast<size_t>(3);
    const size_t tab=so+4;
    const size_t dataStart=tab+4*static_cast<size_t>(cnt);
    if(dataStart+4>n) {Log("[EMOTE] %ls rejeitado: arquivo curto demais",e.name.c_str()); return false;}
    const uint32_t szLE=U32(bytes.data(),so);
    const uint32_t szBE=_byteswap_ulong(szLE);
    if(szLE!=n && szBE!=n) {Log("[EMOTE] %ls rejeitado: tamanho declarado (%u/%u) difere do arquivo (%u)",e.name.c_str(),szLE,szBE,static_cast<unsigned>(n)); return false;}
    for(size_t i=0;i<cnt;i++) {
        const uint32_t rel=U32(bytes.data(),tab+i*4);
        if(rel<dataStart || rel>=n) {Log("[EMOTE] %ls rejeitado: ponteiro invalido na trilha %u",e.name.c_str(),static_cast<unsigned>(i)); return false;}
    }
    // Validate the three axis blocks before accepting inputs outside the old envelope.
    if(end > 3000 || n > (1u << 20)) {
        constexpr unsigned widths[] = {12,8,6,0,10,6,4,0,9,5,3,0,0,0,0,8};
        for(unsigned i=0;i<cnt;++i) {
            const unsigned encoding=bytes[4+2*i] >> 4;
            const size_t stride=widths[encoding];
            size_t pos=U32(bytes.data(),tab+4*i);
            size_t limit=n;
            for(unsigned j=0;j<cnt;++j) {
                const size_t next=U32(bytes.data(),tab+4*j);
                if(next>pos && next<limit) limit=next;
            }
            if(!stride) { Log("[FCV] %ls unsupported encoding=%u track=%u",path.c_str(),encoding,i); return false; }
            for(unsigned axis=0;axis<3;++axis) {
                if(limit-pos<2) { Log("[FCV] %ls truncated axis header track=%u axis=%u",path.c_str(),i,axis); return false; }
                const size_t keys=U16(bytes.data(),pos);
                pos+=2;
                if(!keys || keys>(limit-pos)/(2+stride)) {
                    Log("[FCV] %ls invalid key block track=%u axis=%u keys=%zu remaining=%zu",path.c_str(),i,axis,keys,limit-pos);
                    return false;
                }
                unsigned prev=0;
                for(size_t k=0;k<keys;++k) {
                    const unsigned frame=U16(bytes.data(),pos+2*k);
                    if(frame<prev || frame>end) {
                        Log("[FCV] %ls invalid key time track=%u axis=%u key=%zu frame=%u",path.c_str(),i,axis,k,frame);
                        return false;
                    }
                    prev=frame;
                }
                pos+=keys*(2+stride);
            }
        }
    }
    if(n>kResidentBudget-residentFcvBytes) {
        Log("[FCV] %ls resident budget exceeded resident=%zu request=%zu max=%zu",path.c_str(),residentFcvBytes,n,kResidentBudget);
        return false;
    }
    void* ptr=VirtualAlloc(nullptr,n,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    if(!ptr) {Log("[FCV] %ls VirtualAlloc failed bytes=%zu error=%lu",path.c_str(),n,GetLastError()); return false;}
    const uintptr_t start=reinterpret_cast<uintptr_t>(ptr);
    if(start > std::numeric_limits<uint32_t>::max() - n) {Log("[FCV] %ls relocation overflow bytes=%zu base=%p",path.c_str(),n,ptr); VirtualFree(ptr,0,MEM_RELEASE);return false;}
    memcpy(ptr,bytes.data(),n);
    for(size_t i=0;i<cnt;i++) {
        const uint32_t rel=U32(bytes.data(),tab+i*4);
        S32(static_cast<BYTE*>(ptr),tab+i*4,static_cast<uint32_t>(start+rel));
    }
    residentFcvBytes+=n;
    Log("[FCV] %ls relocation OK allocation_bytes=%zu base=%p tracks=%u last_frame=%u resident_bytes=%zu",path.c_str(),n,ptr,cnt,end,residentFcvBytes);
    e.bytes=static_cast<BYTE*>(ptr);
    e.base=static_cast<uint32_t>(start);
    e.frames=end; e.tracks=cnt;
    return true;
}

// ---------------------------------------------------------------------------
// Motor: tudo daqui ate o fim do Tick roda na THREAD DO JOGO.
// ---------------------------------------------------------------------------
typedef int (__cdecl *SetMotionFn)(void* model,void* mi,const void* data,const void* remap,
                                   int blend,int mode,float frame,int flag);
typedef int  (__cdecl *MotionUpdateFn)(void* model,int a2);

SetMotionFn g_setMotion = nullptr;       // usado por NOS: trampolim (nao passa pelo nosso proprio desvio)
SetMotionFn g_origSetMotion = nullptr;   // usado pelo desvio do jogo
bool g_anyState = false;                 // emotes.ini: estado=qualquer
volatile LONG g_nativeCalls = 0;
MotionUpdateFn g_origMotionUpdate = nullptr;
Emote g_lib[kMaxLib];
int g_libCount = 0;            // so a thread worker altera
volatile LONG g_slot[kSlots] = {-1,-1,-1,-1,-1,-1,-1,-1,-1};   // slot -> indice na biblioteca (-1 = vazio)
CRITICAL_SECTION g_libLock;   // protege g_lib/g_libCount contra worker x interface
struct LibLockInit { LibLockInit() { InitializeCriticalSection(&g_libLock); } } g_libLockInit;

#include "media.inl"

constexpr LONG CMD_NONE=0, CMD_RESTORE=100;   // 1..9 = tocar emote N
enum Ev : int { EV_HOOK_FIRST=1, EV_PLAY_OK, EV_REJECT, EV_RESTORE_OK, EV_RESTORE_SKIP,
                EV_TOOK_OVER, EV_COOLDOWN, EV_EXC, EV_IDLE_SAVED, EV_NATIVE, EV_CTX, EV_OVERLAY_EXC, EV_ONCE_END, EV_FRAME_SAMPLE, EV_FRAME_BACK };

struct EvRec { volatile LONG seq; int code; uint32_t a,b,c,d; };
EvRec g_evt[128] = {};
volatile LONG g_evtHead = 0;
LONG g_evtTail = 0;

volatile LONG g_cmd = CMD_NONE;
volatile LONG g_disabled = 0;
volatile LONG g_hookCalls = 0;
volatile LONG g_excCode = 0;
DWORD g_gameThread = 0;
int g_active = -1;           // so a thread do jogo altera
bool g_activeRepeats=true; // Snapshot for this playback.
DWORD g_lastApply = 0;
struct IdleSaved { uint32_t player; uint32_t data; uint32_t remap; bool valid; };
inline uint32_t Rd32(uintptr_t a) { return *reinterpret_cast<volatile uint32_t*>(a); }
inline uint16_t Rd16(uintptr_t a) { return *reinterpret_cast<volatile uint16_t*>(a); }
inline uint8_t  Rd8 (uintptr_t a) { return *reinterpret_cast<volatile uint8_t*>(a); }
IdleSaved g_idle = {};
IdleSaved g_prev = {};
int g_prevMode = 5;      // animacao que o jogo tinha ANTES do primeiro emote (usada por "voltar")
DWORD g_lastNativePost = 0;
uint32_t g_lastNativeData = 0;
volatile LONG g_nativeSkipped = 0;

bool SafeHeader(uint32_t data,uint8_t& tracks,uint16_t& frames) {
    if(data < 0x10000) return false;
    __try { frames=Rd16(data); tracks=Rd8(data+2); }
    __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
    return tracks>0 && tracks<=120 && frames>0 && frames<=3000;
}

uintptr_t Addr(uintptr_t va) { return reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + (va - kExePreferredBase); }

void Post(int code,uint32_t a=0,uint32_t b=0,uint32_t c=0,uint32_t d=0) {
    const LONG i = InterlockedIncrement(&g_evtHead) - 1;
    EvRec& e = g_evt[i & 127];
    e.code=code; e.a=a; e.b=b; e.c=c; e.d=d;
    MemoryBarrier();
    e.seq = i + 1;
}


volatile LONG g_travel=0;
bool TravelKey(int vk) { return vk=='W' || vk=='A' || vk=='S' || vk=='D'; }
#include "inputhooks.inl"
bool travelKeys[256]={};
bool PollTravelCancel(bool arm) {
    bool cancel=false;
    for(int vk=VK_BACK;vk<255;++vk) {
        if(TravelKey(vk)) continue;
        const bool down=Pressed(vk);
        cancel |= down && !travelKeys[vk];
        travelKeys[vk]=down;
    }
    return !arm && cancel;
}
// RE4 UHD 1.0.6: horizontal camera orbit and mouse orbit accumulator.
constexpr int kTravelMin=50, kTravelMax=300;
volatile LONG g_travelPercent=100;
volatile LONG g_followOrbit=1;
bool haveTravelHeading=false;
float lastTravelHeading=0;
float ExtraTurn(float orbit,float dt,float alreadyTurned) {
    float wanted=orbit*(1.f-std::pow(.82f,dt));
    if(wanted*alreadyTurned>0.f)
        return std::copysign((std::max)(0.f,std::fabs(wanted)-std::fabs(alreadyTurned)),wanted);
    return wanted;
}
// Only compensate the part of this WASD step missing from the native follow anchor.
void FollowTravelStep(float x,float z,float dx,float dz,float& anchorX,float& anchorZ) {
    const float length2=dx*dx+dz*dz;
    if(length2<=0.f || !std::isfinite(anchorX) || !std::isfinite(anchorZ)) return;
    const float fraction=std::clamp(((x-anchorX)*dx+(z-anchorZ)*dz)/length2,0.f,1.f);
    anchorX+=dx*fraction;
    anchorZ+=dz*fraction;
}
void MoveDuringEmote(uintptr_t model) {
    const int forward=int(Pressed('W'))-int(Pressed('S'));
    const int side=int(Pressed('A'))-int(Pressed('D'));

    // RE4 Tweaks SDK: cCoord::pos_94 / ang_A0, GLOBAL_WK::deltaTime_70.
    // Leave previous position, Y and collision data to the game's normal update.
    const uintptr_t world=Rd32(Addr(0x00C05F3C));
    if(!world || !(Rd16(model+0x2B4+0x1A)&0x100)) return;
    const float dt=*reinterpret_cast<const float*>(world+0x70);
    float& yaw=*reinterpret_cast<float*>(model+0xA4);
    if(!(dt>0 && dt<=4) || !std::isfinite(yaw)) return;
    // CameraControl base checked against the 1.0.6 executable and the re4_tweaks SDK.
    const uintptr_t cam=Addr(0x00C6CA50);
    const bool ordinaryCamera=!Rd8(cam+1) && !Rd32(cam+0x250);
    if(g_followOrbit && ordinaryCamera) {
        const float orbit=*reinterpret_cast<const float*>(Addr(0x00C6CED0));
        float& mouseOrbit=*reinterpret_cast<float*>(Addr(0x0121F0B0));
        const float range=*reinterpret_cast<const float*>(Addr(0x00BFAEB4));
        if(std::isfinite(orbit) && std::fabs(orbit)<=3.15f && std::isfinite(mouseOrbit)) {
            const float nativeTurn=haveTravelHeading?std::remainder(yaw-lastTravelHeading,6.2831853f):0.f;
            const float turn=ExtraTurn(orbit,dt,nativeTurn);
            yaw+=turn;
            mouseOrbit+=turn/(std::fabs(range-42.3f)<.1f?3.f:2.f);
        }
        lastTravelHeading=yaw;
        haveTravelHeading=true;
    } else haveTravelHeading=false;
    if(!forward && !side) return;
    const float multiplier=InterlockedCompareExchange(&g_travelPercent,0,0)/100.f;
    const float step=36.f*multiplier*dt*(forward && side ? .70710678f : 1.f);
    const float sn=std::sin(yaw), cs=std::cos(yaw);
    const float dx=step*(forward*sn+side*cs);
    const float dz=step*(forward*cs-side*sn);
    float& x=*reinterpret_cast<float*>(model+0x94);
    float& z=*reinterpret_cast<float*>(model+0x9C);
    x+=dx;
    z+=dz;
    if(ordinaryCamera) {
        // CameraQuasiFPS::m_pl_mat_178 translation, horizontal axes only.
        const uintptr_t matrix=cam+0x278+0x178;
        FollowTravelStep(x,z,dx,dz,*reinterpret_cast<float*>(matrix+0x0C),
                         *reinterpret_cast<float*>(matrix+0x2C));
    }
}

// Read-only playback telemetry. The worker writes queued events to disk.
struct FrameTrace {
    DWORD start=0, sample=0;
    float previous=0;
    bool initialized=false;
} frameTrace;
void ObserveFrame(float current, DWORD now, uint16_t mode) {
    if(!std::isfinite(current)) return;
    const bool backward=frameTrace.initialized && current < frameTrace.previous;
    if(backward || !frameTrace.initialized || now-frameTrace.sample >= 1000) {
        uint32_t before, after;
        memcpy(&before,&frameTrace.previous,sizeof(before));
        memcpy(&after,&current,sizeof(after));
        Post(backward ? EV_FRAME_BACK : EV_FRAME_SAMPLE,before,after,now-frameTrace.start,mode);
        frameTrace.sample=now;
    }
    frameTrace.initialized=true;
    frameTrace.previous=current;
}

void Tick(uintptr_t model) {
    const uintptr_t mi = model + kMotionOffset;
    const uint32_t data = Rd32(mi);
    const uint8_t tracks = Rd8(mi+0x30);
    const uint16_t frames = Rd16(mi+0xBC);
    const uint16_t mode = Rd16(mi+0x40);

    if(g_active >= 0 && data != g_lib[g_active].base) {      // o jogo trocou a animacao sozinho
        Post(EV_TOOK_OVER,data,tracks,frames,mode);
        InterlockedExchange(&g_travel,0); SetActiveSound(-1); g_active = -1; g_prev.valid = false;
    }
    const bool idleNow = (g_active < 0) && tracks==kIdleTracks && frames==kIdleFrames &&
                         (mode & 4) && data > 0x10000 && Rd32(data)==kIdleHeader;
    if(idleNow && (!g_idle.valid || g_idle.data!=data || g_idle.player!=static_cast<uint32_t>(model))) {
        g_idle.player=static_cast<uint32_t>(model); g_idle.data=data; g_idle.remap=Rd32(mi+0xA8); g_idle.valid=true;
        Post(EV_IDLE_SAVED,data,g_idle.remap);
    }

    LONG cmd = InterlockedExchange(&g_cmd,CMD_NONE);
    if(g_active >= 0 && g_lib[g_active].frames >= kFirstUnpackedFrame)
        ObserveFrame(*reinterpret_cast<volatile const float*>(mi+0x24),GetTickCount(),mode);
    const bool finished=g_active>=0 && !g_activeRepeats && frames>0 &&
        *reinterpret_cast<volatile const float*>(mi+0x24)>=static_cast<float>(frames-1);
    const bool travelCancel=g_travel && (!Focused() || PollTravelCancel(false));
    if(travelCancel) cmd=CMD_RESTORE;
    if(g_travel && !finished && cmd==CMD_NONE && !g_menuOpen && !g_rouletteOpen && !g_modalPause)
        MoveDuringEmote(model);
    if(finished && cmd==CMD_NONE) cmd=CMD_RESTORE;
    if(finished && cmd==CMD_RESTORE) Post(EV_ONCE_END,frames);
    if(cmd==CMD_NONE) return;
    const DWORD now = GetTickCount();
    if(!finished && !(cmd==CMD_RESTORE && g_travel) && now - g_lastApply < kCooldownMs) { Post(EV_COOLDOWN,static_cast<uint32_t>(cmd)); return; }

    if(cmd==CMD_RESTORE) {
        if(g_active < 0) { Post(EV_RESTORE_SKIP,0); return; }               // nada tocando
        // alvo: a animacao que o Leon tinha antes do emote; senao o Idle desarmado guardado
        uint32_t tData=0,tRemap=0; int tMode=kModeLoop; uint8_t hTr=0; uint16_t hFr=0;
        if(g_prev.valid && g_prev.player==static_cast<uint32_t>(model) && SafeHeader(g_prev.data,hTr,hFr)) {
            tData=g_prev.data; tRemap=g_prev.remap; tMode=g_prevMode;
        } else if(g_idle.valid && g_idle.player==static_cast<uint32_t>(model) && SafeHeader(g_idle.data,hTr,hFr)) {
            tData=g_idle.data; tRemap=g_idle.remap;
        } else { Post(EV_RESTORE_SKIP,1); InterlockedExchange(&g_travel,0); SetActiveSound(-1); g_active=-1; g_prev.valid=false; return; }   // deixa o jogo assumir
        g_setMotion(reinterpret_cast<void*>(model),reinterpret_cast<void*>(mi),
                    reinterpret_cast<const void*>(static_cast<uintptr_t>(tData)),
                    reinterpret_cast<const void*>(static_cast<uintptr_t>(tRemap)),
                    kBlendFrames,tMode,0.0f,0);
        InterlockedExchange(&g_travel,0); SetActiveSound(-1); g_active=-1; g_lastApply=now; g_prev.valid=false;
        Post(EV_RESTORE_OK,Rd32(mi),Rd8(mi+0x30),Rd16(mi+0xBC),Rd16(mi+0x40));
        return;
    }
    int idx;
    if(cmd>=1000) {                                       // tocar direto da biblioteca (menu: "Tocar agora")
        idx = static_cast<int>(cmd)-1000;
        if(idx<0 || idx>=kMaxLib) { Post(EV_REJECT,0xE3,static_cast<uint32_t>(cmd)); return; }
    } else {
        const int slot = static_cast<int>(cmd)-1;
        if(slot<0 || slot>=kSlots) { Post(EV_REJECT,0xE3,static_cast<uint32_t>(cmd)); return; }
        idx = static_cast<int>(g_slot[slot]);
        if(idx<0 || idx>=kMaxLib) { Post(EV_REJECT,0xE4,static_cast<uint32_t>(slot+1)); return; }
    }
    Emote& e = g_lib[idx];
    if(!e.ready) { Post(EV_REJECT,0xE0,idx); return; }
    uint8_t hTr2=0; uint16_t hFr2=0;
    if(!(g_active>=0 || idleNow || (g_anyState && SafeHeader(data,hTr2,hFr2)))) { Post(EV_REJECT,0xE1,tracks,frames,mode); return; }
    if(g_active==idx && !finished) { Post(EV_REJECT,0xE2,idx); return; }
    if(g_active < 0) {                                   // guarda o que o jogo estava tocando
        g_prev.player=static_cast<uint32_t>(model); g_prev.data=data; g_prev.remap=Rd32(mi+0xA8);
        g_prev.valid=(data>0x10000); g_prevMode=(mode&4)?kModeLoop:1;
        Post(EV_CTX,data,tracks,frames,mode);
    }
    const bool repeat=InterlockedCompareExchange(&e.repeat,0,0)!=0;
    const int playbackMode = (repeat ? kModeLoop : 1) | (e.frames >= kFirstUnpackedFrame ? kModeFloatFrame : 0);
    Log("[GAME] SetMotion ENTER emote=%ls base=%08X last_frame=%u tracks=%u mode=%04X",e.name.c_str(),e.base,e.frames,e.tracks,static_cast<unsigned>(playbackMode));
    const int nativeResult=g_setMotion(reinterpret_cast<void*>(model),reinterpret_cast<void*>(mi),e.bytes,nullptr,
                kBlendFrames,playbackMode,0.0f,0);
    Log("[GAME] SetMotion RETURN emote=%ls raw_result=%d",e.name.c_str(),nativeResult);
    frameTrace={};
    frameTrace.start=GetTickCount();
    g_activeRepeats=repeat;
    haveTravelHeading=false;
    if(e.mobile) PollTravelCancel(true);
    InterlockedExchange(&g_travel,e.mobile?1:0);
    SetActiveSound(repeat?idx:kMaxLib+idx); g_active=idx; g_lastApply=now;
    Post(EV_PLAY_OK,Rd32(mi),Rd8(mi+0x30),Rd16(mi+0xBC),Rd16(mi+0x40));
}

int __cdecl MotionUpdateHook(void* model,int a2) {
    if(!g_disabled && model) {
        InterlockedIncrement(&g_hookCalls);
        __try {
            if(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(model)) == Rd32(Addr(kVaPlayerGlobal))) {
                if(!g_gameThread) { g_gameThread=GetCurrentThreadId(); Post(EV_HOOK_FIRST,g_gameThread); }
                Tick(reinterpret_cast<uintptr_t>(model));
            }
        } __except((g_excCode=static_cast<LONG>(GetExceptionCode()), EXCEPTION_EXECUTE_HANDLER)) {
            InterlockedExchange(&g_disabled,1);
            InterlockedExchange(&g_travel,0); SetActiveSound(-1); Post(EV_EXC,static_cast<uint32_t>(g_excCode));
        }
    }
    return g_origMotionUpdate(model,a2);
}


int __cdecl SetMotionHook(void* model,void* mi,const void* data,const void* remap,
                          int blend,int mode,float frame,int flag) {
    if(!g_disabled && model) {
        __try {
            if(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(model)) == Rd32(Addr(kVaPlayerGlobal))) {
                InterlockedIncrement(&g_nativeCalls);
                const uint32_t d=static_cast<uint32_t>(reinterpret_cast<uintptr_t>(data));
                if(d!=g_lastNativeData) {
                    const DWORD now=GetTickCount();
                    if(now-g_lastNativePost>=40) {
                        g_lastNativeData=d; g_lastNativePost=now;
                        uint8_t tr=0; uint16_t fr=0;
                        if(SafeHeader(d,tr,fr)) Post(EV_NATIVE,d,tr,fr,(static_cast<uint32_t>(blend)<<16)|(static_cast<uint32_t>(mode)&0xFFFF));
                        else Post(EV_NATIVE,d,0,0,(static_cast<uint32_t>(blend)<<16)|(static_cast<uint32_t>(mode)&0xFFFF));
                    } else InterlockedIncrement(&g_nativeSkipped);
                }
            }
        } __except(EXCEPTION_EXECUTE_HANDLER) { /* so observacao: ignora */ }
    }
    return g_origSetMotion(model,mi,data,remap,blend,mode,frame,flag);
}

bool InstallHook() {
    BYTE* fn = reinterpret_cast<BYTE*>(Addr(kVaMotionUpdate));
    BYTE* sm = reinterpret_cast<BYTE*>(Addr(kVaSetMotion));
    if(memcmp(sm,kSigSetMotion,sizeof(kSigSetMotion))!=0) {
        Log("[HOOK] assinatura de SetMotion nao confere em %p; nada instalado",static_cast<void*>(sm)); return false;
    }
    if(memcmp(fn,kSigMotionUpdate,sizeof(kSigMotionUpdate))!=0) {
        Log("[HOOK] assinatura de MotionUpdate nao confere em %p (outro mod ja desviou?); nada instalado",static_cast<void*>(fn)); return false;
    }
    BYTE* tramp = static_cast<BYTE*>(VirtualAlloc(nullptr,64,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));
    if(!tramp) { Log("[HOOK] VirtualAlloc do trampolim falhou"); return false; }
    // 1) desvio de SetMotion (so observa). Se falhar, segue sem observar.
    g_setMotion = reinterpret_cast<SetMotionFn>(sm);
    g_origSetMotion = reinterpret_cast<SetMotionFn>(sm);
    {
        BYTE* t2 = static_cast<BYTE*>(VirtualAlloc(nullptr,64,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));
        DWORD op2{};
        if(t2 && VirtualProtect(sm,16,PAGE_EXECUTE_READWRITE,&op2)) {
            memcpy(t2,sm,6);                              // push ebp; mov ebp,esp; sub esp,0x5C (6 bytes inteiros)
            t2[6]=0xE9;
            const int32_t b2 = static_cast<int32_t>(reinterpret_cast<uintptr_t>(sm+6) - (reinterpret_cast<uintptr_t>(t2)+11));
            memcpy(t2+7,&b2,4);
            FlushInstructionCache(GetCurrentProcess(),t2,64);
            BYTE pt[8]; memcpy(pt,sm,8); pt[0]=0xE9;
            const int32_t r2 = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&SetMotionHook) - (reinterpret_cast<uintptr_t>(sm)+5));
            memcpy(pt+1,&r2,4);
            __int64 ex2{},de2{};
            memcpy(&ex2,sm,8); memcpy(&de2,pt,8);
            const __int64 pv2 = _InterlockedCompareExchange64(reinterpret_cast<volatile __int64*>(sm),de2,ex2);
            VirtualProtect(sm,16,op2,&op2);
            FlushInstructionCache(GetCurrentProcess(),sm,16);
            if(pv2==ex2) {
                g_origSetMotion = reinterpret_cast<SetMotionFn>(t2);
                g_setMotion = reinterpret_cast<SetMotionFn>(t2);   // nossas chamadas pulam o desvio
                Log("[HOOK] SetMotion observado: desvio=%p trampolim=%p",static_cast<void*>(sm),static_cast<void*>(t2));
            } else Log("[HOOK] SetMotion: memoria mudou; observacao desativada");
        } else Log("[HOOK] SetMotion: nao foi possivel preparar o desvio; observacao desativada");
    }
    memcpy(tramp,fn,9);                                   // push ebp; mov ebp,esp; sub esp,0x138 (9 bytes inteiros)
    tramp[9]=0xE9;
    const int32_t back = static_cast<int32_t>(reinterpret_cast<uintptr_t>(fn+9) - (reinterpret_cast<uintptr_t>(tramp)+14));
    memcpy(tramp+10,&back,4);
    FlushInstructionCache(GetCurrentProcess(),tramp,64);
    g_origMotionUpdate = reinterpret_cast<MotionUpdateFn>(tramp);

    DWORD oldProt{};
    if(!VirtualProtect(fn,16,PAGE_EXECUTE_READWRITE,&oldProt)) { Log("[HOOK] VirtualProtect falhou"); return false; }
    BYTE patch[8]; memcpy(patch,fn,8);
    patch[0]=0xE9;
    const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&MotionUpdateHook) - (reinterpret_cast<uintptr_t>(fn)+5));
    memcpy(patch+1,&rel,4);                               // bytes 5..7 originais ficam (nunca executados)
    __int64 expected{},desired{};
    memcpy(&expected,fn,8); memcpy(&desired,patch,8);
    const __int64 prev = _InterlockedCompareExchange64(reinterpret_cast<volatile __int64*>(fn),desired,expected);
    VirtualProtect(fn,16,oldProt,&oldProt);
    FlushInstructionCache(GetCurrentProcess(),fn,16);
    if(prev!=expected) { Log("[HOOK] a memoria mudou durante a instalacao; abortado"); return false; }
    Log("[HOOK] instalado: MotionUpdate=%p SetMotion=%p trampolim=%p",static_cast<void*>(fn),static_cast<void*>(sm),static_cast<void*>(tramp));
    return true;
}

void DrainEvents() {
    for(;;) {
        EvRec& e = g_evt[g_evtTail & 127];
        if(e.seq != g_evtTail + 1) break;
        switch(e.code) {
        case EV_ONCE_END: Log("[EMOTE] reproducao unica concluida (%u quadros)",e.a); break;
        case EV_HOOK_FIRST: Log("[GAME] hook chamado pela primeira vez na thread do jogo id=%u (worker id=%lu)",e.a,GetCurrentThreadId()); break;
        case EV_IDLE_SAVED: Log("[GAME] Idle guardado: data=%08X remap=%08X",e.a,e.b); break;
        case EV_FRAME_SAMPLE:
        case EV_FRAME_BACK: {
            float before, after;
            memcpy(&before,&e.a,sizeof(before));
            memcpy(&after,&e.b,sizeof(after));
            Log("[FRAME] %s elapsed_ms=%u previous=%.3f current=%.3f mode=%04X",
                e.code==EV_FRAME_BACK?"BACK":"SAMPLE",e.c,before,after,e.d);
            break;
        }
        case EV_PLAY_OK: Log("[GAME] SetMotion aplicado: data=%08X trilhas=%u quadros=%u modo=%04X",e.a,e.b,e.c,e.d); break;
        case EV_RESTORE_OK: Log("[GAME] Idle restaurado via SetMotion: data=%08X trilhas=%u quadros=%u modo=%04X",e.a,e.b,e.c,e.d); break;
        case EV_RESTORE_SKIP: Log("[GAME] voltar ao Idle ignorado (motivo %u: 0=nada tocando, 1=Idle guardado invalido)",e.a); break;
        case EV_TOOK_OVER: Log("[GAME] o jogo assumiu a animacao: data=%08X trilhas=%u quadros=%u modo=%04X",e.a,e.b,e.c,e.d); break;
        case EV_COOLDOWN: Log("[GAME] comando %u ignorado (menos de %lu ms do anterior)",e.a,static_cast<unsigned long>(kCooldownMs)); break;
        case EV_REJECT: Log("[GAME] comando recusado (codigo %02X: E0=emote nao carregado, E1=nao esta no Idle desarmado (use estado=qualquer no emotes.ini para tocar em outras animacoes), E2=ja tocando, E3=tecla invalida, E4=slot vazio) info=%u/%u/%04X",e.a,e.b,e.c,e.d); break;
        case EV_NATIVE: Log("[JOGO] SetMotion nativo no Leon: data=%08X trilhas=%u quadros=%u blend=%u modo=%04X%s",e.a,e.b,e.c,e.d>>16,e.d&0xFFFF,""); break;
        case EV_CTX: Log("[GAME] emote iniciado a partir de: data=%08X trilhas=%u quadros=%u modo=%04X",e.a,e.b,e.c,e.d); break;
        case EV_OVERLAY_EXC: Log("[UI] EXCECAO %08X no overlay; menu/roleta desativados por seguranca (o jogo continua)",e.a); break;
        case EV_EXC: Log("[GAME] EXCECAO %08X dentro do hook; motor desativado por seguranca",e.a); break;
        default: break;
        }
        g_evtTail++;
    }
}



// Procura *.fcv na pasta RE4Emotes e acrescenta os novos a BIBLIOTECA (ordem alfabetica). Nao carrega nada.
void ScanFolder() {
    std::wstring dir;
    if(!EmoteDir(dir)) { Log("[EMOTE] pasta RE4Emotes nao localizada"); return; }
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW fd{};
    HANDLE h=FindFirstFileW((dir+L"*.fcv").c_str(),&fd);
    if(h!=INVALID_HANDLE_VALUE) {
        do { if(!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) names.emplace_back(fd.cFileName); }
        while(FindNextFileW(h,&fd));
        FindClose(h);
    }
    std::sort(names.begin(),names.end(),[](const std::wstring& a,const std::wstring& b){return _wcsicmp(a.c_str(),b.c_str())<0;});
    int added=0;
    EnterCriticalSection(&g_libLock);
    for(const std::wstring& nm:names) {
        const std::wstring prefs=dir+nm+L".ini";
        LONG mobile=GetPrivateProfileIntW(L"animacao",L"movimento",0,prefs.c_str())!=0;
        LONG repeat=GetPrivateProfileIntW(L"animacao",L"loop",1,prefs.c_str())!=0;
        bool known=false;
        for(int i=0;i<g_libCount;i++) if(_wcsicmp(g_lib[i].name.c_str(),nm.c_str())==0) { InterlockedExchange(&g_lib[i].mobile,mobile); InterlockedExchange(&g_lib[i].repeat,repeat); known=true; break; }
        if(known) continue;
        if(g_libCount>=kMaxLib) { Log("[EMOTE] biblioteca cheia (%d); ignorando %ls",kMaxLib,nm.c_str()); continue; }
        g_lib[g_libCount].mobile=mobile;
        g_lib[g_libCount].repeat=repeat;
        g_lib[g_libCount].name=nm;
        { const int n8=WideCharToMultiByte(CP_UTF8,0,nm.c_str(),static_cast<int>(nm.size()),nullptr,0,nullptr,nullptr);
          std::string u(static_cast<size_t>(n8>0?n8:0),'\0');
          if(n8>0) WideCharToMultiByte(CP_UTF8,0,nm.c_str(),static_cast<int>(nm.size()),&u[0],n8,nullptr,nullptr);
          g_lib[g_libCount].utf8=u; }
        g_libCount++; added++;
    }
    LeaveCriticalSection(&g_libLock);
    Log("[EMOTE] biblioteca: %d arquivo(s) .fcv (+%d novo(s)) em %ls",g_libCount,added,dir.c_str());
}

// Carrega (uma vez) o FCV da biblioteca indice i. So a thread worker chama.
bool EnsureLoaded(int i) {
    EnterCriticalSection(&g_libLock);
    bool ok=false;
    if(i>=0 && i<g_libCount) {
        Emote& e=g_lib[i];
        if(e.ready) ok=true;
        else if(!e.bad) {
            std::wstring dir;
            if(EmoteDir(dir)) {
                if(LoadFcv(dir+e.name,e)) {
                    InterlockedExchange(&e.ready,1);
                    Log("[EMOTE] carregado %ls (trilhas=%u quadros=%u base=%08lX)",e.name.c_str(),
                        static_cast<unsigned>(e.tracks),static_cast<unsigned>(e.frames),static_cast<unsigned long>(e.base));
                    ok=true;
                } else e.bad=true;
            }
        }
    }
    LeaveCriticalSection(&g_libLock);
    return ok;
}

int FindLib(const wchar_t* name) {
    for(int i=0;i<g_libCount;i++) if(_wcsicmp(g_lib[i].name.c_str(),name)==0) return i;
    return -1;
}

// Le RE4Emotes\slots.ini  ([slots] 1=arquivo.fcv ... 9=...). Se nao existir, cria com os 9 primeiros da biblioteca.
void LoadSlots() {
    std::wstring dir;
    if(!EmoteDir(dir)) return;
    EnterCriticalSection(&g_libLock);
    const std::wstring ini=dir+L"slots.ini";
    if(GetFileAttributesW(ini.c_str())==INVALID_FILE_ATTRIBUTES) {
        for(int i=0;i<kSlots && i<g_libCount;i++) {
            wchar_t key[8]; swprintf_s(key,L"%d",i+1);
            WritePrivateProfileStringW(L"slots",key,g_lib[i].name.c_str(),ini.c_str());
        }
        Log("[SLOTS] slots.ini nao existia: criado com os %d primeiros arquivos (ordem alfabetica)",g_libCount<kSlots?g_libCount:kSlots);
    }
    for(int i=0;i<kSlots;i++) {
        wchar_t key[8]; swprintf_s(key,L"%d",i+1);
        wchar_t val[260]={};
        GetPrivateProfileStringW(L"slots",key,L"",val,260,ini.c_str());
        LONG idx=-1;
        if(val[0]) {
            const int f=FindLib(val);
            if(f<0) Log("[SLOTS] slot %d: arquivo '%ls' nao esta na pasta",i+1,val);
            else if(!EnsureLoaded(f)) Log("[SLOTS] slot %d: '%ls' nao pode ser carregado (veja a linha de erro acima)",i+1,val);
            else idx=f;
        }
        InterlockedExchange(&g_slot[i],idx);
        if(idx>=0) Log("[SLOTS] slot %d = %ls",i+1,g_lib[idx].name.c_str());
        else Log("[SLOTS] slot %d = (vazio)",i+1);
    }
    LeaveCriticalSection(&g_libLock);
}

#include "overlay.inl"

DWORD WINAPI EmoteWorker(LPVOID) {
    Log("[RE4-EMOTES] FASE 11.8 (FLOAT FRAME): iniciada.");
    if(g_earlyMsg[0]) Log("%s",g_earlyMsg);
    const HMODULE exe=GetModuleHandleW(nullptr);
    if(!IsBio4() || Timestamp(exe)!=kExeStamp) {
        Log("[RE4-EMOTES] Executavel diferente: modulo de emotes bloqueado; XInput segue ativo.");
        return 0;
    }
    if(reinterpret_cast<uintptr_t>(exe)!=kExePreferredBase) {
        Log("[RE4-EMOTES] Base de exe inesperada: modulo de emotes bloqueado.");
        return 0;
    }
    // Config: RE4Emotes\emotes.ini  ->  [geral] teclas=numpad  (ou linha = fileira 1..9 acima das letras)
    bool numpad=true;
    {
        std::wstring dir;
        if(EmoteDir(dir)) {
            const int speed=static_cast<int>(GetPrivateProfileIntW(L"geral",L"velocidade_movimento",100,(dir+L"emotes.ini").c_str()));
            InterlockedExchange(&g_travelPercent,std::clamp(speed,kTravelMin,kTravelMax));
            const int volume=static_cast<int>(GetPrivateProfileIntW(L"geral",L"volume_emotes",35,(dir+L"emotes.ini").c_str()));
            InterlockedExchange(&g_volume,(std::clamp)(volume,0,100));
            wchar_t val[32]={};
            GetPrivateProfileStringW(L"geral",L"teclas",L"numpad",val,32,(dir+L"emotes.ini").c_str());
            if(_wcsicmp(val,L"linha")==0) numpad=false;
            wchar_t est[32]={};
            GetPrivateProfileStringW(L"geral",L"estado",L"idle",est,32,(dir+L"emotes.ini").c_str());
            if(_wcsicmp(est,L"qualquer")==0) g_anyState=true;
        }
    }
    Log("[RE4-EMOTES] teclas: %s 1..9 = emotes, %s 0 ou F8 = voltar ao Idle, F9 = recarregar pasta e slots.ini",
        numpad?"NUMPAD":"fileira",numpad?"NUMPAD":"fileira");
    Log("[RE4-EMOTES] estado: %s",g_anyState?"QUALQUER (experimental: toca em qualquer animacao do Leon)":"idle (so Leon desarmado parado)");
    ScanFolder();
    LoadSlots();
    bool anySlot=false;
    for(int i=0;i<kSlots;i++) if(g_slot[i]>=0) anySlot=true;
    if(!anySlot) { Log("[EMOTE] nenhum slot com FCV valido. Copie .fcv para Bin32\\RE4Emotes e edite slots.ini. Hook NAO instalado."); return 0; }
    for(int i=0;i<600;i++) { // espera o jogador existir (ate 60 s)
        uint32_t player{};
        if(ReadMemory(kVaPlayerGlobal,&player,4) && player>0x10000) break;
        Sleep(100);
    }
    if(!InstallHook()) { Log("[RE4-EMOTES] Hook nao instalado; DLL inerte."); return 0; }
    {
        std::wstring ini; bool overlayOn=true;
        if(IniPath(ini)) overlayOn = GetPrivateProfileIntW(L"geral",L"overlay",1,ini.c_str())!=0;
        if(!overlayOn) Log("[UI] overlay=0 no emotes.ini: menu e roleta desligados");
        else if(!OverlayInstall()) Log("[UI] sem overlay: use slots.ini e as teclas 1..9");
    }

    const int vkNum0 = numpad?VK_NUMPAD0:'0';
    const int vkNum1 = numpad?VK_NUMPAD1:'1';
    bool prev[12]={};
    ULONGLONG nextBeat=GetTickCount64()+10000; LONG lastCalls=0;
    for(;;) {
        const bool focused=Focused() && !g_menuOpen && !g_rouletteOpen;   // com menu/roleta aberto, os numeros nao tocam emotes
        bool k[12]={};
        for(int i=0;i<9;i++) k[i]=focused&&Pressed(vkNum1+i);
        k[9]=focused&&(Pressed(VK_F8)||Pressed(vkNum0));
        k[10]=focused&&Pressed(VK_F9);
        for(int i=0;i<9;i++) if(k[i]&&!prev[i] && !g_travel) {
            const LONG idx=g_slot[i];
            if(idx>=0) { Log("[HOTKEY] slot %d: %ls",i+1,g_lib[idx].name.c_str()); InterlockedExchange(&g_cmd,i+1); }
            else Log("[HOTKEY] slot %d esta vazio (edite RE4Emotes\\slots.ini)",i+1);
        }
        if(k[9]&&!prev[9]) { Log("[HOTKEY] voltar ao Idle"); InterlockedExchange(&g_cmd,CMD_RESTORE); }
        if(k[10]&&!prev[10]) { Log("[HOTKEY] F9: recarregar pasta e slots.ini"); ScanFolder(); LoadSlots(); }
        for(int i=0;i<12;i++) prev[i]=k[i];
        if(!g_disabled && g_soundIndex>=0) {
            uint32_t player=0;
            if(!ReadMemory(kVaPlayerGlobal,&player,4) || !player) { InterlockedExchange(&g_travel,0); SetActiveSound(-1); }
        }
        UpdateAudio();
        DrainEvents();
        const ULONGLONG ms=GetTickCount64();
        if(ms>=nextBeat) {
            const LONG calls=g_hookCalls;
            Log("[HB] chamadas do hook=%ld (+%ld em 10s) desativado=%ld SetMotion-Leon=%ld ignorados=%ld",calls,calls-lastCalls,static_cast<long>(g_disabled),static_cast<long>(g_nativeCalls),static_cast<long>(g_nativeSkipped));
            lastCalls=calls; nextBeat=ms+10000;
        }
        Sleep(30);
    }
}

BOOL CALLBACK InitXInput(PINIT_ONCE,PVOID,PVOID*) {
    wchar_t sys[MAX_PATH] = {},path[MAX_PATH] = {};
    if(GetSystemDirectoryW(sys,MAX_PATH)) {
        static const wchar_t* names[] = {L"xinput1_3.dll",L"xinput1_4.dll",L"xinput9_1_0.dll"};
        for(const wchar_t* name:names) {
            if(swprintf_s(path,MAX_PATH,L"%ls\\%ls",sys,name)<=0) continue;
            g_realXInput=LoadLibraryW(path);
            if(g_realXInput) {Log("[XINPUT] DLL do sistema carregada: %ls",name);break;}
        }
    }
    if(!g_realXInput) Log("[XINPUT] Nenhuma DLL do sistema encontrada");
    return TRUE;
}
FARPROC Real(const char* name) {
    InitOnceExecuteOnce(&g_xinputOnce,InitXInput,nullptr,nullptr);
    return g_realXInput?GetProcAddress(g_realXInput,name):nullptr;
}
} // namespace

extern "C" {
DWORD WINAPI Proxy_XInputGetState(DWORD u,XINPUT_STATE* s) {
    using Fn=DWORD(WINAPI*)(DWORD,XINPUT_STATE*);
    const auto f=reinterpret_cast<Fn>(Real("XInputGetState"));
    return f?f(u,s):ERROR_DEVICE_NOT_CONNECTED;
}
DWORD WINAPI Proxy_XInputSetState(DWORD u,XINPUT_VIBRATION* v) {
    using Fn=DWORD(WINAPI*)(DWORD,XINPUT_VIBRATION*);
    const auto f=reinterpret_cast<Fn>(Real("XInputSetState"));
    return f?f(u,v):ERROR_DEVICE_NOT_CONNECTED;
}
DWORD WINAPI Proxy_XInputGetCapabilities(DWORD u,DWORD flags,XINPUT_CAPABILITIES* c) {
    using Fn=DWORD(WINAPI*)(DWORD,DWORD,XINPUT_CAPABILITIES*);
    const auto f=reinterpret_cast<Fn>(Real("XInputGetCapabilities"));
    return f?f(u,flags,c):ERROR_DEVICE_NOT_CONNECTED;
}
void WINAPI Proxy_XInputEnable(BOOL enabled) {
    using Fn=void(WINAPI*)(BOOL);
    const auto f=reinterpret_cast<Fn>(Real("XInputEnable"));
    if(f) f(enabled);
}
DWORD WINAPI Proxy_XInputGetDSoundAudioDeviceGuids(DWORD u,GUID* render,GUID* capture) {
    using Fn=DWORD(WINAPI*)(DWORD,GUID*,GUID*);
    const auto f=reinterpret_cast<Fn>(Real("XInputGetDSoundAudioDeviceGuids"));
    return f?f(u,render,capture):ERROR_DEVICE_NOT_CONNECTED;
}
DWORD WINAPI Proxy_XInputGetBatteryInformation(DWORD u,BYTE type,XINPUT_BATTERY_INFORMATION* b) {
    using Fn=DWORD(WINAPI*)(DWORD,BYTE,XINPUT_BATTERY_INFORMATION*);
    const auto f=reinterpret_cast<Fn>(Real("XInputGetBatteryInformation"));
    return f?f(u,type,b):ERROR_DEVICE_NOT_CONNECTED;
}
DWORD WINAPI Proxy_XInputGetKeystroke(DWORD u,DWORD r,PXINPUT_KEYSTROKE ks) {
    using Fn=DWORD(WINAPI*)(DWORD,DWORD,PXINPUT_KEYSTROKE);
    const auto f=reinterpret_cast<Fn>(Real("XInputGetKeystroke"));
    return f?f(u,r,ks):ERROR_DEVICE_NOT_CONNECTED;
}
}
BOOL APIENTRY DllMain(HMODULE dll,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH) {
        g_self=dll;
        DisableThreadLibraryCalls(dll);
        EarlyHooks();   // so escreve em memoria (IAT); sem Log, sem threads
        // Mesma estrategia experimental Fase 1.3; sem espera, acesso a arquivo
        // ou carregamento de modulos dentro de DllMain.
        HANDLE h=CreateThread(nullptr,0,EmoteWorker,nullptr,0,nullptr);
        if(h) CloseHandle(h);
    }
    return TRUE;
}
