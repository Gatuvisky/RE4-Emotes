int uiLanguage=0;
const char* Tr(const char* en,const char* pt,const char* es) {
    return uiLanguage==1 ? pt : uiLanguage==2 ? es : en;
}
// ===========================================================================
// Overlay dentro do jogo: menu (Insert) e roleta (B), desenhados com Dear ImGui sobre o D3D9 do jogo.
// Incluido dentro do namespace anonimo de xinput_proxy_probe.cpp.
// O dispositivo D3D9 do jogo fica no ponteiro global VA 0x010E92A8 (achado no bio4.exe);
// trocamos Present (vtable 17) e Reset (vtable 16), encadeando o que ja estiver la (ex.: re4_tweaks).
// ===========================================================================
constexpr uintptr_t kVaDevice = 0x010E92A8;

typedef HRESULT (WINAPI *PresentFn)(IDirect3DDevice9*,const RECT*,const RECT*,HWND,const RGNDATA*);
typedef HRESULT (WINAPI *ResetFn)(IDirect3DDevice9*,D3DPRESENT_PARAMETERS*);
PresentFn g_origPresent = nullptr;
ResetFn g_origReset = nullptr;
HWND g_hwnd = nullptr;
bool g_imInit = false, g_imFailed = false;
volatile LONG g_overlayDisabled = 0;
volatile LONG g_overlayExc = 0;
HHOOK g_msgHook = nullptr;

bool g_pauseMenu=true;
#include "icons.inl"
#include "menu_pause.inl"

int g_vkMenu = VK_INSERT;
int g_vkRoulette = 'B';
int g_capturing = 0;            // 0 = nao; 1 = menu; 2 = roleta
bool g_captureArmed = false;
bool g_resetCursor = true;
int g_rouletteSel = -1;
char g_uiStatus[200] = "";

volatile LONG g_charHead = 0, g_charTail = 0;
WCHAR g_chars[64] = {};

// ---------- nomes de teclas (para o emotes.ini e para o menu) ----------
struct KeyName { int vk; const wchar_t* name; };
const KeyName kKeyNames[] = {
    {VK_INSERT,L"INSERT"},{VK_DELETE,L"DELETE"},{VK_HOME,L"HOME"},{VK_END,L"END"},{VK_PRIOR,L"PAGEUP"},{VK_NEXT,L"PAGEDOWN"},
    {VK_TAB,L"TAB"},{VK_OEM_3,L"GRAVE"},{VK_CAPITAL,L"CAPSLOCK"},{VK_SPACE,L"SPACE"},
    {VK_LEFT,L"LEFT"},{VK_UP,L"UP"},{VK_RIGHT,L"RIGHT"},{VK_DOWN,L"DOWN"},
    {VK_MBUTTON,L"MOUSE3"},{VK_XBUTTON1,L"MOUSE4"},{VK_XBUTTON2,L"MOUSE5"},
    {VK_OEM_4,L"["},{VK_OEM_6,L"]"},{VK_OEM_5,L"\\"},{VK_OEM_1,L";"},{VK_OEM_7,L"'"},
    {VK_OEM_COMMA,L","},{VK_OEM_PERIOD,L"."},{VK_OEM_2,L"/"},{VK_OEM_MINUS,L"-"},{VK_OEM_PLUS,L"="},
    {VK_NUMPAD0,L"NUM0"},{VK_NUMPAD1,L"NUM1"},{VK_NUMPAD2,L"NUM2"},{VK_NUMPAD3,L"NUM3"},{VK_NUMPAD4,L"NUM4"},
    {VK_NUMPAD5,L"NUM5"},{VK_NUMPAD6,L"NUM6"},{VK_NUMPAD7,L"NUM7"},{VK_NUMPAD8,L"NUM8"},{VK_NUMPAD9,L"NUM9"},
};
void VkName(int vk,wchar_t* out,size_t n) {
    if((vk>='A'&&vk<='Z')||(vk>='0'&&vk<='9')) { out[0]=static_cast<wchar_t>(vk); out[1]=0; return; }
    if(vk>=VK_F1 && vk<=VK_F12) { swprintf_s(out,n,L"F%d",vk-VK_F1+1); return; }
    for(const KeyName& k:kKeyNames) if(k.vk==vk) { wcscpy_s(out,n,k.name); return; }
    swprintf_s(out,n,L"VK%02X",vk);
}
int VkFromName(const wchar_t* s,int fallback) {
    if(!s||!s[0]) return fallback;
    if(!s[1]) { wchar_t c=s[0]; if(c>=L'a'&&c<=L'z') c=static_cast<wchar_t>(c-L'a'+L'A'); if((c>=L'A'&&c<=L'Z')||(c>=L'0'&&c<=L'9')) return static_cast<int>(c); }
    if((s[0]==L'F'||s[0]==L'f') && s[1]) { const int f=_wtoi(s+1); if(f>=1&&f<=12) return VK_F1+f-1; }
    for(const KeyName& k:kKeyNames) if(_wcsicmp(k.name,s)==0) return k.vk;
    if((s[0]==L'V'||s[0]==L'v')&&(s[1]==L'K'||s[1]==L'k')) { const int v=static_cast<int>(wcstol(s+2,nullptr,16)); if(v>0&&v<255) return v; }
    return fallback;
}
bool IniPath(std::wstring& ini) { std::wstring d; if(!EmoteDir(d)) return false; ini=d+L"emotes.ini"; return true; }
void LoadKeyConfig() {
    std::wstring ini; if(!IniPath(ini)) return;
    InterlockedExchange(&g_followOrbit,GetPrivateProfileIntW(L"geral",L"giro_camera_emote",1,ini.c_str())!=0);
    g_pauseMenu=GetPrivateProfileIntW(L"geral",L"pausar_menu",1,ini.c_str())!=0;
    wchar_t v[32]={};
    GetPrivateProfileStringW(L"geral",L"idioma",L"en",v,32,ini.c_str());
    uiLanguage=_wcsicmp(v,L"pt")==0?1:_wcsicmp(v,L"es")==0?2:0;
    GetPrivateProfileStringW(L"geral",L"tecla_menu",L"INSERT",v,32,ini.c_str()); g_vkMenu=VkFromName(v,VK_INSERT);
    GetPrivateProfileStringW(L"geral",L"tecla_roleta",L"B",v,32,ini.c_str()); g_vkRoulette=VkFromName(v,'B');
}
void SaveIniValue(const wchar_t* key,const wchar_t* value) {
    std::wstring ini; if(!IniPath(ini)) return;
    WritePrivateProfileStringW(L"geral",key,value,ini.c_str());
}

