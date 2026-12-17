#pragma once

namespace GpuPressureKernels {
inline constexpr const char *multigrid = R"GLSL(#version 430
layout(local_size_x=128)in;
struct Row{float diagonal,right,down,pad;};
layout(std430,binding=0)readonly buffer Matrix{Row a[];};
layout(std430,binding=1)readonly buffer RightHandSide{float rhs[];};
layout(std430,binding=2)buffer Solution{float solution[];};
layout(std430,binding=3)writeonly buffer Scratch{float scratch[];};
layout(std430,binding=4)buffer CoarseMatrix{Row coarseA[];};
layout(std430,binding=5)buffer CoarseRightHandSide{float coarseRhs[];};
layout(std430,binding=6)buffer CoarseSolution{float coarseSolution[];};
layout(std430,binding=7)coherent buffer BottomFactor{float factor[];};
layout(std430,binding=8)readonly buffer SolveState{float stateRz,stateRhsNorm,stateAlpha,stateBeta,stateResidualNorm;int stateDone,stateIterations,statePad;};
uniform uint width,height,coarseWidth,coarseHeight,mode;
shared float bottomValues[128];
shared float pivotFloor;

float product(uint i){
  uint x=i%width,y=i/width;
  precise float result=a[i].diagonal*solution[i];
  if(x>0)result-=a[i-1].right*solution[i-1];
  if(x+1<width)result-=a[i].right*solution[i+1];
  if(y>0)result-=a[i-width].down*solution[i-width];
  if(y+1<height)result-=a[i].down*solution[i+width];
  return result;
}

void main(){
  if(stateDone!=0)return;
  uint i=gl_GlobalInvocationID.x;
  if(mode==6||mode==7){
    uint count=width*height,thread=gl_LocalInvocationID.x;
    if(count==0||count>64||gl_WorkGroupID.x!=0)return;
    if(mode==6){
      for(uint entry=thread;entry<count*count;entry+=128)factor[entry]=0;
      bottomValues[thread]=thread<count?a[thread].diagonal:0;
      memoryBarrierBuffer();barrier();
      for(uint stride=64;stride>0;stride/=2){
        if(thread<stride)bottomValues[thread]=max(bottomValues[thread],bottomValues[thread+stride]);
        barrier();
      }
      if(thread==0)pivotFloor=sqrt(max(0,bottomValues[0]))*1e-3;
      barrier();
      for(uint column=0;column<count;++column){
        if(thread==column){
          precise float diagonal=a[column].diagonal;
          for(uint j=0;j<column;++j)diagonal-=factor[column*count+j]*factor[column*count+j];
          float pivot=sqrt(max(0,diagonal));
          factor[column*count+column]=pivot>pivotFloor?pivot:0;
        }
        memoryBarrierBuffer();barrier();
        if(thread>column&&thread<count){
          precise float value=0;
          if(thread==column+1&&thread%width!=0)value=-a[column].right;
          else if(thread==column+width)value=-a[column].down;
          for(uint j=0;j<column;++j)value-=factor[thread*count+j]*factor[column*count+j];
          float pivot=factor[column*count+column];
          factor[thread*count+column]=pivot>0?value/pivot:0;
        }
        memoryBarrierBuffer();barrier();
      }
    }else{
      bottomValues[thread]=thread<count&&a[thread].diagonal>0?rhs[thread]:0;
      barrier();
      for(uint column=0;column<count;++column){
        if(thread==column){
          float pivot=factor[column*count+column];
          bottomValues[column]=pivot>0?bottomValues[column]/pivot:0;
        }
        barrier();
        if(thread>column&&thread<count)bottomValues[thread]-=factor[thread*count+column]*bottomValues[column];
        barrier();
      }
      for(int column=int(count)-1;column>=0;--column){
        if(int(thread)==column){
          float pivot=factor[uint(column)*count+uint(column)];
          bottomValues[column]=pivot>0?bottomValues[column]/pivot:0;
        }
        barrier();
        if(int(thread)<column)bottomValues[thread]-=factor[uint(column)*count+thread]*bottomValues[column];
        barrier();
      }
      if(thread<count)solution[thread]=bottomValues[thread];
    }
    return;
  }
  if(mode==3||mode==5){
    if(i>=coarseWidth*coarseHeight)return;
    uint startX=(i%coarseWidth)*2,startY=(i/coarseWidth)*2;
    if(mode==3){
      precise float sum=0;
      for(uint dy=0;dy<2;++dy)for(uint dx=0;dx<2;++dx){
        uint x=startX+dx,y=startY+dy;
        if(x<width&&y<height){
          uint fine=y*width+x;
          if(a[fine].diagonal>0)sum+=rhs[fine]-product(fine);
        }
      }
      coarseRhs[i]=coarseA[i].diagonal>0?sum:0;
      coarseSolution[i]=0;
    }else{
      precise float diagonal=0,right=0,down=0;
      for(uint dy=0;dy<2;++dy)for(uint dx=0;dx<2;++dx){
        uint x=startX+dx,y=startY+dy;
        if(x>=width||y>=height)continue;
        uint fine=y*width+x;
        if(a[fine].diagonal<=0)continue;
        float left=x>0?a[fine-1].right:0;
        float up=y>0?a[fine-width].down:0;
        float r=x+1<width?a[fine].right:0;
        float d=y+1<height?a[fine].down:0;
        precise float slack=a[fine].diagonal-left-r-up-d;
        diagonal+=max(0,slack);
        if(dx==0)diagonal+=left;
        else{diagonal+=r;right+=r;}
        if(dy==0)diagonal+=up;
        else{diagonal+=d;down+=d;}
      }
      coarseA[i]=Row(diagonal,right,down,0);
    }
    return;
  }
  if(i>=width*height)return;
  if(mode==0){solution[i]=0;}
  else if(mode==1){
    precise float value=0;
    if(a[i].diagonal>0)value=solution[i]+(2.0/3.0)*(rhs[i]-product(i))/a[i].diagonal;
    scratch[i]=value;
  }else if(mode==4){
    if(a[i].diagonal>0)solution[i]+=coarseSolution[(i/width/2)*coarseWidth+(i%width)/2];
    else solution[i]=0;
  }
}
)GLSL";

