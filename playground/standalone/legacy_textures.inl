// Windows' image decoder preserves the original packed PNG/JPEG assets. No
// Blender installation or Python dependency is needed when playing the arena.
void LegacyScene::loadTextures(){
    if(!textures.empty())return;
    HRESULT init=CoInitializeEx(nullptr,COINIT_MULTITHREADED);IWICImagingFactory* factory=nullptr;
    require(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))),"Cannot initialize arena image decoder.");
    std::vector<bool> used(textureFiles.size(),false);for(const auto& m:materials)if(m.texture)used[m.texture-1]=true;
    for(size_t fileIndex=0;fileIndex<textureFiles.size();++fileIndex){
        const auto& name=textureFiles[fileIndex];
        // A file no material uses (the original scene packed an unused normal map) is neither shipped nor loaded; its slot stays 0 so indices still match.
        if(!used[fileIndex]){textures.push_back(0);continue;}
        std::string path=folder+name;wchar_t wide[MAX_PATH];MultiByteToWideChar(CP_UTF8,0,path.c_str(),-1,wide,MAX_PATH);
        IWICBitmapDecoder* decoder=nullptr;IWICBitmapFrameDecode* frame=nullptr;IWICFormatConverter* convert=nullptr;
        require(SUCCEEDED(factory->CreateDecoderFromFilename(wide,nullptr,GENERIC_READ,WICDecodeMetadataCacheOnLoad,&decoder)),"Cannot decode an arena texture.");
        require(SUCCEEDED(decoder->GetFrame(0,&frame)) && SUCCEEDED(factory->CreateFormatConverter(&convert)),"Cannot read arena image frame.");
        require(SUCCEEDED(convert->Initialize(frame,GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)),"Cannot convert arena texture.");
        UINT w=0,h=0;convert->GetSize(&w,&h);require(w>0 && h>0 && w<=8192 && h<=8192,"Invalid arena image dimensions.");
        std::vector<unsigned char> pixels(size_t(w)*h*4);require(SUCCEEDED(convert->CopyPixels(nullptr,w*4,UINT(pixels.size()),pixels.data())),"Cannot read arena pixels.");
        // WIC begins at the top; Blender UVs begin at the bottom.
        std::vector<unsigned char> flipped(pixels.size());for(unsigned y=0;y<h;++y)memcpy(flipped.data()+size_t(y)*w*4,pixels.data()+size_t(h-1-y)*w*4,size_t(w)*4);
        if(name=="texture1.png"){
            // The flame sky: blank the caption, then fade the right edge into the left so the
            // picture tiles seamlessly and the flames run unbroken around the whole horizon.
            const unsigned blend=w*3/20,tile=w-blend;
            for(unsigned y=h*7/10;y<h;++y)memset(flipped.data()+size_t(y)*w*4,0,size_t(w)*4);
            std::vector<unsigned char> seamless(size_t(tile)*h*4);
            for(unsigned y=0;y<h;++y)for(unsigned x=0;x<tile;++x)for(unsigned c=0;c<4;++c){
                float a=flipped[(size_t(y)*w+x)*4+c],b=x<blend?flipped[(size_t(y)*w+x+tile)*4+c]:a,mix=x<blend?float(x)/blend:1.f;
                seamless[(size_t(y)*tile+x)*4+c]=(unsigned char)(b+(a-b)*mix+.5f);}
            flipped.swap(seamless);w=tile;
        }
        GLuint texture;glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,name=="texture1.png"?0x812F:GL_REPEAT);
        const char* extensions=(const char*)glGetString(GL_EXTENSIONS);if(extensions && strstr(extensions,"GL_EXT_texture_filter_anisotropic"))glTexParameterf(GL_TEXTURE_2D,0x84FE,anisotropy);
        gluBuild2DMipmaps(GL_TEXTURE_2D,GL_RGBA,w,h,GL_RGBA,GL_UNSIGNED_BYTE,flipped.data());textures.push_back(texture);
        convert->Release();frame->Release();decoder->Release();
    }
    factory->Release();if(SUCCEEDED(init))CoUninitialize();glBindTexture(GL_TEXTURE_2D,0);
}
