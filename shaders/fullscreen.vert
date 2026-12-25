#version 450 core
// fullscreen triangle from gl_VertexID, shared by all post-fx passes
out vec2 vUV;
void main(){
  vec2 uv = vec2(float(gl_VertexID & 1), float((gl_VertexID >> 1) & 1)) * 2.0;
  vUV = uv;
  gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}