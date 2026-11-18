// End-to-end D3D11 copies, verified byte-for-byte through staging Map.
// Initial data keeps this suite independent of the UpdateSubresource upload path.
struct CopyTextureSpec {
    const char *name;
    unsigned dimension, slices, sourceMips;
    DXGI_FORMAT format;
    unsigned block, bytesPerBlock;
    bool cube;
};

struct CopyTextureData {
    unsigned mips;
    std::vector<std::vector<uint8_t>> bytes;
    ComPtr<ID3D11Resource> resource;
};

static unsigned copyTestWidth(unsigned mip) { return std::max(1u, 16u >> mip); }
static unsigned copyTestHeight(const CopyTextureSpec &s, unsigned mip) {
    return s.dimension == 1 ? 1 : copyTestWidth(mip);
}
static unsigned copyTestDepth(const CopyTextureSpec &s, unsigned mip) {
    return s.dimension == 3 ? std::max(1u, 8u >> mip) : 1;
}
static unsigned copyTestPitch(const CopyTextureSpec &s, unsigned mip) {
    return ((copyTestWidth(mip) + s.block - 1) / s.block) * s.bytesPerBlock;
}
static unsigned copyTestRows(const CopyTextureSpec &s, unsigned mip) {
    return (copyTestHeight(s,mip) + s.block - 1) / s.block;
}
static CopyTextureData makeCopyTestTexture(ID3D11Device *device, const CopyTextureSpec &s,
                                          unsigned mips, D3D11_USAGE usage, int seed) {
    CopyTextureData t;
    t.mips = mips;
    t.bytes.resize(mips*s.slices);
    std::vector<D3D11_SUBRESOURCE_DATA> initial(t.bytes.size());
    for (unsigned sub = 0; sub < t.bytes.size(); ++sub) {
        unsigned mip = sub % mips, pitch = copyTestPitch(s,mip), rows = copyTestRows(s,mip);
        auto &data = t.bytes[sub];
        data.resize(size_t(pitch)*rows*copyTestDepth(s,mip));
        for (size_t i = 0; i < data.size(); ++i)
            data[i] = uint8_t(unsigned(seed) + sub*37 + i*13 + (i/pitch)*19);
        initial[sub] = {data.data(), pitch, pitch*rows};
    }
    UINT bind = usage == D3D11_USAGE_STAGING ? 0 : D3D11_BIND_SHADER_RESOURCE;
    UINT cpu = usage == D3D11_USAGE_STAGING ? D3D11_CPU_ACCESS_READ : 0;
    const auto *init = seed < 0 ? nullptr : initial.data();
    if (s.dimension == 1) {
        D3D11_TEXTURE1D_DESC d = {};
        d.Width = 16; d.MipLevels = mips; d.ArraySize = s.slices; d.Format = s.format;
        d.Usage = usage; d.BindFlags = bind; d.CPUAccessFlags = cpu;
        ComPtr<ID3D11Texture1D> texture;
        check(device->CreateTexture1D(&d, init, texture.GetAddressOf()), "CreateTexture1D(copy test)");
        check(texture.As(&t.resource), "QI copy texture");
    } else if (s.dimension == 2) {
        D3D11_TEXTURE2D_DESC d = {};
        d.Width = d.Height = 16; d.MipLevels = mips; d.ArraySize = s.slices;
        d.Format = s.format; d.SampleDesc.Count = 1;
        d.Usage = usage; d.BindFlags = bind; d.CPUAccessFlags = cpu;
        d.MiscFlags = s.cube && usage != D3D11_USAGE_STAGING ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0;
        ComPtr<ID3D11Texture2D> texture;
        check(device->CreateTexture2D(&d, init, texture.GetAddressOf()), "CreateTexture2D(copy test)");
        check(texture.As(&t.resource), "QI copy texture");
    } else {
        D3D11_TEXTURE3D_DESC d = {};
        d.Width = d.Height = 16; d.Depth = 8; d.MipLevels = mips; d.Format = s.format;
        d.Usage = usage; d.BindFlags = bind; d.CPUAccessFlags = cpu;
        ComPtr<ID3D11Texture3D> texture;
        check(device->CreateTexture3D(&d, init, texture.GetAddressOf()), "CreateTexture3D(copy test)");
        check(texture.As(&t.resource), "QI copy texture");
    }
    return t;
}

