struct Vertex {
    @builtin(position) position: vec4f,
    @location(0) color: vec3f,
}

@vertex fn vertex_main(@builtin(vertex_index) i: u32) -> Vertex {
    let points = array(vec2f(0, 0.8), vec2f(-0.8, -0.7), vec2f(0.8, -0.7));
    let colors = array(vec3f(0.2, 1, 0.9), vec3f(0.35, 0.2, 1), vec3f(1, 0.3, 0.1));
    return Vertex(vec4f(points[i], 0, 1), colors[i]);
}

@fragment fn fragment_main(v: Vertex) -> @location(0) vec4f {
    return vec4f(v.color, 1);
}
