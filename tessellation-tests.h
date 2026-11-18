// HS/DS correctness without queries or indirect commands. Squared domain
// coordinates make factor=1 visibly different from factor=8, preventing a
// passthrough/disabled-tessellator path from accidentally passing the test.
static void tessellationTest(ID3D11Device *device,ID3D11DeviceContext *context) {
    // The first Wine-builtin-compiled HS test crashed libdxilconv even in the
    // unmodified baseline (exact root cause not isolated). Use the native SM5 compiler from this
    // bottle, selected process-locally by run-tessellation.sh (no DLL replacement).
    HMODULE compiler=LoadLibraryW(L"d3dcompiler_43.dll");
    if(!compiler) throw std::runtime_error("Tessellation test needs the existing native d3dcompiler_43.dll");
    decltype(&D3DCompile) compileHSDS=nullptr;
    FARPROC compileEntry=GetProcAddress(compiler,"D3DCompile");
    static_assert(sizeof compileHSDS==sizeof compileEntry,"Win64 function pointer ABI");
    memcpy(&compileHSDS,&compileEntry,sizeof compileHSDS);
    if(!compileHSDS) throw std::runtime_error("Tessellation D3DCompile entry unavailable");
    struct Spec { const char *domain,*partition; unsigned cp; };
    const Spec specs[]={
        {"tri","integer",3},{"quad","integer",4},
        {"tri","fractional_even",3},{"quad","fractional_even",4},
        {"tri","fractional_odd",3},{"quad","fractional_odd",4},
        {"tri","pow2",3},{"quad","pow2",4},
    };
    D3D11_TEXTURE2D_DESC td={};td.Width=256;td.Height=128;td.MipLevels=td.ArraySize=1;
    td.Format=DXGI_FORMAT_R8G8B8A8_UNORM;td.SampleDesc.Count=1;
    td.Usage=D3D11_USAGE_DEFAULT;td.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> texture,staging;ComPtr<ID3D11RenderTargetView> rtv;
    check(device->CreateTexture2D(&td,nullptr,texture.GetAddressOf()),"Tess target");
    check(device->CreateRenderTargetView(texture.Get(),nullptr,rtv.GetAddressOf()),"Tess RTV");
    td.Usage=D3D11_USAGE_STAGING;td.BindFlags=0;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    check(device->CreateTexture2D(&td,nullptr,staging.GetAddressOf()),"Tess staging");
    auto constants=[&](const void *data,UINT bytes) {
        D3D11_BUFFER_DESC d={};d.ByteWidth=bytes;d.Usage=D3D11_USAGE_IMMUTABLE;d.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA initial={data,0,0};ComPtr<ID3D11Buffer> buffer;
        check(device->CreateBuffer(&d,&initial,buffer.GetAddressOf()),"Tess CB");return buffer;
    };
    const float vsParams[]={.9f,.9f,0,0},dsParams[]={.8f,.65f,.5f,1,.025f,-.02f,0,0};
    auto vsCB=constants(vsParams,sizeof vsParams),dsCB=constants(dsParams,sizeof dsParams);
    D3D11_RASTERIZER_DESC rs={};rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;rs.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> raster;
    check(device->CreateRasterizerState(&rs,raster.GetAddressOf()),"Tess raster");
    D3D11_DEPTH_STENCIL_DESC dd={};dd.DepthFunc=D3D11_COMPARISON_ALWAYS;
    ComPtr<ID3D11DepthStencilState> noDepth;
    check(device->CreateDepthStencilState(&dd,noDepth.GetAddressOf()),"Tess no depth");
    struct Vertex {float x,y,pad0,pad1;};
    size_t totalPixels=0;unsigned cases=0;
    for(const auto &s:specs) {
        log(std::string("BEGIN tessellation: ")+s.domain+" "+s.partition);
        std::string code=R"(
cbuffer VSParams:register(b0) { float4 vsParams; };
cbuffer HSParams:register(b1) { float tessFactor; float hsScale; float2 hsPad; };
cbuffer DSParams:register(b2) { float4 dsTint; float4 dsOffset; };
struct CP { float2 p:POSITION; };
CP VS(float2 p:POSITION,float2 instanceOffset:OFFSET) { CP o; o.p=p*vsParams.xy+vsParams.zw+instanceOffset; return o; }
)";
        bool tri=s.cp==3;
        code+=tri ?
            "struct PC {float edge[3]:SV_TessFactor;float inside:SV_InsideTessFactor;};\n" :
            "struct PC {float edge[4]:SV_TessFactor;float inside[2]:SV_InsideTessFactor;};\n";
        code+="PC Patch(InputPatch<CP,"+std::to_string(s.cp)+"> p,uint id:SV_PrimitiveID) {PC o;";
        code+=tri ?
            "o.edge[0]=o.edge[1]=o.edge[2]=tessFactor;o.inside=tessFactor;return o;}\n" :
            "o.edge[0]=o.edge[1]=o.edge[2]=o.edge[3]=tessFactor;o.inside[0]=o.inside[1]=tessFactor;return o;}\n";
        code+="[domain(\""+std::string(s.domain)+"\")][partitioning(\""+s.partition+
              "\")][outputtopology(\"triangle_cw\")][outputcontrolpoints("+std::to_string(s.cp)+
              ")][patchconstantfunc(\"Patch\")][maxtessfactor(16.0)]\n";
        code+="CP HS(InputPatch<CP,"+std::to_string(s.cp)+"> p,uint id:SV_OutputControlPointID) "
              "{CP o;o.p=p[id].p*hsScale;return o;}\n";
        code+="struct V {float4 p:SV_Position;float3 c:COLOR;};\n[domain(\""+std::string(s.domain)+"\")]\n";
        code+="V DS(PC pc,float"+std::string(tri ? "3" : "2")+" uv:SV_DomainLocation,"
              "const OutputPatch<CP,"+std::to_string(s.cp)+"> p) {V o;";
        code+=tri ?
            "o.p=float4(p[0].p*uv.x+p[1].p*uv.y+p[2].p*uv.z+dsOffset.xy,0,1);"
            "o.c=uv*uv*dsTint.rgb;return o;}\n" :
            "o.p=float4(lerp(lerp(p[0].p,p[2].p,uv.x),lerp(p[1].p,p[3].p,uv.x),uv.y)+dsOffset.xy,0,1);"
            "float3 q=float3(uv,1-uv.x);o.c=q*q*dsTint.rgb;return o;}\n";
        code+="float4 PS(V i):SV_Target {return float4(i.c,1);}\n";
        auto compileTess=[&](const char *entry,const char *target) {
            ComPtr<ID3DBlob> result,error;
            HRESULT hr=compileHSDS(code.data(),code.size(),"tessellation.hlsl",nullptr,nullptr,
                                 entry,target,D3DCOMPILE_ENABLE_STRICTNESS,0,
                                 result.GetAddressOf(),error.GetAddressOf());
            if(error) log(std::string((char *)error->GetBufferPointer(),error->GetBufferSize()));
            check(hr,entry);return result;
        };
        auto vcode=compileTess("VS","vs_5_0"),hcode=compileTess("HS","hs_5_0");
        auto dcode=compileTess("DS","ds_5_0"),pcode=compileTess("PS","ps_5_0");
        ComPtr<ID3D11VertexShader> vs;ComPtr<ID3D11HullShader> hs;
        ComPtr<ID3D11DomainShader> ds;ComPtr<ID3D11PixelShader> ps;
        check(device->CreateVertexShader(vcode->GetBufferPointer(),vcode->GetBufferSize(),nullptr,vs.GetAddressOf()),"Tess VS");
        check(device->CreateHullShader(hcode->GetBufferPointer(),hcode->GetBufferSize(),nullptr,hs.GetAddressOf()),"Tess HS");
        check(device->CreateDomainShader(dcode->GetBufferPointer(),dcode->GetBufferSize(),nullptr,ds.GetAddressOf()),"Tess DS");
        check(device->CreatePixelShader(pcode->GetBufferPointer(),pcode->GetBufferSize(),nullptr,ps.GetAddressOf()),"Tess PS");
        D3D11_INPUT_ELEMENT_DESC elements[]={
            {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"OFFSET",0,DXGI_FORMAT_R32G32_FLOAT,1,0,D3D11_INPUT_PER_INSTANCE_DATA,1},
        };
        ComPtr<ID3D11InputLayout> layout;
        check(device->CreateInputLayout(elements,2,vcode->GetBufferPointer(),vcode->GetBufferSize(),layout.GetAddressOf()),"Tess layout");
        const float instanceOffsets[][2]={{99,99},{0,0},{-.405f,0},{.405f,0}};
        D3D11_BUFFER_DESC instDesc={};instDesc.ByteWidth=sizeof instanceOffsets;
        instDesc.Usage=D3D11_USAGE_IMMUTABLE;instDesc.BindFlags=D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA instInitial={instanceOffsets,0,0};ComPtr<ID3D11Buffer> instBuffer;
        check(device->CreateBuffer(&instDesc,&instInitial,instBuffer.GetAddressOf()),"Tess per-instance buffer");
        const float instancedVsParams[]={.9f*.42f,.9f,0,0};
        auto instancedVsCB=constants(instancedVsParams,sizeof instancedVsParams);
        for(unsigned mode=0;mode<8;++mode) for(float factor:{0.0f,1.0f,8.0f}) {
            // fractional_even cannot produce a single-segment patch.
            if(factor==1 && std::string(s.partition)=="fractional_even") continue;
            bool tiled=mode>=6;
            unsigned patches=tiled ? 40 : (mode==2 ? 2 : 1);
            unsigned instances=mode>=3 && !tiled ? 2 : 1;
            unsigned visiblePatches=patches*instances;
            bool index32=mode==2 || mode==5 || mode==7,indexed=mode!=0 && mode!=3 && mode!=6;
            std::vector<Vertex> vertices={{99,99,0,0},{99,99,0,0}};
            for(unsigned patch=0;patch<patches;++patch) {
                const float coords[][2]={{-.8f,-.8f},{tri ? 0.0f : -.8f,.8f},
                                        {.8f,-.8f},{.8f,.8f}};
                for(unsigned i=0;i<s.cp;++i)
                    vertices.push_back({coords[i][0]*(tiled ? .12f : (patches==2 ? .42f : 1))+
                                        (tiled ? -.875f+.25f*(patch%8) :
                                                 (patches==2 ? (patch ? .45f : -.45f) : 0)),
                                        coords[i][1]*(tiled ? .2f : 1)+
                                        (tiled ? -.8f+.4f*(patch/8) : 0),0,0});
            }
            D3D11_BUFFER_DESC bd={};bd.ByteWidth=UINT(vertices.size()*sizeof(Vertex));
            bd.Usage=D3D11_USAGE_IMMUTABLE;bd.BindFlags=D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA initial={vertices.data(),0,0};ComPtr<ID3D11Buffer> vb;
            check(device->CreateBuffer(&bd,&initial,vb.GetAddressOf()),"Tess VB");
            std::vector<uint32_t> wide={61111,60000};
            std::vector<uint16_t> narrow={61111,60000};
            for(unsigned i=0;i<s.cp*patches;++i) {wide.push_back(i+2);narrow.push_back(uint16_t(i+2));}
            bd.ByteWidth=UINT(index32 ? wide.size()*4 : narrow.size()*2);bd.BindFlags=D3D11_BIND_INDEX_BUFFER;
            initial.pSysMem=index32 ? (void *)wide.data() : (void *)narrow.data();ComPtr<ID3D11Buffer> ib;
            check(device->CreateBuffer(&bd,&initial,ib.GetAddressOf()),"Tess IB");
            const float hsParams[]={factor,.85f,0,0};auto hsCB=constants(hsParams,sizeof hsParams);
            context->ClearState();context->IASetInputLayout(layout.Get());
            ID3D11Buffer *v=vb.Get();UINT stride=sizeof(Vertex),offset=sizeof(Vertex);
            context->IASetVertexBuffers(0,1,&v,&stride,&offset);
            v=instBuffer.Get();stride=8;offset=8;context->IASetVertexBuffers(1,1,&v,&stride,&offset);
            context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY(32+s.cp));
            context->VSSetShader(vs.Get(),nullptr,0);context->HSSetShader(hs.Get(),nullptr,0);
            context->DSSetShader(ds.Get(),nullptr,0);context->PSSetShader(ps.Get(),nullptr,0);
            v=instances>1 ? instancedVsCB.Get() : vsCB.Get();context->VSSetConstantBuffers(0,1,&v);
            v=hsCB.Get();context->HSSetConstantBuffers(1,1,&v);
            v=dsCB.Get();context->DSSetConstantBuffers(2,1,&v);
            context->RSSetState(raster.Get());context->OMSetDepthStencilState(noDepth.Get(),0);
            ID3D11RenderTargetView *target=rtv.Get();context->OMSetRenderTargets(1,&target,nullptr);
            const float black[]={0,0,0,1};context->ClearRenderTargetView(target,black);
            D3D11_VIEWPORT vp={0,0,256,128,0,1};context->RSSetViewports(1,&vp);
            D3D11_RECT rect={0,0,256,128};context->RSSetScissorRects(1,&rect);
            if(!indexed) context->DrawInstanced(s.cp*patches,instances,1,instances>1 ? 1 : 0);
            else {
                context->IASetIndexBuffer(ib.Get(),index32 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT,
                                         index32 ? 4 : 2);
                context->DrawIndexedInstanced(s.cp*patches,instances,1,-1,instances>1 ? 1 : 0);
            }
            context->CopyResource(staging.Get(),texture.Get());D3D11_MAPPED_SUBRESOURCE mapped={};
            check(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped),"Tess Map");
            size_t checked=0,mismatches=0,colored=0;
            for(unsigned y=0;y<128;++y) for(unsigned x=0;x<256;++x) {
                const uint8_t *pixel=(uint8_t *)mapped.pData+y*mapped.RowPitch+x*4;
                colored+=pixel[0]!=0 || pixel[1]!=0 || pixel[2]!=0;
                if(factor==0) {mismatches+=pixel[0]!=0 || pixel[1]!=0 || pixel[2]!=0;++checked;continue;}
                float px=((x+.5f)/256*2-1-.025f)/(.9f*.85f);
                float py=(1-(y+.5f)/128*2+.02f)/(.9f*.85f);
                for(unsigned patch=0;patch<visiblePatches;++patch) {
                    float centerX=tiled ? -.875f+.25f*(patch%8) : (visiblePatches==2 ? (patch ? .45f : -.45f) : 0);
                    float centerY=tiled ? -.8f+.4f*(patch/8) : 0;
                    float localX=(px-centerX)/(tiled ? .12f : (visiblePatches==2 ? .42f : 1));
                    float localY=(py-centerY)/(tiled ? .2f : 1);
                    float q[3];
                    if(tri) {
                        q[1]=(localY+.8f)/1.6f;
                        q[2]=(localX+.8f-.8f*q[1])/1.6f;
                        q[0]=1-q[1]-q[2];
                    } else {q[0]=(localX+.8f)/1.6f;q[1]=(localY+.8f)/1.6f;q[2]=1-q[0];}
                    bool inside=tri ? q[0]>.16f && q[1]>.16f && q[2]>.16f :
                                      q[0]>.16f && q[0]<.84f && q[1]>.16f && q[1]<.84f;
                    if(!inside) continue;
                    const float tint[]={.8f,.65f,.5f};
                    for(unsigned c=0;c<3;++c) {
                        float expected=(factor==1 ? q[c] : q[c]*q[c])*tint[c]*255;
                        mismatches+=std::abs(float(pixel[c])-expected)>(factor==1 ? 2 : 8);
                    }
                    mismatches+=pixel[3]!=255;++checked;
                }
            }
            context->Unmap(staging.Get(),0);
            if(!checked || mismatches || (factor>0 && !colored))
                throw std::runtime_error(std::string("FAIL tessellation: ")+s.domain+" "+s.partition+
                    " mode="+std::to_string(mode)+" factor="+std::to_string(factor)+
                    " mismatches="+std::to_string(mismatches)+" colored="+std::to_string(colored));
            totalPixels+=checked;++cases;
            log(std::string("PASS tessellation: ")+s.domain+" "+s.partition+
                " mode="+std::to_string(mode)+" factor="+std::to_string(factor)+
                " patches="+std::to_string(patches)+" instances="+std::to_string(instances)+
                " pixels="+std::to_string(checked));
        }
    }
    context->ClearState();context->Flush();
    log("PASS tessellation summary: cases="+std::to_string(cases)+" pixels="+std::to_string(totalPixels));
}
