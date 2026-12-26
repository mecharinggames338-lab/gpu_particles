#version 450 core
// procedural black hole: dark event horizon + glowing accretion disk (HDR, feeds bloom)
in vec2 vUV;
out vec4 fragColor;
uniform vec3  uColor;
uniform float uSpin;
uniform float uBass;
uniform float uReact;
uniform float uTime;
uniform float uHighlight;
void main(){
  float r = length(vUV);
  if (r > 1.0) discard;
  const float horizon = 0.30;
  // event horizon: opaque black core
  float core = 1.0 - smoothstep(horizon * 0.85, horizon * 1.05, r);
  // photon ring: thin bright edge hugging the horizon
  float q = (r - horizon * 1.12) / 0.055;
  float ring = exp(-q * q);
  // accretion disk: turbulent glow from the horizon outward
  float diskMask = smoothstep(horizon * 0.95, horizon * 1.35, r) * (1.0 - smoothstep(0.55, 1.0, r));
  float ang = atan(vUV.y, vUV.x);
  float streaks = 0.72 + 0.28 * sin(ang * 3.0 + uTime * 2.0 * uSpin + r * 22.0);
  float disk = diskMask * streaks;
  // artistic doppler: approaching side brighter + blue-shifted, receding red-shifted
  float sgn = (uSpin >= 0.0) ? 1.0 : -1.0;
  float dop = vUV.x * sgn;
  vec3 col = uColor;
  col = mix(col, col * vec3(0.65, 0.85, 1.40), max(dop, 0.0) * 0.85);
  col = mix(col, col * vec3(1.40, 0.75, 0.50), max(-dop, 0.0) * 0.85);
  float bright = (1.0 + 0.7 * max(dop, 0.0)) * (1.0 + uReact * uBass * 1.2);
  vec3 glow = col * (ring * 3.2 + disk * 1.7) * bright;
  // thin selection / hover outline
  float oq = (r - 0.97) / 0.025;
  float outline = uHighlight * exp(-oq * oq);
  glow += vec3(0.55, 0.80, 1.00) * outline * 2.2;
  float alpha = clamp(core + ring + disk + outline, 0.0, 1.0);
  fragColor = vec4(glow, alpha);
}