// Synthetic check of DeriveCameraBasis: build a left-handed D3D9 view and a
// jittered perspective projection, multiply them (row vectors) and compare the
// derived camera with the known eye and axes.
#include "on12_frame_generation_camera.h"
#include <cstdio>
using On12Graphics::Reconstruction::CameraBasis;
using On12Graphics::Reconstruction::DeriveCameraBasis;
namespace {
using M=std::array<double,16>;
void Normalize(double* v){const double n=std::sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);for(int i=0;i<3;++i)v[i]/=n;}
void Cross(const double* a,const double* b,double* o){o[0]=a[1]*b[2]-a[2]*b[1];o[1]=a[2]*b[0]-a[0]*b[2];o[2]=a[0]*b[1]-a[1]*b[0];}
M Multiply(const M& a,const M& b){M o{};for(int r=0;r<4;++r)for(int c=0;c<4;++c)for(int k=0;k<4;++k)o[r*4+c]+=a[r*4+k]*b[k*4+c];return o;}
bool Close(const float* a,const double* b,double tolerance){for(int i=0;i<3;++i)if(std::fabs(a[i]-b[i])>tolerance)return false;return true;}
bool Case(const double eye[3],const double target[3],double jx,double jy,bool reversed){
    double z[3]{target[0]-eye[0],target[1]-eye[1],target[2]-eye[2]};Normalize(z);const double world_up[3]{0,1,0};
    double x[3];Cross(world_up,z,x);Normalize(x);double y[3];Cross(z,x,y);
    M view{x[0],y[0],z[0],0, x[1],y[1],z[1],0, x[2],y[2],z[2],0,
           -(x[0]*eye[0]+x[1]*eye[1]+x[2]*eye[2]),-(y[0]*eye[0]+y[1]*eye[1]+y[2]*eye[2]),-(z[0]*eye[0]+z[1]*eye[1]+z[2]*eye[2]),1};
    const double n=0.5,f=5000,h=1/std::tan(0.4),w=h/1.7777;const double a=reversed?n/(n-f):f/(f-n),b=reversed?-f*n/(n-f):-n*f/(f-n);
    M projection{w,0,0,0, 0,h,0,0, jx,jy,a,1, 0,0,b,0};
    const M vp=Multiply(view,projection);std::array<float,16> m{};for(int i=0;i<16;++i)m[i]=static_cast<float>(vp[i]);
    CameraBasis basis;if(!DeriveCameraBasis(m,basis))return false;
    const double tolerance=1e-3*(1+std::fabs(eye[0])+std::fabs(eye[1])+std::fabs(eye[2]));
    return Close(basis.position,eye,tolerance)&&Close(basis.forward,z,1e-4)&&Close(basis.right,x,1e-4)&&Close(basis.up,y,1e-4);
}
}
// The DLSS matrices: view to clip is the projection itself, and a world point's
// clip position of this frame maps to its position of the previous one.
bool Motion(){
    using namespace On12Graphics::Reconstruction;const double w=1.4,h=2.4,a=1.0002,b=-0.50005;std::array<float,16> now{},before{};
    auto camera=[&](std::array<float,16>& m,double x,double z){const M v{1,0,0,0, 0,1,0,0, 0,0,1,0, -x,-50,-z,1},p{w,0,0,0, 0,h,0,0, 0,0,a,1, 0,0,b,0};const M o=Multiply(v,p);for(int i=0;i<16;++i)m[i]=static_cast<float>(o[i]);};
    camera(now,120,-300);camera(before,116,-303);CameraBasis basis;GenerationMatrices g;if(!DeriveCameraBasis(now,basis)||!BuildGenerationMatrices(now,before,basis,g))return false;
    const double expected[4][4]{{w,0,0,0},{0,h,0,0},{0,0,a,1},{0,0,b,0}};for(int r=0;r<4;++r)for(int c=0;c<4;++c)if(std::fabs(g.view_to_clip[r][c]-expected[r][c])>1e-3)return false;
    const double p[4]{150,20,100,1};double x[4]{},y[4]{},z[4]{};for(int c=0;c<4;++c)for(int k=0;k<4;++k){x[c]+=p[k]*now[k*4+c];y[c]+=p[k]*before[k*4+c];}
    for(int c=0;c<4;++c)for(int k=0;k<4;++k)z[c]+=x[k]*g.clip_to_previous[k][c];
    for(int c=0;c<3;++c)if(std::fabs(z[c]/z[3]-y[c]/y[3])>1e-3)return false;
    return !BuildGenerationMatrices(std::array<float,16>{},before,basis,g);
}
int main(){
    const double eyes[][3]{{0,0,0},{100,250,-80},{28000,4200,87000}};const double targets[][3]{{0,0,1},{130,180,-20},{28500,0,87600}};
    int passed=0,total=0;
    for(int e=0;e<3;++e)for(int j=0;j<3;++j)for(int r=0;r<2;++r){++total;const double jx=j*0.0003,jy=-j*0.0002;if(Case(eyes[e],targets[e],jx,jy,r!=0))++passed;else std::printf("failed eye %d jitter %d reversed %d\n",e,j,r);}
    std::array<float,16> bad{};CameraBasis basis;++total;if(!DeriveCameraBasis(bad,basis))++passed;
    ++total;if(Motion())++passed;
    std::printf("{\"passed\":%s,\"checks\":%d,\"failed\":%d}\n",passed==total?"true":"false",total,total-passed);return passed==total?0:1;
}