// ---------- slots.ini / biblioteca (a partir da UI) ----------
std::string ToUtf8(const std::wstring& w) {
    if(w.empty()) return std::string();
    const int n=WideCharToMultiByte(CP_UTF8,0,w.c_str(),static_cast<int>(w.size()),nullptr,0,nullptr,nullptr);
    std::string s(static_cast<size_t>(n>0?n:0),'\0');
    if(n>0) WideCharToMultiByte(CP_UTF8,0,w.c_str(),static_cast<int>(w.size()),&s[0],n,nullptr,nullptr);
    return s;
}
void SaveSlotsIni() {
    std::wstring dir; if(!EmoteDir(dir)) return;
    const std::wstring ini=dir+L"slots.ini";
    EnterCriticalSection(&g_libLock);
    for(int i=0;i<kSlots;i++) {
        wchar_t key[8]; swprintf_s(key,L"%d",i+1);
        const LONG idx=g_slot[i];
        WritePrivateProfileStringW(L"slots",key,(idx>=0&&idx<g_libCount)?g_lib[idx].name.c_str():L"",ini.c_str());
    }
    LeaveCriticalSection(&g_libLock);
}
void SetStatus(const char* msg) { strcpy_s(g_uiStatus,msg); }
void AssignSlot(int slot,int lib) {
    if(slot<0||slot>=kSlots||lib<0) return;
    if(!EnsureLoaded(lib)) { SetStatus(Tr("Could not load this FCV. Check the log.","Esse FCV nao pode ser carregado (veja o log).","No se pudo cargar este FCV. Consulta el registro.")); return; }
    InterlockedExchange(&g_slot[slot],lib);
    SaveSlotsIni();
    char b[160]; _snprintf_s(b,sizeof(b),_TRUNCATE,Tr("Slot %d now plays %s","Slot %d agora toca: %s","Casilla %d asignada a %s"),slot+1,g_lib[lib].utf8.c_str()); SetStatus(b);
}
void ClearSlot(int slot) {
    if(slot<0||slot>=kSlots) return;
    InterlockedExchange(&g_slot[slot],-1);
    SaveSlotsIni();
    char b[64]; sprintf_s(b,Tr("Slot %d cleared.","Slot %d esvaziado.","Casilla %d vacía."),slot+1); SetStatus(b);
}
std::string Pretty(const std::string& s) {          // tira ".fcv" e o numero inicial "3_"
    std::string r=s;
    if(r.size()>4 && _stricmp(r.c_str()+r.size()-4,".fcv")==0) r.resize(r.size()-4);
    size_t i=0; while(i<r.size() && r[i]>='0' && r[i]<='9') i++;
    if(i>0 && i<r.size() && (r[i]=='_'||r[i]==' '||r[i]=='-')) r=r.substr(i+1);
    for(char& c:r) if(c=='_') c=' ';
    return r;
}
bool MatchNoCase(const std::string& hay,const char* needle) {
    if(!needle||!needle[0]) return true;
    std::string h=hay, n=needle;
    for(char& c:h) if(c>='A'&&c<='Z') c=static_cast<char>(c-'A'+'a');
    for(char& c:n) if(c>='A'&&c<='Z') c=static_cast<char>(c-'A'+'a');
    return h.find(n)!=std::string::npos;
}

// ---------- mensagens (so para digitar na barra de busca) ----------
LRESULT CALLBACK GetMsgProc(int code,WPARAM wp,LPARAM lp) {
    if(code>=0 && wp==PM_REMOVE && lp && g_menuOpen) {
        MSG* m = reinterpret_cast<MSG*>(lp);
        if(m->message==WM_CHAR) {
            const LONG h=g_charHead;
            if(h-g_charTail<64) { g_chars[h&63]=static_cast<WCHAR>(m->wParam); MemoryBarrier(); g_charHead=h+1; }
            m->message=WM_NULL;
        }
    }
    return CallNextHookEx(nullptr,code,wp,lp);
}

bool RealDown(int vk) { return (GetAsyncKeyState(vk)&0x8000)!=0; }   // GetAsyncKeyState DESTA dll = original (nao passa pela IAT do jogo)

