#version 450 core
// motion trails: fade the previous frame, cut faint tails so the
// background stays pure black instead of turning gray
in vec2 vUV;
uniform sampler2D uTex;
uniform float uDecay;
out vec3 fragColor;
void main(){
  vec3 c = texture(uTex, vUV).rgb * uDecay;
  if (max(c.r, max(c.g, c.b)) < 0.002) c = vec3(0.0);
  fragColor = c;
}