#include "GameState.h"



// 모델의 기본 Y축을 지정한 방향에 맞추는 회전 행렬을 만든다.
static glm::mat4 alignPositiveY(const glm::vec3& direction) {
	const glm::vec3 sourceAxis(0.0f, 1.0f, 0.0f);
	const glm::vec3 targetAxis = glm::normalize(direction);
	const float cosine = std::clamp(glm::dot(sourceAxis, targetAxis), -1.0f, 1.0f);
	if (cosine > 0.999999f) return glm::mat4(1.0f);
	if (cosine < -0.999999f) return glm::rotate(glm::mat4(1.0f), 3.14159265f, glm::vec3(1.0f, 0.0f, 0.0f));
	const glm::vec3 axis = glm::normalize(glm::cross(sourceAxis, targetAxis));
	return glm::rotate(glm::mat4(1.0f), std::acos(cosine), axis);
}

// 관절 두 점에 모델 구간을 맞추고 X/Z 굵기와 길이를 조정한다.
static glm::mat4 boneTransform(const glm::vec3& upperJoint, const glm::vec3& lowerJoint,
	const glm::vec3& localUpperAnchor, const glm::vec3& localLowerAnchor,
	const glm::vec2& crossSectionScale, const glm::vec3& characterForward) {
	const glm::vec3 boneAxis = upperJoint - lowerJoint;
	const float worldLength = glm::length(boneAxis);
	const float localLength = glm::length(localUpperAnchor - localLowerAnchor);
	const glm::vec3 up = worldLength > 1e-6f ? boneAxis / worldLength : glm::vec3(0.0f, 1.0f, 0.0f);
	glm::vec3 forward = characterForward - up * glm::dot(characterForward, up);
	if (glm::length(forward) < 1e-6f) {
		const glm::vec3 fallback = std::abs(up.x) < 0.9f ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
		forward = fallback - up * glm::dot(fallback, up);
	}
	forward = glm::normalize(forward);
	const glm::vec3 right = glm::normalize(glm::cross(up, forward));
	forward = glm::normalize(glm::cross(right, up));
	glm::mat4 rotation(1.0f);
	rotation[0] = glm::vec4(right, 0.0f);
	rotation[1] = glm::vec4(up, 0.0f);
	rotation[2] = glm::vec4(forward, 0.0f);

	const float safeLocalLength = std::max(localLength, 1e-6f);
	const glm::vec3 scale(crossSectionScale.x, std::max(worldLength, 1e-4f) / safeLocalLength, crossSectionScale.y);
	const glm::vec3 anchorOffset = glm::vec3(rotation * glm::vec4(localUpperAnchor * scale, 0.0f));
	return glm::translate(glm::mat4(1.0f), upperJoint - anchorOffset)
		* rotation * glm::scale(glm::mat4(1.0f), scale);
}

// 검 손잡이 기준점을 캐릭터 등 뒤의 장착 위치에 맞춘다.
static glm::mat4 backSwordTransform(const ObjModel& sword, const glm::mat4& rootTransform) {
	// The grip rests above the character's left shoulder, with the blade angled down across the back.
	const glm::vec3 gripPosition(0.48f, 1.12f, -1.0f);
	const glm::vec3 bladeDirection(-0.30f, -0.95f, 0.02f);
	glm::mat4 rotation = alignPositiveY(glm::normalize(bladeDirection));
	rotation = rotation * glm::rotate(glm::mat4(1.0f), 1.57079632679f, glm::vec3(0.0f, 1.0f, 0.0f));
	const glm::vec3 rotatedGripAnchor = glm::vec3(rotation * glm::vec4(sword.swordGripAnchor(), 0.0f));
	const glm::mat4 localTransform = glm::translate(glm::mat4(1.0f), gripPosition - rotatedGripAnchor) * rotation;
	return rootTransform * localTransform;
}

// 검 손잡이 기준점을 애니메이션 중인 왼손에 맞춘다.
static glm::mat4 handSwordTransform(const ObjModel& sword, const glm::mat4& rootTransform,
	const CharacterPose& pose) {
	// Keep the grip at the animated hand; use a supplied local direction or follow the forearm.
	glm::vec3 armDirection = pose.leftHandTip - pose.leftElbow;
	if (glm::length(armDirection) < 1e-6f) armDirection = glm::vec3(0.0f, -1.0f, 0.0f);
	else armDirection = glm::normalize(armDirection);
	const glm::vec3 bladeDirection = glm::length(pose.heldSwordDirection) > 1e-6f
		? glm::normalize(pose.heldSwordDirection) : armDirection;
	glm::mat4 rotation = alignPositiveY(glm::normalize(bladeDirection));
	rotation = rotation * glm::rotate(glm::mat4(1.0f), 1.57079632679f, glm::vec3(0.0f, 1.0f, 0.0f));
	rotation = rotation * glm::rotate(glm::mat4(1.0f), pose.heldSwordRotationY, glm::vec3(0.0f, 1.0f, 0.0f));
	const glm::vec3 rotatedGripAnchor = glm::vec3(rotation * glm::vec4(sword.swordGripAnchor(), 0.0f));
	const glm::mat4 localTransform = glm::translate(glm::mat4(1.0f), pose.leftHandTip - rotatedGripAnchor) * rotation;
	return rootTransform * localTransform;
}

// 모델 변환 행렬을 한 점에 적용해 월드 좌표를 구한다.
static glm::vec3 transformPoint(const glm::mat4& transform, const glm::vec3& point) {
	return glm::vec3(transform * glm::vec4(point, 1.0f));
}

// 3D 좌표를 1280x720 디자인 좌표계로 투영한다.
static bool projectToDesign(const glm::vec3& point, const glm::mat4& viewProjection,
	glm::vec2& output, float* depth = nullptr);

// 매 프레임 파티클 수명·이동을 갱신하고 프레임 간격에 맞춰 방출량을 누적한다.
static void updateSwordSmokeParticles(App& app, double now) {
	app.swordSmokeEmittedThisFrame = false;
	const double delta = app.swordSmokeLastUpdateAt < 0.0
		? 0.0 : std::clamp(now - app.swordSmokeLastUpdateAt, 0.0, 0.05);
	app.swordSmokeLastUpdateAt = now;
	for (SwordSmokeParticle& particle : app.swordSmokeParticles) {
		particle.age += static_cast<float>(delta);
		particle.position += particle.velocity * static_cast<float>(delta);
	}
	app.swordSmokeParticles.erase(std::remove_if(app.swordSmokeParticles.begin(), app.swordSmokeParticles.end(),
		[](const SwordSmokeParticle& particle) { return particle.age >= particle.lifetime; }),
		app.swordSmokeParticles.end());
	if (app.swordStage >= 1 && app.swordStage <= 3) {
		app.swordSmokeEmissionAccumulator = std::min(
			app.swordSmokeEmissionAccumulator + delta, 2.0 / 18.0);
	}
	else {
		app.swordSmokeEmissionAccumulator = 0.0;
	}
}