// ---------- entrada do ImGui ----------
struct KeyMapEntry { int vk; ImGuiKey key; };
const KeyMapEntry kImKeys[] = {
    {VK_BACK,ImGuiKey_Backspace},{VK_DELETE,ImGuiKey_Delete},{VK_LEFT,ImGuiKey_LeftArrow},{VK_RIGHT,ImGuiKey_RightArrow},
    {VK_UP,ImGuiKey_UpArrow},{VK_DOWN,ImGuiKey_DownArrow},{VK_HOME,ImGuiKey_Home},{VK_END,ImGuiKey_End},
    {VK_RETURN,ImGuiKey_Enter},{VK_ESCAPE,ImGuiKey_Escape},{VK_PRIOR,ImGuiKey_PageUp},{VK_NEXT,ImGuiKey_PageDown},
    {'A',ImGuiKey_A},{'C',ImGuiKey_C},{'V',ImGuiKey_V},{'X',ImGuiKey_X},
};
bool g_imKeyDown[sizeof(kImKeys)/sizeof(kImKeys[0])] = {};
bool g_imCtrl=false, g_imShift=false;
float g_vx=0.f, g_vy=0.f;
bool g_prevL=false, g_prevR=false;

void FeedInput(float W,float H) {
    ImGuiIO& io = ImGui::GetIO();
    if(g_resetCursor) { g_vx=W*0.5f; g_vy=H*0.5f; g_resetCursor=false; InterlockedExchange(&g_dMouseX,0); InterlockedExchange(&g_dMouseY,0); InterlockedExchange(&g_dWheel,0); }
    bool left=RealDown(VK_LBUTTON), right=RealDown(VK_RBUTTON);
    float wheel=0.f;
    if(g_haveDiMouse) {
        g_vx+=static_cast<float>(InterlockedExchange(&g_dMouseX,0));
        g_vy+=static_cast<float>(InterlockedExchange(&g_dMouseY,0));
        wheel=static_cast<float>(InterlockedExchange(&g_dWheel,0))/120.f;
        const LONG b=g_dBtn; if(b&1) left=true; if(b&2) right=true;
    } else {
        POINT p{}; RECT rc{};
        if(GetCursorPos(&p) && ScreenToClient(g_hwnd,&p) && GetClientRect(g_hwnd,&rc) && rc.right>0 && rc.bottom>0) {
            g_vx=static_cast<float>(p.x)*W/static_cast<float>(rc.right);
            g_vy=static_cast<float>(p.y)*H/static_cast<float>(rc.bottom);
        }
    }
    if(g_vx<0) g_vx=0; if(g_vy<0) g_vy=0; if(g_vx>W-1) g_vx=W-1; if(g_vy>H-1) g_vy=H-1;
    io.AddMousePosEvent(g_vx,g_vy);
    if(left!=g_prevL) { io.AddMouseButtonEvent(0,left); g_prevL=left; }
    if(right!=g_prevR) { io.AddMouseButtonEvent(1,right); g_prevR=right; }
    if(wheel!=0.f) io.AddMouseWheelEvent(0.f,wheel);
    const bool ctrl=RealDown(VK_CONTROL), shift=RealDown(VK_SHIFT);
    if(ctrl!=g_imCtrl) { io.AddKeyEvent(ImGuiMod_Ctrl,ctrl); g_imCtrl=ctrl; }
    if(shift!=g_imShift) { io.AddKeyEvent(ImGuiMod_Shift,shift); g_imShift=shift; }
    for(size_t i=0;i<sizeof(kImKeys)/sizeof(kImKeys[0]);i++) {
        const bool d=RealDown(kImKeys[i].vk);
        if(d!=g_imKeyDown[i]) { io.AddKeyEvent(kImKeys[i].key,d); g_imKeyDown[i]=d; }
    }
    while(g_charTail!=g_charHead) { io.AddInputCharacterUTF16(g_chars[g_charTail&63]); MemoryBarrier(); g_charTail++; }
    io.MouseDrawCursor=true;
}

// ---------- janelas ----------
ImGuiID hoveredOption=0, previousOption=0;
bool UiOption(bool activated) {
    if(ImGui::IsItemHovered()) hoveredOption=ImGui::GetItemID();
    if(activated) QueueUiCue(UiConfirm);
    return activated;
}
#include "appearance.inl"
void KeyRow(const char* label,int* vk,int id,const wchar_t* iniKey) {
    wchar_t n[24]; VkName(*vk,n,24);
    char u[64]; WideCharToMultiByte(CP_UTF8,0,n,-1,u,sizeof(u),nullptr,nullptr);
    ImGui::Text("%s: %s",label,u);
    ImGui::SameLine();
    char btn[64]; sprintf_s(btn,"%s##k%d",g_capturing==id?Tr("Press a key","Pressione uma tecla","Pulsa una tecla"):Tr("Change","Mudar","Cambiar"),id);
    if(Action(btn)) { g_capturing=(g_capturing==id)?0:id; g_captureArmed=false; }
    if(g_capturing==id) {
        bool any=false;
        for(int k=3;k<255;k++) { if(k==VK_LBUTTON||k==VK_RBUTTON||k==VK_SHIFT||k==VK_CONTROL||k==VK_MENU||k==VK_LSHIFT||k==VK_RSHIFT||k==VK_LCONTROL||k==VK_RCONTROL||k==VK_LMENU||k==VK_RMENU) continue; if(RealDown(k)) { any=true; if(g_captureArmed) {
            if(k==VK_ESCAPE) { g_capturing=0; return; }
            QueueUiCue(UiConfirm); *vk=k; wchar_t nn[24]; VkName(k,nn,24); SaveIniValue(iniKey,nn); g_capturing=0; SetStatus(Tr("Key binding saved.","Tecla salva em emotes.ini.","Tecla guardada.")); return; } } }
        if(!any) g_captureArmed=true;
    }
}

