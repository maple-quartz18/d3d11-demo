// Depth/stencil clears with no draw: Map verifies both requested and preserved planes.
static void depthClearTest(ID3D11Device *device, ID3D11DeviceContext *context) {
    struct Spec { const char *name; DXGI_FORMAT resource,view; unsigned bytes; bool stencil; };
    const Spec cases[]={
        {"D16",DXGI_FORMAT_R16_TYPELESS,DXGI_FORMAT_D16_UNORM,2,false},
        {"D32",DXGI_FORMAT_R32_TYPELESS,DXGI_FORMAT_D32_FLOAT,4,false},
        {"D32S8",DXGI_FORMAT_R32G8X24_TYPELESS,DXGI_FORMAT_D32_FLOAT_S8X24_UINT,8,true},
        {"D24S8",DXGI_FORMAT_R24G8_TYPELESS,DXGI_FORMAT_D24_UNORM_S8_UINT,4,true},
    };
    for(const auto &s:cases) {
        log(std::string("BEGIN depth-clear: ")+s.name);
        D3D11_TEXTURE2D_DESC td={};
        td.Width=16; td.Height=8; td.MipLevels=3; td.ArraySize=3;
        td.Format=s.resource; td.SampleDesc.Count=1; td.Usage=D3D11_USAGE_DEFAULT;
        td.BindFlags=D3D11_BIND_DEPTH_STENCIL;
        ComPtr<ID3D11Texture2D> texture,staging;
        check(device->CreateTexture2D(&td,nullptr,texture.GetAddressOf()),"Create depth texture");
        td.Usage=D3D11_USAGE_STAGING; td.BindFlags=0; td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        check(device->CreateTexture2D(&td,nullptr,staging.GetAddressOf()),"Create depth staging");
        float expectedDepth[9]; uint8_t expectedStencil[9];
        auto clear=[&](unsigned mip,unsigned slice,unsigned count,UINT flags,float depth,uint8_t stencil) {
            D3D11_DEPTH_STENCIL_VIEW_DESC d={};
            d.Format=s.view; d.ViewDimension=D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
            d.Texture2DArray.MipSlice=mip; d.Texture2DArray.FirstArraySlice=slice;
            d.Texture2DArray.ArraySize=count;
            ComPtr<ID3D11DepthStencilView> view;
            check(device->CreateDepthStencilView(texture.Get(),&d,view.GetAddressOf()),"CreateDSV");
            context->ClearDepthStencilView(view.Get(),flags,depth,stencil);
            for(unsigned i=slice;i<slice+count;++i) {
                unsigned sub=D3D11CalcSubresource(mip,i,3);
                if(flags&D3D11_CLEAR_DEPTH) expectedDepth[sub]=std::clamp(depth,0.0f,1.0f);
                if(flags&D3D11_CLEAR_STENCIL) expectedStencil[sub]=stencil;
            }
        };
        for(unsigned slice=0;slice<3;++slice) for(unsigned mip=0;mip<3;++mip)
            clear(mip,slice,1,D3D11_CLEAR_DEPTH|(s.stencil ? D3D11_CLEAR_STENCIL : 0),
                  0.125f*float(mip+slice+1),uint8_t(31+slice*41+mip*7));
        auto verify=[&](const char *phase) {
            context->CopyResource(staging.Get(),texture.Get());
            size_t pixels=0, mismatches=0;
            for(unsigned sub=0;sub<9;++sub) {
                D3D11_MAPPED_SUBRESOURCE mapped={};
                check(context->Map(staging.Get(),sub,D3D11_MAP_READ,0,&mapped),"Map depth readback");
                unsigned w=16>>(sub%3),h=8>>(sub%3);
                for(unsigned y=0;y<h;++y) for(unsigned x=0;x<w;++x) {
                    const uint8_t *p=(const uint8_t *)mapped.pData+y*mapped.RowPitch+x*s.bytes;
                    float depth;
                    if(s.view==DXGI_FORMAT_D16_UNORM) {
                        uint16_t v; memcpy(&v,p,2); depth=float(v)/65535.0f;
                    } else if(s.view==DXGI_FORMAT_D24_UNORM_S8_UINT) {
                        uint32_t v; memcpy(&v,p,4); depth=float(v&0xffffff)/16777215.0f;
                    } else memcpy(&depth,p,4);
                    mismatches+=!std::isfinite(depth) || std::abs(depth-expectedDepth[sub])>0.00003f;
                    if(s.stencil) mismatches+=p[s.bytes==8 ? 4 : 3]!=expectedStencil[sub];
                    ++pixels;
                }
                context->Unmap(staging.Get(),sub);
            }
            if(mismatches) throw std::runtime_error(std::string("FAIL depth-clear: ")+s.name+
                                " phase="+phase+" mismatches="+std::to_string(mismatches));
            log(std::string("PASS depth-clear: ")+s.name+" "+phase+" pixels="+std::to_string(pixels));
        };
        verify("initial");
        clear(1,1,2,D3D11_CLEAR_DEPTH,0.875f,0);
        verify("depth-only preserves stencil and other mip/slices");
        if(s.stencil) {
            clear(2,0,2,D3D11_CLEAR_STENCIL,0,239);
            verify("stencil-only preserves depth and other mip/slices");
        }
        clear(0,0,3,D3D11_CLEAR_DEPTH,-0.5f,0);
        clear(0,1,1,D3D11_CLEAR_DEPTH,1.5f,0);
        verify("clamped-depth");
    }
}