inline constexpr const char *pcg = R"GLSL(#version 430
layout(local_size_x=128)in;
struct Row{float diagonal,right,down,pad;};
layout(std430,binding=0)readonly buffer Matrix{Row a[];};
layout(std430,binding=1)buffer Solution{float solution[];};
layout(std430,binding=2)buffer Residual{float residual[];};
layout(std430,binding=3)buffer Direction{float direction[];};
layout(std430,binding=4)buffer Product{float multiplied[];};
layout(std430,binding=5)readonly buffer Preconditioned{float preconditioned[];};
layout(std430,binding=6)readonly buffer RightHandSide{float rhs[];};
layout(std430,binding=7)buffer Partial{vec4 partial[];};
layout(std430,binding=8)buffer State{
  float rz,rhsNorm,alpha,beta,residualNorm;
  int done,iterations,padding;
};
uniform uint width,height,groups,mode,initializeDirection;
shared vec4 sums[128];

void reduce(vec4 value){
  uint thread=gl_LocalInvocationID.x;
  sums[thread]=value;barrier();
  for(uint stride=64;stride>0;stride/=2){
    if(thread<stride)sums[thread]+=sums[thread+stride];
    barrier();
  }
}
float product(uint i,bool useDirection){
  uint x=i%width,y=i/width;
  precise float result=a[i].diagonal*(useDirection?direction[i]:solution[i]);
  if(x>0)result-=a[i-1].right*(useDirection?direction[i-1]:solution[i-1]);
  if(x+1<width)result-=a[i].right*(useDirection?direction[i+1]:solution[i+1]);
  if(y>0)result-=a[i-width].down*(useDirection?direction[i-width]:solution[i-width]);
  if(y+1<height)result-=a[i].down*(useDirection?direction[i+width]:solution[i+width]);
  return result;
}
bool invalid(float value){return isnan(value)||isinf(value);}
void main(){
  uint i=gl_GlobalInvocationID.x,thread=gl_LocalInvocationID.x;
  vec4 value=vec4(0);
  if(mode==1||mode==3||mode==5||mode==7){
    for(uint index=thread;index<groups;index+=128)value+=partial[index];
    reduce(value);
    if(thread==0){
      if(mode==1){
        rz=0;alpha=0;beta=0;rhsNorm=sums[0].y;residualNorm=sums[0].z;iterations=0;
        done=invalid(rhsNorm)||invalid(residualNorm)?3:
          residualNorm<=max(1e-14,rhsNorm*1e-10)?1:0;
      }else if(done==0){
        if(mode==3){
          if(invalid(sums[0].x)||sums[0].x<=1e-30)done=2;
          else alpha=rz/sums[0].x;
        }else if(mode==5){
          residualNorm=sums[0].z;++iterations;
          if(invalid(residualNorm))done=3;
          else if(residualNorm<=max(1e-14,rhsNorm*1e-10))done=1;
        }else{
          float next=sums[0].x;
          if(invalid(next)||next<=0)done=2;
          else{beta=initializeDirection!=0?0:next/rz;rz=next;}
        }
      }
    }
    return;
  }
  if(mode==8){
    if(i<width*height&&done==0){
      precise float updated=initializeDirection!=0?preconditioned[i]:preconditioned[i]+beta*direction[i];
      direction[i]=updated;
    }
    return;
  }
  if(i<width*height){
    if(mode==0){
      precise float r=a[i].diagonal>0?rhs[i]-product(i,false):0;
      residual[i]=r;
      value=vec4(0,rhs[i]*rhs[i],r*r,0);
    }else if(done==0){
      if(mode==2){
        multiplied[i]=product(i,true);value.x=direction[i]*multiplied[i];
      }else if(mode==4){
        precise float x=solution[i]+alpha*direction[i];
        precise float r=residual[i]-alpha*multiplied[i];
        solution[i]=x;residual[i]=r;value.z=r*r;
      }else if(mode==6){value.x=residual[i]*preconditioned[i];}
    }
  }
  reduce(value);
  if(thread==0)partial[gl_WorkGroupID.x]=sums[0];
}
)GLSL";
}
