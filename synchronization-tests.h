// Exercise real D3D11 hazard tracking, not synthetic injected opcodes.
static void synchronizationTest(ID3D11Device *device,ID3D11DeviceContext *context) {
    const char *source=R"(
cbuffer Params:register(b0) { uint tag; uint mip; uint layer; uint unused; };
Texture2DArray<float4> image:register(t0);
Texture2DArray<float> depthImage:register(t1);
Texture2DArray<uint2> stencilImage:register(t2);
float4 VS(uint id:SV_VertexID):SV_Position {
 float2 p[3]={float2(-1,-1),float2(-1,3),float2(3,-1)};
 return float4(p[id],0,1);
}
float4 Write(float4 p:SV_Position):SV_Target {
 uint x=(uint)p.x,y=(uint)p.y;
 uint3 v=uint3((x*13+y*7+tag*17)&255,(x*3+y*19+tag*11)&255,(x*5+y*23+tag*29)&255);
 return float4(float3(v)/255.0,1);
}
float4 Read(float4 p:SV_Position):SV_Target {
 return float4(1-image.Load(int4((uint2)p.xy,layer,mip)).rgb,1);
}
float4 ReadDepth(float4 p:SV_Position):SV_Target {
 return float4(depthImage.Load(int4((uint2)p.xy,layer,mip)),
               stencilImage.Load(int4((uint2)p.xy,layer,mip)).y/255.0,0,1);
}
RWStructuredBuffer<uint> output:register(u0);
StructuredBuffer<uint> input:register(t3);
[numthreads(64,1,1)] void WriteBuffer(uint3 id:SV_DispatchThreadID) {
 output[id.x]=id.x*13+tag;
}
[numthreads(64,1,1)] void ReadBuffer(uint3 id:SV_DispatchThreadID) {
 output[id.x]=input[id.x]*7+3;
}
)";
    auto compileSync=[&](const char *entry,const char *target) {
        ComPtr<ID3DBlob> code,error;
        HRESULT hr=D3DCompile(source,strlen(source),"synchronization.hlsl",nullptr,nullptr,
                             entry,target,D3DCOMPILE_ENABLE_STRICTNESS,0,code.GetAddressOf(),error.GetAddressOf());
        if(error) log(std::string((char *)error->GetBufferPointer(),error->GetBufferSize()));
        check(hr,entry);return code;
    };
    auto vc=compileSync("VS","vs_5_0");
    ComPtr<ID3D11VertexShader> vs;
    check(device->CreateVertexShader(vc->GetBufferPointer(),vc->GetBufferSize(),nullptr,vs.GetAddressOf()),"Sync VS");
    auto pixel=[&](const char *entry) {
        auto code=compileSync(entry,"ps_5_0");ComPtr<ID3D11PixelShader> shader;
        check(device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,shader.GetAddressOf()),entry);
        return shader;
    };
    auto write=pixel("Write"),read=pixel("Read"),readDepth=pixel("ReadDepth");
    D3D11_BUFFER_DESC cbd={};cbd.ByteWidth=16;cbd.Usage=D3D11_USAGE_DEFAULT;cbd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    ComPtr<ID3D11Buffer> cb;check(device->CreateBuffer(&cbd,nullptr,cb.GetAddressOf()),"Sync params");
    auto params=[&](UINT tag,UINT mip,UINT layer) {
        UINT values[]={tag,mip,layer,0};context->UpdateSubresource(cb.Get(),0,nullptr,values,0,0);
    };
    D3D11_RASTERIZER_DESC rs={};rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;rs.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> raster;check(device->CreateRasterizerState(&rs,raster.GetAddressOf()),"Sync raster");
    context->VSSetShader(vs.Get(),nullptr,0);context->RSSetState(raster.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11Buffer *constant=cb.Get();context->PSSetConstantBuffers(0,1,&constant);
    context->CSSetConstantBuffers(0,1,&constant);
    auto unbind=[&]() {
        ID3D11ShaderResourceView *empty[4]={};context->PSSetShaderResources(0,4,empty);
        context->CSSetShaderResources(0,4,empty);
        context->OMSetRenderTargets(0,nullptr,nullptr);
    };
    auto targetView=[&](ID3D11Texture2D *texture,unsigned mip,unsigned slice,unsigned count=1) {
        D3D11_RENDER_TARGET_VIEW_DESC d={};d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        d.ViewDimension=D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
        d.Texture2DArray.MipSlice=mip;d.Texture2DArray.FirstArraySlice=slice;d.Texture2DArray.ArraySize=count;
        ComPtr<ID3D11RenderTargetView> view;
        check(device->CreateRenderTargetView(texture,&d,view.GetAddressOf()),"Sync RTV");return view;
    };
    auto draw=[&](ID3D11RenderTargetView *target,ID3D11PixelShader *shader,ID3D11ShaderResourceView *input,
                  unsigned w,unsigned h) {
        unbind();context->OMSetRenderTargets(1,&target,nullptr);
        context->PSSetShader(shader,nullptr,0);context->PSSetShaderResources(0,1,&input);
        D3D11_VIEWPORT viewport={0,0,float(w),float(h),0,1};
        D3D11_RECT rect={0,0,(LONG)w,(LONG)h};
        context->RSSetViewports(1,&viewport);context->RSSetScissorRects(1,&rect);
        context->Draw(3,0);
    };
    for(unsigned selectedMip:{0u,1u}) {
        unsigned selectedSlice=selectedMip ? 2 : 0,w=64>>selectedMip,h=32>>selectedMip;
        D3D11_TEXTURE2D_DESC d={};d.Width=64;d.Height=32;d.MipLevels=3;d.ArraySize=3;
        d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;d.SampleDesc.Count=1;d.Usage=D3D11_USAGE_DEFAULT;
        d.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> a,b;
        check(device->CreateTexture2D(&d,nullptr,a.GetAddressOf()),"Sync texture A");
        check(device->CreateTexture2D(&d,nullptr,b.GetAddressOf()),"Sync texture B");
        ComPtr<ID3D11ShaderResourceView> sa,sb;
        check(device->CreateShaderResourceView(a.Get(),nullptr,sa.GetAddressOf()),"Sync SRV A");
        check(device->CreateShaderResourceView(b.Get(),nullptr,sb.GetAddressOf()),"Sync SRV B");
        const float black[]={0,0,0,1};
        for(auto *texture:{a.Get(),b.Get()}) for(unsigned mip=0;mip<3;++mip) {
            auto view=targetView(texture,mip,0,3);context->ClearRenderTargetView(view.Get(),black);
        }
        auto va=targetView(a.Get(),selectedMip,selectedSlice),vb=targetView(b.Get(),selectedMip,selectedSlice);
        d.Usage=D3D11_USAGE_STAGING;d.BindFlags=0;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        constexpr unsigned rounds=24;
        std::vector<ComPtr<ID3D11Texture2D>> snapshots(rounds);
        // Keep all reads queued before Map: later WAW/WAR hazards cannot be
        // accidentally serialized away by a CPU wait after every draw.
        for(unsigned pass=0;pass<rounds;++pass) {
            params(pass,selectedMip,selectedSlice);
            draw(va.Get(),write.Get(),nullptr,w,h);
            draw(vb.Get(),read.Get(),sa.Get(),w,h);
            draw(va.Get(),read.Get(),sb.Get(),w,h);
            check(device->CreateTexture2D(&d,nullptr,snapshots[pass].GetAddressOf()),"Sync snapshot");
            context->CopyResource(snapshots[pass].Get(),a.Get());
        }
        unbind();size_t checked=0,mismatches=0;
        for(unsigned pass=0;pass<rounds;++pass) for(unsigned sub=0;sub<9;++sub) {
            unsigned sw=64>>(sub%3),sh=32>>(sub%3);
            bool selected=sub==D3D11CalcSubresource(selectedMip,selectedSlice,3);
            D3D11_MAPPED_SUBRESOURCE mapped={};
            check(context->Map(snapshots[pass].Get(),sub,D3D11_MAP_READ,0,&mapped),"Sync Map");
            for(unsigned y=0;y<sh;++y) for(unsigned x=0;x<sw;++x) {
                const uint8_t *p=(uint8_t *)mapped.pData+y*mapped.RowPitch+x*4;
                unsigned expected[]={selected ? (x*13+y*7+pass*17)&255 : 0,
                                     selected ? (x*3+y*19+pass*11)&255 : 0,
                                     selected ? (x*5+y*23+pass*29)&255 : 0,255};
                for(unsigned c=0;c<4;++c) mismatches+=std::abs(int(p[c])-int(expected[c]))>1;
                ++checked;
            }
            context->Unmap(snapshots[pass].Get(),sub);
        }
        if(mismatches) throw std::runtime_error("FAIL synchronization: render/sample ping-pong mismatches="+std::to_string(mismatches));
        log("PASS synchronization: render-write/sample-read/write-back queued rounds=24 mip="+
            std::to_string(selectedMip)+" slice="+std::to_string(selectedSlice)+
            " pixels="+std::to_string(checked)+" (includes untouched subresources)");
    }

    // Depth and stencil planes are independently read after a clear.
    {
        D3D11_TEXTURE2D_DESC d={};d.Width=64;d.Height=32;d.MipLevels=3;d.ArraySize=3;
        d.Format=DXGI_FORMAT_R32G8X24_TYPELESS;d.SampleDesc.Count=1;d.Usage=D3D11_USAGE_DEFAULT;
        d.BindFlags=D3D11_BIND_DEPTH_STENCIL|D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> ds,color,staging;
        check(device->CreateTexture2D(&d,nullptr,ds.GetAddressOf()),"Sync depth resource");
        D3D11_DEPTH_STENCIL_VIEW_DESC vd={};vd.Format=DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
        vd.ViewDimension=D3D11_DSV_DIMENSION_TEXTURE2DARRAY;
        vd.Texture2DArray.MipSlice=1;vd.Texture2DArray.FirstArraySlice=1;vd.Texture2DArray.ArraySize=1;
        ComPtr<ID3D11DepthStencilView> dsv;
        check(device->CreateDepthStencilView(ds.Get(),&vd,dsv.GetAddressOf()),"Sync depth view");
        D3D11_SHADER_RESOURCE_VIEW_DESC sd={};sd.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
        sd.Texture2DArray.MipLevels=3;sd.Texture2DArray.ArraySize=3;
        ComPtr<ID3D11ShaderResourceView> depth,stencil;
        sd.Format=DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
        check(device->CreateShaderResourceView(ds.Get(),&sd,depth.GetAddressOf()),"Sync depth SRV");
        sd.Format=DXGI_FORMAT_X32_TYPELESS_G8X24_UINT;
        check(device->CreateShaderResourceView(ds.Get(),&sd,stencil.GetAddressOf()),"Sync stencil SRV");
        d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;d.BindFlags=D3D11_BIND_RENDER_TARGET;
        check(device->CreateTexture2D(&d,nullptr,color.GetAddressOf()),"Sync plane color");
        auto view=targetView(color.Get(),1,1);
        d.Usage=D3D11_USAGE_STAGING;d.BindFlags=0;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        check(device->CreateTexture2D(&d,nullptr,staging.GetAddressOf()),"Sync plane staging");
        for(unsigned pass=0;pass<2;++pass) {
            unbind();context->ClearDepthStencilView(dsv.Get(),pass ? D3D11_CLEAR_DEPTH :
                D3D11_CLEAR_DEPTH|D3D11_CLEAR_STENCIL,pass ? .75f : .25f,173);
            params(0,1,1);ID3D11RenderTargetView *rt=view.Get();context->OMSetRenderTargets(1,&rt,nullptr);
            ID3D11ShaderResourceView *inputs[]={depth.Get(),stencil.Get()};context->PSSetShaderResources(1,2,inputs);
            context->PSSetShader(readDepth.Get(),nullptr,0);
            D3D11_VIEWPORT vp={0,0,32,16,0,1};D3D11_RECT rect={0,0,32,16};
            context->RSSetViewports(1,&vp);context->RSSetScissorRects(1,&rect);context->Draw(3,0);
            context->CopyResource(staging.Get(),color.Get());D3D11_MAPPED_SUBRESOURCE mapped={};
            check(context->Map(staging.Get(),4,D3D11_MAP_READ,0,&mapped),"Sync depth planes Map");
            unsigned mismatches=0;
            for(unsigned y=0;y<16;++y) for(unsigned x=0;x<32;++x) {
                const uint8_t *p=(uint8_t *)mapped.pData+y*mapped.RowPitch+x*4;
                mismatches+=std::abs(int(p[0])-(pass ? 191 : 64))>1 || p[1]!=173 || p[2]!=0 || p[3]!=255;
            }
            context->Unmap(staging.Get(),4);
            if(mismatches) throw std::runtime_error("FAIL synchronization: depth/stencil planes");
        }
        log("PASS synchronization: depth/stencil clear-to-SRV independent planes pixels=1024");
    }
    unbind();
    // Buffer UAV-write -> SRV-read -> UAV-write, with no CPU wait between kernels.
    {
        auto compute=[&](const char *entry) {
            auto code=compileSync(entry,"cs_5_0");ComPtr<ID3D11ComputeShader> shader;
            check(device->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,shader.GetAddressOf()),entry);
            return shader;
        };
        auto writer=compute("WriteBuffer"),reader=compute("ReadBuffer");
        D3D11_BUFFER_DESC d={};d.ByteWidth=256*4;d.StructureByteStride=4;
        d.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;d.Usage=D3D11_USAGE_DEFAULT;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;
        ComPtr<ID3D11Buffer> a,b,staging;
        check(device->CreateBuffer(&d,nullptr,a.GetAddressOf()),"Sync buffer A");
        check(device->CreateBuffer(&d,nullptr,b.GetAddressOf()),"Sync buffer B");
        ComPtr<ID3D11UnorderedAccessView> ua,ub;
        check(device->CreateUnorderedAccessView(a.Get(),nullptr,ua.GetAddressOf()),"Sync UAV A");
        check(device->CreateUnorderedAccessView(b.Get(),nullptr,ub.GetAddressOf()),"Sync UAV B");
        ComPtr<ID3D11ShaderResourceView> srv;
        check(device->CreateShaderResourceView(a.Get(),nullptr,srv.GetAddressOf()),"Sync buffer SRV");
        d.Usage=D3D11_USAGE_STAGING;d.BindFlags=0;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;d.MiscFlags=0;d.StructureByteStride=0;
        check(device->CreateBuffer(&d,nullptr,staging.GetAddressOf()),"Sync buffer staging");
        params(97,0,0);const UINT zero[4]={};
        context->ClearUnorderedAccessViewUint(ua.Get(),zero);
        ID3D11UnorderedAccessView *uav=ua.Get();context->CSSetUnorderedAccessViews(0,1,&uav,nullptr);
        context->CSSetShader(writer.Get(),nullptr,0);context->Dispatch(4,1,1);
        uav=nullptr;context->CSSetUnorderedAccessViews(0,1,&uav,nullptr);
        context->ClearUnorderedAccessViewUint(ub.Get(),zero);
        uav=ub.Get();context->CSSetUnorderedAccessViews(0,1,&uav,nullptr);
        ID3D11ShaderResourceView *input=srv.Get();context->CSSetShaderResources(3,1,&input);
        context->CSSetShader(reader.Get(),nullptr,0);context->Dispatch(4,1,1);
        uav=nullptr;context->CSSetUnorderedAccessViews(0,1,&uav,nullptr);
        context->CopyResource(staging.Get(),b.Get());D3D11_MAPPED_SUBRESOURCE mapped={};
        check(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped),"Sync buffer Map");
        unsigned mismatches=0;
        for(unsigned i=0;i<256;++i) mismatches+=((uint32_t *)mapped.pData)[i]!=(i*13+97)*7+3;
        context->Unmap(staging.Get(),0);
        if(mismatches) throw std::runtime_error("FAIL synchronization: buffer UAV/SRV");
        log("PASS synchronization: buffer UAV-to-SRV-to-UAV values=256");
    }
    context->ClearState();context->Flush();
}
