#pragma once

namespace WorldShaders {
inline constexpr const char *propagation = R"GLSL(
#version 120
uniform sampler2D lightField;
uniform sampler2D sources;
uniform vec2 texel;
uniform float distance;
uniform float inputFlipped;
vec4 sampleLight(vec2 uv) {
  uv=clamp(uv,texel*.5,vec2(1.0)-texel*.5);
  return texture2D(lightField,vec2(uv.x,mix(uv.y,1.0-uv.y,inputFlipped)));
}
void main() {
  vec2 uv=gl_TexCoord[0].xy;
  uv.y=mix(uv.y,1.0-uv.y,inputFlipped);
  vec4 source=texture2D(sources,uv);
  vec3 incoming=vec3(0.0);
  vec2 dx=vec2(texel.x*distance,0.0),dy=vec2(0.0,texel.y*distance);
  vec4 a=sampleLight(uv-dx),b=sampleLight(uv+dx),c=sampleLight(uv-dy),d=sampleLight(uv+dy);
  incoming=max(max(a.rgb,b.rgb),max(c.rgb,d.rgb));
  float attenuation=pow(.81,distance)*(1.0-source.a*.63);
  vec3 light=max(source.rgb,max(sampleLight(uv).rgb,incoming*attenuation));
  gl_FragColor=vec4(light,source.a);
}
)GLSL";

inline constexpr const char *material = R"GLSL(
#version 120
uniform sampler2D scene;
uniform sampler2D fields;
uniform sampler2D motion;
uniform sampler2D illumination;
uniform vec2 worldSize;
uniform float simulationTime;
uniform float daylight;
uniform float quality;
uniform float glowEnabled;
vec2 center(vec2 p) {return (clamp(floor(p),vec2(0.0),worldSize-vec2(1.0))+.5)/worldSize;}
vec4 field(vec2 p) {return texture2D(fields,center(p));}
vec3 picture(vec2 p) {vec2 uv=center(p);return texture2D(scene,vec2(uv.x,1.0-uv.y)).rgb;}
float kind(vec4 f) {return floor(f.r*255.0+.5);}
float solid(vec4 f) {float k=kind(f);return (k>0.5&&k<2.5)?f.g:0.0;}
float liquid(vec4 f) {float k=kind(f);return (k>2.5&&k<7.5)?f.g:0.0;}
float noise(vec2 p) {return fract(sin(dot(p,vec2(12.9898,78.233)))*43758.5453);}
void main() {
  vec2 p=floor(vec2(gl_TexCoord[0].x,1.0-gl_TexCoord[0].y)*worldSize);
  vec2 uv=center(p);
  vec4 f=texture2D(fields,uv);
  float k=kind(f),amount=f.g;
  vec3 color=picture(p);
  vec4 up=field(p+vec2(0.0,-1.0)),left=field(p+vec2(-1.0,0.0));
  vec4 down=field(p+vec2(0.0,1.0)),right=field(p+vec2(1.0,0.0));
  if(solid(f)>.5) {
    float cavity=(solid(up)+solid(left)+solid(down)+solid(right))*.25;
    float corner=solid(up)*solid(left);
    color*=1.0-.12*cavity-.07*corner;
    color+=vec3(.035,.043,.055)*(1.0-solid(up));
    color*=1.0-.075*(1.0-solid(down));
  }
  if(liquid(f)>0.0) {
    vec3 baseColor=color;
    vec4 flow=texture2D(motion,uv);
    vec2 velocity=(flow.rg-.5)*4.0;
    float speed=length(velocity);
    float surface=1.0-liquid(up);
    float shore=max(solid(left),solid(right));
    float depth=liquid(up)+liquid(field(p+vec2(0.0,-3.0)))+liquid(field(p+vec2(0.0,-7.0)));
    float phase=simulationTime*(.55+min(speed,1.0))+p.x*.19+p.y*.075;
    if(k<3.5) {
      color*=1.0-.045*depth;
      float ripple=sin(phase)*sin(phase*.63+1.3);
      vec2 refractCell=p+vec2(floor(ripple*1.25),0.0);
      if(liquid(field(refractCell))>.5)
        color=mix(color,picture(refractCell),.11);
      vec3 reflection=mix(vec3(.09,.15,.23),vec3(.40,.60,.69),daylight);
      color=mix(color,reflection,surface*.24);
      color+=vec3(.18,.29,.33)*surface*(.68+.32*sin(phase));
      float foam=surface*shore*smoothstep(.12,.8,speed)*step(.48,noise(p+floor(simulationTime*3.0)));
      color=mix(color,vec3(.68,.85,.86),foam*.56);
    } else if(k<4.5) {
      color*=vec3(.89,.91,.97);
      color+=vec3(.10,.09,.055)*surface*(.65+.35*sin(phase*.5));
    } else if(k<5.5) {
      color+=vec3(.12,.085,.025)*surface;
      color*=1.0-.025*depth;
    } else if(k<6.5) {
      float crust=step(.56,noise(floor(p*.5)+floor(simulationTime*.7)));
      float heat=clamp((f.b-.5)*2.0,0.0,1.0);
      color=mix(color,vec3(.24,.055,.027),crust*(.23+.15*(1.0-heat)));
      color+=vec3(.26,.11,.018)*(1.0-crust)*heat;
      color+=vec3(.13,.045,.006)*surface;
    } else {
      color+=vec3(.09,.17,.015)*surface;
      color*=1.0-.035*depth;
    }
    color=mix(baseColor,color,amount);
  }
  if(k>7.5&&k<8.5) {
    float flame=sin(p.y*.79+simulationTime*7.0+noise(p)*3.0)*.5+.5;
    color=mix(color,vec3(1.0,.72,.19),flame*.3);
  }
  vec3 light=texture2D(illumination,vec2(uv.x,1.0-uv.y)).rgb*glowEnabled;
  float exposure=mix(.62,.36,daylight);
  float opacity=solid(f)>.5?.82:1.0;
  color+=light*exposure*opacity;
  if(quality>1.5&&kind(f)<.5) {
    float heat=kind(down)>5.5&&kind(down)<6.5?down.b*liquid(down):0.0;
    if(heat>.7) {
      vec2 offset=vec2(step(.55,sin(p.y*.4+simulationTime*4.0))-.5,0.0);
      if(kind(field(p+offset))<.5)color=mix(color,picture(p+offset),.22);
    }
  }
  color=clamp(color,vec3(0.0),vec3(1.0));
  gl_FragColor=vec4(color,1.0)*gl_Color;
}
)GLSL";
}
