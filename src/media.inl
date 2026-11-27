// Paths follow the FCV, independently of its current slot.
std::wstring MediaPath(int index, const wchar_t* folder, const wchar_t* extension) {
    std::wstring dir;
    if(!EmoteDir(dir)) return {};
    const auto& name = g_lib[index].name;
    return dir + folder + L"\\" + name.substr(0,name.find_last_of(L'.')) + extension;
}

// The worker owns the wave device. The game thread publishes only an index.
volatile LONG g_soundIndex = -1, g_soundGeneration = 0, g_modalPause = 0;
void SetActiveSound(int index) {
    InterlockedExchange(&g_soundIndex,index);
    InterlockedIncrement(&g_soundGeneration);
}
volatile LONG g_volume=35;
struct WaveFile {
    HMMIO file=nullptr;
    ~WaveFile() { if(file) mmioClose(file,0); }
};
bool ReadWave(std::wstring path,WAVEFORMATEXTENSIBLE& format,std::vector<BYTE>& samples) {
    WaveFile input;
    input.file=mmioOpenW(path.data(),nullptr,MMIO_READ | MMIO_ALLOCBUF);
    if(!input.file) return false;
    MMCKINFO riff{},fmt{},data{};
    riff.fccType=mmioFOURCC('W','A','V','E');
    fmt.ckid=mmioFOURCC('f','m','t',' ');
    data.ckid=mmioFOURCC('d','a','t','a');
    if(mmioDescend(input.file,&riff,nullptr,MMIO_FINDRIFF) ||
       mmioDescend(input.file,&fmt,&riff,MMIO_FINDCHUNK) ||
       fmt.cksize<16 || fmt.cksize==17 || fmt.cksize>sizeof(format)) return false;
    if(mmioRead(input.file,reinterpret_cast<char*>(&format),fmt.cksize)!=static_cast<LONG>(fmt.cksize) ||
       format.Format.cbSize+18u>(std::max)(18u,static_cast<unsigned>(fmt.cksize))) return false;
    if(mmioAscend(input.file,&fmt,0) || mmioSeek(input.file,riff.dwDataOffset+4,SEEK_SET)<0 ||
       mmioDescend(input.file,&data,&riff,MMIO_FINDCHUNK) || !data.cksize ||
       data.cksize>128u*1024*1024 || !format.Format.nBlockAlign ||
       data.cksize%format.Format.nBlockAlign) return false;
    samples.resize(data.cksize);
    return mmioRead(input.file,reinterpret_cast<char*>(samples.data()),data.cksize)==static_cast<LONG>(data.cksize);
}
struct EmoteAudio {
    Microsoft::WRL::ComPtr<IXAudio2> engine;
    IXAudio2MasteringVoice* master=nullptr;
    IXAudio2SourceVoice* voice=nullptr;
    std::vector<BYTE> samples;
    bool running=false;
    int level=-1;
    void CloseClip() {
        if(voice) { voice->DestroyVoice(); voice=nullptr; }
        samples.clear();
        running=false;
        level=-1;
    }
    HRESULT InitEngine() {
        if(!engine) {
            static const HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            if(FAILED(com) && com!=RPC_E_CHANGED_MODE) return com;
            HRESULT hr=XAudio2Create(engine.GetAddressOf());
            if(FAILED(hr)) return hr;
        }
        if(!master) {
            HRESULT hr=engine->CreateMasteringVoice(&master);
            if(FAILED(hr)) return hr;
        }
        return S_OK;
    }
    HRESULT Load(const std::wstring& path,bool repeat) {
        HRESULT init=InitEngine();
        if(FAILED(init)) return init;
        WAVEFORMATEXTENSIBLE format{};
        if(!ReadWave(path,format,samples)) return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        HRESULT hr=engine->CreateSourceVoice(&voice,&format.Format);
        if(FAILED(hr)) return hr;
        XAUDIO2_BUFFER buffer{};
        buffer.Flags=XAUDIO2_END_OF_STREAM;
        buffer.AudioBytes=static_cast<UINT32>(samples.size());
        buffer.pAudioData=samples.data();
        buffer.LoopCount=repeat?XAUDIO2_LOOP_INFINITE:0;
        return voice->SubmitSourceBuffer(&buffer);
    }
};
enum UiCue { UiMenu=0, UiHover=1, UiConfirm=2 };
volatile LONG g_uiCues=0;
void QueueUiCue(UiCue cue) { InterlockedOr(&g_uiCues,1L<<cue); }

struct UiClip {
    std::vector<BYTE> samples;
    WAVEFORMATEXTENSIBLE format{};
    IXAudio2SourceVoice* voice=nullptr;
    bool attempted=false;
};
void UpdateUiAudio(EmoteAudio& audio) {
    static UiClip clips[3];
    static const wchar_t* files[]={L"0000000f.wav",L"00000001.wav",L"00000011.wav"};
    const LONG events=InterlockedExchange(&g_uiCues,0);
    if(!events || FAILED(audio.InitEngine())) return;
    for(int i=0;i<3;++i) {
        if(!(events & (1L<<i))) continue;
        UiClip& clip=clips[i];
        if(!clip.attempted) {
            clip.attempted=true;
            std::wstring dir;
            if(!EmoteDir(dir) || !ReadWave(dir+L"interface\\"+files[i],clip.format,clip.samples)) {
                Log("[UI SOM] WAV ausente ou invalido: %ls",files[i]);
                continue;
            }
            HRESULT hr=audio.engine->CreateSourceVoice(&clip.voice,&clip.format.Format);
            Log("[UI SOM] %ls resultado=%08lX",files[i],static_cast<unsigned long>(hr));
        }
        if(!clip.voice) continue;
        clip.voice->Stop();
        clip.voice->FlushSourceBuffers();
        XAUDIO2_BUFFER buffer{};
        buffer.Flags=XAUDIO2_END_OF_STREAM;
        buffer.AudioBytes=static_cast<UINT32>(clip.samples.size());
        buffer.pAudioData=clip.samples.data();
        clip.voice->SetVolume(g_volume/100.f);
        if(SUCCEEDED(clip.voice->SubmitSourceBuffer(&buffer))) clip.voice->Start();
    }
}
void UpdateAudio() {
    static LONG seen=0;
    static EmoteAudio audio;
    UpdateUiAudio(audio);
    const LONG generation=InterlockedCompareExchange(&g_soundGeneration,0,0);
    if(seen!=generation) {
        seen=generation;
        audio.CloseClip();
        const LONG sound=InterlockedCompareExchange(&g_soundIndex,0,0);
        if(sound>=0) {
            const bool repeat=sound<kMaxLib;
            const LONG index=repeat?sound:sound-kMaxLib;
            const auto path=MediaPath(index,L"sons",L".wav");
            if(GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES) {
                HRESULT hr=audio.Load(path,repeat);
                Log("[SOM] %ls loop=%d (resultado=%08lX)",path.c_str(),repeat,static_cast<unsigned long>(hr));
                if(FAILED(hr)) audio.CloseClip();
            }
        }
    }
    if(!audio.voice || InterlockedCompareExchange(&g_soundGeneration,0,0)!=seen) return;
    const int volume=g_volume;
    if(volume!=audio.level && SUCCEEDED(audio.voice->SetVolume(volume/100.f))) audio.level=volume;
    const bool play=g_modalPause==0;
    if(play!=audio.running) {
        HRESULT hr=play?audio.voice->Start():audio.voice->Stop();
        if(SUCCEEDED(hr)) audio.running=play;
    }
}
