// Synthetic SM5 stages for headless production pipeline recording/replay.
struct Vertex { float4 position : SV_Position; };
Vertex vs(float4 position : POSITION) { Vertex v; v.position = position; return v; }
float4 ps(Vertex v) : SV_Target { return float4(1, 0, 0, 1); }
[maxvertexcount(3)]
void gs(triangle Vertex input[3], inout TriangleStream<Vertex> stream) {
    for (uint i = 0; i < 3; ++i) { Vertex v = input[i]; v.position.x += 0.1; stream.Append(v); }
}
struct Factors { float edge[3] : SV_TessFactor; float inside : SV_InsideTessFactor; };
Factors constants(InputPatch<Vertex, 3> patch) {
    Factors f; f.edge[0] = f.edge[1] = f.edge[2] = f.inside = 2; return f;
}
[domain("tri")][partitioning("integer")][outputtopology("triangle_cw")]
[outputcontrolpoints(3)][patchconstantfunc("constants")][maxtessfactor(4)]
Vertex hs(InputPatch<Vertex, 3> patch, uint id : SV_OutputControlPointID) { return patch[id]; }
[domain("tri")]
Vertex ds(Factors factors, float3 uv : SV_DomainLocation, const OutputPatch<Vertex, 3> patch) {
    Vertex v; v.position = patch[0].position * uv.x + patch[1].position * uv.y + patch[2].position * uv.z; return v;
}
RWStructuredBuffer<uint> output : register(u0);
[numthreads(32, 1, 1)] void cs(uint3 id : SV_DispatchThreadID) { output[id.x] = id.x; }
