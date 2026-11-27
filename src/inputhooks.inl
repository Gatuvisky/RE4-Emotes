// ===========================================================================
// Bloqueio de entrada do jogo enquanto o menu/roleta esta aberto.
//  - IAT de bio4.exe: GetAsyncKeyState e DirectInput8Create (aplicado cedo, em DllMain)
//  - vtable do IDirectInput8::CreateDevice e IDirectInputDevice8::GetDeviceState/GetDeviceData
//  - tambem acumula o movimento/botoes do mouse (DirectInput) para o cursor virtual do menu
// Incluido dentro do namespace anonimo de xinput_proxy_probe.cpp.
// ===========================================================================
typedef SHORT (WINAPI *GetAsyncKeyStateFn)(int);
typedef HRESULT (WINAPI *DiCreateFn)(HINSTANCE,DWORD,const GUID*,LPVOID*,void*);
typedef HRESULT (WINAPI *DiCreateDeviceFn)(void*,const GUID*,void**,void*);
typedef HRESULT (WINAPI *DevGetStateFn)(void*,DWORD,void*);
typedef HRESULT (WINAPI *DevGetDataFn)(void*,DWORD,void*,DWORD*,DWORD);

constexpr uintptr_t kVaIatGetAsyncKeyState = 0x0170CBE0;
constexpr uintptr_t kVaIatDirectInput8Create = 0x0170C7D4;

GetAsyncKeyStateFn g_realGaks = nullptr;
DiCreateFn g_realDiCreate = nullptr;
volatile LONG g_inputHooksOn = 0;
volatile LONG g_blockInput = 1;
volatile LONG g_menuOpen = 0;
volatile LONG g_rouletteOpen = 0;
volatile LONG g_uiBlock = 0;
char g_earlyMsg[512] = {};

// mouse acumulado (DirectInput)
volatile LONG g_dMouseX = 0, g_dMouseY = 0, g_dWheel = 0, g_dBtn = 0, g_haveDiMouse = 0;

struct DiDev { void* dev; int type; };           // 1 = teclado, 2 = mouse
DiDev g_diDevs[8]; int g_diDevCount = 0;
struct VtHook { void** vt; void* origA; void* origB; };
VtHook g_diVt[4]; int g_diVtN = 0;
VtHook g_devVt[8]; int g_devVtN = 0;

bool PatchPtr(void** slot, void* value) {
    DWORD old{};
    if(!VirtualProtect(slot,sizeof(void*),PAGE_READWRITE,&old)) return false;
    *slot = value;
    DWORD o2{};
    VirtualProtect(slot,sizeof(void*),old,&o2);
    return true;
}
bool GuidEq(const GUID& a,const GUID& b) { return memcmp(&a,&b,sizeof(GUID))==0; }
const GUID kGuidKeyboard = {0x6F1D2B61,0xD5A0,0x11CF,{0xBF,0xC7,0x44,0x45,0x53,0x54,0x00,0x00}};
const GUID kGuidMouse    = {0x6F1D2B60,0xD5A0,0x11CF,{0xBF,0xC7,0x44,0x45,0x53,0x54,0x00,0x00}};

int DevType(void* self) {
    for(int i=0;i<g_diDevCount;i++) if(g_diDevs[i].dev==self) return g_diDevs[i].type;
    return 0;
}
void* DevOrigA(void* self) { void** vt=*reinterpret_cast<void***>(self); for(int i=0;i<g_devVtN;i++) if(g_devVt[i].vt==vt) return g_devVt[i].origA; return nullptr; }
void* DevOrigB(void* self) { void** vt=*reinterpret_cast<void***>(self); for(int i=0;i<g_devVtN;i++) if(g_devVt[i].vt==vt) return g_devVt[i].origB; return nullptr; }