void DrawSlotsTab(IDirect3DDevice9* dev) {
    static int selSlot=0, selLib=-1;
    static char filter[128]="";
    EnterCriticalSection(&g_libLock);
    float room=ImGui::GetContentRegionAvail().x;
    ImGui::BeginChild("slots",ImVec2(room*.41f,0),ImGuiChildFlags_AlwaysUseWindowPadding);
    Section(Tr("My wheel","Minha roleta","Mi rueda"));
    float tile=(ImGui::GetContentRegionAvail().x-2*ImGui::GetStyle().ItemSpacing.x)/3;
    for(int i=0;i<kSlots;++i) {
        if(i%3) ImGui::SameLine();
        ImGui::PushID(i);
        int idx=g_slot[i];
        char number[8]; sprintf_s(number,"%d",i+1);
        bool filled=idx>=0 && idx<g_libCount;
        if(Card("slot",number,selSlot==i,ImVec2(tile,64))) { selSlot=i; selLib=idx; }
        auto a=ImGui::GetItemRectMin(),b=ImGui::GetItemRectMax();
        if(filled) {
            const auto& icon=IconFor(dev,idx);
            if(icon.image) {
                float half=(std::min)(21.f,tile*.23f);
                float x=half*(std::min)(1.f,icon.aspect), y=half*(std::min)(1.f,1.f/icon.aspect);
                ImVec2 m(a.x+tile*.65f,a.y+32);
                ImGui::GetWindowDrawList()->AddImage(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(icon.image)),ImVec2(m.x-x,m.y-y),ImVec2(m.x+x,m.y+y));
            } else {
                auto name=Pretty(g_lib[idx].utf8);
                CardLabel(name.c_str(),ImVec2(a.x+30,a.y),ImVec2(b.x-3,b.y));
            }
            if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s",Pretty(g_lib[idx].utf8).c_str());
        }
        ImGui::PopID();
    }
    int assigned=g_slot[selSlot];
    ImGui::TextWrapped(Tr("Slot %d   %s","Slot %d   %s","Casilla %d   %s"),selSlot+1,assigned>=0&&assigned<g_libCount?Pretty(g_lib[assigned].utf8).c_str():Tr("Empty","Vazio","Vacío"));
    ImGui::Separator();
    if(Action(Tr("Clear slot","Limpar slot","Vaciar casilla"))) ClearSlot(selSlot);
    if(ImGui::GetContentRegionAvail().x>230) ImGui::SameLine();
    if(Action(Tr("Stop emote","Voltar ao Idle","Detener emote"))) InterlockedExchange(&g_cmd,CMD_RESTORE);
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("lib",ImVec2(0,0),ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::Text(Tr("Library (%d)","Biblioteca: %d animacao(oes)","Biblioteca (%d)"),g_libCount);
    ImGui::SameLine();
    if(Action(Tr("Refresh folder","Atualizar pasta","Actualizar carpeta"))) { ScanFolder(); SetStatus(Tr("Folder refreshed.","Pasta recarregada.","Carpeta actualizada.")); }
    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##busca",Tr("Search by name...","Pesquisar pelo nome...","Buscar por nombre..."),filter,sizeof(filter));
    UiOption(false);
    ImGui::BeginChild("lista",ImVec2(0,-ImGui::GetFrameHeightWithSpacing()*6.1f),ImGuiChildFlags_None);
    for(int i=0;i<g_libCount;i++) {
        if(!MatchNoCase(g_lib[i].utf8,filter)) continue;
        char lab[330]; sprintf_s(lab,"%s##l%d",g_lib[i].utf8.c_str(),i);
        if(Card(lab,Pretty(g_lib[i].utf8).c_str(),selLib==i,ImVec2(ImGui::GetContentRegionAvail().x,30),true)) {
            selLib=i;
            if(ImGui::IsMouseDoubleClicked(0)) AssignSlot(selSlot,i);
        }
    }
    ImGui::EndChild();
    ImGui::BeginDisabled(selLib<0 || selLib>=g_libCount);
    bool repeat=selLib>=0 && selLib<g_libCount && g_lib[selLib].repeat!=0;
    if(selLib>=0 && selLib<g_libCount) {
        const WheelIcon& icon=IconFor(dev,selLib);
        if(icon.image) {
            const float side=ImGui::GetFrameHeight()*1.45f;
            ImGui::Image(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(icon.image)),
                         ImVec2(side*(std::min)(1.f,icon.aspect),side*(std::min)(1.f,1.f/icon.aspect)));
            ImGui::SameLine();
        }
        ImGui::TextUnformatted(Pretty(g_lib[selLib].utf8).c_str());
    }
    if(Switch(Tr("Loop emote","Repetir em loop","Repetir en bucle"),&repeat) && selLib>=0 && selLib<g_libCount) {
        std::wstring dir;
        if(EmoteDir(dir) && WritePrivateProfileStringW(L"animacao",L"loop",repeat?L"1":L"0",
                (dir+g_lib[selLib].name+L".ini").c_str())) {
            InterlockedExchange(&g_lib[selLib].repeat,repeat?1:0);
            SetStatus(repeat?Tr("Loop enabled.","Loop salvo para este emote.","Bucle activado."):Tr("Play once enabled.","Tocar uma vez: salvo para este emote.","Reproducción única activada."));
        } else SetStatus(Tr("Could not save to the RE4Emotes folder.","Falha ao salvar a preferencia na pasta RE4Emotes.","No se pudo guardar en la carpeta RE4Emotes."));
    }
    bool moving=selLib>=0 && selLib<g_libCount && g_lib[selLib].mobile;
    if(Switch(Tr("Allow WASD movement","Permitir movimento com WASD","Permitir movimiento con WASD"),&moving) && selLib>=0 && selLib<g_libCount) {
        std::wstring dir;
        if(EmoteDir(dir) && WritePrivateProfileStringW(L"animacao",L"movimento",moving?L"1":L"0",(dir+g_lib[selLib].name+L".ini").c_str()))
            InterlockedExchange(&g_lib[selLib].mobile,moving);
        else SetStatus(Tr("Could not save movement setting.","Falha ao salvar movimento.","No se pudo guardar el movimiento."));
    }
    char abtn[64]; sprintf_s(abtn,Tr("Assign to slot %d","Atribuir ao slot %d","Asignar a la casilla %d"),selSlot+1);
    if(Action(abtn)) { if(selLib>=0) AssignSlot(selSlot,selLib); else SetStatus(Tr("Select an emote from the list.","Escolha uma animacao na lista.","Selecciona un emote de la lista.")); }
    ImGui::SameLine();
    if(Action(Tr("Play now","Tocar agora","Reproducir"))) {
        if(selLib>=0 && EnsureLoaded(selLib)) InterlockedExchange(&g_cmd,1000+selLib); else SetStatus(Tr("Select a valid emote.","Escolha uma animacao valida.","Selecciona un emote válido."));
    }
    ImGui::EndDisabled();
    ImGui::EndChild();
    LeaveCriticalSection(&g_libLock);
}

