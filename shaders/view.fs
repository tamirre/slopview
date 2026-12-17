#version 330

// The viewer's fragment shader: one view mode at a time.
//   0 lit: the material's color and texture, the vertex colors, a sun and a sky
//   1 unlit: the same colors, no light (what the texture really holds)
//   2 normals: the direction each point faces, as a color (x red, y green, z blue)
//   3 uv: a checker laid out by the texture coordinates (stretching, seams, flips show)
//   4 vertex colors alone
//   5 bone weights: how much the chosen bone pulls each point (blue none, red all)
//   6 one flat green (the wireframe, drawn over)

in vec3 fragWorld;
in vec3 fragNormal;
in vec2 fragTexCoord;
in vec4 fragColor;
in float fragWeight;

uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform int mode;
uniform int hasColors;      // the mesh has vertex colors (else white)
uniform int hasNormals;     // else: each face's own, from the screen-space slope of its position
uniform int skinning;

out vec4 outColor;

void main()
{
	vec3 n = hasNormals == 1 ? normalize(fragNormal) : normalize(cross(dFdx(fragWorld), dFdy(fragWorld)));
	if (!gl_FrontFacing) n = -n;   // (two-sided things: light the back as a front)
	vec4 vertex = hasColors == 1 ? fragColor : vec4(1.0);
	vec4 albedo = texture(texture0, fragTexCoord) * colDiffuse * vertex;
	vec3 color;
	if (mode == 2) color = n * 0.5 + 0.5;
	else if (mode == 3)
	{
		vec2 cell = floor(fragTexCoord * 8.0);
		float check = mod(cell.x + cell.y, 2.0);
		color = mix(vec3(0.15, 0.15, 0.2), vec3(0.9, 0.85, 0.75), check);
		vec2 f = fract(fragTexCoord);
		color = mix(color, vec3(f, 0.0), 0.35);   // (red grows along u, green along v: a flip shows)
	}
	else if (mode == 4) color = vertex.rgb;
	else if (mode == 5) color = skinning == 1 ? mix(vec3(0.1, 0.15, 0.5), vec3(1.0, 0.25, 0.1), fragWeight) : vec3(0.3);
	else if (mode == 1) color = albedo.rgb;
	else if (mode == 6) color = vec3(0.35, 1.0, 0.55);   // (the wireframe drawn over the rest)
	else
	{
		vec3 sunDir = normalize(vec3(0.4, 0.8, 0.5));
		vec3 ambient = mix(vec3(0.16, 0.14, 0.13), vec3(0.34, 0.37, 0.44), n.y * 0.5 + 0.5);
		vec3 sun = vec3(1.0, 0.95, 0.88) * max(dot(n, sunDir), 0.0);
		color = pow(albedo.rgb * (ambient + sun), vec3(1.0 / 1.2));
	}
	if ((mode == 0 || mode == 1 || mode == 6) && albedo.a < 0.5) discard;   // (cut-out leaves and the like)
	outColor = vec4(color, 1.0);
}
