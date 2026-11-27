// Loaded on the rendering thread. WIC converts square or rectangular PNG to BGRA.
struct WheelIcon { bool checked=false; IDirect3DTexture9* image=nullptr; float aspect=1; };
WheelIcon icons[kMaxLib];
WheelIcon channelIcon;
void ClearIcons() {
    if(channelIcon.image) channelIcon.image->Release();
    channelIcon = {};
    for(auto& icon : icons) {
        if(icon.image) icon.image->Release();
        icon = {};
    }
}
HRESULT LoadIcon(IDirect3DDevice9* dev,const std::wstring& path,WheelIcon& icon) {
    using Microsoft::WRL::ComPtr;
    const HRESULT init = CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(FAILED(init) && init!=RPC_E_CHANGED_MODE) return init;
    struct Apartment { bool owned; ~Apartment(){ if(owned) CoUninitialize(); } } apartment{SUCCEEDED(init)};
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> pixels;
    HRESULT hr=CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(factory.GetAddressOf()));
    if(SUCCEEDED(hr)) hr=factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder);
    if(SUCCEEDED(hr)) hr=decoder->GetFrame(0,&frame);
    UINT w=0,h=0;
    if(SUCCEEDED(hr)) hr=frame->GetSize(&w,&h);
    if(FAILED(hr)) return hr;
    if(!w || !h || w>1024 || h>1024) return E_INVALIDARG;
    hr=factory->CreateFormatConverter(&pixels);
    if(SUCCEEDED(hr)) hr=pixels->Initialize(frame.Get(),GUID_WICPixelFormat32bppBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom);
    ComPtr<IDirect3DTexture9> texture;
    if(SUCCEEDED(hr)) hr=dev->CreateTexture(w,h,1,D3DUSAGE_DYNAMIC,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&texture,nullptr);
    D3DLOCKED_RECT lock{};
    if(SUCCEEDED(hr)) hr=texture->LockRect(0,&lock,nullptr,D3DLOCK_DISCARD);
    if(FAILED(hr)) return hr;
    hr=pixels->CopyPixels(nullptr,lock.Pitch,lock.Pitch*h,static_cast<BYTE*>(lock.pBits));
    texture->UnlockRect(0);
    if(SUCCEEDED(hr)) {
        icon.image=texture.Detach();
        icon.aspect=static_cast<float>(w)/h;
    }
    return hr;
}
WheelIcon& IconFor(IDirect3DDevice9* dev,int index) {
    auto& icon=icons[index];
    if(!icon.checked) {
        icon.checked=true;
        auto path=MediaPath(index,L"icones",L".png");
        if(GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES) {
            auto hr=LoadIcon(dev,path,icon);
            Log("[ICONE] %ls (resultado=%08lX)",path.c_str(),static_cast<unsigned long>(hr));
        }
    }
    return icon;
}
