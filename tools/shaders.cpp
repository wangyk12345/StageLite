// Build-time compiler. The portable executable contains DXBC, not an HLSL compiler.
#include <windows.h>
#include <d3dcompiler.h>
#include <cstdio>
#include <vector>
int main(){
    FILE* src=fopen("src/glass.hlsl","rb");if(!src)return 1;
    fseek(src,0,SEEK_END);std::vector<char> code(ftell(src));rewind(src);
    if(fread(code.data(),1,code.size(),src)!=code.size())return 1;
    fclose(src);
    FILE* out=fopen("build/glass_shaders.h","wb");if(!out)return 1;
    fputs("#pragma once\nnamespace optics {\n",out);
    for(const char* entry:{"vertex","reduce","horizontal","vertical","glass","changed"}){
        ID3DBlob *shader=nullptr,*error=nullptr;
        HRESULT hr=D3DCompile(code.data(),code.size(),"glass.hlsl",nullptr,nullptr,entry,
            !strcmp(entry,"vertex")?"vs_4_0":"ps_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&shader,&error);
        if(error){fprintf(stderr,"%s\n",(char*)error->GetBufferPointer());error->Release();}
        if(FAILED(hr))return 2;
        fprintf(out,"inline constexpr unsigned char %s[]={",entry);
        auto data=(unsigned char*)shader->GetBufferPointer();
        for(size_t i=0;i<shader->GetBufferSize();i++)fprintf(out,"%s%u,",i%32?"":"\n",data[i]);
        fputs("};\n",out);shader->Release();
    }
    fputs("}\n",out);return fclose(out);
}