void DrawConfigTab() {
    const char* langs[]={"English","Português","Español"};
    if(ImGui::Combo(Tr("Language###lang","Idioma###lang","Idioma###lang"),&uiLanguage,langs,3)) {
        SaveIniValue(L"idioma",uiLanguage==1?L"pt":uiLanguage==2?L"es":L"en");
        SetStatus("");
        QueueUiCue(UiConfirm);
    }
    Section(Tr("Gameplay","Partida","Partida"));
    int speed=static_cast<int>(InterlockedCompareExchange(&g_travelPercent,0,0));
    if(ImGui::SliderInt(Tr("WASD movement speed","Velocidade de movimento WASD","Velocidad de movimiento WASD"),
                        &speed,kTravelMin,kTravelMax,"%d%%",ImGuiSliderFlags_AlwaysClamp)) {
        InterlockedExchange(&g_travelPercent,speed);
    }
    if(ImGui::IsItemDeactivatedAfterEdit()) {
        wchar_t value[12];
        swprintf_s(value,L"%d",speed);
        SaveIniValue(L"velocidade_movimento",value);
        QueueUiCue(UiConfirm);
    }
    bool followOrbit=g_followOrbit!=0;
    if(Switch(Tr("Turn Leon with the camera during WASD emotes","Girar Leon com a câmera nos emotes com WASD","Girar a Leon con la cámara en emotes con WASD"),&followOrbit)) {
        InterlockedExchange(&g_followOrbit,followOrbit?1:0);
        SaveIniValue(L"giro_camera_emote",followOrbit?L"1":L"0");
    }
    if(Switch(Tr("Pause gameplay while the menu is open","Pausar a partida ao abrir o menu","Pausar la partida al abrir el menú"),&g_pauseMenu)) SaveIniValue(L"pausar_menu",g_pauseMenu?L"1":L"0");
    ImGui::Spacing(); Section(Tr("Audio and shortcuts","Áudio e atalhos","Audio y atajos"));
    int volume=static_cast<int>(g_volume);
    if(ImGui::SliderInt(Tr("Emote volume","Volume dos emotes","Volumen de emotes"),&volume,0,100,"%d%%"))
        InterlockedExchange(&g_volume,volume);
    UiOption(ImGui::IsItemDeactivatedAfterEdit());
    if(ImGui::IsItemDeactivatedAfterEdit()) {
        wchar_t value[8];
        swprintf_s(value,L"%d",volume);
        SaveIniValue(L"volume_emotes",value);
    }
    if(Action(Tr("Reload icons","Recarregar icones","Recargar iconos"))) ClearIcons();
    KeyRow(Tr("Toggle menu","Abrir/fechar o menu","Abrir/cerrar el menú"),&g_vkMenu,1,L"tecla_menu");
    KeyRow(Tr("Hold to open the wheel","Segurar para abrir a roleta","Mantener para abrir la rueda"),&g_vkRoulette,2,L"tecla_roleta");
    ImGui::Separator();
    Section(Tr("Game controls","Controles da partida","Controles de la partida"));
    bool b=g_blockInput!=0;
    if(Switch(Tr("Block game input while the menu or wheel is open","Bloquear teclado e mouse do jogo com o menu/roleta aberto","Bloquear controles al abrir el menú o la rueda"),&b)) {
        g_blockInput=b?1:0; SaveIniValue(L"bloquear_input",b?L"1":L"0");
        SetStatus(b&&!g_inputHooksOn?Tr("Saved. Restart the game to enable input blocking.","Salvo. Reinicie o jogo para ativar o bloqueio.","Guardado. Reinicia el juego para activar el bloqueo."):Tr("Saved.","Salvo.","Guardado."));
    }
    bool a=g_anyState;
    if(Switch(Tr("Allow emotes in any game state (experimental)","Tocar emotes em qualquer estado do jogo (experimental)","Permitir emotes en cualquier estado (experimental)"),&a)) {
        g_anyState=a; SaveIniValue(L"estado",a?L"qualquer":L"idle"); SetStatus(Tr("Saved.","Salvo.","Guardado."));
    }
    ImGui::Separator();
    if(Action(Tr("Reload folder and slots","Recarregar pasta e slots.ini","Recargar carpeta y casillas"))) { ScanFolder(); LoadSlots(); SetStatus(Tr("Folder and slots reloaded.","Pasta e slots recarregados.","Carpeta y casillas actualizadas.")); }
    if(g_capturing) ImGui::TextDisabled(Tr("Press Esc to cancel rebinding.","Esc cancela a troca de tecla.","Pulsa Esc para cancelar el cambio."));
}

