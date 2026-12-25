#version 450 core
// final composite: scene + bloom * intensity, exposure, ACES filmic, gamma
in vec2 vUV;
uniform sampler2D uScene;
uniform sampler2D uBloom;
uniform float uIntensity;
uniform float uExposure;
out vec3 fragColor;
vec3 aces(vec3 x){
  return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}
void main(){
  vec3 c = texture(uScene, vUV).rgb + texture(uBloom, vUV).rgb * uIntensity;
  c *= uExposure;
  c = aces(c);
  fragColor = pow(c, vec3(1.0 / 2.2));
}