// 검의 중심을 지나는 로컬 Y축 위 임의 지점에서 단계별 비율로 파티클을 만든다.
static void emitSwordSmokeParticle(App& app, const ObjModel& sword,
	const glm::mat4& swordTransform, int swordStage) {
	constexpr double emissionInterval = 1.0 / 18.0;
	if (swordStage < 1 || swordStage > 3 || app.swordSmokeEmittedThisFrame
		|| app.swordSmokeEmissionAccumulator < emissionInterval) return;
	uint64_t& stageSpawnCount = app.swordSmokeSpawnCounts[static_cast<size_t>(swordStage)];
	const uint64_t cycle = stageSpawnCount % 3;
	const int textureIndex = swordStage == 1 ? (cycle < 2 ? 0 : 1)
		: swordStage == 2 ? (cycle == 0 ? 0 : 1)
		: (cycle == 0 ? 1 : 2);
	if (!app.swordSmokeTextures[textureIndex].id) return;

	static std::mt19937 randomEngine{ std::random_device{}() };
	const auto randomRange = [](float minimum, float maximum) {
		static std::uniform_real_distribution<float> unit(0.0f, 1.0f);
		return minimum + (maximum - minimum) * unit(randomEngine);
	};
	const glm::vec3 extent = sword.localExtent();
	if (extent.y <= 1e-5f) return;
	const float bladeStartY = sword.swordGripAnchor().y + extent.y * 0.04f;
	const float bladeEndY = sword.upperOriginAnchor().y;
	if (bladeEndY <= bladeStartY) return;
	const float localY = randomRange(bladeStartY, bladeEndY);
	const float localXRange = std::max(extent.x * 0.45f, 0.06f);
	const float localZRange = std::max(extent.z * 0.45f, 0.06f);
	const float localX = randomRange(-localXRange, localXRange);
	const float localZ = randomRange(-localZRange, localZRange);
	const glm::vec3 localXDirection = glm::normalize(glm::vec3(swordTransform * glm::vec4(1.0f, 0.0f, 0.0f, 0.0f)));
	const glm::vec3 localZDirection = glm::normalize(glm::vec3(swordTransform * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f)));
	SwordSmokeParticle particle;
	particle.position = transformPoint(swordTransform, glm::vec3(localX, localY, localZ));
	particle.velocity = glm::vec3(0.0f, randomRange(0.1f, 0.24f), 0.0f)
		+ localXDirection * randomRange(-0.12f, 0.12f)
		+ localZDirection * randomRange(-0.12f, 0.12f);
	particle.startSize = randomRange(0.24f, 0.36f);
	particle.endSize = randomRange(0.72f, 1.02f);
	particle.textureIndex = textureIndex;
	if (app.swordSmokeParticles.size() >= 72) app.swordSmokeParticles.erase(app.swordSmokeParticles.begin());
	app.swordSmokeParticles.push_back(particle);
	++stageSpawnCount;
	app.swordSmokeEmissionAccumulator -= emissionInterval;
	app.swordSmokeEmittedThisFrame = true;
}

// 파티클을 카메라 정면 빌보드로 그리며 장면 깊이로 캐릭터·적 뒤에 가려지게 한다.
static void drawSwordSmokeParticles(App& app, const CharacterPose& pose, float aspect) {
	if (app.swordSmokeParticles.empty()) return;
	const glm::vec3 cameraPosition = sceneCameraPosition(pose.rootPosition, app.cameraYaw, app.cameraPitch, app.cameraDistance);
	const glm::vec3 forward = glm::normalize(pose.rootPosition - cameraPosition);
	glm::vec3 right = glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f));
	if (glm::length(right) < 1e-5f) right = glm::vec3(1.0f, 0.0f, 0.0f);
	right = glm::normalize(right);
	const glm::vec3 up = glm::normalize(glm::cross(right, forward));
	const glm::mat4 viewProjection = sceneProjectionMatrix(aspect)
		* sceneViewMatrix(pose.rootPosition, app.cameraYaw, app.cameraPitch, app.cameraDistance);
	app.canvas.clipTo(MODEL_VIEW_RECT);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LESS);
	glDepthMask(GL_FALSE);
	for (const SwordSmokeParticle& particle : app.swordSmokeParticles) {
		if (particle.textureIndex < 0 || particle.textureIndex >= static_cast<int>(app.swordSmokeTextures.size())) continue;
		const float progress = std::clamp(particle.age / particle.lifetime, 0.0f, 1.0f);
		const float size = particle.startSize + (particle.endSize - particle.startSize) * progress;
		const float alpha = 0.82f * (1.0f - progress) * (1.0f - progress);
		const float halfSize = size * 0.5f;
		const glm::vec3 cornersWorld[4] = {
			particle.position - right * halfSize + up * halfSize,
			particle.position + right * halfSize + up * halfSize,
			particle.position + right * halfSize - up * halfSize,
			particle.position - right * halfSize - up * halfSize
		};
		glm::vec2 corners[4]{};
		float depth = 0.0f;
		if (!projectToDesign(particle.position, viewProjection, corners[0], &depth)) continue;
		bool visible = true;
		for (int cornerIndex = 0; cornerIndex < 4; ++cornerIndex) {
			if (!projectToDesign(cornersWorld[cornerIndex], viewProjection, corners[cornerIndex])) {
				visible = false;
				break;
			}
		}
		if (!visible) continue;
		app.canvas.imageQuadDepth(app.swordSmokeTextures[particle.textureIndex], corners, depth,
			{ 1.0f, 1.0f, 1.0f, alpha });
	}
	glDepthMask(GL_TRUE);
	glDisable(GL_DEPTH_TEST);
	app.canvas.endClip();
}

