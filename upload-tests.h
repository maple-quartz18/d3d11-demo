// End-to-end UpdateSubresource tests. CPU pointers are overwritten immediately
// after each API call to verify that the recorder snapshots the upload payload.
static size_t verifyUploadedTexture(ID3D11DeviceContext *context, const CopyTextureSpec &s,
                                    CopyTextureData &staging,
                                    const std::vector<std::vector<uint8_t>> &expected) {
    size_t checked=0;
    for(unsigned sub=0;sub<expected.size();++sub) {
        D3D11_MAPPED_SUBRESOURCE mapped={};
        check(context->Map(staging.resource.Get(),sub,D3D11_MAP_READ,0,&mapped),"Map(upload texture)");
        unsigned mip=sub%staging.mips, pitch=copyTestPitch(s,mip), rows=copyTestRows(s,mip);
        size_t mismatches=0;
        for(unsigned z=0;z<copyTestDepth(s,mip);++z)
            for(unsigned row=0;row<rows;++row) {
                const uint8_t *gpu=(const uint8_t *)mapped.pData+size_t(z)*mapped.DepthPitch+
                                   size_t(row)*mapped.RowPitch;
                const uint8_t *cpu=expected[sub].data()+(size_t(z)*rows+row)*pitch;
                for(unsigned b=0;b<pitch;++b) mismatches+=gpu[b]!=cpu[b];
                checked+=pitch;
            }
        context->Unmap(staging.resource.Get(),sub);
        if(mismatches)
            throw std::runtime_error(std::string("FAIL upload: ")+s.name+
                                     " subresource="+std::to_string(sub)+
                                     " mismatched bytes="+std::to_string(mismatches));
    }
    return checked;
}