#include "menu_footer.inl"

bool previousMenuFrame=false;
void DrawMenu(IDirect3DDevice9* dev,float W,float H) {
    static bool settings=false;
    static int lastFrame=-10;
    static float opacity=0;
    int frame=ImGui::GetFrameCount();
    if(frame!=lastFrame+1 || !previousMenuFrame) opacity=0;
    lastFrame=frame;
    opacity=Approach(opacity,1);
    ImVec2 size((std::min)(990.f,W-30),(std::min)(650.f,H-30));
    ImGui::SetNextWindowSize(size);
    ImGui::SetNextWindowPos(ImVec2(W*.5f,H*.5f+6*(1-opacity)),ImGuiCond_Always,ImVec2(.5f,.5f));
    bool open=true;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha,(std::max)(.12f,opacity));
    if(ImGui::Begin("RE4 Emotes",nullptr,ImGuiWindowFlags_NoDecoration)) {
        auto a=ImGui::GetWindowPos(); auto* bg=ImGui::GetBackgroundDrawList();
        for(int i=4;i>0;--i) bg->AddRectFilled(ImVec2(a.x-i*2,a.y-i+4),ImVec2(a.x+size.x+i*2,a.y+size.y+i*2+4),IM_COL32(0,0,0,int(10*opacity)),22+i);
        ImGui::PushFont(nullptr,27); ImGui::TextUnformatted("Emotes"); ImGui::PopFont();
        ImGui::SameLine(135);
        if(Card("navslots",Tr("Wheel","Roleta","Rueda"),!settings,ImVec2(92,34))) settings=false;
        ImGui::SameLine();
        if(Card("navconfig",Tr("Settings","Configurações","Ajustes"),settings,ImVec2(142,34))) settings=true;
        ImGui::SameLine(ImGui::GetWindowWidth()-85);
        if(ImGui::Button(Tr("Close","Fechar","Cerrar"))) open=false;
        ImGui::Separator();
        DrawMenuBody(dev,settings);
    }
    ImGui::End(); ImGui::PopStyleVar();
    if(!open || (g_capturing==0 && ImGui::IsKeyPressed(ImGuiKey_Escape,false))) g_menuOpen=0;
}