static void textureCopyTest(ID3D11Device *device, ID3D11DeviceContext *context) {
    const CopyTextureSpec cases[] = {
        {"2D array RGBA8 (different mip counts)", 2,3,4,DXGI_FORMAT_R8G8B8A8_UNORM,1,4,false},
        {"cube array RGBA8 (12 faces)", 2,12,5,DXGI_FORMAT_R8G8B8A8_UNORM,1,4,true},
        {"1D array R8", 1,3,5,DXGI_FORMAT_R8_UNORM,1,1,false},
        {"3D RGBA8", 3,1,5,DXGI_FORMAT_R8G8B8A8_UNORM,1,4,false},
        {"2D BGRA8 sRGB", 2,1,5,DXGI_FORMAT_B8G8R8A8_UNORM_SRGB,1,4,false},
        {"2D RGBA16 float", 2,1,5,DXGI_FORMAT_R16G16B16A16_FLOAT,1,8,false},
        {"2D array BC1", 2,2,5,DXGI_FORMAT_BC1_UNORM,4,8,false},
        {"cube BC3 (6 faces)", 2,6,5,DXGI_FORMAT_BC3_UNORM,4,16,true},
    };
    for (const auto &s : cases) {
        log(std::string("BEGIN texture-copy: ") + s.name);
        auto source = makeCopyTestTexture(device,s,s.sourceMips,D3D11_USAGE_IMMUTABLE,17);
        auto seed = makeCopyTestTexture(device,s,5,D3D11_USAGE_IMMUTABLE,103);
        auto dest = makeCopyTestTexture(device,s,5,D3D11_USAGE_DEFAULT,-1);
        auto staging = makeCopyTestTexture(device,s,5,D3D11_USAGE_STAGING,-1);
        auto expected = seed.bytes;
        context->CopyResource(dest.resource.Get(),seed.resource.Get());

        // Snapshot CPU reference before each copy, including copies within one resource.
        auto copy = [&](unsigned dstSub, unsigned x, unsigned y, unsigned z,
                        ID3D11Resource *src, const std::vector<std::vector<uint8_t>> &srcBytes,
                        unsigned srcMips, unsigned srcSub, const D3D11_BOX *box) {
            unsigned sm = srcSub % srcMips, dm = dstSub % dest.mips;
            D3D11_BOX b = {0,0,0,copyTestWidth(sm),copyTestHeight(s,sm),copyTestDepth(s,sm)};
            if (box) b = *box;
            auto input = srcBytes[srcSub];
            context->CopySubresourceRegion(dest.resource.Get(),dstSub,x,y,z,src,srcSub,box);
            if (b.right <= b.left || b.bottom <= b.top || b.back <= b.front) return;
            unsigned rowBytes = ((b.right-b.left+s.block-1)/s.block)*s.bytesPerBlock;
            unsigned rows = (b.bottom-b.top+s.block-1)/s.block;
            for (unsigned dz = 0; dz < b.back-b.front; ++dz)
                for (unsigned row = 0; row < rows; ++row) {
                    size_t from = (size_t(b.front+dz)*copyTestRows(s,sm)+b.top/s.block+row)*
                                  copyTestPitch(s,sm)+(b.left/s.block)*s.bytesPerBlock;
                    size_t to = (size_t(z+dz)*copyTestRows(s,dm)+y/s.block+row)*
                                copyTestPitch(s,dm)+(x/s.block)*s.bytesPerBlock;
                    if (from+rowBytes > input.size() || to+rowBytes > expected[dstSub].size())
                        throw std::runtime_error("Invalid texture-copy test bounds");
                    memcpy(expected[dstSub].data()+to,input.data()+from,rowBytes);
                }
        };
        // Null box; different source/destination mips, slices and nonzero destinations.
        for (unsigned slice = 0; slice < s.slices; ++slice)
            copy(D3D11CalcSubresource(1,slice,dest.mips),s.block,
                 s.dimension == 1 ? 0 : s.block, s.dimension == 3 ? 1 : 0,
                 source.resource.Get(),source.bytes,source.mips,
                 D3D11CalcSubresource(2,(slice+1)%s.slices,source.mips),nullptr);

        // Explicit box with nonzero source and destination xyz; untouched bytes must stay seeded.
        D3D11_BOX box = {s.block,s.dimension == 1 ? 0u : s.block,s.dimension == 3 ? 1u : 0u,
                        s.block == 1 ? 5u : 8u,
                        s.dimension == 1 ? 1u : (s.block == 1 ? 4u : 8u),
                        s.dimension == 3 ? 3u : 1u};
        copy(0,s.block*2,s.dimension == 1 ? 0 : s.block*2,s.dimension == 3 ? 3 : 0,
             source.resource.Get(),source.bytes,source.mips,1,&box);
        // Same resource, distinct subresources; source includes results of earlier copies.
        copy(D3D11CalcSubresource(0,s.slices-1,dest.mips),0,0,0,
             dest.resource.Get(),expected,dest.mips,1,nullptr);
        // Mip tails include 2x2 and 1x1 BC blocks.
        for (unsigned mip = source.mips-2; mip < source.mips; ++mip)
            copy(mip,0,0,0,source.resource.Get(),source.bytes,source.mips,mip,nullptr);
        D3D11_BOX empty = {1,0,0,1,1,1};
        copy(0,0,0,0,source.resource.Get(),source.bytes,source.mips,0,&empty);
        context->CopyResource(staging.resource.Get(),dest.resource.Get());

        size_t checked = 0;
        for (unsigned sub = 0; sub < expected.size(); ++sub) {
            D3D11_MAPPED_SUBRESOURCE mapped = {};
            check(context->Map(staging.resource.Get(),sub,D3D11_MAP_READ,0,&mapped), "Map(texture-copy)");
            unsigned mip = sub%dest.mips, pitch = copyTestPitch(s,mip), rows = copyTestRows(s,mip);
            size_t mismatches = 0;
            for (unsigned z = 0; z < copyTestDepth(s,mip); ++z)
                for (unsigned row = 0; row < rows; ++row) {
                    const uint8_t *gpu = (const uint8_t *)mapped.pData + size_t(z)*mapped.DepthPitch +
                                         size_t(row)*mapped.RowPitch;
                    const uint8_t *cpu = expected[sub].data() + (size_t(z)*rows+row)*pitch;
                    for (unsigned b = 0; b < pitch; ++b) mismatches += gpu[b] != cpu[b];
                    checked += pitch;
                }
            context->Unmap(staging.resource.Get(),sub);
            if (mismatches)
                throw std::runtime_error(std::string("FAIL texture-copy: ")+s.name+
                                         " subresource="+std::to_string(sub)+
                                         " mismatched bytes="+std::to_string(mismatches));
        }
        log(std::string("PASS texture-copy: ")+s.name+" subresources="+
            std::to_string(expected.size())+" bytes="+std::to_string(checked)+
            " (copied and untouched regions verified)");
    }
}
