#version 450 core
// final composite: scene + bloom * intensity, exposure, ACES filmic, gamma
in vec2 vUV;
uniform sampler2D uScene;
uniform sampler2D uBloom;
uniform float uIntensity;
uniform float uExposure;
uniform float uAudioHigh;
uniform float uAudioReact;
out vec3 fragColor;
vec3 aces(vec3 x){
  return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}
void main(){
  // highs lift bloom intensity and exposure a little
  vec3 c = texture(uScene, vUV).rgb + texture(uBloom, vUV).rgb * (uIntensity * (1.0 + uAudioReact * uAudioHigh * 0.6));
  c *= uExposure * (1.0 + uAudioReact * uAudioHigh * 0.25);
  c = aces(c);
  fragColor = pow(c, vec3(1.0 / 2.2));
}