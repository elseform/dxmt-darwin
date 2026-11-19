#include <metal_stdlib>
using namespace metal;

struct Vertex {
  float4 position [[attribute(0)]];
};

[[vertex, host_name("main")]]
float4 shadow_vertex(Vertex input [[stage_in]]) {
  return input.position;
}
