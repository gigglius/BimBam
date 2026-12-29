#version 450
layout(push_constant) uniform DiagnosticPush {
    vec4 parameters;
} pc;
layout(location = 0) out vec3 vertexColor;
void main() {
    const vec2 positions[3] = vec2[3](
        vec2(-0.42, -0.36),
        vec2( 0.42, -0.36),
        vec2( 0.00,  0.42)
    );
    vec2 position = positions[gl_VertexIndex];
    position.x += pc.parameters.x;
    gl_Position = vec4(position, 0.35, 1.0);
    vertexColor = pc.parameters.yzw;
}
