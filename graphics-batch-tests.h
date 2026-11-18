// Grouped graphics regression: real vertex fetch, 16/32-bit indices, MRT,
// depth/stencil tests/writes, blending, scissor, viewport and instanced draws.
static void graphicsBatchTest(ID3D11Device *device,ID3D11DeviceContext *context) {
    const char *source=R"(
cbuffer Params:register(b0) { float4 tint; float depth; float scaleX; uint instanceColors; float pad; };
struct Input { float3 p:POSITION; float4 color:COLOR; float2 offset:OFFSET; };
struct V { float4 p:SV_Position; float4 c:COLOR; };
V VS(Input i,uint instance:SV_InstanceID) {
 V o; o.p=float4(i.p.x*scaleX+i.offset.x,i.p.y+i.offset.y,depth,1);
 o.c=instanceColors ? (i.offset.x<0 ? float4(0,0,1,1) : float4(0,1,0,1)) : i.color*tint;
 return o;
}
struct Output { float4 a:SV_Target0; float4 b:SV_Target1; };
Output PS(V i) { Output o; o.a=i.c; o.b=float4(i.c.b,i.c.r,i.c.g,i.c.a); return o; }
)";
    auto compileBatch=[&](const char *entry,const char *target) {
        ComPtr<ID3DBlob> code,error;
        HRESULT hr=D3DCompile(source,strlen(source),"graphics-batch.hlsl",nullptr,nullptr,
                             entry,target,D3DCOMPILE_ENABLE_STRICTNESS,0,
                             code.GetAddressOf(),error.GetAddressOf());
        if(error) log(std::string((char *)error->GetBufferPointer(),error->GetBufferSize()));
        check(hr,entry); return code;
    };
    auto vsCode=compileBatch("VS","vs_5_0"),psCode=compileBatch("PS","ps_5_0");
    ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps;
    check(device->CreateVertexShader(vsCode->GetBufferPointer(),vsCode->GetBufferSize(),nullptr,vs.GetAddressOf()),"Batch VS");
    check(device->CreatePixelShader(psCode->GetBufferPointer(),psCode->GetBufferSize(),nullptr,ps.GetAddressOf()),"Batch PS");
    D3D11_INPUT_ELEMENT_DESC elements[]={
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"COLOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,2,0,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"OFFSET",0,DXGI_FORMAT_R32G32_FLOAT,5,0,D3D11_INPUT_PER_INSTANCE_DATA,1},
    };
    ComPtr<ID3D11InputLayout> layout;
    check(device->CreateInputLayout(elements,3,vsCode->GetBufferPointer(),vsCode->GetBufferSize(),layout.GetAddressOf()),"Batch input layout");
    auto buffer=[&](const void *data,UINT bytes,UINT bind) {
        D3D11_BUFFER_DESC d={};d.ByteWidth=bytes;d.Usage=D3D11_USAGE_IMMUTABLE;d.BindFlags=bind;
        D3D11_SUBRESOURCE_DATA initial={data,0,0};ComPtr<ID3D11Buffer> result;
        check(device->CreateBuffer(&d,&initial,result.GetAddressOf()),"Batch buffer");return result;
    };
    // Prefixes, padding, non-adjacent binding slots and a dummy vertex expose
    // offset/stride/baseVertex mistakes that SV_VertexID-only tests cannot detect.
    const float positions[][4]={{99,99,99,99},{-4,-4,0,99},{-1,-1,0,99},
                               {-1,1,0,99},{1,-1,0,99},{1,1,0,99}};
    const float colors[][5]={{99,99,99,99,99},{0,0,0,0,99},{1,1,1,1,99},
                            {1,1,1,1,99},{1,1,1,1,99},{1,1,1,1,99}};
    const float offsets[][2]={{99,99},{0,0},{-.5f,0},{.5f,0}};
    auto vb=buffer(positions,sizeof positions,D3D11_BIND_VERTEX_BUFFER);
    auto color=buffer(colors,sizeof colors,D3D11_BIND_VERTEX_BUFFER);
    auto instance=buffer(offsets,sizeof offsets,D3D11_BIND_VERTEX_BUFFER);
    const uint16_t indices16[]={61111,60000,2,3,4,4,3,5};
    const uint32_t indices32[]={61111,60000,2,3,4,4,3,5};
    auto ib16=buffer(indices16,sizeof indices16,D3D11_BIND_INDEX_BUFFER);
    auto ib32=buffer(indices32,sizeof indices32,D3D11_BIND_INDEX_BUFFER);
    struct Params { float tint[4]; float depth,scale; UINT instanceColors; float pad; } params={};
    D3D11_BUFFER_DESC cbd={};cbd.ByteWidth=sizeof params;cbd.Usage=D3D11_USAGE_DEFAULT;cbd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    ComPtr<ID3D11Buffer> cb;check(device->CreateBuffer(&cbd,nullptr,cb.GetAddressOf()),"Batch constants");
    D3D11_TEXTURE2D_DESC td={};td.Width=128;td.Height=64;td.MipLevels=1;td.ArraySize=1;
    td.SampleDesc.Count=1;td.Format=DXGI_FORMAT_R8G8B8A8_UNORM;td.Usage=D3D11_USAGE_DEFAULT;td.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> targets[2],readback;
    ComPtr<ID3D11RenderTargetView> views[2];
    for(unsigned i=0;i<2;++i) {
        check(device->CreateTexture2D(&td,nullptr,targets[i].GetAddressOf()),"Batch target");
        check(device->CreateRenderTargetView(targets[i].Get(),nullptr,views[i].GetAddressOf()),"Batch RTV");
    }
    td.Usage=D3D11_USAGE_STAGING;td.BindFlags=0;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    check(device->CreateTexture2D(&td,nullptr,readback.GetAddressOf()),"Batch readback");
    td.Usage=D3D11_USAGE_DEFAULT;td.BindFlags=D3D11_BIND_DEPTH_STENCIL;td.CPUAccessFlags=0;
    td.Format=DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    ComPtr<ID3D11Texture2D> depth;ComPtr<ID3D11DepthStencilView> dsv;
    check(device->CreateTexture2D(&td,nullptr,depth.GetAddressOf()),"Batch depth");
    check(device->CreateDepthStencilView(depth.Get(),nullptr,dsv.GetAddressOf()),"Batch DSV");
    auto depthState=[&](bool enabled,D3D11_COMPARISON_FUNC compare,bool write,
                       bool stencil,D3D11_COMPARISON_FUNC stencilCompare,D3D11_STENCIL_OP pass,
                       UINT8 readMask=255,UINT8 writeMask=255) {
        D3D11_DEPTH_STENCIL_DESC d={};d.DepthEnable=enabled;d.DepthFunc=compare;
        d.DepthWriteMask=write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
        d.StencilEnable=stencil;d.StencilReadMask=readMask;d.StencilWriteMask=writeMask;
        d.FrontFace={D3D11_STENCIL_OP_KEEP,D3D11_STENCIL_OP_KEEP,pass,stencilCompare};d.BackFace=d.FrontFace;
        ComPtr<ID3D11DepthStencilState> result;
        check(device->CreateDepthStencilState(&d,result.GetAddressOf()),"Batch depth state");return result;
    };
    auto less=depthState(true,D3D11_COMPARISON_LESS,true,false,D3D11_COMPARISON_ALWAYS,D3D11_STENCIL_OP_KEEP);
    auto equal=depthState(true,D3D11_COMPARISON_EQUAL,false,false,D3D11_COMPARISON_ALWAYS,D3D11_STENCIL_OP_KEEP);
    auto lessReadOnly=depthState(true,D3D11_COMPARISON_LESS,false,false,D3D11_COMPARISON_ALWAYS,D3D11_STENCIL_OP_KEEP);
    auto disabled=depthState(false,D3D11_COMPARISON_ALWAYS,false,false,D3D11_COMPARISON_ALWAYS,D3D11_STENCIL_OP_KEEP);
    auto stamp=depthState(false,D3D11_COMPARISON_ALWAYS,false,true,D3D11_COMPARISON_ALWAYS,D3D11_STENCIL_OP_REPLACE);
    auto stencilEqual=depthState(false,D3D11_COMPARISON_ALWAYS,false,true,D3D11_COMPARISON_EQUAL,D3D11_STENCIL_OP_KEEP);
    auto maskedStamp=depthState(false,D3D11_COMPARISON_ALWAYS,false,true,D3D11_COMPARISON_ALWAYS,D3D11_STENCIL_OP_REPLACE,255,15);
    auto raster=[&](bool scissor) {
        D3D11_RASTERIZER_DESC d={};d.FillMode=D3D11_FILL_SOLID;d.CullMode=D3D11_CULL_NONE;
        d.DepthClipEnable=TRUE;d.ScissorEnable=scissor;
        ComPtr<ID3D11RasterizerState> result;
        check(device->CreateRasterizerState(&d,result.GetAddressOf()),"Batch raster");return result;
    };
    auto fullRaster=raster(false),scissorRaster=raster(true);
    auto blend=[&](bool enabled,bool write) {
        D3D11_BLEND_DESC d={};d.IndependentBlendEnable=TRUE;
        for(auto &r:d.RenderTarget) {
            r.RenderTargetWriteMask=write ? D3D11_COLOR_WRITE_ENABLE_ALL : 0;
            r.BlendEnable=enabled;r.SrcBlend=D3D11_BLEND_BLEND_FACTOR;
            r.DestBlend=D3D11_BLEND_INV_BLEND_FACTOR;r.BlendOp=D3D11_BLEND_OP_ADD;
            r.SrcBlendAlpha=D3D11_BLEND_ONE;r.DestBlendAlpha=D3D11_BLEND_ZERO;r.BlendOpAlpha=D3D11_BLEND_OP_ADD;
        }
        ComPtr<ID3D11BlendState> result;check(device->CreateBlendState(&d,result.GetAddressOf()),"Batch blend");return result;
    };
    auto noColor=blend(false,false),mix=blend(true,true);
    ID3D11RenderTargetView *rt[]={views[0].Get(),views[1].Get()};
    D3D11_VIEWPORT vp={0,0,128,64,0,1};D3D11_RECT all={0,0,128,64},left={0,0,64,64};
    auto bind=[&]() {
        context->IASetInputLayout(layout.Get());
        ID3D11Buffer *p=vb.Get();UINT stride=16,offset=16;
        context->IASetVertexBuffers(0,1,&p,&stride,&offset);
        p=color.Get();stride=20;offset=20;context->IASetVertexBuffers(2,1,&p,&stride,&offset);
        p=instance.Get();stride=8;offset=8;context->IASetVertexBuffers(5,1,&p,&stride,&offset);
        context->VSSetShader(vs.Get(),nullptr,0);context->PSSetShader(ps.Get(),nullptr,0);
        p=cb.Get();context->VSSetConstantBuffers(0,1,&p);
        context->OMSetRenderTargets(2,rt,dsv.Get());
        context->RSSetViewports(1,&vp);context->RSSetState(fullRaster.Get());context->RSSetScissorRects(1,&all);
        context->OMSetBlendState(nullptr,nullptr,UINT_MAX);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    };
    auto setParams=[&](float r,float g,float b,float z,float scale=1,bool instanced=false) {
        params={{r,g,b,1},z,scale,instanced ? 1u : 0u,0};
        context->UpdateSubresource(cb.Get(),0,nullptr,&params,0,0);
    };
    auto indexed=[&](bool index32) {
        context->IASetIndexBuffer(index32 ? ib32.Get() : ib16.Get(),
                                 index32 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT,index32 ? 4 : 2);
        context->DrawIndexedInstanced(6,1,1,-1,0);
    };
    auto clear=[&]() {
        const float black[]={0,0,0,1};
        for(auto *v:rt) context->ClearRenderTargetView(v,black);
        context->ClearDepthStencilView(dsv.Get(),D3D11_CLEAR_DEPTH|D3D11_CLEAR_STENCIL,1,0);
    };
    using Pixel=std::array<unsigned,4>;
    auto verify=[&](unsigned target,Pixel l,Pixel r,const char *label) {
        context->CopyResource(readback.Get(),targets[target].Get());
        D3D11_MAPPED_SUBRESOURCE mapped={};check(context->Map(readback.Get(),0,D3D11_MAP_READ,0,&mapped),"Batch Map");
        unsigned mismatches=0;
        for(unsigned y=8;y<56;++y) for(unsigned x=8;x<120;++x) {
            const uint8_t *p=(uint8_t *)mapped.pData+y*mapped.RowPitch+x*4;
            const auto &e=x<64 ? l : r;
            for(unsigned c=0;c<4;++c) mismatches+=std::abs(int(p[c])-int(e[c]))>1;
        }
        context->Unmap(readback.Get(),0);
        if(mismatches) throw std::runtime_error(std::string("FAIL graphics-batch: ")+label+" channels="+std::to_string(mismatches));
        log(std::string("PASS graphics-batch: ")+label+" target="+std::to_string(target)+" pixels=5376");
    };
    bind();clear();context->OMSetDepthStencilState(less.Get(),0);
    setParams(1,0,0,.25f);indexed(false);
    setParams(0,1,0,.75f);indexed(true); // Must fail depth test everywhere.
    context->RSSetState(scissorRaster.Get());context->RSSetScissorRects(1,&left);
    setParams(0,0,1,.125f);indexed(true);
    verify(0,{0,0,255,255},{255,0,0,255},"MRT depth/scissor + R16/R32 + negative baseVertex");
    verify(1,{255,0,0,255},{0,255,0,255},"MRT second color attachment");

    bind();clear();context->OMSetDepthStencilState(stamp.Get(),77);
    context->OMSetBlendState(noColor.Get(),nullptr,UINT_MAX);
    context->RSSetState(scissorRaster.Get());context->RSSetScissorRects(1,&left);
    setParams(1,1,1,.5f);indexed(false);
    context->OMSetDepthStencilState(stencilEqual.Get(),77);
    context->OMSetBlendState(nullptr,nullptr,UINT_MAX);context->RSSetState(fullRaster.Get());
    context->RSSetScissorRects(1,&all);setParams(1,1,0,.5f);indexed(true);
    context->OMSetDepthStencilState(stencilEqual.Get(),9);setParams(0,1,0,.5f);indexed(false);
    verify(0,{255,255,0,255},{0,0,0,255},"stencil replace/equal/reference + write mask");

    bind();clear();context->ClearDepthStencilView(dsv.Get(),D3D11_CLEAR_STENCIL,0,0xa0);
    context->OMSetDepthStencilState(maskedStamp.Get(),3);context->OMSetBlendState(noColor.Get(),nullptr,UINT_MAX);
    setParams(0,0,0,.5f);indexed(true);
    context->OMSetDepthStencilState(stencilEqual.Get(),0xa3);context->OMSetBlendState(nullptr,nullptr,UINT_MAX);
    setParams(1,0,0,.5f);indexed(false);
    context->OMSetDepthStencilState(stencilEqual.Get(),3);setParams(0,1,0,.5f);indexed(true);
    verify(0,{255,0,0,255},{255,0,0,255},"stencil write mask preserves upper bits");

    bind();clear();context->OMSetRenderTargets(0,nullptr,dsv.Get());
    context->OMSetDepthStencilState(less.Get(),0);context->PSSetShader(nullptr,nullptr,0);
    setParams(0,0,0,.375f);indexed(false);
    context->OMSetRenderTargets(2,rt,dsv.Get());context->PSSetShader(ps.Get(),nullptr,0);
    context->OMSetDepthStencilState(equal.Get(),0);setParams(1,0,1,.375f);indexed(true);
    verify(0,{255,0,255,255},{255,0,255,255},"depth-only pass then depth-equal");

    bind();clear();context->OMSetDepthStencilState(disabled.Get(),0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    setParams(1,1,1,.5f,.5f,true);context->DrawInstanced(4,2,1,1);
    verify(0,{0,0,255,255},{0,255,0,255},"nonindexed instancing + startVertex/startInstance");

    bind();clear();context->OMSetDepthStencilState(disabled.Get(),0);
    context->IASetIndexBuffer(ib32.Get(),DXGI_FORMAT_R32_UINT,4);
    setParams(1,1,1,.5f,.5f,true);context->DrawIndexedInstanced(6,2,1,-1,1);
    verify(0,{0,0,255,255},{0,255,0,255},"indexed instancing + startIndex/baseVertex/startInstance");

    bind();clear();context->OMSetDepthStencilState(less.Get(),0);
    setParams(1,0,0,.25f);indexed(false);
    context->OMSetDepthStencilState(lessReadOnly.Get(),0);setParams(0,0,1,.125f);indexed(true);
    context->OMSetDepthStencilState(less.Get(),0);setParams(0,1,0,.2f);indexed(false);
    verify(0,{0,255,0,255},{0,255,0,255},"depth write disabled preserves earlier depth");

    bind();clear();context->OMSetDepthStencilState(disabled.Get(),0);
    setParams(1,0,0,.5f);indexed(false);
    const float factors[]={.5f,.5f,.5f,.5f};
    context->OMSetBlendState(mix.Get(),factors,UINT_MAX);setParams(0,0,1,.5f);indexed(true);
    verify(0,{128,0,128,255},{128,0,128,255},"blend factors and state change");

    bind();clear();context->OMSetDepthStencilState(disabled.Get(),0);
    D3D11_VIEWPORT vps[]={{0,0,64,64,0,1},{64,0,64,64,0,1}};
    D3D11_RECT scissors[]={{0,0,64,64},{64,0,128,64}};
    context->RSSetViewports(2,vps);context->RSSetScissorRects(2,scissors);
    setParams(1,0,0,.5f);indexed(false);
    verify(0,{255,0,0,255},{0,0,0,255},"viewport/scissor arrays (default viewport index 0)");

    bind();clear();context->OMSetDepthStencilState(disabled.Get(),0);
    context->RSSetState(scissorRaster.Get());
    D3D11_RECT clipped={-16,-8,64,72};context->RSSetScissorRects(1,&clipped);
    setParams(1,0,0,.5f);indexed(true);
    verify(0,{255,0,0,255},{0,0,0,255},"signed scissor clips to attachment bounds");

    bind();clear();context->OMSetDepthStencilState(disabled.Get(),0);
    ID3D11RenderTargetView *hole[]={nullptr,views[1].Get()};
    context->OMSetRenderTargets(2,hole,nullptr);
    setParams(0,0,1,.5f);indexed(false);
    verify(1,{255,0,0,255},{255,0,0,255},"MRT null slot retains logical target index");

    // Array/mip views on different native color formats. Check every subresource,
    // not just selected pixels, so clearing/attaching the parent by mistake fails.
    for(DXGI_FORMAT format:{DXGI_FORMAT_R8G8B8A8_UNORM,DXGI_FORMAT_B8G8R8A8_UNORM}) {
        bind();context->OMSetDepthStencilState(disabled.Get(),0);
        D3D11_TEXTURE2D_DESC d={};d.Width=128;d.Height=64;d.MipLevels=2;d.ArraySize=3;
        d.Format=format;d.SampleDesc.Count=1;d.Usage=D3D11_USAGE_DEFAULT;d.BindFlags=D3D11_BIND_RENDER_TARGET;
        ComPtr<ID3D11Texture2D> array,staging;
        check(device->CreateTexture2D(&d,nullptr,array.GetAddressOf()),"Batch array target");
        for(unsigned mip=0;mip<2;++mip) {
            D3D11_RENDER_TARGET_VIEW_DESC v={};v.Format=format;
            v.ViewDimension=D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
            v.Texture2DArray.MipSlice=mip;v.Texture2DArray.ArraySize=3;
            ComPtr<ID3D11RenderTargetView> view;
            check(device->CreateRenderTargetView(array.Get(),&v,view.GetAddressOf()),"Batch clear array view");
            const float black[]={0,0,0,1};context->ClearRenderTargetView(view.Get(),black);
        }
        D3D11_RENDER_TARGET_VIEW_DESC v={};v.Format=format;
        v.ViewDimension=D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
        v.Texture2DArray.MipSlice=1;v.Texture2DArray.FirstArraySlice=2;v.Texture2DArray.ArraySize=1;
        ComPtr<ID3D11RenderTargetView> selected;
        check(device->CreateRenderTargetView(array.Get(),&v,selected.GetAddressOf()),"Batch selected array RTV");
        ID3D11RenderTargetView *view=selected.Get();context->OMSetRenderTargets(1,&view,nullptr);
        D3D11_VIEWPORT small={0,0,64,32,0,1};context->RSSetViewports(1,&small);
        D3D11_RECT rect={0,0,64,32};context->RSSetScissorRects(1,&rect);
        setParams(1,0,0,.5f);indexed(true);
        d.Usage=D3D11_USAGE_STAGING;d.BindFlags=0;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        check(device->CreateTexture2D(&d,nullptr,staging.GetAddressOf()),"Batch array staging");
        context->CopyResource(staging.Get(),array.Get());
        size_t pixels=0,mismatches=0;
        for(unsigned sub=0;sub<6;++sub) {
            unsigned w=128>>(sub%2),h=64>>(sub%2);
            D3D11_MAPPED_SUBRESOURCE mapped={};
            check(context->Map(staging.Get(),sub,D3D11_MAP_READ,0,&mapped),"Batch array Map");
            for(unsigned y=2;y<h-2;++y) for(unsigned x=2;x<w-2;++x) {
                const uint8_t *p=(uint8_t *)mapped.pData+y*mapped.RowPitch+x*4;
                unsigned red=format==DXGI_FORMAT_B8G8R8A8_UNORM ? 2 : 0;
                for(unsigned c=0;c<4;++c) {
                    unsigned wanted=c==3 || (sub==5 && c==red) ? 255 : 0;
                    mismatches+=p[c]!=wanted;
                }
                ++pixels;
            }
            context->Unmap(staging.Get(),sub);
        }
        if(mismatches) throw std::runtime_error("FAIL graphics-batch: array/mip target format="+std::to_string(format));
        log("PASS graphics-batch: array/mip view and untouched slices format="+std::to_string(format)+
            " pixels="+std::to_string(pixels));
    }
    context->ClearState();context->Flush();
}
