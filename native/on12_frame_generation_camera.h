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
}