// 레바테인 6번 준비 동작에서 검날 중앙에 하나의 길쭉한 가우시안 광원을 그린다.
static void drawLaevateinnSkill6ChargeGlow(App& app, const CharacterPose& pose, float aspect,
	const glm::vec3& bladeBase, const glm::vec3& bladeTip, float chargeProgress) {
	const glm::vec3 bladeAxisVector = bladeTip - bladeBase;
	if (glm::length(bladeAxisVector) < 1e-5f) return;
	const glm::vec3 bladeAxis = glm::normalize(bladeAxisVector);
	const glm::vec3 cameraPosition = sceneCameraPosition(pose.rootPosition, app.cameraYaw, app.cameraPitch, app.cameraDistance);
	const glm::vec3 cameraForward = glm::normalize(pose.rootPosition - cameraPosition);
	glm::vec3 cameraRight = glm::cross(cameraForward, glm::vec3(0.0f, 1.0f, 0.0f));
	if (glm::length(cameraRight) < 1e-5f) cameraRight = glm::vec3(1.0f, 0.0f, 0.0f);
	cameraRight = glm::normalize(cameraRight);
	const glm::mat4 viewProjection = sceneProjectionMatrix(aspect)
		* sceneViewMatrix(pose.rootPosition, app.cameraYaw, app.cameraPitch, app.cameraDistance);
	const float charge = std::log1p(9.0f * std::clamp(chargeProgress, 0.0f, 1.0f))
		/ std::log(10.0f);
	const float time = static_cast<float>(app.skillAnimation.elapsed);
	const glm::vec3 center = (bladeBase + bladeTip) * 0.5f - cameraForward * 0.22f;
	glm::vec2 centerScreen{}, bladeBaseScreen{}, bladeTipScreen{}, widthEdgeScreen{}, lengthEdgeScreen{};
	float depth = 0.0f;
	if (!projectToDesign(center, viewProjection, centerScreen, &depth)
		|| !projectToDesign(bladeBase, viewProjection, bladeBaseScreen)
		|| !projectToDesign(bladeTip, viewProjection, bladeTipScreen)) return;
	const glm::vec2 projectedBladeAxis = bladeTipScreen - bladeBaseScreen;
	float angle = 0.0f;
	if (glm::length(projectedBladeAxis) > 1e-4f) {
		angle = std::atan2(projectedBladeAxis.y, projectedBladeAxis.x);
	}
	const float halfLengthWorld = glm::length(bladeAxisVector) * (0.62f + 0.05f * charge) * 2.0f;
	const float halfWidthWorld = 0.66f + 0.18f * charge;
	if (!projectToDesign(center + bladeAxis * halfLengthWorld, viewProjection, lengthEdgeScreen)
		|| !projectToDesign(center + cameraRight * halfWidthWorld, viewProjection, widthEdgeScreen)) return;
	const float halfLength = glm::length(lengthEdgeScreen - centerScreen);
	const float halfWidth = glm::length(widthEdgeScreen - centerScreen);
	const float pulse = 0.96f + 0.04f * std::sin(time * 8.0f);
	app.canvas.clipTo(MODEL_VIEW_RECT);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LESS);
	glDepthMask(GL_FALSE);
	app.canvas.radialGlowDepth(centerScreen, halfLength, halfWidth, angle, depth,
		3.2f * charge * pulse, glm::vec3(1.0f, 0.035f, 0.015f));
	glDepthMask(GL_TRUE);
	glDisable(GL_DEPTH_TEST);
	app.canvas.endClip();
}

// 3D 두 점 사이의 스파크 조각을 깊이 버퍼에 가려지는 얇은 사각형으로 그린다.
static void drawDepthSpark(App& app, const glm::vec3& start, const glm::vec3& end,
	const glm::mat4& viewProjection, float width, Tint color) {
	glm::vec2 screenStart{}, screenEnd{};
	float startDepth = 0.0f, endDepth = 0.0f;
	if (!projectToDesign(start, viewProjection, screenStart, &startDepth)
		|| !projectToDesign(end, viewProjection, screenEnd, &endDepth)) return;
	const glm::vec2 direction = screenEnd - screenStart;
	const float length = glm::length(direction);
	if (length < 1.0f) return;
	const glm::vec2 side(-direction.y / length * width * 0.5f,
		direction.x / length * width * 0.5f);
	const glm::vec2 a = screenStart + side;
	const glm::vec2 b = screenEnd + side;
	const glm::vec2 c = screenEnd - side;
	const glm::vec2 d = screenStart - side;
	const float depths[4] = { startDepth, endDepth, endDepth, startDepth };
	app.canvas.filledQuadDepth(a, b, c, d, depths, color);
}

// 레바테인 6번 스킬의 베기 직전까지 지정 지점에 무텍스처 빛과 절차적 스파크를 만든다.
static void drawLaevateinnSkill6FieldVfx(App& app, const CharacterPose& pose, float aspect,
	const glm::vec3& center, const glm::vec3& towardEnemy) {
	const float time = static_cast<float>(app.skillAnimation.elapsed);
	const float pulse = 0.88f + 0.12f * std::sin(time * 10.0f);
	const glm::vec3 cameraPosition = sceneCameraPosition(pose.rootPosition, app.cameraYaw, app.cameraPitch, app.cameraDistance);
	const glm::vec3 cameraForward = glm::normalize(pose.rootPosition - cameraPosition);
	glm::vec3 cameraRight = glm::cross(cameraForward, glm::vec3(0.0f, 1.0f, 0.0f));
	if (glm::length(cameraRight) < 1e-5f) cameraRight = glm::vec3(1.0f, 0.0f, 0.0f);
	cameraRight = glm::normalize(cameraRight);
	const glm::mat4 viewProjection = sceneProjectionMatrix(aspect)
		* sceneViewMatrix(pose.rootPosition, app.cameraYaw, app.cameraPitch, app.cameraDistance);
	glm::vec2 centerScreen{}, radiusEdgeScreen{};
	float centerDepth = 0.0f;
	if (!projectToDesign(center, viewProjection, centerScreen, &centerDepth)
		|| !projectToDesign(center + cameraRight * 0.9f, viewProjection, radiusEdgeScreen)) return;
	const float radius = glm::length(radiusEdgeScreen - centerScreen);
	app.canvas.clipTo(MODEL_VIEW_RECT);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LESS);
	glDepthMask(GL_FALSE);
	app.canvas.radialGlowDepth(centerScreen, radius, radius, 0.0f, centerDepth, 2.6f * pulse,
		glm::vec3(1.0f, 0.34f, 0.025f));

	glm::vec3 forward = towardEnemy;
	forward.y = 0.0f;
	if (glm::length(forward) < 1e-5f) forward = glm::vec3(0.0f, 0.0f, 1.0f);
	forward = glm::normalize(forward);
	const glm::vec3 side = glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), forward));
	constexpr int sparkCount = 16;
	constexpr float sparkCycle = 0.78f;
	for (int i = 0; i < sparkCount; ++i) {
		const float phaseTime = time * 2.2f + i * 0.11f;
		const float age = std::fmod(phaseTime, sparkCycle);
		const float life = age / 0.62f;
		if (life >= 1.0f) continue;
		const int cycle = static_cast<int>(phaseTime / sparkCycle);
		const float angle = i * 2.39996323f + cycle * 0.73f;
		const glm::vec3 radial = side * std::cos(angle) + glm::vec3(0.0f, 1.0f, 0.0f) * std::sin(angle);
		const glm::vec3 velocity = radial * (1.20f + 0.80f * std::sin(i * 1.31f))
			+ forward * (0.28f * std::cos(angle));
		const glm::vec3 origin = center + radial * 0.14f;
		const glm::vec3 sparkHead = origin + velocity * age;
		const glm::vec3 sparkTail = sparkHead - velocity * (0.10f + 0.10f * (1.0f - life));
		const int alpha = static_cast<int>(255.0f * pulse * (1.0f - life));
		const Tint sparkColor = (i % 3 == 0)
			? rgba(255, 250, 220, alpha)
			: rgba(255, 138 + (i % 2) * 65, 24, alpha);
		drawDepthSpark(app, sparkTail, sparkHead, viewProjection, 2.0f + 1.6f * (1.0f - life), sparkColor);
		glm::vec2 sparkScreen{};
		float sparkDepth = 0.0f;
		if (projectToDesign(sparkHead, viewProjection, sparkScreen, &sparkDepth)) {
			app.canvas.radialGlowDepth(sparkScreen, 3.5f, 3.5f, 0.0f, sparkDepth,
				0.8f * (1.0f - life), glm::vec3(1.0f, 0.34f, 0.025f));
		}
	}
	glDepthMask(GL_TRUE);
	glDisable(GL_DEPTH_TEST);
	app.canvas.endClip();
}

