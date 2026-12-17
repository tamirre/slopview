#version 330

// The viewer's vertex shader: skinning on the GPU (from slop3d-demos' skinning-demo), and
// what each view mode needs passed on.

in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexColor;
in vec4 vertexBoneIds;
in vec4 vertexBoneWeights;

#define MAX_BONES 128
uniform mat4 boneMatrices[MAX_BONES];
uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;
uniform int skinning;       // 1: this mesh has bones and a pose to follow
uniform int bone;           // view mode 5: the bone whose weights are shown

out vec3 fragWorld;
out vec3 fragNormal;
out vec2 fragTexCoord;
out vec4 fragColor;
out float fragWeight;

void main()
{
	mat4 skin = mat4(1.0);
	fragWeight = 0.0;
	if (skinning == 1)
	{
		skin = vertexBoneWeights.x * boneMatrices[int(vertexBoneIds.x)]
		     + vertexBoneWeights.y * boneMatrices[int(vertexBoneIds.y)]
		     + vertexBoneWeights.z * boneMatrices[int(vertexBoneIds.z)]
		     + vertexBoneWeights.w * boneMatrices[int(vertexBoneIds.w)];
		for (int k = 0; k < 4; k++) if (int(vertexBoneIds[k]) == bone) fragWeight += vertexBoneWeights[k];
	}
	vec4 position = skin * vec4(vertexPosition, 1.0);
	fragWorld = (matModel * position).xyz;
	fragNormal = (matNormal * skin * vec4(vertexNormal, 0.0)).xyz;
	fragTexCoord = vertexTexCoord;
	fragColor = vertexColor;
	gl_Position = mvp * position;
}