HRESULT WINAPI DevGetStateHook(void* self,DWORD cb,void* data) {
    void* orig = DevOrigA(self);
    if(!orig) return static_cast<HRESULT>(0x80004005);
    const HRESULT hr = reinterpret_cast<DevGetStateFn>(orig)(self,cb,data);
    if(hr>=0 && data) {
        if(DevType(self)==2 && (cb==16 || cb==20)) {
            const LONG* l = static_cast<const LONG*>(data);
            InterlockedExchangeAdd(&g_dMouseX,l[0]);
            InterlockedExchangeAdd(&g_dMouseY,l[1]);
            InterlockedExchangeAdd(&g_dWheel,l[2]);
            const BYTE* b = static_cast<const BYTE*>(data)+12;
            LONG m=0; for(int i=0;i<3;i++) if(b[i]&0x80) m|=(1<<i);
            InterlockedExchange(&g_dBtn,m);
        }
        if(g_uiBlock && g_inputHooksOn) memset(data,0,cb);
        else if(g_travel && DevType(self)==1 && cb==256) {
            BYTE* state=static_cast<BYTE*>(data);
            state[0x11]=state[0x1E]=state[0x1F]=state[0x20]=0;
        }
    }
    return hr;
}

HRESULT WINAPI DevGetDataHook(void* self,DWORD cbObj,void* data,DWORD* pdwInOut,DWORD flags) {
    void* orig = DevOrigB(self);
    if(!orig) return static_cast<HRESULT>(0x80004005);
    const HRESULT hr = reinterpret_cast<DevGetDataFn>(orig)(self,cbObj,data,pdwInOut,flags);
    if(hr>=0 && pdwInOut && data && !(flags & 1u)) {            // 1 = DIGDD_PEEK
        if(DevType(self)==2 && cbObj>=12) {
            LONG btn = g_dBtn;
            for(DWORD i=0;i<*pdwInOut;i++) {
                const BYTE* p = static_cast<const BYTE*>(data) + static_cast<size_t>(i)*cbObj;
                const DWORD ofs = *reinterpret_cast<const DWORD*>(p);
                const LONG val = static_cast<LONG>(*reinterpret_cast<const DWORD*>(p+4));
                if(ofs==0) InterlockedExchangeAdd(&g_dMouseX,val);
                else if(ofs==4) InterlockedExchangeAdd(&g_dMouseY,val);
                else if(ofs==8) InterlockedExchangeAdd(&g_dWheel,val);
                else if(ofs>=12 && ofs<=14) { const LONG bit=1<<(ofs-12); if(val&0x80) btn|=bit; else btn&=~bit; }
            }
            InterlockedExchange(&g_dBtn,btn);
        }
        if(g_uiBlock && g_inputHooksOn) *pdwInOut = 0;
    }
    if(hr>=0 && g_travel && DevType(self)==1 && data && pdwInOut && cbObj>=8) {
        BYTE* events=static_cast<BYTE*>(data);
        for(DWORD i=0;i<*pdwInOut;++i) {
            BYTE* event=events+size_t(i)*cbObj;
            DWORD ofs=0; memcpy(&ofs,event,4);
            if(ofs==0x11 || ofs==0x1E || ofs==0x1F || ofs==0x20) memset(event+4,0,4);
        }
    }
    return hr;
}

void HookDevice(void* dev,int type) {
    if(g_diDevCount<8) { g_diDevs[g_diDevCount].dev=dev; g_diDevs[g_diDevCount].type=type; g_diDevCount++; }
    if(type==2) InterlockedExchange(&g_haveDiMouse,1);
    void** vt = *reinterpret_cast<void***>(dev);
    for(int i=0;i<g_devVtN;i++) if(g_devVt[i].vt==vt) return;
    if(g_devVtN>=8) return;
    VtHook& h = g_devVt[g_devVtN];
    h.vt=vt; h.origA=vt[9]; h.origB=vt[10];
    g_devVtN++;                                            // registra antes de trocar: os hooks ja precisam achar os originais
    if(!PatchPtr(&vt[9],reinterpret_cast<void*>(&DevGetStateHook)) ||
       !PatchPtr(&vt[10],reinterpret_cast<void*>(&DevGetDataHook))) { g_devVtN--; }
}

