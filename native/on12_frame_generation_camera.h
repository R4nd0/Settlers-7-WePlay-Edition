#pragma once
// Camera position and basis for frame generation, derived from the game's
// world-to-clip matrix (D3D9 row-vector layout: element [input*4+output]).
// The w output is the view depth: w = dot(forward, p) + d with a unit forward
// vector (BuildDepth checks the same normalisation). The camera centre maps to
// clip x = y = w = 0. Right and up are the x and y outputs with their forward
// (jitter/offset) component removed.
#include <array>
#include <cmath>

namespace On12Graphics::Reconstruction {
struct CameraBasis {float position[3]{},up[3]{},right[3]{},forward[3]{};};
inline bool DeriveCameraBasis(const std::array<float,16>& m,CameraBasis& out)noexcept {
    out={};for(float v:m)if(!std::isfinite(v))return false;
    double f[3]{m[3],m[7],m[11]};const double fn=std::sqrt(f[0]*f[0]+f[1]*f[1]+f[2]*f[2]);
    if(!(std::fabs(fn-1)<=0.001))return false;for(double& v:f)v/=fn;
    auto axis=[&](unsigned j,double* a){double fd=0;for(unsigned i=0;i<3;++i){a[i]=m[i*4+j];fd+=a[i]*f[i];}
        double n=0;for(unsigned i=0;i<3;++i){a[i]-=fd*f[i];n+=a[i]*a[i];}n=std::sqrt(n);if(!(n>1e-8))return false;for(unsigned i=0;i<3;++i)a[i]/=n;return true;};
    double r[3],u[3];if(!axis(0,r)||!axis(1,u))return false;
    // Solve sum_i p_i * m[i*4+j] = -m[12+j] for j = 0 (x), 1 (y), 3 (w).
    const unsigned rows[3]{0,1,3};double a[3][4];
    for(unsigned k=0;k<3;++k){for(unsigned i=0;i<3;++i)a[k][i]=m[i*4+rows[k]];a[k][3]=-static_cast<double>(m[12+rows[k]]);}
    for(unsigned c=0;c<3;++c){unsigned p=c;for(unsigned k=c+1;k<3;++k)if(std::fabs(a[k][c])>std::fabs(a[p][c]))p=k;
        if(!(std::fabs(a[p][c])>1e-12))return false;if(p!=c)for(unsigned i=0;i<4;++i){const double t=a[c][i];a[c][i]=a[p][i];a[p][i]=t;}
        for(unsigned k=0;k<3;++k)if(k!=c){const double s=a[k][c]/a[c][c];for(unsigned i=c;i<4;++i)a[k][i]-=s*a[c][i];}}
    for(unsigned i=0;i<3;++i){const double p=a[i][3]/a[i][i];if(!std::isfinite(p))return false;out.position[i]=static_cast<float>(p);
        out.forward[i]=static_cast<float>(f[i]);out.right[i]=static_cast<float>(r[i]);out.up[i]=static_cast<float>(u[i]);}
    return true;
}
// Row-vector, row-major matrices for DLSS frame generation; identity until built.
struct GenerationMatrices {float view_to_clip[4][4]{{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}},clip_to_view[4][4]{{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}},
    clip_to_previous[4][4]{{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}},previous_to_clip[4][4]{{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}};};
inline bool InvertMatrix(const double (&m)[4][4],double (&out)[4][4])noexcept {
    double a[4][8]{};for(int r=0;r<4;++r)for(int c=0;c<4;++c){a[r][c]=m[r][c];a[r][c+4]=r==c;}
    for(int c=0;c<4;++c){int p=c;for(int r=c+1;r<4;++r)if(std::fabs(a[r][c])>std::fabs(a[p][c]))p=r;
        if(!(std::fabs(a[p][c])>1e-14))return false;for(int k=0;k<8;++k){const double t=a[c][k];a[c][k]=a[p][k];a[p][k]=t;}
        const double d=a[c][c];for(int k=0;k<8;++k)a[c][k]/=d;
        for(int r=0;r<4;++r)if(r!=c){const double f=a[r][c];for(int k=0;k<8;++k)a[r][k]-=f*a[c][k];}}
    for(int r=0;r<4;++r)for(int c=0;c<4;++c)out[r][c]=a[r][c+4];return true;
}
inline bool BuildGenerationMatrices(const std::array<float,16>& now,const std::array<float,16>& before,const CameraBasis& camera,GenerationMatrices& out)noexcept {
    double n[4][4],b[4][4],ni[4][4],bi[4][4],world[4][4]{},view[4][4],vi[4][4];
    for(int r=0;r<4;++r)for(int c=0;c<4;++c){n[r][c]=now[r*4+c];b[r][c]=before[r*4+c];}
    for(int c=0;c<3;++c){world[0][c]=camera.right[c];world[1][c]=camera.up[c];world[2][c]=camera.forward[c];world[3][c]=camera.position[c];}world[3][3]=1;
    auto multiply=[](const double (&x)[4][4],const double (&y)[4][4],double (&z)[4][4]){for(int r=0;r<4;++r)for(int c=0;c<4;++c){z[r][c]=0;for(int k=0;k<4;++k)z[r][c]+=x[r][k]*y[k][c];}};
    multiply(world,n,view);if(!InvertMatrix(n,ni)||!InvertMatrix(b,bi)||!InvertMatrix(view,vi))return false;
    double forth[4][4],back[4][4];multiply(ni,b,forth);multiply(bi,n,back);
    for(int r=0;r<4;++r)for(int c=0;c<4;++c){for(double v:{view[r][c],vi[r][c],forth[r][c],back[r][c]})if(!std::isfinite(v))return false;
        out.view_to_clip[r][c]=static_cast<float>(view[r][c]);out.clip_to_view[r][c]=static_cast<float>(vi[r][c]);out.clip_to_previous[r][c]=static_cast<float>(forth[r][c]);out.previous_to_clip[r][c]=static_cast<float>(back[r][c]);}
    return true;
}
}
