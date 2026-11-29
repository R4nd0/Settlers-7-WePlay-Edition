#pragma once
// Authored fixture matrices; this generator is never part of a runtime pass.
#include <array>
#include <cmath>
#include <utility>
namespace DepthFixture {
using Matrix=std::array<float,16>;
inline Matrix Camera(double near_z,double far_z,bool reversed,bool infinite,double yaw,double offset,double eye_z){
    const double a=infinite?(reversed?0:1):reversed?near_z/(near_z-far_z):far_z/(far_z-near_z);
    const double b=infinite?(reversed?near_z:-near_z):reversed?far_z*near_z/(far_z-near_z):-far_z*near_z/(far_z-near_z);
    const double c=std::cos(yaw),s=std::sin(yaw);
    const double view[4][4]{{c,0,s,-s*eye_z},{0,1,0,0},{-s,0,c,-c*eye_z},{0,0,0,1}};
    const double projection[4][4]{{1.3,0,offset,0},{0,1.7,-offset,0},{0,0,a,b},{0,0,1,0}};
    Matrix matrix{};for(unsigned row=0;row<4;++row)for(unsigned col=0;col<4;++col){double value=0;
        for(unsigned k=0;k<4;++k)value+=projection[row][k]*view[k][col];matrix[col*4+row]=static_cast<float>(value);}return matrix;
}
// Solve only the x/y/w rows; device Z is intentionally absent from this inverse.
inline bool World(const Matrix& m,double clip_x,double clip_y,double clip_w,std::array<float,4>& world){
    const unsigned rows[]{0,1,3};double augmented[3][4]{};const double wanted[]{clip_x,clip_y,clip_w};
    for(unsigned row=0;row<3;++row){for(unsigned col=0;col<3;++col)augmented[row][col]=m[col*4+rows[row]];augmented[row][3]=wanted[row]-m[12+rows[row]];}
    for(unsigned col=0;col<3;++col){unsigned pivot=col;for(unsigned row=col+1;row<3;++row)if(std::fabs(augmented[row][col])>std::fabs(augmented[pivot][col]))pivot=row;
        if(std::fabs(augmented[pivot][col])<1e-12)return false;for(unsigned k=col;k<4;++k)std::swap(augmented[pivot][k],augmented[col][k]);
        const auto divisor=augmented[col][col];for(unsigned k=col;k<4;++k)augmented[col][k]/=divisor;
        for(unsigned row=0;row<3;++row)if(row!=col){const auto factor=augmented[row][col];for(unsigned k=col;k<4;++k)augmented[row][k]-=factor*augmented[col][k];}}
    for(unsigned row=0;row<3;++row)world[row]=static_cast<float>(augmented[row][3]);world[3]=1;return true;
}
inline std::array<double,4> Clip(const Matrix& m,const std::array<float,4>& world){std::array<double,4> result{};
    for(unsigned row=0;row<4;++row)for(unsigned col=0;col<4;++col)result[row]+=static_cast<double>(m[col*4+row])*world[col];return result;}
}
