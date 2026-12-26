#version 450 core
struct Particle { vec4 pos; vec4 vel; };
layout(std430, binding = 0) readonly buffer ParticleBuffer { Particle particles[]; };

uniform mat4 uView;
uniform mat4 uProj;
uniform float uPointSize;
uniform float uAudioBass;
uniform float uAudioReact;

out float vSpeed;

void main(){
  Particle p = particles[gl_VertexID];
  vec4 world = vec4(p.pos.xyz, 1.0);
  vec4 viewPos = uView * world;
  gl_Position = uProj * viewPos;

  float dist = max(length(viewPos.xyz), 1.0);
  // bass makes the whole cloud "breathe" (point size pulsation)
  gl_PointSize = clamp(uPointSize * (220.0 / dist) * (1.0 + uAudioReact * uAudioBass * 0.6), 1.0, 64.0);
  vSpeed = length(p.vel.xyz);
}