// 오른발을 중심으로 윗면·아랫면 없이 16개의 확장 측면만 그려 커지고 사라지는 이펙트를 만든다.
static void drawRightFootHexEffect(App& app, float aspect, const glm::vec3& cameraTarget,
	const glm::vec3& footPosition, const glm::vec3& localXAxis,
	const glm::vec3& localYAxis, const glm::vec3& localZAxis, float height, double age) {
	constexpr float effectLifetime = 0.72f;
	if (age < 0.0 || age >= effectLifetime) return;
	const float progress = static_cast<float>(age / effectLifetime);
	const float radius = 0.18f + 1.22f * progress;
	const float bottomRadius = radius * 0.68f;
	const int alpha = static_cast<int>(150.0f * std::pow(1.0f - progress, 1.35f));
	const glm::vec3 bottomCenter = footPosition + localYAxis * 0.02f;
	const glm::mat4 viewProjection = sceneProjectionMatrix(aspect)
		* sceneViewMatrix(cameraTarget, app.cameraYaw, app.cameraPitch, app.cameraDistance);
	std::vector<glm::vec2> allCorners;
	std::vector<float> allDepths;
	allCorners.reserve(16 * 4);
	allDepths.reserve(16 * 4);
	app.canvas.clipTo(MODEL_VIEW_RECT);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LESS);
	glDepthMask(GL_FALSE);
	for (int side = 0; side < 16; ++side) {
		const float angleA = 6.28318530718f * static_cast<float>(side) / 16.0f;
		const float angleB = 6.28318530718f * static_cast<float>(side + 1) / 16.0f;
		const glm::vec3 radialA = localXAxis * std::cos(angleA) + localZAxis * std::sin(angleA);
		const glm::vec3 radialB = localXAxis * std::cos(angleB) + localZAxis * std::sin(angleB);
		const glm::vec3 bottomA = bottomCenter + radialA * bottomRadius;
		const glm::vec3 bottomB = bottomCenter + radialB * bottomRadius;
		const glm::vec3 topA = bottomCenter + radialA * radius + localYAxis * height;
		const glm::vec3 topB = bottomCenter + radialB * radius + localYAxis * height;
		const glm::vec3 worldCorners[4] = { bottomA, bottomB, topB, topA };
		glm::vec2 screenCorners[4]{};
		float depths[4]{};
		bool visible = true;
		for (int corner = 0; corner < 4; ++corner) {
			if (!projectToDesign(worldCorners[corner], viewProjection, screenCorners[corner], &depths[corner])) {
				visible = false;
				break;
			}
		}
		if (visible) {
			for (int corner = 0; corner < 4; ++corner) {
				allCorners.push_back(screenCorners[corner]);
				allDepths.push_back(depths[corner]);
			}
		}
	}
	app.canvas.filledQuadsDepth(allCorners.data(), allDepths.data(), allCorners.size() / 4,
		rgba(255, 255, 255, alpha));
	glDepthMask(GL_TRUE);
	glDisable(GL_DEPTH_TEST);
	app.canvas.endClip();
}

// 스킬 중 실제 검 움직임이 발생한 프레임의 손잡이·검끝 좌표를 저장한다.
static void recordSkillSwordTrail(App& app, const ObjModel& sword, const glm::mat4& swordTransform) {
	if (!skillAnimationActive(app)) return;
	SkillAnimationState& skill = app.skillAnimation;
	if (suppressSkillSwordTrail(app)) {
		skill.swordTrailSampleCount = 0;
		return;
	}
	const bool unsealedColor = skill.swordStageAtStart != 0 || skill.swordThrown;
	constexpr double trailLifetime = 0.22;
	while (skill.swordTrailSampleCount > 0
		&& skill.elapsed - skill.swordTrailSamples[0].elapsed > trailLifetime) {
		for (size_t i = 1; i < skill.swordTrailSampleCount; ++i) {
			skill.swordTrailSamples[i - 1] = skill.swordTrailSamples[i];
		}
		--skill.swordTrailSampleCount;
	}
	if (skill.swordTrailSampleCount > 0
		&& skill.swordTrailSamples[skill.swordTrailSampleCount - 1].unsealedColor == unsealedColor
		&& skill.elapsed <= skill.swordTrailSamples[skill.swordTrailSampleCount - 1].elapsed + 1e-5) {
		return;
	}
	const glm::vec3 base = transformPoint(swordTransform, sword.swordGripAnchor() + glm::vec3(0.0f,0.35f,0.0f));
	const glm::vec3 tip = transformPoint(swordTransform, sword.upperOriginAnchor());
	if (skill.swordTrailSampleCount > 0) {
		const SwordTrailSample& previous = skill.swordTrailSamples[skill.swordTrailSampleCount - 1];
		if (previous.unsealedColor == unsealedColor
			&& glm::length(tip - previous.tip) < 0.012f
			&& glm::length(base - previous.base) < 0.012f) return;
	}
	if (skill.swordTrailSampleCount == skill.swordTrailSamples.size()) {
		for (size_t i = 1; i < skill.swordTrailSampleCount; ++i) {
			skill.swordTrailSamples[i - 1] = skill.swordTrailSamples[i];
		}
		--skill.swordTrailSampleCount;
	}
	skill.swordTrailSamples[skill.swordTrailSampleCount++] = { base, tip, skill.elapsed, unsealedColor };
}

// 현재 스킬 안에서 쌓인 검 궤적 리본을 단계별 색으로 그린다.
static void drawSkillSwordTrail(App& app, const CharacterPose& pose, float aspect) {
	if (!skillAnimationActive(app) || app.skillAnimation.swordTrailSampleCount < 2) return;
	const SkillAnimationState& skill = app.skillAnimation;
	constexpr double trailLifetime = 0.22;
	const glm::mat4 viewProjection = sceneProjectionMatrix(aspect)
		* sceneViewMatrix(pose.rootPosition, app.cameraYaw, app.cameraPitch, app.cameraDistance);
	app.canvas.clipTo(MODEL_VIEW_RECT);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LESS);
	glDepthMask(GL_FALSE);
	for (size_t i = 1; i < skill.swordTrailSampleCount; ++i) {
		const SwordTrailSample& previous = skill.swordTrailSamples[i - 1];
		const SwordTrailSample& current = skill.swordTrailSamples[i];
		const double age = skill.elapsed - current.elapsed;
		if (age < 0.0 || age > trailLifetime) continue;
		const float red = 1.0f;
		const float green = current.unsealedColor ? 0.38f : 1.0f;
		const float blue = current.unsealedColor ? 0.06f : 1.0f;
		glm::vec2 previousBase{}, previousTip{}, currentBase{}, currentTip{};
		float previousBaseDepth = 0.0f, previousTipDepth = 0.0f;
		float currentBaseDepth = 0.0f, currentTipDepth = 0.0f;
		if (!projectToDesign(previous.base, viewProjection, previousBase, &previousBaseDepth)
			|| !projectToDesign(previous.tip, viewProjection, previousTip, &previousTipDepth)
			|| !projectToDesign(current.base, viewProjection, currentBase, &currentBaseDepth)
			|| !projectToDesign(current.tip, viewProjection, currentTip, &currentTipDepth)) continue;
		const float fade = 1.0f - std::clamp(static_cast<float>(age / trailLifetime), 0.0f, 1.0f);
		const float alpha = (current.unsealedColor ? 0.58f : 0.52f) * fade * fade;
		const float depths[4] = { previousBaseDepth, previousTipDepth, currentTipDepth, currentBaseDepth };
		app.canvas.filledQuadDepth(previousBase, previousTip, currentTip, currentBase, depths,
			{ red, green, blue, alpha });
	}
	glDepthMask(GL_TRUE);
	glDisable(GL_DEPTH_TEST);
	app.canvas.endClip();
}

