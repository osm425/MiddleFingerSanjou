#pragma once

#pragma once

#define NOMINMAX
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include "framework.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <mmsystem.h>
#include <sstream>
#include <vector>

#pragma comment(lib, "gdiplus.lib")


namespace fs = std::filesystem;

static constexpr float SCENE_CAMERA_DISTANCE = 9.0f;
static constexpr float SCENE_CAMERA_MIN_DISTANCE = 4.5f;
static constexpr float SCENE_CAMERA_MAX_DISTANCE = 24.0f;
static constexpr float SCENE_CAMERA_FOV = 38.0f;
static constexpr float FIELD_Y = -3.27f;
static constexpr float FIELD_HALF_EXTENT = 50.0f;
static constexpr float CAMERA_GROUND_CLEARANCE = 0.35f;
static constexpr float CHARACTER_FIELD_MARGIN = 4.0f;
static constexpr float CHARACTER_MOVE_SPEED = 2.8f;

// 카메라의 yaw·pitch와 목표점으로부터 월드 좌표 위치를 구한다.
static glm::vec3 sceneCameraPosition(const glm::vec3& target, float yaw, float pitch,
	float distance = SCENE_CAMERA_DISTANCE) {
	const float horizontal = distance * std::cos(pitch);
	const glm::vec3 offset(horizontal * std::sin(yaw), distance * std::sin(pitch), horizontal * std::cos(yaw));
	glm::vec3 cameraPosition = target + offset;
	const float wallLimit = FIELD_HALF_EXTENT - CAMERA_GROUND_CLEARANCE;
	cameraPosition.x = std::clamp(cameraPosition.x, -wallLimit, wallLimit);
	cameraPosition.z = std::clamp(cameraPosition.z, -wallLimit, wallLimit);
	cameraPosition.y = std::max(cameraPosition.y, FIELD_Y + CAMERA_GROUND_CLEARANCE);
	return cameraPosition;
}

// 카메라 위치와 목표점으로 장면의 view 행렬을 만든다.
static glm::mat4 sceneViewMatrix(const glm::vec3& target, float yaw, float pitch,
	float distance = SCENE_CAMERA_DISTANCE) {
	return glm::lookAt(sceneCameraPosition(target, yaw, pitch, distance), target, glm::vec3(0.0f, 1.0f, 0.0f));
}

// 화면 종횡비를 반영한 원근 투영 행렬을 만든다.
static glm::mat4 sceneProjectionMatrix(float aspect) {
	return glm::perspective(glm::radians(SCENE_CAMERA_FOV), aspect, 0.1f, 150.0f);
}

struct Tint {
	float r, g, b, a;
};

// 0~255 색상값을 셰이더에서 쓰는 0~1 범위로 바꾼다.
static Tint rgba(int r, int g, int b, int a = 255) {
	return { r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f };
}

struct Texture {
	GLuint id = 0;
	int width = 0;
	int height = 0;
};

struct Rect {
	float x, y, w, h;
};

// OpenGL 셰이더를 컴파일하고 실패 시 로그를 출력한다.
static GLuint compileStage(GLenum type, const char* source) {
	GLuint shader = glCreateShader(type);
	glShaderSource(shader, 1, &source, nullptr);
	glCompileShader(shader);
	GLint ok = GL_FALSE;
	glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
	if (ok == GL_FALSE) {
		GLint length = 0;
		glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
		std::string log(static_cast<size_t>(std::max(1, length)), '\0');
		glGetShaderInfoLog(shader, length, nullptr, log.data());
		std::cerr << "Shader compile error: " << log << std::endl;
		glDeleteShader(shader);
		return 0;
	}
	return shader;
}

// UI 사각형 렌더링에 쓰는 텍스처·마스크 셰이더 프로그램을 만든다.
static GLuint makeUiProgram() {
	static const char* vertexSource = R"GLSL(
#version 330 core
layout (location = 0) in vec2 aPosition;
layout (location = 1) in vec2 aUv;
uniform vec2 uViewport;
uniform int uVertexDepth;
uniform int uUniformVertexDepth;
uniform float uQuadDepth;
out vec2 vUv;
void main() {
	vec2 clip = vec2((aPosition.x / uViewport.x) * 2.0 - 1.0,
		1.0 - (aPosition.y / uViewport.y) * 2.0);
	float depth = uVertexDepth != 0 ? aUv.x : (uUniformVertexDepth != 0 ? uQuadDepth : 0.0);
	gl_Position = vec4(clip, depth, 1.0);
	vUv = aUv;
}
)GLSL";
	static const char* fragmentSource = R"GLSL(
#version 330 core
in vec2 vUv;
uniform sampler2D uTexture;
uniform sampler2D uMaskTexture;
uniform vec4 uTint;
uniform int uTextured;
uniform int uMasked;
uniform int uRadialGlow;
uniform vec2 uMaskScale;
uniform vec2 uMaskOffset;
out vec4 outColor;
void main() {
	vec4 color = uTint;
	if (uTextured != 0) color *= texture(uTexture, vUv);
	if (uMasked != 0) color.a *= texture(uMaskTexture, vUv * uMaskScale + uMaskOffset).a;
	if (uRadialGlow != 0) {
		vec2 radialUv = vUv * 2.0 - 1.0;
		float radiusSquared = dot(radialUv, radialUv);
		float edgeFade = pow(max(0.0, 1.0 - radiusSquared), 0.75);
		float halo = exp(-radiusSquared * 1.7) * edgeFade;
		float whiteCore = exp(-radiusSquared * 11.0);
		float intensity = color.a;
		color.rgb = mix(color.rgb, vec3(1.0, 0.99, 0.88), whiteCore) * intensity;
		color.a = halo;
	}
	if (color.a < 0.004) discard;
	outColor = color;
}
)GLSL";

	GLuint vs = compileStage(GL_VERTEX_SHADER, vertexSource);
	GLuint fs = compileStage(GL_FRAGMENT_SHADER, fragmentSource);
	if (!vs || !fs) {
		if (vs) glDeleteShader(vs);
		if (fs) glDeleteShader(fs);
		return 0;
	}
	GLuint program = glCreateProgram();
	glAttachShader(program, vs);
	glAttachShader(program, fs);
	glLinkProgram(program);
	glDeleteShader(vs);
	glDeleteShader(fs);
	GLint ok = GL_FALSE;
	glGetProgramiv(program, GL_LINK_STATUS, &ok);
	if (ok == GL_FALSE) {
		GLint length = 0;
		glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
		std::string log(static_cast<size_t>(std::max(1, length)), '\0');
		glGetProgramInfoLog(program, length, nullptr, log.data());
		std::cerr << "UI program link error: " << log << std::endl;
		glDeleteProgram(program);
		return 0;
	}
	return program;
}