HRESULT WINAPI DiCreateDeviceHook(void* self,const GUID* guid,void** ppDev,void* outer) {
    void** vt = *reinterpret_cast<void***>(self);
    void* orig=nullptr;
    for(int i=0;i<g_diVtN;i++) if(g_diVt[i].vt==vt) orig=g_diVt[i].origA;
    if(!orig) return static_cast<HRESULT>(0x80004005);
    const HRESULT hr = reinterpret_cast<DiCreateDeviceFn>(orig)(self,guid,ppDev,outer);
    if(hr>=0 && ppDev && *ppDev && g_inputHooksOn) {
        int type=0;
        if(guid && GuidEq(*guid,kGuidKeyboard)) type=1;
        else if(guid && GuidEq(*guid,kGuidMouse)) type=2;
        HookDevice(*ppDev,type);
    }
    return hr;
}

void HookDiObject(void* obj) {
    void** vt = *reinterpret_cast<void***>(obj);
    for(int i=0;i<g_diVtN;i++) if(g_diVt[i].vt==vt) return;
    if(g_diVtN>=4) return;
    VtHook& h = g_diVt[g_diVtN];
    h.vt=vt; h.origA=vt[3];
    g_diVtN++;
    if(!PatchPtr(&vt[3],reinterpret_cast<void*>(&DiCreateDeviceHook))) g_diVtN--;
}

HRESULT WINAPI DiCreateWrapper(HINSTANCE h,DWORD ver,const GUID* riid,LPVOID* ppv,void* outer) {
    const HRESULT hr = g_realDiCreate(h,ver,riid,ppv,outer);
    if(hr>=0 && ppv && *ppv && g_inputHooksOn) HookDiObject(*ppv);
    return hr;
}

SHORT WINAPI GaksWrapper(int vk) {
    if((g_uiBlock && g_inputHooksOn) || (g_travel && TravelKey(vk))) return 0;
    return g_realGaks(vk);
}

// Chamado em DllMain: so escreve em memoria (sem Log nem criacao de threads).
void EarlyHooks() {
    const HMODULE exe = GetModuleHandleW(nullptr);
    if(!IsBio4() || Timestamp(exe)!=kExeStamp || reinterpret_cast<uintptr_t>(exe)!=kExePreferredBase) {
        strcpy_s(g_earlyMsg,"[INPUT] exe diferente: bloqueio de entrada nao instalado"); return;
    }
    wchar_t ini[MAX_PATH] = {};
    if(GetModuleFileNameW(g_self,ini,MAX_PATH)) {
        wchar_t* slash=wcsrchr(ini,L'\\');
        if(slash) { *(slash+1)=0; wcscat_s(ini,MAX_PATH,L"RE4Emotes\\emotes.ini"); }
        g_blockInput = GetPrivateProfileIntW(L"geral",L"bloquear_input",1,ini) ? 1 : 0;
    }

    int ok=0;
    void** slot = reinterpret_cast<void**>(Addr(kVaIatGetAsyncKeyState));
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    FARPROC real = u32 ? GetProcAddress(u32,"GetAsyncKeyState") : nullptr;
    if(real && *slot==reinterpret_cast<void*>(real)) {
        g_realGaks = reinterpret_cast<GetAsyncKeyStateFn>(real);
        if(PatchPtr(slot,reinterpret_cast<void*>(&GaksWrapper))) ok|=1;
    }
    void** slot2 = reinterpret_cast<void**>(Addr(kVaIatDirectInput8Create));
    void* cur = *slot2;
    HMODULE owner = nullptr;
    if(cur && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                 reinterpret_cast<LPCWSTR>(cur),&owner) && owner) {
        wchar_t nm[MAX_PATH] = {};
        if(GetModuleFileNameW(owner,nm,MAX_PATH)) {
            const size_t n = wcslen(nm);
            if(n>=11 && _wcsicmp(nm+n-11,L"dinput8.dll")==0) {
                g_realDiCreate = reinterpret_cast<DiCreateFn>(cur);
                if(PatchPtr(slot2,reinterpret_cast<void*>(&DiCreateWrapper))) ok|=2;
            }
        }
    }
    g_inputHooksOn = 1;
    sprintf_s(g_earlyMsg,"[INPUT] bloqueio de entrada: GetAsyncKeyState=%s DirectInput8Create=%s",(ok&1)?"ok":"NAO",(ok&2)?"ok":"NAO");
}
