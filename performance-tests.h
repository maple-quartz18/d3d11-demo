// Command-bridge microbenchmark, NOT a game FPS benchmark. Compile and warm the
// PSO before timing; keep shader work deliberately small and wait for GPU readback.
static void performanceTest(ID3D11Device *device,ID3D11DeviceContext *context) {
    const char *source=R"(
float4 VS(uint id:SV_VertexID):SV_Position {
 float2 p[3]={float2(-1,-1),float2(-1,3),float2(3,-1)};
 return float4(p[id],0,1);
}
float4 PS():SV_Target {return float4(32.0/255.0,210.0/255.0,220.0/255.0,1);}
)";
    auto compilePerf=[&](const char *entry,const char *target) {
        ComPtr<ID3DBlob> code,error;
        HRESULT hr=D3DCompile(source,strlen(source),"command-bridge-perf.hlsl",nullptr,nullptr,
                             entry,target,D3DCOMPILE_ENABLE_STRICTNESS,0,
                             code.GetAddressOf(),error.GetAddressOf());
        if(error) log(std::string((char *)error->GetBufferPointer(),error->GetBufferSize()));
        check(hr,entry);return code;
    };
    auto vcode=compilePerf("VS","vs_5_0"),pcode=compilePerf("PS","ps_5_0");
    ComPtr<ID3D11VertexShader> vs;ComPtr<ID3D11PixelShader> ps;
    check(device->CreateVertexShader(vcode->GetBufferPointer(),vcode->GetBufferSize(),nullptr,vs.GetAddressOf()),"Perf VS");
    check(device->CreatePixelShader(pcode->GetBufferPointer(),pcode->GetBufferSize(),nullptr,ps.GetAddressOf()),"Perf PS");
    D3D11_TEXTURE2D_DESC td={};td.Width=td.Height=64;td.MipLevels=td.ArraySize=1;
    td.SampleDesc.Count=1;td.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    td.Usage=D3D11_USAGE_DEFAULT;td.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> texture,staging;ComPtr<ID3D11RenderTargetView> rtv;
    check(device->CreateTexture2D(&td,nullptr,texture.GetAddressOf()),"Perf target");
    check(device->CreateRenderTargetView(texture.Get(),nullptr,rtv.GetAddressOf()),"Perf RTV");
    td.Usage=D3D11_USAGE_STAGING;td.BindFlags=0;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    check(device->CreateTexture2D(&td,nullptr,staging.GetAddressOf()),"Perf staging");
    D3D11_RASTERIZER_DESC rs={};rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;rs.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> raster;
    check(device->CreateRasterizerState(&rs,raster.GetAddressOf()),"Perf raster");
    context->ClearState();context->RSSetState(raster.Get());
    context->VSSetShader(vs.Get(),nullptr,0);context->PSSetShader(ps.Get(),nullptr,0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11RenderTargetView *target=rtv.Get();context->OMSetRenderTargets(1,&target,nullptr);
    D3D11_VIEWPORT viewport={0,0,64,64,0,1};D3D11_RECT rect={0,0,64,64};
    context->RSSetViewports(1,&viewport);context->RSSetScissorRects(1,&rect);
    auto drawAndRead=[&](unsigned draws) {
        const float clear[]={0,0,0,1};context->ClearRenderTargetView(target,clear);
        for(unsigned i=0;i<draws;++i) context->Draw(3,0);
        context->CopyResource(staging.Get(),texture.Get());
        D3D11_MAPPED_SUBRESOURCE mapped={};
        check(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped),"Perf GPU wait");
        unsigned mismatches=0;
        for(unsigned y=0;y<64;++y) for(unsigned x=0;x<64;++x) {
            const uint8_t *p=(uint8_t *)mapped.pData+y*mapped.RowPitch+x*4;
            mismatches+=p[0]!=32 || p[1]!=210 || p[2]!=220 || p[3]!=255;
        }
        context->Unmap(staging.Get(),0);
        if(mismatches) throw std::runtime_error("FAIL performance benchmark pixel readback");
    };
    drawAndRead(32); // Exclude PSO creation and first-use costs.
    LARGE_INTEGER frequency,start,end;
    if(!QueryPerformanceFrequency(&frequency) || !QueryPerformanceCounter(&start))
        throw std::runtime_error("Performance timer unavailable");
    constexpr unsigned draws=4096;
    drawAndRead(draws);
    QueryPerformanceCounter(&end);
    double milliseconds=1000.0*double(end.QuadPart-start.QuadPart)/double(frequency.QuadPart);
    char text[256];
    snprintf(text,sizeof text,
             "PERF command-bridge: draws=%u wall_ms=%.3f us_per_draw=%.3f (warmed PSO, GPU wait + readback included; not game FPS)",
             draws,milliseconds,milliseconds*1000/draws);
    log(text);
    context->ClearState();context->Flush();
}
