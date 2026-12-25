#version 450 core
// separable 9-tap Gaussian blur; uDir = direction * radius / resolution
in vec2 vUV;
uniform sampler2D uTex;
uniform vec2 uDir;
out vec3 fragColor;
void main(){
  vec3 c = texture(uTex, vUV).rgb * 0.1716;
  c += (texture(uTex, vUV + uDir).rgb       + texture(uTex, vUV - uDir).rgb)       * 0.1584;
  c += (texture(uTex, vUV + 2.0 * uDir).rgb + texture(uTex, vUV - 2.0 * uDir).rgb) * 0.1246;
  c += (texture(uTex, vUV + 3.0 * uDir).rgb + texture(uTex, vUV - 3.0 * uDir).rgb) * 0.0835;
  c += (texture(uTex, vUV + 4.0 * uDir).rgb + texture(uTex, vUV - 4.0 * uDir).rgb) * 0.0477;
  fragColor = c;
}