static void uploadTest(ID3D11Device *device, ID3D11DeviceContext *context) {
    const CopyTextureSpec cases[]={
        {"2D array RGBA8",2,3,5,DXGI_FORMAT_R8G8B8A8_UNORM,1,4,false},
        {"cube array RGBA8 (12 faces)",2,12,5,DXGI_FORMAT_R8G8B8A8_UNORM,1,4,true},
        {"1D array R8",1,3,5,DXGI_FORMAT_R8_UNORM,1,1,false},
        {"3D RGBA8",3,1,5,DXGI_FORMAT_R8G8B8A8_UNORM,1,4,false},
        {"2D BGRA8 sRGB",2,1,5,DXGI_FORMAT_B8G8R8A8_UNORM_SRGB,1,4,false},
        {"2D A8 (Unity startup format)",2,1,5,DXGI_FORMAT_A8_UNORM,1,1,false},
        {"3D A8 (Unity startup format)",3,1,5,DXGI_FORMAT_A8_UNORM,1,1,false},
        {"2D RGBA16 float",2,1,5,DXGI_FORMAT_R16G16B16A16_FLOAT,1,8,false},
        {"2D array BC1",2,2,5,DXGI_FORMAT_BC1_UNORM,4,8,false},
        {"cube BC3 (6 faces)",2,6,5,DXGI_FORMAT_BC3_UNORM,4,16,true},
    };
    for(const auto &s:cases) {
        log(std::string("BEGIN upload: ")+s.name);
        auto dest=makeCopyTestTexture(device,s,5,D3D11_USAGE_DEFAULT,103);
        auto snapshot=makeCopyTestTexture(device,s,5,D3D11_USAGE_STAGING,-1);
        auto final=makeCopyTestTexture(device,s,5,D3D11_USAGE_STAGING,-1);
        auto expected=dest.bytes;
        unsigned uploads=0;
        auto update=[&](unsigned sub,const D3D11_BOX *box,unsigned tag) {
            unsigned mip=sub%dest.mips;
            D3D11_BOX b={0,0,0,copyTestWidth(mip),copyTestHeight(s,mip),copyTestDepth(s,mip)};
            if(box) b=*box;
            unsigned rowBytes=((b.right-b.left+s.block-1)/s.block)*s.bytesPerBlock;
            unsigned rows=(b.bottom-b.top+s.block-1)/s.block, depth=b.back-b.front;
            unsigned rowPitch=rowBytes+16, imagePitch=rowPitch*rows+32;
            std::vector<uint8_t> source(size_t(imagePitch)*depth,0xa5);
            for(unsigned z=0;z<depth;++z)
                for(unsigned row=0;row<rows;++row) {
                    auto *input=source.data()+size_t(z)*imagePitch+size_t(row)*rowPitch;
                    for(unsigned byte=0;byte<rowBytes;++byte)
                        input[byte]=uint8_t(tag+z*23+row*41+byte*7);
                    size_t to=(size_t(b.front+z)*copyTestRows(s,mip)+b.top/s.block+row)*
                              copyTestPitch(s,mip)+(b.left/s.block)*s.bytesPerBlock;
                    memcpy(expected[sub].data()+to,input,rowBytes);
                }
            context->UpdateSubresource(dest.resource.Get(),sub,box,source.data(),rowPitch,imagePitch);
            std::fill(source.begin(),source.end(),0xe7);
            ++uploads;
        };
        // Exercise every mip and slice, including 2x2/1x1 compressed mip tails.
        for(unsigned sub=0;sub<expected.size();++sub) update(sub,nullptr,17+sub*37);
        // Nonzero destination xyz, padded row/image pitches, and untouched pixels.
        D3D11_BOX region={s.block,s.dimension==1 ? 0u : s.block,s.dimension==3 ? 1u : 0u,
                         s.block==1 ? 5u : 12u,s.dimension==1 ? 1u : (s.block==1 ? 4u : 12u),
                         s.dimension==3 ? 3u : 1u};
        unsigned sub=D3D11CalcSubresource(0,s.slices-1,dest.mips);
        update(sub,&region,191);
        auto beforeOverwrite=expected;
        context->CopyResource(snapshot.resource.Get(),dest.resource.Get());
        // Overlap the same destination after a queued read; the first snapshot must not change.
        update(sub,&region,59);
        D3D11_BOX empty={1,0,0,1,1,1};
        uint8_t dummy[16]={};
        context->UpdateSubresource(dest.resource.Get(),0,&empty,dummy,4,4);
        context->CopyResource(final.resource.Get(),dest.resource.Get());
        size_t checked=verifyUploadedTexture(context,s,snapshot,beforeOverwrite)+
                       verifyUploadedTexture(context,s,final,expected);
        log(std::string("PASS upload: ")+s.name+" calls="+std::to_string(uploads)+
            " subresource-readbacks="+std::to_string(expected.size()*2)+
            " bytes="+std::to_string(checked)+
            " (pitch, snapshot ordering and untouched regions verified)");
    }

    log("BEGIN upload: partial buffer");
    std::vector<uint8_t> expected(256);
    for(unsigned i=0;i<expected.size();++i) expected[i]=uint8_t(i*13+31);
    D3D11_BUFFER_DESC desc={};
    desc.ByteWidth=(UINT)expected.size(); desc.Usage=D3D11_USAGE_DEFAULT;
    desc.BindFlags=D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA initial={expected.data(),0,0};
    ComPtr<ID3D11Buffer> dest,snapshot,final;
    check(device->CreateBuffer(&desc,&initial,dest.GetAddressOf()),"CreateBuffer(upload)");
    desc.Usage=D3D11_USAGE_STAGING; desc.BindFlags=0; desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    check(device->CreateBuffer(&desc,nullptr,snapshot.GetAddressOf()),"CreateBuffer(upload snapshot)");
    check(device->CreateBuffer(&desc,nullptr,final.GetAddressOf()),"CreateBuffer(upload final)");
    auto updateBuffer=[&](unsigned offset,unsigned count,unsigned tag) {
        std::vector<uint8_t> source(count);
        for(unsigned i=0;i<count;++i) source[i]=uint8_t(tag+i*7);
        memcpy(expected.data()+offset,source.data(),count);
        D3D11_BOX box={offset,0,0,offset+count,1,1};
        context->UpdateSubresource(dest.Get(),0,&box,source.data(),0,0);
        std::fill(source.begin(),source.end(),0xe7);
    };
    updateBuffer(16,96,17);
    auto beforeOverwrite=expected;
    context->CopyResource(snapshot.Get(),dest.Get());
    updateBuffer(64,96,151);
    updateBuffer(240,16,59);
    context->CopyResource(final.Get(),dest.Get());
    auto verifyBuffer=[&](ID3D11Buffer *buffer,const std::vector<uint8_t> &bytes) {
        D3D11_MAPPED_SUBRESOURCE mapped={};
        check(context->Map(buffer,0,D3D11_MAP_READ,0,&mapped),"Map(upload buffer)");
        bool matches=!memcmp(mapped.pData,bytes.data(),bytes.size());
        context->Unmap(buffer,0);
        if(!matches) throw std::runtime_error("FAIL upload: partial buffer");
    };
    verifyBuffer(snapshot.Get(),beforeOverwrite); verifyBuffer(final.Get(),expected);
    log("PASS upload: partial buffer calls=3 bytes=512 (snapshot ordering and untouched bytes verified)");
}
