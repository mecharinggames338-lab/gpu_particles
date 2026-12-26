#version 450 core
// billboard quad for a black hole: expanded in world space around uCenter.
// corners come from gl_VertexID (two triangles), so no vertex buffer is needed.
uniform mat4 uView;
uniform mat4 uProj;
uniform vec3 uCenter;
uniform vec3 uRight;
uniform vec3 uUp;
uniform float uSize;
out vec2 vUV;
void main(){
  vec2 c;
  int id = gl_VertexID;
  if      (id == 0) c = vec2(-1.0, -1.0);
  else if (id == 1) c = vec2( 1.0, -1.0);
  else if (id == 2) c = vec2( 1.0,  1.0);
  else if (id == 3) c = vec2(-1.0, -1.0);
  else if (id == 4) c = vec2( 1.0,  1.0);
  else              c = vec2(-1.0,  1.0);
  vUV = c;
  vec3 wp = uCenter + uRight * (c.x * uSize) + uUp * (c.y * uSize);
  gl_Position = uProj * uView * vec4(wp, 1.0);
}