void DrawRoulette(IDirect3DDevice9* dev,float W,float H) {
    ImDrawList* dl=ImGui::GetForegroundDrawList();
    const ImVec2 c(W*0.5f,H*0.5f);
    const float s=(std::min)(W,H)/1080.f;
    const float rIn=120.f*s, rOut=310.f*s, dead=70.f*s;
    const float PI2=6.28318530718f, PI=3.14159265359f;
    dl->AddRectFilled(ImVec2(0,0),ImVec2(W,H),IM_COL32(0,0,0,120));
    const ImVec2 m=ImGui::GetIO().MousePos;
    const float dx=m.x-c.x, dy=m.y-c.y;
    int sel=-1;
    if(sqrtf(dx*dx+dy*dy)>dead) {
        float a=atan2f(dy,dx)+PI*0.5f+PI/static_cast<float>(kSlots);
        while(a<0) a+=PI2; while(a>=PI2) a-=PI2;
        sel=static_cast<int>(a/(PI2/static_cast<float>(kSlots)));
        if(sel>=kSlots) sel=kSlots-1;
    }
    if(sel>=0 && sel!=g_rouletteSel) QueueUiCue(UiHover);
    g_rouletteSel=sel;
    static float light[kSlots]={};
    const float step=PI2/static_cast<float>(kSlots), gap=0.025f;
    for(int i=0;i<kSlots;i++) {
        const LONG idx=g_slot[i];
        const bool filled=(idx>=0&&idx<g_libCount);
        const float ac=-PI*0.5f+static_cast<float>(i)*step;
        const float a0=ac-step*0.5f+gap, a1=ac+step*0.5f-gap;
        float t=light[i]=Approach(light[i],sel==i?1.f:0.f);
        float outer=rOut+(filled?7.f*s*t:0.f);
        const ImU32 col=filled?Surface(t,.91f):IM_COL32(24,34,42,80);
        const int seg=10;
        ImVec2 po[seg+1], pi[seg+1];
        for(int k=0;k<=seg;k++) { const float a=a0+(a1-a0)*static_cast<float>(k)/static_cast<float>(seg);
            po[k]=ImVec2(c.x+cosf(a)*outer,c.y+sinf(a)*outer); pi[k]=ImVec2(c.x+cosf(a)*rIn,c.y+sinf(a)*rIn); }
        for(int k=0;k<seg;k++) dl->AddQuadFilled(po[k],po[k+1],pi[k+1],pi[k],col);
        for(int k=0;k<seg;k++) dl->AddLine(po[k],po[k+1],IM_COL32(134,219,241,int(30+195*t)),(1+3*t)*s);
        const float rm=(rIn+rOut)*0.5f;
        const ImVec2 mid(c.x+cosf(ac)*rm,c.y+sinf(ac)*rm);
        if(filled) {
            const WheelIcon& icon=IconFor(dev,idx);
            if(icon.image) {
                const float radius=(48.f+16.f*t)*s;
                const float x=radius*(std::min)(1.f,icon.aspect);
                const float y=radius*(std::min)(1.f,1.f/icon.aspect);
                dl->AddImage(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(icon.image)),
                    ImVec2(mid.x-x,mid.y-y),ImVec2(mid.x+x,mid.y+y));
                continue;
            }
        }
        if(!filled) continue;
        char num[8]; sprintf_s(num,"%d",i+1);
        const ImVec2 ns=ImGui::CalcTextSize(num);
        dl->AddText(ImVec2(mid.x-ns.x*0.5f,mid.y-ns.y-6.f*s),IM_COL32(255,255,255,200),num);
        std::string nm=filled?Pretty(g_lib[idx].utf8):std::string(Tr("(empty)","(vazio)","(vacío)"));
        if(nm.size()>18) nm=nm.substr(0,17)+"~";
        const ImVec2 ts=ImGui::CalcTextSize(nm.c_str());
        dl->AddText(ImVec2(mid.x-ts.x*0.5f,mid.y+2.f*s),filled?IM_COL32(255,255,255,255):IM_COL32(150,150,150,200),nm.c_str());
    }
    dl->AddCircleFilled(c,rIn-8*s,IM_COL32(13,20,28,233),64);
    dl->AddCircle(c,rIn-8*s,IM_COL32(112,162,182,80),64,1.5f*s);
    std::string selection;
    if(sel>=0 && g_slot[sel]>=0) selection=Pretty(g_lib[g_slot[sel]].utf8);
    if(!selection.empty()) {
        const float width=rIn*1.52f;
        const float size=19.f*s;
        auto* font=ImGui::GetFont();
        ImVec2 extent=font->CalcTextSizeA(size,FLT_MAX,width,selection.c_str());
        dl->AddText(font,size,ImVec2(c.x-extent.x/2,c.y-extent.y/2),IM_COL32_WHITE,
                    selection.c_str(),nullptr,width);
    }
    const char* hint = Tr("Release in the center to cancel","Solte no centro para cancelar","Suelta en el centro para cancelar");
    const ImVec2 hs=ImGui::CalcTextSize(hint);
    dl->AddText(ImVec2(c.x-hs.x*0.5f,c.y+rOut+16.f*s),IM_COL32(255,255,255,200),hint);
}

// ---------- teclas de atalho do overlay ----------
void HandleHotkeys(bool focused) {
    static bool pm=false, pr=false, pe=false;
    const bool dm=focused&&RealDown(g_vkMenu);
    const bool dr=focused&&RealDown(g_vkRoulette);
    const bool de=focused&&RealDown(VK_ESCAPE);
    if(g_travel && ((dm&&!pm&&!TravelKey(g_vkMenu)) || (dr&&!pr&&!TravelKey(g_vkRoulette)))) {
        InterlockedExchange(&g_cmd,CMD_RESTORE);
        return;
    }
    if(g_capturing==0) {
        if(dm&&!pm && !(g_travel && TravelKey(g_vkMenu)) && !g_rouletteOpen) {
            g_menuOpen=!g_menuOpen;
            if(g_menuOpen) { g_resetCursor=true; SetStatus(""); }
        }
        if(!g_menuOpen) {
            if(dr&&!pr && !(g_travel && TravelKey(g_vkRoulette)) && !g_rouletteOpen) { g_rouletteOpen=1; g_resetCursor=true; g_rouletteSel=-1; }
            if(g_rouletteOpen) {
                if(de&&!pe) { g_rouletteOpen=0; }                                   // Esc cancela
                else if(!dr&&pr) {                                                  // soltou: toca o escolhido
                    const int s=g_rouletteSel;
                    g_rouletteOpen=0;
                    if(s>=0&&s<kSlots&&g_slot[s]>=0) InterlockedExchange(&g_cmd,static_cast<LONG>(s+1));
                }
            }
        }
    }
    pm=dm; pr=dr; pe=de;
}

bool OverlayInit(IDirect3DDevice9* dev) {
    D3DDEVICE_CREATION_PARAMETERS cp{};
    if(FAILED(dev->GetCreationParameters(&cp)) || !cp.hFocusWindow) return false;
    g_hwnd=cp.hFocusWindow;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io=ImGui::GetIO();
    io.IniFilename=nullptr; io.LogFilename=nullptr;
    io.ConfigFlags|=ImGuiConfigFlags_NoMouseCursorChange;
    ImGui::StyleColorsDark();
    ApplyAppearance();
    ImFont* f=nullptr;
    if(GetFileAttributesW(L"C:\\Windows\\Fonts\\segoeui.ttf")!=INVALID_FILE_ATTRIBUTES)
        f=io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf",18.0f);
    if(!f) io.Fonts->AddFontDefault();
    if(!ImGui_ImplDX9_Init(dev)) return false;
    LoadKeyConfig();
    const DWORD tid=GetWindowThreadProcessId(g_hwnd,nullptr);
    g_msgHook=SetWindowsHookExW(WH_GETMESSAGE,GetMsgProc,g_self,tid);
    Log("[UI] overlay iniciado (janela=%p, mensagens=%s, menu=%d roleta=%d)",static_cast<void*>(g_hwnd),g_msgHook?"ok":"NAO",g_vkMenu,g_vkRoulette);
    return true;
}

