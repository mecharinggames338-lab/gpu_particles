#version 450 core
// bloom bright pass: keep only what exceeds the threshold (soft knee)
in vec2 vUV;
uniform sampler2D uTex;
uniform float uThreshold;
out vec3 fragColor;
void main(){
  vec3 c = texture(uTex, vUV).rgb;
  float b = max(c.r, max(c.g, c.b));
  float w = max(b - uThreshold, 0.0) / max(b, 1e-4);
  fragColor = c * w;
}