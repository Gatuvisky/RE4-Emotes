// The 1.0.6 executable uses GLOBAL_WK::flags_STOP at +0x170. Its built-in
// menu ORs the mask below at 005A82ED. Check the complete sequence once.
constexpr uintptr_t kGlobalWorkSlot=0x00C05F3C;
constexpr DWORD kMenuStopMask=0xFFFFBFFFu;
bool NativePauseBuild() {
    constexpr BYTE expected[]={
        0xA1,0x3C,0x5F,0xC0,0x00,0x8B,0x88,0x70,0x01,0x00,0x00,
        0x89,0x0D,0xB4,0xE4,0xC4,0x00,0x81,0x88,0x70,0x01,0x00,0x00,
        0xFF,0xBF,0xFF,0xFF
    };
    BYTE actual[sizeof(expected)]{};
    return ReadMemory(Addr(0x005A82DC),actual,sizeof(actual)) &&
           !memcmp(actual,expected,sizeof(actual));
}
uintptr_t pausedWorld=0;
DWORD ownedStopBits=0;
void SyncPause(bool requested) {
    if(!requested && !pausedWorld) return;
    static const bool compatible=NativePauseBuild();
    if(!compatible) {
        static bool warned=false;
        if(!warned){ Log("[PAUSA] assinatura da pausa incompativel"); warned=true; }
        return;
    }
    uintptr_t world=0;
    if(!ReadMemory(Addr(kGlobalWorkSlot),&world,sizeof(world))) return;
    if(pausedWorld && (!requested || world!=pausedWorld)) {
        if(world==pausedWorld && ownedStopBits)
            InterlockedAnd(reinterpret_cast<volatile LONG*>(world+0x170),static_cast<LONG>(~ownedStopBits));
        pausedWorld=0;
        ownedStopBits=0;
        InterlockedExchange(&g_modalPause,0);
        Log("[PAUSA] fim");
    }
    if(!requested || pausedWorld || world<0x10000 || (world&3)) return;
    uint32_t player=0;
    if(!ReadMemory(Addr(kVaPlayerGlobal),&player,sizeof(player)) || player<0x10000) return;
    auto* flags=reinterpret_cast<volatile LONG*>(world+0x170);
    const DWORD before=static_cast<DWORD>(InterlockedOr(flags,static_cast<LONG>(kMenuStopMask)));
    ownedStopBits=kMenuStopMask & ~before;
    pausedWorld=world;
    InterlockedExchange(&g_modalPause,1);
    Log("[PAUSA] inicio nativo: anterior=%08lX bits ativados=%08lX",before,ownedStopBits);
}
