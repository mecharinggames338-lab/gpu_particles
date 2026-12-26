#version 450 core
in float vSpeed;
uniform float uBrightness;
uniform float uMaxSpeed;
uniform int   uPalette; // 0 Космос, 1 Огонь, 2 Матрица
uniform float uAudioHigh;
uniform float uAudioReact;
out vec4 fragColor;

vec3 grad(float t, vec3 a, vec3 b, vec3 c, vec3 d){
  t = clamp(t, 0.0, 1.0) * 3.0;
  vec3 col = mix(a, b, clamp(t, 0.0, 1.0));
  col = mix(col, c, clamp(t - 1.0, 0.0, 1.0));
  col = mix(col, d, clamp(t - 2.0, 0.0, 1.0));
  return col;
}

void main(){
  vec2 c = gl_PointCoord * 2.0 - 1.0;
  float d2 = dot(c, c);
  // soft exponential falloff from point center to edge
  float alpha = exp(-d2 * 8.0);
  if (alpha < 0.01) discard;

  float t = clamp(vSpeed / max(uMaxSpeed, 1e-4), 0.0, 1.0);
  vec3 col;
  if (uPalette == 0)      col = grad(t, vec3(0.02,0.05,0.20), vec3(0.0,0.6,1.0), vec3(1.0,0.7,0.1), vec3(1.0,1.0,1.0));
  else if (uPalette == 1) col = grad(t, vec3(0.20,0.0,0.0),  vec3(1.0,0.3,0.0), vec3(1.0,0.8,0.0), vec3(1.0,1.0,0.9));
  else                    col = grad(t, vec3(0.0,0.10,0.0),  vec3(0.0,1.0,0.2), vec3(0.6,1.0,0.2), vec3(0.9,1.0,0.9));

  // high frequencies shift the gradient toward bright neon/gold tones
  col = mix(col, vec3(1.0, 0.82, 0.35), uAudioReact * uAudioHigh * 0.45);

  // HDR color, premultiplied by alpha so additive GL_ONE/GL_ONE keeps the
  // soft point falloff; tonemapping (ACES) happens in the composite pass
  fragColor = vec4(col * uBrightness * alpha, alpha);
}