void OverlayFrame(IDirect3DDevice9* dev) {
    if(g_imFailed) return;
    if(!g_imInit) {
        if(!OverlayInit(dev)) { g_imFailed=true; Log("[UI] falha ao iniciar o overlay"); return; }
        g_imInit=true;
    }
    const bool focused = (GetForegroundWindow()==g_hwnd);
    const bool menuWasOpen=g_menuOpen!=0;
    previousMenuFrame=menuWasOpen;
    HandleHotkeys(focused);
    if(!focused) g_menuOpen=0;
    if(focused && menuWasOpen!=(g_menuOpen!=0)) QueueUiCue(UiMenu);
    if(!g_menuOpen) previousOption=0;
    SyncPause(focused && g_menuOpen && g_pauseMenu);
    if(!g_menuOpen && !g_rouletteOpen) { g_uiBlock=0; return; }
    g_uiBlock = g_blockInput?1:0;
    IDirect3DSurface9* bb=nullptr; D3DSURFACE_DESC sd{};
    if(SUCCEEDED(dev->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&bb)) && bb) { bb->GetDesc(&sd); bb->Release(); }
    if(!sd.Width || !sd.Height) return;
    static ULONGLONG last=0;
    const ULONGLONG now=GetTickCount64();
    ImGuiIO& io=ImGui::GetIO();
    io.DisplaySize=ImVec2(static_cast<float>(sd.Width),static_cast<float>(sd.Height));
    io.DeltaTime = last? (std::max)(0.001f,(std::min)(0.25f,static_cast<float>(now-last)/1000.f)) : (1.f/60.f);
    last=now;
    FeedInput(static_cast<float>(sd.Width),static_cast<float>(sd.Height));
    ImGui_ImplDX9_NewFrame();
    ImGui::NewFrame();
    if(g_menuOpen) {
        hoveredOption=0;
        DrawMenu(dev,static_cast<float>(sd.Width),static_cast<float>(sd.Height));
        if(!g_menuOpen) QueueUiCue(UiMenu);
        else if(menuWasOpen && hoveredOption && hoveredOption!=previousOption) QueueUiCue(UiHover);
        previousOption=g_menuOpen?hoveredOption:0;
    }
    if(g_rouletteOpen) DrawRoulette(dev,static_cast<float>(sd.Width),static_cast<float>(sd.Height));
    SyncPause(g_menuOpen && g_pauseMenu);
    ImGui::Render();
    if(SUCCEEDED(dev->BeginScene())) {
        ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
        dev->EndScene();
    }
}

void SafeOverlayFrame(IDirect3DDevice9* dev) {
    __try { OverlayFrame(dev); }
    __except((g_overlayExc=static_cast<LONG>(GetExceptionCode()), EXCEPTION_EXECUTE_HANDLER)) {
        InterlockedExchange(&g_overlayDisabled,1);
        g_uiBlock=0; g_menuOpen=0; g_rouletteOpen=0;
        SyncPause(false);
        Post(EV_OVERLAY_EXC,static_cast<uint32_t>(g_overlayExc));
    }
}

HRESULT WINAPI PresentHook(IDirect3DDevice9* dev,const RECT* a,const RECT* b,HWND c,const RGNDATA* d) {
    if(!g_overlayDisabled) SafeOverlayFrame(dev);
    HRESULT hr=g_origPresent(dev,a,b,c,d);
    if(FAILED(hr)) { g_menuOpen=0; g_uiBlock=0; SyncPause(false); }
    return hr;
}
HRESULT WINAPI ResetHook(IDirect3DDevice9* dev,D3DPRESENT_PARAMETERS* p) {
    g_menuOpen=0; g_uiBlock=0; SyncPause(false);
    ClearIcons();
    if(g_imInit && !g_overlayDisabled) ImGui_ImplDX9_InvalidateDeviceObjects();
    const HRESULT hr=g_origReset(dev,p);
    if(g_imInit && !g_overlayDisabled && SUCCEEDED(hr)) ImGui_ImplDX9_CreateDeviceObjects();
    return hr;
}

bool OverlayInstall() {
    const uintptr_t pdev=Addr(kVaDevice);
    IDirect3DDevice9* dev=nullptr; void** vt=nullptr;
    for(int i=0;i<300;i++) {
        if(ReadMemory(pdev,&dev,4) && dev && ReadMemory(reinterpret_cast<uintptr_t>(dev),&vt,4) && vt) break;
        dev=nullptr; vt=nullptr; Sleep(100);
    }
    if(!dev||!vt) { Log("[UI] dispositivo D3D9 nao encontrado; overlay desativado"); return false; }
    g_origReset=reinterpret_cast<ResetFn>(vt[16]);
    g_origPresent=reinterpret_cast<PresentFn>(vt[17]);
    if(!PatchPtr(&vt[17],reinterpret_cast<void*>(&PresentHook)) || !PatchPtr(&vt[16],reinterpret_cast<void*>(&ResetHook))) {
        Log("[UI] nao foi possivel instalar o desvio do Present/Reset"); return false;
    }
    Log("[UI] desvio D3D9 instalado: dispositivo=%p Present=%p Reset=%p",static_cast<void*>(dev),reinterpret_cast<void*>(g_origPresent),reinterpret_cast<void*>(g_origReset));
    return true;
}