// 벡터를 캐릭터 로컬 X축 주위로 회전한다.
static glm::vec3 rotateAroundLocalX(const glm::vec3& vector, float angle) {
	const float cosine = std::cos(angle);
	const float sine = std::sin(angle);
	return glm::vec3(vector.x, vector.y * cosine - vector.z * sine, vector.y * sine + vector.z * cosine);
}

// 3D 점을 화면 좌표로 투영하고 카메라 앞에 있는지 확인한다.
static bool projectToDesign(const glm::vec3& point, const glm::mat4& viewProjection,
	glm::vec2& output, float* depth) {
	const glm::vec4 clip = viewProjection * glm::vec4(point, 1.0f);
	if (clip.w <= 0.001f) return false;
	const glm::vec3 ndc = glm::vec3(clip) / clip.w;
	if (ndc.z < -1.0f || ndc.z > 1.0f) return false;
	output.x = MODEL_VIEW_RECT.x + (ndc.x + 1.0f) * 0.5f * MODEL_VIEW_RECT.w;
	output.y = MODEL_VIEW_RECT.y + (1.0f - ndc.y) * 0.5f * MODEL_VIEW_RECT.h;
	if (depth) *depth = ndc.z;
	return true;
}

// Shared vertices around the open cut boundary in Ki.obj and Ra.obj.
static const glm::vec3 KIRA_CUT_JOIN_SOURCE(-0.03792675f, 2.53850525f, -1.6860115f);

// 달리기 주기에 맞춰 팔·다리 관절의 표시용 자세를 계산한다.
CharacterPose animatedCharacterPose(const App& app) {
	if (skillAnimationActive(app)) return animatedSkillPose(app);
	const CharacterPose& base = app.characterPose;
	CharacterPose animated = base;
	const float blend = std::clamp(app.runAnimationBlend, 0.0f, 1.0f);
	if (blend <= 0.0f) return animated;

	constexpr float HALF_TURN = 3.14159265359f;
	const float leftStride = std::sin(app.runAnimationPhase);
	const float rightStride = std::sin(app.runAnimationPhase + HALF_TURN);
	const float leftThighAngle = -leftStride * 0.48f * blend;
	const float rightThighAngle = -rightStride * 0.48f * blend;
	const float leftKneeBend = std::max(0.0f, leftStride) * 0.68f * blend;
	const float rightKneeBend = std::max(0.0f, rightStride) * 0.68f * blend;

	animated.leftKnee = base.leftHip + rotateAroundLocalX(base.leftKnee - base.leftHip, leftThighAngle);
	animated.leftFootBase = animated.leftKnee
		+ rotateAroundLocalX(base.leftFootBase - base.leftKnee, leftThighAngle + leftKneeBend);
	animated.rightKnee = base.rightHip + rotateAroundLocalX(base.rightKnee - base.rightHip, rightThighAngle);
	animated.rightFootBase = animated.rightKnee
		+ rotateAroundLocalX(base.rightFootBase - base.rightKnee, rightThighAngle + rightKneeBend);

	// The character has one arm; swing it opposite the left leg and bend it at the elbow.
	const float armSwing = leftStride * 0.38f * blend;
	animated.leftElbow = base.leftShoulder
		+ rotateAroundLocalX(base.leftElbow - base.leftShoulder, armSwing);
	animated.leftHandTip = animated.leftElbow
		+ rotateAroundLocalX(base.leftHandTip - base.leftElbow, armSwing - 0.60f * blend);
	return animated;
}

// 모델의 비율을 유지해 필드 네 변을 책장으로 촘촘히 둘러싼다.
static void drawFieldBookshelfWalls(App& app, float aspect, const glm::vec3& cameraTarget) {
	if (!app.bookshelf.loaded()) return;
	const glm::vec3 shelfExtent = app.bookshelf.localExtent();
	if (shelfExtent.x <= 0.0f || shelfExtent.y <= 0.0f || shelfExtent.z <= 0.0f) return;

	const float fieldWidth = FIELD_HALF_EXTENT * 2.0f;
	const size_t shelfCount = std::max<size_t>(1, static_cast<size_t>(
		std::ceil(fieldWidth / (shelfExtent.z * 0.96f))));
	const float spacing = fieldWidth / static_cast<float>(shelfCount);
	// 캐릭터 원점과 무관하게 책장 모델의 최하단을 필드 바닥에 맞춘다.
	const float shelfY = FIELD_Y - app.bookshelf.localBoundsMin().y;
	const float wallOffset = FIELD_HALF_EXTENT + shelfExtent.x * 0.5f;
	const float quarterTurn = 1.57079632679f;
	const float halfTurn = 3.14159265359f;

	for (size_t index = 0; index < shelfCount; ++index) {
		const float alongWall = -FIELD_HALF_EXTENT + (static_cast<float>(index) + 0.5f) * spacing;
		// 책장 앞면을 필드 안쪽으로 향하게 하고, 네 벽 사이에 틈이 없도록 겹쳐 배치한다.
		const glm::mat4 eastWall = glm::translate(glm::mat4(1.0f), glm::vec3(wallOffset, shelfY, alongWall))
			* glm::rotate(glm::mat4(1.0f), halfTurn, glm::vec3(0.0f, 1.0f, 0.0f));
		const glm::mat4 westWall = glm::translate(glm::mat4(1.0f), glm::vec3(-wallOffset, shelfY, alongWall));
		const glm::mat4 northWall = glm::translate(glm::mat4(1.0f), glm::vec3(alongWall, shelfY, wallOffset))
			* glm::rotate(glm::mat4(1.0f), quarterTurn, glm::vec3(0.0f, 1.0f, 0.0f));
		const glm::mat4 southWall = glm::translate(glm::mat4(1.0f), glm::vec3(alongWall, shelfY, -wallOffset))
			* glm::rotate(glm::mat4(1.0f), -quarterTurn, glm::vec3(0.0f, 1.0f, 0.0f));
		app.bookshelf.draw(aspect, app.cameraYaw, app.cameraPitch, cameraTarget, eastWall, app.cameraDistance);
		app.bookshelf.draw(aspect, app.cameraYaw, app.cameraPitch, cameraTarget, westWall, app.cameraDistance);
		app.bookshelf.draw(aspect, app.cameraYaw, app.cameraPitch, cameraTarget, northWall, app.cameraDistance);
		app.bookshelf.draw(aspect, app.cameraYaw, app.cameraPitch, cameraTarget, southWall, app.cameraDistance);
	}
}

