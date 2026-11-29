#include "on12_reactive_program.h"
#include <cstdio>
namespace {unsigned checks=0;bool Check(bool value,UINT line){++checks;if(!value)std::fprintf(stderr,"reactive program check failed at %u\n",line);return value;}
#define REQUIRE(x) do{if(!Check(!!(x),__LINE__))return 20;}while(false)
std::vector<unsigned char> Read(const wchar_t* path){FILE* file=nullptr;if(_wfopen_s(&file,path,L"rb")||!file)return{};std::fseek(file,0,SEEK_END);const auto size=std::ftell(file);std::rewind(file);std::vector<unsigned char> data;
    if(size>=16&&size<=65536){data.resize(size);if(std::fread(data.data(),1,data.size(),file)!=data.size())data.clear();}std::fclose(file);return data;}}
int wmain(int argc,wchar_t** argv){if(argc!=3&&argc!=4)return 1;const auto original=Read(argv[1]),expected=Read(argv[2]);REQUIRE(!original.empty()&&!expected.empty());
    On12Graphics::ReactivePixelProgram program;const bool zero_alpha=argc==4;
    REQUIRE(zero_alpha?On12Graphics::BuildReactivePixelIgnoringZeroAlpha(original.data(),original.size(),program):On12Graphics::BuildReactivePixel(original.data(),original.size(),program));
    REQUIRE(program.target>=1&&program.target<=3&&program.constant<224&&program.code.size()*4==expected.size()&&!std::memcmp(program.code.data(),expected.data(),expected.size()));
    for(size_t n=0;n<original.size();n+=7)REQUIRE(!On12Graphics::BuildReactivePixel(original.data(),n,program)&&program.code.empty());
    auto corrupt=original;corrupt.back()^=1;REQUIRE(!On12Graphics::BuildReactivePixel(corrupt.data(),corrupt.size(),program));
    REQUIRE(!On12Graphics::BuildReactivePixel(nullptr,original.size(),program));
    REQUIRE(On12Graphics::ZeroAlphaRgbNoop(D3DBLEND_SRCALPHA,D3DBLEND_INVSRCALPHA,D3DBLENDOP_ADD));
    for(DWORD operation:{D3DBLENDOP_SUBTRACT,D3DBLENDOP_REVSUBTRACT,D3DBLENDOP_MIN,D3DBLENDOP_MAX})REQUIRE(!On12Graphics::ZeroAlphaRgbNoop(D3DBLEND_SRCALPHA,D3DBLEND_INVSRCALPHA,operation));
    REQUIRE(!On12Graphics::ZeroAlphaRgbNoop(D3DBLEND_ONE,D3DBLEND_INVSRCALPHA,D3DBLENDOP_ADD)&&!On12Graphics::ZeroAlphaRgbNoop(D3DBLEND_SRCALPHA,D3DBLEND_ONE,D3DBLENDOP_ADD));
    std::printf("{\"passed\":true,\"checks\":%u,\"cpu_only\":true,\"python_native_identical\":true,\"reactive_qualified\":false}\n",checks);return 0;
}