// 바닥, 그림자, 적, 캐릭터와 무기 및 스킬 UI를 메인 화면에 그린다.
void drawMainScreen(App& app, double now) {
	Canvas& canvas = app.canvas;
	updateSwordSmokeParticles(app, now);
	app.rightFootHexEffects.erase(std::remove_if(app.rightFootHexEffects.begin(), app.rightFootHexEffects.end(),
		[now](const RightFootHexEffect& effect) {
			const double age = now - effect.startedAt;
			return age < 0.0 || age >= 0.72;
		}), app.rightFootHexEffects.end());
	canvas.rect(0, 0, 1280, 720, rgba(9, 10, 15));
	bool showLaevateinnSkill6ChargeGlow = false;
	glm::vec3 laevateinnSkill6ChargeBase{};
	glm::vec3 laevateinnSkill6ChargeTip{};
	float laevateinnSkill6ChargeProgress = 0.0f;
	if (app.model.loaded()) {
		canvas.begin3D(MODEL_VIEW_RECT);
		const float aspect = MODEL_VIEW_RECT.w / MODEL_VIEW_RECT.h;
		const CharacterPose pose = animatedCharacterPose(app);
		const CharacterRig& rig = app.characterRig;
		app.ground.draw(aspect, app.cameraYaw, app.cameraPitch, pose.rootPosition, app.cameraDistance);
		drawFieldBookshelfWalls(app, aspect, pose.rootPosition);
		const bool inSkillAnimation = skillAnimationActive(app);
		const bool hurtFromAction = app.skillAnimation.enemyHurtActive
			&& app.skillAnimation.elapsed < app.skillAnimation.enemyHurtUntil;
		const bool laevateinn3SwordEmbedded = inSkillAnimation
			&& app.skillAnimation.swordStageAtStart == 3
			&& app.skillAnimation.skillIndex == 2
			&& app.skillAnimation.thrownSwordPlanted;
		const bool laevateinn6Active = inSkillAnimation
			&& app.skillAnimation.swordStageAtStart == 3
			&& app.skillAnimation.skillIndex == 5;
		const bool showEnemyHurt = (hurtFromAction || laevateinn3SwordEmbedded || laevateinn6Active)
			&& app.enemyHurtModel.loaded();
		const ObjModel& enemyToDraw = showEnemyHurt ? app.enemyHurtModel : app.enemyModel;
		if (enemyToDraw.loaded()) {
			glm::mat4 enemyTransform = glm::translate(glm::mat4(1.0f), app.enemyPosition);
			if (app.enemyYawSet) {
				enemyTransform *= glm::rotate(glm::mat4(1.0f), app.enemyYaw, glm::vec3(0.0f, 1.0f, 0.0f));
			}
			enemyToDraw.draw(aspect, app.cameraYaw, app.cameraPitch, pose.rootPosition, enemyTransform, app.cameraDistance);
		}
		if (skillAnimationActive(app) && app.skillAnimation.swordStageAtStart == 3
			&& app.skillAnimation.skillIndex == 5 && app.kiModel.loaded() && app.raModel.loaded()) {
			glm::vec3 towardEnemy = app.enemyPosition - app.characterPose.rootPosition;
			towardEnemy.y = 0.0f;
			if (glm::length(towardEnemy) < 1e-5f) towardEnemy = glm::vec3(0.0f, 0.0f, 1.0f);
			towardEnemy = glm::normalize(towardEnemy);
			const float yaw = std::atan2(towardEnemy.x, towardEnemy.z);
			const float slashStart = static_cast<float>(app.skillAnimation.lungeDuration + 2.0);
			const float split = std::clamp((static_cast<float>(app.skillAnimation.elapsed) - slashStart) / 0.45f, 0.0f, 1.0f);
			const float separation = 1.15f * split;
			const glm::vec3 center = app.enemyPosition - towardEnemy * LAEVATEINN_SKILL6_KIRA_FORWARD_OFFSET;
			const glm::mat4 kiraRotation = glm::rotate(glm::mat4(1.0f), yaw, glm::vec3(0.0f, 1.0f, 0.0f));
			const float commonScale = app.kiModel.modelScale();
			const glm::vec3 kiAnchorOffset = (app.kiModel.sourceCenter() - KIRA_CUT_JOIN_SOURCE) * commonScale;
			const glm::vec3 raAnchorOffset = (app.raModel.sourceCenter() - KIRA_CUT_JOIN_SOURCE) * commonScale;
			const glm::mat4 kiTransform = glm::translate(glm::mat4(1.0f), center + glm::vec3(0.0f, separation, 0.0f))
				* kiraRotation * glm::translate(glm::mat4(1.0f), kiAnchorOffset);
			const glm::mat4 raTransform = glm::translate(glm::mat4(1.0f), center - glm::vec3(0.0f, separation, 0.0f))
				* kiraRotation * glm::translate(glm::mat4(1.0f), raAnchorOffset);
			app.kiModel.draw(aspect, app.cameraYaw, app.cameraPitch, pose.rootPosition, kiTransform, app.cameraDistance);
			app.raModel.draw(aspect, app.cameraYaw, app.cameraPitch, pose.rootPosition, raTransform, app.cameraDistance);
		}
		const glm::mat4 characterTransform = glm::translate(glm::mat4(1.0f), pose.rootPosition)
			* glm::rotate(glm::mat4(1.0f), pose.rootYaw, glm::vec3(0.0f, 1.0f, 0.0f));
		const glm::vec3 torsoPivot = (pose.leftHip + pose.rightHip) * 0.5f;
		const glm::mat4 torsoTransform = characterTransform
			* glm::translate(glm::mat4(1.0f), torsoPivot)
			* glm::rotate(glm::mat4(1.0f), pose.torsoRotationZ, glm::vec3(0.0f, 0.0f, 1.0f))
			* glm::rotate(glm::mat4(1.0f), pose.torsoRotationY, glm::vec3(0.0f, 1.0f, 0.0f))
			* glm::rotate(glm::mat4(1.0f), pose.torsoRotationX, glm::vec3(1.0f, 0.0f, 0.0f))
			* glm::translate(glm::mat4(1.0f), -torsoPivot);
		app.model.draw(aspect, app.cameraYaw, app.cameraPitch, pose.rootPosition, torsoTransform, app.cameraDistance);
		if (app.coat.loaded()) {
			const glm::vec3 coatOffset = app.coat.scaledSourceCenter() - app.model.scaledSourceCenter()
				+ glm::vec3(0.0f, -0.4f, -0.4f);
			const float runBlend = std::clamp(app.runAnimationBlend, 0.0f, 1.0f);
			const float capeFlutter = std::sin(app.runAnimationPhase * 2.0f) * 0.035f;
			const float capeTiltBack = runBlend * (0.12f + capeFlutter) + pose.capeRotationX;
			const glm::vec3 capePivot = app.coat.upperOriginAnchor();
			const glm::mat4 coatTransform = torsoTransform
				* glm::translate(glm::mat4(1.0f), coatOffset + capePivot)
				* glm::rotate(glm::mat4(1.0f), capeTiltBack, glm::vec3(1.0f, 0.0f, 0.0f))
				* glm::translate(glm::mat4(1.0f), -capePivot);
			app.coat.draw(aspect, app.cameraYaw, app.cameraPitch, pose.rootPosition, coatTransform, app.cameraDistance);
		}
		// Arms follow torso rotation; legs use only the character's position and facing direction.
		const glm::vec3 torsoForward = glm::normalize(glm::vec3(
			torsoTransform * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f)));
		const glm::vec3 characterForward = glm::normalize(glm::vec3(
			characterTransform * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f)));
		const glm::vec3 leftShoulder = transformPoint(torsoTransform, pose.leftShoulder);
		const glm::vec3 leftElbow = transformPoint(torsoTransform, pose.leftElbow);
		const glm::vec3 leftHandTip = transformPoint(torsoTransform, pose.leftHandTip);
		const glm::mat4 leftUpperArm = boneTransform(leftShoulder, leftElbow,
			app.limbSegments.upperOriginAnchor(), app.limbSegments.lowerOriginAnchor(), rig.upperArmWidth, torsoForward);
		const glm::mat4 leftLowerArm = boneTransform(leftElbow, leftHandTip,
			app.hands.upperOriginAnchor(), app.hands.lowerOriginAnchor(), rig.lowerArmWidth, torsoForward);
		app.limbSegments.draw(aspect, app.cameraYaw, app.cameraPitch, pose.rootPosition, leftUpperArm, app.cameraDistance);
		app.hands.draw(aspect, app.cameraYaw, app.cameraPitch, pose.rootPosition, leftLowerArm, app.cameraDistance);
		if (app.swordStage >= 0 && app.swordStage < static_cast<int>(app.swordModels.size())) {
			const ObjModel& sword = app.swordModels[app.swordStage];
			const bool laevateinnAnimation = skillAnimationActive(app) && app.skillAnimation.swordStageAtStart == 3;
			const bool handHeldSkill = laevateinnAnimation
				? (app.skillAnimation.skillIndex == 0 || app.skillAnimation.skillIndex == 1
					|| app.skillAnimation.skillIndex == 2 || app.skillAnimation.skillIndex == 4
					|| app.skillAnimation.skillIndex == 5)
				: (skillAnimationActive(app)
					&& (app.skillAnimation.skillIndex == 1 || app.skillAnimation.skillIndex == 5));
			const bool swordIsInFlight = laevateinnAnimation && app.skillAnimation.skillIndex == 2
				&& app.skillAnimation.thrownSwordVisible;
			if (sword.loaded() && !swordIsInFlight) {
				const glm::mat4 swordTransform = handHeldSkill
					? handSwordTransform(sword, torsoTransform, pose)
					: backSwordTransform(sword, torsoTransform);
				sword.draw(aspect, app.cameraYaw, app.cameraPitch, pose.rootPosition, swordTransform, app.cameraDistance);
				emitSwordSmokeParticle(app, sword, swordTransform, app.swordStage);
				const double chargeStart = app.skillAnimation.lungeDuration + 0.25;
				const double chargeEnd = app.skillAnimation.lungeDuration + 2.0;
				if (handHeldSkill && laevateinnAnimation && app.skillAnimation.skillIndex == 5
					&& app.skillAnimation.elapsed >= chargeStart && app.skillAnimation.elapsed < chargeEnd) {
					const glm::vec3 chargeBase = transformPoint(swordTransform,
						sword.swordGripAnchor() + glm::vec3(0.0f, 0.35f, 0.0f));
					const glm::vec3 chargeTip = transformPoint(swordTransform, sword.upperOriginAnchor());
					laevateinnSkill6ChargeBase = chargeBase;
					laevateinnSkill6ChargeTip = chargeTip;
					showLaevateinnSkill6ChargeGlow = true;
					laevateinnSkill6ChargeProgress = std::clamp(static_cast<float>(
						(app.skillAnimation.elapsed - chargeStart) / (chargeEnd - chargeStart)), 0.0f, 1.0f);
				}
				if (handHeldSkill && skillAnimationActive(app)) {
					recordSkillSwordTrail(app, sword, swordTransform);
				}
			}
		}
		const bool legacyStageUpThrow = app.skillAnimation.skillIndex == 5
			&& app.skillAnimation.swordStageAtStart < 3;
		const bool laevateinnSkill3Throw = app.skillAnimation.skillIndex == 2
			&& app.skillAnimation.swordStageAtStart == 3;
		if ((legacyStageUpThrow || laevateinnSkill3Throw) && app.skillAnimation.thrownSwordVisible
			&& app.skillAnimation.thrownSwordStage >= 0
			&& app.skillAnimation.thrownSwordStage < static_cast<int>(app.thrownSwordModels.size())) {
			const ObjModel& thrownSword = app.thrownSwordModels[app.skillAnimation.thrownSwordStage];
			if (thrownSword.loaded()) {
				const glm::mat4 thrownTransform = thrownSkillSwordTransform(app);
				thrownSword.draw(aspect, app.cameraYaw, app.cameraPitch, pose.rootPosition, thrownTransform, app.cameraDistance);
				emitSwordSmokeParticle(app, thrownSword, thrownTransform, app.skillAnimation.thrownSwordStage);
				if (laevateinnSkill3Throw) {
					recordSkillSwordTrail(app, thrownSword, thrownTransform);
				}
			}
		}

		const glm::vec3 leftHip = transformPoint(characterTransform, pose.leftHip);
		const glm::vec3 rightHip = transformPoint(characterTransform, pose.rightHip);
		const glm::vec3 leftKnee = transformPoint(characterTransform, pose.leftKnee);
		const glm::vec3 rightKnee = transformPoint(characterTransform, pose.rightKnee);
		const glm::vec3 leftFootBase = transformPoint(characterTransform, pose.leftFootBase);
		const glm::vec3 rightFootBase = transformPoint(characterTransform, pose.rightFootBase);
		const glm::mat4 leftThigh = boneTransform(leftHip, leftKnee,
			app.limbSegments.upperOriginAnchor(), app.limbSegments.lowerOriginAnchor(), rig.leftThighWidth, characterForward);
		const glm::mat4 rightThigh = boneTransform(rightHip, rightKnee,
			app.limbSegments.upperOriginAnchor(), app.limbSegments.lowerOriginAnchor(), rig.rightThighWidth, characterForward);
		const glm::mat4 leftLowerLeg = boneTransform(leftKnee, leftFootBase,
			app.leftFoot.upperOriginAnchor(), app.leftFoot.lowerOriginAnchor(), rig.leftLowerLegWidth, characterForward);
		const glm::mat4 rightLowerLeg = boneTransform(rightKnee, rightFootBase,
			app.rightFoot.upperOriginAnchor(), app.rightFoot.lowerOriginAnchor(), rig.rightLowerLegWidth, characterForward);
		app.limbSegments.draw(aspect, app.cameraYaw, app.cameraPitch, pose.rootPosition, leftThigh, app.cameraDistance);
		app.limbSegments.draw(aspect, app.cameraYaw, app.cameraPitch, pose.rootPosition, rightThigh, app.cameraDistance);
		app.leftFoot.draw(aspect, app.cameraYaw, app.cameraPitch, pose.rootPosition, leftLowerLeg, app.cameraDistance);
		app.rightFoot.draw(aspect, app.cameraYaw, app.cameraPitch, pose.rootPosition, rightLowerLeg, app.cameraDistance);
		canvas.end3D();
		const bool rightFootEffectActionActive = skillAnimationActive(app)
			&& rightFootHexEffectActive(app.skillAnimation.skillIndex,
				app.skillAnimation.swordStageAtStart, app.skillAnimation.elapsed,
				app.skillAnimation.lungeDistance > 0.0f
					? app.skillAnimation.lungeStart + app.skillAnimation.lungeDuration : -1.0);
		const bool suppressRightFootHexEffect = skillAnimationActive(app)
			&& rightFootHexEffectSuppressed(app.skillAnimation.skillIndex,
				app.skillAnimation.swordStageAtStart, app.skillAnimation.elapsed);
		const glm::vec3 rightFootLocalLegDirection = glm::normalize(pose.rightKnee - pose.rightFootBase);
		const bool rightFootPoseChanged = !app.hasPreviousRightFootHexPose
			|| glm::length(pose.rightFootBase - app.previousRightFootHexLocalFootPosition) > 0.002f
			|| glm::length(rightFootLocalLegDirection - app.previousRightFootHexLocalLegDirection) > 0.002f;
		// 한 적격 동작 구간에서 한 번 생성하면, 자세가 미세하게 바뀌어도 구간이 끝날 때까지 다시 만들지 않는다.
		if (!rightFootEffectActionActive || suppressRightFootHexEffect) {
			app.rightFootHexStationaryTriggered = false;
		}
		if (app.screen == Screen::Main && rightFootEffectActionActive && !suppressRightFootHexEffect
			&& !rightFootPoseChanged && !app.rightFootHexStationaryTriggered) {
			if (app.rightFootHexEffects.size() >= 96) app.rightFootHexEffects.erase(app.rightFootHexEffects.begin());
			app.rightFootHexEffects.push_back({ rightFootBase,
				glm::normalize(glm::vec3(rightLowerLeg[0])),
				glm::normalize(glm::vec3(rightLowerLeg[1])),
				glm::normalize(glm::vec3(rightLowerLeg[2])),
				app.rightFoot.localExtent().y * glm::length(glm::vec3(rightLowerLeg[1])), now });
			app.rightFootHexStationaryTriggered = true;
		}
		app.previousRightFootHexLocalFootPosition = pose.rightFootBase;
		app.previousRightFootHexLocalLegDirection = rightFootLocalLegDirection;
		app.hasPreviousRightFootHexPose = true;
		for (const RightFootHexEffect& effect : app.rightFootHexEffects) {
			drawRightFootHexEffect(app, aspect, pose.rootPosition, effect.position,
				effect.localXAxis, effect.localYAxis, effect.localZAxis,
				effect.height, now - effect.startedAt);
		}
		drawSkillSwordTrail(app, pose, aspect);
		drawSwordSmokeParticles(app, pose, aspect);
		if (showLaevateinnSkill6ChargeGlow) {
			drawLaevateinnSkill6ChargeGlow(app, pose, aspect,
				laevateinnSkill6ChargeBase, laevateinnSkill6ChargeTip, laevateinnSkill6ChargeProgress);
		}
		if (skillAnimationActive(app) && app.skillAnimation.swordStageAtStart == 3
			&& app.skillAnimation.skillIndex == 5
			&& app.skillAnimation.elapsed < app.skillAnimation.lungeDuration + 2.0) {
			glm::vec3 towardEnemy = app.enemyPosition - app.characterPose.rootPosition;
			towardEnemy.y = 0.0f;
			if (glm::length(towardEnemy) < 1e-5f) towardEnemy = glm::vec3(0.0f, 0.0f, 1.0f);
			towardEnemy = glm::normalize(towardEnemy);
			const glm::vec3 fieldCenter = app.enemyPosition
				- towardEnemy * (LAEVATEINN_SKILL6_KIRA_FORWARD_OFFSET * 0.25f);
			drawLaevateinnSkill6FieldVfx(app, pose, aspect, fieldCenter, towardEnemy);
		}
		if (skillAnimationActive(app) && app.skillAnimation.swordStageAtStart == 3
			&& app.skillAnimation.skillIndex == 5 && app.skillAnimation.elapsed >= app.skillAnimation.lungeDuration + 2.0
			&& app.skillAnimation.elapsed < app.skillAnimation.lungeDuration + 2.45) {
			glm::vec3 towardEnemy = app.enemyPosition - app.characterPose.rootPosition;
			towardEnemy.y = 0.0f;
			if (glm::length(towardEnemy) < 1e-5f) towardEnemy = glm::vec3(0.0f, 0.0f, 1.0f);
			towardEnemy = glm::normalize(towardEnemy);
			const glm::vec3 side = glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), towardEnemy));
			const glm::vec3 slashCenter = app.enemyPosition - towardEnemy * 0.12f;
			const glm::vec3 slashA = slashCenter - side * 2.65f;
			const glm::vec3 slashB = slashCenter + side * 2.65f;
			const glm::mat4 viewProjection = sceneProjectionMatrix(aspect)
				* sceneViewMatrix(pose.rootPosition, app.cameraYaw, app.cameraPitch, app.cameraDistance);
			glm::vec2 screenA{}, screenB{};
			if (projectToDesign(slashA, viewProjection, screenA) && projectToDesign(slashB, viewProjection, screenB)) {
				const float fade = 1.0f - std::clamp(static_cast<float>(app.skillAnimation.elapsed
					- app.skillAnimation.lungeDuration - 2.0) / 0.45f, 0.0f, 1.0f);
				canvas.clipTo(MODEL_VIEW_RECT);
				canvas.line(screenA.x, screenA.y, screenB.x, screenB.y, 34.0f, rgba(150, 0, 12, static_cast<int>(210 * fade)));
				canvas.line(screenA.x, screenA.y, screenB.x, screenB.y, 18.0f, rgba(255, 22, 24, static_cast<int>(235 * fade)));
				canvas.line(screenA.x, screenA.y, screenB.x, screenB.y, 5.0f, rgba(255, 170, 145, static_cast<int>(245 * fade)));
				canvas.endClip();
			}
		}
	}
	for (const SkillSlot& slot : SKILL_SLOTS) drawSkillIcon(app, slot, now);
	
}

